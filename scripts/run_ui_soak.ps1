param(
    [ValidateRange(30, 86400)][int]$Seconds = 360,
    [string]$OutputRoot = 'out/p109_ui_soak',
    [string]$SourceSave = '',
    [int]$Population = 50000,
    [switch]$FullAuthoredUploads,
    [switch]$NoAuthoredCulling,
    [switch]$FullSpatialRebuilds,
    [switch]$PackedAuthoredIndices,
    [switch]$VerifyZoning,
    [switch]$Cap60,
    [switch]$StaticScene,
    [switch]$StillCamera,
    [switch]$NoShadowCache,
    [switch]$ConstructionCycle,
    [ValidateSet(0, 1, 2, 10, 100)][int]$FixedSpeed = 0,
    [int]$CameraHeight = 0
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$destination = [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
New-Item -ItemType Directory -Force -Path $destination | Out-Null
if (Get-ChildItem -LiteralPath $destination -Force | Select-Object -First 1) {
    throw 'Use an empty output directory so earlier captures cannot count as a successful run'
}
$profile = Join-Path $destination 'profile'
$result = Join-Path $destination 'result.txt'
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$arguments = @('--perf-ui-soak', ('--perf-profile="' + $profile + '"'), ('--perf-capture="' + $result + '"'),
    ('--perf-seconds=' + $Seconds), '--perf-warmup=120', '--perf-width=1920', '--perf-height=1080', '--flat-terrain')
$arguments += '--perf-verify-authored-uploads'
if ($CameraHeight -gt 0) { $arguments += ('--perf-camera-height=' + $CameraHeight) }
if ($StillCamera) { $arguments += '--perf-still-camera' }
if ($StaticScene) { $arguments += '--perf-static-scene' }
if ($NoShadowCache) { $arguments += '--perf-no-shadow-cache' }
if ($ConstructionCycle) { $arguments += '--perf-construction-cycle' }
if ($Cap60) { $arguments += '--perf-cap-60' }
if ($FixedSpeed -gt 0) { $arguments += ('--perf-fixed-speed=' + $FixedSpeed) }
if ($VerifyZoning) { $arguments += '--perf-verify-zoning' }
if ($PackedAuthoredIndices) { $arguments += '--perf-packed-authored-indices' }
if ($FullSpatialRebuilds) { $arguments += '--perf-full-spatial-rebuilds' }
if ($NoAuthoredCulling) { $arguments += '--perf-no-authored-culling' }
if ($FullAuthoredUploads) { $arguments += '--perf-full-authored-uploads' }
if ($SourceSave) {
    $source = (Resolve-Path -LiteralPath $SourceSave).Path
    $sourceHash = (Get-FileHash -LiteralPath $source).Hash
    $copy = Join-Path $destination 'input.mplxsave'
    if ($source -eq $copy) { throw 'Source must be outside the output directory' }
    Copy-Item -LiteralPath $source -Destination $copy -Force
    $arguments += ('--perf-city-source="' + $copy + '"')
} else { $arguments += ('--play-city=' + $Population) }
$oldProfile = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru
} finally { $env:LOCALAPPDATA = $oldProfile }
$started = Get-Date
$memoryFile = Join-Path $destination 'process_tree.csv'
'seconds,processes,working_set,private_bytes,dedicated_gpu_bytes,gpu_3d_percent_sum' | Set-Content -LiteralPath $memoryFile
while (!$process.WaitForExit(15000)) {
    $rows = @(Get-CimInstance Win32_Process | Select-Object ProcessId,ParentProcessId)
    $ids = [Collections.Generic.HashSet[int]]::new()
    [void]$ids.Add($process.Id)
    do {
        $changed = $false
        foreach ($row in $rows) { if ($ids.Contains([int]$row.ParentProcessId) -and $ids.Add([int]$row.ProcessId)) { $changed = $true } }
    } while ($changed)
    $working = 0L; $private = 0L; $count = 0
    foreach ($idValue in $ids) {
        $child = Get-Process -Id $idValue -ErrorAction SilentlyContinue
        if ($child) { $working += $child.WorkingSet64; $private += $child.PrivateMemorySize64; $count++ }
    }
    $elapsed = [math]::Round(((Get-Date) - $started).TotalSeconds, 3)
    $gpuBytes = ''
    $gpuRows = @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -ErrorAction SilentlyContinue)
    if ($gpuRows.Count) {
        $gpuBytes = 0L
        foreach ($gpuRow in $gpuRows) {
            if ($gpuRow.Name -match '^pid_(\d+)_' -and $ids.Contains([int]$Matches[1])) { $gpuBytes += [long]$gpuRow.DedicatedUsage }
        }
    }
    $gpu3d = ''
    $engineRows = @(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -ErrorAction SilentlyContinue)
    if ($engineRows.Count) {
        $gpu3d = 0.0
        foreach ($row in $engineRows) {
            if ($row.Name -match '^pid_(\d+)_.*engtype_3D$' -and $ids.Contains([int]$Matches[1])) {
                $gpu3d += [double]$row.UtilizationPercentage
            }
        }
    }
    "$elapsed,$count,$working,$private,$gpuBytes,$gpu3d" | Add-Content -LiteralPath $memoryFile
    if ($elapsed -gt ($Seconds + 300)) { $process.Kill(); throw 'Soak exceeded its timeout' }
}
if ($SourceSave -and (Get-FileHash -LiteralPath $source).Hash -ne $sourceHash) { throw 'Original save changed' }
if ($process.ExitCode -ne 0) { throw "Soak exit=$($process.ExitCode); see profile logs" }
if (!(Test-Path -LiteralPath $result)) { throw 'No capture result' }
@{ Seconds=$Seconds; Population=$Population; Source=$SourceSave; ConstructionCycle=[bool]$ConstructionCycle; ExecutableSha256=(Get-FileHash $exe).Hash; ShaderHashes=@(Get-ChildItem (Join-Path (Split-Path $exe) 'shaders') -Filter '*.cso' | ForEach-Object { @{ Name=$_.Name; SHA256=(Get-FileHash $_.FullName).Hash } }); ExitCode=$process.ExitCode; Completed=(Get-Date).ToString('o') } | ConvertTo-Json | Set-Content (Join-Path $destination 'completed.json')
Get-Content -LiteralPath $result -TotalCount 30
