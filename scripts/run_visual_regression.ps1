param(
    [string]$Executable = "$PSScriptRoot\..\build\web-ui-release\bin\metroplex_render_benchmark.exe",
    [string]$Output = "$PSScriptRoot\..\out\visual_regression"
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$resolvedExecutable = (Resolve-Path $Executable).Path
$outputRoot = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

function Assert-VisualGeometry([object]$Result, [string]$Name) {
    $invalidSegments = @($Result.segments | Where-Object {
        $_.terrain_holes -ne 0 -or $_.invalid_pages -ne 0 -or $_.nan_detections -ne 0
    })
    $invalidScreenshots = @($Result.screenshots | Where-Object {
        -not $_.hud_matches_metrics -or -not $_.ground_footprint_valid -or
        -not $_.overview_covers_footprint -or [string]::IsNullOrWhiteSpace($_.non_ui_pixel_hash)
    })
    if (@($Result.screenshots).Count -ne 5 -or $invalidSegments.Count -ne 0 -or
        $invalidScreenshots.Count -ne 0) {
        throw "visual regression run '$Name' failed terrain/capture geometry validation"
    }
}

$runs = @(
    @{ Name = "coastal"; Terrain = "coastal"; Scene = "terrain-showcase"; RoadDensity = "empty" },
    @{ Name = "river_valley"; Terrain = "river-valley"; Scene = "terrain-showcase"; RoadDensity = "empty" },
    @{ Name = "mountainous"; Terrain = "mountainous"; Scene = "terrain-showcase"; RoadDensity = "empty" },
    @{ Name = "roads"; Terrain = "river-valley"; Scene = "default"; RoadDensity = "dense" },
    @{ Name = "junction"; Terrain = "river-valley"; Scene = "junction"; RoadDensity = "dense" },
    @{ Name = "road_earthwork"; Terrain = "flat"; Scene = "road-earthwork"; RoadDensity = "empty" },
    @{ Name = "building_slope"; Terrain = "mountainous"; Scene = "building-slope"; RoadDensity = "empty" }
)

$results = @{}
foreach ($run in $runs) {
    $runDirectory = Join-Path $outputRoot $run.Name
    New-Item -ItemType Directory -Force -Path $runDirectory | Out-Null
    $arguments = @(
        "--benchmark-output=`"$runDirectory`"",
        "--terrain=$($run.Terrain)",
        "--road-density=$($run.RoadDensity)"
    )
    if ($run.Scene -ne "default") { $arguments += "--visual-scene=$($run.Scene)" }
    $process = Start-Process -FilePath $resolvedExecutable -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
    if ($process.ExitCode -notin @(0, 4)) { throw "visual regression run '$($run.Name)' failed with exit code $($process.ExitCode)" }
    $jsonPath = Join-Path $runDirectory "render_benchmark.json"
    $result = Get-Content -Raw -LiteralPath $jsonPath | ConvertFrom-Json
    Assert-VisualGeometry $result $run.Name
    $results[$run.Name] = $result
}

Add-Type -AssemblyName System.Drawing
$captures = @(
    @{ File = "visual_coastal.png"; Run = "coastal"; Band = "BLOCK" },
    @{ File = "visual_river_valley.png"; Run = "river_valley"; Band = "BLOCK" },
    @{ File = "visual_mountainous.png"; Run = "mountainous"; Band = "CITY" },
    @{ File = "visual_road_close.png"; Run = "roads"; Band = "CLOSE" },
    @{ File = "visual_road_far.png"; Run = "roads"; Band = "DISTRICT" },
    @{ File = "visual_junction.png"; Run = "junction"; Band = "CLOSE" },
    @{ File = "visual_road_earthwork.png"; Run = "road_earthwork"; Band = "CLOSE" },
    @{ File = "visual_building_slope.png"; Run = "building_slope"; Band = "CLOSE" }
)

$manifest = @()
foreach ($capture in $captures) {
    $source = Join-Path (Join-Path $outputRoot $capture.Run) "render_benchmark_$($capture.Band)_stopped.bmp"
    $destination = Join-Path $outputRoot $capture.File
    $bitmap = [System.Drawing.Bitmap]::FromFile($source)
    try { $bitmap.Save($destination, [System.Drawing.Imaging.ImageFormat]::Png) }
    finally { $bitmap.Dispose() }
    $metadata = $results[$capture.Run].screenshots | Where-Object { $_.band -eq $capture.Band } | Select-Object -First 1
    $manifest += [pscustomobject]@{
        file = $capture.File
        run = $capture.Run
        band = $capture.Band
        fixture = $results[$capture.Run].terrain_fixture
        seed = $results[$capture.Run].seed
        camera_position = $metadata.camera_position
        camera_target = $metadata.camera_target
        non_ui_pixel_hash = $metadata.non_ui_pixel_hash
        png_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $destination).Hash.ToLowerInvariant()
    }
}

[pscustomobject]@{
    executable_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $resolvedExecutable).Hash.ToLowerInvariant()
    generated_at = [DateTimeOffset]::Now.ToString("o")
    captures = $manifest
} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputRoot "visual_regression_manifest.json")

Write-Host "wrote eight fixed-seed visual regression scenes under $outputRoot"
