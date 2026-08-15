param(
    [string]$Executable = "$PSScriptRoot\..\build\release\bin\metroplex_render_benchmark.exe",
    [int]$Runs = 3
)

$ErrorActionPreference = "Stop"
$Runs = [Math]::Max(3, $Runs)
$root = (Resolve-Path "$PSScriptRoot\..").Path
$out = Join-Path $root "out"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$gitSha = (git -C $root rev-parse HEAD).Trim()
$buildConfig = if ($Executable -match "(?i)debug") { "Debug" } else { "Release" }
$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty Name).Trim()
$gpuInfo = Get-CimInstance Win32_VideoController | Select-Object -First 1 Name,DriverVersion
$runResults = @()

for ($run = 1; $run -le $Runs; $run++) {
    $runDir = Join-Path $out "run$run"
    New-Item -ItemType Directory -Force -Path $runDir | Out-Null
    $process = Start-Process -FilePath (Resolve-Path $Executable) -ArgumentList "--benchmark-output=`"$runDir`"" -WorkingDirectory $root -PassThru -Wait
    if ($process.ExitCode -notin @(0, 4)) { throw "render benchmark run $run failed with exit code $($process.ExitCode)" }
    $runResults += Get-Content -Raw (Join-Path $runDir "render_benchmark.json") | ConvertFrom-Json
    if ($runResults[-1].correctness_failed) { throw "render benchmark run $run has correctness_failed=true" }
}

$median = {
    param([double[]]$Values)
    $ordered = @($Values | Sort-Object)
    if ($ordered.Count -eq 0) { return 0.0 }
    if ($ordered.Count % 2 -eq 1) { return [double]$ordered[[int]($ordered.Count / 2)] }
    return ([double]$ordered[($ordered.Count / 2) - 1] + [double]$ordered[$ordered.Count / 2]) / 2.0
}
$range = {
    param([object[]]$Values)
    $numbers = @($Values | ForEach-Object { [double]$_ } | Sort-Object)
    [pscustomobject]@{ min = if ($numbers.Count) { $numbers[0] } else { 0.0 }; median = (& $median $numbers); max = if ($numbers.Count) { $numbers[-1] } else { 0.0 } }
}
$segments = for ($index = 0; $index -lt $runResults[0].segments.Count; $index++) {
    $values = @($runResults | ForEach-Object { $_.segments[$index] })
    $result = [ordered]@{ zoom_band = $values[0].zoom_band; phase = $values[0].phase }
    foreach ($name in @("fps", "frame_time_p50_ms", "frame_time_p95_ms", "frame_time_p99_ms", "frame_time_max_ms")) {
        $stats = & $range @($values | ForEach-Object { $_.$name })
        $result["min_$name"] = $stats.min; $result["median_$name"] = $stats.median; $result["max_$name"] = $stats.max
    }
    [pscustomobject]$result
}
[pscustomobject]@{
    scenario = "fixed_renderer_reproducibility"; runs = $Runs
    metadata = [pscustomobject]@{ git_sha = $gitSha; build_config = $buildConfig; cpu = $cpu; gpu = $gpuInfo.Name; driver = $gpuInfo.DriverVersion; graphics_preset = if ($runResults[0].graphics_preset) { $runResults[0].graphics_preset } else { "Medium" } }
    seed = $runResults[0].seed
    correctness_failed = @($runResults | ForEach-Object { $_.correctness_failed }) -contains $true
    performance_failed = @($runResults | ForEach-Object { $_.performance_failed }) -contains $true
    run_results = $runResults; segments = $segments
} | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $out "render_benchmark_reproducibility.json")
Write-Host "wrote $Runs render benchmark runs under $out\run1..run$Runs and reproducibility summary"
