param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9_-]+$')][string]$Cut,
    [Parameter(Mandatory=$true)][string]$Json,
    [switch]$Overwrite,
    [Nullable[uint32]]$StartFrame,
    [ValidateSet('off', 'fast')][string]$Preview
)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Build the executable first: $exe" }
$jsonPath = (Resolve-Path -LiteralPath $Json).Path
$profile = Join-Path $root "out/mv/profiles/$Cut"
New-Item -ItemType Directory -Force -Path $profile | Out-Null
$watcherPath = Join-Path $root 'scripts/watch_error_dialogs.ps1'
$watcher = Start-Process powershell.exe -WindowStyle Hidden -PassThru -ArgumentList @('-NoProfile', '-File', ('"' + $watcherPath + '"'))
$logPath = Join-Path $profile 'Metroplex/logs/metroplex.log'
$logOffset = if (Test-Path -LiteralPath $logPath) { (Get-Item -LiteralPath $logPath).Length } else { 0 }
$previousLocal = $env:LOCALAPPDATA
Push-Location $root
try {
    $env:LOCALAPPDATA = $profile
    $launchArgs = @('--play-city=hachiyo', ('--mv-path="' + $jsonPath + '"'), ('--perf-profile="' + $profile + '"'))
    if ($Preview) { $launchArgs += "--mv-preview=$Preview" }
    if ($Overwrite) { $launchArgs += '--mv-overwrite' }
    if ($null -ne $StartFrame) { $launchArgs += "--mv-start-frame=$StartFrame" }
    $process = Start-Process -FilePath $exe -ArgumentList $launchArgs -WorkingDirectory $root -PassThru
    do {
        if (Test-Path -LiteralPath $logPath) {
            $stream = [IO.File]::Open($logPath, 'Open', 'Read', 'ReadWrite')
            try {
                if ($stream.Length -lt $logOffset) { $logOffset = 0 }
                $null = $stream.Seek($logOffset, 'Begin')
                $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
                try { $lines = $reader.ReadToEnd(); $logOffset = $stream.Position }
                finally { $reader.Dispose() }
                if ($lines) { Write-Host -NoNewline $lines }
            } finally { $stream.Dispose() }
        }
        $watcher.Refresh()
        if ($watcher.HasExited -and $watcher.ExitCode -ne 0) {
            if (!$process.HasExited) { Stop-Process -Id $process.Id }
            throw "Error dialog watcher exited with code $($watcher.ExitCode); see out/error-dialogs.log"
        }
        $process.Refresh()
        if (!$process.HasExited) { Start-Sleep -Milliseconds 500 }
    } while (!$process.HasExited)
    $result = $process.ExitCode
    $watcher.Refresh()
    if ($watcher.HasExited -and $watcher.ExitCode -ne 0) { throw "Error dialog watcher exited with code $($watcher.ExitCode); see out/error-dialogs.log" }
    if ($result -ne 0) { throw "Metroplex exited with code $result" }
} finally {
    $env:LOCALAPPDATA = $previousLocal
    Pop-Location
    $watcher.Refresh()
    if (!$watcher.HasExited) { Stop-Process -Id $watcher.Id }
}
