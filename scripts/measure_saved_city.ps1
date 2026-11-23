param(
    [string]$Save,
    [ValidateSet('river-terrace','mountain-basin','lakeside-basin','coastal','japan-full','japan')][string]$FreshTerrain,
    [string]$JapanDem,
    [UInt64]$Seed=1000,
    [switch]$ShoreCamera,
    [switch]$ConfluenceCamera,
    [ValidateSet('none','material','height','slope','normal','rock','shore','lod','noise','curvature','albedo','shadow','lighting','representation','depth','ao','stages','lamp-occlusion','surface-material','glazing-radiance','surface-components','overview-albedo')]
    [string]$TerrainDebug='none',
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('none','power','water','sewage','air')][string]$View='none',
    [ValidateSet(1,2,10,100)][int]$Speed=10,
    [ValidateRange(5,300)][int]$Seconds=25,
    [ValidateRange(120,3600)][int]$WarmupFrames=600,
    [double]$CameraX=-0.8, [double]$CameraZ=150.3, [double]$CameraHeight=251.1,
    [double]$CameraPitch=0.936, [double]$CameraYaw=-1.383,
    [Nullable[double]]$CameraTarget=$null,
    [switch]$RoadDiagnostics,
    [switch]$SceneCapture,
    [switch]$NoUiPreview,
    [switch]$ZoningEditTest,
    [switch]$Cinematic,
    [switch]$FilmLens,
    [switch]$Paused,
    [switch]$KeepProfile,                  # keep the whole isolated profile (caches, WebView2, autosaves; ~100 MB to >1 GB per run)
    [switch]$PitchSweep,
    [switch]$ZoomSweep,
    [switch]$Photo,
    [switch]$PhotoSharp,
    [switch]$Sequence,
    [switch]$TransitionProbe,
    [ValidateRange(0.5,2.0)][double]$ExposureProbe=1,
    [ValidateRange(0,24)][double]$Hour=10,
    [ValidateSet('clear','rain')][string]$Weather='clear',
    [switch]$SynchronousActors,
    [ValidateRange(30,80)][double]$CameraFov=42,
    [string]$VisualInspector,
    [ValidateRange(0,500)][double]$PanSpeed=0
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
if ((!$Save -and !$FreshTerrain) -or ($Save -and $FreshTerrain)) { throw 'Specify either Save or FreshTerrain.' }
if($TransitionProbe -and ($Sequence -or $ZoomSweep -or $PitchSweep)) {
    throw 'TransitionProbe owns its camera and capture cadence; do not combine it with Sequence, ZoomSweep, or PitchSweep.'
}
if($TransitionProbe -and $Seconds -lt 40) { throw 'TransitionProbe requires Seconds >= 40 so every bounded capture can complete under readback load.' }
$source=if($Save) { (Resolve-Path -LiteralPath $Save).Path } else { $null }
$destination=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot } else { Join-Path $repo $OutputRoot }))
if(Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
$profile=Join-Path $destination 'profile'
New-Item -ItemType Directory -Path $profile -Force | Out-Null
if($VisualInspector) {
    New-Item -ItemType Directory -Path (Join-Path $profile 'Metroplex') -Force | Out-Null
    Copy-Item -LiteralPath $VisualInspector -Destination (Join-Path $profile 'Metroplex/visual_inspector.ini')
}
$snapshot=Join-Path $destination 'input.mplxsave'
$sourceHash=$null
if($source) {
    Copy-Item -LiteralPath $source -Destination $snapshot
    $sourceHash=(Get-FileHash -LiteralPath $snapshot -Algorithm SHA256).Hash
}
$report=Join-Path $destination 'result.txt'
$arguments=@('--perf-ui-soak','--perf-fixed-ui',"--perf-fixed-speed=$Speed",
    '--perf-still-camera','--perf-cap-60','--perf-width=1920','--perf-height=1080',
    "--perf-warmup=$WarmupFrames",'--g0-water-reference',
    "--perf-seconds=$Seconds",('--perf-profile="'+$profile+'"'),
    ('--perf-capture="'+$report+'"'))
if($source) { $arguments+=('--perf-city-source="'+$snapshot+'"') }
else { $arguments+=@("--terrain=$FreshTerrain","--seed=$Seed") }
if($JapanDem) { $arguments+=('--japan-dem="'+(Resolve-Path -LiteralPath $JapanDem).Path+'"') }
if($ShoreCamera) { $arguments+='--perf-shore-camera' }
if($ConfluenceCamera) { $arguments+='--perf-confluence-camera' }
if($TerrainDebug -ne 'none') { $arguments+='--terrain-debug='+$TerrainDebug }
foreach($entry in @(@('x',$CameraX),@('z',$CameraZ),@('height',$CameraHeight),@('pitch',$CameraPitch),@('yaw',$CameraYaw))) {
    $arguments+='--perf-camera-'+$entry[0]+'='+$entry[1].ToString([Globalization.CultureInfo]::InvariantCulture)
}
if($null -ne $CameraTarget) { $arguments+='--perf-camera-target-height='+([double]$CameraTarget).ToString([Globalization.CultureInfo]::InvariantCulture) }
if($View -ne 'none') { $arguments+='--perf-info-view='+$View }
if($SynchronousActors) { $arguments+='--perf-sync-road-activity' }
$arguments+='--perf-camera-fov='+($CameraFov*[Math]::PI/180).ToString([Globalization.CultureInfo]::InvariantCulture)
if($RoadDiagnostics) { $arguments+='--perf-road-diagnostics' }
if($SceneCapture) { $arguments+='--perf-scene-capture' }
if($NoUiPreview) { $arguments+='--perf-no-ui-preview' }
if($ZoningEditTest) { $arguments+='--perf-zoning-edit-test' }
if($Cinematic) { $arguments+='--cinematic' }
if($FilmLens) { $arguments+='--cinematic-lens' }
if($Paused) { $arguments+='--perf-paused' }
if($PitchSweep) { $arguments+='--perf-pitch-sweep' }
if($ZoomSweep) { $arguments+='--perf-zoom-sweep' }
if($Photo -or $PhotoSharp) { $arguments+='--photo-mode' }
if($PhotoSharp) { $arguments+='--g0-photo-sharp' }
if($Sequence) { $arguments+='--g0-scene-sequence' }
if($TransitionProbe) { $arguments+=@('--terrain-transition-probe','--perf-shore-camera') }
$arguments+='--g0-exposure='+$ExposureProbe.ToString([Globalization.CultureInfo]::InvariantCulture)
$arguments+='--time-of-day='+$Hour.ToString([Globalization.CultureInfo]::InvariantCulture)
$arguments+='--weather='+$Weather
if($PanSpeed -gt 0) {
    # A 500 m circle around the camera position, at PanSpeed metres per second.
    $arguments=@($arguments | Where-Object { $_ -ne '--perf-still-camera' })+@('--perf-city-loop',('--perf-pan-speed='+$PanSpeed.ToString([Globalization.CultureInfo]::InvariantCulture)))
}
$exe=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$shaderHashes=@{}
Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/shaders') -Filter '*.cso' | ForEach-Object {
    $shaderHashes[$_.Name]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
}
@{
    source=$source; snapshot=$snapshot; save_sha256=$sourceHash
    executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    shader_sha256=$shaderHashes
    created=(Get-Date).ToString('o'); arguments=$arguments
    fresh_terrain=$FreshTerrain; seed=$Seed; terrain_transition_probe=[bool]$TransitionProbe
    note=$(if($SceneCapture) {'Isolated profile. Scene readback is included in timing; not a play-performance benchmark.'} else {'Isolated profile, copied save or fresh generated terrain. No scene readback. UI preview is disabled only with NoUiPreview.'})
} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $destination 'capture.json') -Encoding utf8
$previousLocal=$env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA=$profile
    $process=Start-Process -FilePath $exe `
        -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $destination 'stdout.log') `
        -RedirectStandardError (Join-Path $destination 'stderr.log')
} finally { $env:LOCALAPPDATA=$previousLocal }
$null=$process.Handle
$start=Get-Date
while(-not $process.WaitForExit(10000)) {
    Write-Output "Saved-city diagnostic $View running (PID $($process.Id))."
    if(((Get-Date)-$start).TotalSeconds -gt $Seconds+180) {
        $process.Kill();throw 'Diagnostic process timed out'
    }
}
$process.WaitForExit()
# The isolated profile (pipeline/building caches, WebView2, autosaves, input save copy) is
# 100 MB to >1 GB per run and never read afterwards. Keep only the logs unless asked.
if(-not $KeepProfile) {
    $logs=Join-Path $profile 'Metroplex/logs'
    if(Test-Path -LiteralPath $logs) { Copy-Item -LiteralPath $logs -Destination (Join-Path $destination 'logs') -Recurse -Force }
    Remove-Item -LiteralPath $profile -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $snapshot -Force -ErrorAction SilentlyContinue
}
if($process.ExitCode -ne 0) { throw "Diagnostic failed: $($process.ExitCode)" }
if($SceneCapture -and !(Test-Path -LiteralPath ($report+'.scene.bmp'))) {
    throw 'Diagnostic exited without the requested scene image; increase Seconds/WarmupFrames and use a fresh output directory.'
}
if($ZoningEditTest) {
    Get-Content -LiteralPath (Join-Path $profile 'Metroplex/logs/metroplex.log') |
        Select-String 'Zoning edit:|Zoning rebuild:|Zoning fill:|Zoning command regression:'
    return
}
Get-Content -LiteralPath $report | Select-String '^(fps|fps_1p_low|simulation_to_wall_ratio|frame_time_p99_ms|sim_ms|gpu_ms|slow_frame_0_simulation_visual_projection_ms)='
