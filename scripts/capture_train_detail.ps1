param(
    [string]$Iteration = 'review',
    [string[]]$Views = @('front', 'side', 'roof', 'night'),
    [string]$OutputRoot = 'out/train-refinement-20260925'
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $OutputRoot $Iteration))
New-Item -ItemType Directory -Force $root | Out-Null
$exe = (Resolve-Path 'build/web-ui-release/bin/metroplex.exe').Path
$shots = @{
    front = @{ X=505; Z=469; Height=11; Pitch=1.10; Yaw=-1.72; Time=12 }
    ground = @{ X=505; Z=469; Height=14; Pitch=1.51; Yaw=-1.72; Time=12 }
    hero = @{ X=500; Z=467; Height=14; Pitch=1.43; Yaw=-2.15; Time=12 }
    showcase = @{ X=500; Z=467; Height=10; Pitch=1.53; Yaw=-2.15; Time=12; Target=1.85 }
    showcase_wide = @{ X=495; Z=466; Height=13; Pitch=1.53; Yaw=-2.30; Time=12; Target=1.85 }
    showcase_balanced = @{ X=498.5; Z=466.8; Height=12; Pitch=1.53; Yaw=-2.20; Time=12; Target=1.85 }
    evening = @{ X=498.5; Z=466.8; Height=12; Pitch=1.53; Yaw=-2.20; Time=17; Target=1.85 }
    trackside = @{ X=499; Z=466; Height=15; Pitch=1.55; Yaw=-2.04; Time=12; Target=1.1 }
    side = @{ X=455; Z=448; Height=11; Pitch=1.40; Yaw=0; Time=12 }
    roof = @{ X=455; Z=448; Height=20; Pitch=.30; Yaw=0; Time=12 }
    roofwide = @{ X=475; Z=455; Height=38; Pitch=.12; Yaw=0; Time=12 }
    night = @{ X=505; Z=469; Height=11; Pitch=1.10; Yaw=-1.72; Time=22 }
}
foreach ($view in $Views) {
    if (!$shots.ContainsKey($view)) { throw "Unknown view: $view" }
    $shot = $shots[$view]
    $targetHeight = if ($shot.ContainsKey('Target')) { $shot.Target } else { 2.3 }
    $profile = Join-Path $root "profile-$view"
    $capture = Join-Path $root "$view.txt"
    if (Test-Path "$capture.scene.bmp") { throw "Use a new iteration: $capture already exists" }
    $prior = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $arguments = @('--perf-ui-soak', '--perf-fixed-ui', '--perf-still-camera',
            '--perf-paused', '--perf-scene-capture', '--perf-require-ready-scene', '--perf-width=1920',
            '--perf-height=1080', '--perf-warmup=120', '--perf-seconds=12',
            '--play-city=100000', "--time-of-day=$($shot.Time)",
            "--perf-camera-x=$($shot.X)", "--perf-camera-z=$($shot.Z)",
            "--perf-camera-height=$($shot.Height)", "--perf-camera-pitch=$($shot.Pitch)",
            "--perf-camera-yaw=$($shot.Yaw)", "--perf-camera-target-height=$targetHeight",
            ('--perf-profile="'+$profile+'"'), ('--perf-capture="'+$capture+'"'))
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WindowStyle Hidden -PassThru -Wait
        if ($process.ExitCode -ne 0) { throw "Capture failed: $view, exit $($process.ExitCode)" }
        if (!(Test-Path "$capture.scene.bmp")) { throw "Scene not ready for $view; no image was produced" }
        Write-Output "$view : $capture.scene.bmp"
    } finally { $env:LOCALAPPDATA = $prior }
}
