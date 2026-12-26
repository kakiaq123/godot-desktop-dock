# Builds addons/desktop_dock/bin/desktop_dock.windows.x86_64.dll with g++ (MinGW-w64) or, if that is missing, MSVC.
# Usage: powershell -NoProfile -File native/build.ps1 [-Gpp C:\path\to\g++.exe]
# Close the Godot editor first: it keeps the DLL open.
# The Godot header is already in this folder. To refresh it, run: godot --headless --dump-gdextension-interface
param([string]$Gpp = '')
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'desktop_dock.cpp'
$out = Join-Path (Split-Path -Parent $PSScriptRoot) 'addons\desktop_dock\bin\desktop_dock.windows.x86_64.dll'
New-Item -ItemType Directory -Force (Split-Path -Parent $out) | Out-Null

if (-not $Gpp) {
    $cmd = Get-Command g++ -ErrorAction SilentlyContinue
    if ($cmd) { $Gpp = $cmd.Source }
}
if (-not $Gpp) {
    $packages = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    $candidates = @('C:\mingw64\bin\g++.exe', 'C:\msys64\ucrt64\bin\g++.exe', 'C:\msys64\mingw64\bin\g++.exe')
    if (Test-Path $packages) { $candidates += Get-ChildItem $packages -Directory -Filter '*WinLibs*' | ForEach-Object { Join-Path $_.FullName 'mingw64\bin\g++.exe' } }
    $Gpp = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if ($Gpp) {
    $env:PATH = "$(Split-Path -Parent $Gpp);$env:PATH"
    & $Gpp -shared -std=c++17 -O2 -s -Wall -Wextra -DUNICODE -D_UNICODE -I $PSScriptRoot $src -o $out -static -static-libgcc -static-libstdc++ -luser32 -lshell32 -lgdi32
} else {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
    if (-not $vs) { throw 'No compiler found. Install MinGW-w64 (winget install BrechtSanders.WinLibs.POSIX.UCRT) or the Visual Studio C++ tools.' }
    $obj = Join-Path $env:TEMP 'desktop_dock.obj'
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" && cl /nologo /LD /std:c++17 /O2 /EHsc /MT /DUNICODE /D_UNICODE /I `"$PSScriptRoot`" `"$src`" /Fo:`"$obj`" /Fe:`"$out`" /link user32.lib shell32.lib gdi32.lib"
}
if ($LASTEXITCODE -ne 0) { throw "Build failed (exit code $LASTEXITCODE)" }
"Built $out"
