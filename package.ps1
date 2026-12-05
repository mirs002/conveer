# Builds FengoConvert and stages a ready-to-install folder at build\dist\FengoConvert:
#   FengoConvert.exe, FengoShellExt.dll, Assets\, FengoConvert.msix (signed), FengoConvert.cer,
#   setup.ps1, Install.cmd, Uninstall.cmd, README.txt
#
#   -Zip            also write build\dist\FengoConvert-<version>.zip (for a GitHub release)
#   -Version 1.2.0  set the package version first (written to package\AppxManifest.xml)
#
# The msix is signed with the 'CN=FengoConvert Dev' certificate from your CurrentUser\My store
# (created on first run). Only its public part (FengoConvert.cer) goes into the folder.
param([switch]$Zip, [string]$Version)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$subject = 'CN=FengoConvert Dev'   # must match Publisher in package\AppxManifest.xml
$manifestPath = Join-Path $root 'package\AppxManifest.xml'
$utf8 = New-Object System.Text.UTF8Encoding($false)
$identityVersion = '(<Identity\b[^>]*\bVersion=")([^"]+)(")'

# --- Version
$manifest = [IO.File]::ReadAllText($manifestPath)
if ($Version) {
    $v = [version]$Version
    $full = '{0}.{1}.{2}.0' -f $v.Major, $v.Minor, [math]::Max($v.Build, 0)
    $manifest = [regex]::Replace($manifest, $identityVersion, "`${1}$full`${3}")
    [IO.File]::WriteAllText($manifestPath, $manifest, $utf8)
}
$fullVersion = [regex]::Match($manifest, $identityVersion).Groups[2].Value
$shortVersion = ([version]$fullVersion).ToString(3)

# --- Build
& (Join-Path $root 'build.ps1')

# --- Windows SDK tools
$sdkBin = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Directory |
    Where-Object { Test-Path "$($_.FullName)\x64\makeappx.exe" } | Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $sdkBin) { throw 'makeappx.exe not found; install the Windows SDK.' }
$makeappx = "$($sdkBin.FullName)\x64\makeappx.exe"
$signtool = "$($sdkBin.FullName)\x64\signtool.exe"

# --- Signing certificate
$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) -and $_.HasPrivateKey } |
    Sort-Object NotAfter | Select-Object -Last 1
if (-not $cert) {
    Write-Host "Creating signing certificate $subject"
    $cert = New-SelfSignedCertificate -Type Custom -Subject $subject -KeyUsage DigitalSignature `
        -FriendlyName 'FengoConvert package signing' -CertStoreLocation Cert:\CurrentUser\My `
        -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}') -NotAfter (Get-Date).AddYears(5)
}

# --- Pack and sign the sparse package (manifest + assets only; binaries live in the install folder)
$work = Join-Path $root 'build\package'
$stage = Join-Path $work 'stage'
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $manifestPath $stage
Copy-Item (Join-Path $root 'package\Assets') $stage -Recurse
$msix = Join-Path $work 'FengoConvert.msix'
& $makeappx pack /o /nv /d $stage /p $msix | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'makeappx failed.' }
& $signtool sign /q /fd SHA256 /sha1 $cert.Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw 'signtool failed.' }

# --- Stage the install folder
$distRoot = Join-Path $root 'build\dist'
$dist = Join-Path $distRoot 'FengoConvert'
Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $dist | Out-Null
Copy-Item (Join-Path $root 'build\FengoConvert.exe'), (Join-Path $root 'build\FengoShellExt.dll'), $msix $dist
Copy-Item (Join-Path $root 'package\Assets') $dist -Recurse
Copy-Item (Join-Path $root 'installer\*') $dist
Export-Certificate -Cert $cert -FilePath (Join-Path $dist 'FengoConvert.cer') | Out-Null
Write-Host "Staged $dist (version $shortVersion)"

if ($Zip) {
    $zipPath = Join-Path $distRoot "FengoConvert-$shortVersion.zip"
    Remove-Item $zipPath -Force -ErrorAction SilentlyContinue
    Compress-Archive -Path $dist -DestinationPath $zipPath
    Write-Host "Created $zipPath"
}
