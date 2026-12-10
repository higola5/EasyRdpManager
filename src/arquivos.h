// Arquivos dos perfis: medir, copiar (clonar) e apagar pastas inteiras.
// Nenhuma destas funcoes entra em atalho de pasta (junction/link): um perfil tem varios, e seguir um deles
// poderia sair da pasta do perfil.
#pragma once

static std::wstring LongPath(const std::wstring& p) { return p.rfind(L"\\\\", 0) == 0 ? p : L"\\\\?\\" + p; }
static bool DirExists(const std::wstring& d) { DWORD a = GetFileAttributesW(LongPath(d).c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool StartsWithDir(const std::wstring& path, const std::wstring& dir)
{
    std::wstring a = Lower(path), b = Lower(dir);
    return !b.empty() && a.size() > b.size() && a.compare(0, b.size(), b) == 0 && a[b.size()] == L'\\';
}
static void MakeDirs(const std::wstring& d)
{
    if (d.size() < 4 || DirExists(d)) return;
    size_t p = d.find_last_of(L'\\');
    if (p != std::wstring::npos) MakeDirs(d.substr(0, p));
    CreateDirectoryW(LongPath(d).c_str(), nullptr);
}

// liga os privilegios de backup/restauracao do admin (para ler e apagar arquivos de outra conta)
static void EnableFilePrivileges()
{
    HANDLE t;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) return;
    for (const wchar_t* n : { L"SeBackupPrivilege", L"SeRestorePrivilege" })
    {
        TOKEN_PRIVILEGES tp{}; tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueW(nullptr, n, &tp.Privileges[0].Luid)) AdjustTokenPrivileges(t, FALSE, &tp, 0, nullptr, nullptr);
    }
    CloseHandle(t);
}

// chama f(nome, dados) para cada item da pasta (sem entrar nas subpastas)
static bool ListDir(const std::wstring& dir, const std::function<void(const std::wstring&, const WIN32_FIND_DATAW&)>& f)
{
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW((LongPath(dir) + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return false;
    do { if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) f(d.cFileName, d); } while (FindNextFileW(h, &d));
    FindClose(h);
    return true;
}
static bool IsDir(const WIN32_FIND_DATAW& d) { return (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; }
static bool IsLink(const WIN32_FIND_DATAW& d) { return (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0; }
static ULONGLONG FileSizeOf(const WIN32_FIND_DATAW& d) { return ((ULONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow; }

typedef std::function<bool(const std::wstring& rel, const WIN32_FIND_DATAW&)> SkipFn;   // rel = caminho dentro da pasta

static ULONGLONG DirSize(const std::wstring& root, const SkipFn& skip = nullptr, const std::wstring& rel = L"")
{
    ULONGLONG t = 0;
    ListDir(rel.empty() ? root : root + L"\\" + rel, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) {
        std::wstring r = rel.empty() ? n : rel + L"\\" + n;
        if (IsLink(d) || (skip && skip(r, d))) return;
        t += IsDir(d) ? DirSize(root, skip, r) : FileSizeOf(d);
    });
    return t;
}

struct CopyStats { std::atomic<ULONGLONG> done{ 0 }, total{ 0 }; std::atomic<int> files{ 0 }, failed{ 0 }; bool full = false; };
static void CopyTree(const std::wstring& src, const std::wstring& dst, const SkipFn& skip, CopyStats& st, const std::wstring& rel = L"")
{
    ListDir(rel.empty() ? src : src + L"\\" + rel, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) {
        std::wstring r = rel.empty() ? n : rel + L"\\" + n;
        if (st.full || IsLink(d) || (skip && skip(r, d))) return;
        std::wstring to = LongPath(dst + L"\\" + r);
        if (IsDir(d))
        {
            CreateDirectoryW(to.c_str(), nullptr);
            CopyTree(src, dst, skip, st, r);
            if (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(to.c_str(), d.dwFileAttributes);
            return;
        }
        // a copia pega a permissao da pasta nova (ou seja, do dono novo)
        if (CopyFileW(LongPath(src + L"\\" + r).c_str(), to.c_str(), FALSE)) st.files++;
        else { if (GetLastError() == ERROR_DISK_FULL) st.full = true; st.failed++; }
        st.done += FileSizeOf(d);
    });
}

// apaga um item pelo handle (funciona com os privilegios de admin e nunca segue atalhos)
static bool DeleteItem(const std::wstring& p)
{
    std::wstring lp = LongPath(p);
    HANDLE h = CreateFileW(lp.c_str(), DELETE | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILE_BASIC_INFO bi{}; bi.FileAttributes = FILE_ATTRIBUTE_NORMAL;   // tira o "somente leitura"
    SetFileInformationByHandle(h, FileBasicInfo, &bi, sizeof bi);
    FILE_DISPOSITION_INFO di{ TRUE };
    bool ok = SetFileInformationByHandle(h, FileDispositionInfo, &di, sizeof di) != 0;
    CloseHandle(h);
    return ok;
}
static int DeleteTree(const std::wstring& dir)   // devolve quantos itens ficaram
{
    std::vector<std::wstring> dirs, items;
    ListDir(dir, [&](const std::wstring& n, const WIN32_FIND_DATAW& d) { (IsDir(d) && !IsLink(d) ? dirs : items).push_back(dir + L"\\" + n); });
    int left = 0;
    for (auto& f : items) if (!DeleteItem(f)) left++;
    for (auto& s : dirs) left += DeleteTree(s);
    if (!DeleteItem(dir)) left++;
    return left;
}

// so deixa apagar a pasta de um perfil de verdade: direto em C:\Users, e nunca a de quem usa o app nem as do Windows
static bool SafeToDeleteProfileDir(const std::wstring& path)
{
    wchar_t base[MAX_PATH], me[MAX_PATH] = L"";
    DWORD n = MAX_PATH; if (!GetProfilesDirectoryW(base, &n)) return false;
    SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, me);
    std::wstring p = Lower(path);
    if (!StartsWithDir(p, base) || p == Lower(me) || StartsWithDir(me, p)) return false;
    std::wstring leaf = p.substr(wcslen(base) + 1);
    if (leaf.empty() || leaf.find(L'\\') != std::wstring::npos || leaf.find(L"..") != std::wstring::npos) return false;
    for (const wchar_t* k : { L"public", L"default", L"default user", L"all users" }) if (leaf == k) return false;
    return true;
}

static ULONGLONG FreeSpace(const std::wstring& dir) { ULARGE_INTEGER f{}; return GetDiskFreeSpaceExW(dir.c_str(), &f, nullptr, nullptr) ? f.QuadPart : 0; }
static std::string GbText(ULONGLONG b)
{
    char s[32]; double g = b / 1073741824.0;
    if (g >= 100) snprintf(s, sizeof s, "%.0f GB", g);
    else if (g >= 1) snprintf(s, sizeof s, "%.1f GB", g);
    else snprintf(s, sizeof s, "%.0f MB", b / 1048576.0);
    if (IsPt()) for (char* c = s; *c; c++) if (*c == '.') *c = ',';
    return s;
}
