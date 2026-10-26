[CmdletBinding()]
param(
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\out\Metroplex'),
    [switch]$AllowDirty,
    [switch]$Demo,
    [switch]$SteamRequired
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$dirty = (& git -C $repo status --porcelain) -join "`n"
if ($LASTEXITCODE -ne 0) { throw 'Could not read Git identity' }
if ($dirty -and -not $AllowDirty) {
    throw 'Release candidate requires a clean checkout. Commit the intended snapshot or pass -AllowDirty for a non-shipping rehearsal.'
}
if ($Demo -or $SteamRequired) {
    . (Join-Path $PSScriptRoot 'build_identity.ps1')
    $cache = Join-Path $repo 'build\web-ui-release\CMakeCache.txt'
    $cacheIdentity = Read-MetroplexCacheIdentity -Cache $cache
    if ($Demo -and $cacheIdentity.edition -ne 'Demo') {
        throw 'Demo release candidate requires web-ui-release configured with METROPLEX_DEMO_BUILD=ON'
    }
    if ($SteamRequired -and $cacheIdentity.steam -ne 'ON') {
        throw 'Steam-required release candidate requires web-ui-release configured with METROPLEX_ENABLE_STEAM=ON'
    }
}

& (Join-Path $repo 'build.bat') verify-release
if ($LASTEXITCODE -ne 0) { throw "web-ui-release verification failed with exit code $LASTEXITCODE" }
& (Join-Path $PSScriptRoot 'package_release.ps1') -OutputDir $OutputDir `
    -Demo:$Demo -SteamRequired:$SteamRequired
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
    edition = $manifest.buildIdentity.edition
    steam = $manifest.buildIdentity.steam
    commit = $manifest.commit
    dirty = $manifest.dirty
    artifacts = $manifest.artifacts.Count
    testedUtc = [DateTime]::UtcNow.ToString('o')
} | ConvertTo-Json
