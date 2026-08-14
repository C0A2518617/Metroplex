param(
    [string]$Executable = "$PSScriptRoot\..\build\release\bin\metroplex_render_benchmark.exe",
    [int]$Runs = 3
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$out = Join-Path $root "out"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$runs = @()
for ($run = 1; $run -le $Runs; $run++) {
    $process = Start-Process -FilePath (Resolve-Path $Executable) -WorkingDirectory $root -PassThru -Wait
    if ($process.ExitCode -ne 0) { throw "render benchmark run $run failed with exit code $($process.ExitCode)" }
    $jsonPath = Join-Path $out "render_benchmark.json"
    $csvPath = Join-Path $out "render_benchmark.csv"
    $runJson = Join-Path $out "render_benchmark_run$run.json"
    $runCsv = Join-Path $out "render_benchmark_run$run.csv"
    Copy-Item $jsonPath $runJson -Force
    Copy-Item $csvPath $runCsv -Force
    $runs += Get-Content -Raw $runJson | ConvertFrom-Json
}

$segments = for ($index = 0; $index -lt $runs[0].segments.Count; $index++) {
    $values = @($runs | ForEach-Object { $_.segments[$index] })
    [pscustomobject]@{
        zoom_band = $values[0].zoom_band
        phase = $values[0].phase
        fps = @($values | ForEach-Object { $_.fps })
        frame_time_p50_ms = @($values | ForEach-Object { $_.frame_time_p50_ms })
        frame_time_p95_ms = @($values | ForEach-Object { $_.frame_time_p95_ms })
        frame_time_p99_ms = @($values | ForEach-Object { $_.frame_time_p99_ms })
        frame_time_max_ms = @($values | ForEach-Object { $_.frame_time_max_ms })
    }
}
[pscustomobject]@{
    scenario = "fixed_renderer_reproducibility"
    runs = $Runs
    seed = $runs[0].seed
    failed = @($runs | ForEach-Object { $_.failed }) -contains $true
    segments = $segments
} | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $out "render_benchmark_reproducibility.json")
Write-Host "wrote $Runs render benchmark runs and reproducibility summary"
