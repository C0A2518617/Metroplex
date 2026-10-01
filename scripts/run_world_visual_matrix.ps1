param(
    [string]$Executable = "$PSScriptRoot\..\build\web-ui-release\bin\metroplex_render_benchmark.exe",
    [string]$Output = "$PSScriptRoot\..\out\world_visual_matrix"
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$resolvedExecutable = (Resolve-Path $Executable).Path
$outputRoot = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$rows = @()

function Assert-MatrixGeometry([object]$Result, [string]$Name) {
    $invalidSegments = @($Result.segments | Where-Object {
        $_.terrain_holes -ne 0 -or $_.invalid_pages -ne 0 -or $_.nan_detections -ne 0
    })
    $invalidScreenshots = @($Result.screenshots | Where-Object {
        -not $_.hud_matches_metrics -or -not $_.ground_footprint_valid -or
        -not $_.overview_covers_footprint -or [string]::IsNullOrWhiteSpace($_.non_ui_pixel_hash)
    })
    if (@($Result.screenshots).Count -ne 5 -or $invalidSegments.Count -ne 0 -or
        $invalidScreenshots.Count -ne 0) {
        throw "matrix run '$Name' failed terrain/capture geometry validation"
    }
}

foreach ($terrain in @("coastal", "river-valley", "mountainous")) {
    foreach ($density in @("empty", "small", "dense")) {
        $name = "$($terrain.Replace('-', '_'))_$density"
        $runDirectory = Join-Path $outputRoot $name
        New-Item -ItemType Directory -Force -Path $runDirectory | Out-Null
        $arguments = @(
            "--benchmark-output=`"$runDirectory`"",
            "--terrain=$terrain",
            "--road-density=$density"
        )
        $process = Start-Process -FilePath $resolvedExecutable -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
        if ($process.ExitCode -notin @(0, 4)) { throw "matrix run '$name' failed with exit code $($process.ExitCode)" }
        $result = Get-Content -Raw -LiteralPath (Join-Path $runDirectory "render_benchmark.json") | ConvertFrom-Json
        Assert-MatrixGeometry $result $name
        foreach ($band in @("CLOSE", "BLOCK", "DISTRICT", "METROPOLITAN")) {
            $segment = $result.segments | Where-Object { $_.zoom_band -eq $band -and $_.phase -eq "stopped" } | Select-Object -First 1
            $rows += [pscustomobject]@{
                terrain = $terrain
                road_density = $density
                camera = $band
                fps = $segment.fps
                cpu_frame_ms = $segment.cpu_submission_ms
                gpu_frame_ms = $segment.gpu_frame_ms
                draw_calls = $segment.draw_calls
                triangles = $segment.triangles
                visible_terrain_pages = $segment.visible_terrain_pages
                terrain_upload_bytes = $segment.terrain_upload_bytes
                p99_ms = $segment.frame_time_p99_ms
                max_ms = $segment.frame_time_max_ms
                performance_failed = $result.performance_failed
                resource_plateau_failed = $result.resource_plateau_failed
            }
        }
    }
}

$rows | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $outputRoot "world_visual_matrix.csv")
[pscustomobject]@{
    executable_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $resolvedExecutable).Hash.ToLowerInvariant()
    generated_at = [DateTimeOffset]::Now.ToString("o")
    rows = $rows
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputRoot "world_visual_matrix.json")
Write-Host "wrote 3 terrain x 3 road density x 4 camera matrix under $outputRoot"
