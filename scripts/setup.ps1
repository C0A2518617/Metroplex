$ErrorActionPreference = 'Stop'
Write-Host 'Metroplex environment check'
& (Join-Path $PSScriptRoot 'check_environment.ps1')
Write-Host ''
Write-Host 'Recommended next step: open a Visual Studio Developer PowerShell, then run:'
Write-Host '  cmake --preset dev'
Write-Host '  cmake --build --preset dev'
