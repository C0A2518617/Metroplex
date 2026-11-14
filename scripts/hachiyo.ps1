param(
    [ValidateSet('Play','Capture')][string]$Mode='Play',
    [switch]$SkipBuild,
    [switch]$Build,
    [ValidateSet('Downtown','Region','Nishihara','Higashihama','Kitamori','Minato','Haruno','Aoba','Shiramine')]
    [string]$View='Downtown',
    [string]$OutputDirectory='out/hachiyo',
    [string[]]$CameraArguments=@()
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$executable=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
# Interactive launch reuses the release already built. Compilation belongs to
# build.bat / -Build, not every double-click of the player's city shortcut.
if (-not $SkipBuild -and ($Build -or $Mode -eq 'Capture' -or -not (Test-Path -LiteralPath $executable))) {
    & "$repo/build.bat" build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed' }
    if ($Mode -eq 'Play') {
        $runtime = Split-Path -Parent $executable
        $builtAt = (Get-Item -LiteralPath $executable).LastWriteTimeUtc
        $staleWorld = @('hachiyo-buildings.mpx','hachiyo-overview-bounds.mpx','hachiyo-initial-details.mpx' |
            Where-Object {
                $asset = Get-Item -LiteralPath (Join-Path $runtime "assets/worlds/$_") -ErrorAction SilentlyContinue
                -not $asset -or $asset.LastWriteTimeUtc -lt $builtAt
            })
        if ($staleWorld.Count) { & "$PSScriptRoot/bake_hachiyo_world.ps1" -Runtime $runtime }
    }
}
if (-not (Test-Path -LiteralPath $executable)) {
    throw 'No web-ui-release executable. Run build.bat build or launch with -Build.'
}
$output=[IO.Path]::GetFullPath((Join-Path $repo $OutputDirectory))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$arguments=@('--play-city=hachiyo','--time-of-day=14.5')
if ($View -eq 'Region') { $arguments+='--region-overview' }
else {
    $centers=@('Downtown','Nishihara','Higashihama','Kitamori','Minato','Haruno','Aoba','Shiramine')
    $arguments+='--region-center='+[array]::IndexOf($centers,$View)
}
if ($Mode -eq 'Capture') {
    # Dedicated test profile: do not write into the player's settings/save library.
    $arguments+=@("--perf-profile=`"$output/profile`"",'--play-city-capture-view=hero',
        "--play-city-capture=`"$output/hachiyo.bmp`"", "--play-city-save=`"$output/hachiyo.city`"")
    if ($CameraArguments.Count -eq 0 -and -not $PSBoundParameters.ContainsKey('View')) {
        $arguments+='--region-overview'
    }
    $arguments+=$CameraArguments
}
$previousProfile=$env:LOCALAPPDATA
try {
    if ($Mode -eq 'Capture') {
        $env:LOCALAPPDATA=Join-Path $output 'profile'
        New-Item -ItemType Directory -Force -Path $env:LOCALAPPDATA | Out-Null
    }
    # Play is the user's interactive game; only automated captures stay hidden.
    $windowStyle=if ($Mode -eq 'Play') { 'Normal' } else { 'Hidden' }
    $process=Start-Process -FilePath "$repo/build/web-ui-release/bin/metroplex.exe" `
        -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle $windowStyle -PassThru
} finally { $env:LOCALAPPDATA=$previousProfile }
if ($Mode -eq 'Play') { Write-Output "Hachiyo started (PID $($process.Id))."; exit 0 }
$started=Get-Date
while (-not $process.WaitForExit(10000)) {
    Write-Output "Hachiyo capture running (PID $($process.Id))."
    if (((Get-Date)-$started).TotalSeconds -gt 300) {
        $process.Kill()
        throw "Hachiyo capture timed out (owned PID $($process.Id))."
    }
}
if ($process.ExitCode -ne 0) { throw "Hachiyo capture failed: $($process.ExitCode)" }
Write-Output "Hachiyo capture complete: $output"
