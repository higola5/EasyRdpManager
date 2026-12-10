// Janelinhas novas: programas ao iniciar e clonar perfil.
#pragma once

// ---------------------------------------------------------------- programas ao iniciar
static bool g_prOpen = false;
static std::wstring g_prName, g_prPath;
static std::vector<Prog> g_prSel;
static char g_prFind[64] = "";
static std::string g_prMsg;
static bool g_prBoot = false, g_prPw = false, g_prLogged = false;
static DWORD g_prSession = 0;

static void OpenPrograms(const Profile& p)
{
    g_prName = p.name; g_prPath = p.path; g_prSel = p.progs; g_prFind[0] = 0; g_prMsg.clear();
    g_prBoot = p.boot; g_prPw = p.savedPw; g_prSession = p.session; g_prLogged = p.state != 0;
    g_prOpen = true;
    StartScan(p.name, p.path, p.session, p.state != 0);
}

static void SavePrograms()
{
    SaveProgs(g_prName, g_prSel);
    g_refreshProfiles = true;       // o proximo ciclo cria os atalhos no perfil
}

static void BrowseProgram()
{
    wchar_t file[MAX_PATH] = L"";
    std::wstring start = g_prPath.empty() ? L"" : g_prPath + L"\\Downloads";
    OPENFILENAMEW of{}; of.lStructSize = sizeof(of);
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = !IsPt() ? L"Programs\0*.exe;*.ahk;*.bat;*.cmd;*.lnk\0All files\0*.*\0" :
                     L"Programas\0*.exe;*.ahk;*.bat;*.cmd;*.lnk\0Todos os arquivos\0*.*\0";
    of.lpstrFile = file; of.nMaxFile = MAX_PATH;
    of.lpstrInitialDir = start.empty() ? nullptr : start.c_str();
    of.lpstrTitle = TRW(L"Escolha o programa");
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return;
    Prog p{ Stem(file), file, L"", L"" };
    if (Ext(file) == L".lnk" && !ReadLink(file, p)) { g_prMsg = TR("Não consegui ler esse atalho."); return; }
    wchar_t users[MAX_PATH] = L""; DWORD n = MAX_PATH; GetProfilesDirectoryW(users, &n);
    if (StartsWithDir(p.exe, users) && !StartsWithDir(p.exe, g_prPath) && Lower(p.exe).find(L"\\public\\") == std::wstring::npos)
    { g_prMsg = TR("Esse arquivo é de outra conta e o perfil não consegue abrir. Copie para dentro do perfil."); return; }
    for (auto* s : { &p.nome, &p.exe, &p.args, &p.dir }) if (s->find(L'|') != std::wstring::npos) { g_prMsg = TR("O nome do arquivo não pode ter o símbolo |."); return; }
    for (auto& s : g_prSel) if (ProgKey(s) == ProgKey(p)) return;
    g_prMsg.clear();
    g_prSel.push_back(p); SavePrograms();
}

// linha da lista: caixinha, nome e de onde e
static bool ProgRow(const Prog& p, bool on, bool running, int id)
{
    ImGui::PushID(id);
    ImVec2 a = ImGui::GetCursorScreenPos(); float w = ImGui::GetContentRegionAvail().x, h = S(48);
    bool click = ImGui::InvisibleButton("##row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on || hov) dl->AddRectFilled(a, a + ImVec2(w, h), on ? Alpha(C_ACCENT, hov ? 44 : 30) : IM_COL32(255, 255, 255, 10), S(8));
    ImVec2 c = a + ImVec2(S(12), h * 0.5f - S(9));
    if (on) dl->AddRectFilled(c, c + ImVec2(S(18), S(18)), C_ACCENT, S(5)); else dl->AddRect(c, c + ImVec2(S(18), S(18)), Alpha(C_MUTED, 150), S(5), 0, S(1.5f));
    if (on) { ImVec2 k[3] = { c + ImVec2(S(4.5f), S(9.5f)), c + ImVec2(S(7.8f), S(12.8f)), c + ImVec2(S(13.5f), S(5.8f)) }; dl->AddPolyline(k, 3, IM_COL32_WHITE, 0, S(2)); }
    float tagW = 0;
    if (running) { const char* t = TR("aberto agora"); ImVec2 ts = ImGui::CalcTextSize(t); tagW = ts.x + S(20); dl->AddText(ImVec2(a.x + w - S(12) - ts.x, a.y + (h - ts.y) * 0.5f), C_GREEN, t); }
    ImVec4 clip(a.x, a.y, a.x + w - S(12) - tagW, a.y + h);
    std::string nm = W2U(p.nome), ex = W2U(p.exe);
    dl->AddText(g_fBold, g_fBold->FontSize, a + ImVec2(S(42), S(4)), C_TEXT, nm.c_str(), nullptr, 0, &clip);
    dl->AddText(g_fUI, g_fUI->FontSize * 0.82f, a + ImVec2(S(42), S(26)), Alpha(C_MUTED, 190), ex.c_str(), nullptr, 0, &clip);
    ImGui::PopID();
    return click;
}

static void ModalProgramas()
{
    if (g_prOpen) { ImGui::OpenPopup("##programas"); g_prOpen = false; }
    ModalStyleBegin();
    CenterNext(560);
    if (ImGui::BeginPopupModal("##programas", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        std::wstring sec = L"perfil." + Lower(g_prName);
        bool close = DismissModal();
        ImGui::PushFont(g_fTitle); ImGui::TextUnformatted(TR("Programas ao iniciar")); ImGui::PopFont();
        TextWrappedColored(C_MUTED, (TR("Abrem sozinhos quando ") + W2U(g_prName) + TR(" entrar.")).c_str());
        ImGui::Dummy(ImVec2(0, S(2)));

        if (Check(TR("Abrir este perfil quando o PC ligar"), &g_prBoot)) { IniSet(sec, L"boot", g_prBoot ? L"1" : L"0"); g_refreshProfiles = true; }
        if (g_prBoot && !g_prPw) TextWrappedColored(C_AMBER, TR(I_WARN "  Precisa da senha salva. Abra o perfil uma vez e marque Lembrar a senha."));

        ImGui::PushItemWidth(-1);
        ImGui::InputTextWithHint("##busca", TR("procurar programa"), g_prFind, sizeof g_prFind);
        ImGui::PopItemWidth();

        std::vector<Found> found; { std::lock_guard<std::mutex> l(g_scanMx); if (g_scanFor == g_prName) found = g_found; }
        std::wstring find = Lower(U2W(g_prFind));
        auto match = [&](const Prog& p) { return find.empty() || Lower(p.nome).find(find) != std::wstring::npos || Lower(Stem(p.exe)).find(find) != std::wstring::npos; };
        float lh = ImClamp(ImGui::GetMainViewport()->Size.y - S(400), S(150), S(300));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(14, 16, 20, 255));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(6), S(6)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, S(2)));
        ImGui::BeginChild("##lista", ImVec2(0, lh), ImGuiChildFlags_AlwaysUseWindowPadding);
        int id = 0, del = -1; const Found* add = nullptr;
        // escolhidos primeiro
        for (size_t i = 0; i < g_prSel.size(); i++)
        {
            if (!match(g_prSel[i])) { id++; continue; }
            bool run = false; for (auto& f : found) if (Lower(f.p.exe) == Lower(g_prSel[i].exe)) run = f.running;
            if (ProgRow(g_prSel[i], true, run, id++)) del = (int)i;
        }
        for (auto& f : found)
        {
            id++;
            bool sel = false; for (auto& s : g_prSel) if (Lower(s.exe) == Lower(f.p.exe)) sel = true;
            if (sel || !match(f.p)) continue;
            if (ProgRow(f.p, false, f.running, 1000 + id)) add = &f;
        }
        if (g_scanning) { ImGui::Dummy(ImVec2(0, S(6))); ImGui::Dummy(ImVec2(S(8), 0)); ImGui::SameLine(); Spinner(S(8), C_ACCENT); ImGui::SameLine(0, S(10)); TextColored(C_MUTED, TR("Procurando programas...")); }
        else if (found.empty() && g_prSel.empty()) { ImGui::Dummy(ImVec2(0, S(6))); TextWrappedColored(C_MUTED, g_prPath.empty() ? TR("Abra o perfil uma vez para eu achar os programas dele.") : TR("Não achei nada. Use Escolher arquivo.")); }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        if (del >= 0) { g_prSel.erase(g_prSel.begin() + del); SavePrograms(); }
        else if (add && g_prSel.size() < 30) { g_prSel.push_back(add->p); SavePrograms(); }

        if (!g_prMsg.empty()) TextWrappedColored(C_AMBER, g_prMsg.c_str());
        else if (g_prLogged) TextWrappedColored(C_MUTED, TR("Vale na próxima vez que o perfil entrar do zero."));
        ImGui::Dummy(ImVec2(0, S(2)));
        if (Secondary(TR(I_FOLDER "  Escolher arquivo"))) BrowseProgram();
        ImGui::SameLine();
        if (Secondary(TR(I_REFRESH "  Procurar de novo"), ImVec2(0, 0), !g_scanning)) StartScan(g_prName, g_prPath, g_prSession, g_prLogged);
        ImGui::SameLine();
        float bw = S(110);
        ImGui::SetCursorPosX(RightAlign(bw));
        if (Primary(TR("Pronto"), ImVec2(bw, 0))) close = true;
        if (close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ModalStyleEnd();
}

// ---------------------------------------------------------------- clonar
static bool g_clOpen = false, g_clSave = true, g_clRunning = false;
static std::wstring g_clSrc, g_clPath;
static char g_clName[32] = "", g_clPw[128] = "", g_clPw2[128] = "";
static std::string g_clErr;

static void OpenClone(const Profile& p)
{
    g_clSrc = p.name; g_clPath = p.path; g_clRunning = p.state != 0; g_clErr.clear(); g_clSave = true;
    Wipe(g_clPw, sizeof g_clPw); Wipe(g_clPw2, sizeof g_clPw2);
    // sugere o proximo nome livre: Macro1 -> Macro2
    std::wstring base = p.name; while (!base.empty() && iswdigit(base.back())) base.pop_back();
    if (base.empty()) base = TRW(L"Perfil");
    if (base.size() > 17) base.resize(17);
    for (int i = 2; i < 999; i++)
    {
        std::wstring c = base + std::to_wstring(i); bool used = false;
        for (auto& q : g_profiles) if (Lower(q.name) == Lower(c)) used = true;
        if (!used) { snprintf(g_clName, sizeof g_clName, "%s", W2U(c).c_str()); break; }
    }
    g_clOpen = true;
}

static void ModalClonar()
{
    if (g_clOpen) { ImGui::OpenPopup("##clonar"); g_clOpen = false; }
    ModalStyleBegin();
    CenterNext(460);
    if (ImGui::BeginPopupModal("##clonar", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        bool close = DismissModal();
        std::string src = W2U(g_clSrc);
        ULONGLONG size = DiskOf(g_clSrc), freeB = FreeSpace(g_clPath);
        ImGui::PushFont(g_fTitle); ImGui::Text(TR("Clonar %s"), src.c_str()); ImGui::PopFont();
        TextWrappedColored(C_MUTED, (TR("Cria outro perfil com os mesmos arquivos e programas, separado. Usa até ") + (size ? GbText(size) : std::string("...")) + TR(" (livre: ") + GbText(freeB) + ").").c_str());
        if (g_clRunning) TextWrappedColored(C_AMBER, TR(I_WARN "  Ele está ligado. Encerre a sessão antes, para copiar tudo certinho."));
        ImGui::Dummy(ImVec2(0, S(2)));
        ImGui::PushItemWidth(-1);
        FieldLabel(TR("Nome do novo"));
        ImGui::InputTextWithHint("##cnome", TR("ex: Macro2"), g_clName, sizeof g_clName, ImGuiInputTextFlags_CharsNoBlank);
        FieldLabel(TR("Senha do novo"));
        ImGui::InputTextWithHint("##cpw", TR("senha da conta"), g_clPw, sizeof g_clPw, ImGuiInputTextFlags_Password);
        ImGui::InputTextWithHint("##cpw2", TR("repita a senha"), g_clPw2, sizeof g_clPw2, ImGuiInputTextFlags_Password);
        ImGui::PopItemWidth();
        Check(TR("Lembrar a senha"), &g_clSave);
        TextWrappedColored(C_MUTED, TR("Os logins (Roblox, navegador) podem pedir para entrar de novo no perfil novo."));
        if (!g_clErr.empty()) TextWrappedColored(C_RED, g_clErr.c_str());
        ImGui::Dummy(ImVec2(0, S(4)));
        float bw = S(120);
        ImGui::SetCursorPosX(RightAlign(bw * 2 + S(10)));
        if (Secondary(TR("Cancelar"), ImVec2(bw, 0))) close = true;
        ImGui::SameLine();
        if (Primary(TR(I_COPY "  Clonar"), ImVec2(bw, 0), !g_busy))
        {
            std::string err, nm = g_clName;
            if (!ValidName(nm, err)) g_clErr = err;
            else if (strlen(g_clPw) < 4) g_clErr = TR("A senha precisa ter pelo menos 4 caracteres.");
            else if (strcmp(g_clPw, g_clPw2) != 0) g_clErr = TR("As senhas não são iguais.");
            else if (size && freeB < size + (2ull << 30)) g_clErr = TR("Falta espaço no disco.");
            else if (!CreateProfile(nm, g_clPw, err)) g_clErr = err;
            else
            {
                std::wstring w = U2W(nm), so = L"perfil." + Lower(g_clSrc), sn = L"perfil." + Lower(w), from = g_clSrc;
                IniSet(sn, L"res", IniGet(so, L"res", L"1920x1080"));
                IniSet(sn, L"som", IniGet(so, L"som", L"0"));
                IniSet(sn, L"leve", IniGet(so, L"leve", L"1"));
                IniSet(sn, L"otimizado", L"0");
                if (g_clSave) SavePassword(w, g_clPw);
                ForgetPhotoCache(w);
                CopyFileW(PhotoFile(from).c_str(), PhotoFile(w).c_str(), FALSE);
                g_clone.st.total = 0; g_clone.st.done = 0;
                StartTask(TR("Clonando ") + src + TR(" para ") + nm, [from, w] { CloneProfileFiles(from, w); });
                g_refreshProfiles = true;
                close = true;
            }
        }
        if (close) { Wipe(g_clPw, sizeof g_clPw); Wipe(g_clPw2, sizeof g_clPw2); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    ModalStyleEnd();
}
