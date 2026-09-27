param(
    [ValidateSet('tokyo', 'new_york')][string]$Map = 'tokyo',
    [ValidateSet('street', 'hero', 'second', 'wide')][string]$View = 'street',
    [ValidateSet('Play', 'Capture')][string]$Mode = 'Play',
    [switch]$Zoom,
    [int]$CaptureFrame = 12,
    [string]$OutputRoot = 'out/pv-city',
    [double]$Hour = 19.0,
    [Nullable[double]]$CameraX = $null,
    [Nullable[double]]$CameraZ = $null,
    [Nullable[double]]$Height = $null,
    [Nullable[double]]$Yaw = $null,
    [Nullable[double]]$Pitch = $null,
    [Nullable[double]]$TargetHeight = $null
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Build web-ui-release first: $exe" }
$launchArgs = @("--pv-map=$Map", "--pv-view=$View", "--time-of-day=$Hour")
if ($Zoom) { $launchArgs += '--pv-zoom' }
if ($null -ne $CameraX) { $launchArgs += "--capture-x=$CameraX" }
if ($null -ne $CameraZ) { $launchArgs += "--capture-z=$CameraZ" }
if ($null -ne $Height) { $launchArgs += "--capture-height=$Height" }
if ($null -ne $Yaw) { $launchArgs += "--capture-yaw=$Yaw" }
if ($null -ne $Pitch) { $launchArgs += "--capture-pitch=$Pitch" }
if ($null -ne $TargetHeight) { $launchArgs += "--capture-target-height=$TargetHeight" }
$profile = Join-Path $repo 'out/pv-city-profile'
New-Item -ItemType Directory -Force -Path $profile | Out-Null
$previousLocal = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profile
    if ($Mode -eq 'Play') {
        $process = Start-Process -FilePath $exe -ArgumentList $launchArgs -WorkingDirectory $repo -PassThru
        Write-Host "PV map running: $Map/$View (PID $($process.Id))"
        return
    }
    $output = [System.IO.Path]::GetFullPath($(if ([System.IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot } else { Join-Path $repo $OutputRoot }))
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    $capture = Join-Path $output "$($Map)_$($View).bmp"
    if (Test-Path -LiteralPath $capture) { throw "Capture already exists: $capture" }
    $launchArgs += "--pv-capture=`"$capture`""
    $launchArgs += "--pv-capture-frame=$CaptureFrame"
    $process = Start-Process -FilePath $exe -ArgumentList $launchArgs -WorkingDirectory $repo -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(180000)) {
        $process.Kill()
        throw "PV capture timed out: $Map/$View"
    }
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $capture)) {
        throw "PV capture failed: $Map/$View (exit $($process.ExitCode))"
    }
    Write-Host $capture
} finally {
    $env:LOCALAPPDATA = $previousLocal
}
