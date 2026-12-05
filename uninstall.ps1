# Removes the FengoConvert package and install folder.
# -RemoveCertificate also deletes the dev signing cert (needs a UAC prompt for the machine store).
param([switch]$RemoveCertificate)
$ErrorActionPreference = 'Stop'
$subject = 'CN=FengoConvert Dev'
$installDir = Join-Path $env:LOCALAPPDATA 'Programs\FengoConvert'

Get-AppxPackage -Name FengoConvert | Remove-AppxPackage
# Explorer may still hold the DLL; restart it so the folder can be deleted.
Stop-Process -Name explorer -Force; Start-Process explorer
Start-Sleep -Seconds 2
Remove-Item $installDir -Recurse -Force -ErrorAction SilentlyContinue

if ($RemoveCertificate) {
    $thumbs = (Get-ChildItem Cert:\CurrentUser\My | Where-Object Subject -eq $subject).Thumbprint
    Get-ChildItem Cert:\CurrentUser\My | Where-Object Subject -eq $subject | Remove-Item
    if ($thumbs) {
        $list = ($thumbs | ForEach-Object { "'$_'" }) -join ','
        Start-Process powershell -Verb RunAs -Wait -ArgumentList @('-NoProfile', '-Command',
            "Get-ChildItem Cert:\LocalMachine\TrustedPeople | Where-Object { @($list) -contains `$_.Thumbprint } | Remove-Item")
    }
}
Write-Host 'FengoConvert removed.'
