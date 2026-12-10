// So na versao de teste (testes\testar.ps1): perfis de mentira e teste das funcoes de arquivo.
// Nao cria conta, nao mexe no registro e nao usa os dados de verdade do app.
#pragma once

static void RefreshProfiles()
{
    static std::vector<Profile> base;
    if (base.empty())
    {
        wchar_t dir[MAX_PATH]; GetEnvironmentVariableW(L"EASYRDP_DEMO_DIR", dir, MAX_PATH);
        wchar_t ses[16] = L"0"; GetEnvironmentVariableW(L"EASYRDP_DEMO_SESSION", ses, 16);
        wchar_t cnt[16] = L"4"; GetEnvironmentVariableW(L"EASYRDP_DEMO_COUNT", cnt, 16);
        FILETIME ft; GetSystemTimeAsFileTime(&ft); LONGLONG now = ((LONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
        for (int i = 0; i < _wtoi(cnt); i++)
        {
            Profile p; p.name = L"Macro" + std::to_wstring(i + 1); p.nameU = W2U(p.name);
            wchar_t real[64] = L"";      // EASYRDP_DEMO_REAL: primeiro perfil com o nome de um de verdade (so para ver o espelho da janela)
            if (i == 0 && GetEnvironmentVariableW(L"EASYRDP_DEMO_REAL", real, 64) && real[0]) { p.name = real; p.nameU = W2U(p.name); }
            p.savedPw = true; p.state = i == 3 ? 0 : i == 2 ? 2 : 1; p.session = (DWORD)_wtoi(ses);
            p.logon = p.state ? now - (i * 37 + 12) * 60ll * 10000000 * (i == 1 ? 40 : 1) : 0;
            p.path = std::wstring(dir) + L"\\Users\\" + p.name; p.otimizado = true;
            base.push_back(p);
        }
    }
    auto list = base;
    for (auto& p : list)
    {
        std::wstring sec = L"perfil." + Lower(p.name);
        p.boot = IniGet(sec, L"boot", L"0") == L"1"; p.progs = LoadProgs(p.name);
        p.leve = IniGet(sec, L"leve", L"1") == L"1";
        p.viewerOpen = ViewerRunning(p.name);
        if (HANDLE ev = OpenEventW(SYNCHRONIZE, FALSE, (ViewerKey(p.name) + L"_visivel").c_str())) { p.viewerVisible = WaitForSingleObject(ev, 0) == WAIT_OBJECT_0; CloseHandle(ev); }
        DiskTrack(p.name, p.path);
    }
    ApplyOrder(list); SaveOrder(list);
    g_profiles = list;
}

static int SelfTest();
