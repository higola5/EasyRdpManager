// Clonar e excluir perfis por completo.
#pragma once

struct CloneState { std::atomic<bool> active{ false }; std::string from, to; CopyStats st; };
static CloneState g_clone;
static std::mutex g_cloneMx;   // protege from/to

// o que NAO vai na copia: temporarios, coisas do Windows presas a conta antiga e chaves de criptografia dela
static bool CloneSkip(const std::wstring& rel, const WIN32_FIND_DATAW& d)
{
    if (d.dwFileAttributes & (0x00400000 | 0x00040000 | FILE_ATTRIBUTE_OFFLINE)) return true;   // so na nuvem (OneDrive)
    std::wstring r = Lower(rel);
    if (r.rfind(L"ntuser.", 0) == 0) return true;
    for (const wchar_t* k : { L"appdata\\local\\temp", L"appdata\\local\\packages", L"appdata\\local\\crashdumps", L"appdata\\local\\d3dscache",
                              L"appdata\\local\\microsoft\\windows", L"appdata\\local\\microsoft\\windowsapps", L"appdata\\local\\microsoft\\credentials",
                              L"appdata\\local\\microsoft\\vault", L"appdata\\local\\microsoft\\protect", L"appdata\\local\\microsoft\\tokenbroker",
                              L"appdata\\local\\microsoft\\onedrive", L"appdata\\local\\connecteddevicesplatform", L"appdata\\local\\easyrdp",
                              L"appdata\\roaming\\microsoft\\protect", L"appdata\\roaming\\microsoft\\credentials", L"appdata\\roaming\\microsoft\\vault",
                              L"appdata\\roaming\\microsoft\\crypto", L"appdata\\roaming\\microsoft\\systemcertificates", L"appdata\\roaming\\microsoft\\windows\\recent" })
        if (r == k) return true;
    size_t p = r.find_last_of(L'\\');
    return r.find(L"\\start menu\\programs\\startup\\") != std::wstring::npos && IsOurLink(r.substr(p + 1));   // recriados depois
}

static void CloseProfileWindow(const std::wstring& name)
{
    if (!ViewerRunning(name)) return;
    SignalViewer(name, L"_sair");
    for (int i = 0; i < 30 && ViewerRunning(name); i++) Sleep(100);
}

// roda fora da tela (StartTask). A conta nova ja foi criada.
static void CloneProfileFiles(const std::wstring& src, const std::wstring& dst)
{
    auto fail = [&](const std::string& why) { Log(TR("ERRO ao clonar: ") + why); };
    std::string sidS = AccountSid(src), sidD = AccountSid(dst);
    std::wstring from = sidS.empty() ? L"" : ProfilePath(sidS);
    if (sidD.empty() || from.empty() || !DirExists(from)) { fail(TR("o perfil original ainda não tem arquivos.")); return; }

    // cria a pasta do perfil novo do jeito oficial do Windows (permissoes certas, sem precisar entrar nele)
    typedef HRESULT(WINAPI * Fn)(LPCWSTR, LPCWSTR, LPWSTR, DWORD);
    Fn create = (Fn)(void*)GetProcAddress(LoadLibraryW(L"userenv.dll"), "CreateProfile");
    wchar_t to[MAX_PATH] = L"";
    HRESULT hr = create ? create(U2W(sidD).c_str(), dst.c_str(), to, MAX_PATH) : E_NOTIMPL;
    if (FAILED(hr) || !to[0]) { char b[64]; snprintf(b, sizeof b, TR("o Windows não criou a pasta do perfil (0x%08lX)."), (unsigned long)hr); fail(b); return; }

    g_clone.st.done = 0; g_clone.st.files = 0; g_clone.st.failed = 0; g_clone.st.full = false;
    g_clone.st.total = DirSize(from, CloneSkip);
    if (FreeSpace(to) < g_clone.st.total + (2ull << 30)) { fail(TR("falta espaço no disco.")); return; }
    CopyTree(from, to, CloneSkip, g_clone.st);
    Log(TR("Copiado: ") + GbText(g_clone.st.done) + TR(" em ") + std::to_string(g_clone.st.files) + TR(" arquivos") +
        (g_clone.st.failed ? " (" + std::to_string(g_clone.st.failed) + TR(" não copiaram, por estarem em uso)") : std::string()));
    if (g_clone.st.full) { fail(TR("o disco encheu no meio da cópia.")); return; }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    RetargetLinks(std::wstring(to) + L"\\Desktop", from, to);
    RetargetLinks(std::wstring(to) + L"\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu", from, to);
    RetargetLinks(std::wstring(to) + L"\\AppData\\Roaming\\Microsoft\\Internet Explorer\\Quick Launch", from, to);
    auto progs = LoadProgs(src);
    for (auto& p : progs) { p.exe = SwapPrefix(p.exe, from, to); p.dir = SwapPrefix(p.dir, from, to); }
    SaveProgs(dst, progs);
    SyncStartup(dst, to);
    CoUninitialize();

    auto q = [](std::string s) { for (size_t i = 0; (i = s.find('\'', i)) != std::string::npos; i += 2) s.insert(i, "'"); return s; };
    RunPS("$srcSid='" + sidS + "'; $dstSid='" + sidD + "'; $srcPath='" + q(W2U(from)) + "'; $dstPath='" + q(W2U(to)) + "'\n" + PS_CLONE_REG, nullptr, true);
    DiskRefresh(dst);
    Log(TR("== CLONADO: ") + W2U(src) + " -> " + W2U(dst));
}

// apaga a conta, a pasta, o registro do Windows, a lixeira e tudo que o app guardava dela
static void DeleteProfileFully(const std::wstring& name, bool files, DWORD session, bool hasSession)
{
    if (Lower(name) == Lower(CurrentUser())) { Log(TR("ERRO: essa é a sua conta.")); return; }
    std::string sid = AccountSid(name);
    std::wstring path = sid.empty() ? L"" : ProfilePath(sid);
    CloseProfileWindow(name);      // senao a janela reconecta sozinha
    if (hasSession) { WTSLogoffSession(WTS_CURRENT_SERVER_HANDLE, session, TRUE); Log(TR("Sessão encerrada.")); }

    NET_API_STATUS st = NetUserDel(nullptr, name.c_str());
    if (st != NERR_Success) { Log(TR("ERRO ao excluir: ") + NetErr(st)); g_refreshProfiles = true; return; }
    Log(TR("Conta excluída: ") + W2U(name));
    ForgetPassword(name);
    DeleteFileW(PhotoFile(name).c_str());
    WritePrivateProfileStringW((L"perfil." + Lower(name)).c_str(), nullptr, nullptr, IniFile().c_str());
    ULONGLONG size = DiskOf(name);
    DiskForget(name);
    g_refreshProfiles = true;
    if (!files || path.empty()) return;
    if (sid.rfind("S-1-5-21-", 0) != 0 || !SafeToDeleteProfileDir(path)) { Log(TR("ERRO: pasta fora do normal, não apaguei: ") + W2U(path)); return; }

    // 1) do jeito oficial (pasta + registro). Logo depois do logoff o Windows ainda segura a conta: insiste um pouco
    typedef BOOL(WINAPI * Fn)(LPCWSTR, LPCWSTR, LPCWSTR);
    Fn del = (Fn)(void*)GetProcAddress(LoadLibraryW(L"userenv.dll"), "DeleteProfileW");
    std::wstring sidW = U2W(sid);
    for (int i = 0; i < 15 && del && !ProfilePath(sid).empty(); i++) { if (del(sidW.c_str(), nullptr, nullptr)) break; Sleep(1000); }
    // 2) o que sobrou na pasta e a lixeira dela
    int left = 0;
    if (DirExists(path)) left = DeleteTree(path);
    std::wstring bin = path.substr(0, 2) + L"\\$Recycle.Bin\\" + sidW;
    if (DirExists(bin)) DeleteTree(bin);
    if (ProfilePath(sid).size() && !DirExists(path))
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, (L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\" + sidW).c_str());

    if (DirExists(path)) Log(TR("AVISO: ") + std::to_string(left) + TR(" itens em uso ficaram em ") + W2U(path) + TR(". Reinicie o PC e apague essa pasta."));
    else Log(TR("== EXCLUÍDO por completo: ") + W2U(name) + (size ? " (" + GbText(size) + TR(" liberados)") : std::string()));
}
