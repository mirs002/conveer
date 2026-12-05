# Installs FengoConvert for the current user:
#   1. copies the built files + ffmpeg.exe to %LOCALAPPDATA%\Programs\FengoConvert
#   2. creates (once) a self-signed code-signing cert and trusts it on this machine (one UAC prompt)
#   3. packs and signs the sparse package, then registers it with that folder as external location
# Run build.ps1 first.
param([switch]$RestartExplorer)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$subject = 'CN=FengoConvert Dev'   # must match Publisher in package\AppxManifest.xml
$installDir = Join-Path $env:LOCALAPPDATA 'Programs\FengoConvert'
$out = Join-Path $root 'build\package'

foreach ($f in 'FengoConvert.exe', 'FengoShellExt.dll') {
    if (-not (Test-Path "$root\build\$f")) { throw "build\$f is missing; run build.ps1 first." }
}

# --- Windows SDK tools
$sdkBin = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Directory |
    Where-Object { Test-Path "$($_.FullName)\x64\makeappx.exe" } | Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $sdkBin) { throw 'makeappx.exe not found; install the Windows SDK.' }
$makeappx = "$($sdkBin.FullName)\x64\makeappx.exe"
$signtool = "$($sdkBin.FullName)\x64\signtool.exe"

# --- Remove a previous registration so files aren't locked and the same version can be re-added
$existing = Get-AppxPackage -Name FengoConvert
if ($existing) { Remove-AppxPackage -Package $existing.PackageFullName }

# --- Copy files to the install folder (the package's external location)
New-Item -ItemType Directory -Force $installDir | Out-Null
Copy-Item "$root\build\FengoConvert.exe", "$root\build\FengoShellExt.dll" $installDir -Force
Copy-Item "$root\package\Assets" $installDir -Recurse -Force

$src = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source
if ($src) {
    $target = (Get-Item $src).Target   # winget may put a symlink in WinGet\Links
    if ($target) { $src = @($target)[0] }
} else {
    # Freshly installed via winget but this shell's PATH is stale
    $src = (Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Gyan.FFmpeg*" -Recurse -Filter ffmpeg.exe -ErrorAction SilentlyContinue |
        Select-Object -First 1).FullName
}
if ($src) {
    Copy-Item $src "$installDir\ffmpeg.exe" -Force
} elseif (-not (Test-Path "$installDir\ffmpeg.exe")) {
    Write-Warning 'ffmpeg not found on PATH; conversions will fail until ffmpeg.exe is placed in the install folder.'
}

# --- Signing certificate
$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) } |
    Sort-Object NotAfter | Select-Object -Last 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate -Type Custom -Subject $subject -KeyUsage DigitalSignature `
        -FriendlyName 'FengoConvert dev signing' -CertStoreLocation Cert:\CurrentUser\My `
        -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}') -NotAfter (Get-Date).AddYears(5)
}
New-Item -ItemType Directory -Force $out | Out-Null
$cer = Join-Path $out 'FengoConvert.cer'
Export-Certificate -Cert $cert -FilePath $cer | Out-Null

$trusted = Get-ChildItem Cert:\LocalMachine\TrustedPeople | Where-Object { $_.Thumbprint -eq $cert.Thumbprint }
if (-not $trusted) {
    Write-Host 'Trusting the signing certificate (UAC prompt)...'
    $p = Start-Process powershell -Verb RunAs -Wait -PassThru -ArgumentList @(
        '-NoProfile', '-Command', "Import-Certificate -FilePath '$cer' -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null")
    if ($p.ExitCode -ne 0) { throw 'Could not trust the certificate.' }
}

# --- Pack and sign the sparse package (manifest + assets only; binaries stay in the install folder)
$stage = Join-Path $out 'stage'
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$root\package\AppxManifest.xml" $stage
Copy-Item "$root\package\Assets" $stage -Recurse
$msix = Join-Path $out 'FengoConvert.msix'
& $makeappx pack /o /nv /d $stage /p $msix | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'makeappx failed.' }
& $signtool sign /q /fd SHA256 /sha1 $cert.Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw 'signtool failed.' }

Add-AppxPackage -Path $msix -ExternalLocation $installDir
Write-Host "Installed to $installDir"

if ($RestartExplorer) {
    Stop-Process -Name explorer -Force
    Start-Process explorer
}
