param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('hachiyo','shinkyo')][string]$City='hachiyo',
    [ValidateSet('tiled','legacy')][string[]]$Modes=@('tiled','legacy'),
    [ValidateRange(30,3600)][int]$Seconds=60,
    [ValidateSet(1,2,10,100)][int]$Speed=10,
    [double]$CameraX=3634.5, [double]$CameraZ=2739.1,
    [ValidateRange(20,10000)][double]$CameraHeight=488.3,
    [double]$CameraPitch=1.225, [double]$CameraYaw=0.35,
    [string]$SettingsPath,
    [switch]$Uncapped,
    [switch]$SceneCapture
)
# Controlled construction permits isolate lifecycle/rendering from demand balance.
# Each case creates a disposable profile; no existing save or settings are modified.
$ErrorActionPreference='Stop'
$culture=[Globalization.CultureInfo]::InvariantCulture
$repo=Split-Path $PSScriptRoot -Parent
$destination=[IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
$exe=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing web-ui-release executable: $exe" }
if (@($Modes | Select-Object -Unique).Count -ne $Modes.Count -or $Modes.Count -eq 0) {
    throw 'Modes must be nonempty and contain no duplicates'
}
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
Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/shaders') -Filter '*.cso' |
    Sort-Object Name | ForEach-Object {
        $shaderHashes[$_.Name]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
    }
$manifest=[ordered]@{
    created=(Get-Date).ToString('o'); executable=$exe
    executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    shader_sha256=$shaderHashes; settings_source=$SettingsPath; settings_sha256=$settingsHash
    settings_default=($null -eq $settingsHash); city=$City; seconds=$Seconds; speed=$Speed
    modes=$Modes; forced_permits=$true; camera_x=$CameraX; camera_z=$CameraZ
    camera_height=$CameraHeight; camera_pitch=$CameraPitch; camera_yaw=$CameraYaw
    cap60=(-not $Uncapped); scene_capture=[bool]$SceneCapture; runs=@()
}
function Save-Manifest {
    $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath `
        (Join-Path $destination 'measurement-manifest.json') -Encoding utf8
}
function Read-Number([string]$Value,[string]$Label) {
    $number=0.0
    if (-not [double]::TryParse($Value,[Globalization.NumberStyles]::Float,$culture,[ref]$number) -or
        [double]::IsNaN($number) -or [double]::IsInfinity($number)) { throw "Invalid $Label : $Value" }
    return $number
}
$summary=@()
foreach ($mode in $Modes) {
    $caseRoot=Join-Path $destination $mode
    $profile=Join-Path $caseRoot 'profile'
    $profileSettings=Join-Path $profile 'Metroplex'
    New-Item -ItemType Directory -Path $profileSettings -Force | Out-Null
    if ($settingsHash) { Copy-Item -LiteralPath $settingsSnapshot -Destination (Join-Path $profileSettings 'settings.ini') }
    $report=Join-Path $caseRoot 'result.txt'
    $arguments=@("--play-city=$City",'--region-center=0','--time-of-day=14.5',
        '--perf-ui-soak','--perf-fixed-ui','--perf-still-camera',"--perf-fixed-speed=$Speed",
        '--perf-building-lifecycle-test','--perf-require-ready-scene','--perf-warmup=120',
        '--perf-width=1920','--perf-height=1080',"--perf-seconds=$Seconds",
        ('--perf-profile="'+$profile+'"'),('--perf-capture="'+$report+'"'))
    foreach ($entry in @(@('x',$CameraX),@('z',$CameraZ),@('height',$CameraHeight),
                        @('pitch',$CameraPitch),@('yaw',$CameraYaw))) {
        $arguments+='--perf-camera-'+$entry[0]+'='+$entry[1].ToString($culture)
    }
    if ($mode -eq 'legacy') { $arguments+='--perf-legacy-building-updates' }
    if (-not $Uncapped) { $arguments+='--perf-cap-60' }
    if ($SceneCapture) { $arguments+='--perf-scene-capture' }
    $run=[ordered]@{mode=$mode; arguments=$arguments; profile=$profile; status='starting'; pid=$null}
    $manifest.runs+=@($run)
    Save-Manifest
    $savedProfile=$env:LOCALAPPDATA
    $process=$null
    try {
        try {
            $env:LOCALAPPDATA=$profile
            $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseRoot/stdout.log" `
                -RedirectStandardError "$caseRoot/stderr.log"
        } finally { $env:LOCALAPPDATA=$savedProfile }
        $processHandle=$process.Handle
        $run.pid=$process.Id
        $run.status='running'
        Save-Manifest
        $timer=[Diagnostics.Stopwatch]::StartNew()
        while (-not $process.WaitForExit(10000)) {
            Write-Output "Building lifecycle $mode running (PID $($process.Id), $([int]$timer.Elapsed.TotalSeconds)s)."
            if ($timer.Elapsed.TotalSeconds -gt ($Seconds+240)) { throw "Building lifecycle $mode timed out" }
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Building lifecycle $mode exited $($process.ExitCode); see $caseRoot/stderr.log" }
        foreach ($path in @($report,"$report.frames.csv","$report.building-lifecycle.csv")) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing report: $path" }
        }
        $values=@{}
        foreach ($line in Get-Content -LiteralPath $report) {
            if ($line -match '^([^=]+)=(.*)$') { $values[$matches[1]]=$matches[2] }
        }
        $expected=@{
            building_lifecycle_requested=1; building_lifecycle_forced_permits=1
            building_lifecycle_completed=1; building_lifecycle_waves=3
            building_lifecycle_starts=6; building_lifecycle_progressed=6; building_lifecycle_completions=6
            legacy_building_updates=[int]($mode -eq 'legacy'); perf_require_ready_scene=1; web_ui_enabled=1
        }
        foreach ($key in $expected.Keys) {
            if (-not $values.ContainsKey($key) -or (Read-Number $values[$key] $key) -ne $expected[$key]) {
                throw "Unexpected $key=$($values[$key]); expected $($expected[$key])"
            }
        }
        if ((Read-Number $values.perf_ready_scene_frame 'ready scene') -le 0) { throw 'Scene readiness was not reached' }
        $events=@(Import-Csv -LiteralPath "$report.building-lifecycle.csv")
        $ids=@()
        for ($index=0; $index -lt 6; ++$index) {
            $id=$values["building_lifecycle_id_$index"]
            $parcel=$values["building_lifecycle_parcel_$index"]
            if ((Read-Number $id 'building id') -le 0 -or (Read-Number $parcel 'parcel id') -le 0) { throw 'Invalid lifecycle identity' }
            $ids+=$id
            $rows=@($events | Where-Object { $_.building_id -eq $id })
            if ($rows.Count -lt 3 -or $rows[0].event -ne 'start' -or $rows[-1].event -ne 'complete' -or
                @($rows | Where-Object event -eq 'start').Count -ne 1 -or
                @($rows | Where-Object event -eq 'complete').Count -ne 1 -or
                @($rows | Where-Object event -eq 'progress').Count -lt 1) { throw "Incomplete lifecycle for building $id" }
            $lastSeconds=-1.0; $lastTick=-1.0; $lastProgress=-1.0
            foreach ($row in $rows) {
                $secondsValue=Read-Number $row.seconds 'event seconds'
                $tickValue=Read-Number $row.tick 'event tick'
                $progressValue=Read-Number $row.progress_step 'progress step'
                if ($row.parcel_id -ne $parcel -or [int]$row.wave -ne [int][Math]::Floor($index/2) -or
                    $secondsValue -lt $lastSeconds -or $tickValue -lt $lastTick -or $progressValue -lt $lastProgress -or
                    $progressValue -gt 15) { throw "Inconsistent lifecycle for building $id" }
                $lastSeconds=$secondsValue; $lastTick=$tickValue; $lastProgress=$progressValue
            }
        }
        if (@($ids | Select-Object -Unique).Count -ne 6 -or
            @($events | Where-Object { $_.building_id -notin $ids -or $_.event -notin @('start','progress','complete') }).Count) {
            throw 'Unexpected or duplicate lifecycle identities/events'
        }
        $frames=@(Import-Csv -LiteralPath "$report.frames.csv")
        if ($frames.Count -eq 0) { throw 'No measured frames' }
        $durationMs=0.0; $maxFrameMs=0.0; $over50=0; $over100=0
        foreach ($frame in $frames) {
            $ms=Read-Number $frame.frame_ms 'frame_ms'
            if ($ms -le 0 -or (Read-Number $frame.speed 'speed') -ne $Speed) { throw 'Invalid frame duration or simulation speed' }
            $durationMs+=$ms
            $maxFrameMs=[Math]::Max($maxFrameMs,$ms)
            if ($ms -gt 50) { ++$over50 }
            if ($ms -gt 100) { ++$over100 }
        }
        if ($durationMs/1000 -lt $Seconds-0.1) { throw 'Measured duration is incomplete' }
        $item=[ordered]@{mode=$mode; frames=$frames.Count; measured_seconds=$durationMs/1000
            frame_max_ms=$maxFrameMs; frames_over_50ms=$over50; frames_over_100ms=$over100}
        foreach ($key in @('fps','frame_time_p95_ms','frame_time_p99_ms','simulation_completion_ratio',
            'building_lifecycle_frame_max_ms','building_lifecycle_projection_max_ms','building_lifecycle_rebuild_max_ms',
            'building_lifecycle_started_seconds','building_lifecycle_completed_seconds')) {
            $item[$key]=Read-Number $values[$key] $key
        }
        if ($item.building_lifecycle_started_seconds -lt 2 -or
            $item.building_lifecycle_completed_seconds -le $item.building_lifecycle_started_seconds) { throw 'Invalid lifecycle timing' }
        $summary+=[pscustomobject]$item
        $summary | Export-Csv -LiteralPath (Join-Path $destination 'comparison.csv') -NoTypeInformation -Encoding utf8
        $run.status='validated'
        Save-Manifest
        Write-Output "Building lifecycle $mode validated: $report"
        [pscustomobject]$item | Format-List | Out-String | Write-Output
    } catch {
        $run.status='failed'
        $run.error=$_.Exception.Message
        Save-Manifest
        throw
    } finally {
        # Never terminate another Metroplex instance, even on timeout or cancellation.
        if ($null -ne $process) {
            if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit(10000) | Out-Null }
            $process.Dispose()
        }
    }
}
