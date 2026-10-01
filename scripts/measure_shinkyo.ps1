param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('shinkyo','hachiyo')][string]$City='shinkyo',
    [ValidateRange(15,3600)][int]$Seconds=45,
    [ValidateSet('running-static','paused-static','running-pan','paused-pan')]
    [string[]]$Cases=@('running-static','paused-static','running-pan','paused-pan'),
    [switch]$SynchronousTransport,
    [ValidateRange(20,10000)][double]$CameraHeight=1000,
    [switch]$MaxZoom,
    [switch]$Cap60,
    [double]$CameraX=1234.9, [double]$CameraZ=868.4,
    [double]$CameraPitch=1.32, [double]$CameraYaw=0.36,
    [switch]$PlayerView,
    [switch]$UncachedRoadActivity,
    [switch]$UncachedBuildingGrounding,
    [switch]$FlushEveryLog,
    [switch]$SynchronousRoadActivity,
    [switch]$SceneCapture,
    [switch]$RequireReadyScene,
    [ValidateSet(1,2,10,100)][int]$Speed=1,
    [switch]$AllowSimulationLag,
    [switch]$WidePan,
    [switch]$CityLoop,
    [ValidateRange(1,10000)][double]$PanSpeed=60,
    [switch]$PitchSweep,
    [switch]$ZoomSweep,
    [ValidateRange(0,10000)][double]$MaxSimulationPauseMs=10000
)
$ErrorActionPreference='Stop'
if ($PitchSweep -and ($CityLoop -or $WidePan)) { throw 'PitchSweep requires a fixed camera position' }
$repo=Split-Path $PSScriptRoot -Parent
$destination=[IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if (Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
New-Item -ItemType Directory -Path $destination | Out-Null
$exe=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$shaderHashes=[ordered]@{}
Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/shaders') -Filter '*.cso' |
    Sort-Object Name | ForEach-Object {
        $shaderHashes[$_.Name]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
    }
$manifest=[ordered]@{
    created=(Get-Date).ToString('o'); executable=$exe
    executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    shader_sha256=$shaderHashes; city=$City; seconds=$Seconds; cases=$Cases; speed=$Speed
    camera_height=$CameraHeight; pan_speed=$PanSpeed; cap60=[bool]$Cap60
    scene_capture=[bool]$SceneCapture; require_ready_scene=[bool]$RequireReadyScene; runs=@()
}
foreach ($case in $Cases) {
    $caseRoot=Join-Path $destination $case
    $profile=Join-Path $caseRoot 'profile'
    New-Item -ItemType Directory -Path $profile -Force | Out-Null
    $report=Join-Path $caseRoot 'result.txt'
    $arguments=@("--play-city=$City",'--flat-terrain','--time-of-day=16.25',
        '--perf-ui-soak','--perf-fixed-ui',"--perf-fixed-speed=$Speed",
        '--perf-width=1920','--perf-height=1080','--perf-warmup=120',
        "--perf-seconds=$Seconds",('--perf-profile="'+$profile+'"'),('--perf-capture="'+$report+'"'))
    if ($case.EndsWith('static')) { $arguments+='--perf-still-camera' }
    if ($case -eq 'paused-static') { $arguments+='--perf-static-scene' }
    if ($case -eq 'paused-pan') { $arguments+='--perf-paused' }
    if ($SynchronousTransport) { $arguments+='--perf-sync-transport' }
    if ($PSBoundParameters.ContainsKey('CameraHeight')) {
        $arguments+='--perf-camera-height='+$CameraHeight.ToString([Globalization.CultureInfo]::InvariantCulture)
    }
    if ($Cap60) { $arguments+='--perf-cap-60' }
    if ($MaxZoom) { $arguments+='--perf-camera-max-zoom' }
    if ($WidePan) { $arguments+='--perf-wide-pan' }
    if ($CityLoop) { $arguments+='--perf-city-loop' }
    $arguments+='--perf-pan-speed='+$PanSpeed.ToString([Globalization.CultureInfo]::InvariantCulture)
    if ($PitchSweep) { $arguments+='--perf-pitch-sweep' }
    if ($ZoomSweep) { $arguments+='--perf-zoom-sweep' }
    if ($UncachedRoadActivity) { $arguments+='--perf-uncached-road-activity' }
    if ($UncachedBuildingGrounding) { $arguments+='--perf-uncached-building-grounding' }
    if ($FlushEveryLog) { $arguments+='--perf-flush-every-log' }
    if ($SynchronousRoadActivity) { $arguments+='--perf-sync-road-activity' }
    if ($SceneCapture) { $arguments+='--perf-scene-capture' }
    if ($RequireReadyScene) { $arguments+='--perf-require-ready-scene' }
    if ($PlayerView) {
        foreach ($entry in @(@('x',$CameraX),@('z',$CameraZ),@('pitch',$CameraPitch),@('yaw',$CameraYaw))) {
            $arguments+='--perf-camera-'+$entry[0]+'='+$entry[1].ToString([Globalization.CultureInfo]::InvariantCulture)
        }
    }
    $manifest.runs+=@([ordered]@{case=$case; arguments=$arguments})
    $manifest | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath `
        (Join-Path $destination 'measurement-manifest.json') -Encoding utf8
    $savedProfile=$env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA=$profile
        $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseRoot/stdout.log" `
            -RedirectStandardError "$caseRoot/stderr.log"
    } finally { $env:LOCALAPPDATA=$savedProfile }
    $processHandle=$process.Handle
    $started=Get-Date
    while (-not $process.WaitForExit(10000)) {
        Write-Output "Shinkyo $case running (PID $($process.Id))."
        if (((Get-Date)-$started).TotalSeconds -gt ($Seconds+240)) {
            $process.Kill()
            throw "Shinkyo $case timed out"
        }
    }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "Shinkyo $case exited $($process.ExitCode)" }
    if (-not (Test-Path -LiteralPath $report)) { throw "Missing report: $report" }
    Get-Content -LiteralPath $report | Select-String '^(fps|frame_time_p99_ms|sim_ms|gpu_ms|web_ui_enabled|simulation_completion_ratio|frame_.*_mean_ms|transport_async_.*)='
    $analysisArguments=@("$PSScriptRoot/analyze_shinkyo.py",$destination,'--expected-speed',"$Speed")
    if ($City -eq 'hachiyo') { $analysisArguments+=@('--expected-fixture','Hachiyo 80M') }
    if ($AllowSimulationLag) { $analysisArguments+='--allow-simulation-lag' }
    if ($PSBoundParameters.ContainsKey('MaxSimulationPauseMs')) {
        $analysisArguments+='--max-simulation-pause-ms'
        $analysisArguments+=$MaxSimulationPauseMs.ToString([Globalization.CultureInfo]::InvariantCulture)
    }
    & python3 @analysisArguments
    if ($LASTEXITCODE -ne 0) { throw "Shinkyo $case capture validation failed" }
    Write-Output "Shinkyo $case complete: $report"
}
