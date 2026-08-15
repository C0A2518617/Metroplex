param(
    [string]$Executable = "$PSScriptRoot\..\build\release\bin\metroplex_render_benchmark.exe",
    [int]$Runs = 3
)

$ErrorActionPreference = "Stop"
$Runs = [Math]::Max(3, $Runs)
$root = (Resolve-Path "$PSScriptRoot\..").Path
$out = Join-Path $root "out"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$runResults = @()
for ($run = 1; $run -le $Runs; $run++) {
    $process = Start-Process -FilePath (Resolve-Path $Executable) -WorkingDirectory $root -PassThru -Wait
    if ($process.ExitCode -notin @(0, 4)) { throw "render benchmark run $run failed with exit code $($process.ExitCode)" }
    $jsonPath = Join-Path $out "render_benchmark.json"
    $csvPath = Join-Path $out "render_benchmark.csv"
    $runJson = Join-Path $out "render_benchmark_run$run.json"
    $runCsv = Join-Path $out "render_benchmark_run$run.csv"
    Copy-Item $jsonPath $runJson -Force
    Copy-Item $csvPath $runCsv -Force
    $runResults += Get-Content -Raw $runJson | ConvertFrom-Json
    if ($runResults[-1].correctness_failed) { throw "render benchmark run $run has correctness_failed=true" }
}

$median = {
    param([double[]]$Values)
    $ordered = @($Values | Sort-Object)
    if ($ordered.Count % 2 -eq 1) { return [double]$ordered[[int]($ordered.Count / 2)] }
    return ([double]$ordered[($ordered.Count / 2) - 1] + [double]$ordered[$ordered.Count / 2]) / 2.0
}
$segments = for ($index = 0; $index -lt $runResults[0].segments.Count; $index++) {
    $values = @($runResults | ForEach-Object { $_.segments[$index] })
    [pscustomobject]@{
        zoom_band = $values[0].zoom_band
        phase = $values[0].phase
        fps = @($values | ForEach-Object { $_.fps })
        frame_time_p50_ms = @($values | ForEach-Object { $_.frame_time_p50_ms })
        frame_time_p95_ms = @($values | ForEach-Object { $_.frame_time_p95_ms })
        frame_time_p99_ms = @($values | ForEach-Object { $_.frame_time_p99_ms })
        frame_time_max_ms = @($values | ForEach-Object { $_.frame_time_max_ms })
        median_fps = & $median @($values | ForEach-Object { [double]$_.fps })
        median_frame_time_p50_ms = & $median @($values | ForEach-Object { [double]$_.frame_time_p50_ms })
        median_frame_time_p95_ms = & $median @($values | ForEach-Object { [double]$_.frame_time_p95_ms })
        median_frame_time_p99_ms = & $median @($values | ForEach-Object { [double]$_.frame_time_p99_ms })
        median_frame_time_max_ms = & $median @($values | ForEach-Object { [double]$_.frame_time_max_ms })
    }
}
[pscustomobject]@{
    scenario = "fixed_renderer_reproducibility"
    runs = $Runs
    seed = $runResults[0].seed
    correctness_failed = @($runResults | ForEach-Object { $_.correctness_failed }) -contains $true
    performance_failed = @($runResults | ForEach-Object { $_.performance_failed }) -contains $true
    run_results = $runResults
    segments = $segments
} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $out "render_benchmark_reproducibility.json")
Write-Host "wrote $Runs render benchmark runs and reproducibility summary"
