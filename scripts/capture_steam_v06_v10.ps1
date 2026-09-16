param(
    [Parameter(Mandatory = $true)]
    [string]$StationSave,
    [Parameter(Mandatory = $true)]
    [string]$IndustrialSave,
    [string]$Output = "$PSScriptRoot\..\out\steam_v06_v10",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$station = (Resolve-Path -LiteralPath $StationSave).Path
$industrial = (Resolve-Path -LiteralPath $IndustrialSave).Path
$outputRoot = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

if (-not $SkipBuild) {
    & (Join-Path $root "build.bat") build
    if ($LASTEXITCODE -ne 0) {
        throw "web-ui-release build failed with exit code $LASTEXITCODE"
    }
}

$executable = Join-Path $root "build\web-ui-release\bin\metroplex.exe"
if (-not (Test-Path -LiteralPath $executable)) {
    throw "web-ui-release executable not found: $executable"
}

Add-Type -AssemblyName System.Drawing
$jobs = @(
    @{ Name = "01_station_front_clear_12"; Save = $station; View = "ground-oblique"; Hour = "12.0"; Weather = "clear" },
    @{ Name = "02_station_rail_clear_18"; Save = $station; View = "rail-follow"; Hour = "18.0"; Weather = "clear" },
    @{ Name = "03_station_front_clear_21"; Save = $station; View = "ground-oblique"; Hour = "21.0"; Weather = "clear" },
    @{ Name = "04_station_low_clear_00"; Save = $station; View = "low-wide"; Hour = "0.0"; Weather = "clear" },
    @{ Name = "05_industry_clear_18"; Save = $industrial; View = "ground-oblique"; Hour = "18.0"; Weather = "clear" },
    @{ Name = "06_industry_rain_18"; Save = $industrial; View = "ground-oblique"; Hour = "18.0"; Weather = "rain" },
    @{ Name = "07_industry_rain_21"; Save = $industrial; View = "low-wide"; Hour = "21.0"; Weather = "rain" }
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
        "--weather=$($job.Weather)",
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
        weather = $job.Weather
        image = [System.IO.Path]::GetFileName($png)
        image_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $png).Hash.ToLowerInvariant()
        thumbnail = [System.IO.Path]::GetFileName($thumbnail)
    }
}

[pscustomobject]@{
    executable = $executable
    executable_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $executable).Hash.ToLowerInvariant()
    generated_at = [DateTimeOffset]::Now.ToString("o")
    contract = "P1-V06..P2-V10 ordinary-save close-city and wet-weather capture"
    captures = $manifest
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath `
    (Join-Path $outputRoot "manifest.json") -Encoding utf8

Write-Host "Wrote V06-V10 save-backed product suite to $outputRoot"
