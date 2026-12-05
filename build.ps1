# Builds build\ConveerShellExt.dll and build\Conveer.exe (x64, static CRT).
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools not found.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'The C++ build tools (VC.Tools.x86.x64) are not installed.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

if (-not (Test-Path "$root\package\Assets\Conveer.ico")) {
    & "$root\tools\make_icons.ps1"
}

New-Item -ItemType Directory -Force "$root\build\obj" | Out-Null

$common = '/nologo /std:c++17 /EHsc /O2 /MT /W4 /permissive- /wd4324 /DUNICODE /D_UNICODE /Fo:build\obj\'
$steps = @(
    "cl $common /LD src\shell\ConveerShellExt.cpp /Fe:build\ConveerShellExt.dll /link /DEF:src\shell\ConveerShellExt.def shlwapi.lib shell32.lib ole32.lib advapi32.lib runtimeobject.lib",
    "rc /nologo /fo build\obj\Conveer.res src\app\Conveer.rc",
    "cl $common src\app\Conveer.cpp build\obj\Conveer.res /Fe:build\Conveer.exe /link /SUBSYSTEM:WINDOWS shell32.lib user32.lib ole32.lib shlwapi.lib advapi32.lib windowsapp.lib /MANIFEST:EMBED /MANIFESTINPUT:src\app\Conveer.manifest"
)
$script = "@echo off`r`ncall `"$vcvars`" >nul 2>&1 || exit /b 1`r`ncd /d `"$root`"`r`n" + (($steps | ForEach-Object { "$_ || exit /b 1" }) -join "`r`n")
$bat = Join-Path $root 'build\obj\build.cmd'
Set-Content -Path $bat -Value $script -Encoding ascii
cmd /c "`"$bat`""
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)." }
Write-Host 'Built build\ConveerShellExt.dll and build\Conveer.exe'
