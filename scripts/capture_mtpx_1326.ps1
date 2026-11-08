param([string]$OutputDirectory = 'out/mtpx-1326-gameplay')

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
$output = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
$profile = Join-Path $output 'game-profile'
New-Item -ItemType Directory -Force -Path $profile | Out-Null
$counts = @(3, 6, 8, 10)
$photos = @($counts | ForEach-Object { Join-Path $output "mtpx-1326-$($_)car.png" })
$sequence = Join-Path $output 'sequence.txt'
[IO.File]::WriteAllLines($sequence, [string[]]($photos | ForEach-Object { "preset`t$_" }))

$arguments = @('--play-city=50000', '--flat-terrain', '--seed=50000', '--time-of-day=10.5',
    '--play-city-capture-view=rail', '--mtpx-capture-cars=all',
    ('--play-city-capture="' + $photos[0] + '"'),
    ('--play-city-capture-sequence="' + $sequence + '"'))
$previousProfile = $env:LOCALAPPDATA
$started = [DateTime]::UtcNow
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
        -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $output 'stdout.log') `
        -RedirectStandardError (Join-Path $output 'stderr.log')
} finally {
    $env:LOCALAPPDATA = $previousProfile
}
$null = $process.Handle
$log = Join-Path $profile 'Metroplex/logs/metroplex.log'
$deadline = $started.AddMinutes(5)
$verified = @{}
$utcLogTimestamp = [Globalization.DateTimeStyles]::AssumeUniversal -bor
    [Globalization.DateTimeStyles]::AdjustToUniversal
try {
    while ($verified.Count -lt $counts.Count -and [DateTime]::UtcNow -lt $deadline) {
        if (Test-Path -LiteralPath $log) {
            for ($i = 0; $i -lt $counts.Count; $i++) {
                $count = $counts[$i]
                if ($verified.ContainsKey($count)) { continue }
                $photo = Get-Item -LiteralPath $photos[$i] -ErrorAction SilentlyContinue
                if (!$photo -or $photo.LastWriteTimeUtc -lt $started) { continue }
                $completed = Select-String -LiteralPath $log -SimpleMatch "Playable city captured $($photos[$i]) (" |
                    Select-Object -Last 1
                $running = Select-String -LiteralPath $log -SimpleMatch "MTPX 1326 capture: cars=$count speed_kmh=" |
                    Select-Object -Last 1
                if ($completed -and $running) {
                    $timestamp = [DateTime]::ParseExact($completed.Line.Substring(1, 27),
                        'yyyy-MM-dd HH:mm:ss.fffffff', [Globalization.CultureInfo]::InvariantCulture,
                        $utcLogTimestamp)
                    if ($timestamp -ge $started) { $verified[$count] = $running.Line }
                }
            }
        }
        if ($process.HasExited) { break }
        if ($verified.Count -lt $counts.Count) { Start-Sleep -Milliseconds 500 }
    }
    if ($verified.Count -ne $counts.Count) {
        throw "The game did not finish all four running captures. See $log."
    }
    if (!$process.WaitForExit(8000)) {
        Write-Warning 'All four images were verified. Closing the isolated capture process after its exit grace period.'
    } elseif ($process.ExitCode -ne 0) {
        throw "MTPX capture failed. See $log."
    }
} finally {
    if (!$process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
}

for ($i = 0; $i -lt $counts.Count; $i++) {
    $count = $counts[$i]
    $verified[$count] | Set-Content -LiteralPath (Join-Path $output "mtpx-1326-$($count)car-running.txt") -Encoding utf8
    Write-Output $verified[$count]
    Write-Output $photos[$i]
}
