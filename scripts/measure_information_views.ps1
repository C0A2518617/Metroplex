param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [string]$Executable,
    [ValidateSet('none','economy','land-value','power','cycle')]
    [string[]]$Views=@('none','economy','land-value','power'),
    [ValidateSet('paused-static','running-static','paused-pan','running-pan','paused-zoom','running-zoom')]
    [string[]]$Cases=@('paused-static','running-static'),
    [ValidateSet('timing','images','both')][string]$RunKind='both',
    [ValidateRange(15,3600)][int]$Seconds=40,
    [ValidateRange(0,10000)][int]$WarmupFrames=120,
    [ValidateSet(1,2,10,100)][int]$Speed=1,
    [double]$CameraX=3634.5, [double]$CameraZ=2739.1,
    [ValidateRange(20,10000)][double]$CameraHeight=488.3,
    [double]$CameraPitch=1.225, [double]$CameraYaw=0.35,
    [ValidateRange(1,1000)][double]$PanSpeed=60,
    [string]$SettingsPath,
    [switch]$LegacyBaseline,
    [switch]$Uncapped
)
# Timing and screenshots use distinct fresh processes/profiles. The legacy
# binary only supports power; its command is evidence of intent, not proof of
# the active view. Its separate BMPs require visual review before accepting it.
$ErrorActionPreference='Stop'
$culture=[Globalization.CultureInfo]::InvariantCulture
$repo=Split-Path $PSScriptRoot -Parent
$destination=[IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if (-not $Executable) { $Executable=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe' }
$Executable=[IO.Path]::GetFullPath($Executable)
if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) { throw "Missing executable: $Executable" }
if (Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
if ($Views.Count -eq 0 -or $Cases.Count -eq 0 -or
    @($Views | Select-Object -Unique).Count -ne $Views.Count -or
    @($Cases | Select-Object -Unique).Count -ne $Cases.Count) { throw 'Views/Cases must be nonempty without duplicates' }
if ($LegacyBaseline -and @($Views | Where-Object { $_ -notin @('none','power') }).Count) {
    throw 'LegacyBaseline supports only -Views none,power; economy/land-value/cycle require the new diagnostic'
}
if ('cycle' -in $Views -and $Seconds -lt 40) { throw 'Cycle requires at least 40 measured seconds' }
if (-not $SettingsPath) { $SettingsPath=Join-Path $env:LOCALAPPDATA 'Metroplex/settings.ini' }
elseif (-not (Test-Path -LiteralPath $SettingsPath -PathType Leaf)) { throw "Missing settings: $SettingsPath" }
New-Item -ItemType Directory -Path $destination | Out-Null
$settingsSnapshot=Join-Path $destination 'settings-baseline.ini'
$settingsHash=$null
if (Test-Path -LiteralPath $SettingsPath -PathType Leaf) {
    Copy-Item -LiteralPath $SettingsPath -Destination $settingsSnapshot
    $settingsHash=(Get-FileHash -LiteralPath $settingsSnapshot -Algorithm SHA256).Hash
}
$shaderHashes=[ordered]@{}
Get-ChildItem -LiteralPath (Join-Path (Split-Path $Executable -Parent) 'shaders') -Filter '*.cso' |
    Sort-Object Name | ForEach-Object { $shaderHashes[$_.Name]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
$manifest=[ordered]@{
    created=(Get-Date).ToString('o'); executable=$Executable
    executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
    shader_sha256=$shaderHashes; settings_source=$SettingsPath; settings_sha256=$settingsHash
    settings_default=($null -eq $settingsHash); fixture='Hachiyo 80M'; seconds=$Seconds
    views=$Views; cases=$Cases; run_kind=$RunKind; legacy_baseline=[bool]$LegacyBaseline
    warmup_frames=$WarmupFrames; speed=$Speed; cap60=(-not $Uncapped)
    camera_x=$CameraX; camera_z=$CameraZ; camera_height=$CameraHeight
    camera_pitch=$CameraPitch; camera_yaw=$CameraYaw; pan_speed=$PanSpeed; runs=@()
}
function Save-Manifest {
    $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $destination 'measurement-manifest.json') -Encoding utf8
}
function Number([string]$Value,[string]$Label) {
    $number=0.0
    if (-not [double]::TryParse($Value,[Globalization.NumberStyles]::Float,$culture,[ref]$number) -or
        [double]::IsNaN($number) -or [double]::IsInfinity($number)) { throw "Invalid $Label : $Value" }
    return $number
}
function Frame-Summary($Rows,[string]$Case,[string]$View,[string]$Phase) {
    $times=@($Rows | ForEach-Object { Number $_.frame_ms 'frame_ms' } | Sort-Object)
    if ($times.Count -eq 0) { throw "No frames for $Case/$View/$Phase" }
    $item=[ordered]@{case=$Case; view=$View; phase=$Phase; frames=$times.Count
        frame_p95_ms=$times[[Math]::Max(0,[int][Math]::Ceiling(.95*$times.Count)-1)]
        frame_p99_ms=$times[[Math]::Max(0,[int][Math]::Ceiling(.99*$times.Count)-1)]
        frame_max_ms=$times[-1]; frames_over_50ms=@($times | Where-Object { $_ -gt 50 }).Count
        frames_over_100ms=@($times | Where-Object { $_ -gt 100 }).Count}
    foreach ($column in @('simulation_ms','web_snapshot_ms','native_ui_ms','render_call_ms','other_ms','prepare_draw_ms','gpu_ms','overlay_gpu_ms')) {
        if ($Rows[0].PSObject.Properties.Name -contains $column) {
            $measure=$Rows | ForEach-Object { Number $_.$column $column } | Measure-Object -Average -Maximum
            $item[$column+'_mean']=$measure.Average; $item[$column+'_max']=$measure.Maximum
        }
    }
    return [pscustomobject]$item
}
$plans=@()
if ($RunKind -ne 'images') {
    foreach ($case in $Cases) { foreach ($view in $Views) {
        $plans+=@{kind='timing'; case=$case; view=$view; seconds=$Seconds}
    } }
}
if ($RunKind -ne 'timing') {
    $imageViews=@($Views | Where-Object { $_ -ne 'cycle' })
    if ('cycle' -in $Views) { $imageViews+=@('none','economy','land-value','power') }
    foreach ($view in @($imageViews | Select-Object -Unique)) {
        $plans+=@{kind='images'; case='paused-static'; view=$view; seconds=15}
    }
}
$summaries=@(); $phaseSummaries=@()
foreach ($plan in $plans) {
    $case=$plan.case; $view=$plan.view; $kind=$plan.kind
    $caseRoot=Join-Path $destination "$kind/$case-$view"
    $profile=Join-Path $caseRoot 'profile'
    $profileSettings=Join-Path $profile 'Metroplex'
    New-Item -ItemType Directory -Path $profileSettings -Force | Out-Null
    if ($settingsHash) { Copy-Item -LiteralPath $settingsSnapshot -Destination (Join-Path $profileSettings 'settings.ini') }
    $report=Join-Path $caseRoot 'result.txt'
    $arguments=@('--play-city=hachiyo','--region-center=0','--time-of-day=14.5',
        '--perf-ui-soak','--perf-fixed-ui',"--perf-fixed-speed=$Speed",'--perf-require-ready-scene',
        '--perf-width=1920','--perf-height=1080',"--perf-warmup=$WarmupFrames","--perf-seconds=$($plan.seconds)",
        ('--perf-profile="'+$profile+'"'),('--perf-capture="'+$report+'"'))
    if (-not $LegacyBaseline -or $view -ne 'none') { $arguments+="--perf-info-view=$view" }
    if ($case.StartsWith('paused')) { $arguments+='--perf-paused' }
    if ($case.EndsWith('pan')) { $arguments+='--perf-wide-pan' }
    else { $arguments+='--perf-still-camera' }
    if ($case.EndsWith('zoom')) { $arguments+='--perf-zoom-sweep' }
    if (-not $Uncapped) { $arguments+='--perf-cap-60' }
    if ($kind -eq 'images') { $arguments+='--perf-scene-capture' }
    foreach ($entry in @(@('x',$CameraX),@('z',$CameraZ),@('height',$CameraHeight),
        @('pitch',$CameraPitch),@('yaw',$CameraYaw))) {
        $arguments+='--perf-camera-'+$entry[0]+'='+$entry[1].ToString($culture)
    }
    $arguments+='--perf-pan-speed='+$PanSpeed.ToString($culture)
    $run=[ordered]@{kind=$kind; case=$case; view=$view; arguments=$arguments; status='starting'; pid=$null}
    $manifest.runs+=@($run); Save-Manifest
    $process=$null; $savedProfile=$env:LOCALAPPDATA
    try {
        try {
            $env:LOCALAPPDATA=$profile
            $process=Start-Process -FilePath $Executable -ArgumentList $arguments -WorkingDirectory $repo `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseRoot/stdout.log" -RedirectStandardError "$caseRoot/stderr.log"
        } finally { $env:LOCALAPPDATA=$savedProfile }
        $processHandle=$process.Handle
        $run.pid=$process.Id; $run.status='running'; Save-Manifest
        $timer=[Diagnostics.Stopwatch]::StartNew()
        while (-not $process.WaitForExit(10000)) {
            Write-Output "Info view $kind/$case/$view running (PID $($process.Id), $([int]$timer.Elapsed.TotalSeconds)s)."
            if ($timer.Elapsed.TotalSeconds -gt $plan.seconds+300) { throw "Information view $case/$view timed out" }
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Information view $case/$view exited $($process.ExitCode); see $caseRoot/stderr.log" }
        $values=@{}
        foreach ($line in Get-Content -LiteralPath $report) {
            if ($line -match '^([^=]+)=(.*)$') { $values[$matches[1]]=$matches[2] }
        }
        if ($values.fixture_name -ne 'Hachiyo 80M' -or $values.web_ui_enabled -ne '1' -or
            (Number $values.fixture_initial_residents 'initial residents') -ne 80000000 -or
            (Number $values.fixture_buildings 'fixture buildings') -lt 19000) { throw 'Wrong/incomplete city or Web UI disabled' }
        if ($values.perf_require_ready_scene -ne '1' -or (Number $values.perf_ready_scene_frame 'ready scene') -le 0) {
            throw 'Complete scene readiness not reached'
        }
        $frames=@(Import-Csv -LiteralPath "$report.frames.csv")
        if ($frames.Count -eq 0 -or $frames.Count -ne (Number $values.frames 'frames')) { throw 'Missing/incomplete frame CSV' }
        $expectedSpeed=if ($case.StartsWith('paused')) { 0 } else { $Speed }
        $duration=0.0
        foreach ($frame in $frames) {
            foreach ($property in $frame.PSObject.Properties) {
                if ($property.Name -ne 'info_view') { $null=Number $property.Value $property.Name }
            }
            $ms=Number $frame.frame_ms 'frame_ms'; $duration+=$ms/1000
            if ($ms -le 0 -or (Number $frame.speed 'speed') -ne $expectedSpeed) { throw 'Unexpected frame duration or speed' }
        }
        if ($duration -lt $plan.seconds-.1) { throw 'Measured duration incomplete' }
        if ($expectedSpeed -eq 0 -and (Number $values.simulation_ticks 'simulation ticks') -ne 0) { throw 'Paused simulation advanced' }
        if ($case.EndsWith('zoom')) {
            $heights=$frames | ForEach-Object { Number $_.camera_world_height 'camera height' } | Measure-Object -Minimum -Maximum
            if ($heights.Maximum-$heights.Minimum -lt 1) { throw 'Zoom camera did not move' }
        }
        if (-not $LegacyBaseline) {
            if ($values.info_view_requested -ne $view -or $values.info_view_validated -ne '1') { throw 'Requested information view was not verified active' }
            $requiredViews=if ($view -eq 'cycle') { @('none','economy','land-value','power') } else { @($view) }
            $viewFrames=0.0
            foreach ($expected in $requiredViews) {
                $count=Number $values[('info_view_frames_'+$expected.Replace('-','_'))] 'view frames'
                if ($count -le 0) { throw "No measured $expected information view frames" }
                $viewFrames+=$count
            }
            if ($viewFrames -ne $frames.Count) { throw 'Information view frame accounting mismatch' }
            if ($view -eq 'cycle' -and (Number $values.info_view_transitions 'view transitions') -lt 4) { throw 'Open/switch/close cycle incomplete' }
            if ($frames[0].PSObject.Properties.Name -contains 'info_view') {
                foreach ($group in @($frames | Group-Object info_view)) {
                    if ($group.Name -notin $requiredViews) { throw "Unexpected frame view: $($group.Name)" }
                    if ($kind -eq 'timing') { $phaseSummaries+=Frame-Summary @($group.Group) $case $view $group.Name }
                }
            }
            $run.view_validation='native measured-state telemetry'
        } else { $run.view_validation='legacy command only; separate screenshots require visual review' }
        if ($kind -eq 'images') {
            $capture="$report.scene.bmp"
            if (-not (Test-Path -LiteralPath $capture -PathType Leaf)) { throw 'Separate validation screenshot missing' }
            $stream=[IO.File]::OpenRead($capture)
            try { if ($stream.ReadByte() -ne 66 -or $stream.ReadByte() -ne 77 -or $stream.Length -lt 100000) { throw 'Invalid BMP capture' } }
            finally { $stream.Dispose() }
            $run.capture=$capture; $run.capture_sha256=(Get-FileHash -LiteralPath $capture -Algorithm SHA256).Hash
        } else {
            $item=Frame-Summary $frames $case $view 'all'
            foreach ($key in @('fps','cpu_ms','gpu_ms','simulation_completion_ratio')) {
                if ($values.ContainsKey($key)) { $item | Add-Member -NotePropertyName $key -NotePropertyValue (Number $values[$key] $key) }
            }
            foreach ($key in @($values.Keys | Where-Object { $_ -match '^(information_region_|info_overlay_|overlay_)' } | Sort-Object)) {
                $item | Add-Member -NotePropertyName $key -NotePropertyValue $values[$key]
            }
            $summaries+=$item
            $summaries | Export-Csv -LiteralPath (Join-Path $destination 'comparison.csv') -NoTypeInformation -Encoding utf8
            if ($phaseSummaries.Count) { $phaseSummaries | Export-Csv -LiteralPath (Join-Path $destination 'view-phases.csv') -NoTypeInformation -Encoding utf8 }
        }
        # Retain all new overlay/cache/CPU/GPU counters without guessing their
        # names or silently losing fields added to the native diagnostic.
        $values | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $caseRoot 'metrics.json') -Encoding utf8
        $run.status='validated'; Save-Manifest
        Write-Output "Info view $kind/$case/$view complete: $report"
    } catch {
        $run.status='failed'; $run.error=$_.Exception.Message; Save-Manifest; throw
    } finally {
        if ($null -ne $process) {
            if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit(10000) | Out-Null }
            $process.Dispose()
        }
    }
}
if ($LegacyBaseline) { Write-Output 'Legacy view state needs visual confirmation from the separate images runs; no native view assertion was available.' }
