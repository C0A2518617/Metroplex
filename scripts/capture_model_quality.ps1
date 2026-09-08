param([string]$OutputDirectory = 'build/model-quality-p2', [string[]]$Kinds = @('industrial','civic','utility','station','project','fallback'), [int[]]$Hours = @(12,18,0), [int[]]$Indices = @(), [switch]$Resume)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
$counts = @{ streetscape=3; business=6; 'industrial-street'=7; 'apartment-street'=8; apartment=8; industrial=7; civic=4; utility=7; station=5; project=11; fallback=23 }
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
                if ($rear) { $arguments += '--quality-rear' }
                $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -Wait
                if ($process.ExitCode -ne 0) { throw "Capture failed: $kind $index $hour $view ($($process.ExitCode))" }
                Write-Output "$kind $index $hour $view OK"
            }
        }
    }
}
