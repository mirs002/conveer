# Developer install: builds and packages FengoConvert (package.ps1), then installs it with the
# same setup script that ships in the release zip.
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'package.ps1')
& (Join-Path $PSScriptRoot 'build\dist\FengoConvert\setup.ps1')
