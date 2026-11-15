param(
    [string]$Runtime = 'build/web-ui-release/bin',
    [ValidateRange(60, 3600)][int]$TimeoutSeconds = 600
)

$ErrorActionPreference = 'Stop'
$runtimeRoot = (Resolve-Path -LiteralPath $Runtime).Path
$exe = Join-Path $runtimeRoot 'metroplex.exe'
$profile = Join-Path ([IO.Path]::GetTempPath()) ('metroplex-hachiyo-bake-' + [Guid]::NewGuid().ToString('N'))
$log = Join-Path $profile 'Metroplex/logs/metroplex.log'
$worlds = Join-Path $runtimeRoot 'assets/worlds'
$packages = 'hachiyo-buildings.mpx', 'hachiyo-overview-bounds.mpx', 'hachiyo-initial-details.mpx'
$started = [DateTime]::UtcNow
$previousProfile = $env:LOCALAPPDATA
$process = $null
$missing = $packages
$settings = Join-Path $profile 'Metroplex'
New-Item -ItemType Directory -Path $settings -Force | Out-Null
@('version=2','width=1920','height=1080','fullscreen=1','vsync=0','graphics=3') |
    Set-Content -Encoding ascii -LiteralPath (Join-Path $settings 'settings.ini')
@('renderPurpose=5','shadowResolution=2','detailRadius=2','dynamicResolutionMinimum=1',
    'drawDistance=1.5','vegetationDetail=2','smallPropFadeDistance=1.75') |
    Set-Content -Encoding ascii -LiteralPath (Join-Path $settings 'visual_inspector.ini')
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -WorkingDirectory $runtimeRoot -PassThru -WindowStyle Hidden `
        -ArgumentList '--play-city=hachiyo','--region-center=0','--time-of-day=14.5','--bake-hachiyo-buildings',
            '--bake-hachiyo-overview-bounds','--bake-hachiyo-initial-details','--perf-flush-every-log'
    while (-not $process.HasExited -and [DateTime]::UtcNow -lt $started.AddSeconds($TimeoutSeconds)) {
        $missing = @($packages | Where-Object {
            $asset = Get-Item -LiteralPath (Join-Path $worlds $_) -ErrorAction SilentlyContinue
            -not $asset -or $asset.LastWriteTimeUtc -lt $started
        })
        if ($missing.Count -eq 0) { break }
        Start-Sleep -Seconds 2
        $process.Refresh()
    }
    if ($missing.Count -ne 0) { throw "Hachiyo bake did not write $($missing -join ', '). See $log" }
    Get-Item -LiteralPath ($packages | ForEach-Object { Join-Path $worlds $_ })
} finally {
    $env:LOCALAPPDATA = $previousProfile
    if ($process -and -not $process.HasExited) {
        [void]$process.CloseMainWindow()
        if (-not $process.WaitForExit(10000)) { $process.Kill(); $process.WaitForExit() }
    }
}
