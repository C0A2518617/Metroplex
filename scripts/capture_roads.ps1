param([switch]$Build, [string[]]$Views = @(), [double[]]$Hours = @(13.5,21), [int[]]$ExpectedRejectSteps = @(), [ValidateRange(60,1800)][int]$TimeoutSeconds = 300)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$out = Join-Path $root 'out/roads'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
if ($Build) {
    & .\build.bat build *> (Join-Path $out 'build.log')
    if ($LASTEXITCODE -ne 0) { throw 'Build failed; see out/roads/build.log' }
}
if (!(Test-Path -LiteralPath $exe)) { throw 'Missing executable; run build.bat build.' }
$exeTime = (Get-Item -LiteralPath $exe).LastWriteTimeUtc
foreach ($dir in @('engine','shaders','assets_source','workplace')) {
    $newer = Get-ChildItem -LiteralPath (Join-Path $root $dir) -Recurse -File | Where-Object {
        ($dir -eq 'workplace' -or $_.Extension -in @('.cpp','.h','.inc','.hlsl','.hlsli','.json','.png','.manifest')) -and $_.LastWriteTimeUtc -gt $exeTime.AddSeconds(2)
    } | Select-Object -First 1
    if ($newer) { throw "Executable is older than $($newer.FullName); rebuild first." }
}
Start-Process powershell -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-File','scripts/watch_error_dialogs.ps1' -WorkingDirectory $root -WindowStyle Hidden | Out-Null
# Camera pitch is measured from vertical: 0 is top-down, pi/2 is horizontal.
$jobs = @(
    @{ Name='side'; X=-400; Z=0; Height=150; Pitch=0.95; Yaw=0; Target=10 },
    @{ Name='oblique'; X=-400; Z=0; Height=220; Pitch=0.75; Yaw=0.45; Target=10 },
    @{ Name='top'; X=-400; Z=0; Height=540; Pitch=0.05; Yaw=0; Target=10 }
)
$names = @('one','two','two-marked','four','six','eight','highway')
for ($i=0; $i -lt $names.Count; $i++) {
    $z = -195 + $i * 65
    # At this pitch and zoom the eye is 1.6 m above the 10 m datum.
    $jobs += @{ Name="$($names[$i])-street"; X=-400; Z=$z; Height=30; Pitch=1.35; Yaw=1.57; Target=11.5 }
}
$jobs += @{ Name='two-edge'; X=-400; Z=-125; Height=5; Pitch=1.3; Yaw=1.57; Target=10.1 }
$jobs += @{ Name='elevated'; X=900; Z=-250; Height=115; Pitch=0.65; Yaw=0.7; Target=15 }
$jobs += @{ Name='bridge'; X=900; Z=0; Height=115; Pitch=0.65; Yaw=0.7; Target=8 }
$jobs += @{ Name='tunnel'; X=900; Z=250; Height=115; Pitch=0.65; Yaw=0.7; Target=16 }
$scriptPath = Join-Path $root 'scripts/build_scripts/road_showcase.txt'
$scriptSteps = @(Get-Content -LiteralPath $scriptPath | Where-Object { $_ -match '^\s*\d+(?:\.\d+)?\s+' })
$stepCount = $scriptSteps.Count
$summary = Join-Path $out 'summary.txt'
Set-Content -LiteralPath $summary -Value 'Road capture results' -Encoding utf8
foreach ($hour in $Hours) {
    if ($hour -ne 13.5 -and $hour -ne 21) { throw "Hours must be 13.5 or 21." }
    $period = if ($hour -eq 21) { 'night' } else { 'day' }
    $images = @()
    foreach ($job in $jobs) {
        if ($Views.Count -gt 0 -and $job.Name -notin $Views) { continue }
        $stem = "$period-$($job.Name)"
        $report = Join-Path $out "$stem.txt"
        $png = "$report.scene.png"
        if (Test-Path -LiteralPath $png) { Remove-Item -LiteralPath $png }
        $profile = Join-Path $out "profile-$stem"
        New-Item -ItemType Directory -Force -Path $profile | Out-Null
        $args = @('--play-city=1000','--terrain=natural','--seed=1000','--perf-ui-soak','--perf-fixed-ui',
            '--perf-still-camera','--photo-mode','--perf-cap-60','--perf-width=1920','--perf-height=1080',
            '--perf-scene-capture','--perf-scene-png','--perf-warmup=240','--perf-seconds=120',
            '--perf-scene-capture-delay=700',"--time-of-day=$hour", "--perf-camera-x=$($job.X)",
            "--perf-camera-z=$($job.Z)","--perf-camera-height=$($job.Height)","--perf-camera-pitch=$($job.Pitch)",
            "--perf-camera-yaw=$($job.Yaw)","--perf-camera-target-height=$($job.Target)",
            ('--perf-build-script="' + $scriptPath + '"'),
            ('--perf-profile="' + $profile + '"'),('--perf-capture="' + $report + '"'))
        $args | Set-Content -LiteralPath (Join-Path $out "$stem-arguments.txt") -Encoding utf8
        $oldLocal = $env:LOCALAPPDATA
        try {
            $env:LOCALAPPDATA = $profile
            $p = Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -WindowStyle Hidden -PassThru `
                -RedirectStandardOutput (Join-Path $out "$stem-stdout.log") -RedirectStandardError (Join-Path $out "$stem-stderr.log")
        } finally { $env:LOCALAPPDATA = $oldLocal }
        $null = $p.Handle
        if (!$p.WaitForExit($TimeoutSeconds * 1000)) { $p.Kill(); $p.WaitForExit(); Write-Warning "Timeout: $stem"; continue }
        if ($p.ExitCode -ne 0 -or !(Test-Path -LiteralPath $png)) { Write-Warning "Capture failed: $stem (exit $($p.ExitCode))"; continue }
        $values = @{}
        foreach ($line in Get-Content -LiteralPath $report) {
            if ($line -match '^(build_script_step_\d+_(?:command|result|reason))=(.*)$') { $values[$Matches[1]] = $Matches[2] }
        }
        Add-Content -LiteralPath $summary -Value "`n[$stem]" -Encoding utf8
        $unexpected = @()
        for ($step = 1; $step -le $stepCount; $step++) {
            $result = $values["build_script_step_${step}_result"]
            $reason = $values["build_script_step_${step}_reason"]
            $command = $values["build_script_step_${step}_command"]
            if (!$command) { $command = $scriptSteps[$step - 1] }
            if (!$result) { $result = 'missing'; $reason = 'Not executed' }
            Add-Content -LiteralPath $summary -Value "step $step`: $result reason=$reason command=$command" -Encoding utf8
            if ($result -eq 'rejected' -and $step -in $ExpectedRejectSteps) {
                Write-Warning "Expected rejection: $stem step $step ($reason)"
            } elseif ($result -eq 'rejected' -or $result -eq 'missing' -or
                ($scriptSteps[$step - 1] -match '^\s*\d+(?:\.\d+)?\s+road(?:curve)?\s' -and $result -ne 'success')) {
                $unexpected += "step $step`: $result ($reason)"
            }
        }
        if ($unexpected.Count -gt 0) { throw "Construction failed: $stem; $($unexpected -join ', '); see $summary" }
        $images += [IO.Path]::GetFileName($png)
        Write-Output $png
    }
    if ($images.Count -eq 0) { throw "No matching views." }
    & python3 -I scripts/japan_look_sheet.py $out @images --output "sheet-$period.jpg"
    if ($LASTEXITCODE -ne 0) { throw "Sheet failed: $period" }
}
