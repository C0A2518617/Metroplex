param([string]$OutputDirectory = 'build/web-ui-release/tamagawa100k/urban-leap/performance')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$report = Join-Path $output 'render.txt'
# Normal 100K default camera, no WebView, uncapped GPU, fixed noon lighting.
# Startup and the first 60 frames are excluded by the engine's own timer.
# This is a current-build sample, not a before/after performance comparison.
$arguments = @('--play-city=100000','--flat-terrain','--time-of-day=12',
    '--perf-width=1920','--perf-height=1080','--perf-frames=240',
    '--perf-warmup=60','--perf-scenario=static',"--perf-capture=`"$report`"")
$process = Start-Process -FilePath (Join-Path $root 'build/web-ui-release/bin/metroplex.exe') `
    -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
$timer = [Diagnostics.Stopwatch]::StartNew()
$peakWorkingSet = 0L
while (-not $process.WaitForExit(100)) {
    $process.Refresh()
    if (-not $process.HasExited) { $peakWorkingSet = [Math]::Max($peakWorkingSet, $process.PeakWorkingSet64) }
    if ($timer.Elapsed.TotalSeconds -gt 120) {
        Stop-Process -Id $process.Id
        throw 'Owned 100K performance process timed out.'
    }
}
if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) {
    throw "100K performance run failed: $($process.ExitCode)"
}
@{ peak_working_set_bytes_sampled = $peakWorkingSet; startup_included_in_memory = $true;
   baseline_comparison = $false; report = $report } | ConvertTo-Json |
    Set-Content -LiteralPath (Join-Path $output 'process.json') -Encoding utf8
Get-Content -LiteralPath $report | Select-String '^(fps|frame_time_p95_ms|gpu_ms|cpu_ms|width|height|frames|gpu|visible_buildings)='
Write-Output "Peak process working set (includes startup): $peakWorkingSet bytes"
