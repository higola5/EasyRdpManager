// EasyRdp Viewer - abre um perfil (conta local) via RDP em 127.0.0.2 dentro de uma janela propria.
// "Esconder" tira a janela da tela SEM minimizar nem desconectar: a sessao continua sendo
// desenhada e programas que leem a tela (macros) continuam funcionando.
// Uso: RdpViewer.exe --user NOME [--res 1920x1080] [--som 0|1]
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Windows.Forms;

[ComImport, Guid("C1E6743A-41C1-4A74-832A-0DD06C1C7A0E"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IMsTscNonScriptable
{
    void SetClearTextPassword([MarshalAs(UnmanagedType.BStr)] string pw);
}

[ComImport, Guid("56FDF342-FD6D-11d0-958A-006097C9A090"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface ITaskbarList
{
    void HrInit();
    void AddTab(IntPtr hwnd);
    void DeleteTab(IntPtr hwnd);
    void ActivateTab(IntPtr hwnd);
    void SetActiveAlt(IntPtr hwnd);
}

[ComImport, Guid("56FDF344-FD6D-11d0-958A-006097C9A090")]
class TaskbarListClass { }

class RdpControl : AxHost
{
    // MsRdpClient9NotSafeForScripting
    public RdpControl() : base("8B918B82-7985-4C24-89DF-C33AD2BBFBCD") { }
}

// Textos: escritos em portugues no codigo; em ingles quando o Manager abre com --idioma en (padrao).
static class Txt
{
    public static bool Pt = false;
    static readonly Dictionary<string, string> En = new Dictionary<string, string>
    {
        { "EasyRdp - senha", "EasyRdp - password" },
        { "Senha da conta ", "Password for account " },
        { "Lembrar a senha neste PC (fica criptografada)", "Remember password on this PC (encrypted)" },
        { "Conectar", "Connect" },
        { "Cancelar", "Cancel" },
        { "Esconder (continua rodando)", "Hide (keeps running)" },
        { "Reconectar", "Reconnect" },
        { "Sair de vez", "Quit for real" },
        { "Mostrar ", "Show " },
        { "Esconder", "Hide" },
        { "Ja esta conectado.", "Already connected." },
        { "Sem senha - clique em Reconectar.", "No password - click Reconnect." },
        { "Conectando...", "Connecting..." },
        { "Conectado", "Connected" },
        { "Conectado (escondido)", "Connected (hidden)" },
        { "Conectado - pode usar Esconder", "Connected - you can use Hide" },
        { "Senha errada.\n", "Wrong password.\n" },
        { "Conexao caiu - tentando de novo em ", "Connection lost - trying again in " },
        { "Continua rodando. Clique duas vezes aqui para mostrar.", "Still running. Double-click here to show it." },
        { "Sair de vez desconecta ", "Quitting disconnects " },
        { " e o que le a tela la dentro (macro) PARA.\n\nSe so quer tirar da frente, use \"Esconder\".\n\nSair mesmo assim?", " and anything reading the screen inside (macro) STOPS.\n\nIf you just want it out of the way, use \"Hide\".\n\nQuit anyway?" },
        { "Abra os perfis pelo EasyRdpManager.", "Open your profiles from EasyRdpManager." }
    };
    public static string T(string s) { string e; return !Pt && En.TryGetValue(s, out e) ? e : s; }
}

static class Config
{
    public static string User = "";
    public static int W = 1920, H = 1080;
    public static bool Som = false;
    public static bool Leve = true;
    public static bool Escondido = false;   // abre direto perto do relogio
}

// Mesmo formato que o EasyRdpManager usa (DPAPI do usuario atual + entropia fixa).
static class Senha
{
    static readonly string Pasta = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "EasyRdpManager", "senhas");
    static readonly byte[] Extra = Encoding.UTF8.GetBytes("EasyRdpManager-v1");
    static string Arquivo { get { return Path.Combine(Pasta, Config.User.ToLowerInvariant() + ".dat"); } }

    public static string Carregar()
    {
        try
        {
            if (!File.Exists(Arquivo)) return null;
            return Encoding.UTF8.GetString(ProtectedData.Unprotect(File.ReadAllBytes(Arquivo), Extra, DataProtectionScope.CurrentUser));
        }
        catch { return null; }
    }

    public static void Salvar(string s)
    {
        Directory.CreateDirectory(Pasta);
        File.WriteAllBytes(Arquivo, ProtectedData.Protect(Encoding.UTF8.GetBytes(s), Extra, DataProtectionScope.CurrentUser));
    }

    public static void Apagar()
    {
        try { if (File.Exists(Arquivo)) File.Delete(Arquivo); } catch { }
    }
}

class PedirSenha : Form
{
    public TextBox Caixa = new TextBox();
    public CheckBox Lembrar = new CheckBox();

    public PedirSenha(string aviso)
    {
        Text = Txt.T("EasyRdp - senha");
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false; MinimizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(360, 150);
        Font = new Font("Segoe UI", 9.5f);

        var l = new Label { Text = (aviso ?? "") + Txt.T("Senha da conta ") + Config.User + ":", Location = new Point(14, 12), Size = new Size(332, 40) };
        Caixa.Location = new Point(14, 54); Caixa.Width = 332; Caixa.UseSystemPasswordChar = true;
        Lembrar.Text = Txt.T("Lembrar a senha neste PC (fica criptografada)");
        Lembrar.Location = new Point(14, 84); Lembrar.AutoSize = true; Lembrar.Checked = true;
        var ok = new Button { Text = Txt.T("Conectar"), DialogResult = DialogResult.OK, Location = new Point(176, 112), Width = 82 };
        var cancel = new Button { Text = Txt.T("Cancelar"), DialogResult = DialogResult.Cancel, Location = new Point(264, 112), Width = 82 };
        AcceptButton = ok; CancelButton = cancel;
        Controls.AddRange(new Control[] { l, Caixa, Lembrar, ok, cancel });
    }
}

class Janela : Form
{
    [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int val, int size);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetShellWindow();
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr h, int idx);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool DestroyIcon(IntPtr h);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern int GetPrivateProfileString(string sec, string key, string def, StringBuilder ret, int size, string file);
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct NOTIFYICONDATA
    {
        public int cbSize; public IntPtr hWnd; public int uID; public int uFlags; public int uCallbackMessage; public IntPtr hIcon;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string szTip;
        public int dwState, dwStateMask;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string szInfo;
        public int uTimeoutOrVersion;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string szInfoTitle;
        public int dwInfoFlags; public Guid guidItem; public IntPtr hBalloonIcon;
    }
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)] static extern bool Shell_NotifyIcon(int msg, ref NOTIFYICONDATA d);

    // aviso perto do relogio: sem som, com o icone do numero; desligavel nas Configuracoes do Manager
    void Avisar(string titulo, string texto)
    {
        try
        {
            var sb = new StringBuilder(16);
            GetPrivateProfileString("app", "avisos", "1", sb, sb.Capacity, Ini);
            if (sb.ToString() == "0") return;
            var flags = System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance;
            int id = (int)typeof(NotifyIcon).GetField("id", flags).GetValue(bandeja);
            var win = (NativeWindow)typeof(NotifyIcon).GetField("window", flags).GetValue(bandeja);
            var d = new NOTIFYICONDATA();
            d.cbSize = Marshal.SizeOf(typeof(NOTIFYICONDATA));
            d.hWnd = win.Handle; d.uID = id;
            d.uFlags = 0x10;                       // NIF_INFO
            d.szInfo = texto; d.szInfoTitle = titulo; d.szTip = "";
            d.hBalloonIcon = iconeAtual;
            d.dwInfoFlags = 0x4 | 0x20 | 0x10 | 0x80;   // NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME
            Shell_NotifyIcon(1 /*NIM_MODIFY*/, ref d);
        }
        catch { }
    }

    const int WM_SYSCOMMAND = 0x0112, SC_MINIMIZE = 0xF020;

    RdpControl rdp = new RdpControl();
    NotifyIcon bandeja = new NotifyIcon();
    Label status = new Label();
    System.Windows.Forms.Timer relogio = new System.Windows.Forms.Timer();
    ITaskbarList barra;

    string senha;
    bool lembrar;
    bool saindo, escondida, minimizada, maximizadaAntes, jaLogou, avisouBandeja;
    int numero = -1;
    IntPtr iconeAtual = IntPtr.Zero;
    int ultimoEstado;
    DateTime inicioConexao, conectouEm, reconectarEm = DateTime.MaxValue;
    Rectangle posicaoAntes;

    public Janela()
    {
        Text = Config.User;
        Font = new Font("Segoe UI", 9.5f);
        ClientSize = new Size(1280, 762);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = Color.FromArgb(15, 17, 21);
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

        var topo = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 44, Padding = new Padding(8, 7, 8, 0), BackColor = Color.FromArgb(23, 26, 33) };
        var bEsconder = Botao(Txt.T("Esconder (continua rodando)"), Color.FromArgb(79, 140, 255));
        var bReconectar = Botao(Txt.T("Reconectar"), Color.FromArgb(44, 48, 58));
        var bSair = Botao(Txt.T("Sair de vez"), Color.FromArgb(58, 34, 38));
        bSair.ForeColor = Color.FromArgb(255, 140, 140);
        bEsconder.Click += delegate { Esconder(); };
        bReconectar.Click += delegate { Conectar(); };
        bSair.Click += delegate { SairDeVez(); };
        status.AutoSize = true; status.ForeColor = Color.FromArgb(160, 166, 178); status.Margin = new Padding(12, 7, 0, 0);
        topo.Controls.AddRange(new Control[] { bEsconder, bReconectar, bSair, status });

        rdp.Dock = DockStyle.Fill;
        Controls.Add(rdp);
        Controls.Add(topo);
        rdp.BringToFront();

        var menu = new ContextMenuStrip();
        menu.Items.Add(Txt.T("Mostrar ") + Config.User, null, delegate { Mostrar(); });
        menu.Items.Add(Txt.T("Esconder"), null, delegate { Esconder(); });
        menu.Items.Add(new ToolStripSeparator());
        menu.Items.Add(Txt.T("Sair de vez"), null, delegate { SairDeVez(); });
        bandeja.Icon = Icon ?? SystemIcons.Application;
        bandeja.Text = Texto63("EasyRdp - " + Config.User);
        bandeja.ContextMenuStrip = menu;
        bandeja.Visible = true;
        bandeja.DoubleClick += delegate { Mostrar(); };

        try { barra = (ITaskbarList)new TaskbarListClass(); barra.HrInit(); } catch { barra = null; }

        // impede o PC de entrar em suspensao enquanto estiver aberto (a tela pode apagar normalmente)
        SetThreadExecutionState(0x80000000 | 0x00000001);

        relogio.Interval = 1000;
        relogio.Tick += delegate { Verificar(); AtualizarNumero(); AvisarVisivel(); Vigiar(); };
        HandleCreated += delegate { int on = 1; try { DwmSetWindowAttribute(Handle, 20, ref on, 4); } catch { } };
        if (Config.Escondido)
        {
            // ja nasce fora da tela (aberto pelo Manager em lote ou junto com o PC)
            var t = Screen.PrimaryScreen.WorkingArea;
            posicaoAntes = new Rectangle(t.X + Math.Max(0, (t.Width - 1296) / 2), t.Y + Math.Max(0, (t.Height - 801) / 2), 1296, 801);
            StartPosition = FormStartPosition.Manual;
            Location = new Point(-20000, -20000);
            escondida = true; avisouBandeja = true;
        }
        Shown += delegate
        {
            if (escondida && barra != null) Tentar(() => barra.DeleteTab(Handle));
#if DEMO
            if (semConectar) return;
#endif
            AtualizarNumero(); Conectar(); relogio.Start();
        };
        Activated += delegate { if (minimizada) Restaurar(); };
    }

    // ---- numero do RDP (ordem da lista no EasyRdpManager) no titulo, na barra de tarefas e no icone perto do relogio
    static readonly string Ini = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "EasyRdpManager", "config.ini");

    int LerNumero()
    {
        try
        {
            var sb = new StringBuilder(4096);
            GetPrivateProfileString("app", "ordem", "", sb, sb.Capacity, Ini);
            var nomes = sb.ToString().Split(',');
            for (int i = 0; i < nomes.Length; i++) if (nomes[i].Trim().ToLowerInvariant() == Config.User.ToLowerInvariant()) return i + 1;
        }
        catch { }
        return 0;
    }

    void AtualizarNumero()
    {
        int n = LerNumero();
        if (n == numero) return;
        numero = n;
        Text = n > 0 ? "RDP " + n + "  \u00B7  " + Config.User : Config.User;
        try
        {
            using (var bmp = new Bitmap(32, 32))
            using (var g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                g.Clear(Color.Transparent);
                using (var path = new System.Drawing.Drawing2D.GraphicsPath())
                {
                    int r = 9; var rc = new Rectangle(0, 0, 31, 31);
                    path.AddArc(rc.X, rc.Y, r * 2, r * 2, 180, 90);
                    path.AddArc(rc.Right - r * 2, rc.Y, r * 2, r * 2, 270, 90);
                    path.AddArc(rc.Right - r * 2, rc.Bottom - r * 2, r * 2, r * 2, 0, 90);
                    path.AddArc(rc.X, rc.Bottom - r * 2, r * 2, r * 2, 90, 90);
                    path.CloseFigure();
                    using (var b = new SolidBrush(Color.FromArgb(79, 140, 255))) g.FillPath(b, path);
                }
                string s = n > 0 ? n.ToString() : Config.User.Substring(0, 1).ToUpperInvariant();
                float tam = s.Length >= 2 ? 15f : 20f;
                using (var fonte = new Font("Segoe UI", tam, FontStyle.Bold, GraphicsUnit.Pixel))
                using (var fmt = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center })
                    g.DrawString(s, fonte, Brushes.White, new RectangleF(0, 1, 32, 32), fmt);
                IntPtr h = bmp.GetHicon();
                var ic = Icon.FromHandle(h);
                Icon = ic;
                bandeja.Icon = ic;
                if (iconeAtual != IntPtr.Zero) DestroyIcon(iconeAtual);
                iconeAtual = h;
            }
        }
        catch { }
        bandeja.Text = Texto63((n > 0 ? "RDP " + n + " - " : "") + Config.User + (status.Text.Length > 0 ? " - " + status.Text : ""));
    }

    static string Texto63(string s) { return s.Length > 63 ? s.Substring(0, 63) : s; }

    Button Botao(string t, Color c)
    {
        var b = new Button { Text = t, AutoSize = true, FlatStyle = FlatStyle.Flat, BackColor = c, ForeColor = Color.White, Height = 30, Margin = new Padding(0, 0, 6, 0), Padding = new Padding(8, 0, 8, 0) };
        b.FlatAppearance.BorderSize = 0;
        return b;
    }

    void Status(string s) { status.Text = s; bandeja.Text = Texto63((numero > 0 ? "RDP " + numero + " - " : "") + Config.User + " - " + s); }

    static void Tentar(Action a) { try { a(); } catch { } }

    int Estado()
    {
        try { dynamic o = rdp.GetOcx(); return (int)o.Connected; } catch { return 0; }
    }

    bool ObterSenha(string aviso)
    {
        if (senha == null && aviso == null) { senha = Senha.Carregar(); if (senha != null) { lembrar = true; return true; } }
        if (escondida || minimizada) Mostrar();
        using (var d = new PedirSenha(aviso))
        {
            if (d.ShowDialog(this) != DialogResult.OK || d.Caixa.Text.Length == 0) return false;
            senha = d.Caixa.Text;
            lembrar = d.Lembrar.Checked;
            return true;
        }
    }

    void Conectar() { Conectar(null); }

    void Conectar(string aviso)
    {
        reconectarEm = DateTime.MaxValue;
        if (Estado() != 0) { Status(Txt.T("Ja esta conectado.")); return; }
        if (senha == null || aviso != null)
        {
            if (!ObterSenha(aviso)) { Status(Txt.T("Sem senha - clique em Reconectar.")); return; }
        }

        dynamic o = rdp.GetOcx();
        o.Server = "127.0.0.2";
        o.UserName = Config.User;
        o.Domain = Environment.MachineName;
        o.DesktopWidth = Config.W;       // resolucao fixa: nada muda de tamanho ao reconectar
        o.DesktopHeight = Config.H;
        o.ColorDepth = 32;
        Tentar(() => o.AdvancedSettings2.SmartSizing = true);
        Tentar(() => o.AdvancedSettings7.EnableCredSspSupport = true);
        Tentar(() => o.AdvancedSettings5.AuthenticationLevel = 0);
        Tentar(() => o.AdvancedSettings2.EnableAutoReconnect = true);
        Tentar(() => o.AdvancedSettings2.RedirectClipboard = true);
        int modoSom = Config.Som ? 0 : 2;
        Tentar(() => o.SecuredSettings2.AudioRedirectionMode = modoSom);
        Tentar(() => o.AdvancedSettings2.RedirectPrinters = false);
        Tentar(() => o.AdvancedSettings2.RedirectDrives = false);
        Tentar(() => o.AdvancedSettings2.RedirectSmartCards = false);
        Tentar(() => o.AdvancedSettings2.RedirectPorts = false);
        if (Config.Leve)
        {
            // sem papel de parede, arrastar janela inteira, animacoes de menu, sombra/config de cursor
            // (cores e resolucao continuam iguais: nao atrapalha quem le a tela)
            Tentar(() => o.AdvancedSettings2.PerformanceFlags = 0x1 | 0x2 | 0x4 | 0x20 | 0x40);
            Tentar(() => o.AdvancedSettings2.BitmapPeristence = 0);      // sem cache de imagem em disco
            Tentar(() => o.AdvancedSettings2.CachePersistenceActive = 0);
        }
        ((IMsTscNonScriptable)rdp.GetOcx()).SetClearTextPassword(senha);

        jaLogou = false;
        inicioConexao = DateTime.Now;
        Status(Txt.T("Conectando..."));
        o.Connect();
    }

    int falhas;
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool LogonUser(string u, string d, string p, int tipo, int prov, out IntPtr tok);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    bool SenhaErrada()
    {
        if (senha == null) return false;
        IntPtr tok;
        if (LogonUser(Config.User, ".", senha, 3 /*rede*/, 0, out tok)) { CloseHandle(tok); return false; }
        return Marshal.GetLastWin32Error() == 1326;   // ERROR_LOGON_FAILURE
    }

    void Verificar()
    {
        int e = Estado();
        if (e == 1 && ultimoEstado != 1) { conectouEm = DateTime.Now; Status(Txt.T("Conectado")); }
        if (e == 1 && !jaLogou && (DateTime.Now - conectouEm).TotalSeconds > 12)
        {
            jaLogou = true;
            if (lembrar) Tentar(() => Senha.Salvar(senha)); else Senha.Apagar();
            Status(escondida ? Txt.T("Conectado (escondido)") : Txt.T("Conectado - pode usar Esconder"));
        }
        if (e == 0 && ultimoEstado != 0 && !saindo)
        {
            // so pede senha de novo se o Windows confirmar que ela esta errada; qualquer outra falha tenta de novo
            if (!jaLogou && SenhaErrada())
            {
                senha = null;
                ultimoEstado = 0;
                Conectar(Txt.T("Senha errada.\n"));
                return;
            }
            falhas = jaLogou ? 1 : falhas + 1;
            int espera = Math.Min(30, 5 * falhas);
            Status(Txt.T("Conexao caiu - tentando de novo em ") + espera + "s...");
            reconectarEm = DateTime.Now.AddSeconds(espera);
        }
        if (e == 0 && DateTime.Now >= reconectarEm && !saindo) Conectar();
        ultimoEstado = e;
    }

    // Guarda onde a janela estava e joga ela pra fora da tela (sem minimizar de verdade:
    // minimizada o Windows para de desenhar a sessao e o macro para).
    void TirarDaTela()
    {
        maximizadaAntes = WindowState == FormWindowState.Maximized;
        posicaoAntes = WindowState == FormWindowState.Normal ? Bounds : RestoreBounds;
        if (WindowState != FormWindowState.Normal) WindowState = FormWindowState.Normal;
        Location = new Point(-20000, -20000);
    }

    // Aba Monitoramento aberta no Manager: fora da tela o Windows nao redesenha a janela e o espelho congelaria.
    // Entao, enquanto alguem olha, a janela escondida volta para a area da tela, atras de tudo e invisivel (cloak).
    public static EventWaitHandle PedidoVigia;
    DateTime vigiaAte = DateTime.MinValue;
    bool vigiada;
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr depois, int x, int y, int w, int a, uint f);

    void Vigiar()
    {
        if (PedidoVigia != null && PedidoVigia.WaitOne(0)) vigiaAte = DateTime.Now.AddSeconds(4);
        bool quer = (escondida || minimizada) && DateTime.Now < vigiaAte;
        if (quer == vigiada) return;
        if (quer)
        {
            int on = 1;
            if (DwmSetWindowAttribute(Handle, 13 /*DWMWA_CLOAK*/, ref on, 4) != 0) return;   // sem isso ela apareceria
            vigiada = true;
            var t = Screen.PrimaryScreen.WorkingArea;
            SetWindowPos(Handle, (IntPtr)1 /*HWND_BOTTOM*/, t.X, t.Y, 0, 0, 0x1 | 0x10);      // sem mudar tamanho nem foco
        }
        else if (escondida || minimizada)
        {
            Location = new Point(-20000, -20000);
            Descobrir();
        }
    }
    void Descobrir() { if (!vigiada) return; vigiada = false; int off = 0; DwmSetWindowAttribute(Handle, 13, ref off, 4); }

    void VoltarPraTela()
    {
        Descobrir();
        Bounds = posicaoAntes.Width > 100 ? posicaoAntes : new Rectangle(100, 100, 1296, 801);
        if (maximizadaAntes) WindowState = FormWindowState.Maximized;
    }

    // Passa o foco pra proxima janela (como o minimizar normal), pra o teclado nao ir pro perfil escondido.
    void SoltarFoco()
    {
        IntPtr h = Handle;
        for (int i = 0; i < 400; i++)
        {
            h = GetWindow(h, 2 /*GW_HWNDNEXT*/);
            if (h == IntPtr.Zero) break;
            if (!IsWindowVisible(h) || IsIconic(h)) continue;
            if ((GetWindowLong(h, -20) & 0x80 /*WS_EX_TOOLWINDOW*/) != 0) continue;
            RECT r; if (!GetWindowRect(h, out r) || r.R - r.L < 50 || r.B - r.T < 50 || r.L < -10000) continue;
            if (SetForegroundWindow(h)) return;
        }
        SetForegroundWindow(GetShellWindow());
    }

    // "Minimizar": continua na barra de tarefas, clicando nela volta. A tela continua sendo desenhada.
    void Minimizar()
    {
        if (escondida || minimizada) return;
        TirarDaTela();
        minimizada = true;
        SoltarFoco();
    }

    void Restaurar()
    {
        if (!minimizada) return;
        minimizada = false;
        VoltarPraTela();
        Activate();
    }

    void Esconder()
    {
        if (escondida) return;
        if (minimizada) minimizada = false; else TirarDaTela();
        if (barra != null) Tentar(() => barra.DeleteTab(Handle));
        escondida = true;
        Status(Txt.T("Conectado (escondido)"));
        if (!avisouBandeja)
        {
            avisouBandeja = true;
            Avisar((numero > 0 ? "RDP " + numero + " \u00B7 " : "") + Config.User, Txt.T("Continua rodando. Clique duas vezes aqui para mostrar."));
        }
    }

    void Mostrar()
    {
        if (minimizada) { Restaurar(); return; }
        if (escondida)
        {
            VoltarPraTela();
            if (barra != null) Tentar(() => barra.AddTab(Handle));
            escondida = false;
            if (Estado() == 1) Status(Txt.T("Conectado"));
        }
        Activate();
    }

    void SairDeVez() { SairDeVez(true); }

    void SairDeVez(bool perguntar)
    {
        if (perguntar)
        {
        if (escondida || minimizada) Mostrar();
        var r = MessageBox.Show(this, Txt.T("Sair de vez desconecta ") + Config.User + Txt.T(" e o que le a tela la dentro (macro) PARA.\n\nSe so quer tirar da frente, use \"Esconder\".\n\nSair mesmo assim?"),
            "EasyRdp", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2);
        if (r != DialogResult.Yes) return;
        }
        saindo = true;
        relogio.Stop();
        Tentar(() => { dynamic o = rdp.GetOcx(); if ((int)o.Connected != 0) o.Disconnect(); });
        bandeja.Visible = false;
        SetThreadExecutionState(0x80000000);
        Application.Exit();
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (!saindo && e.CloseReason == CloseReason.UserClosing)
        {
            e.Cancel = true;   // o X so esconde
            Esconder();
            return;
        }
        bandeja.Visible = false;
        base.OnFormClosing(e);
    }

    protected override void WndProc(ref Message m)
    {
        if (m.Msg == WM_SYSCOMMAND && ((int)m.WParam & 0xFFF0) == SC_MINIMIZE)
        {
            // botao minimizar ou clique na barra de tarefas com a janela na frente
            if (minimizada) Restaurar(); else Minimizar();
            return;
        }
        base.WndProc(ref m);
    }

    public void MostrarDeOutraThread() { BeginInvoke((Action)Mostrar); }
    public void OcultarDeOutraThread() { BeginInvoke((Action)Esconder); }

    public static EventWaitHandle Visivel;
    void AvisarVisivel()
    {
        if (Visivel == null) return;
        if (!escondida && !minimizada && Visible) Visivel.Set(); else Visivel.Reset();
    }
    public void SairDeOutraThread() { BeginInvoke((Action)(() => SairDeVez(false))); }

#if DEMO
    // so na versao de teste: confere as posicoes da janela escondida, sem conectar em nada
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int a, out int v, int n);
    public static int TesteVigia(string saida)
    {
        Config.User = "teste"; Config.Escondido = true; semConectar = true;
        PedidoVigia = new EventWaitHandle(false, EventResetMode.AutoReset);
        var j = new Janela(); j.Show(); Application.DoEvents(); j.relogio.Stop();
        var sb = new StringBuilder();
        Action<string> st = w => { int c; DwmGetWindowAttribute(j.Handle, 14, out c, 4); sb.AppendLine(w + ": " + j.Left + "," + j.Top + " " + j.Width + "x" + j.Height + " invisivel=" + c + " vigiada=" + j.vigiada); };
        st("nasce escondida"); j.Vigiar(); st("ninguem olhando");
        PedidoVigia.Set(); j.Vigiar(); st("aba aberta");
        Thread.Sleep(4500); j.Vigiar(); st("aba fechada");
        PedidoVigia.Set(); j.Vigiar(); st("aba aberta de novo");
        j.Mostrar(); st("mostrar"); j.Esconder(); st("esconder");
        j.bandeja.Visible = false;
        File.WriteAllText(saida, sb.ToString());
        return 0;
    }
    static bool semConectar;
#endif

    // teste interno: cria o controle e aplica as configuracoes, sem conectar
    public static int Teste(string saida)
    {
        var sb = new StringBuilder();
        var f = new Form { ShowInTaskbar = false, Opacity = 0, Size = new Size(200, 200) };
        var c = new RdpControl { Dock = DockStyle.Fill };
        f.Controls.Add(c);
        f.Shown += delegate
        {
            try
            {
                dynamic o = c.GetOcx();
                o.Server = "127.0.0.2"; o.UserName = "teste"; o.DesktopWidth = 1920; o.DesktopHeight = 1080;
                o.AdvancedSettings2.SmartSizing = true;
                o.AdvancedSettings7.EnableCredSspSupport = true;
                ((IMsTscNonScriptable)c.GetOcx()).SetClearTextPassword("teste");
                sb.AppendLine("RESULTADO: OK " + (string)o.Version);
            }
            catch (Exception ex) { sb.AppendLine("RESULTADO: ERRO " + ex.Message); }
            f.Close();
        };
        Application.Run(f);
        File.WriteAllText(saida, sb.ToString());
        return 0;
    }
}

static class Programa
{
    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length == 2 && args[0] == "--teste") return Janela.Teste(args[1]);
#if DEMO
        if (args.Length == 2 && args[0] == "--teste-vigia") return Janela.TesteVigia(args[1]);
#endif

        for (int i = 0; i + 1 < args.Length; i++)
        {
            if (args[i] == "--user") Config.User = args[i + 1];
            else if (args[i] == "--som") Config.Som = args[i + 1] == "1";
            else if (args[i] == "--leve") Config.Leve = args[i + 1] == "1";
            else if (args[i] == "--idioma") Txt.Pt = args[i + 1] == "pt";
            else if (args[i] == "--escondido") Config.Escondido = args[i + 1] == "1";
            else if (args[i] == "--res")
            {
                var p = args[i + 1].Split('x');
                int w, h;
                if (p.Length == 2 && int.TryParse(p[0], out w) && int.TryParse(p[1], out h) && w >= 640 && h >= 480) { Config.W = w; Config.H = h; }
            }
        }
        if (Config.User.Length == 0)
        {
            MessageBox.Show(Txt.T("Abra os perfis pelo EasyRdpManager."), "EasyRdp");
            return 1;
        }

        bool novo;
        string chave = "EasyRdpViewer_" + Config.User.ToLowerInvariant();
        using (var trava = new Mutex(true, @"Local\" + chave, out novo))
        {
            if (!novo)
            {
                try { EventWaitHandle.OpenExisting(@"Local\" + chave + "_mostrar").Set(); } catch { }
                return 0;
            }
            var sinal = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\" + chave + "_mostrar");
            var sair = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\" + chave + "_sair");   // o Manager pede pra fechar
            var ocultar = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\" + chave + "_ocultar");
            Janela.Visivel = new EventWaitHandle(false, EventResetMode.ManualReset, @"Local\" + chave + "_visivel");   // o Manager le: janela na tela?
            Janela.PedidoVigia = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\" + chave + "_vigiar");   // a aba Monitoramento esta aberta
            var j = new Janela();
            var t = new Thread(() =>
            {
                var ev = new WaitHandle[] { sinal, sair, ocultar };
                while (true)
                {
                    int w = WaitHandle.WaitAny(ev);
                    try { if (w == 0) j.MostrarDeOutraThread(); else if (w == 1) j.SairDeOutraThread(); else j.OcultarDeOutraThread(); } catch { }
                }
            });
            t.IsBackground = true;
            t.Start();
            Application.Run(j);
        }
        return 0;
    }
}
