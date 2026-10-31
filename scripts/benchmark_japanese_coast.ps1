param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('hero','close')][string[]]$Views = @('hero','close'),
    [ValidateRange(1,5)][int]$Runs = 2,
    [ValidateRange(5,120)][int]$Seconds = 15,
    [ValidateRange(60,1800)][int]$WarmupFrames = 240,
    [switch]$DynamicResolution,
    [switch]$Motion
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($OutputRoot)){$OutputRoot}else{Join-Path $root $OutputRoot}))
if(Test-Path -LiteralPath $output){throw 'Use a fresh benchmark output directory.'}
$exe=Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
New-Item -ItemType Directory -Path $output | Out-Null
$manifest=[ordered]@{
    created=(Get-Date).ToString('o'); executable=$exe
    executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    shader_sha256=@{}; seed=1000; width=1920; height=1080; hour=13.5
    dynamic_resolution=[bool]$DynamicResolution; motion=[bool]$Motion
    warmup_frames=$WarmupFrames; seconds=$Seconds; screenshots=$false; runs=@()
}
Get-ChildItem -LiteralPath (Join-Path $root 'build/web-ui-release/bin/shaders') -Filter '*.cso' | ForEach-Object {
    $manifest.shader_sha256[$_.Name]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
}
$cameras=@{
    hero=@{X=-650;Z=0;Height=240;Pitch=1.24;Yaw=.75}
    close=@{X=-720;Z=0;Height=38;Pitch=1.20;Yaw=.60}
}
foreach($view in $Views){for($run=1;$run -le $Runs;$run++){
    $folder=Join-Path $output "$view-$run"
    $profile=Join-Path $folder 'profile'
    New-Item -ItemType Directory -Path $profile -Force | Out-Null
    $report=Join-Path $folder 'result.txt'
    $camera=$cameras[$view]
    $arguments=@('--perf-ui-soak','--perf-fixed-ui','--perf-paused','--perf-cap-60',
        '--perf-width=1920','--perf-height=1080','--terrain=japanese-coast','--seed=1000',
        '--time-of-day=13.5','--perf-camera-target-height=2','--perf-camera-fov=0.85',
        "--perf-warmup=$WarmupFrames","--perf-seconds=$Seconds",
        ('--perf-profile="'+$profile+'"'),('--perf-capture="'+$report+'"'))
    if(!$Motion){$arguments+='--perf-still-camera'}
    foreach($name in @('X','Z','Height','Pitch','Yaw')){
        $arguments+='--perf-camera-'+$name.ToLowerInvariant()+'='+
            ([double]$camera[$name]).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
    }
    $oldLocal=$env:LOCALAPPDATA;$oldDynamic=$env:METROPLEX_DYNAMIC_RESOLUTION
    try {
        $env:LOCALAPPDATA=$profile
        $env:METROPLEX_DYNAMIC_RESOLUTION=$(if($DynamicResolution){'1'}else{'0'})
        $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $folder 'stdout.log') `
            -RedirectStandardError (Join-Path $folder 'stderr.log')
    } finally {$env:LOCALAPPDATA=$oldLocal;$env:METROPLEX_DYNAMIC_RESOLUTION=$oldDynamic}
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while(!$process.WaitForExit(500)){
        if($timer.Elapsed.TotalSeconds -gt 600){$process.Kill();$process.WaitForExit();throw "Benchmark timeout: $view-$run"}
    }
    if($process.ExitCode -ne 0){throw "Benchmark failed: $view-$run, exit $($process.ExitCode)"}
    if((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $manifest.executable_sha256){throw 'Executable changed during measurement.'}
    foreach($shader in $manifest.shader_sha256.Keys){
        if((Get-FileHash -LiteralPath (Join-Path $root "build/web-ui-release/bin/shaders/$shader") -Algorithm SHA256).Hash -ne
            $manifest.shader_sha256[$shader]){throw "Shader changed during measurement: $shader"}
    }
    $values=@{}
    foreach($line in Get-Content -LiteralPath $report){if($line -match '^([^=]+)=(.*)$'){$values[$matches[1]]=$matches[2]}}
    $metrics=[ordered]@{view=$view;run=$run;report=$report;arguments=$arguments}
    foreach($key in @('fps','frames','frame_time_p50_ms','frame_time_p95_ms','frame_time_p99_ms',
        'gpu_ms','gpu_vegetation_ms','gpu_terrain_roads_ms','gpu_water_ms','triangles','render_scale_mean',
        'vegetation_resident_instances','vegetation_pending_tiles','vegetation_stand_instances',
        'vegetation_billboard_instances','vegetation_billboard_instances_last')){
        if($values.ContainsKey($key)){$metrics[$key]=[double]::Parse($values[$key],[Globalization.CultureInfo]::InvariantCulture)}
    }
    $manifest.runs+=$metrics
    $manifest|ConvertTo-Json -Depth 10|Set-Content -LiteralPath (Join-Path $output 'benchmark.json') -Encoding utf8
    Write-Output "$view-$run fps=$($values.fps) gpu=$($values.gpu_ms) vegetation=$($values.gpu_vegetation_ms) scale=$($values.render_scale_mean)"
}}
