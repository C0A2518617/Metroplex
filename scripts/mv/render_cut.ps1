# Mountain comparison: fixed low camera facing Hachiyo's western ridges.
# powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut mountain-day -Json scripts/mv/mountain.json
# powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut mountain-night -Json scripts/mv/mountain-night.json
# Each JSON writes one still (frame_step=30); add -Overwrite for a retake.
param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9_-]+$')][string]$Cut,
    [Parameter(Mandatory=$true)][string]$Json,
    [ValidateSet('hachiyo', 'blank', 'empty', 'keyart')][string]$World = 'hachiyo',
    [switch]$Overwrite,
    [Nullable[uint32]]$StartFrame,
    [ValidateSet('off', 'fast')][string]$Preview,
    [string[]]$ExtraArgs = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Build the executable first: $exe" }
$jsonPath = (Resolve-Path -LiteralPath $Json).Path
$cutConfig = Get-Content -LiteralPath $jsonPath -Raw -Encoding UTF8 | ConvertFrom-Json
# A shot collection uses the existing single-cut renderer for each camera, so
# every cut receives its own settle frames and isolated profile/output folder.
if ($null -ne $cutConfig.shots) {
    if (@($cutConfig.shots).Count -lt 1) { throw 'shots must not be empty' }
    $configDir = Join-Path $root "out/mv/configs/$Cut"
    New-Item -ItemType Directory -Force -Path $configDir | Out-Null
    $jobs = @()
    $names = @{}
    foreach ($shot in $cutConfig.shots) {
        $name = [string]$shot.name
        if ($name -cnotmatch '^[A-Za-z0-9_-]+$' -or $names.ContainsKey($name)) {
            throw 'Each shot needs a unique alphanumeric name (hyphen/underscore allowed)'
        }
        if (@($shot.keys).Count -lt 2) { throw "Shot $name needs at least two camera keys" }
        $names[$name] = $true
        $config = [ordered]@{}
        foreach ($property in $cutConfig.PSObject.Properties) {
            if ($property.Name -notin @('shots', 'output_dir')) { $config[$property.Name] = $property.Value }
        }
        foreach ($property in $shot.PSObject.Properties) {
            if ($property.Name -notin @('name', 'shots', 'output_dir')) { $config[$property.Name] = $property.Value }
        }
        $config['output_dir'] = "$($cutConfig.output_dir)/$name"
        $configPath = Join-Path $configDir "$name.json"
        $config | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $configPath -Encoding UTF8
        $jobs += @{ Cut = "$Cut-$name"; Json = $configPath; World = $World }
    }
    foreach ($job in $jobs) {
        if ($Overwrite) { $job['Overwrite'] = $true }
        if ($null -ne $StartFrame) { $job['StartFrame'] = $StartFrame }
        if ($Preview) { $job['Preview'] = $Preview }
        & $PSCommandPath @job
    }
    return
}
if ($null -ne $cutConfig.world) {
    if ($cutConfig.world -cnotin @('hachiyo', 'blank', 'empty', 'keyart')) { throw 'world must be hachiyo, blank, empty or keyart' }
    $World = $cutConfig.world
}
$profile = Join-Path $root "out/mv/profiles/$Cut"
New-Item -ItemType Directory -Force -Path $profile | Out-Null
# Optional root "look" block (grading / tilt-shift) goes into the isolated profile.
if ($null -ne $cutConfig.look) {
    & python3 (Join-Path $root 'scripts/capture_look.py') $jsonPath --profile $profile
    if ($LASTEXITCODE -ne 0) { throw 'capture_look.py rejected the look block' }
}
$watcherPath = Join-Path $root 'scripts/watch_error_dialogs.ps1'
$watcher = Start-Process powershell.exe -WindowStyle Hidden -PassThru -ArgumentList @('-NoProfile', '-File', ('"' + $watcherPath + '"'))
$logPath = Join-Path $profile 'Metroplex/logs/metroplex.log'
$logOffset = if (Test-Path -LiteralPath $logPath) { (Get-Item -LiteralPath $logPath).Length } else { 0 }
$previousLocal = $env:LOCALAPPDATA
Push-Location $root
try {
    $env:LOCALAPPDATA = $profile
    $launchArgs = @(if ($World -eq 'blank') { '--play-city=1000'; '--terrain=natural'; '--seed=1000'; '--perf-ui-soak' } else { '--play-city=hachiyo' })
    if ($World -in @('empty', 'keyart')) {
        $seed = if ($null -ne $cutConfig.seed) { $cutConfig.seed } else { 1000 }
        if ($seed -isnot [long] -and $seed -isnot [int]) { throw 'seed must be a nonnegative integer' }
        if ($seed -lt 0) { throw 'seed must be a nonnegative integer' }
        $terrain = if ($null -ne $cutConfig.terrain) { $cutConfig.terrain } else { 'natural' }
        if ($terrain -cnotin @('natural', 'flat')) { throw 'terrain must be natural or flat' }
        $launchArgs = @('--mv-new-game', "--seed=$seed", '--perf-ui-soak')
        if ($terrain -eq 'flat') { $launchArgs += '--flat-terrain' }
        if ($World -eq 'keyart') { $launchArgs += @('--keyart-world', '--flat-terrain') }
    }
    $launchArgs += @(('--mv-path="' + $jsonPath + '"'), ('--perf-profile="' + $profile + '"'))
    if ($ExtraArgs) { $launchArgs += $ExtraArgs }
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
