param(
    [Parameter(Mandatory = $true)]
    [string]$LakesideSave,
    [Parameter(Mandatory = $true)]
    [string]$StationSave,
    [string]$Output = "$PSScriptRoot\..\out\steam_v01_v05",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$lake = (Resolve-Path -LiteralPath $LakesideSave).Path
$station = (Resolve-Path -LiteralPath $StationSave).Path
$outputRoot = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

if (-not $SkipBuild) {
    & (Join-Path $root "build.bat") build
    if ($LASTEXITCODE -ne 0) { throw "web-ui-release build failed with exit code $LASTEXITCODE" }
}

$executable = Join-Path $root "build\web-ui-release\bin\metroplex.exe"
if (-not (Test-Path -LiteralPath $executable)) {
    throw "web-ui-release executable not found: $executable"
}

Add-Type -AssemblyName System.Drawing
$jobs = @(
    @{ Name = "01_lakeside_distant_day"; Save = $lake; View = "distant"; Hour = "13.0" },
    @{ Name = "02_lakeside_low_wide_evening"; Save = $lake; View = "low-wide"; Hour = "18.0" },
    @{ Name = "03_station_ground_oblique_day"; Save = $station; View = "ground-oblique"; Hour = "12.0" },
    @{ Name = "04_station_rail_follow_evening"; Save = $station; View = "rail-follow"; Hour = "18.0" },
    @{ Name = "05_station_low_wide_night"; Save = $station; View = "low-wide"; Hour = "21.0" }
)
$manifest = @()
foreach ($job in $jobs) {
    $bmp = Join-Path $outputRoot ($job.Name + ".bmp")
    $png = Join-Path $outputRoot ($job.Name + ".png")
    $thumbnail = Join-Path $outputRoot ($job.Name + "_320.png")
    $arguments = @(
        "--play-city-source=$($job.Save)",
        "--play-city-capture-view=$($job.View)",
        "--time-of-day=$($job.Hour)",
        "--play-city-capture=$bmp"
    )
    $process = Start-Process -FilePath $executable -ArgumentList $arguments `
        -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $bmp)) {
        throw "capture '$($job.Name)' failed with exit code $($process.ExitCode)"
    }
    $bitmap = [System.Drawing.Bitmap]::FromFile($bmp)
    try {
        if ($bitmap.Width -ne 1920 -or $bitmap.Height -ne 1080) {
            throw "capture '$($job.Name)' was $($bitmap.Width)x$($bitmap.Height), expected 1920x1080"
        }
        $bitmap.Save($png, [System.Drawing.Imaging.ImageFormat]::Png)
        $thumb = New-Object System.Drawing.Bitmap 320, 180
        try {
            $graphics = [System.Drawing.Graphics]::FromImage($thumb)
            try {
                $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $graphics.DrawImage($bitmap, 0, 0, 320, 180)
            } finally { $graphics.Dispose() }
            $thumb.Save($thumbnail, [System.Drawing.Imaging.ImageFormat]::Png)
        } finally { $thumb.Dispose() }
    } finally { $bitmap.Dispose() }
    Remove-Item -LiteralPath $bmp
    $manifest += [pscustomobject]@{
        name = $job.Name
        source_save = $job.Save
        source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $job.Save).Hash.ToLowerInvariant()
        view = $job.View
        hour = [double]$job.Hour
        image = [System.IO.Path]::GetFileName($png)
        image_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $png).Hash.ToLowerInvariant()
        thumbnail = [System.IO.Path]::GetFileName($thumbnail)
    }
}

$uiPath = Join-Path $outputRoot "06_station_gameplay_ui.png"
$uiArguments = @(
    "--ui-screenshot=$uiPath",
    "--ui-screenshot-source=$station",
    "--ui-screenshot-view=rail",
    "--time-of-day=18.0"
)
$uiProcess = Start-Process -FilePath $executable -ArgumentList $uiArguments `
    -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait
if ($uiProcess.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $uiPath)) {
    throw "HUD capture failed with exit code $($uiProcess.ExitCode)"
}

[pscustomobject]@{
    executable = $executable
    executable_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $executable).Hash.ToLowerInvariant()
    generated_at = [DateTimeOffset]::Now.ToString("o")
    contract = "P0-V01..V05 ordinary-save product capture"
    captures = $manifest
    hud_capture = [System.IO.Path]::GetFileName($uiPath)
    hud_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $uiPath).Hash.ToLowerInvariant()
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath `
    (Join-Path $outputRoot "manifest.json") -Encoding utf8

Write-Host "Wrote V01-V05 save-backed product suite to $outputRoot"
