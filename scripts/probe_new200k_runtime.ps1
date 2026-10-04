param(
    [ValidateRange(30,600)][int]$Seconds = 60,
    [string]$OutputRoot = 'out/visual_review/new200k-runtime',
    [switch]$CaptureScene
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$destination = [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
New-Item -ItemType Directory -Force -Path $destination | Out-Null
if (Get-ChildItem -LiteralPath $destination -Force | Select-Object -First 1) {
    throw 'Use an empty output directory to preserve earlier evidence.'
}
$profile = Join-Path $destination 'profile'
$profileData = Join-Path $profile 'Metroplex'
New-Item -ItemType Directory -Force -Path $profileData | Out-Null
@('version=2','graphics=1','width=1920','height=1080','vsync=false') |
    Set-Content -LiteralPath (Join-Path $profileData 'settings.ini') -Encoding ascii
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$result = Join-Path $destination 'result.txt'
# Deliberately exercise ordinary new200k startup and its Far-to-Near transition.
# Ready-scene/city-capture paths prewarm the scene and can hide this regression.
$arguments = @('--play-city=new200k','--perf-ui-soak','--perf-still-camera',
    '--perf-camera-height=30','--perf-fixed-speed=1','--perf-fixed-ui',
    '--perf-camera-x=714','--perf-camera-z=620','--perf-camera-yaw=1.588','--perf-camera-pitch=0.733',
    '--perf-width=1920','--perf-height=1080','--perf-warmup=120',
    ('--perf-seconds=' + $Seconds),('--perf-profile="' + $profile + '"'),
    ('--perf-capture="' + $result + '"'),'--time-of-day=8.166667')
if ($CaptureScene) { $arguments += @('--perf-scene-capture','--perf-scene-png') }
$metadata = [ordered]@{
    Arguments=$arguments; Started=(Get-Date).ToString('o')
    ExecutableSha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
}
$metadata | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $destination 'started.json')
$originalLocalAppData = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru
} finally { $env:LOCALAPPDATA = $originalLocalAppData }
$null = $process.Handle
$deadline = (Get-Date).AddSeconds($Seconds + 300)
while (!$process.WaitForExit(1000)) {
    if ((Get-Date) -gt $deadline) {
        $process.Kill()
        throw 'The isolated probe process exceeded its deadline.'
    }
}
if ($process.ExitCode -ne 0) { throw "Probe exit=$($process.ExitCode); inspect the isolated profile log." }
if (!(Test-Path -LiteralPath $result)) { throw 'Probe did not write metrics.' }
if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $metadata.ExecutableSha256) {
    throw 'Executable changed during the probe.'
}
$metrics = @{}
Get-Content -LiteralPath $result | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { $metrics[$Matches[1]] = $Matches[2] }
}
$failures = [Collections.Generic.List[string]]::new()
foreach ($key in @('road_lod_active','road_lod_requested')) {
    if ($metrics[$key] -ne '0') { $failures.Add("$key must be Near (0), got '$($metrics[$key])'") }
}
if ($metrics['road_lod_capacity_fallback'] -ne '0') { $failures.Add('Road LOD capacity fallback is active.') }
if ([int64]$metrics['road_activity_renderer_publications'] -lt 10) { $failures.Add('Too few actor renderer publications.') }
if ([int64]$metrics['road_activity_async_actor_completed'] -lt 10) { $failures.Add('Too few completed actor updates.') }
$telemetry = @(Import-Csv -LiteralPath ($result + '.telemetry.csv'))
$tail = @($telemetry | Select-Object -Last 3)
if ($tail.Count -lt 3) { $failures.Add('Not enough telemetry samples to establish continued actor updates.') }
else {
    if ([int64]$tail[-1].road_actor_publications -le [int64]$tail[0].road_actor_publications) {
        $failures.Add('Actor renderer publications did not advance over the final telemetry interval.')
    }
    if ([int64]$tail[-1].road_actor_tick -le [int64]$tail[0].road_actor_tick) {
        $failures.Add('Published actor simulation time did not advance over the final telemetry interval.')
    }
    if (@($tail | Where-Object { $_.road_lod_active -ne '0' }).Count) {
        $failures.Add('Road LOD failed to remain Near during the final telemetry interval.')
    }
}
if ($CaptureScene -and !(Test-Path -LiteralPath ($result + '.scene.png'))) {
    $failures.Add('PNG scene capture is missing.')
}
$metadata['Completed'] = (Get-Date).ToString('o')
$metadata['ExitCode'] = $process.ExitCode
$metadata['Metrics'] = $metrics
$metadata['FinalTelemetry'] = $tail
$metadata['Failures'] = @($failures)
$metadata | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $destination 'completed.json')
$metrics.GetEnumerator() | Where-Object { $_.Key -match '^road_lod_|^road_activity_(async_(completed|discarded|expired|actor_completed)|renderer_publications)' } |
    Sort-Object Name | Format-Table -AutoSize
if ($failures.Count) { throw ($failures -join "`n") }
