param(
    [ValidateSet('Play','Capture','Benchmark')][string]$Mode='Play',
    [switch]$SkipBuild,
    [string]$OutputDirectory='build/web-ui-release/shinkyo',
    [double]$Hour=16.25,
    [string[]]$CameraArguments=@()
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
Set-Location -LiteralPath $root
if (-not $SkipBuild) {
    & "$root/build.bat" build
    if ($LASTEXITCODE -ne 0) {throw 'web-ui-release build failed'}
}
$output=[IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$exe=Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
$hourText=$Hour.ToString('0.00',[Globalization.CultureInfo]::InvariantCulture)
$arguments=@('--play-city=shinkyo','--flat-terrain',"--time-of-day=$hourText")
if ($Mode -eq 'Capture') {
    if ($CameraArguments.Count -eq 0) {
        $CameraArguments=@('--capture-x=1250','--capture-z=1100',
            '--capture-height=185','--capture-pitch=1.12','--capture-yaw=0.52')
    }
    $arguments+=@('--play-city-capture-view=hero',"--play-city-capture=`"$output/shinkyo.bmp`"",
        "--play-city-save=`"$output/shinkyo.city`"")+ $CameraArguments
} elseif ($Mode -eq 'Benchmark') {
    # Active sandbox simulation, uncapped render, with a reproducible pan.
    $arguments+=@('--perf-scenario=shinkyo','--perf-warmup=300','--perf-frames=1800',
        "--perf-capture=`"$output/performance.txt`"")
}
if ($Mode -eq 'Play') {
    Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root
    exit 0
}
$process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
    -WindowStyle Hidden -PassThru -RedirectStandardOutput "$output/$Mode-stdout.log" `
    -RedirectStandardError "$output/$Mode-stderr.log"
for ($i=0;$i -lt 10 -and -not $process.WaitForExit(30000);$i++) {
    Write-Output "Shinkyo $Mode is running (PID $($process.Id))."
}
if (-not $process.HasExited) {throw "Shinkyo $Mode timed out (PID $($process.Id)); output: $output"}
if ($process.ExitCode -ne 0) {throw "Shinkyo $Mode failed: $($process.ExitCode); output: $output"}
if ($Mode -eq 'Benchmark') {
    $report=@{}
    foreach ($line in Get-Content -LiteralPath "$output/performance.txt") {
        $entry=$line -split '=',2
        if ($entry.Count -eq 2) {$report[$entry[0]]=$entry[1]}
    }
    $culture=[Globalization.CultureInfo]::InvariantCulture
    $population=[long]$report.fixture_initial_residents
    if ($report.fixture_name -ne 'Shinkyo' -or $population -le 10000000 -or
        $population -ge 11000000 -or $population % 1000 -eq 0 -or
        [long]$report.fixture_initial_jobs % 1000 -eq 0) {
        throw 'Shinkyo initial settlement validation failed'
    }
    if ([long]$report.frames -ne 1800 -or [long]$report.simulation_ticks -le 0 -or
        [double]::Parse($report.simulation_completion_ratio,$culture) -lt .95) {
        throw 'Shinkyo benchmark did not complete active real-time simulation'
    }
    if ([long]$report.authored_building_skipped_limits -ne 0 -or
        ([long]$report.authored_building_instances + [long]$report.resident_instances) -ne
            [long]$report.fixture_buildings) {
        throw 'Shinkyo benchmark has missing building bodies'
    }
    Write-Output "Measured FPS=$($report.fps), p95=$($report.frame_time_p95_ms)ms, p99=$($report.frame_time_p99_ms)ms."
}
Write-Output "Shinkyo $Mode complete: $output"
