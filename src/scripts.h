// Scripts PowerShell que o EasyRdpManager roda (como admin) para mexer no sistema.
// Tudo que escrevem com Say aparece no Log do app.
#pragma once

static const char* PS_COMMON = R"PS(
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Console]::OutputEncoding = [Text.Encoding]::UTF8
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$inst = Join-Path $env:ProgramFiles 'RDP Wrapper'
# listas da comunidade com a configuracao de cada versao do termsrv.dll; cada uma tem uma copia no jsDelivr,
# para quando o raw.githubusercontent.com estiver fora do ar ou bloqueado (DNS, proxy, antivirus)
$iniSources = @(
  @('https://raw.githubusercontent.com/sebaxakerhtc/rdpwrap.ini/master/rdpwrap.ini', 'https://cdn.jsdelivr.net/gh/sebaxakerhtc/rdpwrap.ini@master/rdpwrap.ini'),
  @('https://raw.githubusercontent.com/affinityv/INI-RDPWRAP/master/rdpwrap.ini', 'https://cdn.jsdelivr.net/gh/affinityv/INI-RDPWRAP@master/rdpwrap.ini'),
  @('https://raw.githubusercontent.com/asmtron/rdpwrap/master/res/rdpwrap.ini', 'https://cdn.jsdelivr.net/gh/asmtron/rdpwrap@master/res/rdpwrap.ini')
)
function Say($m) { [Console]::Out.WriteLine([string]$m); [Console]::Out.Flush() }
function TsVer { (Get-Item "$env:WINDIR\System32\termsrv.dll").VersionInfo.FileVersionRaw.ToString() }
function RdpPort { [int](Get-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp').PortNumber }
# a secao tem que ser exatamente [versao], numa linha so
function HasSection($text, $v) { [bool]($text -match ('(?m)^[ \t]*\[' + [regex]::Escape($v) + '\][ \t]*\r?$')) }
function IniSupports($file, $v) { (Test-Path $file) -and (HasSection ([IO.File]::ReadAllText($file)) $v) }
# texto de uma lista, ou $null: tenta o GitHub e a copia, duas vezes cada, e recusa o que nao for a lista (pagina de erro, login do Wi-Fi)
function Get-IniText($urls) {
  foreach ($u in $urls) {
    for ($i = 0; $i -lt 2; $i++) {
      try {
        $r = Invoke-WebRequest $u -UseBasicParsing -TimeoutSec 20 -Headers @{ 'User-Agent' = 'EasyRdpManager' }
        $c = if ($r.Content -is [byte[]]) { [Text.Encoding]::UTF8.GetString($r.Content) } else { [string]$r.Content }
        if ($c.Contains('[Main]') -and $c.Contains('[SLPolicy]')) { $script:iniUrl = $u; return $c }
        Say "Resposta estranha de $u (nao parece a lista)"; break
      } catch { Say "Falha ao baixar $u : $($_.Exception.Message)"; Start-Sleep -Milliseconds 800 }
    }
  }
  return $null
}
# Status: 1 = achou, 0 = nenhuma lista tem essa versao, x = nao conseguiu baixar nenhuma lista
function Find-Ini($v) {
  $got = 0
  foreach ($s in $iniSources) {
    $c = Get-IniText $s
    if ($null -eq $c) { continue }
    $got++
    if (HasSection $c $v) { return @{ Status = '1'; Text = $c; Url = $script:iniUrl } }
    Say "Ainda sem suporte a $v em: $($s[0])"
  }
  if ($got) { return @{ Status = '0' } } else { return @{ Status = 'x' } }
}
# o RDP Wrapper so le o arquivo com quebra de linha do Windows (CRLF); algumas listas usam so LF e ai
# ele carrega, nao acha nenhuma secao e nao aplica patch nenhum, sem avisar
function Save-Ini($text, $file) { [IO.File]::WriteAllText($file, ($text -replace "`r?`n", "`r`n"), (New-Object Text.UTF8Encoding $false)) }
function Repair-IniEol {
  $f = "$inst\rdpwrap.ini"
  if (-not (Test-Path $f)) { return $false }
  $t = [IO.File]::ReadAllText($f)
  if (-not ($t -match "(?<!`r)`n")) { return $false }
  Save-Ini $t $f; Say 'Configuracao convertida para o formato do Windows (CRLF).'; return $true
}
# confere na memoria do servico de RDP se os patches da configuracao estao aplicados.
# '1' = sim, '0' = nao, '' = nao deu para saber (servico parado, versao sem secao)
function Test-Patch([int]$wait = 0) {
  try {
    $t = [IO.File]::ReadAllText("$inst\rdpwrap.ini"); $v = TsVer
    $sec = [regex]::Match($t, '(?ms)^[ \t]*\[' + [regex]::Escape($v) + '\][ \t]*\r?$(.*?)(?=^[ \t]*\[|\z)').Groups[1].Value
    $pc = [regex]::Match($t, '(?ms)^[ \t]*\[PatchCodes\][ \t]*\r?$(.*?)(?=^[ \t]*\[|\z)').Groups[1].Value
    if (-not $sec -or -not $pc) { return '' }
    function Val($txt, $k) { $m = [regex]::Match($txt, '(?m)^[ \t]*' + [regex]::Escape($k) + '[ \t]*=[ \t]*([0-9A-Za-z_]+)'); if ($m.Success) { $m.Groups[1].Value } }
    $a = if ([Environment]::Is64BitOperatingSystem) { 'x64' } else { 'x86' }
    $mod = $null
    for ($i = 0; $i -le $wait; $i++) {
      $id = (Get-CimInstance Win32_Service -Filter "Name='TermService'").ProcessId
      if ($id) { $mod = (Get-Process -Id $id).Modules | Where-Object ModuleName -eq 'termsrv.dll' }
      if ($mod) { break }
      if ($i -lt $wait) { Start-Sleep 1 }
    }
    if (-not $mod) { return '' }
    if ($wait) { Start-Sleep 1 }
    if (-not ('EasyRdpMem' -as [type])) {
      Add-Type 'using System;using System.Runtime.InteropServices;public static class EasyRdpMem{[DllImport("kernel32.dll")]public static extern IntPtr OpenProcess(int a,bool i,int p);[DllImport("kernel32.dll")]public static extern bool ReadProcessMemory(IntPtr h,IntPtr a,byte[] b,int n,out int r);[DllImport("kernel32.dll")]public static extern bool CloseHandle(IntPtr h);}'
    }
    $h = [EasyRdpMem]::OpenProcess(0x410, $false, $id)
    if ($h -eq [IntPtr]::Zero) { return '' }
    $ok = 0; $bad = 0
    try {
      foreach ($n in 'LocalOnly', 'SingleUser', 'DefPolicy') {
        if ((Val $sec "$($n)Patch.$a") -ne '1') { continue }
        $hex = Val $pc (Val $sec "$($n)Code.$a"); $off = Val $sec "$($n)Offset.$a"
        if (-not $hex -or -not $off) { continue }
        $want = [byte[]]@(for ($k = 0; $k -lt $hex.Length; $k += 2) { [Convert]::ToByte($hex.Substring($k, 2), 16) })
        $got = New-Object byte[] $want.Length; $r = 0
        [void][EasyRdpMem]::ReadProcessMemory($h, [IntPtr]($mod.BaseAddress.ToInt64() + [Convert]::ToInt64($off, 16)), $got, $got.Length, [ref]$r)
        if ([BitConverter]::ToString($got) -eq [BitConverter]::ToString($want)) { $ok++ } else { $bad++ }
      }
    } finally { [void][EasyRdpMem]::CloseHandle($h) }
    if ($bad) { return '0' }; if ($ok) { return '1' }; return ''
  } catch { return '' }
}
# depois de mexer no servico: confere se o patch pegou e, se nao, religa de novo
function Confirm-Patch {
  $p = Test-Patch 15
  for ($i = 0; $i -lt 2 -and $p -eq '0'; $i++) {
    Say 'O RDP Wrapper ainda nao esta ativo. Religando o servico de RDP...'
    Stop-TS; Start-TS; $p = Test-Patch 15
  }
  if ($p -eq '1') { Say 'RDP Wrapper ativo (conferido na memoria do servico de RDP).' }
  elseif ($p -eq '0') { Say 'ERRO: o RDP Wrapper continua sem efeito. Reinicie o PC e clique em Reparar de novo.' }
}
function Get-BestIni($dir) {
  $v = TsVer
  Say "Procurando a configuracao para a versao do RDP $v"
  $r = Find-Ini $v
  if ($r.Status -eq '1') {
    $f = Join-Path $dir 'rdpwrap.ini'
    Save-Ini $r.Text $f
    Say "Configuracao com suporte a $v encontrada em: $($r.Url)"; return $f
  }
  if ($r.Status -eq 'x') { Say 'ERRO: nao consegui baixar nenhuma lista de configuracao. Confira a internet (ou antivirus/proxy bloqueando o GitHub) e tente de novo.' }
  else { Say 'AVISO: ainda nao saiu configuracao para essa versao do Windows. Tente "Procurar atualizacao" em alguns dias.' }
  return $null
}
function Stop-TS {
  $p = (Get-CimInstance Win32_Service -Filter "Name='TermService'").ProcessId
  if ($p) { Stop-Process -Id $p -Force -ErrorAction SilentlyContinue }
  for ($i = 0; $i -lt 20 -and (Get-Service TermService).Status -ne 'Stopped'; $i++) { Start-Sleep -Milliseconds 300 }
}
function Start-TS {
  for ($i = 0; $i -lt 10; $i++) { try { Start-Service TermService; break } catch { Start-Sleep 1 } }
  Say "Servico de RDP: $((Get-Service TermService).Status)"
}
function Lock-Fw {
  $port = RdpPort
  Get-NetFirewallRule -DisplayName 'Remote Desktop' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  Get-NetFirewallRule -Group '@FirewallAPI.dll,-28752' -ErrorAction SilentlyContinue | Disable-NetFirewallRule
  Get-NetFirewallRule -DisplayName 'Bloquear RDP externo*' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  New-NetFirewallRule -DisplayName 'Bloquear RDP externo (TCP)' -Direction Inbound -Protocol TCP -LocalPort $port -Action Block -Profile Any | Out-Null
  New-NetFirewallRule -DisplayName 'Bloquear RDP externo (UDP)' -Direction Inbound -Protocol UDP -LocalPort $port -Action Block -Profile Any | Out-Null
  Say "Firewall: porta $port bloqueada para qualquer rede (so este PC conecta)"
}
)PS";

// Saida em linhas chave=valor, lida pelo app.
static const char* PS_CHECK = R"PS(
$ErrorActionPreference = 'SilentlyContinue'
$v = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
Say "edition=$($v.EditionID)"
Say "build=$($v.CurrentBuild).$($v.UBR)"
Say "display=$($v.DisplayVersion)"
Say "installtype=$($v.InstallationType)"
# o RDP Wrapper so existe para processador Intel/AMD (x64 ou x86), fora do modo S e com o termsrv.dll do Windows
$arch = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment').PROCESSOR_ARCHITECTURE
Say "arch=$arch"
Say "smode=$([int]((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy').SkuPolicyRequired -eq 1))"
Say "termsrvfile=$([int](Test-Path "$env:WINDIR\System32\termsrv.dll"))"
$t = TsVer; Say "termsrv=$t"
$dll = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\TermService\Parameters').ServiceDll
Say "wrapper=$([int](($dll -like '*rdpwrap.dll') -and (Test-Path "$inst\rdpwrap.dll")))"
$local = IniSupports "$inst\rdpwrap.ini" $t
Say "inisupport=$([int]$local)"
# a configuracao instalada nao conhece essa versao (ou ainda nao instalou): confere se ja existe no GitHub
if (-not $local -and $t) { Say "online=$((Find-Ini $t).Status)" }
Say "service=$((Get-Service TermService).Status)"
if ($local) { Say "patch=$(Test-Patch)" }
$port = RdpPort; Say "port=$port"
Say "listen=$([int]([bool](Get-NetTCPConnection -LocalPort $port -State Listen)))"
$ts = Get-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server'
Say "rdpon=$([int]($ts.fDenyTSConnections -eq 0))"
Say "nla=$((Get-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp').UserAuthentication)"
$block = @(Get-NetFirewallRule -DisplayName 'Bloquear RDP externo*' | Where-Object { $_.Enabled -eq 'True' }).Count
$open = @(Get-NetFirewallRule -Group '@FirewallAPI.dll,-28752' | Where-Object { $_.Enabled -eq 'True' -and $_.Direction -eq 'Inbound' }).Count + @(Get-NetFirewallRule -DisplayName 'Remote Desktop' | Where-Object { $_.Enabled -eq 'True' }).Count
Say "fwlock=$([int]($block -ge 2 -and $open -eq 0))"
$ex = (Get-MpPreference).ExclusionPath
Say "defender=$([int]([bool]($ex -contains $inst)))"
Say "check=ok"
)PS";

static const char* PS_INSTALL = R"PS(
$tmp = Join-Path $env:TEMP ('easyrdp_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $tmp | Out-Null
try {
  Say '== Excecao no Defender (so a pasta do RDP Wrapper)'
  try { Add-MpPreference -ExclusionPath $inst, $tmp } catch { Say "Aviso (Defender): $($_.Exception.Message)" }

  $dll = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\TermService\Parameters').ServiceDll
  if (-not ($dll -like '*rdpwrap.dll') -or -not (Test-Path "$inst\rdpwrap.dll")) {
    # versao fixa (a ultima oficial, de 2017): se o arquivo mudar no GitHub, nao instala
    Say '== Baixando o RDP Wrapper v1.6.2 (oficial, GitHub)'
    Invoke-WebRequest 'https://github.com/stascorp/rdpwrap/releases/download/v1.6.2/RDPWrap-v1.6.2.zip' -OutFile "$tmp\w.zip" -UseBasicParsing
    if ((Get-Item "$tmp\w.zip").Length -ne 1598578) { throw 'O arquivo baixado nao e o original do RDP Wrapper. Nada foi instalado.' }
    Say "SHA256: $((Get-FileHash "$tmp\w.zip" -Algorithm SHA256).Hash)"
    Expand-Archive "$tmp\w.zip" "$tmp\x" -Force
    Say '== Instalando'
    & "$tmp\x\RDPWInst.exe" -i 2>&1 | ForEach-Object { if ("$_".Trim()) { Say "   $_" } }
    if (-not (Test-Path "$inst\rdpwrap.dll")) { throw 'A instalacao do RDP Wrapper falhou (o antivirus pode ter bloqueado).' }
  } else { Say 'RDP Wrapper ja instalado.' }

  Say '== Configuracao para a sua versao do Windows'
  $v = TsVer; Say "termsrv.dll: $v"
  $mexeu = $false
  if (IniSupports "$inst\rdpwrap.ini" $v) { Say 'Sua versao ja e suportada.'; $mexeu = Repair-IniEol }
  else {
    $f = Get-BestIni $tmp
    if ($f) { Copy-Item $f "$inst\rdpwrap.ini" -Force; $mexeu = $true; Say 'Configuracao atualizada.' }
  }

  Say '== Ligando a Area de Trabalho Remota (com login seguro NLA)'
  Set-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
  Set-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp' UserAuthentication 1
  if ($mexeu) { Stop-TS; Start-TS } elseif ((Get-Service TermService).Status -ne 'Running') { Start-TS }
  Say '== Conferindo se o RDP Wrapper esta ativo'
  Confirm-Patch

  Say '== Firewall'
  Lock-Fw
  Say '== PRONTO'
} catch {
  Say "ERRO: $($_.Exception.Message)"
} finally {
  Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
  try { Remove-MpPreference -ExclusionPath $tmp } catch {}
}
)PS";

static const char* PS_UPDATE = R"PS(
$tmp = Join-Path $env:TEMP ('easyrdp_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $tmp | Out-Null
try {
  if (-not (Test-Path "$inst\rdpwrap.ini")) { Say 'RDP Wrapper nao esta instalado. Use "Instalar / Reparar".'; return }
  $v = TsVer; Say "Sua versao (termsrv.dll): $v"
  if (IniSupports "$inst\rdpwrap.ini" $v) {
    if (Repair-IniEol) { Stop-TS; Start-TS; Confirm-Patch; Say '== ATUALIZADO'; return }
    if ((Test-Patch) -eq '0') { Stop-TS; Start-TS; Confirm-Patch; return }
    Say 'Ja esta atualizado - nada para fazer.'; return
  }
  Say 'Sua versao nao esta na configuracao atual. Procurando no GitHub...'
  $f = Get-BestIni $tmp
  if ($f) { Stop-TS; Copy-Item $f "$inst\rdpwrap.ini" -Force; Start-TS; Confirm-Patch; Say '== ATUALIZADO' }
} catch { Say "ERRO: $($_.Exception.Message)" }
finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }
)PS";

static const char* PS_FW_LOCK = R"PS(
try { Lock-Fw } catch { Say "ERRO: $($_.Exception.Message)" }
)PS";

static const char* PS_FW_OPEN = R"PS(
try {
  Get-NetFirewallRule -DisplayName 'Bloquear RDP externo*' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  Get-NetFirewallRule -Group '@FirewallAPI.dll,-28752' -ErrorAction SilentlyContinue | Where-Object { $_.Direction -eq 'Inbound' } | Enable-NetFirewallRule
  Say 'Firewall: RDP liberado para a rede. Outros PCs agora podem TENTAR entrar (com senha).'
} catch { Say "ERRO: $($_.Exception.Message)" }
)PS";

static const char* PS_UNINSTALL = R"PS(
try {
  Say '== Removendo RDP Wrapper'
  Stop-TS
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\TermService\Parameters' ServiceDll '%SystemRoot%\System32\termsrv.dll' -Type ExpandString
  Start-TS
  Remove-Item $inst -Recurse -Force -ErrorAction SilentlyContinue
  try { Remove-MpPreference -ExclusionPath $inst } catch {}
  Say '== Desligando a Area de Trabalho Remota'
  Set-ItemProperty 'HKLM:\System\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 1
  Get-NetFirewallRule -DisplayName 'Bloquear RDP externo*' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  Get-NetFirewallRule -DisplayName 'Remote Desktop' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  Say '== DESINSTALADO (os perfis/contas continuam existindo)'
} catch { Say "ERRO: $($_.Exception.Message)" }
)PS";

// Modo leve: ajustes SO dentro da conta do perfil (precisa de $sid, $profilePath e $on).
// Nao mexe em nada da maquina nem da conta principal. Antes de mudar, guarda o valor de antes
// (em Software\EasyRdpManager da conta), para desligar o modo leve devolver tudo.
static const char* PS_LIGHT = R"PS(
$tmpKey = $null
try {
  if (-not $root) {
    $root = "Registry::HKEY_USERS\$sid"
    if (-not (Test-Path $root)) {
      $hive = Join-Path $profilePath 'NTUSER.DAT'
      if (-not (Test-Path $hive)) { Say 'O perfil ainda nao foi aberto nenhuma vez: fica para depois do primeiro login.'; return }
      & reg.exe load 'HKU\EasyRdpTmp' $hive 2>&1 | Out-Null
      if ($LASTEXITCODE) { Say 'Nao consegui abrir as configuracoes da conta agora (tento de novo depois).'; return }
      $root = 'Registry::HKEY_USERS\EasyRdpTmp'; $tmpKey = 'HKU\EasyRdpTmp'
    }
  }
  $cv = 'Software\Microsoft\Windows\CurrentVersion'
  $run = "$root\$cv\Run"
  $save = "$root\Software\EasyRdpManager\Antes"
  $saveRun = "$root\Software\EasyRdpManager\AntesRun"
  $tweaks = @(
    @("$cv\BackgroundAccessApplications", 'GlobalUserDisabled', 1),
    @("$cv\Search", 'BackgroundAppGlobalToggle', 0),
    @("$cv\Themes\Personalize", 'EnableTransparency', 0),
    @("$cv\Explorer\VisualEffects", 'VisualFXSetting', 2),
    @('Control Panel\Desktop\WindowMetrics', 'MinAnimate', 0),
    @('Software\Policies\Microsoft\Windows\WindowsCopilot', 'TurnOffWindowsCopilot', 1),
    @("$cv\ContentDeliveryManager", 'SilentInstalledAppsEnabled', 0),
    @("$cv\ContentDeliveryManager", 'SystemPaneSuggestionsEnabled', 0),
    @("$cv\GameDVR", 'AppCaptureEnabled', 0),
    @('System\GameConfigStore', 'GameDVR_Enabled', 0),
    @('Software\Microsoft\GameBar', 'UseNexusForGameBarEnabled', 0),
    @("$cv\Explorer\Advanced", 'TaskbarAnimations', 0),
    @("$cv\Explorer\Advanced", 'ShowCopilotButton', 0),
    # programas que o PC inteiro abre no login (iCUE, WARP, MSI, Realtek...): ignorados SO nesta conta
    @("$cv\Policies\Explorer", 'DisableLocalMachineRun', 1),
    # Edge nao fica rodando escondido nesta conta
    @('Software\Policies\Microsoft\Edge', 'StartupBoostEnabled', 0),
    @('Software\Policies\Microsoft\Edge', 'BackgroundModeEnabled', 0),
    # widgets e pesquisa da barra de tarefas
    @("$cv\Explorer\Advanced", 'TaskbarDa', 0),
    @("$cv\Search", 'SearchboxTaskbarMode', 0),
    @('Software\Policies\Microsoft\Windows\Explorer', 'DisableSearchBoxSuggestions', 1),
    @('Software\Policies\Microsoft\Dsh', 'AllowNewsAndInterests', 0)
  )
  function Old($key, $name) { if (Test-Path $key) { $i = Get-Item $key; if ($i.Property -contains $name) { return $i.GetValue($name) } }; return $null }

  if ($on) {
    foreach ($k in $save, $saveRun) { if (-not (Test-Path $k)) { New-Item -Path $k -Force | Out-Null } }
    if (Test-Path $run) {
      foreach ($v in (Get-Item $run).Property) {
        if ($v -match 'OneDrive|MicrosoftEdgeAutoLaunch|Teams|Copilot|Spotify|Discord|Steam|EpicGames|Skype') {
          New-ItemProperty -Path $saveRun -Name $v -Value ([string](Old $run $v)) -PropertyType String -Force | Out-Null
          Remove-ItemProperty -Path $run -Name $v -Force; Say "  Tirado da inicializacao: $v"
        }
      }
    }
    foreach ($t in $tweaks) {
      try {
        $k = "$root\$($t[0])"; $id = "$($t[0])|$($t[1])"
        $o = Old $k $t[1]
        # ja estava assim: nao da para saber o valor de antes, entao nao guarda (desligar volta ao padrao do Windows)
        if ((Old $save $id) -eq $null -and $o -ne $null -and "$o" -ne "$($t[2])") { New-ItemProperty -Path $save -Name $id -Value ([string]$o) -PropertyType String -Force | Out-Null }
        if (-not (Test-Path $k)) { New-Item -Path $k -Force | Out-Null }
        $type = if ($t[1] -eq 'MinAnimate') { 'String' } else { 'DWord' }
        New-ItemProperty -Path $k -Name $t[1] -Value $t[2] -PropertyType $type -Force | Out-Null
      } catch { Say "  (pulado: $($t[0])\$($t[1]))" }
    }
    Say '  Apps em segundo plano, inicializacao do PC, Edge escondido, widgets, Copilot, Game Bar, transparencia e animacoes desligados nesta conta.'
  } else {
    foreach ($t in $tweaks) {
      try {
        $k = "$root\$($t[0])"; $id = "$($t[0])|$($t[1])"
        $o = Old $save $id
        if ($o -ne $null) {
          if ($t[1] -eq 'MinAnimate') { New-ItemProperty -Path $k -Name $t[1] -Value $o -PropertyType String -Force | Out-Null }
          else { New-ItemProperty -Path $k -Name $t[1] -Value ([int]$o) -PropertyType DWord -Force | Out-Null }
        }
        elseif ((Old $k $t[1]) -ne $null) { Remove-ItemProperty -Path $k -Name $t[1] -Force }
      } catch { Say "  (pulado: $($t[0])\$($t[1]))" }
    }
    if (Test-Path $saveRun) {
      if (-not (Test-Path $run)) { New-Item -Path $run -Force | Out-Null }
      foreach ($v in (Get-Item $saveRun).Property) { New-ItemProperty -Path $run -Name $v -Value (Old $saveRun $v) -PropertyType String -Force | Out-Null; Say "  Voltou para a inicializacao: $v" }
    }
    foreach ($k in $save, $saveRun) { if (Test-Path $k) { Remove-Item $k -Recurse -Force } }
    Say '  Configuracoes normais do Windows de volta nesta conta.'
  }
  Say 'light=ok'
} catch { Say "ERRO: $($_.Exception.Message)" }
finally {
  if ($tmpKey) { [gc]::Collect(); [gc]::WaitForPendingFinalizers(); Start-Sleep -Milliseconds 500; & reg.exe unload $tmpKey 2>&1 | Out-Null }
}
)PS";

// Clonar: leva as configuracoes dos programas (Software\...) para a conta nova, trocando a pasta antiga pela nova.
// Nada do Windows/Microsoft vai junto. Precisa de $srcSid, $dstSid, $srcPath, $dstPath.
static const char* PS_CLONE_REG = R"PS(
$tmp = Join-Path $env:TEMP ('easyrdp_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $tmp | Out-Null
$loaded = @()
function Open-Hive($sidName, $file, $alias) {
  if (Test-Path "Registry::HKEY_USERS\$sidName") { return "HKEY_USERS\$sidName" }
  if (-not (Test-Path $file)) { return $null }
  & reg.exe load "HKU\$alias" $file 2>&1 | Out-Null
  if ($LASTEXITCODE) { return $null }
  $script:loaded += "HKU\$alias"
  return "HKEY_USERS\$alias"
}
function Convert-Reg($text, $fromKey, $toKey) {
  $text = $text.Replace("[$fromKey\", "[$toKey\")
  $a = $srcPath.Replace('\', '\\'); $b = $dstPath.Replace('\', '\\')
  $text = [regex]::Replace($text, [regex]::Escape($a) + '(?=\\|"|;)', $b.Replace('$', '$$'), 'IgnoreCase')
  return $text
}
$ErrorActionPreference = 'Continue'
try {
  $src = Open-Hive $srcSid (Join-Path $srcPath 'NTUSER.DAT') 'EasyRdpSrc'
  $dst = Open-Hive $dstSid (Join-Path $dstPath 'NTUSER.DAT') 'EasyRdpDst'
  if (-not $src -or -not $dst) { Say 'Aviso: nao consegui copiar as configuracoes dos programas (os arquivos foram copiados).'; return }
  $n = 0
  foreach ($k in (Get-ChildItem "Registry::$src\Software" -ErrorAction SilentlyContinue)) {
    $name = $k.PSChildName
    if ($name -in 'Microsoft', 'Classes', 'Policies', 'RegisteredApplications', 'Wow6432Node', 'AppDataLow', 'EasyRdpManager') { continue }
    $f = Join-Path $tmp "k$n.reg"
    & reg.exe export "$src\Software\$name" $f /y 2>&1 | Out-Null
    if ($LASTEXITCODE) { continue }
    [IO.File]::WriteAllText($f, (Convert-Reg ([IO.File]::ReadAllText($f)) $src $dst), [Text.Encoding]::Unicode)
    & reg.exe import $f 2>&1 | Out-Null
    if (-not $LASTEXITCODE) { $n++ }
  }
  Say "Configuracoes copiadas de $n programas."
  # links que abrem programas (roblox://...): entram sozinhos no primeiro login da conta nova
  $cls = Open-Hive ($srcSid + '_Classes') (Join-Path $srcPath 'AppData\Local\Microsoft\Windows\UsrClass.dat') 'EasyRdpSrcC'
  if ($cls) {
    $all = New-Object Text.StringBuilder; [void]$all.AppendLine('Windows Registry Editor Version 5.00')
    foreach ($k in (Get-ChildItem "Registry::$cls" -ErrorAction SilentlyContinue)) {
      if ($k.Property -notcontains 'URL Protocol' -or $k.PSChildName -like 'AppX*' -or $k.PSChildName -like 'ms-*') { continue }
      $f = Join-Path $tmp 'c.reg'
      & reg.exe export "$cls\$($k.PSChildName)" $f /y 2>&1 | Out-Null
      if ($LASTEXITCODE) { continue }
      $t = Convert-Reg ([IO.File]::ReadAllText($f)) $cls 'HKEY_CURRENT_USER\Software\Classes'
      [void]$all.AppendLine(($t -replace '^Windows Registry Editor Version 5.00', ''))
    }
    $dir = Join-Path $dstPath 'AppData\Local\EasyRdp'
    New-Item -ItemType Directory $dir -Force | Out-Null
    [IO.File]::WriteAllText("$dir\links.reg", $all.ToString(), [Text.Encoding]::Unicode)
    $ro = "Registry::$dst\Software\Microsoft\Windows\CurrentVersion\RunOnce"
    if (-not (Test-Path $ro)) { New-Item $ro -Force | Out-Null }
    New-ItemProperty $ro -Name 'EasyRdpLinks' -Value "reg.exe import `"$dir\links.reg`"" -PropertyType String -Force | Out-Null
  }
  Say 'clonereg=ok'
} catch { Say "Aviso: $($_.Exception.Message)" }
finally {
  $k = $null; [gc]::Collect(); [gc]::WaitForPendingFinalizers(); Start-Sleep -Milliseconds 500
  foreach ($h in $loaded) {
    for ($i = 0; $i -lt 10; $i++) { & reg.exe unload $h 2>&1 | Out-Null; if (-not $LASTEXITCODE) { break }; [gc]::Collect(); Start-Sleep -Milliseconds 500 }
  }
  Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
)PS";

// Abrir o app quando esta conta entrar no Windows (tarefa agendada: e o jeito de abrir como admin sem perguntar).
// Precisa de $exe e $usr.
static const char* PS_BOOT_ON = R"PS(
try {
  $a = New-ScheduledTaskAction -Execute $exe -Argument '--boot' -WorkingDirectory (Split-Path $exe)
  $t = New-ScheduledTaskTrigger -AtLogOn -User $usr
  $p = New-ScheduledTaskPrincipal -UserId $usr -LogonType Interactive -RunLevel Highest
  $s = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero)
  Register-ScheduledTask -TaskName 'EasyRdpManager' -Action $a -Trigger $t -Principal $p -Settings $s -Force | Out-Null
  Say 'Vai abrir junto com o Windows.'
  Say 'boot=ok'
} catch { Say "ERRO ao ligar a abertura com o Windows: $($_.Exception.Message)" }
)PS";
static const char* PS_BOOT_OFF = R"PS(
try { Unregister-ScheduledTask -TaskName 'EasyRdpManager' -Confirm:$false -ErrorAction SilentlyContinue; Say 'Nao abre mais junto com o Windows.' } catch { Say "ERRO: $($_.Exception.Message)" }
)PS";
