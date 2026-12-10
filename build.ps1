# Compila o EasyRdpManager (um exe so, com o visualizador embutido).
#   .\build.ps1                  -> dist\EasyRdpManager.exe
#   .\build.ps1 -Saida outra     -> outra\EasyRdpManager.exe
#   .\build.ps1 -Demo            -> versao de teste, com perfis de mentira e sem precisar de admin
# (avisos do g++/ld saem no stderr; quem decide se falhou e o codigo de saida)
param([string]$Saida = 'dist', [switch]$Demo)
$ErrorActionPreference = 'Continue'
$root = $PSScriptRoot
$b = Join-Path $root 'build'
if ($Demo) { $b = Join-Path $b 'demo' }
$dist = if ([IO.Path]::IsPathRooted($Saida)) { $Saida } else { Join-Path $root $Saida }
$obj = Join-Path $root 'build\obj'
$imgui = Join-Path $root 'third_party\imgui'
New-Item -ItemType Directory -Force $b, $obj, $dist | Out-Null

Write-Host '[1/4] Visualizador RDP (C#)'
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$cdef = @(); if ($Demo) { $cdef = @('/define:DEMO') }
& $csc @cdef /nologo /target:winexe /platform:x64 /optimize+ "/win32icon:$root\res\app.ico" "/out:$b\RdpViewer.exe" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Security.dll /r:Microsoft.CSharp.dll /r:System.Core.dll `
    "$root\viewer\RdpViewer.cs"
if ($LASTEXITCODE) { throw 'Falha ao compilar o visualizador' }

Write-Host '[2/4] Recursos (icone, manifest, visualizador embutido)'
Copy-Item "$root\res\app.ico", "$root\res\app.manifest", "$root\res\app.rc" $b -Force
if ($Demo) { (Get-Content "$b\app.manifest" -Raw).Replace('requireAdministrator', 'asInvoker') | Set-Content "$b\app.manifest" -Encoding ascii }
Push-Location $b
try { windres app.rc -O coff -o app_res.o; if ($LASTEXITCODE) { throw 'Falha no windres' } } finally { Pop-Location }

Write-Host '[3/4] Dear ImGui (so na primeira vez)'
$libSrc = @("$imgui\imgui.cpp", "$imgui\imgui_draw.cpp", "$imgui\imgui_tables.cpp", "$imgui\imgui_widgets.cpp",
            "$imgui\backends\imgui_impl_win32.cpp", "$imgui\backends\imgui_impl_dx11.cpp")
$libObj = @()
foreach ($s in $libSrc) {
    $o = Join-Path $obj ([IO.Path]::GetFileNameWithoutExtension($s) + '.o')
    if (-not (Test-Path $o)) {
        g++ -std=c++17 -O2 -DUNICODE -D_UNICODE -I"$imgui" -I"$imgui\backends" -c $s -o $o
        if ($LASTEXITCODE) { throw "Falha compilando $s" }
    }
    $libObj += $o
}

Write-Host '[4/4] EasyRdpManager.exe'
# se o app estiver aberto, o exe fica travado: renomeia o atual (Windows permite) e gera o novo no lugar
$exe = Join-Path $dist 'EasyRdpManager.exe'; $old = Join-Path $dist 'EasyRdpManager.old.exe'
Remove-Item $old -ErrorAction SilentlyContinue
if (Test-Path $exe) { try { [IO.File]::Open($exe, 'Open', 'ReadWrite', 'None').Close() } catch { Rename-Item $exe $old -Force; Write-Host '   (app aberto: versao antiga renomeada para EasyRdpManager.old.exe)' } }
$def = @(); if ($Demo) { $def = @('-DEASYRDP_DEMO') }
g++ -std=c++17 -O2 -municode @def -DUNICODE -D_UNICODE -I"$imgui" -I"$imgui\backends" -Wall -Wno-unused-function `
    "$root\src\main.cpp" @libObj "$b\app_res.o" -o $exe `
    -static -mwindows -s `
    -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lnetapi32 -lwtsapi32 -lcrypt32 -lshell32 -lole32 -luuid -lgdi32 -ladvapi32 -limm32 -lpsapi -lwindowscodecs -lcomdlg32 -lversion -luserenv -lpdh
if ($LASTEXITCODE) { throw 'Falha compilando o app' }

$f = Get-Item $exe
Write-Host ("OK -> {0} ({1:N1} MB)" -f $f.FullName, ($f.Length / 1MB))
