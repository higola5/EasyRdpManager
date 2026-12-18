// EasyRdpManager - configura RDP Wrapper e gerencia perfis (contas locais) para rodar
// coisas em paralelo no mesmo PC via RDP em 127.0.0.2. UI: Dear ImGui + DirectX 11.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <lm.h>
#include <wtsapi32.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <sddl.h>
#include <shellapi.h>
#include <psapi.h>
#include <wincodec.h>
#include <commdlg.h>
#include <userenv.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>
#include <algorithm>
#include <cmath>
#include <ctime>

#include "scripts.h"

#define APP_VERSION "1.0.3"
#define OPT_VER L"2"   // sobe quando os ajustes do modo leve mudam (reaplica nos perfis)

// ---------------------------------------------------------------- icones (Segoe Fluent Icons / MDL2)
#define I_HOME     ""
#define I_PEOPLE   ""
#define I_SETTINGS ""
#define I_LOG      ""
#define I_ADD      ""
#define I_DELETE   ""
#define I_EDIT     ""
#define I_PLAY     ""
#define I_POWER    ""
#define I_REFRESH  ""
#define I_CHECK    ""
#define I_CLOSE    ""
#define I_WARN     ""
#define I_DOWNLOAD ""
#define I_SHIELD   ""
#define I_MONITOR  ""
#define I_FOLDER   ""
#define I_COPY     ""
#define I_INFO     ""
#define I_LOCK     ""
#define I_KEY      ""
#define I_HIDE     "\xEE\xB4\x9A"   /* U+ED1A olho riscado */
#define I_SHOW     "\xEE\xA2\x90"   /* U+E890 olho */
#define I_TOOL     ""

#define I_FULL     "\xEE\x9D\x80"   /* U+E740 tela cheia */
#define I_GRID     "\xEE\xA0\x8A"   /* U+E80A quadradinhos */
#define I_APPS     "\xEE\xB2\xAA"   /* U+ECAA programa */

// ---------------------------------------------------------------- cores
static const ImU32 C_BG      = IM_COL32(15, 17, 21, 255);
static const ImU32 C_SIDE    = IM_COL32(19, 22, 27, 255);
static const ImU32 C_CARD    = IM_COL32(24, 27, 34, 255);
static const ImU32 C_CARD2   = IM_COL32(30, 34, 43, 255);
static const ImU32 C_BORDER  = IM_COL32(38, 42, 51, 255);
static const ImU32 C_TEXT    = IM_COL32(230, 232, 236, 255);
static const ImU32 C_MUTED   = IM_COL32(139, 147, 161, 255);
static const ImU32 C_ACCENT  = IM_COL32(79, 140, 255, 255);
static const ImU32 C_ACCENT2 = IM_COL32(104, 158, 255, 255);
static const ImU32 C_GREEN   = IM_COL32(61, 214, 140, 255);
static const ImU32 C_AMBER   = IM_COL32(245, 184, 61, 255);
static const ImU32 C_RED     = IM_COL32(255, 107, 107, 255);

static ImU32 Alpha(ImU32 c, int a) { return (c & 0x00FFFFFF) | ((ImU32)a << 24); }

// ---------------------------------------------------------------- texto
static std::string W2U(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
static std::wstring U2W(const std::string& s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
#include "idioma.h"

static std::wstring Lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

// ---------------------------------------------------------------- log
static std::mutex g_logMx;
static std::vector<std::string> g_log;
static bool g_logScroll = false;
static void Log(const std::string& s)
{
    time_t t = time(nullptr); tm lt{}; localtime_s(&lt, &t);
    char ts[16]; strftime(ts, sizeof ts, "%H:%M:%S", &lt);
    std::lock_guard<std::mutex> l(g_logMx);
    g_log.push_back(std::string(ts) + "  " + s);
    if (g_log.size() > 3000) g_log.erase(g_log.begin(), g_log.begin() + 500);
    g_logScroll = true;
}

// ---------------------------------------------------------------- caminhos
static std::wstring AppDir()
{
    wchar_t p[MAX_PATH];
#ifdef EASYRDP_DEMO
    GetEnvironmentVariableW(L"EASYRDP_DEMO_DIR", p, MAX_PATH);      // versao de teste: nunca usa os dados de verdade
#else
    SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, p);
#endif
    std::wstring d = std::wstring(p) + L"\\EasyRdpManager";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
static std::wstring PwDir() { std::wstring d = AppDir() + L"\\senhas"; CreateDirectoryW(d.c_str(), nullptr); return d; }
static std::wstring PwFile(const std::wstring& user) { return PwDir() + L"\\" + Lower(user) + L".dat"; }
static std::wstring IniFile() { return AppDir() + L"\\config.ini"; }
// uma pasta por versao: da para trocar de versao mesmo com uma janela da anterior aberta
static std::wstring ViewerExe() { std::wstring d = AppDir() + L"\\v" + U2W(APP_VERSION); CreateDirectoryW(d.c_str(), nullptr); return d + L"\\RdpViewer.exe"; }
static bool FileExists(const std::wstring& f) { DWORD a = GetFileAttributesW(f.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

static std::wstring IniGet(const std::wstring& sec, const std::wstring& key, const std::wstring& def)
{
    wchar_t b[256];
    GetPrivateProfileStringW(sec.c_str(), key.c_str(), def.c_str(), b, 256, IniFile().c_str());
    return b;
}
static void IniSet(const std::wstring& sec, const std::wstring& key, const std::wstring& v)
{
    WritePrivateProfileStringW(sec.c_str(), key.c_str(), v.c_str(), IniFile().c_str());
}

// ---------------------------------------------------------------- senha salva (DPAPI, mesmo formato do RdpViewer)
static const char PW_ENTROPY[] = "EasyRdpManager-v1";
static bool SavePassword(const std::wstring& user, const std::string& pwUtf8)
{
    DATA_BLOB in{ (DWORD)pwUtf8.size(), (BYTE*)pwUtf8.data() };
    DATA_BLOB ent{ (DWORD)(sizeof(PW_ENTROPY) - 1), (BYTE*)PW_ENTROPY };
    DATA_BLOB out{};
    if (!CryptProtectData(&in, nullptr, &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    HANDLE f = CreateFileW(PwFile(user).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = false;
    if (f != INVALID_HANDLE_VALUE) { DWORD w; ok = WriteFile(f, out.pbData, out.cbData, &w, nullptr) && w == out.cbData; CloseHandle(f); }
    LocalFree(out.pbData);
    return ok;
}
static void ForgetPassword(const std::wstring& user) { DeleteFileW(PwFile(user).c_str()); }

// ---------------------------------------------------------------- PowerShell
#include "arquivos.h"

// Roda um script do PowerShell. Cada linha de saida vai para o log (se toLog) e para *out.
// O script vai pela entrada padrao (texto UTF-8), nao pela linha de comando: ela tem limite de 32 mil letras.
static int RunPSRaw(const std::string& in, std::string* out, bool toLog)
{
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
        L"\"[Console]::InputEncoding = New-Object Text.UTF8Encoding $false; & ([scriptblock]::Create([Console]::In.ReadToEnd()))\"";

    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE rd, wr, inRd, inWr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    if (!CreatePipe(&inRd, &inWr, &sa, (DWORD)in.size() + 4096)) { CloseHandle(rd); CloseHandle(wr); return -1; }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(inWr, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{ sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = inRd;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end()); buf.push_back(0);
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        CloseHandle(rd); CloseHandle(wr); CloseHandle(inRd); CloseHandle(inWr);
        if (toLog) Log(TR("ERRO: não consegui abrir o PowerShell"));
        return -1;
    }
    CloseHandle(wr); CloseHandle(inRd);
    // manda o script numa thread: se o pipe encher, a leitura da saida continua aqui
    std::thread([inWr, in] {
        DWORD w = 0; size_t off = 0;
        while (off < in.size() && WriteFile(inWr, in.data() + off, (DWORD)(in.size() - off), &w, nullptr) && w) off += w;
        WriteFile(inWr, "\r\n", 2, &w, nullptr);
        CloseHandle(inWr);
    }).detach();
    std::string pending;
    char chunk[4096]; DWORD n;
    auto flushLine = [&](std::string line) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty()) return;
        if (out) { *out += line; *out += "\n"; }
        if (toLog) Log(line);
    };
    while (ReadFile(rd, chunk, sizeof chunk, &n, nullptr) && n)
    {
        pending.append(chunk, n);
        size_t p;
        while ((p = pending.find('\n')) != std::string::npos) { flushLine(pending.substr(0, p)); pending.erase(0, p + 1); }
    }
    flushLine(pending);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(rd);
    return (int)code;
}

// Roda PS_COMMON + body (como admin, pelo app).
static int RunPS(const std::string& body, std::string* out, bool toLog)
{
#ifdef EASYRDP_DEMO
    if (toLog) Log(TR("(teste: nada foi executado)"));
    return 0;
#endif
    return RunPSRaw("& {\n" + TRScript(std::string(PS_COMMON) + "\n" + body) + "\n} 2>&1 | ForEach-Object { [Console]::Out.WriteLine([string]$_) }", out, toLog);
}

// ---------------------------------------------------------------- estado do sistema
struct SysStatus
{
    bool valid = false;
    std::map<std::string, std::string> kv;
    std::string Get(const char* k) const { auto it = kv.find(k); return it == kv.end() ? "" : it->second; }
    bool On(const char* k) const { return Get(k) == "1"; }
    bool Wrapper() const { return On("wrapper"); }
    bool Supported() const { return On("inisupport"); }
    bool Running() const { return Get("service") == "Running"; }
    bool Patched() const { return Get("patch") != "0"; }   // "" = nao deu para conferir
    bool Ready() const { return valid && Wrapper() && Supported() && Running() && Patched() && On("listen") && On("rdpon"); }
    bool NeedsUpdate() const { return valid && Wrapper() && !Supported(); }
    int Build() const { return atoi(Get("build").c_str()); }
    // motivo de o Windows nao conseguir rodar o RDP Wrapper ("" = compativel)
    std::string Incompat() const
    {
        if (!valid) return "";
        std::string a = Get("arch");
        if (a == "ARM64" || a == "ARM") return TR("Processador ARM não é suportado.");
        if (On("smode")) return TR("Saia do modo S do Windows e tente de novo.");
        if (Build() > 0 && Build() < 7600) return TR("Precisa do Windows 7 ou mais novo.");
        if (Get("termsrvfile") == "0") return TR("Falta um arquivo do Windows (termsrv.dll).");
        return "";
    }
    bool Compatible() const { return Incompat().empty(); }
};
static std::mutex g_stMx;
static SysStatus g_status;

static std::atomic<int> g_statusGen{ 0 };   // muda a cada verificacao concluida (dispara a animacao)

static void DoCheck()
{
    std::string out;
    RunPS(PS_CHECK, &out, false);
    SysStatus s;
    size_t a = 0;
    while (a < out.size())
    {
        size_t b = out.find('\n', a); if (b == std::string::npos) b = out.size();
        std::string line = out.substr(a, b - a);
        size_t eq = line.find('=');
        if (eq != std::string::npos) s.kv[line.substr(0, eq)] = line.substr(eq + 1);
        a = b + 1;
    }
    s.valid = s.Get("check") == "ok";
    if (!s.valid) Log(TR("Aviso: a verificação do sistema não terminou direito."));
    std::lock_guard<std::mutex> l(g_stMx);
    g_status = s;
    g_statusGen++;
}

// ---------------------------------------------------------------- checagem rapida (sem PowerShell, ao abrir o app)
static std::wstring RegStr(const wchar_t* key, const wchar_t* val)
{
    wchar_t b[1024]; DWORD sz = sizeof b;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, b, &sz) == ERROR_SUCCESS) return b;
    return L"";
}
static long RegDw(const wchar_t* key, const wchar_t* val, long def)
{
    DWORD v = 0, sz = sizeof v;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, val, RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS) return (long)v;
    return def;
}
static std::string FileVersion(const std::wstring& f)
{
    // FILE_VER_GET_NEUTRAL: le do arquivo principal, nao do .mui de traducao (que diz 6.2)
    DWORD h = 0, n = GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, f.c_str(), &h);
    if (!n) return "";
    std::vector<BYTE> b(n);
    VS_FIXEDFILEINFO* fi = nullptr; UINT len = 0;
    if (!GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, f.c_str(), 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&fi, &len) || !fi) return "";
    char s[64];
    snprintf(s, sizeof s, "%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS), HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    return s;
}

// Mesmas chaves do PS_CHECK, menos firewall/Defender/internet (esses so na verificacao completa).
static void QuickCheck()
{
    SysStatus s;
    const wchar_t* CV = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    s.kv["edition"] = W2U(RegStr(CV, L"EditionID"));
    s.kv["build"] = W2U(RegStr(CV, L"CurrentBuild")) + "." + std::to_string(RegDw(CV, L"UBR", 0));
    s.kv["display"] = W2U(RegStr(CV, L"DisplayVersion"));
    s.kv["installtype"] = W2U(RegStr(CV, L"InstallationType"));
    s.kv["arch"] = W2U(RegStr(L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"PROCESSOR_ARCHITECTURE"));
    s.kv["smode"] = RegDw(L"SYSTEM\\CurrentControlSet\\Control\\CI\\Policy", L"SkuPolicyRequired", 0) == 1 ? "1" : "0";

    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring ts = std::wstring(sys) + L"\\termsrv.dll";
    s.kv["termsrvfile"] = FileExists(ts) ? "1" : "0";
    std::string ver = FileVersion(ts);
    s.kv["termsrv"] = ver;

    wchar_t pf[MAX_PATH] = L"";
    if (!GetEnvironmentVariableW(L"ProgramW6432", pf, MAX_PATH)) GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH);
    std::wstring inst = std::wstring(pf) + L"\\RDP Wrapper";
    std::wstring dll = Lower(RegStr(L"SYSTEM\\CurrentControlSet\\Services\\TermService\\Parameters", L"ServiceDll"));
    bool wrapper = dll.find(L"rdpwrap.dll") != std::wstring::npos && FileExists(inst + L"\\rdpwrap.dll");
    s.kv["wrapper"] = wrapper ? "1" : "0";

    bool sup = false;
    HANDLE f = CreateFileW((inst + L"\\rdpwrap.ini").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE)
    {
        std::string c(GetFileSize(f, nullptr), '\0');
        DWORD rd = 0; ReadFile(f, c.data(), (DWORD)c.size(), &rd, nullptr); CloseHandle(f);
        sup = !ver.empty() && c.find("[" + ver + "]") != std::string::npos;
        // so LF: o RDP Wrapper nao le o arquivo e fica sem efeito (a verificacao completa confere na memoria)
        size_t nl = c.find('\n');
        if (sup && nl != std::string::npos && (nl == 0 || c[nl - 1] != '\r')) s.kv["patch"] = "0";
    }
    s.kv["inisupport"] = sup ? "1" : "0";

    std::string svc = "Stopped";
    if (SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT))
    {
        if (SC_HANDLE h = OpenServiceW(m, L"TermService", SERVICE_QUERY_STATUS))
        {
            SERVICE_STATUS ss{};
            if (QueryServiceStatus(h, &ss) && ss.dwCurrentState == SERVICE_RUNNING) svc = "Running";
            CloseServiceHandle(h);
        }
        CloseServiceHandle(m);
    }
    s.kv["service"] = svc;
    s.kv["listen"] = svc == "Running" ? "1" : "0";
    const wchar_t* TS = L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server";
    const wchar_t* TCP = L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server\\WinStations\\RDP-Tcp";
    s.kv["rdpon"] = RegDw(TS, L"fDenyTSConnections", 1) == 0 ? "1" : "0";
    s.kv["nla"] = std::to_string(RegDw(TCP, L"UserAuthentication", 0));
    s.kv["port"] = std::to_string(RegDw(TCP, L"PortNumber", 3389));
    s.kv["check"] = "ok";
    s.valid = true;
    {
        // mantem o que so a verificacao completa sabe (firewall, Defender, internet)
        std::lock_guard<std::mutex> l(g_stMx);
        for (const char* k : { "fwlock", "defender", "online" })
        {
            auto it = g_status.kv.find(k);
            if (it != g_status.kv.end()) s.kv[k] = it->second;
        }
        g_status = s;
        g_statusGen++;
    }
}

// ---------------------------------------------------------------- tarefas em segundo plano
static std::atomic<bool> g_busy{ false };
static std::atomic<bool> g_refreshProfiles{ false };
static std::mutex g_busyMx;
static std::string g_busyText;

static void StartTask(const std::string& text, std::function<void()> fn)
{
    if (g_busy.exchange(true)) return;
    { std::lock_guard<std::mutex> l(g_busyMx); g_busyText = text; }
    Log("> " + text);
    std::thread([fn]() {
        fn();
        DoCheck();
        g_refreshProfiles = true;
        g_busy = false;
    }).detach();
}

// ---------------------------------------------------------------- contas / perfis
static std::wstring WellKnownName(WELL_KNOWN_SID_TYPE t)
{
    BYTE sid[SECURITY_MAX_SID_SIZE]; DWORD sz = sizeof sid;
    if (!CreateWellKnownSid(t, nullptr, sid, &sz)) return L"";
    wchar_t name[256], dom[256]; DWORD n = 256, d = 256; SID_NAME_USE u;
    if (!LookupAccountSidW(nullptr, sid, name, &n, dom, &d, &u)) return L"";
    return name;
}
static std::wstring ComputerName() { wchar_t b[MAX_COMPUTERNAME_LENGTH + 1]; DWORD n = MAX_COMPUTERNAME_LENGTH + 1; GetComputerNameW(b, &n); return b; }
static std::wstring CurrentUser() { wchar_t b[257]; DWORD n = 257; GetUserNameW(b, &n); return b; }

static std::string NetErr(DWORD e)
{
    HMODULE h = (e >= 2100 && e <= 2999) ? LoadLibraryExW(L"netmsg.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE) : nullptr;
    LPWSTR msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS | (h ? FORMAT_MESSAGE_FROM_HMODULE : FORMAT_MESSAGE_FROM_SYSTEM),
                   h, e, 0, (LPWSTR)&msg, 0, nullptr);
    std::string s = msg ? W2U(msg) : (TR("erro ") + std::to_string(e));
    if (msg) LocalFree(msg);
    if (h) FreeLibrary(h);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    if (e == NERR_PasswordTooShort) s += TR(" (a senha não atende a politica do Windows: tente uma maior, com letras e números)");
    return s;
}

// ---------------------------------------------------------------- lista de processos (NtQuerySystemInformation)
struct ProcInfo { DWORD pid, ppid, session; std::wstring name; ULONGLONG privWS; LONGLONG create, cpu; };

// Layout x64 de SYSTEM_PROCESS_INFORMATION (so os campos usados).
struct SpiHead
{
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
    ULONG HardFaultCount;
    ULONG NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime, UserTime, KernelTime;
    USHORT NameLength, NameMaxLength; PWSTR NameBuffer;
    LONG BasePriority;
    HANDLE UniqueProcessId;
    HANDLE InheritedFromUniqueProcessId;
    ULONG HandleCount;
    ULONG SessionId;
};

static std::vector<ProcInfo> SnapshotProcesses()
{
    typedef LONG(NTAPI * NtQSI)(ULONG, PVOID, ULONG, PULONG);
    static NtQSI q = (NtQSI)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    std::vector<ProcInfo> out;
    if (!q) return out;
    std::vector<BYTE> buf(1 << 20);
    ULONG need = 0;
    LONG st;
    while ((st = q(5 /*SystemProcessInformation*/, buf.data(), (ULONG)buf.size(), &need)) == (LONG)0xC0000004)
        buf.resize(need + (1 << 16));
    if (st < 0) return out;
    for (size_t off = 0;;)
    {
        const SpiHead* e = (const SpiHead*)(buf.data() + off);
        ProcInfo p;
        p.pid = (DWORD)(ULONG_PTR)e->UniqueProcessId;
        p.ppid = (DWORD)(ULONG_PTR)e->InheritedFromUniqueProcessId;
        p.session = e->SessionId;
        p.privWS = (ULONGLONG)e->WorkingSetPrivateSize.QuadPart;
        p.create = e->CreateTime.QuadPart;
        p.cpu = e->UserTime.QuadPart + e->KernelTime.QuadPart;
        if (e->NameBuffer && e->NameLength) p.name = Lower(std::wstring(e->NameBuffer, e->NameLength / 2));
        out.push_back(p);
        if (!e->NextEntryOffset) break;
        off += e->NextEntryOffset;
    }
    return out;
}

#include "metricas.h"
#include "programas.h"

struct Profile
{
    std::wstring name;
    std::string nameU;
    bool admin = false, disabled = false, savedPw = false, isMe = false;
    int state = 0;            // 0 sem sessão, 1 ativa (conectada), 2 desconectada
    DWORD session = 0;
    int res = 0;
    bool som = false;
    bool leve = true, otimizado = false;
    bool mexido = false;       // modo leve desligado, mas os ajustes ainda estao na conta
    std::wstring path;         // pasta do perfil ("" = nunca foi aberto)
    LONGLONG logon = 0;        // quando entrou (FILETIME)
    bool boot = false;         // abre junto com o PC
    std::vector<Prog> progs;   // programas que abrem ao entrar
    bool viewerOpen = false;   // janela do perfil (RdpViewer) aberta
    bool viewerVisible = false; // ... e na tela (nao escondida/minimizada)
    int num = 0;               // RDP 1, RDP 2... (ordem da lista)
};
static std::vector<Profile> g_profiles;
static const char* RES_LIST[] = { "1920x1080", "1600x900", "1366x768", "1280x720", "2560x1440" };
static const int RES_N = 5;

static int ResIndex(const std::wstring& s) { for (int i = 0; i < RES_N; i++) if (U2W(RES_LIST[i]) == s) return i; return 0; }

static std::wstring ViewerKey(const std::wstring& name) { return L"Local\\EasyRdpViewer_" + Lower(name); }
static bool ViewerRunning(const std::wstring& name)
{
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, ViewerKey(name).c_str());
    if (!h) return false;
    CloseHandle(h);
    return true;
}
// sinal "_mostrar" ou "_sair" para a janela do perfil
static bool SignalViewer(const std::wstring& name, const wchar_t* what)
{
    HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, (ViewerKey(name) + what).c_str());
    if (!h) return false;
    SetEvent(h);
    CloseHandle(h);
    return true;
}

static std::vector<std::wstring> SplitOrder(const std::wstring& s)
{
    std::vector<std::wstring> v; std::wstring cur;
    for (wchar_t c : s) { if (c == L',') { if (!cur.empty()) v.push_back(cur); cur.clear(); } else if (c != L' ') cur += c; }
    if (!cur.empty()) v.push_back(cur);
    return v;
}

// salva a ordem (nomes em minusculo separados por virgula); as janelas dos perfis leem daqui o numero delas
static void SaveOrder(const std::vector<Profile>& list)
{
    std::wstring s;
    for (auto& p : list) { if (!s.empty()) s += L","; s += Lower(p.name); }
    if (IniGet(L"app", L"ordem", L"") != s) IniSet(L"app", L"ordem", s);
}

static void ApplyOrder(std::vector<Profile>& list)
{
    auto ord = SplitOrder(IniGet(L"app", L"ordem", L""));
    auto rank = [&](const Profile& p) { auto it = std::find(ord.begin(), ord.end(), Lower(p.name)); return it == ord.end() ? 100000 : (int)(it - ord.begin()); };
    std::stable_sort(list.begin(), list.end(), [&](const Profile& a, const Profile& b) {
        int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : Lower(a.name) < Lower(b.name);
    });
    for (size_t i = 0; i < list.size(); i++) list[i].num = (int)i + 1;
}

static std::string AccountSid(const std::wstring& name);
static std::wstring ProfilePath(const std::string& sid);

#ifdef EASYRDP_DEMO
#include "../testes/demo.h"
#else
static void RefreshProfiles()
{
    std::vector<Profile> list;
    std::wstring rdGroup = WellKnownName(WinBuiltinRemoteDesktopUsersSid);
    std::wstring adGroup = Lower(WellKnownName(WinBuiltinAdministratorsSid));
    std::wstring pc = Lower(ComputerName()), me = Lower(CurrentUser());

    LOCALGROUP_MEMBERS_INFO_3* mem = nullptr; DWORD read = 0, total = 0;
    if (NetLocalGroupGetMembers(nullptr, rdGroup.c_str(), 3, (LPBYTE*)&mem, MAX_PREFERRED_LENGTH, &read, &total, nullptr) == NERR_Success && mem)
    {
        for (DWORD i = 0; i < read; i++)
        {
            std::wstring full = mem[i].lgrmi3_domainandname;
            size_t bs = full.find(L'\\');
            if (bs == std::wstring::npos || Lower(full.substr(0, bs)) != pc) continue;   // só contas locais
            Profile p;
            p.name = full.substr(bs + 1);
            p.nameU = W2U(p.name);
            p.isMe = Lower(p.name) == me;

            USER_INFO_1* ui = nullptr;
            if (NetUserGetInfo(nullptr, p.name.c_str(), 1, (LPBYTE*)&ui) == NERR_Success && ui)
            {
                p.disabled = (ui->usri1_flags & UF_ACCOUNTDISABLE) != 0;
                NetApiBufferFree(ui);
            }
            LOCALGROUP_USERS_INFO_0* g = nullptr; DWORD gr = 0, gt = 0;
            if (NetUserGetLocalGroups(nullptr, p.name.c_str(), 0, LG_INCLUDE_INDIRECT, (LPBYTE*)&g, MAX_PREFERRED_LENGTH, &gr, &gt) == NERR_Success && g)
            {
                for (DWORD k = 0; k < gr; k++) if (Lower(g[k].lgrui0_name) == adGroup) p.admin = true;
                NetApiBufferFree(g);
            }
            p.savedPw = FileExists(PwFile(p.name));
            p.res = ResIndex(IniGet(L"perfil." + Lower(p.name), L"res", L"1920x1080"));
            p.som = IniGet(L"perfil." + Lower(p.name), L"som", L"0") == L"1";
            p.leve = IniGet(L"perfil." + Lower(p.name), L"leve", L"1") == L"1";
            {
                std::wstring o = IniGet(L"perfil." + Lower(p.name), L"otimizado", L"0");
                p.otimizado = o == OPT_VER;
                p.mexido = !p.leve && o != L"0";
            }
            p.boot = IniGet(L"perfil." + Lower(p.name), L"boot", L"0") == L"1";
            p.progs = LoadProgs(p.name);
            if (!p.isMe)
            {
                std::string sid = AccountSid(p.name);
                if (!sid.empty()) p.path = ProfilePath(sid);
                DiskTrack(p.name, p.path);
            }
            p.viewerOpen = ViewerRunning(p.name);
            if (p.viewerOpen)
                if (HANDLE ev = OpenEventW(SYNCHRONIZE, FALSE, (ViewerKey(p.name) + L"_visivel").c_str()))
                { p.viewerVisible = WaitForSingleObject(ev, 0) == WAIT_OBJECT_0; CloseHandle(ev); }
            list.push_back(p);
        }
        NetApiBufferFree(mem);
    }

    WTS_SESSION_INFOW* ss = nullptr; DWORD sc = 0;
    if (WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &ss, &sc))
    {
        for (DWORD i = 0; i < sc; i++)
        {
            LPWSTR un = nullptr; DWORD bytes = 0;
            if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, ss[i].SessionId, WTSUserName, &un, &bytes) || !un) continue;
            std::wstring u = Lower(un);
            WTSFreeMemory(un);
            for (auto& p : list)
                if (Lower(p.name) == u && (ss[i].State == WTSActive || ss[i].State == WTSDisconnected))
                {
                    p.state = ss[i].State == WTSActive ? 1 : 2;
                    p.session = ss[i].SessionId;
                    WTSINFOW* wi = nullptr; DWORD wb = 0;
                    if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, ss[i].SessionId, WTSSessionInfo, (LPWSTR*)&wi, &wb) && wi)
                    { if (wb >= sizeof(WTSINFOW)) p.logon = wi->LogonTime.QuadPart; WTSFreeMemory(wi); }
                }
        }
        WTSFreeMemory(ss);
    }

    ApplyOrder(list);
    SaveOrder(list);
    g_profiles = list;
}
#endif

// programas escolhidos que ainda nao viraram atalho no perfil, ou que mudaram de pasta (atualizacao do Roblox)
static void MaybeSyncPrograms()
{
    static double nextHeal = 0; double now = GetTickCount64() / 1000.0;
    bool heal = now >= nextHeal; if (heal) nextHeal = now + 60;
    for (auto& p : g_profiles)
    {
        if (p.isMe || p.path.empty()) continue;
        if (heal)
        {
            bool ch = false; for (auto& g : p.progs) if (HealProg(g)) ch = true;
            if (ch) SaveProgs(p.name, p.progs);
        }
        static std::map<std::wstring, double> lastTry;
        if (IniGet(L"perfil." + Lower(p.name), L"progok", L"1") == L"0" && now - lastTry[p.name] > 10) { lastTry[p.name] = now; SyncStartup(p.name, p.path); }
    }
}

static bool ValidName(const std::string& n, std::string& err)
{
    if (n.empty()) { err = TR("Digite um nome."); return false; }
    if (n.size() > 20) { err = TR("Nome muito grande (máximo 20 letras)."); return false; }
    for (char c : n)
        if (strchr("\"/\\[]:;|=,+*?<>@ ", c) || (unsigned char)c < 32) { err = TR("Use só letras, números, - e _ no nome."); return false; }
    if (Lower(U2W(n)) == Lower(ComputerName())) { err = TR("O nome não pode ser igual ao nome do PC."); return false; }
    return true;
}

static bool CreateProfile(const std::string& nameU, const std::string& pwU, std::string& err)
{
    std::wstring name = U2W(nameU), pw = U2W(pwU);
    USER_INFO_1 ui{};
    ui.usri1_name = (LPWSTR)name.c_str();
    ui.usri1_password = (LPWSTR)pw.c_str();
    ui.usri1_priv = USER_PRIV_USER;
    ui.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    ui.usri1_comment = (LPWSTR)L"Criado pelo EasyRdpManager";
    DWORD parm = 0;
    NET_API_STATUS st = NetUserAdd(nullptr, 1, (LPBYTE)&ui, &parm);
    SecureZeroMemory(&pw[0], pw.size() * sizeof(wchar_t));
    if (st != NERR_Success) { err = NetErr(st); return false; }

    LOCALGROUP_MEMBERS_INFO_3 m{ (LPWSTR)name.c_str() };
    std::wstring users = WellKnownName(WinBuiltinUsersSid), rd = WellKnownName(WinBuiltinRemoteDesktopUsersSid);
    NetLocalGroupAddMembers(nullptr, users.c_str(), 3, (LPBYTE)&m, 1);
    st = NetLocalGroupAddMembers(nullptr, rd.c_str(), 3, (LPBYTE)&m, 1);
    if (st != NERR_Success && st != ERROR_MEMBER_IN_ALIAS) { err = TR("Conta criada, mas não consegui liberar o RDP: ") + NetErr(st); return false; }
    return true;
}

static bool SetAccountPassword(const std::wstring& name, const std::string& pwU, std::string& err)
{
    std::wstring pw = U2W(pwU);
    USER_INFO_1003 i{ (LPWSTR)pw.c_str() };
    NET_API_STATUS st = NetUserSetInfo(nullptr, name.c_str(), 1003, (LPBYTE)&i, nullptr);
    SecureZeroMemory(&pw[0], pw.size() * sizeof(wchar_t));
    if (st != NERR_Success) { err = NetErr(st); return false; }
    return true;
}

static std::string AccountSid(const std::wstring& name)
{
    BYTE sid[SECURITY_MAX_SID_SIZE]; DWORD sz = sizeof sid; wchar_t dom[256]; DWORD d = 256; SID_NAME_USE u;
    std::wstring q = ComputerName() + L"\\" + name;
    if (!LookupAccountNameW(nullptr, q.c_str(), sid, &sz, dom, &d, &u)) return "";
    LPWSTR s = nullptr;
    if (!ConvertSidToStringSidW(sid, &s)) return "";
    std::string r = W2U(s); LocalFree(s);
    return r;
}

// ---------------------------------------------------------------- visualizador embutido
static bool ExtractViewer()
{
    HRSRC r = FindResourceW(nullptr, L"VIEWER", RT_RCDATA);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    DWORD size = SizeofResource(nullptr, r);
    const void* data = LockResource(g);
    std::wstring path = ViewerExe();

    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE)
    {
        std::vector<char> cur(GetFileSize(f, nullptr));
        DWORD rd = 0; ReadFile(f, cur.data(), (DWORD)cur.size(), &rd, nullptr); CloseHandle(f);
        if (cur.size() == size && memcmp(cur.data(), data, size) == 0) return true;
    }
    f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return FileExists(path);   // em uso: mantem o atual
    DWORD w = 0; WriteFile(f, data, size, &w, nullptr); CloseHandle(f);
    return w == size;
}

static void OpenViewer(const Profile& p, bool hidden = false)
{
    if (!ExtractViewer()) { Log(TR("ERRO: não consegui preparar o visualizador.")); return; }
    std::wstring cmd = L"\"" + ViewerExe() + L"\" --user \"" + p.name + L"\" --res " + U2W(RES_LIST[p.res]) + L" --som " + (p.som ? L"1" : L"0") + L" --leve " + (p.leve ? L"1" : L"0") + (hidden ? L" --escondido 1" : L"") + (IsPt() ? L" --idioma pt" : L" --idioma en");
    STARTUPINFOW si{ sizeof(si) }; PROCESS_INFORMATION pi{};
    std::vector<wchar_t> b(cmd.begin(), cmd.end()); b.push_back(0);
    if (CreateProcessW(nullptr, b.data(), nullptr, nullptr, FALSE, 0, nullptr, AppDir().c_str(), &si, &pi))
    { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); Log(TR("Abrindo o perfil ") + p.nameU); }
    else Log(TR("ERRO ao abrir o visualizador: ") + NetErr(GetLastError()));
}

// ---------------------------------------------------------------- senha do app BeeMacro antigo -> formato novo
static void MigrateOldPasswords()
{
    wchar_t la[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, la);
    std::wstring old = std::wstring(la) + L"\\BeeMacro\\senha.dat";
    if (!FileExists(old) || FileExists(PwFile(L"BeeMacro"))) return;
    USER_INFO_0* ui = nullptr;
    if (NetUserGetInfo(nullptr, L"BeeMacro", 0, (LPBYTE*)&ui) != NERR_Success) return;
    NetApiBufferFree(ui);
    HANDLE f = CreateFileW(old.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::vector<BYTE> data(GetFileSize(f, nullptr)); DWORD rd = 0;
    ReadFile(f, data.data(), (DWORD)data.size(), &rd, nullptr); CloseHandle(f);
    static const char ent[] = "BeeMacro-RDP-local";
    DATA_BLOB in{ rd, data.data() }, e{ (DWORD)(sizeof(ent) - 1), (BYTE*)ent }, out{};
    if (!CryptUnprotectData(&in, nullptr, &e, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    std::string pw((char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData);
    if (SavePassword(L"BeeMacro", pw)) Log(TR("Senha salva do app BeeMacro antigo importada."));
    SecureZeroMemory(&pw[0], pw.size());
}

// ---------------------------------------------------------------- modo leve: ajustes dentro da conta do perfil
static std::wstring ProfilePath(const std::string& sid)
{
    std::wstring key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\" + U2W(sid);
    wchar_t b[MAX_PATH * 2]; DWORD sz = sizeof b;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"ProfileImagePath", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, b, &sz) != ERROR_SUCCESS) return L"";
    return b;
}

static void MaybeOptimize()
{
    if (g_busy) return;
    static std::map<std::wstring, double> lastTry;
    double now = ImGui::GetTime();
    for (auto& p : g_profiles)
    {
        if (p.disabled || p.isMe || p.admin) continue;
        if (p.leve ? p.otimizado : !p.mexido) continue;
        bool on = p.leve;
        auto it = lastTry.find(p.name + (on ? L"+" : L"-"));
        if (it != lastTry.end() && now - it->second < 120) continue;
        lastTry[p.name + (on ? L"+" : L"-")] = now;
        std::string sid = AccountSid(p.name);
        if (sid.empty()) continue;
        std::wstring path = ProfilePath(sid);
        if (path.empty()) continue;               // perfil nunca foi aberto: tenta depois
        std::string pathU = W2U(path);
        for (size_t i = 0; (i = pathU.find('\'', i)) != std::string::npos; i += 2) pathU.insert(i, "'");
        std::wstring name = p.name;
        StartTask(on ? TR("Deixando o perfil ") + p.nameU + TR(" mais leve") : TR("Tirando o modo leve de ") + p.nameU, [name, sid, pathU, on] {
            std::string out;
            RunPS("$sid = '" + sid + "'\n$profilePath = '" + pathU + "'\n$on = " + (on ? "$true" : "$false") + "\n" + PS_LIGHT, &out, true);
            if (out.find("light=ok") != std::string::npos) IniSet(L"perfil." + Lower(name), L"otimizado", on ? OPT_VER : L"0");
        });
        return;
    }
}

// ---------------------------------------------------------------- limpeza: fecha o que e inutil DENTRO das sessoes dos perfis
// Lista fixa. Nunca mexe na sessao de quem esta usando o Manager. Fecha tambem os processos filhos
// (ex: WebView da Pesquisa), mas nao os de outros programas (o WebView do Revolution Macro fica).
static const wchar_t* JUNK[] = {
    L"widgetboard.exe", L"widgetservice.exe", L"widgets.exe", L"microsoftstartfeedprovider.exe",
    L"searchhost.exe", L"crossdeviceresume.exe", L"crossdeviceservice.exe", L"phoneexperiencehost.exe",
    L"yourphone.exe", L"onedrive.exe", L"xboxpcappft.exe", L"gamebarpresencewriter.exe", L"gamebar.exe",
    L"icue.exe", L"cloudflare warp.exe", L"msi.terminalserver.exe", L"copilot.exe", L"ms-teams.exe", L"msteams.exe",
};

static void CleanProfileSessions()
{
#ifdef EASYRDP_DEMO
    return;
#endif
    DWORD mySession = 0; ProcessIdToSessionId(GetCurrentProcessId(), &mySession);
    std::vector<DWORD> sessions;
    for (auto& p : g_profiles)
        if (p.leve && p.state && !p.isMe && !p.admin && p.session != mySession && p.session != 0) sessions.push_back(p.session);
    if (sessions.empty()) return;

    auto procs = SnapshotProcesses();
    std::map<DWORD, const ProcInfo*> byPid;
    for (auto& pr : procs) byPid[pr.pid] = &pr;
    auto isJunk = [](const std::wstring& n) { for (auto j : JUNK) if (n == j) return true; return false; };

    std::map<std::wstring, int> killed;
    double freed = 0;
    for (auto& pr : procs)
    {
        if (std::find(sessions.begin(), sessions.end(), pr.session) == sessions.end()) continue;
        // ele mesmo e lixo, ou algum "pai" dele (ate 4 niveis, mesma sessao) e lixo
        bool junk = isJunk(pr.name);
        const ProcInfo* cur = &pr;
        for (int d = 0; d < 4 && !junk; d++)
        {
            auto it = byPid.find(cur->ppid);
            if (it == byPid.end() || it->second->session != pr.session) break;
            cur = it->second;
            junk = isJunk(cur->name);
        }
        if (!junk) continue;
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pr.pid);
        if (!h) continue;
        if (TerminateProcess(h, 0)) { killed[pr.name]++; freed += pr.privWS / (1024.0 * 1024.0); }
        CloseHandle(h);
    }
    if (!killed.empty())
    {
        std::string s;
        for (auto& k : killed) { if (!s.empty()) s += ", "; s += W2U(k.first); if (k.second > 1) s += " x" + std::to_string(k.second); }
        char mb[32]; snprintf(mb, sizeof mb, TR(" (~%.0f MB liberados)"), freed);
        Log(TR("Modo leve: fechado nos perfis: ") + s + mb);
    }
}

// ---------------------------------------------------------------- registro (mstsc comum minimizado)
static const wchar_t* TSC_KEY = L"Software\\Microsoft\\Terminal Server Client";
static bool MinimizeFixOn()
{
    DWORD v = 0, sz = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, TSC_KEY, L"RemoteDesktop_SuppressWhenMinimized", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS && v == 2;
}
static void SetMinimizeFix(bool on)
{
    if (on) { DWORD v = 2; RegSetKeyValueW(HKEY_CURRENT_USER, TSC_KEY, L"RemoteDesktop_SuppressWhenMinimized", REG_DWORD, &v, sizeof v); }
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, TSC_KEY, L"RemoteDesktop_SuppressWhenMinimized");
}

// ================================================================ UI
static ImFont* g_fUI = nullptr;
static ImFont* g_fBold = nullptr;
static ImFont* g_fTitle = nullptr;
static ImFont* g_fIconBig = nullptr;
static ImFont* g_fMono = nullptr;
static float g_scale = 1.0f;
static float S(float v) { return v * g_scale; }

static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static HWND g_hwnd = nullptr;

enum Page { P_HOME, P_PROFILES, P_MONITOR, P_SETTINGS, P_LOG };
static Page g_page = P_HOME;

static void TextColored(ImU32 c, const char* t) { ImGui::PushStyleColor(ImGuiCol_Text, c); ImGui::TextUnformatted(t); ImGui::PopStyleColor(); }
static void TextWrappedColored(ImU32 c, const char* t) { ImGui::PushStyleColor(ImGuiCol_Text, c); ImGui::PushTextWrapPos(0); ImGui::TextUnformatted(t); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); }

static bool Btn(const char* label, ImU32 bg, ImU32 hov, ImU32 fg, ImVec2 size = ImVec2(0, 0), bool enabled = true)
{
    if (size.y == 0) size.y = S(36);
    ImGui::BeginDisabled(!enabled);
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, hov);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(16), S(8)));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    return r;
}
static bool Primary(const char* l, ImVec2 s = ImVec2(0, 0), bool en = true) { return Btn(l, C_ACCENT, C_ACCENT2, IM_COL32(255, 255, 255, 255), s, en); }
static bool Secondary(const char* l, ImVec2 s = ImVec2(0, 0), bool en = true) { return Btn(l, C_CARD2, IM_COL32(40, 45, 56, 255), C_TEXT, s, en); }
static bool Danger(const char* l, ImVec2 s = ImVec2(0, 0), bool en = true) { return Btn(l, IM_COL32(58, 30, 34, 255), IM_COL32(84, 36, 42, 255), C_RED, s, en); }

static bool IconBtn(const char* icon, const char* id, const char* tip, ImU32 fg = C_MUTED, bool enabled = true)
{
    ImGui::PushID(id);
    ImGui::BeginDisabled(!enabled);
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, C_CARD2);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, C_BORDER);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    bool r = ImGui::Button(icon, ImVec2(S(36), S(36)));
    ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
    ImGui::PopID();
    return r;
}

static bool Toggle(const char* id, bool v, bool enabled = true)
{
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = S(22), w = S(40);
    ImGui::BeginDisabled(!enabled);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 bg = v ? C_ACCENT : IM_COL32(52, 57, 68, 255);
    if (!enabled) bg = Alpha(bg, 110);
    dl->AddRectFilled(p, p + ImVec2(w, h), bg, h * 0.5f);
    float r = h * 0.5f - S(3);
    dl->AddCircleFilled(ImVec2(v ? p.x + w - h * 0.5f : p.x + h * 0.5f, p.y + h * 0.5f), r, IM_COL32(255, 255, 255, enabled ? 255 : 150), 24);
    return clicked;
}

static bool Check(const char* l, bool* v)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(3), S(3)));
    bool r = ImGui::Checkbox(l, v);
    ImGui::PopStyleVar();
    return r;
}

static void Pill(const char* text, ImU32 col)
{
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 sz(ts.x + S(16), ts.y + S(4));
    ImGui::GetWindowDrawList()->AddRectFilled(p, p + sz, Alpha(col, 38), sz.y * 0.5f);
    ImGui::GetWindowDrawList()->AddText(p + ImVec2(S(8), S(2)), col, text);
    ImGui::Dummy(sz);
}

static void Spinner(float radius, ImU32 col)
{
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 c = p + ImVec2(radius, radius);
    float t = (float)ImGui::GetTime() * 6.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PathClear();
    for (int i = 0; i <= 24; i++)
    {
        float a = t + (float)i / 24.0f * 4.2f;
        dl->PathLineTo(ImVec2(c.x + cosf(a) * radius, c.y + sinf(a) * radius));
    }
    dl->PathStroke(col, 0, S(2.5f));
    ImGui::Dummy(ImVec2(radius * 2, radius * 2));
}

static bool BeginCard(const char* id, float height = 0, bool hi = false)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, hi ? C_CARD2 : C_CARD);
    ImGui::PushStyleColor(ImGuiCol_Border, hi ? Alpha(C_ACCENT, 160) : C_BORDER);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(16)));
    ImGuiChildFlags f = ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding;
    if (height <= 0) f |= ImGuiChildFlags_AutoResizeY;
    return ImGui::BeginChild(id, ImVec2(0, height > 0 ? height : 0), f, ImGuiWindowFlags_NoScrollbar);
}
static void EndCard() { ImGui::EndChild(); ImGui::PopStyleVar(2); ImGui::PopStyleColor(2); }

static void PageHeader(const char* title, const char* sub)
{
    ImGui::PushFont(g_fTitle); ImGui::TextUnformatted(title); ImGui::PopFont();
    if (sub && *sub) TextColored(C_MUTED, sub);
    ImGui::Dummy(ImVec2(0, S(10)));
}

static float RightAlign(float width) { float x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width; return x; }

// ---------------------------------------------------------------- modais
struct ConfirmBox
{
    bool open = false;
    std::string title, text, button;
    bool danger = false;
    std::function<void()> action;
};
static ConfirmBox g_confirm;
static void AskConfirm(const std::string& title, const std::string& text, const std::string& button, bool danger, std::function<void()> act)
{
    g_confirm.open = true; g_confirm.title = title; g_confirm.text = text; g_confirm.button = button; g_confirm.danger = danger; g_confirm.action = act;
}

static bool g_newOpen = false;
static char g_nName[32] = "", g_nPw[128] = "", g_nPw2[128] = "";
static bool g_nSave = true, g_nSom = false, g_nLeve = true;
static bool g_eLeve = true;
static int g_nRes = 0;
static std::string g_nErr;

static bool g_editOpen = false;
static std::wstring g_editName;
static int g_eRes = 0; static bool g_eSom = false;
static char g_ePw[128] = "", g_ePw2[128] = "";
static bool g_eSave = true;
static std::string g_eMsg; static bool g_eMsgOk = false;

static bool g_delOpen = false;
static std::wstring g_delName;
static bool g_delFiles = true;

static void Wipe(char* b, size_t n) { SecureZeroMemory(b, n); }

static void ModalStyleBegin()
{
    ImGui::PushStyleColor(ImGuiCol_PopupBg, C_CARD);
    ImGui::PushStyleColor(ImGuiCol_Border, C_BORDER);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 150));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(24), S(22)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, S(14));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(10), S(10)));
}
static void ModalStyleEnd() { ImGui::PopStyleVar(3); ImGui::PopStyleColor(3); }

static void CenterNext(float w)
{
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(w), 0), ImGuiCond_Always);
}

static void FieldLabel(const char* t) { ImGui::PushFont(g_fBold); ImGui::TextUnformatted(t); ImGui::PopFont(); }

// Fecha o popup ao clicar fora dele ou apertar Esc (menos quando uma lista/combo esta aberta por cima).
static bool DismissModal()
{
    if (ImGui::IsWindowAppearing()) return false;
    if (GImGui->OpenPopupStack.Size > 1) return false;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) return true;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImVec2 a = ImGui::GetWindowPos(), b = a + ImGui::GetWindowSize(), m = ImGui::GetMousePos();
        if (m.x < a.x || m.y < a.y || m.x > b.x || m.y > b.y) return true;
    }
    return false;
}

// ---- pedir senha antes de abrir um perfil sem senha salva
static bool g_pwOpen = false;
static std::wstring g_pwName;
static char g_pwBuf[128] = "";
static bool g_pwSave = true;
static std::string g_pwErr;

static bool CheckPassword(const std::wstring& user, const std::string& pwU, std::string& err)
{
    std::wstring pw = U2W(pwU);
    HANDLE tok = nullptr;
    BOOL ok = LogonUserW(user.c_str(), L".", pw.c_str(), LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &tok);
    DWORD e = GetLastError();
    SecureZeroMemory(&pw[0], pw.size() * sizeof(wchar_t));
    if (ok) { CloseHandle(tok); return true; }
    if (e == ERROR_LOGON_FAILURE) err = TR("Senha errada.");
    else if (e == ERROR_ACCOUNT_RESTRICTION) err = TR("A conta não aceita essa senha (senha vazia não funciona no RDP).");
    else if (e == ERROR_ACCOUNT_DISABLED) err = TR("Essa conta está desativada.");
    else err = NetErr(e);
    return false;
}

static std::wstring PhotoFile(const std::wstring& user);
#include "perfis.h"

// ---- abrir varios em ordem, um de cada vez
struct OpenReq { std::wstring name; bool hidden; double gap; };
static std::vector<OpenReq> g_openQueue;
static void QueueOpenAll(bool boot)
{
    for (auto& p : g_profiles)
        if (!p.viewerOpen && p.savedPw && !p.disabled && !p.isMe && (!boot || p.boot)) g_openQueue.push_back({ p.name, true, boot ? 8.0 : 3.0 });
}
static void TickOpenQueue()
{
    static double next = 0, since = 0, lastCheck = 0;
    if (g_openQueue.empty()) { since = 0; return; }
    double now = GetTickCount64() / 1000.0;
    if (!since) since = now;
    if (now < next) return;
    SysStatus st; { std::lock_guard<std::mutex> l(g_stMx); st = g_status; }
    if (!st.Ready())       // PC acabou de ligar: o servico de RDP ainda pode estar subindo
    {
        if (now - since > 180) { Log(TR("ERRO: o RDP não ficou pronto, não abri os perfis.")); g_openQueue.clear(); return; }
        if (now - lastCheck > 5 && !g_busy) { lastCheck = now; QuickCheck(); }
        return;
    }
    OpenReq q = g_openQueue.front(); g_openQueue.erase(g_openQueue.begin());
    for (auto& p : g_profiles) if (p.name == q.name && !ViewerRunning(p.name)) { OpenViewer(p, q.hidden); next = now + q.gap; g_refreshProfiles = true; }
    since = now;
}
static void OpenOrAsk(Profile& p)
{
    if (p.savedPw || p.state == 1) OpenViewer(p);
    else { g_pwName = p.name; Wipe(g_pwBuf, sizeof g_pwBuf); g_pwSave = true; g_pwErr.clear(); g_pwOpen = true; }
}

// ---- abrir junto com o Windows: so existe enquanto algum perfil estiver marcado
static void SyncBootTask()
{
    static std::atomic<bool> running{ false };
    bool any = false; for (auto& p : g_profiles) if (p.boot) any = true;
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cur = IniGet(L"app", L"boot_exe", L"");
    if (any ? Lower(cur) == Lower(exe) : cur.empty()) return;
    if (running.exchange(true)) return;
    std::string ex = W2U(exe);
    for (size_t i = 0; (i = ex.find('\'', i)) != std::string::npos; i += 2) ex.insert(i, "'");
    std::thread([any, ex] {
        std::string out;
        RunPS(any ? "$exe = '" + ex + "'; $usr = [Security.Principal.WindowsIdentity]::GetCurrent().Name\n" + PS_BOOT_ON : std::string(PS_BOOT_OFF), &out, true);
        if (!any) IniSet(L"app", L"boot_exe", L"");
        else if (out.find("boot=ok") != std::string::npos) IniSet(L"app", L"boot_exe", U2W(ex));
        else Sleep(30000);      // deu errado: espera antes de tentar de novo
        running = false;
    }).detach();
}

static void DrawAvatar(ImVec2 c, float R, const std::wstring& name, const std::string& nameU);
static void PickPhoto(const std::wstring& user);
static void RemovePhoto(const std::wstring& user);
static void ForgetPhotoCache(const std::wstring& user);
#include "modais.h"

static void DrawModals()
{
    // ---- confirmacao generica
    if (g_confirm.open) { ImGui::OpenPopup("##confirm"); g_confirm.open = false; }
    ModalStyleBegin();
    CenterNext(440);
    if (ImGui::BeginPopupModal("##confirm", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        if (DismissModal()) ImGui::CloseCurrentPopup();
        ImGui::PushFont(g_fBold); ImGui::TextUnformatted(g_confirm.title.c_str()); ImGui::PopFont();
        TextWrappedColored(C_MUTED, g_confirm.text.c_str());
        ImGui::Dummy(ImVec2(0, S(6)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw * 2 + S(10)));
        if (Secondary(TR("Cancelar"), ImVec2(bw, 0))) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        bool go = g_confirm.danger ? Danger(g_confirm.button.c_str(), ImVec2(bw, 0)) : Primary(g_confirm.button.c_str(), ImVec2(bw, 0));
        if (go) { if (g_confirm.action) g_confirm.action(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    ModalStyleEnd();

    // ---- novo perfil
    if (g_newOpen) { ImGui::OpenPopup("##novo"); g_newOpen = false; }
    ModalStyleBegin();
    CenterNext(460);
    if (ImGui::BeginPopupModal("##novo", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::PushFont(g_fTitle); ImGui::TextUnformatted(TR("Novo perfil")); ImGui::PopFont();
        TextWrappedColored(C_MUTED, TR("Cria uma conta nova no Windows."));
        ImGui::Dummy(ImVec2(0, S(4)));
        ImGui::PushItemWidth(-1);
        FieldLabel(TR("Nome"));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##nome", TR("ex: Macro1"), g_nName, sizeof g_nName, ImGuiInputTextFlags_CharsNoBlank);
        FieldLabel(TR("Senha"));
        ImGui::InputTextWithHint("##pw", TR("senha da conta"), g_nPw, sizeof g_nPw, ImGuiInputTextFlags_Password);
        ImGui::InputTextWithHint("##pw2", TR("repita a senha"), g_nPw2, sizeof g_nPw2, ImGuiInputTextFlags_Password);
        FieldLabel(TR("Resolução da tela do perfil"));
        ImGui::Combo("##res", &g_nRes, RES_LIST, RES_N);
        ImGui::PopItemWidth();
        Check(TR("Lembrar a senha"), &g_nSave);
        Check(TR("Som"), &g_nSom);
        Check(TR("Modo leve (menos RAM)"), &g_nLeve);
        if (!g_nErr.empty()) TextWrappedColored(C_RED, g_nErr.c_str());
        ImGui::Dummy(ImVec2(0, S(4)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw * 2 + S(10)));
        bool close = DismissModal();
        if (Secondary(TR("Cancelar"), ImVec2(bw, 0))) close = true;
        ImGui::SameLine();
        if (Primary(TR(I_ADD "  Criar"), ImVec2(bw, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::IsAnyItemActive()))
        {
            std::string err;
            std::string nm = g_nName;
            if (!ValidName(nm, err)) g_nErr = err;
            else if (strlen(g_nPw) < 4) g_nErr = TR("A senha precisa ter pelo menos 4 caracteres.");
            else if (strcmp(g_nPw, g_nPw2) != 0) g_nErr = TR("As senhas não são iguais.");
            else if (!CreateProfile(nm, g_nPw, err)) g_nErr = err;
            else
            {
                std::wstring w = U2W(nm), sec = L"perfil." + Lower(w);
                IniSet(sec, L"res", U2W(RES_LIST[g_nRes]));
                IniSet(sec, L"som", g_nSom ? L"1" : L"0");
                IniSet(sec, L"leve", g_nLeve ? L"1" : L"0");
                IniSet(sec, L"otimizado", L"0");
                if (g_nSave) SavePassword(w, g_nPw);
                Log(TR("Perfil criado: ") + nm);
                g_refreshProfiles = true;
                close = true;
            }
        }
        if (close)
        {
            Wipe(g_nPw, sizeof g_nPw); Wipe(g_nPw2, sizeof g_nPw2);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ModalStyleEnd();

    // ---- editar perfil
    if (g_editOpen) { ImGui::OpenPopup("##editar"); g_editOpen = false; }
    ModalStyleBegin();
    CenterNext(480);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, ImGui::GetMainViewport()->Size.y - S(12)));
    if (ImGui::BeginPopupModal("##editar", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        std::string nmU = W2U(g_editName);
        std::wstring sec = L"perfil." + Lower(g_editName);
        bool saved = FileExists(PwFile(g_editName));
        ImGui::PushFont(g_fTitle); ImGui::Text("%s", nmU.c_str()); ImGui::PopFont();
        TextColored(C_MUTED, TR("Configurações do perfil"));
        ImGui::Dummy(ImVec2(0, S(2)));

        FieldLabel(TR("Foto"));
        {
            float R = S(22);
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            DrawAvatar(p0 + ImVec2(R, R), R, g_editName, nmU);
            ImGui::Dummy(ImVec2(R * 2 + S(10), R * 2));
            ImGui::SameLine();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + R - S(16));
            if (Secondary(TR(I_FOLDER "  Escolher foto"))) PickPhoto(g_editName);
            if (FileExists(PhotoFile(g_editName)))
            {
                ImGui::SameLine();
                if (Secondary(TR(I_DELETE "  Tirar foto"))) RemovePhoto(g_editName);
            }
        }

        FieldLabel(TR("Resolução"));
        ImGui::PushItemWidth(-1);
        if (ImGui::Combo("##eres", &g_eRes, RES_LIST, RES_N)) IniSet(sec, L"res", U2W(RES_LIST[g_eRes]));
        ImGui::PopItemWidth();
        if (Check(TR("Som"), &g_eSom)) IniSet(sec, L"som", g_eSom ? L"1" : L"0");
        ImGui::SameLine(0, S(24));
        if (Check(TR("Modo leve (menos RAM)"), &g_eLeve)) { IniSet(sec, L"leve", g_eLeve ? L"1" : L"0"); if (g_eLeve) IniSet(sec, L"otimizado", L"0"); g_refreshProfiles = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Desliga coisas inúteis só dentro deste perfil."));
        if (g_eLeve)
        {
            bool done = IniGet(sec, L"otimizado", L"0") == OPT_VER;
            TextWrappedColored(done ? C_GREEN : C_AMBER, done ? TR(I_CHECK "  Aplicado.") : TR(I_INFO "  Aplica depois do primeiro login."));
        }
        TextWrappedColored(C_MUTED, TR("Vale na próxima vez que abrir."));

        ImGui::Separator();
        FieldLabel(TR("Senha salva"));
        if (saved)
        {
            TextColored(C_GREEN, TR(I_CHECK "  Senha salva neste PC (criptografada)"));
            if (Secondary(TR(I_DELETE "  Esquecer senha salva"))) { ForgetPassword(g_editName); g_eMsg = TR("Senha salva apagada."); g_eMsgOk = true; g_refreshProfiles = true; }
        }
        else TextColored(C_MUTED, TR("Nenhuma senha salva. O perfil vai pedir a senha ao conectar."));

        ImGui::Separator();
        FieldLabel(TR("Trocar a senha da conta"));
        ImGui::PushItemWidth(-1);
        ImGui::InputTextWithHint("##epw", TR("nova senha"), g_ePw, sizeof g_ePw, ImGuiInputTextFlags_Password);
        ImGui::InputTextWithHint("##epw2", TR("repita a nova senha"), g_ePw2, sizeof g_ePw2, ImGuiInputTextFlags_Password);
        ImGui::PopItemWidth();
        Check(TR("Lembrar a senha"), &g_eSave);
        if (Secondary(TR(I_KEY "  Trocar senha")))
        {
            std::string err;
            if (strlen(g_ePw) < 4) { g_eMsg = TR("A senha precisa ter pelo menos 4 caracteres."); g_eMsgOk = false; }
            else if (strcmp(g_ePw, g_ePw2) != 0) { g_eMsg = TR("As senhas não são iguais."); g_eMsgOk = false; }
            else if (!SetAccountPassword(g_editName, g_ePw, err)) { g_eMsg = err; g_eMsgOk = false; }
            else
            {
                if (g_eSave) SavePassword(g_editName, g_ePw); else ForgetPassword(g_editName);
                g_eMsg = TR("Senha trocada."); g_eMsgOk = true;
                Log(TR("Senha trocada: ") + nmU);
                Wipe(g_ePw, sizeof g_ePw); Wipe(g_ePw2, sizeof g_ePw2);
                g_refreshProfiles = true;
            }
        }
        if (!g_eMsg.empty()) TextWrappedColored(g_eMsgOk ? C_GREEN : C_RED, g_eMsg.c_str());
        ImGui::Dummy(ImVec2(0, S(4)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw));
        if (Primary(TR("Fechar"), ImVec2(bw, 0)) || DismissModal())
        {
            Wipe(g_ePw, sizeof g_ePw); Wipe(g_ePw2, sizeof g_ePw2);
            g_refreshProfiles = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ModalStyleEnd();

    // ---- excluir perfil
    if (g_delOpen) { ImGui::OpenPopup("##excluir"); g_delOpen = false; }
    ModalStyleBegin();
    CenterNext(460);
    if (ImGui::BeginPopupModal("##excluir", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        if (DismissModal()) ImGui::CloseCurrentPopup();
        std::string nmU = W2U(g_delName);
        ImGui::PushFont(g_fBold); ImGui::Text(TR("Excluir o perfil %s?"), nmU.c_str()); ImGui::PopFont();
        TextWrappedColored(C_MUTED, TR("Fecha o perfil e apaga a conta do Windows. Não dá para desfazer."));
        ULONGLONG dsz = DiskOf(g_delName);
        std::string dl = TR("Apagar todos os arquivos dele") + (dsz ? TR(" (libera ") + GbText(dsz) + ")" : std::string());
        Check(dl.c_str(), &g_delFiles);
        ImGui::Dummy(ImVec2(0, S(6)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw * 2 + S(10)));
        if (Secondary(TR("Cancelar"), ImVec2(bw, 0))) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (Danger(TR(I_DELETE "  Excluir"), ImVec2(bw, 0)))
        {
            std::wstring name = g_delName;
            bool files = g_delFiles;
            DWORD session = 0; bool hasSession = false;
            for (auto& p : g_profiles) if (p.name == name && p.state) { session = p.session; hasSession = true; }
            ForgetPhotoCache(name);
            StartTask(TR("Excluindo ") + nmU, [name, files, session, hasSession]() { DeleteProfileFully(name, files, session, hasSession); });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ModalStyleEnd();

    ModalClonar();
    ModalProgramas();

    // ---- senha antes de abrir
    if (g_pwOpen) { ImGui::OpenPopup("##senha"); g_pwOpen = false; }
    ModalStyleBegin();
    CenterNext(420);
    if (ImGui::BeginPopupModal("##senha", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        std::string nmU = W2U(g_pwName);
        bool close = DismissModal();
        ImGui::PushFont(g_fTitle); ImGui::Text(TR("Entrar em %s"), nmU.c_str()); ImGui::PopFont();
        TextWrappedColored(C_MUTED, TR("Digite a senha do perfil."));
        ImGui::PushItemWidth(-1);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputTextWithHint("##pwin", TR("senha"), g_pwBuf, sizeof g_pwBuf, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopItemWidth();
        Check(TR("Lembrar a senha"), &g_pwSave);
        if (!g_pwErr.empty()) TextWrappedColored(C_RED, g_pwErr.c_str());
        ImGui::Dummy(ImVec2(0, S(4)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw * 2 + S(10)));
        if (Secondary(TR("Cancelar"), ImVec2(bw, 0))) close = true;
        ImGui::SameLine();
        if (Primary(TR(I_PLAY "  Entrar"), ImVec2(bw, 0)) || enter)
        {
            std::string err;
            if (!g_pwBuf[0]) g_pwErr = TR("Digite a senha.");
            else if (!CheckPassword(g_pwName, g_pwBuf, err)) { g_pwErr = err; Wipe(g_pwBuf, sizeof g_pwBuf); ImGui::SetKeyboardFocusHere(-1); }
            else
            {
                if (g_pwSave) SavePassword(g_pwName, g_pwBuf);
                for (auto& p : g_profiles) if (p.name == g_pwName) { p.savedPw = g_pwSave; OpenViewer(p); }
                g_refreshProfiles = true;
                close = true;
            }
        }
        if (close) { Wipe(g_pwBuf, sizeof g_pwBuf); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    ModalStyleEnd();
}

// ---------------------------------------------------------------- animacoes
static float EaseOutCubic(float t) { t = ImClamp(t, 0.0f, 1.0f); return 1.0f - powf(1.0f - t, 3.0f); }
static float EaseOutBack(float t) { t = ImClamp(t, 0.0f, 1.0f); const float c1 = 1.70158f, c3 = c1 + 1.0f; return 1.0f + c3 * powf(t - 1.0f, 3.0f) + c1 * powf(t - 1.0f, 2.0f); }
static ImU32 MulA(ImU32 c, float a) { return Alpha(c, (int)(((c >> 24) & 255) * ImClamp(a, 0.0f, 1.0f))); }

static void SpinnerAt(ImVec2 c, float radius, ImU32 col, float thick)
{
    float t = (float)ImGui::GetTime() * 6.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PathClear();
    for (int i = 0; i <= 20; i++) { float a = t + (float)i / 20.0f * 4.0f; dl->PathLineTo(ImVec2(c.x + cosf(a) * radius, c.y + sinf(a) * radius)); }
    dl->PathStroke(col, 0, thick);
}

// Estado da animacao das verificacoes (calculado uma vez por frame em DrawUI)
static const int N_CHECKS = 8;
static const float CHECK_STEP = 0.30f;     // tempo entre um item e o proximo
static double g_revealT = -100;            // quando a revelacao comecou
static bool g_checking = true;             // verificando agora (todos girando)
static bool g_allRevealed = false;         // todos os itens ja apareceram
static bool g_navReady = false;            // menu lateral completo liberado
static double g_navT = 0;

// reveal < 0: ainda verificando (gira). reveal >= 0: segundos desde que este item apareceu.
static float RowReveal(int i)
{
    if (g_checking) return -1;
    double t = ImGui::GetTime() - (g_revealT + (i + 1) * CHECK_STEP);
    return t < 0 ? -1.0f : (float)t;
}

// ---------------------------------------------------------------- paginas
static void CheckRow(const char* label, int st, const std::string& detail, float reveal)
{
    // st: 1 ok, 0 problema, 2 aviso, -1 desconhecido
    ImU32 col = st == 1 ? C_GREEN : st == 0 ? C_RED : st == 2 ? C_AMBER : C_MUTED;
    const char* ic = st == 1 ? I_CHECK : st == 0 ? I_CLOSE : st == 2 ? I_WARN : I_INFO;
    float y = ImGui::GetCursorPosY();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float r = S(12);
    ImVec2 c = p + ImVec2(r, r + S(2));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool pending = reveal < 0;
    if (pending)
    {
        dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 10), 24);
        SpinnerAt(c, r * 0.55f, C_ACCENT, S(2));
    }
    else
    {
        float pop = EaseOutBack(reveal / 0.35f);     // bolinha "estoura" no lugar
        float fade = EaseOutCubic(reveal / 0.25f);
        dl->AddCircleFilled(c, r * pop, MulA(Alpha(col, 40), fade), 24);
        ImVec2 isz = ImGui::CalcTextSize(ic);
        dl->AddText(c - isz * 0.5f, MulA(col, fade), ic);
    }
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(36));
    ImGui::SetCursorPosY(y + S(4));
    TextColored(pending ? C_MUTED : C_TEXT, label);
    if (!detail.empty() && !pending)
    {
        float w = ImGui::CalcTextSize(detail.c_str()).x;
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - w);
        TextColored(MulA(C_MUTED, EaseOutCubic(reveal / 0.4f)), detail.c_str());
    }
    ImGui::SetCursorPosY(y + S(34));
}

static void PageHome(const SysStatus& st, bool busy, const std::string& busyText)
{
    PageHeader(TR("Início"), "");

    // ---- cartao principal
    BeginCard("##hero");
    {
        ImU32 col; const char* icon; const char* title; const char* desc;
        bool checkingHero = !st.valid || !g_allRevealed;
        if (checkingHero) { col = C_ACCENT; icon = ""; title = TR("Verificando..."); desc = ""; }
        else if (!st.Compatible()) { col = C_RED; icon = I_CLOSE; title = TR("Não funciona neste Windows"); desc = nullptr; }
        else if ((!st.Wrapper() || st.NeedsUpdate()) && st.Get("online") == "x") { col = C_AMBER; icon = I_WARN; title = TR("Não consegui acessar o GitHub"); desc = TR("Confira a internet e tente de novo. Antivírus, proxy ou VPN podem bloquear."); }
        else if (!st.Wrapper() && st.Get("online") == "0") { col = C_AMBER; icon = I_WARN; title = TR("Seu Windows ainda não tem suporte"); desc = TR("Tente de novo em alguns dias."); }
        else if (!st.Wrapper()) { col = C_AMBER; icon = I_DOWNLOAD; title = TR("Falta instalar"); desc = TR("Clique em Instalar."); }
        else if (st.NeedsUpdate() && st.Get("online") == "0") { col = C_AMBER; icon = I_WARN; title = TR("Esperando suporte"); desc = TR("O Windows atualizou. Tente de novo em alguns dias."); }
        else if (st.NeedsUpdate()) { col = C_AMBER; icon = I_WARN; title = TR("O Windows atualizou"); desc = TR("Clique em Atualizar."); }
        else if (!st.Patched()) { col = C_AMBER; icon = I_TOOL; title = TR("O RDP Wrapper não está ativo"); desc = TR("Clique em Reparar. Não precisa reiniciar o PC."); }
        else if (!st.Ready()) { col = C_AMBER; icon = I_TOOL; title = TR("Algo está desligado"); desc = TR("Clique em Reparar."); }
        else { col = C_GREEN; icon = I_CHECK; title = TR("Tudo pronto"); desc = TR("Vá em Perfis para abrir."); }

        ImVec2 p = ImGui::GetCursorScreenPos();
        float R = S(28);
        ImGui::GetWindowDrawList()->AddCircleFilled(p + ImVec2(R, R), R, Alpha(col, 36), 32);
        if (checkingHero) SpinnerAt(p + ImVec2(R, R), R * 0.5f, C_ACCENT, S(3));
        ImGui::PushFont(g_fIconBig);
        ImVec2 isz = ImGui::CalcTextSize(icon);
        ImGui::GetWindowDrawList()->AddText(g_fIconBig, g_fIconBig->FontSize, p + ImVec2(R - isz.x * 0.5f, R - isz.y * 0.5f), col, icon);
        ImGui::PopFont();

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + R * 2 + S(16));
        ImGui::BeginGroup();
        ImGui::PushFont(g_fTitle); ImGui::TextUnformatted(title); ImGui::PopFont();
        std::string why = st.Incompat();
        TextWrappedColored(C_MUTED, desc ? desc : why.c_str());
        // a versao que importa e a do termsrv.dll, nao o build do Windows: mostra as duas para nao confundir
        if (!checkingHero && !st.Get("termsrv").empty())
        {
            std::string ver = std::string(TR("Versão do RDP procurada: ")) + st.Get("termsrv") + "   \xC2\xB7   Windows " + st.Get("build");
            ImGui::PushFont(g_fMono); TextColored(Alpha(C_MUTED, 200), ver.c_str()); ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0, S(6)));
        if (checkingHero) { }
        else if (busy)
        {
            Spinner(S(9), C_ACCENT); ImGui::SameLine();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + S(1));
            TextColored(C_TEXT, busyText.c_str());
        }
        else if (st.valid)
        {
            if (!st.Compatible()) { if (Secondary(TR(I_REFRESH "  Verificar de novo"))) StartTask(TR("Verificando o PC"), [] {}); }
            else if (!st.Wrapper()) { if (Primary(TR(I_DOWNLOAD "  Instalar tudo"))) StartTask(TR("Instalando e configurando"), [] { RunPS(PS_INSTALL, nullptr, true); }); }
            else if (st.NeedsUpdate()) { if (Primary(TR(I_DOWNLOAD "  Atualizar agora"))) StartTask(TR("Atualizando a configuração"), [] { RunPS(PS_UPDATE, nullptr, true); }); }
            else if (!st.Ready()) { if (Primary(TR(I_TOOL "  Reparar"))) StartTask(TR("Reparando"), [] { RunPS(PS_INSTALL, nullptr, true); }); }
            else { if (Primary(TR(I_PEOPLE "  Ir para Perfis"))) g_page = P_PROFILES; }

            if (st.Wrapper() && st.Compatible())
            {
                ImGui::SameLine();
                if (Secondary(TR(I_REFRESH "  Procurar atualização"))) StartTask(TR("Procurando atualização"), [] { RunPS(PS_UPDATE, nullptr, true); });
                if (st.Ready())
                {
                    ImGui::SameLine();
                    if (Secondary(TR(I_TOOL "  Reparar")))
                        AskConfirm(TR("Reparar tudo?"), TR("Os perfis abertos caem por alguns segundos e voltam sozinhos."), TR("Reparar"), false,
                                   [] { StartTask(TR("Reparando"), [] { RunPS(PS_INSTALL, nullptr, true); }); });
                }
            }
        }
        ImGui::EndGroup();
    }
    EndCard();
}

// ---------------------------------------------------------------- fotos dos perfis
static std::wstring PhotoDir() { std::wstring d = AppDir() + L"\\fotos"; CreateDirectoryW(d.c_str(), nullptr); return d; }
static std::wstring PhotoFile(const std::wstring& user) { return PhotoDir() + L"\\" + Lower(user) + L".img"; }
struct PhotoTex { ID3D11ShaderResourceView* srv = nullptr; bool tried = false; };
static std::map<std::wstring, PhotoTex> g_photos;

template <class T> static void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

// carrega a imagem, corta no meio (quadrado) e reduz para 256x256
static ID3D11ShaderResourceView* LoadPhotoTexture(const std::wstring& file)
{
    IWICImagingFactory* fac = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac)))) return nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICBitmapClipper* clip = nullptr;
    IWICBitmapScaler* sc = nullptr; IWICFormatConverter* cv = nullptr;
    UINT w = 0, h = 0;
    if (SUCCEEDED(fac->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(fr->GetSize(&w, &h)) && w && h)
    {
        UINT s = std::min(w, h), T = std::min(s, 256u);
        WICRect r{ (INT)((w - s) / 2), (INT)((h - s) / 2), (INT)s, (INT)s };
        if (SUCCEEDED(fac->CreateBitmapClipper(&clip)) && SUCCEEDED(clip->Initialize(fr, &r)) &&
            SUCCEEDED(fac->CreateBitmapScaler(&sc)) && SUCCEEDED(sc->Initialize(clip, T, T, WICBitmapInterpolationModeFant)) &&
            SUCCEEDED(fac->CreateFormatConverter(&cv)) &&
            SUCCEEDED(cv->Initialize(sc, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        {
            std::vector<BYTE> px(T * T * 4);
            if (SUCCEEDED(cv->CopyPixels(nullptr, T * 4, (UINT)px.size(), px.data())))
            {
                D3D11_TEXTURE2D_DESC d{};
                d.Width = T; d.Height = T; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                D3D11_SUBRESOURCE_DATA sd{ px.data(), T * 4, 0 };
                ID3D11Texture2D* tex = nullptr;
                if (SUCCEEDED(g_dev->CreateTexture2D(&d, &sd, &tex))) { g_dev->CreateShaderResourceView(tex, nullptr, &srv); tex->Release(); }
            }
        }
    }
    SafeRelease(cv); SafeRelease(sc); SafeRelease(clip); SafeRelease(fr); SafeRelease(dec); SafeRelease(fac);
    return srv;
}

static ImTextureID PhotoFor(const std::wstring& user)
{
    auto& e = g_photos[Lower(user)];
    if (!e.tried) { e.tried = true; std::wstring f = PhotoFile(user); if (FileExists(f)) e.srv = LoadPhotoTexture(f); }
    return (ImTextureID)(intptr_t)e.srv;
}
static void ForgetPhotoCache(const std::wstring& user)
{
    auto it = g_photos.find(Lower(user));
    if (it != g_photos.end()) { SafeRelease(it->second.srv); g_photos.erase(it); }
}
static void PickPhoto(const std::wstring& user)
{
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW of{}; of.lStructSize = sizeof(of);
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = !IsPt() ? L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.tif;*.tiff;*.ico\0All files\0*.*\0" :
                     L"Imagens\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.tif;*.tiff;*.ico\0Todos os arquivos\0*.*\0";
    of.lpstrFile = file; of.nMaxFile = MAX_PATH;
    of.lpstrTitle = TRW(L"Escolha a foto do perfil");
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return;
    ID3D11ShaderResourceView* test = LoadPhotoTexture(file);
    if (!test) { Log(TR("Não consegui abrir essa imagem.")); return; }
    test->Release();
    ForgetPhotoCache(user);
    if (CopyFileW(file, PhotoFile(user).c_str(), FALSE)) Log(TR("Foto trocada: ") + W2U(user)); else Log(TR("ERRO ao salvar a foto."));
}
static void RemovePhoto(const std::wstring& user) { ForgetPhotoCache(user); DeleteFileW(PhotoFile(user).c_str()); }

static ImU32 AvatarColor(const std::wstring& n)
{
    static const ImU32 pal[] = { IM_COL32(79,140,255,255), IM_COL32(61,214,140,255), IM_COL32(245,184,61,255), IM_COL32(190,120,255,255), IM_COL32(255,120,160,255), IM_COL32(64,200,220,255) };
    unsigned h = 0; for (wchar_t c : Lower(n)) h = h * 31 + c;
    return pal[h % 6];
}

// foto redonda, ou a inicial do nome numa bolinha colorida
static void DrawAvatar(ImVec2 c, float R, const std::wstring& name, const std::string& nameU)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImTextureID tex = PhotoFor(name);
    if (tex) { dl->AddImageRounded(tex, c - ImVec2(R, R), c + ImVec2(R, R), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, R); return; }
    ImU32 ac = AvatarColor(name);
    dl->AddCircleFilled(c, R, Alpha(ac, 46), 40);
    std::string ini = nameU.substr(0, 1);
    for (auto& ch : ini) ch = (char)toupper((unsigned char)ch);
    float fs = g_fTitle->FontSize * (R / S(24));
    ImVec2 isz = g_fTitle->CalcTextSizeA(fs, FLT_MAX, 0, ini.c_str());
    dl->AddText(g_fTitle, fs, c - isz * 0.5f, ac, ini.c_str());
}

// ---------------------------------------------------------------- lista de perfis (arrastavel)
static bool g_dragging = false;
static std::wstring g_dragName;
static float g_dragGrab = 0;                       // distancia do mouse ate o topo do cartao
static std::map<std::wstring, float> g_cardY;      // posicao animada de cada cartao

static const float CARD_H = 114;

static std::string UptimeText(LONGLONG logon)
{
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    LONGLONG now = ((LONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime, m = (now - logon) / 600000000LL;
    if (!logon || m < 0) return "";
    char b[32];
    if (m < 60) snprintf(b, sizeof b, "%lldmin", m);
    else if (m < 1440) snprintf(b, sizeof b, "%lldh %02lldmin", m / 60, m % 60);
    else snprintf(b, sizeof b, "%lldd %lldh", m / 1440, m % 1440 / 60);
    return b;
}
static std::string RamText(double mb)
{
    char b[32];
    if (mb >= 1024) snprintf(b, sizeof b, "%.1f GB", mb / 1024); else snprintf(b, sizeof b, "%.0f MB", mb);
    if (IsPt()) for (char* c = b; *c; c++) if (*c == '.') *c = ',';
    return b;
}
static std::string Pct(double v) { return std::to_string((int)(v + 0.5)) + "%"; }
static std::vector<std::string> StatParts(const Profile& p)
{
    SessStats s = StatsOf(p.session);
    std::vector<std::string> v{ "CPU " + Pct(s.cpu) };
    if (s.hasGpu) v.push_back("GPU " + Pct(s.gpu));
    v.push_back("RAM " + RamText(s.ramMB));
    std::string up = UptimeText(p.logon); if (!up.empty()) v.push_back(up);
    return v;
}

// linha de baixo do cartao: numeros em colunas fixas (nao ficam pulando quando mudam)
static void CardStats(const Profile& p, ImVec2 at, float width)
{
    struct Cell { const char* label; std::string value; const char* tip; };
    std::vector<Cell> c;
    if (p.state)
    {
        SessStats s = StatsOf(p.session);
        c.push_back({ "CPU", Pct(s.cpu), TR("Quanto este perfil usa do processador inteiro") });
        if (s.hasGpu) c.push_back({ "GPU", Pct(s.gpu), TR("Quanto este perfil usa da placa de vídeo") });
        c.push_back({ "RAM", RamText(s.ramMB), TR("Memória que este perfil usa agora") });
    }
    ULONGLONG disk = DiskOf(p.name);
    if (disk) c.push_back({ TR("Disco"), GbText(disk), TR("Espaço que este perfil ocupa no PC") });
    std::string up = p.state ? UptimeText(p.logon) : "";
    if (!up.empty()) c.push_back({ TR("Ligado"), up, TR("Há quanto tempo está ligado") });

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 m = ImGui::GetMousePos();
    float x = at.x, end = at.x + width, h = ImGui::GetFontSize();
    for (auto& k : c)
    {
        float lw = ImGui::CalcTextSize(k.label).x + S(6), w = lw + ImGui::CalcTextSize(k.value.c_str()).x;
        if (x + w > end) return;
        dl->AddText(ImVec2(x, at.y), Alpha(C_MUTED, 190), k.label);
        dl->AddText(ImVec2(x + lw, at.y), C_TEXT, k.value.c_str());
        if (!g_dragging && m.x >= x && m.x < x + w && m.y >= at.y && m.y < at.y + h && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) ImGui::SetTooltip("%s", k.tip);
        x += std::max(w + S(16), S(!strcmp(k.label, "CPU") || !strcmp(k.label, "GPU") ? 88 : 112));
    }
    // o que abre sozinho neste perfil, se sobrar espaco
    if (!p.progs.empty())
    {
        std::string t = I_APPS "  " + W2U(p.progs[0].nome);
        if (p.progs.size() > 1) t += " +" + std::to_string(p.progs.size() - 1);
        float w = ImGui::CalcTextSize(t.c_str()).x;
        if (x + w <= end) dl->AddText(ImVec2(end - w, at.y), C_MUTED, t.c_str());
    }
}

static void ProfileCard(Profile& p, int num, const SysStatus& st, bool busy, bool dragged)
{
    ImGui::PushID(p.nameU.c_str());
    BeginCard("##prof", S(CARD_H), dragged);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wpos = ImGui::GetWindowPos(), wsz = ImGui::GetWindowSize();
        ImVec2 cur0 = ImGui::GetCursorPos();
        ImVec2 o = ImGui::GetCursorScreenPos();
        float rowH = S(52);

        // fundo do cartao: segura e arrasta para mudar a ordem
        ImGui::SetCursorScreenPos(wpos);
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##drag", wsz);
        bool bgHover = ImGui::IsItemHovered();
        if (ImGui::IsItemActive() && !g_dragging && g_profiles.size() > 1 && ImGui::IsMouseDragging(0, S(5)))
        {
            g_dragging = true; g_dragName = p.name;
            g_dragGrab = ImGui::GetIO().MouseClickedPos[0].y - wpos.y;
        }
        if (bgHover && !g_dragging && g_profiles.size() > 1) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        ImGui::SetCursorPos(cur0);

        // pontinhos de arrastar + numero do RDP
        float ga = (bgHover || dragged) ? 0.9f : 0.3f;
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 2; c++)
                dl->AddCircleFilled(o + ImVec2(S(2) + c * S(5), rowH * 0.5f - S(5) + r * S(5)), S(1.4f), MulA(C_MUTED, ga), 8);
        ImVec2 nb = o + ImVec2(S(14), rowH * 0.5f - S(15));
        ImVec2 nbs(S(30), S(30));
        dl->AddRectFilled(nb, nb + nbs, dragged ? Alpha(C_ACCENT, 70) : IM_COL32(255, 255, 255, 14), S(8));
        char ns[12]; snprintf(ns, sizeof ns, "%d", num);
        ImVec2 nsz = g_fBold->CalcTextSizeA(g_fBold->FontSize, FLT_MAX, 0, ns);
        dl->AddText(g_fBold, g_fBold->FontSize, nb + (nbs - nsz) * 0.5f, dragged ? C_ACCENT2 : C_TEXT, ns);
        if (ImGui::IsMouseHoveringRect(nb, nb + nbs) && !g_dragging) ImGui::SetTooltip(TR("Arraste para mudar a ordem"));

        // foto (clique para trocar)
        float R = S(24);
        float ax = S(58);
        ImVec2 ac = o + ImVec2(ax + R, rowH * 0.5f);
        DrawAvatar(ac, R, p.name, p.nameU);
        ImGui::SetCursorScreenPos(ac - ImVec2(R, R));
        if (ImGui::InvisibleButton("##foto", ImVec2(R * 2, R * 2))) PickPhoto(p.name);
        if (ImGui::IsItemHovered() && !g_dragging)
        {
            dl->AddCircleFilled(ac, R, IM_COL32(0, 0, 0, 120), 40);
            ImVec2 es = ImGui::CalcTextSize(I_EDIT);
            dl->AddText(ac - es * 0.5f, IM_COL32(255, 255, 255, 230), I_EDIT);
            ImGui::SetTooltip(TR("Clique para trocar a foto"));
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }

        // botoes a direita (calcula antes, para o texto nao passar por baixo)
        float wOpen = S(110), ib = S(36), sp = S(6);
        int nIcons = 5 + (p.viewerOpen ? 1 : 0);
        float btnX = ImGui::GetWindowContentRegionMax().x - (wOpen + nIcons * (ib + sp));
        float textX = cur0.x + ax + R * 2 + S(14);
        float maxW = btnX - textX - S(14);

        ImGui::SetCursorPos(ImVec2(textX, cur0.y + S(2)));
        ImGui::BeginGroup();
        ImGui::PushFont(g_fBold); ImGui::TextUnformatted(p.nameU.c_str()); ImGui::PopFont();
        const char* pill; ImU32 pc;
        if (p.disabled) { pill = TR("conta desativada"); pc = C_RED; }
        else if (p.state == 1) { pill = TR("Conectado"); pc = C_GREEN; }
        else if (p.state == 2) { pill = TR("Desconectado"); pc = C_AMBER; }
        else { pill = TR("Desligado"); pc = C_MUTED; }
        float used = ImGui::CalcTextSize(pill).x + S(16);
        Pill(pill, pc);
        if (p.state == 2 && ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Clique em Abrir para voltar."));

        // detalhes: o que nao couber sai, do menos importante pro mais importante
        struct Part { std::string s; int prio; };
        std::vector<Part> parts;
        parts.push_back({ RES_LIST[p.res], 4 });
        parts.push_back({ p.savedPw ? TR("senha salva") : TR("pede senha"), 3 });
        if (p.som) parts.push_back({ TR("com som"), 5 });
        if (p.leve) parts.push_back({ TR("modo leve"), 2 });
        float adminW = p.admin ? ImGui::CalcTextSize("admin").x + S(16) + S(8) : 0;
        auto join = [&]() { std::string s; for (auto& x : parts) { if (!s.empty()) s += "  \xC2\xB7  "; s += x.s; } return s; };
        std::string info = join();
        while (!parts.empty() && used + S(10) + ImGui::CalcTextSize(info.c_str()).x + adminW > maxW)
        {
            auto worst = std::max_element(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.prio < b.prio; });
            parts.erase(worst);
            info = join();
        }
        if (!info.empty())
        {
            ImGui::SameLine(0, S(10));
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + S(2));
            TextColored(C_MUTED, info.c_str());
        }
        if (p.admin && used + adminW <= maxW) { ImGui::SameLine(); Pill("admin", C_AMBER); if (ImGui::IsItemHovered()) ImGui::SetTooltip(TR("Conta de administrador.")); }
        ImGui::EndGroup();

        float y = cur0.y + S(4);
        ImGui::SetCursorPos(ImVec2(btnX, y));
        bool canOpen = st.Ready() && !p.disabled && !p.isMe;
        const char* lbl = !p.viewerOpen ? TR(I_PLAY "  Abrir") : p.viewerVisible ? TR(I_HIDE "  Ocultar") : TR(I_SHOW "  Mostrar");
        bool clicked = p.viewerOpen && p.viewerVisible ? Secondary(lbl, ImVec2(wOpen, 0), canOpen) : Primary(lbl, ImVec2(wOpen, 0), canOpen);
        if (clicked)
        {
            if (p.viewerOpen && SignalViewer(p.name, p.viewerVisible ? L"_ocultar" : L"_mostrar")) p.viewerVisible = !p.viewerVisible;
            else OpenOrAsk(p);
        }
        if (p.isMe && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(TR("É a sua conta."));
        if (p.viewerOpen)
        {
            ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
            if (IconBtn(I_CLOSE, "fechar", TR("Fechar")))
            {
                if (SignalViewer(p.name, L"_sair")) Log(TR("Janela fechada: ") + p.nameU);
                p.viewerOpen = p.viewerVisible = false;
                g_refreshProfiles = true;
            }
        }
        ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
        if (IconBtn(I_APPS, "prog", TR("Programas ao iniciar"), p.progs.empty() && !p.boot ? C_MUTED : C_ACCENT2, !p.isMe)) OpenPrograms(p);
        ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
        if (IconBtn(I_COPY, "clone", p.path.empty() ? TR("Abra o perfil uma vez antes de clonar") : TR("Clonar perfil"), C_MUTED, !p.isMe && !p.path.empty() && !busy)) OpenClone(p);
        ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
        if (IconBtn(I_EDIT, "ed", TR("Configurar")))
        {
            g_editName = p.name; g_eRes = p.res; g_eSom = p.som; g_eLeve = p.leve; g_eSave = true;
            Wipe(g_ePw, sizeof g_ePw); Wipe(g_ePw2, sizeof g_ePw2); g_eMsg.clear();
            g_editOpen = true;
        }
        ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
        if (IconBtn(I_POWER, "off", TR("Encerrar sessão (fecha tudo que está aberto no perfil)"), C_AMBER, p.state != 0 && !busy))
        {
            DWORD sid = p.session; std::string n = p.nameU;
            AskConfirm(TR("Encerrar a sessão de ") + n + "?", TR("Fecha tudo que está aberto nele."), TR("Encerrar"), true,
                       [sid, n, w = p.name] {
                           std::thread([=] {
                               CloseProfileWindow(w);      // senao a janela reconecta e abre a sessao de novo
                               if (WTSLogoffSession(WTS_CURRENT_SERVER_HANDLE, sid, FALSE)) Log(TR("Sessão encerrada: ") + n); else Log(TR("ERRO ao encerrar sessão: ") + NetErr(GetLastError()));
                               g_refreshProfiles = true;
                           }).detach();
                       });
        }
        ImGui::SameLine(0, sp); ImGui::SetCursorPosY(y);
        bool canDel = !p.isMe && !p.admin && !busy;
        if (IconBtn(I_DELETE, "del", canDel ? TR("Excluir perfil") : TR("Contas admin ou a sua própria conta não podem ser excluídas aqui"), C_RED, canDel))
        {
            g_delName = p.name; g_delFiles = true; g_delOpen = true;
        }
        CardStats(p, o + ImVec2(S(58), S(63)), ImGui::GetWindowContentRegionMax().x - cur0.x - S(58));
    }
    EndCard();
    ImGui::PopID();
}

static void PageProfiles(const SysStatus& st, bool busy)
{
    float titleY = ImGui::GetCursorPosY();
    PageHeader(TR("Perfis"), "");
    float after = ImGui::GetCursorPosY();
    float bw = S(150);
    ImGui::SetCursorPos(ImVec2(RightAlign(bw), titleY + S(6)));
    if (Primary(TR(I_ADD "  Novo perfil"), ImVec2(bw, 0)))
    {
        g_nName[0] = 0; Wipe(g_nPw, sizeof g_nPw); Wipe(g_nPw2, sizeof g_nPw2);
        g_nSave = true; g_nSom = false; g_nLeve = true; g_nRes = 0; g_nErr.clear();
        g_newOpen = true;
    }
    ImGui::SetCursorPosY(after);

    if (st.valid && !st.Ready())
    {
        BeginCard("##warnready");
        TextColored(C_AMBER, I_WARN); ImGui::SameLine();
        TextWrappedColored(C_TEXT, TR("Vá em Início e instale primeiro."));
        if (Secondary(TR("Ir para Início"))) g_page = P_HOME;
        EndCard();
        ImGui::Dummy(ImVec2(0, S(6)));
    }

    // clonando ou excluindo
    std::string bt; { std::lock_guard<std::mutex> l(g_busyMx); bt = g_busyText; }
    if (busy && (bt.rfind(TR("Clonando"), 0) == 0 || bt.rfind(TR("Excluindo"), 0) == 0))
    {
        BeginCard("##prog");
        Spinner(S(8), C_ACCENT); ImGui::SameLine(0, S(12));
        ULONGLONG tot = g_clone.st.total, dn = g_clone.st.done;
        bool copying = bt[0] == 'C' && tot > 0;
        TextColored(C_TEXT, (bt + (copying ? "   " + GbText(dn) + TR(" de ") + GbText(tot) : std::string("..."))).c_str());
        if (copying)
        {
            ImVec2 a = ImGui::GetCursorScreenPos(); float w = ImGui::GetContentRegionAvail().x, h = S(6), f = ImClamp((float)((double)dn / tot), 0.0f, 1.0f);
            ImGui::GetWindowDrawList()->AddRectFilled(a, a + ImVec2(w, h), IM_COL32(255, 255, 255, 16), h / 2);
            if (f > 0.01f) ImGui::GetWindowDrawList()->AddRectFilled(a, a + ImVec2(w * f, h), C_ACCENT, h / 2);
            ImGui::Dummy(ImVec2(w, h));
        }
        EndCard();
        ImGui::Dummy(ImVec2(0, S(6)));
    }

    if (g_profiles.empty())
    {
        BeginCard("##empty");
        ImGui::Dummy(ImVec2(0, S(20)));
        const char* t1 = TR("Nenhum perfil ainda");
        const char* t2 = TR("Crie um perfil para rodar uma segunda conta em paralelo.");
        float w = ImGui::GetContentRegionAvail().x;
        ImGui::PushFont(g_fBold);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (w - ImGui::CalcTextSize(t1).x) * 0.5f); ImGui::TextUnformatted(t1);
        ImGui::PopFont();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (w - ImGui::CalcTextSize(t2).x) * 0.5f); TextColored(C_MUTED, t2);
        ImGui::Dummy(ImVec2(0, S(20)));
        EndCard();
        g_dragging = false;
        return;
    }

    float stepY = S(CARD_H) + S(10);
    float top = ImGui::GetCursorPosY(), x0 = ImGui::GetCursorPosX();
    ImVec2 winPos = ImGui::GetWindowPos();
    float scrollY = ImGui::GetScrollY();
    int n = (int)g_profiles.size();
    std::vector<int> order(n);
    for (int i = 0; i < n; i++) order[i] = i;

    // arrastando: o cartao segue o mouse e os outros abrem espaco
    int dragIdx = -1; float dragY = 0;
    if (g_dragging)
    {
        for (int i = 0; i < n; i++) if (g_profiles[i].name == g_dragName) dragIdx = i;
        if (dragIdx < 0) g_dragging = false;
        else
        {
            dragY = ImClamp(ImGui::GetMousePos().y - g_dragGrab - winPos.y + scrollY, top, top + (n - 1) * stepY);
            int slot = ImClamp((int)floorf((dragY - top) / stepY + 0.5f), 0, n - 1);
            order.erase(order.begin() + dragIdx);
            order.insert(order.begin() + slot, dragIdx);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }
    }

    float k = 1.0f - expf(-ImGui::GetIO().DeltaTime * 16.0f);
    int dragSlot = 0;
    for (int slot = 0; slot < n; slot++)
    {
        int i = order[slot];
        if (i == dragIdx) { dragSlot = slot; continue; }
        float target = top + slot * stepY;
        auto it = g_cardY.find(g_profiles[i].name);
        float y = (it == g_cardY.end()) ? target : it->second + (target - it->second) * k;
        if (fabsf(y - target) < 0.5f) y = target;
        g_cardY[g_profiles[i].name] = y;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ProfileCard(g_profiles[i], slot + 1, st, busy, false);
    }
    if (dragIdx >= 0)
    {
        g_cardY[g_dragName] = dragY;
        ImGui::SetCursorPos(ImVec2(x0, dragY));
        ProfileCard(g_profiles[dragIdx], dragSlot + 1, st, busy, true);   // por ultimo: fica por cima
    }
    ImGui::SetCursorPos(ImVec2(x0, top + n * stepY));
    ImGui::Dummy(ImVec2(0, 0));

    // soltou: grava a nova ordem
    if (g_dragging && !ImGui::IsMouseDown(0))
    {
        g_dragging = false;
        bool changed = false;
        for (int s = 0; s < n; s++) if (order[s] != s) changed = true;
        if (changed && (int)g_profiles.size() == n)
        {
            std::vector<Profile> nl;
            for (int s = 0; s < n; s++) { nl.push_back(g_profiles[order[s]]); nl.back().num = s + 1; }
            g_profiles = nl;
            SaveOrder(g_profiles);
            std::string s;
            for (auto& p : g_profiles) { if (!s.empty()) s += ", "; s += "RDP " + std::to_string(p.num) + " " + p.nameU; }
            Log(TR("Nova ordem: ") + s);
        }
    }
}

// janelas de perfil (RdpViewer) rodando nesta sessao do Windows
static std::vector<DWORD> ViewerPids()
{
    DWORD me = 0; ProcessIdToSessionId(GetCurrentProcessId(), &me);
    std::vector<DWORD> v;
    for (auto& pr : SnapshotProcesses()) if (pr.session == me && pr.name == L"rdpviewer.exe") v.push_back(pr.pid);
    return v;
}

#include "monitor.h"

static void SettingRow(const char* title, const char* desc, bool value, bool enabled, std::function<void(bool)> onChange, const char* id)
{
    float y0 = ImGui::GetCursorPosY();
    float avail = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + avail - S(70));
    ImGui::PushFont(g_fBold); ImGui::TextUnformatted(title); ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextUnformatted(desc); ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    float y1 = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - S(40), y0 + (y1 - y0) * 0.5f - S(13)));
    if (Toggle(id, value, enabled)) onChange(!value);
    ImGui::SetCursorPosY(y1 + S(8));
}

static void PageSettings(const SysStatus& st, bool busy)
{
    PageHeader(TR("Configurações"), "");

    BeginCard("##seg");
    {
        ImGui::PushFont(g_fBold); TextColored(C_MUTED, TR(I_SHIELD "  SEGURANÇA")); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, S(4)));
        // o estado do firewall so vem da verificacao completa: roda uma vez, quieta, ao abrir esta pagina
        static bool fullAsked = false;
        if (!fullAsked && st.Get("fwlock").empty() && !busy) { fullAsked = true; std::thread([] { DoCheck(); }).detach(); }
        bool locked = st.On("fwlock");
        SettingRow(TR("Bloquear outros PCs"),
                   TR("Só este PC abre os perfis."),
                   locked, st.valid && !busy && !st.Get("fwlock").empty(), [](bool on) {
                       if (on) StartTask(TR("Bloqueando acesso externo"), [] { RunPS(PS_FW_LOCK, nullptr, true); });
                       else AskConfirm(TR("Liberar acesso pela rede?"), TR("Outros PCs vão poder tentar entrar. Tem certeza?"), TR("Liberar"), true,
                                       [] { StartTask(TR("Liberando acesso pela rede"), [] { RunPS(PS_FW_OPEN, nullptr, true); }); });
                   }, "##fw");
    }
    EndCard();
    ImGui::Dummy(ImVec2(0, S(8)));

    BeginCard("##idioma");
    {
        ImGui::PushFont(g_fBold); TextColored(C_MUTED, TR("IDIOMA")); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, S(4)));
        float cw = S(170), y0 = ImGui::GetCursorPosY(), avail = ImGui::GetContentRegionAvail().x;
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + avail - cw - S(24));
        ImGui::PushFont(g_fBold); ImGui::TextUnformatted(TR("Idioma do app")); ImGui::PopFont();
        ImGui::PushStyleColor(ImGuiCol_Text, C_MUTED); ImGui::TextUnformatted(TR("Automático usa português se o Windows estiver em português. Senão, inglês.")); ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        float y1 = ImGui::GetCursorPosY();
        ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - cw, y0 + (y1 - y0) * 0.5f - S(21)));
        ImGui::SetNextItemWidth(cw);
        const char* op[] = { TR("Automático"), "English", "Português" };
        int cur = g_idioma;
        if (ImGui::Combo("##lang", &cur, op, 3)) { g_idioma = cur; IniSet(L"app", L"idioma", cur == IDIOMA_EN ? L"en" : cur == IDIOMA_PT ? L"pt" : L"auto"); }
        ImGui::SetCursorPosY(y1 + S(4));
    }
    EndCard();
    ImGui::Dummy(ImVec2(0, S(8)));

    BeginCard("##comp");
    {
        ImGui::PushFont(g_fBold); TextColored(C_MUTED, TR(I_SETTINGS "  COMPORTAMENTO")); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, S(4)));
        bool autoUp = IniGet(L"app", L"autoupdate", L"1") == L"1";
        SettingRow(TR("Atualizar sozinho"),
                   TR("Quando o Windows atualizar."),
                   autoUp, true, [](bool on) { IniSet(L"app", L"autoupdate", on ? L"1" : L"0"); }, "##au");
        SettingRow(TR("Não pausar o RDP do Windows minimizado"),
                   TR("Só para o mstsc. As janelas do app já não pausam."),
                   MinimizeFixOn(), true, [](bool on) { SetMinimizeFix(on); Log(on ? TR("mstsc: minimizado continua desenhando") : TR("mstsc: comportamento padrão")); }, "##mn");
        SettingRow(TR("Notificações"),
                   TR("Avisar quando fechar no X."),
                   IniGet(L"app", L"avisos", L"1") == L"1", true, [](bool on) { IniSet(L"app", L"avisos", on ? L"1" : L"0"); }, "##av");
    }
    EndCard();
    ImGui::Dummy(ImVec2(0, S(8)));

    BeginCard("##adv");
    {
        ImGui::PushFont(g_fBold); TextColored(C_MUTED, TR(I_TOOL "  AVANÇADO")); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, S(4)));
        if (Secondary(TR(I_FOLDER "  Abrir pasta de dados"))) ShellExecuteW(nullptr, L"open", AppDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        ImGui::SameLine();
        if (Danger(TR(I_DELETE "  Desinstalar RDP Wrapper"), ImVec2(0, 0), st.Wrapper() && !busy))
            AskConfirm(TR("Desinstalar o RDP Wrapper?"), TR("Os perfis não vão abrir até instalar de novo."), TR("Desinstalar"), true,
                       [] { StartTask(TR("Desinstalando"), [] { RunPS(PS_UNINSTALL, nullptr, true); }); });
    }
    EndCard();

}

static void PageLog()
{
    float titleY = ImGui::GetCursorPosY();
    PageHeader("Log", TR("Tudo que o app fez nesta sessão"));
    float after = ImGui::GetCursorPosY();
    float bw = S(110);
    ImGui::SetCursorPos(ImVec2(RightAlign(bw * 2 + S(8)), titleY + S(6)));
    if (Secondary(TR(I_COPY "  Copiar"), ImVec2(bw, 0)))
    {
        std::string all; { std::lock_guard<std::mutex> l(g_logMx); for (auto& s : g_log) { all += s; all += "\n"; } }
        ImGui::SetClipboardText(all.c_str());
    }
    ImGui::SameLine(0, S(8));
    if (Secondary(TR(I_DELETE "  Limpar"), ImVec2(bw, 0))) { std::lock_guard<std::mutex> l(g_logMx); g_log.clear(); }
    ImGui::SetCursorPosY(after);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(12, 14, 18, 255));
    ImGui::PushStyleColor(ImGuiCol_Border, C_BORDER);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(14), S(12)));
    ImGui::BeginChild("##logbox", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(g_fMono);
    {
        std::lock_guard<std::mutex> l(g_logMx);
        for (auto& s : g_log)
        {
            ImU32 c = C_TEXT;
            if (s.find("ERRO") != std::string::npos) c = C_RED;
            else if (s.find("AVISO") != std::string::npos || s.find("Aviso") != std::string::npos || s.find("WARNING") != std::string::npos || s.find("Warning") != std::string::npos) c = C_AMBER;
            else if (s.find("== ") != std::string::npos || s.find("> ") != std::string::npos) c = C_ACCENT2;
            ImGui::PushStyleColor(ImGuiCol_Text, c);
            ImGui::TextUnformatted(s.c_str());
            ImGui::PopStyleColor();
        }
        if (g_logScroll) { ImGui::SetScrollHereY(1.0f); g_logScroll = false; }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

static bool NavItem(const char* icon, const char* label, bool selected, float a = 1.0f)
{
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = S(40);
    bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h)) && a > 0.95f;
    bool hov = ImGui::IsItemHovered() && a > 0.95f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled(p, p + ImVec2(w, h), MulA(Alpha(C_ACCENT, 32), a), S(9));
    else if (hov) dl->AddRectFilled(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, 10), S(9));
    if (selected) dl->AddRectFilled(ImVec2(p.x, p.y + S(11)), ImVec2(p.x + S(3), p.y + h - S(11)), MulA(C_ACCENT, a), S(2));
    ImU32 col = selected ? C_TEXT : (hov ? C_TEXT : C_MUTED);
    float fh = ImGui::GetFontSize();
    dl->AddText(ImVec2(p.x + S(16), p.y + (h - fh) * 0.5f), MulA(selected ? C_ACCENT2 : col, a), icon);
    dl->AddText(ImVec2(p.x + S(46), p.y + (h - fh) * 0.5f), MulA(col, a), label);
    return clicked;
}

// Atualiza o estado das animacoes (uma vez por frame)
static void UpdateAnimState(const SysStatus& st, bool busy, const std::string& busyText)
{
    static int seenGen = -1;
    static bool wasChecking = true;
    static std::map<std::string, std::string> lastKv;
    double now = ImGui::GetTime();
    int gen = g_statusGen;
    // girando: sem resultado ainda, ou uma verificacao pedida esta rodando
    bool checking = !st.valid || (busy && busyText.rfind(TR("Verificando"), 0) == 0);
    if (checking) wasChecking = true;
    else
    {
        if (wasChecking) g_revealT = now;                          // acabou de verificar: revela um por um
        else if (gen != seenGen && st.kv != lastKv) g_revealT = now; // algo mudou depois de outra tarefa
        wasChecking = false;
        seenGen = gen;
        lastKv = st.kv;
    }
    g_checking = checking;
    g_allRevealed = !checking && now >= g_revealT + 0.25;
    if (!g_navReady && g_allRevealed) { g_navReady = true; g_navT = now; }
}

static void DrawUI()
{
    SysStatus st; { std::lock_guard<std::mutex> l(g_stMx); st = g_status; }
    bool busy = g_busy;
    std::string busyText; { std::lock_guard<std::mutex> l(g_busyMx); busyText = g_busyText; }
    UpdateAnimState(st, busy, busyText);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar(2);

    ThumbsBegin();
    // ---- barra lateral
    if (!g_telao) {
    float sideW = S(228);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, C_SIDE);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(14), S(18)));
    ImGui::BeginChild("##side", ImVec2(sideW, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float L = S(34);
        ImGui::GetWindowDrawList()->AddRectFilled(p, p + ImVec2(L, L), C_ACCENT, S(9));
        ImVec2 isz = ImGui::CalcTextSize(I_MONITOR);
        ImGui::GetWindowDrawList()->AddText(p + ImVec2((L - isz.x) * 0.5f, (L - isz.y) * 0.5f), IM_COL32(255, 255, 255, 255), I_MONITOR);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + L + S(10));
        ImGui::BeginGroup();
        ImGui::PushFont(g_fBold); ImGui::TextUnformatted("EasyRdp"); ImGui::PopFont();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(4));
        TextColored(C_MUTED, "Manager");
        ImGui::EndGroup();
        ImGui::Dummy(ImVec2(0, S(18)));

        // Inicio sempre; os outros so depois da verificacao, descendo de baixo do Inicio um por um
        float baseY = ImGui::GetCursorPosY();
        float step = S(40) + ImGui::GetStyle().ItemSpacing.y;
        struct Nav { const char* icon; const char* label; Page page; };
        const Nav rest[] = { { I_PEOPLE, TR("Perfis"), P_PROFILES }, { I_GRID, TR("Monitoramento"), P_MONITOR }, { I_SETTINGS, TR("Configurações"), P_SETTINGS }, { I_LOG, "Log", P_LOG } };
        if (g_navReady)
        {
            double now = ImGui::GetTime();
            for (int i = 3; i >= 0; i--)       // de tras pra frente: o Inicio fica por cima durante a descida
            {
                float t = (float)((now - g_navT - i * 0.09) / 0.45);
                if (t <= 0) continue;
                float e = EaseOutCubic(t);
                ImGui::SetCursorPosY(baseY + step * (1 + i) * e);
                if (NavItem(rest[i].icon, rest[i].label, g_page == rest[i].page, EaseOutCubic(t * 1.6f))) g_page = rest[i].page;
            }
        }
        else if (g_page != P_HOME) g_page = P_HOME;
        ImGui::SetCursorPosY(baseY);
        ImU32 sideBg = C_SIDE;
        ImVec2 hp = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(hp, hp + ImVec2(ImGui::GetContentRegionAvail().x, S(40)), sideBg, S(9));   // tampa o que passa por baixo
        if (NavItem(I_HOME, TR("Início"), g_page == P_HOME)) g_page = P_HOME;

        // rodape
        const char* c1 = "Made by higola";
        const char* c2 = "\xC2\xA9 2026  \xC2\xB7  v" APP_VERSION;
        float fh = ImGui::GetTextLineHeight();
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - S(18) - fh * 2 - S(2));
        TextColored(Alpha(C_MUTED, 200), c1);
        TextColored(Alpha(C_MUTED, 120), c2);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // ---- conteudo
    ImGui::SameLine(0, 0);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, g_telao ? ImVec2(S(18), S(14)) : ImVec2(S(32), S(26)));
    ImGui::BeginChild("##content", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (g_page)
    {
    case P_HOME: PageHome(st, busy, busyText); break;
    case P_PROFILES: PageProfiles(st, busy); break;
    case P_MONITOR: PageMonitor(st); break;
    case P_SETTINGS: PageSettings(st, busy); break;
    case P_LOG: PageLog(); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ThumbsEnd();
    DrawModals();
    ImGui::End();
}

static void SetupStyle()
{
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0; s.ChildRounding = 12; s.FrameRounding = 8; s.PopupRounding = 10; s.GrabRounding = 8; s.ScrollbarRounding = 8;
    s.FramePadding = ImVec2(12, 9); s.ItemSpacing = ImVec2(10, 8); s.ItemInnerSpacing = ImVec2(8, 6);
    s.WindowBorderSize = 0; s.ChildBorderSize = 1; s.FrameBorderSize = 0; s.PopupBorderSize = 1;
    s.ScrollbarSize = 10; s.WindowPadding = ImVec2(16, 16);
    ImVec4* c = s.Colors;
    auto V = [](ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); };
    c[ImGuiCol_Text] = V(C_TEXT);
    c[ImGuiCol_TextDisabled] = V(C_MUTED);
    c[ImGuiCol_WindowBg] = V(C_BG);
    c[ImGuiCol_ChildBg] = V(IM_COL32(0, 0, 0, 0));
    c[ImGuiCol_PopupBg] = V(C_CARD);
    c[ImGuiCol_Border] = V(C_BORDER);
    c[ImGuiCol_FrameBg] = V(IM_COL32(14, 16, 20, 255));
    c[ImGuiCol_FrameBgHovered] = V(IM_COL32(20, 23, 29, 255));
    c[ImGuiCol_FrameBgActive] = V(IM_COL32(24, 28, 36, 255));
    c[ImGuiCol_CheckMark] = V(C_ACCENT);
    c[ImGuiCol_Button] = V(C_CARD2);
    c[ImGuiCol_ButtonHovered] = V(IM_COL32(40, 45, 56, 255));
    c[ImGuiCol_ButtonActive] = V(IM_COL32(48, 54, 66, 255));
    c[ImGuiCol_Header] = V(Alpha(C_ACCENT, 50));
    c[ImGuiCol_HeaderHovered] = V(Alpha(C_ACCENT, 70));
    c[ImGuiCol_HeaderActive] = V(Alpha(C_ACCENT, 90));
    c[ImGuiCol_Separator] = V(C_BORDER);
    c[ImGuiCol_ScrollbarBg] = V(IM_COL32(0, 0, 0, 0));
    c[ImGuiCol_ScrollbarGrab] = V(IM_COL32(52, 57, 68, 255));
    c[ImGuiCol_ScrollbarGrabHovered] = V(IM_COL32(70, 76, 90, 255));
    c[ImGuiCol_ScrollbarGrabActive] = V(IM_COL32(85, 92, 108, 255));
    c[ImGuiCol_TextSelectedBg] = V(Alpha(C_ACCENT, 90));
    c[ImGuiCol_NavHighlight] = V(Alpha(C_ACCENT, 0));
    s.ScaleAllSizes(g_scale);
}

static void LoadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    wchar_t wd[MAX_PATH]; GetWindowsDirectoryW(wd, MAX_PATH);
    std::string fonts = W2U(wd) + "\\Fonts\\";
    auto has = [](const std::string& f) { return GetFileAttributesW(U2W(f).c_str()) != INVALID_FILE_ATTRIBUTES; };
    std::string ui = has(fonts + "segoeui.ttf") ? fonts + "segoeui.ttf" : "";
    std::string bold = has(fonts + "seguisb.ttf") ? fonts + "seguisb.ttf" : ui;
    std::string icons = has(fonts + "SegoeIcons.ttf") ? fonts + "SegoeIcons.ttf" : (has(fonts + "segmdl2.ttf") ? fonts + "segmdl2.ttf" : "");
    std::string mono = has(fonts + "CascadiaMono.ttf") ? fonts + "CascadiaMono.ttf" : (has(fonts + "consola.ttf") ? fonts + "consola.ttf" : "");

    static const ImWchar textRanges[] = { 0x0020, 0x00FF, 0x2010, 0x2027, 0 };
    static const ImWchar iconRanges[] = { 0xE700, 0xF8FF, 0 };

    auto load = [&](const std::string& f, float size, bool withIcons) -> ImFont* {
        ImFont* font = nullptr;
        if (!f.empty()) font = io.Fonts->AddFontFromFileTTF(f.c_str(), S(size), nullptr, textRanges);
        if (!font) { ImFontConfig c; c.SizePixels = S(size); font = io.Fonts->AddFontDefault(&c); }
        if (withIcons && !icons.empty())
        {
            ImFontConfig c; c.MergeMode = true; c.PixelSnapH = true; c.GlyphOffset = ImVec2(0, S(2.5f));
            c.GlyphMinAdvanceX = S(size);
            io.Fonts->AddFontFromFileTTF(icons.c_str(), S(size - 1), &c, iconRanges);
        }
        return font;
    };
    g_fUI = load(ui, 16.5f, true);
    g_fBold = load(bold, 16.5f, true);
    g_fTitle = load(bold, 26.0f, false);
    g_fIconBig = nullptr;
    if (!icons.empty()) g_fIconBig = io.Fonts->AddFontFromFileTTF(icons.c_str(), S(26), nullptr, iconRanges);
    if (!g_fIconBig) g_fIconBig = g_fTitle;
    g_fMono = !mono.empty() ? io.Fonts->AddFontFromFileTTF(mono.c_str(), S(14), nullptr, textRanges) : g_fUI;
    if (!g_fMono) g_fMono = g_fUI;
    io.FontDefault = g_fUI;
}

// ================================================================ DirectX 11 + Win32
static IDXGISwapChain* g_swap = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static UINT g_resizeW = 0, g_resizeH = 0;
static bool g_occluded = false;

static void CreateRT() { ID3D11Texture2D* bb = nullptr; g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)); g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv); bb->Release(); }
static void CleanupRT() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }
static bool CreateDevice(HWND h)
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60; sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = h;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL fl[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL got;
    HRESULT r = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, fl, 2, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx);
    if (r == DXGI_ERROR_UNSUPPORTED)
        r = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, fl, 2, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx);
    if (r != S_OK) return false;
    CreateRT();
    return true;
}
static void CleanupDevice()
{
    CleanupRT();
    if (g_swap) g_swap->Release();
    if (g_ctx) g_ctx->Release();
    if (g_dev) g_dev->Release();
}

// ---------------------------------------------------------------- icone perto do relogio (o X so esconde o app)
#define WM_TRAY (WM_APP + 1)
static NOTIFYICONDATAW g_nid{};
static UINT g_taskbarCreated = 0;

static void TrayAdd()
{
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wcscpy_s(g_nid.szTip, L"EasyRdp Manager");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}
static void TrayRemove() { Shell_NotifyIconW(NIM_DELETE, &g_nid); }
static void TrayBalloon(const wchar_t* title, const wchar_t* text)
{
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    wcscpy_s(n.szInfoTitle, title);
    wcscpy_s(n.szInfo, text);
    // icone do app grande e sem som
    static HICON big = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    n.hBalloonIcon = big;
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

static void ShowMain()
{
    ShowWindow(g_hwnd, SW_SHOW);
    if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}

static void HideMain()
{
    SetTelao(false);
    ShowWindow(g_hwnd, SW_HIDE);
    static bool shown = false;   // uma vez por vez que o app abre
    if (!shown && IniGet(L"app", L"avisos", L"1") == L"1")
    {
        shown = true;
        TrayBalloon(L"EasyRdp Manager", TRW(L"Continua rodando. Clique aqui para abrir."));
    }
}

// fecha o Manager e as janelas de todos os perfis
static void QuitAll()
{
#ifdef EASYRDP_DEMO
    DestroyWindow(g_hwnd); return;
#endif
    int open = (int)ViewerPids().size();
    if (open)
    {
        std::wstring msg = TRW(L"Isso fecha o EasyRdp Manager e a janela de ") + std::to_wstring(open) + (open == 1 ? TRW(L" perfil") : TRW(L" perfis")) +
                           TRW(L".\n\nO que roda lá dentro (macro) para de ver a tela. As sessões continuam abertas e voltam quando você abrir de novo.\n\nFechar tudo?");
        if (MessageBoxW(g_hwnd, msg.c_str(), L"EasyRdp Manager", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES) return;
        for (auto& p : g_profiles) SignalViewer(p.name, L"_sair");
        // espera fecharem sozinhas (ate 3 s); a que nao fechar e encerrada na forca
        for (int i = 0; i < 30 && !ViewerPids().empty(); i++) Sleep(100);
        for (DWORD pid : ViewerPids())
            if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) { TerminateProcess(h, 0); CloseHandle(h); }
    }
    DestroyWindow(g_hwnd);
}

static void TrayMenu()
{
    RefreshProfiles();
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, TRW(L"Abrir EasyRdp Manager"));
    SetMenuDefaultItem(m, 1, FALSE);
    std::vector<std::wstring> names;
    bool any = false;
    for (auto& p : g_profiles)
    {
        if (!p.viewerOpen) continue;
        if (!any) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); any = true; }
        HMENU sub = CreatePopupMenu();
        UINT id = 100 + (UINT)names.size() * 2;
        AppendMenuW(sub, MF_STRING, id, TRW(L"Mostrar"));
        AppendMenuW(sub, MF_STRING, id + 1, TRW(L"Fechar janela"));
        std::wstring label = L"RDP " + std::to_wstring(p.num) + L"  \u00B7  " + p.name;
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, label.c_str());
        names.push_back(p.name);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 2, !ViewerPids().empty() ? TRW(L"Sair e fechar tudo") : TRW(L"Sair"));
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd == 1) ShowMain();
    else if (cmd == 2) QuitAll();
    else if (cmd >= 100)
    {
        size_t i = (cmd - 100) / 2;
        if (i < names.size())
        {
            if ((cmd - 100) % 2 == 0) SignalViewer(names[i], L"_mostrar");
            else { SignalViewer(names[i], L"_sair"); Log(TR("Janela fechada: ") + W2U(names[i])); g_refreshProfiles = true; }
        }
    }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static LRESULT WINAPI WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return true;
    if (g_taskbarCreated && m == g_taskbarCreated) { TrayAdd(); return 0; }   // explorer reiniciou
    switch (m)
    {
    case WM_TRAY:
        if (LOWORD(l) == WM_LBUTTONUP || LOWORD(l) == WM_LBUTTONDBLCLK) ShowMain();
        else if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU) TrayMenu();
        return 0;
    case WM_CLOSE:
        HideMain();          // o X so esconde; para fechar de vez: botao direito no icone perto do relogio
        return 0;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) return 0;
        g_resizeW = LOWORD(l); g_resizeH = HIWORD(l);
        return 0;
    case WM_GETMINMAXINFO:
    {
        auto* mm = (MINMAXINFO*)l;
        RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);      // nunca maior que a tela
        mm->ptMinTrackSize.x = std::min((LONG)S(980), wa.right - wa.left); mm->ptMinTrackSize.y = std::min((LONG)S(600), wa.bottom - wa.top);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((w & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        TrayRemove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

#ifdef EASYRDP_DEMO
#include "../testes/selftest.h"
#endif

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR cmd, int)
{
    { std::wstring i = IniGet(L"app", L"idioma", L"auto"); g_idioma = i == L"en" ? IDIOMA_EN : i == L"pt" ? IDIOMA_PT : IDIOMA_AUTO; }
    bool boot = cmd && wcsstr(cmd, L"--boot");     // aberto pela tarefa do Windows: fica so perto do relogio
#ifdef EASYRDP_DEMO
    if (cmd && wcsstr(cmd, L"--selftest")) return SelfTest();
    const wchar_t* MTX = L"Local\\EasyRdpManager_Demo", *CLS = L"EasyRdpManagerDemoWnd";
#else
    const wchar_t* MTX = L"Local\\EasyRdpManager_App", *CLS = L"EasyRdpManagerWnd";
#endif
    // uma instancia so
    HANDLE mtx = CreateMutexW(nullptr, TRUE, MTX);
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        HWND other = FindWindowW(CLS, nullptr);
        if (other && !boot) { ShowWindow(other, SW_SHOW); if (IsIconic(other)) ShowWindow(other, SW_RESTORE); SetForegroundWindow(other); }
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // fotos (WIC) e seletor de arquivo
    ImGui_ImplWin32_EnableDpiAwareness();
    float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    g_scale = dpi > 0 ? dpi : 1.0f;

    WNDCLASSEXW wc{ sizeof(wc), CS_CLASSDC, WndProc, 0, 0, hInst, LoadIconW(hInst, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, CLS, LoadIconW(hInst, MAKEINTRESOURCEW(1)) };
    RegisterClassExW(&wc);
    int W = (int)S(1080), H = (int)S(720);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"EasyRdp Manager", WS_OVERLAPPEDWINDOW,
                              wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H, nullptr, nullptr, hInst, nullptr);

    g_hwnd = hwnd;
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    TrayAdd();
    BOOL dark = TRUE; DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    COLORREF cap = RGB(19, 22, 27); DwmSetWindowAttribute(hwnd, 35, &cap, sizeof cap);
    COLORREF txt = RGB(230, 232, 236); DwmSetWindowAttribute(hwnd, 36, &txt, sizeof txt);

    if (!CreateDevice(hwnd))
    {
        CleanupDevice();
        MessageBoxW(nullptr, TRW(L"Não consegui iniciar o DirectX 11."), L"EasyRdp Manager", MB_ICONERROR);
        return 1;
    }
#ifdef EASYRDP_DEMO
    // teste: a janela nasce fora da tela, para nao atrapalhar quem esta usando o PC
    if (GetEnvironmentVariableW(L"EASYRDP_DEMO_PAGE", nullptr, 0)) { SetWindowPos(hwnd, nullptr, -20000, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); ShowWindow(hwnd, SW_SHOWNOACTIVATE); } else
#endif
    if (!boot) { ShowWindow(hwnd, SW_SHOWDEFAULT); UpdateWindow(hwnd); }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    SetupStyle();
    LoadFonts();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);

    Log(std::string("EasyRdp Manager " APP_VERSION) + TR(" iniciado"));
    if (!ExtractViewer()) Log(TR("Aviso: não consegui preparar o visualizador."));
    EnableFilePrivileges();
    MigrateOldPasswords();
    RefreshProfiles();
    std::thread(MetricsThread).detach();
    std::thread(DiskThread).detach();
    if (boot) QueueOpenAll(true);
    // ao abrir: so a checagem rapida. A completa (PowerShell) so roda se algo estiver errado,
    // depois de instalar/reparar, ou quando abrir Configuracoes.
    QuickCheck();
    SysStatus first; { std::lock_guard<std::mutex> l(g_stMx); first = g_status; }
    if (!first.Ready() || !first.Compatible()) StartTask(TR("Verificando o PC"), [] {
        DoCheck();
        SysStatus s; { std::lock_guard<std::mutex> l(g_stMx); s = g_status; }
        if (s.NeedsUpdate() && IniGet(L"app", L"autoupdate", L"1") == L"1")
        {
            Log(TR("O Windows atualizou: procurando configuração nova automaticamente"));
            RunPS(PS_UPDATE, nullptr, true);
        }
        else if (s.valid && s.Wrapper() && s.Supported() && !s.Patched() && IniGet(L"app", L"autoupdate", L"1") == L"1")
        {
            Log(TR("O RDP Wrapper não está ativo: consertando automaticamente"));
            RunPS(PS_UPDATE, nullptr, true);
        }
    });

    double lastProfiles = 0;
    bool done = false;
    while (!done)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        // perfis, otimizacao e limpeza rodam mesmo com a janela escondida
        double now = GetTickCount64() / 1000.0;
        if (g_refreshProfiles.exchange(false) || now - lastProfiles > 2.5) { RefreshProfiles(); lastProfiles = now; MaybeOptimize(); MaybeSyncPrograms(); SyncBootTask(); }
        TickOpenQueue();
        g_wantGpu = IsWindowVisible(hwnd) && !IsIconic(hwnd);
        static double lastClean = 0;
        if (now - lastClean > 15.0) { CleanProfileSessions(); lastClean = now; }

        if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) { MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT); continue; }
        if (g_occluded && g_swap->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) { Sleep(50); continue; }
        g_occluded = false;

        if (g_resizeW && g_resizeH)
        {
            CleanupRT();
            g_swap->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeW = g_resizeH = 0;
            CreateRT();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
#ifdef EASYRDP_DEMO
        DemoPage();
#endif
        DrawUI();
        ImGui::Render();
        ImVec4 bg = ImGui::ColorConvertU32ToFloat4(C_BG);
        const float clear[4] = { bg.x, bg.y, bg.z, 1.0f };
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        HRESULT hr = g_swap->Present(1, 0);
        g_occluded = (hr == DXGI_STATUS_OCCLUDED);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    for (auto& e : g_photos) SafeRelease(e.second.srv);
    CleanupDevice();
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    CoUninitialize();
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (mtx) CloseHandle(mtx);
    return 0;
}
