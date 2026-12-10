// Monitoramento: todos os perfis ao vivo numa tela so.
// A imagem e a propria janela do perfil, espelhada pelo Windows (DWM): nao grava nem copia nada, quase nao gasta.
#pragma once

struct Thumb { HWND src = nullptr; HTHUMBNAIL h = nullptr; bool used = false; };
static std::map<std::wstring, Thumb> g_thumbs;
static std::map<std::wstring, HWND> g_viewWnd;     // nome em minusculo -> janela do perfil
static bool g_telao = false;                       // tela cheia

// avisa as janelas escondidas que tem alguem olhando: enquanto o aviso chega, elas se redesenham (continuam invisiveis)
static void FindViewerWindows()
{
    static double last = -10; double now = ImGui::GetTime();
    if (now - last < 1.0) return;
    last = now;
    for (auto& p : g_profiles) if (p.viewerOpen) SignalViewer(p.name, L"_vigiar");
    g_viewWnd.clear();
    std::map<DWORD, bool> pids; for (DWORD p : ViewerPids()) pids[p] = true;
    struct Ctx { std::map<DWORD, bool>* pids; } ctx{ &pids };
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
        if (!((Ctx*)l)->pids->count(pid) || !IsWindowVisible(h)) return TRUE;
        wchar_t t[128] = L""; GetWindowTextW(h, t, 128);
        std::wstring s = t; size_t p = s.find(L"·  ");      // "RDP 1  ·  Nome" ou so TR("Nome")
        if (p != std::wstring::npos) s = s.substr(p + 3);
        for (auto& pr : g_profiles) if (Lower(pr.name) == Lower(s)) g_viewWnd[Lower(s)] = h;
        return TRUE;
    }, (LPARAM)&ctx);
}

static void ThumbsBegin() { for (auto& t : g_thumbs) t.second.used = false; }
static void ThumbsEnd()
{
    for (auto it = g_thumbs.begin(); it != g_thumbs.end();)
        if (!it->second.used) { if (it->second.h) DwmUnregisterThumbnail(it->second.h); it = g_thumbs.erase(it); } else ++it;
}

// desenha a janela do perfil dentro de [a,b], cortada por [ca,cb] (area visivel)
static bool DrawThumb(const std::wstring& name, ImVec2 a, ImVec2 b, ImVec2 ca, ImVec2 cb)
{
    auto w = g_viewWnd.find(Lower(name));
    if (w == g_viewWnd.end() || !IsWindow(w->second)) return false;
    auto& t = g_thumbs[Lower(name)];
    if (t.src != w->second)
    {
        if (t.h) DwmUnregisterThumbnail(t.h);
        t.h = nullptr; t.src = w->second;
        if (FAILED(DwmRegisterThumbnail(g_hwnd, t.src, &t.h))) t.h = nullptr;
    }
    if (!t.h) return false;
    t.used = true;

    // so a tela do perfil, sem a barra de titulo e os botoes: e a maior area dentro da janela
    // (a miniatura nao inclui a borda invisivel da janela, por isso a medida do DWM e nao GetWindowRect)
    SIZE sz{}; RECT wr{}, best{}; LONG area = 0;
    if (FAILED(DwmQueryThumbnailSourceSize(t.h, &sz)) || FAILED(DwmGetWindowAttribute(t.src, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof wr)) || wr.right <= wr.left || wr.bottom <= wr.top) return false;
    for (HWND c = GetWindow(t.src, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
    {
        RECT r; if (!GetWindowRect(c, &r)) continue;
        LONG s = (r.right - r.left) * (r.bottom - r.top);
        if (s > area) { area = s; best = r; }
    }
    if (!area) best = wr;
    float kx = (float)sz.cx / (wr.right - wr.left), ky = (float)sz.cy / (wr.bottom - wr.top);
    float sx = (best.left - wr.left) * kx, sy = (best.top - wr.top) * ky, sw = (best.right - best.left) * kx, sh = (best.bottom - best.top) * ky;

    ImVec2 va = ImMax(a, ca), vb = ImMin(b, cb);       // parte que aparece (a pagina pode estar rolada)
    bool show = vb.x > va.x + 1 && vb.y > va.y + 1 && ImGui::GetTopMostPopupModal() == nullptr;
    DWM_THUMBNAIL_PROPERTIES p{};
    p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY;
    p.fVisible = show; p.opacity = 255;
    if (show)
    {
        float fx0 = (va.x - a.x) / (b.x - a.x), fx1 = (vb.x - a.x) / (b.x - a.x), fy0 = (va.y - a.y) / (b.y - a.y), fy1 = (vb.y - a.y) / (b.y - a.y);
        p.rcDestination = { (LONG)va.x, (LONG)va.y, (LONG)vb.x, (LONG)vb.y };
        p.rcSource = { (LONG)(sx + sw * fx0), (LONG)(sy + sh * fy0), (LONG)(sx + sw * fx1), (LONG)(sy + sh * fy1) };
    }
    DwmUpdateThumbnailProperties(t.h, &p);
    return true;
}

// tela cheia sem borda (Esc sai)
static void SetTelao(bool on)
{
    static WINDOWPLACEMENT wp{ sizeof(wp) };
    if (on == g_telao) return;
    g_telao = on;
    LONG_PTR st = GetWindowLongPtrW(g_hwnd, GWL_STYLE);
    if (on)
    {
        MONITORINFO mi{ sizeof(mi) };
        GetWindowPlacement(g_hwnd, &wp);
        GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, st & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    else
    {
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, st | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g_hwnd, &wp);
        SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

static void MonitorTile(Profile& p, ImVec2 size, const SysStatus& st)
{
    ImGui::PushID(p.nameU.c_str());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetCursorScreenPos(), b = a + size;
    float foot = S(44), in = S(1);
    ImVec2 va = a + ImVec2(in, in), vb(b.x - in, b.y - foot);

    ImGui::SetNextItemAllowOverlap();
    bool click = ImGui::InvisibleButton("##tile", size);
    bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(a, b, C_CARD, S(10));
    dl->AddRectFilled(va, vb, IM_COL32(9, 10, 13, 255), S(10), ImDrawFlags_RoundCornersTop);

    ImVec2 ca = ImGui::GetWindowPos(), cb = ca + ImGui::GetWindowSize();
    bool live = DrawThumb(p.name, va, vb, ca, cb);
    bool canOpen = st.Ready() && !p.disabled && !p.isMe;
    if (!live)
    {
        ImVec2 c = (va + vb) * 0.5f;
        bool roomy = vb.y - va.y > S(130);
        DrawAvatar(c - ImVec2(0, roomy ? S(24) : 0), S(24), p.name, p.nameU);
        if (roomy)
        {
            ImGui::SetCursorScreenPos(ImVec2(c.x - S(55), c.y + S(14)));
            if (Secondary(TR(I_PLAY "  Abrir"), ImVec2(S(110), 0), canOpen && !p.viewerOpen)) OpenOrAsk(p);
        }
    }
    dl->AddRect(a, b, hov ? Alpha(C_ACCENT, 170) : C_BORDER, S(10));

    // rodape: bolinha de estado, nome e numeros
    ImU32 sc = p.state == 1 ? C_GREEN : p.state == 2 ? C_AMBER : C_MUTED;
    float fy = b.y - foot, fh = ImGui::GetFontSize();
    dl->AddCircleFilled(ImVec2(a.x + S(16), fy + foot * 0.5f), S(4), sc, 16);
    std::string nm = std::to_string(p.num) + "  " + p.nameU;
    float nmW = g_fBold->CalcTextSizeA(g_fBold->FontSize, FLT_MAX, 0, nm.c_str()).x;
    dl->PushClipRect(a, ImVec2(b.x - S(10), b.y), true);
    dl->AddText(g_fBold, g_fBold->FontSize, ImVec2(a.x + S(28), fy + (foot - fh) * 0.5f), C_TEXT, nm.c_str());
    dl->PopClipRect();
    if (p.state)
    {
        float room = size.x - S(28) - nmW - S(26);
        std::vector<std::string> parts = StatParts(p);       // do mais importante pro menos: CPU, GPU, RAM, tempo
        std::string s;
        for (auto& x : parts) { std::string t = s.empty() ? x : s + "   " + x; if (ImGui::CalcTextSize(t.c_str()).x > room) break; s = t; }
        ImVec2 ts = ImGui::CalcTextSize(s.c_str());
        dl->AddText(ImVec2(b.x - S(14) - ts.x, fy + (foot - fh) * 0.5f), C_MUTED, s.c_str());
    }
    if (hov && live) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (click && live) { SetTelao(false); SignalViewer(p.name, L"_mostrar"); p.viewerVisible = true; }
    ImGui::PopID();
}

static void PageMonitor(const SysStatus& st)
{
    FindViewerWindows();
    if (g_telao && ImGui::IsKeyPressed(ImGuiKey_Escape)) SetTelao(false);
    float titleY = ImGui::GetCursorPosY();
    PageHeader(TR("Monitoramento"), "");
    float after = ImGui::GetCursorPosY();

    int n = (int)g_profiles.size(), closed = 0;
    for (auto& p : g_profiles) if (!p.viewerOpen && p.savedPw && !p.disabled && !p.isMe) closed++;
    float w1 = S(140), w2 = g_telao ? S(110) : S(140);
    ImGui::SetCursorPos(ImVec2(RightAlign(w2 + (closed ? w1 + S(10) : 0)), titleY + S(2)));
    if (closed)
    {
        if (Primary(TR(I_PLAY "  Abrir todos"), ImVec2(w1, 0), st.Ready() && g_openQueue.empty())) QueueOpenAll(false);
        ImGui::SameLine(0, S(10)); ImGui::SetCursorPosY(titleY + S(2));
    }
    if (Secondary(g_telao ? TR(I_CLOSE "  Voltar") : TR(I_FULL "  Tela cheia"), ImVec2(w2, 0), n > 0)) SetTelao(!g_telao);
    ImGui::SetCursorPosY(after);

    if (!n) { TextColored(C_MUTED, TR("Nenhum perfil ainda. Crie um em Perfis.")); return; }

    // escolhe quantas colunas deixam as telas maiores cabendo tudo; se ficar pequeno demais, rola a pagina
    ImVec2 av = ImGui::GetContentRegionAvail();
    float gap = S(14), foot = S(44); int cols = 1; float best = 0;
    for (int c = 1; c <= n; c++)
    {
        int rows = (n + c - 1) / c;
        float tw = (av.x - gap * (c - 1)) / c, th = (av.y - gap * (rows - 1)) / rows;
        tw = std::min(tw, (th - foot) * 16 / 9);
        if (tw > best * 0.88f) { best = tw; cols = c; }      // quase igual: prefere lado a lado
    }
    if (best < S(280)) { cols = std::max(1, (int)((av.x + gap) / (S(280) + gap))); best = (av.x - S(12) - gap * (cols - 1)) / cols; }
    ImVec2 size(floorf(best), floorf(best * 9 / 16 + foot)), o = ImGui::GetCursorPos();
    if (g_telao) o.x += std::max(0.0f, floorf((av.x - cols * size.x - gap * (cols - 1)) * 0.5f));
    for (int i = 0; i < n; i++)
    {
        ImGui::SetCursorPos(ImVec2(o.x + (i % cols) * (size.x + gap), o.y + (i / cols) * (size.y + gap)));
        MonitorTile(g_profiles[i], size, st);
    }
    ImGui::SetCursorPos(ImVec2(o.x, o.y + ((n + cols - 1) / cols) * (size.y + gap) - gap));
    ImGui::Dummy(ImVec2(0, 0));
}
