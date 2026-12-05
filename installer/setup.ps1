# Conveer setup: installs (or with -Uninstall removes) the "Convert to" context menu entry.
# Ships inside the release folder next to Conveer.exe, ConveerShellExt.dll, Conveer.msix
# and Conveer.cer. Users normally run it through Install.cmd / Uninstall.cmd.
param([switch]$Uninstall)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$installDir = Join-Path $env:LOCALAPPDATA 'Programs\Conveer'
$cerPath = Join-Path $here 'Conveer.cer'
$certStore = 'Cert:\LocalMachine\TrustedPeople'

function Restart-Explorer {
    Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 2
    # Windows usually restarts the shell by itself; starting it again would open a folder window.
    if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer }
}

function Invoke-Elevated([string]$Command) {
    try {
        $p = Start-Process powershell -Verb RunAs -Wait -PassThru -WindowStyle Hidden `
            -ArgumentList @('-NoProfile', '-Command', $Command)
        return $p.ExitCode
    } catch {
        throw 'The admin prompt was cancelled.'
    }
}

function Find-Ffmpeg {
    $src = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source
    if ($src) {
        $target = (Get-Item $src).Target   # winget may put a symlink in WinGet\Links
        if ($target) { $src = @($target)[0] }
        return $src
    }
    # Installed by winget, but this window's PATH predates it
    return (Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Gyan.FFmpeg*" -Recurse -Filter ffmpeg.exe `
        -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
}

function Remove-ConveerPackage {
    Get-AppxPackage -Name Conveer | Remove-AppxPackage
}

$cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new($cerPath)
$certPath = "$certStore\$($cert.Thumbprint)"

# ---------------------------------------------------------------- uninstall
if ($Uninstall) {
    Remove-ConveerPackage
    Restart-Explorer   # releases the menu DLL so the folder can be deleted
    Remove-Item $installDir -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $certPath) {
        Write-Host 'Removing the Conveer certificate (approve the admin prompt)...'
        Invoke-Elevated "Remove-Item '$certPath'" | Out-Null
    }
    Write-Host 'Conveer has been removed.'
    return
}

# ---------------------------------------------------------------- install
foreach ($f in 'Conveer.exe', 'ConveerShellExt.dll', 'Conveer.msix', 'Conveer.cer', 'Assets') {
    if (-not (Test-Path (Join-Path $here $f))) { throw "$f is missing. Extract the whole zip before running Install." }
}
# Files from a downloaded zip carry a "came from the internet" mark; clear it.
Get-ChildItem $here -Recurse -File | Unblock-File

$ffmpeg = Find-Ffmpeg
if (-not $ffmpeg -and -not (Test-Path "$installDir\ffmpeg.exe")) {
    Write-Host 'Conveer uses FFmpeg to convert images, video and audio, and FFmpeg is not installed.'
    $answer = Read-Host 'Install FFmpeg now with winget? [Y/n]'
    if ($answer -notmatch '^\s*n') {
        if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
            throw 'winget is not available. Install FFmpeg from https://www.gyan.dev/ffmpeg/builds/ and run Install again.'
        }
        winget install --id Gyan.FFmpeg --exact --accept-package-agreements --accept-source-agreements
        $ffmpeg = Find-Ffmpeg
    }
    if (-not $ffmpeg) {
        Write-Warning 'Continuing without FFmpeg. Conversions will fail until you install it and run Install again.'
    }
}

# Documents (PDF, Word, Excel...) are optional and need LibreOffice. The menu shows document
# entries only once it's installed, so it can also be added later.
$officeKey = Get-ItemProperty 'HKLM:\SOFTWARE\LibreOffice\UNO\InstallPath' -ErrorAction SilentlyContinue
$hasOffice = ($officeKey -and (Test-Path (Join-Path $officeKey.'(default)' 'soffice.com'))) -or
    (Test-Path "$env:ProgramFiles\LibreOffice\program\soffice.com")
if (-not $hasOffice) {
    Write-Host ''
    Write-Host 'Optional: Conveer can also convert documents and spreadsheets (PDF, DOCX, XLSX...)'
    Write-Host 'if LibreOffice is installed (free, about 350 MB download).'
    $answer = Read-Host 'Install LibreOffice now with winget? [y/N]'
    if ($answer -match '^\s*y') {
        if (Get-Command winget -ErrorAction SilentlyContinue) {
            winget install --id TheDocumentFoundation.LibreOffice --exact --accept-package-agreements --accept-source-agreements
        } else {
            Write-Warning 'winget is not available. Get LibreOffice from https://www.libreoffice.org'
        }
    } else {
        Write-Host 'Skipped. Install LibreOffice any time to enable documents; no need to rerun Install.'
    }
    Write-Host ''
}

Write-Host 'Installing Conveer...'
Remove-ConveerPackage   # an older version may be registered and holding the files

New-Item -ItemType Directory -Force $installDir | Out-Null
Copy-Item (Join-Path $here 'Conveer.exe'), (Join-Path $here 'ConveerShellExt.dll') $installDir -Force
Copy-Item (Join-Path $here 'Assets') $installDir -Recurse -Force
if ($ffmpeg) { Copy-Item $ffmpeg "$installDir\ffmpeg.exe" -Force }

if (-not (Test-Path $certPath)) {
    Write-Host 'Windows needs to trust the Conveer package certificate (approve the admin prompt)...'
    $quoted = $cerPath -replace "'", "''"
    Invoke-Elevated "Import-Certificate -FilePath '$quoted' -CertStoreLocation $certStore | Out-Null" | Out-Null
    if (-not (Test-Path $certPath)) { throw 'The certificate could not be trusted, so Windows will refuse the package.' }
}

Add-AppxPackage -Path (Join-Path $here 'Conveer.msix') -ExternalLocation $installDir
Restart-Explorer

Write-Host ''
Write-Host 'Done! Right-click an image, video, audio file or document and choose "Convert to".'
