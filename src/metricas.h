// CPU, GPU e RAM de cada sessao, numa thread separada (a tela nunca espera por isso),
// e o tamanho das pastas dos perfis em outra, bem devagar para nao atrapalhar jogo.
#pragma once

struct SessStats { double cpu = 0, gpu = 0, ramMB = 0; bool hasGpu = false; };
static std::mutex g_statsMx;
static std::map<DWORD, SessStats> g_stats;
static std::atomic<bool> g_wantGpu{ true };       // so mede a GPU com a janela na tela
static SessStats StatsOf(DWORD session) { std::lock_guard<std::mutex> l(g_statsMx); auto it = g_stats.find(session); return it == g_stats.end() ? SessStats{} : it->second; }

static void MetricsThread()
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    double cores = (double)si.dwNumberOfProcessors;
    struct Prev { LONGLONG create, cpu; };
    std::map<DWORD, Prev> prev;
    ULONGLONG lastT = 0;
    PDH_HQUERY q = nullptr; PDH_HCOUNTER c = nullptr;
    bool gpuOk = PdhOpenQueryW(nullptr, 0, &q) == ERROR_SUCCESS && PdhAddEnglishCounterW(q, L"\\GPU Engine(*)\\Utilization Percentage", 0, &c) == ERROR_SUCCESS;
    if (gpuOk) PdhCollectQueryData(q);
    std::vector<BYTE> buf;

    for (;; Sleep(2000))
    {
        auto procs = SnapshotProcesses();
        ULONGLONG now = GetTickCount64();
        std::map<DWORD, SessStats> cur;
        std::map<DWORD, DWORD> pidSess;
        std::map<DWORD, Prev> np;
        double dt = lastT ? (now - lastT) * 10000.0 * cores : 0;   // em 100 ns, todos os nucleos
        for (auto& p : procs)
        {
            if (!p.session) continue;
            auto& s = cur[p.session];
            s.ramMB += p.privWS / 1048576.0;
            pidSess[p.pid] = p.session;
            auto it = prev.find(p.pid);
            if (dt > 0 && it != prev.end() && it->second.create == p.create && p.cpu > it->second.cpu) s.cpu += (p.cpu - it->second.cpu) * 100.0 / dt;
            np[p.pid] = { p.create, p.cpu };
        }
        prev.swap(np); lastT = now;

        if (gpuOk && g_wantGpu && PdhCollectQueryData(q) == ERROR_SUCCESS)
        {
            DWORD sz = 0, n = 0;
            PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &sz, &n, nullptr);
            buf.resize(sz + 4096); sz = (DWORD)buf.size();
            auto* it = (PDH_FMT_COUNTERVALUE_ITEM_W*)buf.data();
            if (sz && PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &sz, &n, it) == ERROR_SUCCESS)
            {
                // igual ao Gerenciador de Tarefas: soma por "motor" da placa e mostra o mais ocupado
                std::map<DWORD, std::map<std::wstring, double>> eng;
                for (DWORD i = 0; i < n; i++)
                {
                    if (wcsncmp(it[i].szName, L"pid_", 4)) continue;
                    wchar_t* rest = nullptr; DWORD pid = wcstoul(it[i].szName + 4, &rest, 10);
                    auto ps = pidSess.find(pid);
                    if (ps != pidSess.end() && it[i].FmtValue.doubleValue > 0) eng[ps->second][rest] += it[i].FmtValue.doubleValue;
                }
                for (auto& s : cur) s.second.hasGpu = true;
                for (auto& s : eng) for (auto& e : s.second) cur[s.first].gpu = std::max(cur[s.first].gpu, e.second);
            }
        }
        std::lock_guard<std::mutex> l(g_statsMx);
        for (auto& s : cur)
        {
            auto old = g_stats.find(s.first);      // suaviza, para o numero nao ficar pulando
            if (old != g_stats.end()) { s.second.cpu = s.second.cpu * 0.6 + old->second.cpu * 0.4; s.second.gpu = s.second.gpu * 0.6 + old->second.gpu * 0.4; }
            s.second.cpu = std::min(s.second.cpu, 100.0); s.second.gpu = std::min(s.second.gpu, 100.0);
        }
        g_stats.swap(cur);
    }
}

// ---- espaco em disco de cada perfil
struct DiskInfo { std::wstring path; ULONGLONG bytes = 0; ULONGLONG nextAt = 0; };
static std::mutex g_diskMx;
static std::map<std::wstring, DiskInfo> g_disk;   // nome em minusculo
static ULONGLONG DiskOf(const std::wstring& name) { std::lock_guard<std::mutex> l(g_diskMx); auto it = g_disk.find(Lower(name)); return it == g_disk.end() ? 0 : it->second.bytes; }
static void DiskForget(const std::wstring& name) { std::lock_guard<std::mutex> l(g_diskMx); g_disk.erase(Lower(name)); }
static void DiskRefresh(const std::wstring& name) { std::lock_guard<std::mutex> l(g_diskMx); auto it = g_disk.find(Lower(name)); if (it != g_disk.end()) it->second.nextAt = 0; }
static void DiskTrack(const std::wstring& name, const std::wstring& path)
{
    std::lock_guard<std::mutex> l(g_diskMx);
    auto& d = g_disk[Lower(name)];
    if (d.path == path) return;
    d.path = path; d.nextAt = 0;
    d.bytes = path.empty() ? 0 : wcstoull(IniGet(L"perfil." + Lower(name), L"disco", L"0").c_str(), nullptr, 10);   // ultimo valor conhecido
}
static void DiskThread()
{
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    for (;; Sleep(1000))
    {
        std::wstring name, path;
        {
            std::lock_guard<std::mutex> l(g_diskMx);
            for (auto& d : g_disk) if (!d.second.path.empty() && GetTickCount64() >= d.second.nextAt) { name = d.first; path = d.second.path; break; }
        }
        if (name.empty()) continue;
        ULONGLONG b = DirSize(path);
        std::lock_guard<std::mutex> l(g_diskMx);
        auto it = g_disk.find(name);
        if (it == g_disk.end() || it->second.path != path) continue;
        it->second.bytes = b;
        it->second.nextAt = GetTickCount64() + 15 * 60 * 1000;
        if (b) IniSet(L"perfil." + name, L"disco", std::to_wstring(b));
    }
}
