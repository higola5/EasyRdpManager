// teste das funcoes que copiam, apagam e criam atalhos (numa pasta temporaria)
#pragma once
static FILE* g_tf; static int g_bad = 0;
static void T(bool ok, const char* what) { fprintf(g_tf, "%s  %s\n", ok ? "ok   " : "FALHA", what); if (!ok) g_bad++; }
static void Put(const std::wstring& f, size_t n) { MakeDirs(f.substr(0, f.find_last_of(L'\\'))); HANDLE h = CreateFileW(LongPath(f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); std::string b(n, 'x'); DWORD w; WriteFile(h, b.data(), (DWORD)n, &w, nullptr); CloseHandle(h); }

static int SelfTest()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring R = AppDir().substr(0, AppDir().find_last_of(L'\\')) + L"\\st"; DeleteTree(R);
    g_tf = _wfopen((R + L".txt").c_str(), L"w");
    std::wstring a = R + L"\\Origem", b = R + L"\\Copia", fora = R + L"\\fora";
    std::wstring lng = a + L"\\longo"; for (int i = 0; i < 8; i++) lng += L"\\pasta_com_um_nome_bem_comprido_para_passar_de_260_" + std::to_wstring(i);
    Put(a + L"\\Downloads\\Revolution Macro\\RevolutionMacro.exe", 1000); Put(a + L"\\Downloads\\Revolution Macro\\config\\a\u00e7\u00e3o.json", 500);
    Put(a + L"\\Downloads\\Setup.exe", 10); Put(lng + L"\\x.txt", 7); Put(a + L"\\ntuser.dat", 99);
    Put(a + L"\\AppData\\Local\\Temp\\lixo.bin", 5000); Put(a + L"\\AppData\\Roaming\\Microsoft\\Protect\\k", 9); Put(a + L"\\AppData\\Local\\Prog\\c.ini", 20);
    Put(a + L"\\somente\\leitura.txt", 3); SetFileAttributesW((a + L"\\somente\\leitura.txt").c_str(), FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN);
    Put(fora + L"\\nao_apague.txt", 11);
    _wsystem((L"mklink /J \"" + a + L"\\atalho\" \"" + fora + L"\" >nul").c_str());
    MakeDirs(a + STARTMENU + L"\\Startup");
    Prog lp{ L"Rev", a + L"\\Downloads\\Revolution Macro\\RevolutionMacro.exe", L"-x 1", L"" };
    T(WriteLink(a + L"\\Desktop.lnk", lp), "cria atalho"); MakeDirs(a + L"\\Desktop"); WriteLink(a + L"\\Desktop\\Rev.lnk", lp);

    T(DirSize(a) >= 1000 + 500 + 10 + 7 + 99 + 5000 + 9 + 20 + 3 && DirSize(a) < 20000, "mede a pasta sem entrar em link");
    CopyStats st; MakeDirs(b); ULONGLONG want = DirSize(a, CloneSkip); CopyTree(a, b, CloneSkip, st);
    T(st.failed == 0 && st.done == want, "copia tudo, com o total certo");
    T(FileExists(b + L"\\Downloads\\Revolution Macro\\config\\a\u00e7\u00e3o.json"), "copia nome com acento");
    T(GetFileAttributesW(LongPath(b + lng.substr(a.size()) + L"\\x.txt").c_str()) != INVALID_FILE_ATTRIBUTES, "copia caminho maior que 260");
    T(!FileExists(b + L"\\ntuser.dat") && !DirExists(b + L"\\AppData\\Local\\Temp") && !DirExists(b + L"\\AppData\\Roaming\\Microsoft\\Protect") && !DirExists(b + L"\\atalho"), "nao copia lixo, chaves e links");
    T(FileExists(b + L"\\AppData\\Local\\Prog\\c.ini"), "copia configuracao de programa");
    RetargetLinks(b + L"\\Desktop", a, b); Prog r;
    T(ReadLink(b + L"\\Desktop\\Rev.lnk", r) && StartsWithDir(r.exe, b) && r.args == L"-x 1", "atalho do clone aponta para o clone");
    ReadLink(a + L"\\Desktop\\Rev.lnk", r); T(StartsWithDir(r.exe, a), "atalho do original nao mudou");

    Prog p2{ L"Com: ruim?", b + L"\\Downloads\\Setup.exe", L"", L"" };
    SaveProgs(L"Teste", { lp, p2 }); auto l = LoadProgs(L"Teste");
    T(l.size() == 2 && l[0].exe == lp.exe && l[0].args == lp.args && l[1].nome == p2.nome, "salva e le a lista de programas");
    auto count = [&] { int n = 0; ListDir(b + STARTMENU + L"\\Startup", [&](const std::wstring& n2, const WIN32_FIND_DATAW&) { if (IsOurLink(n2)) n++; }); return n; };
    T(SyncStartup(L"Teste", b) && count() == 2, "cria atalhos em Inicializar");
    SaveProgs(L"Teste", { lp }); SyncStartup(L"Teste", b); T(count() == 1, "tirar programa tira o atalho");
    T(LoadProgs(L"Teste").size() == 1, "lista encolhe");
    T(!SyncStartup(L"Teste", R + L"\\naoexiste") && !DirExists(R + L"\\naoexiste"), "perfil nunca aberto: nao cria pasta");

    auto f = ScanPrograms(a, 0, false); bool rev = false, setup = false; for (auto& x : f) { if (Stem(x.p.exe) == L"RevolutionMacro") rev = true; if (Stem(x.p.exe) == L"Setup") setup = true; }
    T(rev && !setup, "acha o Revolution e ignora instalador");
    T(!f.empty() && Stem(f[0].p.exe) == L"RevolutionMacro", "Revolution vem primeiro");
    std::wstring v = R + L"\\Roblox\\Versions\\"; Put(v + L"version-bbb\\RobloxPlayerBeta.exe", 1);
    Prog rb{ L"Roblox", v + L"version-aaa\\RobloxPlayerBeta.exe", L"", L"" };
    T(HealProg(rb) && rb.exe == v + L"version-bbb\\RobloxPlayerBeta.exe", "segue a atualizacao do Roblox");

    HANDLE lock = CreateFileW((a + L"\\Downloads\\Setup.exe").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    T(DeleteTree(a) > 0, "avisa quando sobra arquivo em uso"); CloseHandle(lock);
    T(DeleteTree(a) == 0 && !DirExists(a), "apaga tudo, ate somente leitura e caminho longo");
    T(FileExists(fora + L"\\nao_apague.txt"), "apagar nao entra no link");
    wchar_t me[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, me); std::wstring u = std::wstring(me).substr(0, std::wstring(me).find_last_of(L'\\'));
    T(!SafeToDeleteProfileDir(me) && !SafeToDeleteProfileDir(u) && !SafeToDeleteProfileDir(u + L"\\Public") && !SafeToDeleteProfileDir(u + L"\\Default") && !SafeToDeleteProfileDir(L"C:\\Windows") &&
      !SafeToDeleteProfileDir(u + L"\\x\\y") && !SafeToDeleteProfileDir(u + L"\\..") && !SafeToDeleteProfileDir(L"") && SafeToDeleteProfileDir(u + L"\\Macro9"), "trava: so apaga pasta de perfil");
    g_idioma = IDIOMA_PT; T(GbText(19756849561ull) == "18,4 GB" && !strcmp(TR("Perfis"), "Perfis") && TRScript("== PRONTO") == "== PRONTO", "portugues");
    g_idioma = IDIOMA_EN; T(GbText(19756849561ull) == "18.4 GB" && !strcmp(TR("Perfis"), "Profiles") && !wcscmp(TRW(L"Sair"), L"Quit") && !strcmp(TR(I_PLAY "  Abrir"), I_PLAY "  Open") && TRScript("Say '== PRONTO'") == "Say '== DONE'", "ingles");
    g_idioma = IDIOMA_AUTO; fprintf(g_tf, "      automatico neste PC: %s\n", IsPt() ? "portugues" : "ingles"); g_idioma = IDIOMA_EN;
    if (FILE* f = _wfopen((AppDir() + L"\\script_en.ps1").c_str(), L"w")) { for (const char* s : { PS_COMMON, PS_INSTALL, PS_UPDATE, PS_FW_LOCK, PS_FW_OPEN, PS_UNINSTALL, PS_LIGHT, PS_CLONE_REG, PS_BOOT_ON, PS_BOOT_OFF }) fprintf(f, "& {\n%s\n}\n", TRScript(s).c_str()); fclose(f); }
    {   // roda de verdade (sem admin, nada que mexa no PC) um script maior que o limite da linha de comando, com acento
        std::string body = "Say \"versao=$(TsVer)\"; Say 'ação ok'\n# " + std::string(60000, 'x') + "\n", out;
        size_t n = TRScript(PS_COMMON).size() + TRScript(PS_INSTALL).size();
        fprintf(g_tf, "      maior script (instalar): %u letras\n", (unsigned)n);
        RunPSRaw("& {\n" + std::string(PS_COMMON) + "\n" + body + "\n} 2>&1 | ForEach-Object { [Console]::Out.WriteLine([string]$_) }", &out, false);
        T(out.find("versao=10.") != std::string::npos && out.find("ação ok") != std::string::npos, "script grande pela entrada padrao (70 mil letras)");
    }
    fprintf(g_tf, g_bad ? "\n%d FALHAS\n" : "\nTUDO OK\n", g_bad); fclose(g_tf);
    DeleteTree(R);
    return g_bad;
}

// abre direto numa pagina (para conferir o visual): EASYRDP_DEMO_PAGE = perfis, monitor, telao, programas, clonar, editar, excluir
static void DemoPage()
{
    static bool done = false; if (done || !g_navReady || ImGui::GetTime() < 2) return;
    done = true;
    wchar_t b[32] = L""; GetEnvironmentVariableW(L"EASYRDP_DEMO_PAGE", b, 32); std::wstring p = b;
    if (p.empty()) return;
    g_page = P_PROFILES; Profile& f = g_profiles[0];
    if (p == L"inicio") g_page = P_HOME;
    if (p == L"config") g_page = P_SETTINGS;
    if (p == L"novo") g_newOpen = true;
    if (p == L"monitor" || p == L"telao") g_page = P_MONITOR;
    if (p == L"telao") SetTelao(true);
    if (p == L"programas") OpenPrograms(f);
    if (p == L"clonar") OpenClone(f);
    if (p == L"excluir") { g_delName = f.name; g_delOpen = true; }
    if (p == L"editar") { g_editName = f.name; g_editOpen = true; }
}
