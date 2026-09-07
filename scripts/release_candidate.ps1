[CmdletBinding()]
param(
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\out\Metroplex'),
    [switch]$AllowDirty
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$dirty = (& git -C $repo status --porcelain) -join "`n"
if ($LASTEXITCODE -ne 0) { throw 'Could not read Git identity' }
if ($dirty -and -not $AllowDirty) {
    throw 'Release candidate requires a clean checkout. Commit the intended snapshot or pass -AllowDirty for a non-shipping rehearsal.'
}

& (Join-Path $repo 'build.bat') test
if ($LASTEXITCODE -ne 0) { throw "web-ui-release verification failed with exit code $LASTEXITCODE" }
& (Join-Path $PSScriptRoot 'package_release.ps1') -OutputDir $OutputDir
if ($LASTEXITCODE -ne 0) { throw "package creation failed with exit code $LASTEXITCODE" }

$package = (Resolve-Path -LiteralPath $OutputDir).Path
$profileRoot = Join-Path $repo 'out\release-smoke-profile'
New-Item -ItemType Directory -Path $profileRoot -Force | Out-Null
$previousLocalAppData = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profileRoot
    $process = Start-Process -FilePath (Join-Path $package 'metroplex.exe') `
        -ArgumentList '--smoke-test' -WorkingDirectory $env:TEMP -WindowStyle Hidden `
        -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "Packaged smoke launch failed with exit code $($process.ExitCode)"
    }
} finally {
    $env:LOCALAPPDATA = $previousLocalAppData
}

$manifest = Get-Content -LiteralPath (Join-Path $package 'RELEASE_MANIFEST.json') -Raw |
    ConvertFrom-Json
[ordered]@{
    status = 'PASS'
    package = $package
    version = $manifest.version
    commit = $manifest.commit
    dirty = $manifest.dirty
    artifacts = $manifest.artifacts.Count
    testedUtc = [DateTime]::UtcNow.ToString('o')
} | ConvertTo-Json
