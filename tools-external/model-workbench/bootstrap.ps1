[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $root) { $root = Split-Path -Parent $MyInvocation.MyCommand.Path }
Set-Location $root
if (-not (Get-Command python3 -ErrorAction SilentlyContinue)) {
    throw 'python3 is required'
}
python3 workbench.py selftest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
python3 workbench.py doctor
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
@('commands', 'projects', 'previews', 'reports', 'build/published') | ForEach-Object {
    New-Item -ItemType Directory -Force -Path (Join-Path $root $_) | Out-Null
}
Write-Output 'Model Workbench is ready.'
