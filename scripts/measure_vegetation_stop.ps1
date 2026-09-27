param(
    [string]$OutputRoot = 'out/vegetation-stop',
    [UInt64]$Seed = 5933006331412893383,
    [switch]$Capture,
    [ValidateRange(15,300)][int]$Seconds = 35,
    [ValidateRange(120,1200)][int]$TimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($OutputRoot)) {
    $OutputRoot
} else { Join-Path $repo $OutputRoot }))
if (Test-Path -LiteralPath $output) { throw 'Use a fresh output directory.' }
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Missing web-ui-release executable: $exe" }
$null = New-Item -ItemType Directory -Path $output
$profile = Join-Path $output 'profile'
$report = Join-Path $output 'result.txt'
$arguments = @('--perf-ui-soak','--perf-fixed-ui','--perf-paused','--perf-cap-60',
    '--perf-vegetation-stop-probe','--perf-width=1920','--perf-height=1080',
    '--perf-warmup=240',"--perf-seconds=$Seconds",'--time-of-day=8.5',
    '--terrain=expansive-river-terrace',"--seed=$Seed",
    '--perf-camera-x=1264.3','--perf-camera-z=1129.0',
    '--perf-camera-target-height=3','--perf-camera-height=516.4',
    '--perf-camera-pitch=0.935','--perf-camera-yaw=1.863','--perf-camera-fov=0.733',
    ('--perf-profile="' + $profile + '"'),('--perf-capture="' + $report + '"'))
if ($Capture) { $arguments += '--perf-vegetation-stop-capture' }
$metadata = [ordered]@{
    created = (Get-Date).ToString('o'); seed = $Seed; capture = [bool]$Capture
    executable_sha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    arguments = $arguments
}
$metadata | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'manifest.json')
$oldLocal = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
        -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $output 'stdout.log') `
        -RedirectStandardError (Join-Path $output 'stderr.log')
} finally { $env:LOCALAPPDATA = $oldLocal }
$null = $process.Handle
$timer = [Diagnostics.Stopwatch]::StartNew()
while (!$process.WaitForExit(500)) {
    if ($timer.Elapsed.TotalSeconds -ge $TimeoutSeconds) {
        $process.Kill(); $process.WaitForExit()
        throw 'Vegetation stop probe timed out.'
    }
}
if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $report -PathType Leaf)) {
    throw "Vegetation stop probe failed (exit $($process.ExitCode)); see $output"
}
$samples = Join-Path $output 'result.txt.vegetation-stop.csv'
if (!(Test-Path -LiteralPath $samples -PathType Leaf)) { throw "Missing vegetation telemetry: $samples" }
if ($Capture) {
    for ($i = 0; $i -lt 6; $i++) {
        $image = "$report.vegetation-stop-$($i.ToString('000')).bmp"
        if (!(Test-Path -LiteralPath $image -PathType Leaf)) { throw "Missing capture: $image" }
    }
}
& python3 (Join-Path $PSScriptRoot 'analyze_vegetation_stop.py') $output
if ($LASTEXITCODE -ne 0) { throw "Vegetation stop acceptance failed; see $output" }
Write-Output "Vegetation stop probe complete: $report"
