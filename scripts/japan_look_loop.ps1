param(
    [Parameter(Mandatory=$true)][string]$Iteration,
    [switch]$Night, [switch]$NightOnly,
    [ValidateRange(0,20)][double]$SlopeHills = 8, [ValidateRange(60,600)][double]$SlopeWavelength = 140,
    [switch]$Build, [switch]$AllowStale, [switch]$SkipCity, [switch]$SkipSlope, [switch]$SkipFence, [switch]$Force
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$started = Get-Date
if ($Iteration -notmatch '^[a-zA-Z0-9][a-zA-Z0-9_-]*$') { throw 'Iteration must contain only letters, numbers, hyphens and underscores, and start with a letter or number.' }
$output = Join-Path $root "out/japan-loop/$Iteration"
if ((Test-Path -LiteralPath $output) -and !$Force) { throw "Output already exists: $output (use -Force to overwrite generated files)" }
New-Item -ItemType Directory -Force -Path $output | Out-Null
$dayNames = @('fence-cb-fence.png','fence-cb-entrance.png','fence-slat-fence.png','fence-mesh-fence.png','slope-street.png','slope-rooftops.png','slope-slopewall.png','city-street.png','city-rooftops.png')
$nightNames = @('fence-cb-fence-night.png','fence-cb-entrance-night.png','fence-slat-fence-night.png','fence-mesh-fence-night.png','slope-street-night.png','slope-slopewall-night.png','city-street-night.png','city-rooftops-night.png')
$names = $dayNames + $nightNames + @('sheet.jpg','sheet-night.jpg','run.json','run.log','build.log')
foreach ($name in $names) { $p = Join-Path $output $name; if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force } }
$log = Join-Path $output 'run.log'
$failures = [Collections.Generic.List[string]]::new()
$stages = [ordered]@{}
$arguments = [ordered]@{ Iteration=$Iteration; Night=[bool]$Night; NightOnly=[bool]$NightOnly; SlopeHills=$SlopeHills; SlopeWavelength=$SlopeWavelength; Build=[bool]$Build; AllowStale=[bool]$AllowStale; SkipCity=[bool]$SkipCity; SkipSlope=[bool]$SkipSlope; SkipFence=[bool]$SkipFence; Force=[bool]$Force }
function Log([string]$message) { $line = "$(Get-Date -Format o) $message"; Write-Host $line; Add-Content -LiteralPath $log -Value $line -Encoding UTF8 }
function Fail([string]$stage, [string]$message) { $script:stages[$stage] = @{ status='failed'; detail=$message }; $script:failures.Add("${stage}: $message"); Log "FAILED ${stage}: $message" }
function Copy-Capture([string]$source, [string]$name) { if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing capture: $source" }; Copy-Item -LiteralPath $source -Destination (Join-Path $output $name) -Force }
function Run-Native([string]$file, [string[]]$commandArgs) {
    Log ("Running: $file " + ($commandArgs -join ' '))
    $old = $ErrorActionPreference
    try { $ErrorActionPreference = 'Continue'; & $file @commandArgs 2>&1 | ForEach-Object { "$_" | Add-Content -LiteralPath $log -Encoding UTF8 }; $code = $LASTEXITCODE } finally { $ErrorActionPreference = $old }
    if ($code -ne 0) { throw "Command failed with exit code $code`: $file" }
}
$commit = $null; $statusCount = $null; $pythonUsed = $null
$exeTimestamp = $null; $newestSourceTimestamp = $null; $newestSourcePath = $null; $stale = $null
$buildResult = [ordered]@{ executed=$false; exit_code=$null }
try {
    try {
        $watcher = @()
        try { $watcher = Get-CimInstance Win32_Process -Filter "Name = 'powershell.exe' OR Name = 'pwsh.exe'" | Where-Object { $_.CommandLine -match '(?i)(?:^|[\\/\s"''])watch_error_dialogs\.ps1(?:[\s"'']|$)' } }
        catch { Log 'Could not inspect process command lines; starting a watcher as a precaution.' }
        if (!$watcher) { Start-Process powershell -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-File','scripts/watch_error_dialogs.ps1' -WorkingDirectory $root -WindowStyle Hidden | Out-Null; Log 'Started error dialog watcher.' } else { Log 'Error dialog watcher already running.' }
        $stages['watcher'] = @{ status='success' }
    } catch { Fail 'watcher' $_.Exception.Message }
    try {
        $commit = (& git rev-parse HEAD); if ($LASTEXITCODE -ne 0) { throw 'git rev-parse failed' }
        $statusLines = @(& git status --short); if ($LASTEXITCODE -ne 0) { throw 'git status failed' }; $statusCount = $statusLines.Count
    } catch { Fail 'git' $_.Exception.Message }
    $scratch = Join-Path $output ('scratch-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $scratch | Out-Null
    $abort = $stages.Contains('watcher') -and $stages['watcher'].status -eq 'failed'
    if ($Build -and !$abort) {
        try {
            Log 'Running: .\build.bat build (see build.log)'
            $buildResult.executed = $true
            $old = $ErrorActionPreference
            try {
                $ErrorActionPreference = 'Continue'
                & .\build.bat build *>&1 | Out-File -LiteralPath (Join-Path $output 'build.log') -Encoding UTF8
                $buildResult.exit_code = $LASTEXITCODE
            } finally { $ErrorActionPreference = $old }
            if ($null -eq $buildResult.exit_code -or $buildResult.exit_code -ne 0) { throw "build.bat build failed with exit code $($buildResult.exit_code); see build.log" }
            $stages['build'] = @{ status='success' }
        } catch { Fail 'build' $_.Exception.Message; $abort = $true }
    } else { $stages['build'] = @{ status='skipped' } }
    if (!$abort) {
        try {
            $exe = Get-Item -LiteralPath (Join-Path $root 'build/web-ui-release/bin/metroplex.exe') -ErrorAction Stop
            $exeTimestamp = $exe.LastWriteTimeUtc.ToString('o')
            $extensions = @('.cpp','.h','.inc','.hlsl','.hlsli','.json','.png','.manifest')
            $newest = $null
            foreach ($dir in @('engine','shaders','assets_source','workplace')) {
                $files = Get-ChildItem -LiteralPath (Join-Path $root $dir) -File -Recurse -Force -ErrorAction Stop
                foreach ($file in $files) {
                    if (($dir -eq 'workplace' -or $extensions -contains $file.Extension) -and ($null -eq $newest -or $file.LastWriteTimeUtc -gt $newest.LastWriteTimeUtc)) { $newest = $file }
                }
            }
            if ($null -eq $newest) { throw 'No source files found for freshness check.' }
            $newestSourceTimestamp = $newest.LastWriteTimeUtc.ToString('o')
            $newestSourcePath = $newest.FullName.Substring($root.TrimEnd('\').Length + 1)
            $stale = $newest.LastWriteTimeUtc -gt $exe.LastWriteTimeUtc.AddSeconds(2)
            if ($stale) {
                $message = 'The executable is older than the source. Use -Build or run build.bat build first.'
                Write-Warning $message
                Log "WARNING: $message Newest source: $newestSourcePath"
                if (!$AllowStale) { throw $message }
            }
            $stages['freshness'] = @{ status='success'; stale=$stale }
        } catch { Fail 'freshness' $_.Exception.Message; $abort = $true }
    } else { $stages['freshness'] = @{ status='skipped' } }
    if ($SkipFence -or $abort -or $NightOnly) { $stages['fence'] = @{ status='skipped' } } else {
        $fenceErrors = [Collections.Generic.List[string]]::new()
        foreach ($pair in @(@('cb','cb-decorative'),@('slat','slat-aluminium'),@('mesh','welded-mesh'))) {
            $kind = $pair[0]; $id = "japan-loop-$kind-" + [guid]::NewGuid().ToString('N')
            try {
                $spec = Get-Content -LiteralPath (Join-Path $root 'assets_source/buildings/specs/res-low-kawara-01.json') -Raw -Encoding UTF8 | ConvertFrom-Json
                $spec.id = $id; $spec.site.boundary = $pair[1]
                $specPath = Join-Path $scratch "$id.json"; [IO.File]::WriteAllText($specPath, ($spec | ConvertTo-Json -Depth 100), (New-Object System.Text.UTF8Encoding($false)))
                Run-Native (Join-Path $root 'dev.bat') @('spec-shot',$specPath,'--view','fence,entrance','--hour','14')
                $specOutput = Join-Path $root "out/spec_shots/$id"
                Copy-Capture (Join-Path $specOutput 'fence.png') "fence-$kind-fence.png"
                if ($kind -eq 'cb') { Copy-Capture (Join-Path $specOutput 'entrance.png') 'fence-cb-entrance.png' }
            } catch { $fenceErrors.Add("${kind}: $($_.Exception.Message)"); Log "Fence ${kind}: $($_.Exception.Message)" }
        }
        if ($fenceErrors.Count) { Fail 'fence' ($fenceErrors -join '; ') } else { $stages['fence'] = @{ status='success' } }
    }
    if ($SkipSlope -or $abort -or $NightOnly) { $stages['slope'] = @{ status='skipped' } } else {
        $slopeOut = Join-Path $scratch 'slope'
        $slopeArg = "out/japan-loop/$Iteration/$(Split-Path $scratch -Leaf)/slope"
        try {
            $fallback = $false
            Log "Running capture_slope.ps1 -OutputDirectory $slopeArg -Views street,rooftops,slopewall"
            try { $global:LASTEXITCODE = 0; & (Join-Path $root 'scripts/capture_slope.ps1') -OutputDirectory $slopeArg -Hills $SlopeHills -Wavelength $SlopeWavelength -Views @('street','rooftops','slopewall') *>> $log; if ($LASTEXITCODE -ne 0) { throw "capture_slope.ps1 failed with exit code $LASTEXITCODE" } }
            catch {
                if ($_.FullyQualifiedErrorId -match 'ParameterArgumentValidationError' -and $_.Exception.Message -match 'slopewall') {
                    $fallback = $true; Log 'slopewall is not accepted by capture_slope.ps1; falling back to street, rooftops.'
                    $global:LASTEXITCODE = 0; & (Join-Path $root 'scripts/capture_slope.ps1') -OutputDirectory $slopeArg -Hills $SlopeHills -Wavelength $SlopeWavelength -Views @('street','rooftops') *>> $log
                    if ($LASTEXITCODE -ne 0) { throw "capture_slope.ps1 failed with exit code $LASTEXITCODE" }
                } else { throw }
            }
            foreach ($view in @('street','rooftops')) { Copy-Capture (Join-Path $slopeOut "slope-$view.png") "slope-$view.png" }
            if (!$fallback) { Copy-Capture (Join-Path $slopeOut 'slope-slopewall.png') 'slope-slopewall.png' }
            if ($fallback) { Fail 'slope' 'slopewall unavailable; street and rooftops captured via fallback' } else { $stages['slope'] = @{ status='success' } }
        } catch { Fail 'slope' $_.Exception.Message }
        foreach ($view in @('street','rooftops','slopewall')) { $p = Join-Path $slopeOut "slope-$view.png"; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output "slope-$view.png") -Force } }
    }
    if ($SkipCity -or $abort -or $NightOnly) { $stages['city'] = @{ status='skipped' } } else {
        $cityOut = Join-Path $scratch 'city'
        $cityArg = "out/japan-loop/$Iteration/$(Split-Path $scratch -Leaf)/city"
        try {
            Log 'Running capture_city_200k.ps1 -Views street,rooftops'
            $global:LASTEXITCODE = 0; & (Join-Path $root 'scripts/capture_city_200k.ps1') -OutputDirectory $cityArg -Views @('street','rooftops') *>> $log
            if ($LASTEXITCODE -ne 0) { throw "capture_city_200k.ps1 failed with exit code $LASTEXITCODE" }
            foreach ($view in @('street','rooftops')) { Copy-Capture (Join-Path $cityOut "city200k-$view-day-13.50.png") "city-$view.png" }
            $stages['city'] = @{ status='success' }
        } catch { Fail 'city' $_.Exception.Message }
        foreach ($view in @('street','rooftops')) { $p = Join-Path $cityOut "city200k-$view-day-13.50.png"; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output "city-$view.png") -Force } }
    }
    $doNight = $Night -or $NightOnly
    if (!$doNight -or $SkipFence -or $abort) { $stages['fence_night'] = @{ status='skipped' } } else {
        $fenceErrors = [Collections.Generic.List[string]]::new()
        foreach ($pair in @(@('cb','cb-decorative'),@('slat','slat-aluminium'),@('mesh','welded-mesh'))) {
            $kind = $pair[0]; $id = "japan-loop-$kind-night-" + [guid]::NewGuid().ToString('N')
            try {
                $spec = Get-Content -LiteralPath (Join-Path $root 'assets_source/buildings/specs/res-low-kawara-01.json') -Raw -Encoding UTF8 | ConvertFrom-Json
                $spec.id = $id; $spec.site.boundary = $pair[1]
                $specPath = Join-Path $scratch "$id.json"; [IO.File]::WriteAllText($specPath, ($spec | ConvertTo-Json -Depth 100), (New-Object System.Text.UTF8Encoding($false)))
                Run-Native (Join-Path $root 'dev.bat') @('spec-shot',$specPath,'--view','fence,entrance','--hour','21')
                $specOutput = Join-Path $root "out/spec_shots/$id"
                Copy-Capture (Join-Path $specOutput 'fence.png') "fence-$kind-fence-night.png"
                if ($kind -eq 'cb') { Copy-Capture (Join-Path $specOutput 'entrance.png') 'fence-cb-entrance-night.png' }
            } catch { $fenceErrors.Add("${kind}: $($_.Exception.Message)"); Log "Night fence ${kind}: $($_.Exception.Message)" }
            # Preserve any images produced before a command failure.
            $specOutput = Join-Path $root "out/spec_shots/$id"
            $p = Join-Path $specOutput 'fence.png'; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output "fence-$kind-fence-night.png") -Force }
            if ($kind -eq 'cb') { $p = Join-Path $specOutput 'entrance.png'; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output 'fence-cb-entrance-night.png') -Force } }
        }
        if ($fenceErrors.Count) { Fail 'fence_night' ($fenceErrors -join '; ') } else { $stages['fence_night'] = @{ status='success' } }
    }
    if (!$doNight -or $SkipSlope -or $abort) { $stages['slope_night'] = @{ status='skipped' } } else {
        $slopeOut = Join-Path $scratch 'slope-night'
        $slopeArg = "out/japan-loop/$Iteration/$(Split-Path $scratch -Leaf)/slope-night"
        try {
            Log "Running capture_slope.ps1 -Hour 21 -Hills $SlopeHills -Wavelength $SlopeWavelength -Views street,slopewall"
            $global:LASTEXITCODE = 0; & (Join-Path $root 'scripts/capture_slope.ps1') -OutputDirectory $slopeArg -Hour 21 -Hills $SlopeHills -Wavelength $SlopeWavelength -Views @('street','slopewall') *>> $log
            if ($LASTEXITCODE -ne 0) { throw "capture_slope.ps1 failed with exit code $LASTEXITCODE" }
            foreach ($view in @('street','slopewall')) { Copy-Capture (Join-Path $slopeOut "slope-$view.png") "slope-$view-night.png" }
            $stages['slope_night'] = @{ status='success' }
        } catch { Fail 'slope_night' $_.Exception.Message }
        foreach ($view in @('street','slopewall')) { $p = Join-Path $slopeOut "slope-$view.png"; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output "slope-$view-night.png") -Force } }
    }
    if (!$doNight -or $SkipCity -or $abort) { $stages['city_night'] = @{ status='skipped' } } else {
        $cityOut = Join-Path $scratch 'city-night'
        $cityArg = "out/japan-loop/$Iteration/$(Split-Path $scratch -Leaf)/city-night"
        try {
            Log 'Running capture_city_200k.ps1 -DayHour 21 -Views street,rooftops'
            $global:LASTEXITCODE = 0; & (Join-Path $root 'scripts/capture_city_200k.ps1') -OutputDirectory $cityArg -DayHour 21 -Views @('street','rooftops') *>> $log
            if ($LASTEXITCODE -ne 0) { throw "capture_city_200k.ps1 failed with exit code $LASTEXITCODE" }
            foreach ($view in @('street','rooftops')) { Copy-Capture (Join-Path $cityOut "city200k-$view-day-21.00.png") "city-$view-night.png" }
            $stages['city_night'] = @{ status='success' }
        } catch { Fail 'city_night' $_.Exception.Message }
        foreach ($view in @('street','rooftops')) { $p = Join-Path $cityOut "city200k-$view-day-21.00.png"; if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $output "city-$view-night.png") -Force } }
    }
    $dayImages = @($dayNames | Where-Object { Test-Path -LiteralPath (Join-Path $output $_) })
    $nightImages = @($nightNames | Where-Object { Test-Path -LiteralPath (Join-Path $output $_) })
    if (($dayImages.Count -or $nightImages.Count) -and !$abort) {
        foreach ($candidate in @(@('python3'),@('python'),@('py','-3'))) {
            try {
                $exe = $candidate[0]; $prefix = @($candidate | Select-Object -Skip 1)
                $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
                & $exe @prefix -c 'import PIL' 2>$null
                $code = $LASTEXITCODE; $ErrorActionPreference = $old
                if ($code -eq 0) { $pythonUsed = ($candidate -join ' '); break }
            } catch { $ErrorActionPreference = 'Stop' }
        }
    }
    foreach ($sheet in @(@('sheet','sheet.jpg',$dayImages),@('sheet_night','sheet-night.jpg',$nightImages))) {
        $stage = $sheet[0]; $filename = $sheet[1]; $images = @($sheet[2])
        if (!$images.Count -or $abort) { $stages[$stage] = @{ status='skipped'; detail='no images or build failed' } }
        elseif (!$pythonUsed) { Log "Pillow unavailable: $filename was not created."; $stages[$stage] = @{ status='skipped'; detail='Pillow unavailable' } }
        else {
            try { Run-Native $exe ($prefix + @((Join-Path $root 'scripts/japan_look_sheet.py'),'--output',$filename,$output) + $images); $stages[$stage] = @{ status='success'; python=$pythonUsed } } catch { Fail $stage $_.Exception.Message }
        }
    }
} catch { Fail 'run' $_.Exception.Message }
finally {
    $dialogLog = Join-Path $root 'out/error-dialogs.log'
    if (Test-Path -LiteralPath $dialogLog) {
        $recent = @(Get-Content -LiteralPath $dialogLog -Encoding UTF8 | Where-Object { if ($_ -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)') { $t = [datetime]::MinValue; [datetime]::TryParseExact($Matches[1], 'yyyy-MM-dd HH:mm:ss', [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::None, [ref]$t) -and $t -ge $started.AddSeconds(-1) } })
        if ($recent.Count) { Log "WARNING: $($recent.Count) error dialog record(s) during this run; see $dialogLog" }
    }
    $sizes = [ordered]@{}
    Add-Type -AssemblyName System.Drawing
    foreach ($name in $names | Where-Object { $_ -like '*.png' -or $_ -like 'sheet*.jpg' }) {
        $p = Join-Path $output $name
        if (Test-Path -LiteralPath $p) { try { $image = [Drawing.Image]::FromFile($p); try { $sizes[$name] = @{ width=$image.Width; height=$image.Height; bytes=(Get-Item -LiteralPath $p).Length } } finally { $image.Dispose() } } catch { Fail 'image-metadata' "${name}: $($_.Exception.Message)" } }
    }
    $run = [ordered]@{ started=$started.ToString('o'); finished=(Get-Date).ToString('o'); iteration=$Iteration; git_commit=$commit; git_status_short_count=$statusCount; git_dirty=if ($null -eq $statusCount) { $null } else { $statusCount -gt 0 }; arguments=$arguments; exe_timestamp=$exeTimestamp; newest_source_timestamp=$newestSourceTimestamp; newest_source_path=$newestSourcePath; stale=$stale; build=$buildResult; stages=$stages; images=$sizes; failures=@($failures.ToArray()); sheet_python=$pythonUsed }
    $run | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $output 'run.json') -Encoding UTF8
    if ($failures.Count) { Log ('Failures: ' + ($failures -join '; ')) } else { Log 'Completed successfully.' }
}
if ($failures.Count) { exit 1 }
