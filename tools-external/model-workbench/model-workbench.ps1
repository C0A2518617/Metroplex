[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Position = 0, ValueFromRemainingArguments = $true)]
    [string[]] $WorkbenchArgs
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $root) { $root = Split-Path -Parent $MyInvocation.MyCommand.Path }
if (-not (Get-Command python3 -ErrorAction SilentlyContinue)) {
    throw 'python3 is required'
}
Push-Location $root
try {
    & python3 (Join-Path $root 'workbench.py') @WorkbenchArgs
    exit $LASTEXITCODE
}
finally {
    Pop-Location
}
