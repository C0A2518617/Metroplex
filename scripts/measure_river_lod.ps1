param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [string]$Executable,
    [ValidateRange(20,10000)][double[]]$Heights=@(60,180,500,2500),
    [double]$CameraX=5410, [double]$CameraZ=3000,
    [ValidateRange(0.1,1.55)][double]$CameraPitch=1.12,
    [double]$CameraYaw=0,
    [ValidateRange(5,3600)][int]$Seconds=10,
    [switch]$Timing,
    [switch]$Zoom
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
if (!$Executable) { $Executable=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe' }
$Executable=[IO.Path]::GetFullPath($Executable)
$destination=[IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if (Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
New-Item -ItemType Directory -Path $destination | Out-Null
$culture=[Globalization.CultureInfo]::InvariantCulture
foreach($height in $Heights) {
    $caseRoot=Join-Path $destination ($height.ToString($culture))
    $profile=Join-Path $caseRoot 'profile'
    New-Item -ItemType Directory -Path (Join-Path $profile 'Metroplex') -Force | Out-Null
    $settings=Join-Path $env:LOCALAPPDATA 'Metroplex/settings.ini'
    if(Test-Path -LiteralPath $settings) { Copy-Item -LiteralPath $settings -Destination (Join-Path $profile 'Metroplex/settings.ini') }
    $report=Join-Path $caseRoot 'result.txt'
    # River remains canonical at every zoom. Fixed warmup is intentional:
    # far river views may have no actors, so actor-ready gating is inapplicable.
    $arguments=@('--play-city=hachiyo','--region-center=0','--time-of-day=14.5',
        '--perf-ui-soak','--perf-fixed-ui','--perf-fixed-speed=1','--perf-paused',
        '--perf-width=1920','--perf-height=1080','--perf-warmup=600','--perf-cap-60',
        '--perf-still-camera',('--perf-camera-x='+$CameraX.ToString($culture)),
        ('--perf-camera-z='+$CameraZ.ToString($culture)),
        ('--perf-camera-pitch='+$CameraPitch.ToString($culture)),
        ('--perf-camera-yaw='+$CameraYaw.ToString($culture)),
        ('--perf-camera-height='+$height.ToString($culture)),"--perf-seconds=$Seconds",
        ('--perf-profile="'+$profile+'"'),('--perf-capture="'+$report+'"'))
    if(!$Timing) { $arguments+='--perf-scene-capture' }
    if($Zoom) { $arguments+='--perf-zoom-sweep' }
    $manifest=[ordered]@{executable=$Executable;sha256=(Get-FileHash $Executable).Hash;
        height=$height;timing=[bool]$Timing;zoom=[bool]$Zoom;arguments=$arguments;status='starting';pid=$null}
    $manifestPath=Join-Path $caseRoot 'manifest.json'
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
    $savedProfile=$env:LOCALAPPDATA; $process=$null
    try {
        try {
            $env:LOCALAPPDATA=$profile
            $process=Start-Process -FilePath $Executable -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseRoot/stdout.log" -RedirectStandardError "$caseRoot/stderr.log"
        } finally { $env:LOCALAPPDATA=$savedProfile }
        $null=$process.Handle
        $manifest.pid=$process.Id;$manifest.status='running'
        $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
        $timer=[Diagnostics.Stopwatch]::StartNew()
        while(!$process.WaitForExit(10000)) {
            Write-Output "River LOD height=$height PID=$($process.Id) $([int]$timer.Elapsed.TotalSeconds)s"
            if($timer.Elapsed.TotalSeconds -gt $Seconds+240) { throw 'Owned river capture timed out' }
        }
        $process.WaitForExit()
        if($process.ExitCode -ne 0) { throw "River capture exited $($process.ExitCode)" }
        $values=@{}
        foreach($line in Get-Content -LiteralPath $report) { if($line -match '^([^=]+)=(.*)$') { $values[$matches[1]]=$matches[2] } }
        if($values.fixture_name -ne 'Hachiyo 80M' -or $values.terrain_generator -ne '5' -or $values.simulation_ticks -ne '0') { throw 'Wrong river scenario or paused state' }
        if(!$Timing -and !(Test-Path -LiteralPath "$report.scene.bmp")) { throw 'Missing river image' }
        $frames=@(Import-Csv -LiteralPath "$report.frames.csv")
        if($frames.Count -eq 0) { throw 'No measured river frames' }
        $durationMs=0.0; $maximumMs=0.0; $over100=0
        $minimumHeight=[double]::PositiveInfinity; $maximumHeight=[double]::NegativeInfinity
        foreach($frame in $frames) {
            $ms=[double]::Parse($frame.frame_ms,$culture)
            $sampleHeight=[double]::Parse($frame.camera_world_height,$culture)
            if([double]::IsNaN($ms) -or [double]::IsInfinity($ms) -or $ms -le 0 -or
                [double]::IsNaN($sampleHeight) -or [double]::IsInfinity($sampleHeight) -or
                [double]::Parse($frame.speed,$culture) -ne 0) { throw 'Invalid river frame or unpaused simulation' }
            $durationMs+=$ms; $maximumMs=[math]::Max($maximumMs,$ms)
            if($ms -gt 100) { ++$over100 }
            $minimumHeight=[math]::Min($minimumHeight,$sampleHeight)
            $maximumHeight=[math]::Max($maximumHeight,$sampleHeight)
        }
        if($durationMs/1000 -lt $Seconds-0.1) { throw 'Measured river duration is incomplete' }
        if($Zoom -and ($values.perf_zoom_sweep -ne '1' -or $maximumHeight-$minimumHeight -lt 1)) {
            throw 'Requested river zoom did not move during measurement'
        }
        if(!$Zoom -and ($maximumHeight-$minimumHeight -gt 0.01 -or [math]::Abs($minimumHeight-$height) -gt 0.01)) {
            throw 'Still river camera did not retain the requested zoom'
        }
        $manifest.measured_frames=$frames.Count; $manifest.measured_seconds=$durationMs/1000
        $manifest.maximum_frame_ms=$maximumMs; $manifest.frames_over_100ms=$over100
        $manifest.minimum_camera_world_height=$minimumHeight; $manifest.maximum_camera_world_height=$maximumHeight
        $manifest.status='complete'
        $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
        Write-Output "River LOD height=$height FPS=$($values.fps) GPU=$($values.gpu_ms)"
    } catch {
        $manifest.status='failed';$manifest.error=$_.Exception.Message
        $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
        throw
    } finally {
        if($process) { if(!$process.HasExited) { $process.Kill();$process.WaitForExit(10000) | Out-Null };$process.Dispose() }
    }
}
