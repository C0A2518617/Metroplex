param(
    [string]$OutputRoot = 'out/terrain-quality',
    [UInt64]$Seed = 1000,
    [ValidateSet('mountain-close','mountain-whole','mountain-composed','mountain-hero','city-view','forest-cliff','shore','hachiyo-hills','outer-biome','new-world-start','new-world-user',
        'lake-day-reflection','lake-sky-review','lake-sunset','lake-moon','slope-soil-rock','japanese-coast','japanese-coast-close','japanese-coast-inlet','japanese-coast-pine',
        'coast-mound','coast-aerial','coast-belt','coast-horizon','coast-horizon-b','city-close','paddy-close','paddy-low','settlement')]
    [string[]]$Views = @('mountain-close','mountain-whole','city-view','forest-cliff','shore'),
    [ValidateSet('normal','cinematic')][string[]]$Modes = @('normal','cinematic'),
    [ValidateSet('none','albedo','material','normal','rock','representation','shadow','surface-components')]
    [string[]]$DebugPasses = @('none','albedo','normal','rock','representation','shadow'),
    [ValidateRange(0,24)][double]$Hour = 13.5,
    [ValidateRange(0,12)][int]$Month = 0,
    [ValidateSet('','wild','connections','settlements')][string]$MapContent = '',
    [ValidateRange(0.4,2.5)][double]$HeightScale = 1.0,
    [ValidateRange(30,3600)][int]$WarmupFrames = 240,
    [ValidateRange(5,300)][int]$Seconds = 45,
    [ValidateRange(60,1800)][int]$TimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot } else { Join-Path $root $OutputRoot }))
if (Test-Path -LiteralPath $output) { throw 'Use a fresh output directory; prior captures are never overwritten.' }
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Missing web-ui-release executable: $exe" }
$jobs = @{
    'japanese-coast' = @{ Terrain='japanese-coast'; X=-650; Z=0; Target=2; Height=240; Pitch=1.24; Yaw=0.75; Fov=0.85 }
    'japanese-coast-close' = @{ Terrain='japanese-coast'; X=-720; Z=0; Target=2; Height=38; Pitch=1.20; Yaw=0.6; Fov=0.85 }
    'japanese-coast-inlet' = @{ Terrain='japanese-coast'; X=-420; Z=1800; Target=2; Height=210; Pitch=1.20; Yaw=0.75; Fov=0.85 }
    # Player-scale reviews of a new coastal game: an edited hill, the inland
    # grassland groves from high above, the pine belt and the inland horizon.
    'coast-mound' = @{ Terrain='japanese-coast'; X=250; Z=-100; Target=8; Height=150; Pitch=0.95; Yaw=0.75; Fov=0.85; BuildScript='scripts/build_scripts/terrain_mound.txt' }
    'settlement' = @{ Terrain='japanese-coast'; X=66; Z=-570; Target=4; Height=460; Pitch=1.05; Yaw=0.75; Fov=0.85 }
    'paddy-close' = @{ Terrain='japanese-coast'; X=250; Z=-320; Target=3; Height=40; Pitch=1.18; Yaw=0.75; Fov=0.85 }
    'paddy-low' = @{ Terrain='japanese-coast'; X=250; Z=-320; Target=3; Height=130; Pitch=1.30; Yaw=0.75; Fov=0.85 }
    'coast-aerial' = @{ Terrain='japanese-coast'; X=450; Z=0; Target=5; Height=700; Pitch=0.90; Yaw=0.75; Fov=0.85 }
    'coast-belt' = @{ Terrain='japanese-coast'; X=-560; Z=0; Target=4; Height=170; Pitch=1.05; Yaw=0.75; Fov=0.85 }
    'coast-horizon' = @{ Terrain='japanese-coast'; X=900; Z=0; Target=6; Height=130; Pitch=1.42; Yaw=0.0; Fov=0.85 }
    'coast-horizon-b' = @{ Terrain='japanese-coast'; X=900; Z=0; Target=6; Height=130; Pitch=1.42; Yaw=1.57; Fov=0.85 }
    'japanese-coast-pine' = @{ Terrain='japanese-coast'; X=-540; Z=0; Target=3; Height=26; Pitch=1.0; Yaw=0.75; Fov=0.85 }
    'mountain-close' = @{ Terrain='mountain-basin'; X=-3000; Z=5200; Target=450; Height=480; Pitch=1.10; Yaw=-0.55; Fov=0.733 }
    'mountain-whole' = @{ Terrain='mountain-basin'; X=-3000; Z=5200; Target=350; Height=1400; Pitch=1.42; Yaw=-0.40; Fov=0.733 }
    'mountain-composed' = @{ Terrain='mountain-basin'; X=-2500; Z=5200; Target=500; Height=1700; Pitch=1.30; Yaw=-0.40; Fov=0.733 }
    'mountain-hero' = @{ Terrain='mountain-basin'; X=-2500; Z=5200; Target=450; Height=1000; Pitch=1.44; Yaw=-0.40; Fov=0.80 }
    'city-close' = @{ PlayCity='50000'; Terrain='mountain-basin'; X=0; Z=0; Target=20; Height=260; Pitch=1.15; Yaw=-1.15; Fov=0.733 }
    'city-view' = @{ PlayCity='50000'; Terrain='mountain-basin'; X=0; Z=0; Target=100; Height=1000; Pitch=1.25; Yaw=-1.15; Fov=0.733 }
    'forest-cliff' = @{ Terrain='mountain-basin'; X=-3500; Z=5000; Target=300; Height=950; Pitch=1.00; Yaw=-0.75; Fov=0.733 }
    'shore' = @{ Terrain='lakeside-basin'; X=0; Z=0; Height=240; Pitch=1.23; Yaw=-0.80; Fov=0.733; Shore=$true }
    'hachiyo-hills' = @{ PlayCity='hachiyo'; X=0; Z=1500; Target=110; Height=950; Pitch=1.20; Yaw=-1.57; Fov=0.733 }
    'outer-biome' = @{ Terrain='expansive-river-terrace'; X=50000; Z=20000; Target=300; Height=1200; Pitch=1.22; Yaw=-0.75; Fov=0.733 }
    'new-world-start' = @{ Terrain='expansive-river-terrace'; X=0; Z=0; Target=3; Height=520; Pitch=0.72; Yaw=0; Fov=0.733 }
    # Camera reconstructed from the New Game session's timestamped play log.
    'new-world-user' = @{ Terrain='expansive-river-terrace'; X=1264.3; Z=1129.0; Target=3; Height=516.4; Pitch=0.935; Yaw=1.863; Fov=0.733 }
    # Perspective forward azimuth is yaw. At 13.5h the sun is at -2.054 rad,
    # at 17.5h -1.007 rad; the 22h moon is opposite the sun at -2.970 rad.
    # A high pitch is a low look angle (pi/2 is horizontal): sky and water
    # share the frame. LakeCenter places the target above the first lake.
    'lake-day-reflection' = @{ Terrain='lakeside-basin'; X=0; Z=0; Height=220; Pitch=1.44; Yaw=-2.054; Fov=0.733; LakeCenter=$true; RecommendedHour=13.5 }
    # Fixed north-east composition used for the original cloud/forest review.
    'lake-sky-review' = @{ Terrain='lakeside-basin'; X=0; Z=0; Height=220; Pitch=1.55; Yaw=0.9; Fov=0.733; LakeCenter=$true; RecommendedHour=13.5 }
    'lake-sunset' = @{ Terrain='lakeside-basin'; X=0; Z=0; Height=220; Pitch=1.49; Yaw=-1.007; Fov=0.733; LakeCenter=$true; RecommendedHour=17.5 }
    'lake-moon' = @{ Terrain='lakeside-basin'; X=0; Z=0; Height=220; Pitch=1.53; Yaw=-2.970; Fov=0.733; LakeCenter=$true; RecommendedHour=22.0 }
    'slope-soil-rock' = @{ Terrain='mountain-basin'; X=-3000; Z=5200; Target=450; Height=170; Pitch=1.03; Yaw=-0.55; Fov=0.680; RecommendedHour=13.5 }
}
$culture = [Globalization.CultureInfo]::InvariantCulture
function Number([double]$value) { return $value.ToString('R',$culture) }
New-Item -ItemType Directory -Path $output | Out-Null
$manifest = [ordered]@{
    created = (Get-Date).ToString('o'); executable = $exe
    executable_sha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    shader_sha256 = @{}
    seed = $Seed; hour = $Hour; height_scale = $HeightScale
    warmup_frames = $WarmupFrames; seconds = $Seconds; dynamic_resolution = $false; captures = @()
}
Get-ChildItem -LiteralPath (Join-Path $root 'build/web-ui-release/bin/shaders') -Filter '*.cso' | ForEach-Object {
    $manifest.shader_sha256[$_.Name] = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
}
foreach ($view in $Views) {
    $job = $jobs[$view]
    foreach ($mode in $Modes) {
        foreach ($debug in $DebugPasses) {
            $stem = "$view-$mode-$debug"
            $folder = Join-Path $output $stem
            $profile = Join-Path $folder 'profile'
            New-Item -ItemType Directory -Path $profile -Force | Out-Null
            $report = Join-Path $folder 'result.txt'
            $bmp = "$report.scene.bmp"
            $args = @('--perf-ui-soak','--perf-fixed-ui','--perf-still-camera','--perf-paused',
                '--perf-cap-60','--perf-width=1920','--perf-height=1080',
                '--perf-scene-capture',"--perf-warmup=$WarmupFrames","--perf-seconds=$Seconds",
                "--time-of-day=$(Number $Hour)",
                "--perf-camera-x=$(Number $job.X)","--perf-camera-z=$(Number $job.Z)",
                "--perf-camera-height=$(Number ($job.Height * $HeightScale))","--perf-camera-pitch=$(Number $job.Pitch)",
                "--perf-camera-yaw=$(Number $job.Yaw)","--perf-camera-fov=$(Number $job.Fov)",
                ('--perf-profile="' + $profile + '"'),('--perf-capture="' + $report + '"'))
            if ($Month -gt 0) { $args += "--month=$Month" }
            if ($MapContent) { $args += "--map-content=$MapContent" }
            if ($job.PlayCity) { $args += "--play-city=$($job.PlayCity)" }
            if ($job.Terrain) { $args += @("--terrain=$($job.Terrain)","--seed=$Seed") }
            if ($job.BuildScript) {
                # The script starts after the warmup and needs a running clock;
                # capture once its edits and the terrain refresh have landed.
                $args = @($args | Where-Object { $_ -ne '--perf-paused' })
                $args += @(('--perf-build-script="' + (Join-Path $root $job.BuildScript) + '"'),
                    "--perf-scene-capture-delay=$($WarmupFrames + 900)")
            }
            if ($job.Shore) { $args += '--perf-shore-camera' }
            if ($job.LakeCenter) { $args += '--perf-lake-center-camera' }
            if ($job.ContainsKey('Target')) { $args += "--perf-camera-target-height=$(Number $job.Target)" }
            if ($mode -eq 'cinematic') { $args += '--cinematic' }
            if ($debug -ne 'none') { $args += "--terrain-debug=$debug" }
            $oldLocal = $env:LOCALAPPDATA
            $oldDynamicResolution = $env:METROPLEX_DYNAMIC_RESOLUTION
            try {
                $env:LOCALAPPDATA = $profile
                # Quality comparisons keep the full scene at the requested
                # resolution, independent of the normal-play GPU controller.
                $env:METROPLEX_DYNAMIC_RESOLUTION = '0'
                $process = Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root `
                    -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $folder 'stdout.log') `
                    -RedirectStandardError (Join-Path $folder 'stderr.log')
            } finally {
                $env:LOCALAPPDATA = $oldLocal
                $env:METROPLEX_DYNAMIC_RESOLUTION = $oldDynamicResolution
            }
            $null = $process.Handle
            $peakWorkingSetBytes = [long]0
            $captureTimer = [Diagnostics.Stopwatch]::StartNew()
            while (!$process.WaitForExit(500)) {
                $process.Refresh()
                $peakWorkingSetBytes = [Math]::Max($peakWorkingSetBytes, $process.WorkingSet64)
                if ($captureTimer.Elapsed.TotalSeconds -ge $TimeoutSeconds) {
                    $process.Kill(); $process.WaitForExit()
                    throw "Capture timed out: $stem"
                }
            }
            if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $bmp -PathType Leaf)) {
                throw "Capture failed: $stem (exit $($process.ExitCode)); see $folder/stderr.log"
            }
            if (Select-String -LiteralPath $report -Pattern '^dynamic_resolution_active_frames=[1-9][0-9]*$' -Quiet) {
                throw "Dynamic resolution was active during the quality capture: $stem"
            }
            if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.executable_sha256) {
                throw "Executable changed during capture: $stem"
            }
            foreach ($shaderName in $manifest.shader_sha256.Keys) {
                $shaderPath = Join-Path $root "build/web-ui-release/bin/shaders/$shaderName"
                if ((Get-FileHash -LiteralPath $shaderPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne
                    $manifest.shader_sha256[$shaderName]) {
                    throw "Shader changed during capture: $stem ($shaderName)"
                }
            }
            $stream = [IO.File]::OpenRead($bmp)
            try {
                if ($stream.Length -lt 100000 -or $stream.ReadByte() -ne 66 -or $stream.ReadByte() -ne 77) {
                    throw "Invalid BMP capture: $bmp"
                }
                $reader = [IO.BinaryReader]::new($stream)
                $stream.Position = 18
                if ($reader.ReadInt32() -ne 1920 -or [Math]::Abs($reader.ReadInt32()) -ne 1080) {
                    throw "Unexpected BMP dimensions: $bmp"
                }
            } finally { $stream.Dispose() }
            $png = Join-Path $folder 'scene.png'
            $bitmap = [Drawing.Bitmap]::new($bmp)
            try { $bitmap.Save($png, [Drawing.Imaging.ImageFormat]::Png) }
            finally { $bitmap.Dispose() }
            $manifest.captures += [ordered]@{
                view=$view; mode=$mode; debug=$debug; terrain=$job.Terrain; play_city=$job.PlayCity
                recommended_hour=$job.RecommendedHour
                image=$bmp; sha256=(Get-FileHash -LiteralPath $bmp -Algorithm SHA256).Hash.ToLowerInvariant()
                preview_png=$png; preview_sha256=(Get-FileHash -LiteralPath $png -Algorithm SHA256).Hash.ToLowerInvariant()
                peak_working_set_bytes=$peakWorkingSetBytes
                arguments=$args
            }
            $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $output 'capture-manifest.json') -Encoding utf8
            Write-Output "Captured $stem"
        }
    }
}
