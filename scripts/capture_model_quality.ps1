param([string]$OutputDirectory = 'build/model-quality-p2', [string[]]$Kinds = @('industrial','civic','utility','station','project','fallback'), [int[]]$Hours = @(12,18,0), [int[]]$Indices = @(), [switch]$Resume, [switch]$Close, [switch]$Cinematic)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
# road-vehicle: 0..2 motion samples; 3/4 are identical geometry with black/white paint.
# vehicle-style: 0..6 traffic plus 7, the police-facility mini patrol car.
$counts = @{ tree=4; pedestrian=6; 'industrial-live'=2; 'road-vehicle'=5; 'train-car'=3; streetscape=3; growable=61; business=8; 'business-street'=8; 'commercial-anchor'=3; 'commercial-anchor-street'=3; house=8; 'house-street'=8; 'japan-baseline-street'=1; 'industrial-street'=7; 'apartment-street'=8; apartment=8; industrial=7; civic=4; utility=7; station=5; project=12; fallback=23 }
$counts['vehicle-style'] = 8
foreach ($kind in $Kinds) {
    if (!$counts.ContainsKey($kind)) { throw "Unknown kind: $kind" }
    for ($index=0; $index -lt $counts[$kind]; $index++) {
        if ($Indices.Count -gt 0 -and $index -notin $Indices) { continue }
        foreach ($hour in $Hours) {
            foreach ($rear in @($false,$true)) {
                $view = if ($rear) { 'rear' } else { 'front' }
                $directory = Join-Path $repo "$OutputDirectory/$kind-$index-$hour-$view"
                $capture = if ($kind -eq 'fallback') { '--fallback-building-capture' } else { '--asset-utility-capture' }
                $manifest = if ($kind -eq 'fallback') { 'fallback_building_capture.txt' } else { 'asset_utility_capture.txt' }
                if ($Resume -and (Test-Path -LiteralPath (Join-Path $directory $manifest))) { continue }
                $arguments = @("$capture=`"$directory`"", "--quality-kind=$kind", "--quality-index=$index", "--time-of-day=$hour")
                # A flat terrain keeps the dedicated rough-concrete actor pad
                # coplanar and removes the unrelated rolling meadow from this
                # material/lighting validation rig. Other catalogue families
                # retain their established environmental context.
                if ($kind -eq 'road-vehicle' -or $kind -eq 'pedestrian' -or $kind -eq 'vehicle-style') { $arguments += '--flat-terrain' }
                if ($rear) { $arguments += '--quality-rear' }
                if ($Close) { $arguments += '--quality-close' }
                if ($Cinematic) { $arguments += '--cinematic' }
                $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -Wait
                if ($process.ExitCode -ne 0) { throw "Capture failed: $kind $index $hour $view ($($process.ExitCode))" }
                Write-Output "$kind $index $hour $view OK"
            }
        }
    }
}
