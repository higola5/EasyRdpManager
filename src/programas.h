// Programas que abrem sozinhos quando o perfil entra.
// A escolha fica no config.ini e vira atalho na pasta Inicializar do proprio perfil.
#pragma once

struct Prog { std::wstring nome, exe, args, dir; };
static std::wstring ProgKey(const Prog& p) { return Lower(p.exe) + L"|" + Lower(p.args); }

static std::wstring IniGetLong(const std::wstring& sec, const std::wstring& key)
{
    std::vector<wchar_t> b(4096);
    GetPrivateProfileStringW(sec.c_str(), key.c_str(), L"", b.data(), (DWORD)b.size(), IniFile().c_str());
    return b.data();
}
static std::vector<Prog> LoadProgs(const std::wstring& user)
{
    std::vector<Prog> v; std::wstring sec = L"perfil." + Lower(user);
    for (int i = 1; i <= 30; i++)
    {
        std::wstring s = IniGetLong(sec, L"prog" + std::to_wstring(i));
        if (s.empty()) break;
        std::wstring f[4]; int k = 0;
        for (wchar_t c : s) { if (c == L'|' && k < 3) k++; else f[k] += c; }
        if (!f[1].empty()) v.push_back({ f[0], f[1], f[2], f[3] });
    }
    return v;
}
static void SaveProgs(const std::wstring& user, const std::vector<Prog>& v)
{
    std::wstring sec = L"perfil." + Lower(user);
    for (int i = 1; i <= 30; i++)
    {
        std::wstring key = L"prog" + std::to_wstring(i);
        if (i <= (int)v.size()) { auto& p = v[i - 1]; IniSet(sec, key, p.nome + L"|" + p.exe + L"|" + p.args + L"|" + p.dir); }
        else WritePrivateProfileStringW(sec.c_str(), key.c_str(), nullptr, IniFile().c_str());
    }
    IniSet(sec, L"progok", L"0");     // falta criar os atalhos no perfil
}

// ---- atalhos .lnk
static bool ReadLink(const std::wstring& lnk, Prog& out)
{
    IShellLinkW* sl = nullptr; IPersistFile* pf = nullptr; bool ok = false;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return false;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf))) && SUCCEEDED(pf->Load(lnk.c_str(), STGM_READ)))
    {
        wchar_t b[2048] = L"";
        if (sl->GetPath(b, 2048, nullptr, SLGP_RAWPATH) == S_OK && b[0])
        {
            wchar_t x[2048]; ExpandEnvironmentStringsW(b, x, 2048); out.exe = x;
            b[0] = 0; sl->GetArguments(b, 2048); out.args = b;
            b[0] = 0; sl->GetWorkingDirectory(b, 2048); ExpandEnvironmentStringsW(b, x, 2048); out.dir = x;
            ok = true;
        }
    }
    if (pf) pf->Release();
    sl->Release();
    return ok;
}
static bool WriteLink(const std::wstring& lnk, const Prog& p)
{
    IShellLinkW* sl = nullptr; IPersistFile* pf = nullptr; bool ok = false;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return false;
    sl->SetPath(p.exe.c_str()); sl->SetArguments(p.args.c_str());
    sl->SetWorkingDirectory(p.dir.empty() ? p.exe.substr(0, p.exe.find_last_of(L'\\')).c_str() : p.dir.c_str());
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); }
    sl->Release();
    return ok;
}
static std::wstring SwapPrefix(const std::wstring& s, const std::wstring& from, const std::wstring& to) { return StartsWithDir(s, from) ? to + s.substr(from.size()) : s; }

// perfil clonado: atalhos que apontavam para a pasta do perfil antigo passam a apontar para a nova
static void RetargetLinks(const std::wstring& dir, const std::wstring& from, const std::wstring& to)
{
    ListDir(dir, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) {
        std::wstring f = dir + L"\\" + n;
        if (IsLink(d)) return;
        if (IsDir(d)) { RetargetLinks(f, from, to); return; }
        if (f.size() < 4 || Lower(f.substr(f.size() - 4)) != L".lnk") return;
        IShellLinkW* sl = nullptr; IPersistFile* pf = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return;
        if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf))) && SUCCEEDED(pf->Load(f.c_str(), STGM_READWRITE)))
        {
            wchar_t b[2048] = L""; int idx = 0; bool ch = false;
            if (sl->GetPath(b, 2048, nullptr, SLGP_RAWPATH) == S_OK && StartsWithDir(b, from)) { sl->SetPath(SwapPrefix(b, from, to).c_str()); ch = true; }
            b[0] = 0; if (SUCCEEDED(sl->GetWorkingDirectory(b, 2048)) && StartsWithDir(b, from)) { sl->SetWorkingDirectory(SwapPrefix(b, from, to).c_str()); ch = true; }
            b[0] = 0; if (SUCCEEDED(sl->GetIconLocation(b, 2048, &idx)) && StartsWithDir(b, from)) { sl->SetIconLocation(SwapPrefix(b, from, to).c_str(), idx); ch = true; }
            if (ch) pf->Save(nullptr, TRUE);
        }
        if (pf) pf->Release();
        sl->Release();
    });
}

static const wchar_t* STARTMENU = L"\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs";
static const wchar_t* LNK_PREFIX = L"EasyRdp - ";
static bool IsOurLink(const std::wstring& n) { return Lower(n).rfind(Lower(LNK_PREFIX), 0) == 0; }

// Roblox (e parecidos) troca de pasta a cada atualizacao: acha a versao nova do mesmo programa
static bool HealProg(Prog& p)
{
    if (FileExists(p.exe)) return false;
    size_t v = Lower(p.exe).find(L"\\versions\\version-");
    if (v == std::wstring::npos) return false;
    std::wstring base = p.exe.substr(0, v + 9), file = p.exe.substr(p.exe.find_last_of(L'\\') + 1), best; ULONGLONG bestT = 0;
    ListDir(base, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) {
        ULONGLONG t = ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
        if (IsDir(d) && t > bestT && FileExists(base + L"\\" + n + L"\\" + file)) { bestT = t; best = base + L"\\" + n; }
    });
    if (best.empty()) return false;
    p.exe = best + L"\\" + file; p.dir = best;
    return true;
}

// recria os atalhos do app na pasta Inicializar do perfil
static bool SyncStartup(const std::wstring& user, const std::wstring& profilePath)
{
    if (profilePath.empty() || !DirExists(profilePath)) return false;      // nunca foi aberto: fica para depois
    std::wstring dir = profilePath + STARTMENU + L"\\Startup";
    MakeDirs(dir);
    std::vector<std::wstring> old;
    ListDir(dir, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) { if (!IsDir(d) && IsOurLink(n)) old.push_back(dir + L"\\" + n); });
    for (auto& f : old) DeleteFileW(f.c_str());
    bool ok = true; int i = 1;
    for (auto& p : LoadProgs(user))
    {
        std::wstring nm = p.nome; for (auto& c : nm) if (wcschr(L"\\/:*?\"<>|", c)) c = L' ';
        if (!WriteLink(dir + L"\\" + LNK_PREFIX + std::to_wstring(i++) + L" " + nm + L".lnk", p)) ok = false;
    }
    if (ok) IniSet(L"perfil." + Lower(user), L"progok", L"1");
    else Log(TR("ERRO: não consegui salvar os programas de ") + W2U(user));
    return ok;
}

// ---- o que tem no perfil para escolher
struct Found { Prog p; bool running = false; int score = 0; };
static std::mutex g_scanMx;
static std::vector<Found> g_found;
static std::wstring g_scanFor;
static std::atomic<bool> g_scanning{ false };

static std::wstring Stem(const std::wstring& path)
{
    std::wstring f = path.substr(path.find_last_of(L'\\') + 1);
    size_t d = f.find_last_of(L'.');
    return d == std::wstring::npos ? f : f.substr(0, d);
}
static std::wstring Ext(const std::wstring& path) { size_t d = path.find_last_of(L'.'); return d == std::wstring::npos || path.find(L'\\', d) != std::wstring::npos ? L"" : Lower(path.substr(d)); }
static bool HasAny(const std::wstring& low, std::initializer_list<const wchar_t*> l) { for (auto k : l) if (low.find(k) != std::wstring::npos) return true; return false; }

static std::vector<Found> ScanPrograms(const std::wstring& profilePath, DWORD session, bool hasSession)
{
    std::vector<Found> v; std::map<std::wstring, bool> seen;
    wchar_t wd[MAX_PATH], users[MAX_PATH] = L"", pub[MAX_PATH] = L"", common[MAX_PATH] = L""; DWORD n = MAX_PATH;
    GetWindowsDirectoryW(wd, MAX_PATH); GetProfilesDirectoryW(users, &n);
    SHGetFolderPathW(nullptr, CSIDL_COMMON_DESKTOPDIRECTORY, nullptr, 0, pub); SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, common);
    auto add = [&](Prog p, bool running) {
        std::wstring low = Lower(p.exe), stem = Lower(Stem(p.exe)), ext = Ext(p.exe);
        if (ext != L".exe" && ext != L".ahk" && ext != L".bat" && ext != L".cmd") return;
        if (StartsWithDir(p.exe, wd)) return;
        if (StartsWithDir(p.exe, users) && !StartsWithDir(p.exe, profilePath) && Lower(p.exe).find(L"\\public\\") == std::wstring::npos) return;   // de outra conta: o perfil nao abre
        if (HasAny(low, { L"\\windowsapps\\", L"edgewebview", L"\\edgeupdate\\", L"\\edgecore\\", L"\\microsoft\\edge\\", L"\\onedrive\\", L"\\rdp wrapper\\" })) return;
        if (HasAny(stem, { L"unins", L"uninst", L"setup", L"install", L"update", L"crash", L"helper", L"redist", L"vcredist", L"vc_", L"webview", L"rdpviewer", L"easyrdp" })) return;
        if (HasAny(Lower(p.nome), { L"uninstall", L"desinstalar" })) return;
        if (stem == L"robloxplayerbeta" || stem == L"robloxplayerlauncher") p.nome = L"Roblox";
        for (auto* s : { &p.nome, &p.exe, &p.args, &p.dir }) for (auto& c : *s) if (c == L'|') c = L' ';
        if (!FileExists(p.exe) && !running) return;
        // mesmo programa com e sem argumento conta uma vez so (o que esta aberto agora vem primeiro)
        if (seen[low]) return;
        seen[low] = true;
        Found f; f.p = p; f.running = running;
        f.score = HasAny(stem + Lower(p.nome), { L"revolution", L"natro", L"macro" }) ? 2 : HasAny(stem, { L"roblox" }) ? 1 : 0;
        v.push_back(f);
    };
    if (hasSession)
        for (auto& pr : SnapshotProcesses())
        {
            if (pr.session != session) continue;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pr.pid);
            if (!h) continue;
            wchar_t b[2048]; DWORD m = 2048;
            if (QueryFullProcessImageNameW(h, 0, b, &m)) add({ Stem(b), b, L"", L"" }, true);
            CloseHandle(h);
        }
    std::function<void(const std::wstring&, int, bool)> walk = [&](const std::wstring& dir, int depth, bool links) {
        ListDir(dir, [&](const std::wstring& nm, const WIN32_FIND_DATAW& d) {
            std::wstring f = dir + L"\\" + nm, ext = Ext(f);
            if (IsLink(d) || v.size() > 400) return;
            if (IsDir(d)) { if (depth > 0) walk(f, depth - 1, links); return; }
            if (links) { Prog p; if (ext == L".lnk" && !IsOurLink(nm) && ReadLink(f, p)) { p.nome = Stem(nm); add(p, false); } return; }
            if (ext == L".exe" || ext == L".ahk") add({ Stem(nm), f, L"", L"" }, false);
            else if ((ext == L".bat" || ext == L".cmd") && HasAny(Lower(nm), { L"start", L"macro" })) add({ Stem(nm) + L" (" + Stem(dir) + L")", f, L"", L"" }, false);
        });
    };
    if (!profilePath.empty())
    {
        walk(profilePath + L"\\Desktop", 1, true);
        walk(profilePath + STARTMENU, 3, true);
        for (const wchar_t* s : { L"\\Desktop", L"\\Downloads", L"\\Documents" }) walk(profilePath + s, 2, false);
    }
    walk(pub, 0, true);
    walk(common, 3, true);
    std::stable_sort(v.begin(), v.end(), [](const Found& a, const Found& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.running != b.running) return a.running;
        return Lower(a.p.nome) < Lower(b.p.nome);
    });
    return v;
}
static void StartScan(const std::wstring& user, const std::wstring& profilePath, DWORD session, bool hasSession)
{
    if (g_scanning.exchange(true)) return;
    { std::lock_guard<std::mutex> l(g_scanMx); if (g_scanFor != user) g_found.clear(); g_scanFor = user; }
    std::thread([=] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        auto v = ScanPrograms(profilePath, session, hasSession);
        CoUninitialize();
        { std::lock_guard<std::mutex> l(g_scanMx); g_found.swap(v); }
        g_scanning = false;
    }).detach();
}
