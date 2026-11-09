param(
    [string]$OutputDirectory = 'out/slope-capture',
    [UInt64]$Seed = 200000,
    [double]$Hour = 13.5,
    [ValidateSet('hills','tilt','rolling','mountainous','coastal','river-valley')][string]$Terrain = 'hills',
    [ValidateRange(0,20)][double]$Hills = 8,
    [switch]$FullResTerrain,
    [switch]$NoLandscapeOverview,
    [ValidateRange(60,600)][double]$Wavelength = 140,
    [ValidateRange(0,12)][double]$Tilt = 4,
    [double]$TiltAzimuth = 90,
    [ValidateSet('street','rooftops','low-oblique','slopewall')][string[]]$Views = @('street','rooftops','low-oblique'),
    [ValidateRange(12,600)][int]$PrepareFrames = 120,
    [ValidateRange(30,3600)][int]$CaptureTimeoutSeconds = 600,
    [string[]]$ExtraArguments = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw "Missing web-ui-release executable: $exe" }
New-Item -ItemType Directory -Force -Path $output | Out-Null

# The ordinary population fixture respects terrain selection; new200k overrides it.
$jobs = @(
    @{ Name='street'; View='street'; Camera=@() },
    @{ Name='slopewall'; View='slopewall'; Camera=@() },
    @{ Name='rooftops'; View='rooftops'; Camera=@() },
    @{ Name='low-oblique'; View='street'; Camera=@('--capture-yaw=0.5','--capture-pitch=1.35') }
)
foreach ($job in $jobs) {
    if ($job.Name -notin $Views) { continue }
    $stem = 'slope-' + $job.Name
    $png = Join-Path $output ($stem + '.png')
    $profile = Join-Path $output ('profile-' + $job.Name)
    $stdout = Join-Path $output ($stem + '-stdout.log')
    $stderr = Join-Path $output ($stem + '-stderr.log')
    New-Item -ItemType Directory -Force -Path $profile | Out-Null
    # Never accept a PNG left by an earlier run as proof of success.
    if (Test-Path -LiteralPath $png) { Remove-Item -LiteralPath $png }
    $arguments = @('--play-city=200000', "--seed=$Seed", "--time-of-day=$($Hour.ToString('0.########', [Globalization.CultureInfo]::InvariantCulture))",
        "--play-city-capture-view=$($job.View)", "--play-city-capture-frame=$PrepareFrames",
        ('--play-city-capture="' + $png + '"'))
    if ($PSBoundParameters.ContainsKey('Tilt') -and !$PSBoundParameters.ContainsKey('Terrain')) { $Terrain = 'tilt' }
    if ($Terrain -eq 'hills') {
        $grade = $Hills.ToString([Globalization.CultureInfo]::InvariantCulture)
        $wavelengthText = $Wavelength.ToString([Globalization.CultureInfo]::InvariantCulture)
        $arguments += "--play-city-terrain-hills=$grade,$wavelengthText"
    } elseif ($Terrain -eq 'tilt') {
        $grade = $Tilt.ToString([Globalization.CultureInfo]::InvariantCulture)
        $azimuth = $TiltAzimuth.ToString([Globalization.CultureInfo]::InvariantCulture)
        $arguments += "--play-city-terrain-tilt=$grade,$azimuth"
    } elseif ($Terrain -ne 'rolling') { $arguments += "--terrain=$Terrain" }
    $arguments += $job.Camera
    $arguments += $ExtraArguments
    $arguments | Set-Content -LiteralPath (Join-Path $output ($stem + '-arguments.txt')) -Encoding utf8
    $previousLocal = $env:LOCALAPPDATA
    $previousDebug = $env:METROPLEX_DEBUG_SLOPE
    $previousFullRes = $env:METROPLEX_DEBUG_TERRAIN_FULLRES
    $previousNoOverview = $env:METROPLEX_DEBUG_NO_LANDSCAPE_OVERVIEW
    try {
        $env:LOCALAPPDATA = $profile
        $env:METROPLEX_DEBUG_SLOPE = '1'
        if ($FullResTerrain) { $env:METROPLEX_DEBUG_TERRAIN_FULLRES = '1' }
        if ($NoLandscapeOverview) { $env:METROPLEX_DEBUG_NO_LANDSCAPE_OVERVIEW = '1' }
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    } finally {
        $env:LOCALAPPDATA = $previousLocal
        $env:METROPLEX_DEBUG_SLOPE = $previousDebug
        $env:METROPLEX_DEBUG_TERRAIN_FULLRES = $previousFullRes
        $env:METROPLEX_DEBUG_NO_LANDSCAPE_OVERVIEW = $previousNoOverview
    }
    $null = $process.Handle
    $timedOut = !$process.WaitForExit($CaptureTimeoutSeconds * 1000)
    if ($timedOut) { $process.Kill(); $process.WaitForExit() }
    $gameLog = Join-Path $profile 'Metroplex/logs/metroplex.log'
    if (Test-Path -LiteralPath $gameLog) {
        Copy-Item -LiteralPath $gameLog -Destination (Join-Path $output ($stem + '-metroplex.log')) -Force
    }
    if ($timedOut) { throw "Capture timed out: $($job.Name). See $stderr and $gameLog" }
    if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $png)) {
        throw "Capture failed: $($job.Name), exit $($process.ExitCode). See $stderr and $gameLog"
    }
    Write-Output "$($job.Name): $png"
}
