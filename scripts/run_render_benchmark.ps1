param(
    [string]$Executable = "$PSScriptRoot\..\build\web-ui-release\bin\metroplex_render_benchmark.exe",
    [int]$Runs = 3,
    [string]$Output = "$PSScriptRoot\..\out"
)

$ErrorActionPreference = "Stop"
$Runs = [Math]::Max(3, $Runs)
$root = (Resolve-Path "$PSScriptRoot\..").Path
$out = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $out | Out-Null
$gitSha = (git -C $root rev-parse HEAD).Trim()
$gitDirty = -not [string]::IsNullOrWhiteSpace((git -C $root status --porcelain))
$buildConfig = if ($Executable -match "(?i)debug") { "Debug" } else { "Release" }
$cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty Name).Trim()
$resolvedExecutable = (Resolve-Path $Executable).Path
$executableSha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $resolvedExecutable).Hash.ToLowerInvariant()
$runResults = @()
$validationFailures = [System.Collections.Generic.List[string]]::new()
$expectedSegmentKeys = @(
    "CLOSE/moving", "CLOSE/stopped",
    "BLOCK/zoom_transition", "BLOCK/moving", "BLOCK/stopped",
    "DISTRICT/zoom_transition", "DISTRICT/moving", "DISTRICT/stopped",
    "CITY/zoom_transition", "CITY/moving", "CITY/stopped",
    "METROPOLITAN/zoom_transition", "METROPOLITAN/moving", "METROPOLITAN/stopped"
)
$expectedScreenshotBands = @("CLOSE", "BLOCK", "DISTRICT", "CITY", "METROPOLITAN")

for ($run = 1; $run -le $Runs; $run++) {
    $runDir = Join-Path $out "run$run"
    New-Item -ItemType Directory -Force -Path $runDir | Out-Null
    $process = Start-Process -FilePath $resolvedExecutable -ArgumentList "--benchmark-output=`"$runDir`"" -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
    if ($process.ExitCode -notin @(0, 4)) { throw "render benchmark run $run failed with exit code $($process.ExitCode)" }
    $runResults += Get-Content -Raw (Join-Path $runDir "render_benchmark.json") | ConvertFrom-Json
    $result = $runResults[-1]
    if ($result.graphics_preset -ne "Medium") { $validationFailures.Add("run $run did not use the fixed Medium preset") }
    if ($result.build_configuration -ne $buildConfig) { $validationFailures.Add("run $run build configuration metadata does not match $buildConfig") }
    if ($result.screenshots.Count -ne 5) { $validationFailures.Add("run $run did not produce five GPU screenshots") }
    $uniqueHashes = @($result.screenshots | ForEach-Object { $_.non_ui_pixel_hash } | Sort-Object -Unique)
    if ($uniqueHashes.Count -ne 5 -or $uniqueHashes -contains "0000000000000000") {
        $validationFailures.Add("run $run does not have five distinct non-UI pixel hashes")
    }
    $actualSegmentKeys = @($result.segments | ForEach-Object { "$($_.zoom_band)/$($_.phase)" })
    if (($actualSegmentKeys -join "|") -ne ($expectedSegmentKeys -join "|")) {
        $validationFailures.Add("run $run does not contain the fixed 14 benchmark segments in order")
    }
    if (@($result.segments | Where-Object { [int64]$_.sample_count -le 0 }).Count -ne 0) {
        $validationFailures.Add("run $run contains an empty benchmark segment")
    }
}

for ($run = 1; $run -lt $runResults.Count; $run++) {
    $actualSegmentKeys = @($runResults[$run].segments | ForEach-Object { "$($_.zoom_band)/$($_.phase)" })
    if (($actualSegmentKeys -join "|") -ne ($expectedSegmentKeys -join "|")) {
        $validationFailures.Add("segment ordering differs in run $($run + 1)")
    }
}

for ($run = 0; $run -lt $runResults.Count; $run++) {
    $actualScreenshotBands = @($runResults[$run].screenshots | ForEach-Object { $_.band })
    if (($actualScreenshotBands -join "|") -ne ($expectedScreenshotBands -join "|")) {
        $validationFailures.Add("screenshot ordering differs in run $($run + 1)")
        continue
    }
    if ($run -eq 0) { continue }
    for ($index = 0; $index -lt $expectedScreenshotBands.Count; $index++) {
        $referenceHash = [string]$runResults[0].screenshots[$index].non_ui_pixel_hash
        $actualHash = [string]$runResults[$run].screenshots[$index].non_ui_pixel_hash
        if ($actualHash -ne $referenceHash) {
            $validationFailures.Add("$($expectedScreenshotBands[$index]) non-UI pixels differ in run $($run + 1)")
        }
    }
}

$segments = for ($index = 0; $index -lt $runResults[0].segments.Count; $index++) {
    $values = @($runResults | ForEach-Object { $_.segments[$index] })
    $result = [ordered]@{ zoom_band = $values[0].zoom_band; phase = $values[0].phase }
    foreach ($name in @("fps", "frame_time_p50_ms", "frame_time_p95_ms", "frame_time_p99_ms", "frame_time_max_ms")) {
        $numbers = @($values | ForEach-Object { [double]($_.$name) } | Sort-Object)
        $middle = [int][Math]::Floor($numbers.Count / 2)
        $medianValue = if ($numbers.Count -eq 0) {
            0.0
        } elseif ($numbers.Count % 2 -eq 1) {
            [double]$numbers[$middle]
        } else {
            ([double]$numbers[$middle - 1] + [double]$numbers[$middle]) / 2.0
        }
        $result["min_$name"] = if ($numbers.Count) { [double]$numbers[0] } else { 0.0 }
        $result["median_$name"] = $medianValue
        $result["max_$name"] = if ($numbers.Count) { [double]$numbers[$numbers.Count - 1] } else { 0.0 }
    }
    [pscustomobject]$result
}
$correctnessFailed = (@($runResults | ForEach-Object { $_.correctness_failed }) -contains $true) -or $validationFailures.Count -ne 0
$performanceFailed = @($runResults | ForEach-Object { $_.performance_failed }) -contains $true
$resourcePlateauFailed = @($runResults | ForEach-Object { $_.resource_plateau_failed }) -contains $true
$summary = [pscustomobject]@{
    scenario = "fixed_renderer_reproducibility"; runs = $Runs
    metadata = [pscustomobject]@{
        git_sha = $gitSha; git_dirty = $gitDirty; executable_sha256 = $executableSha256
        build_config = $buildConfig; cpu = $cpu
        gpu = $runResults[0].adapter.name; driver = $runResults[0].adapter.driver_version
        vendor_id = $runResults[0].adapter.vendor_id; device_id = $runResults[0].adapter.device_id
        dedicated_video_memory_bytes = $runResults[0].adapter.dedicated_video_memory_bytes
        graphics_preset = $runResults[0].graphics_preset
    }
    seed = $runResults[0].seed
    correctness_failed = $correctnessFailed
    performance_failed = $performanceFailed
    resource_plateau_failed = $resourcePlateauFailed
    validation_failures = @($validationFailures)
    run_results = $runResults; segments = $segments
}
$summary | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $out "render_benchmark_reproducibility.json")
Write-Host "wrote $Runs render benchmark runs under $out\run1..run$Runs and reproducibility summary"
if ($correctnessFailed -or $performanceFailed -or $resourcePlateauFailed) {
    throw "render benchmark acceptance failed (correctness=$correctnessFailed performance=$performanceFailed resource_plateau=$resourcePlateauFailed)"
}
