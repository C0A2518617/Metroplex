param(
    [ValidateRange(30, 86400)][int]$Seconds = 360,
    [string]$OutputRoot = 'out/p109_ui_soak',
    [string]$SourceSave = '',
    [int]$Population = 50000,
    [ValidateSet('flat', 'default', 'river-terrace', 'lakeside-basin', 'coastal')]
    [string]$Terrain = 'flat',
    [switch]$FullAuthoredUploads,
    [switch]$NoAuthoredCulling,
    [switch]$FullSpatialRebuilds,
    [switch]$PackedAuthoredIndices,
    [switch]$VerifyZoning,
    [switch]$Cap60,
    [switch]$StaticScene,
    [switch]$StillCamera,
    [switch]$NoShadowCache,
    [switch]$ActorWideIndices,
    [switch]$ActorUploadGeometry,
    [switch]$ConstructionCycle,
    [switch]$ExperienceAcceptance,
    [switch]$ExperienceCourse,
    [ValidateSet('Easy', 'Normal', 'Hard')][string]$ExperienceDifficulty = 'Normal',
    [ValidateSet(0, 1, 2, 10, 100)][int]$FixedSpeed = 0,
    [int]$CameraHeight = 0,
    [double]$CameraX,
    [double]$CameraZ,
    [double]$CameraYaw,
    [switch]$MaxZoom,
    [double]$CameraPitch = -1,
    [ValidateSet('Low','Medium','High','Cinematic')][string]$Graphics = 'Medium',
    [ValidateRange(960,3840)][int]$Width = 1920,
    [ValidateRange(540,2160)][int]$Height = 1080,
    [switch]$SceneCapture,
    [switch]$RequireReadyScene,
    [switch]$ZoomSweep,
    [switch]$LodSequence,
    [hashtable]$VisualSettings = @{},
    [ValidateRange(0,24)][double]$TimeOfDay = 16.25
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$destination = [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
New-Item -ItemType Directory -Force -Path $destination | Out-Null
if (Get-ChildItem -LiteralPath $destination -Force | Select-Object -First 1) {
    throw 'Use an empty output directory so earlier captures cannot count as a successful run'
}
$profile = Join-Path $destination 'profile'
$profileData = Join-Path $profile 'Metroplex'
New-Item -ItemType Directory -Force -Path $profileData | Out-Null
$graphicsValue = @('Low','Medium','High','Cinematic').IndexOf($Graphics)
@("version=2", "graphics=$graphicsValue", "width=$Width", "height=$Height", 'vsync=false') |
    Set-Content -LiteralPath (Join-Path $profileData 'settings.ini') -Encoding ascii
if ($VisualSettings.Count) {
    $VisualSettings.GetEnumerator() | Sort-Object Name | ForEach-Object {
        $_.Key + '=' + ([double]$_.Value).ToString([Globalization.CultureInfo]::InvariantCulture)
    } | Set-Content -LiteralPath (Join-Path $profileData 'visual_inspector.ini') -Encoding ascii
}
$result = Join-Path $destination 'result.txt'
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$arguments = @('--perf-ui-soak', ('--perf-profile="' + $profile + '"'), ('--perf-capture="' + $result + '"'),
    ('--perf-seconds=' + $Seconds), '--perf-warmup=120', "--perf-width=$Width", "--perf-height=$Height",
    ('--time-of-day=' + $TimeOfDay.ToString([Globalization.CultureInfo]::InvariantCulture)))
if ($SceneCapture) { $arguments += @('--perf-scene-capture','--perf-scene-png','--perf-fixed-ui') }
if ($RequireReadyScene) { $arguments += '--perf-require-ready-scene' }
if ($ZoomSweep) { $arguments += '--perf-zoom-sweep' }
if ($LodSequence) { $arguments += @('--perf-lod-sequence','--perf-require-ready-scene') }
if ($Terrain -eq 'flat') { $arguments += '--flat-terrain' }
elseif ($Terrain -ne 'default') { $arguments += ('--terrain=' + $Terrain) }
$arguments += '--perf-verify-authored-uploads'
if ($CameraHeight -gt 0) { $arguments += ('--perf-camera-height=' + $CameraHeight) }
if ($MaxZoom) { $arguments += '--perf-camera-max-zoom' }
if ($CameraPitch -ge 0) { $arguments += ('--perf-camera-pitch=' + $CameraPitch.ToString([Globalization.CultureInfo]::InvariantCulture)) }
foreach ($axis in @('X', 'Z', 'Yaw')) {
    $cameraParameter = 'Camera' + $axis
    if ($PSBoundParameters.ContainsKey($cameraParameter)) {
        $arguments += ('--perf-camera-' + $axis.ToLowerInvariant() + '=' +
            ([double]$PSBoundParameters[$cameraParameter]).ToString([Globalization.CultureInfo]::InvariantCulture))
    }
}
if ($StillCamera) { $arguments += '--perf-still-camera' }
if ($StaticScene) { $arguments += '--perf-static-scene' }
if ($NoShadowCache) { $arguments += '--perf-no-shadow-cache' }
if ($ActorWideIndices) { $arguments += '--perf-actor-wide-indices' }
if ($ActorUploadGeometry) { $arguments += '--perf-actor-upload-geometry' }
if ($ConstructionCycle) { $arguments += '--perf-construction-cycle' }
if ($ExperienceCourse -and !$ExperienceAcceptance) {
    throw 'ExperienceCourse requires ExperienceAcceptance'
}
if ($ExperienceAcceptance) {
    if ($SourceSave -or $ConstructionCycle -or $StaticScene -or $FixedSpeed -eq 0) {
        throw 'ExperienceAcceptance requires an empty running Standard city and FixedSpeed'
    }
    $arguments += @('--experience-acceptance', '--perf-fixed-ui', ('--experience-difficulty=' + $ExperienceDifficulty))
    if ($ExperienceCourse) {
        if ($Terrain -ne 'flat') { throw 'ExperienceCourse currently requires flat terrain' }
        $arguments += '--experience-course'
    }
}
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
} elseif (!$ExperienceAcceptance) { $arguments += ('--play-city=' + $Population) }
$executableHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
$shaderHashes = @(Get-ChildItem (Join-Path (Split-Path $exe) 'shaders') -Filter '*.cso' |
    ForEach-Object { @{ Name=$_.Name; SHA256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash } })
$runMetadata = [ordered]@{
    Seconds=$Seconds; Population=$Population; Source=$SourceSave
    Graphics=$Graphics; Width=$Width; Height=$Height; TimeOfDay=$TimeOfDay
    VisualSettings=$VisualSettings; LodSequence=[bool]$LodSequence
    SceneCapture=[bool]$SceneCapture; RequireReadyScene=[bool]$RequireReadyScene; ZoomSweep=[bool]$ZoomSweep
    Terrain=$(if ($SourceSave) { 'saved-city' } else { $Terrain })
    ConstructionCycle=[bool]$ConstructionCycle; FixedSpeed=$FixedSpeed; Cap60=[bool]$Cap60
    ExperienceAcceptance=[bool]$ExperienceAcceptance; ExperienceCourse=[bool]$ExperienceCourse
    ExperienceDifficulty=$ExperienceDifficulty
    Arguments=$arguments; ExecutableSha256=$executableHash; ShaderHashes=$shaderHashes
    Commit=(git -C $repo rev-parse HEAD).Trim()
    Dirty=[bool](git -C $repo status --porcelain)
    Cpu=@(Get-CimInstance Win32_Processor | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors)
    Gpu=@(Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion)
    Os=Get-CimInstance Win32_OperatingSystem | Select-Object Caption,TotalVisibleMemorySize
    Started=(Get-Date).ToString('o')
}
$runMetadata | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $destination 'started.json')
$oldProfile = $env:LOCALAPPDATA
try {
    $env:LOCALAPPDATA = $profile
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru
} finally { $env:LOCALAPPDATA = $oldProfile }
$null = $process.Handle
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
if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $executableHash) {
    throw 'Executable changed while the soak was running'
}
$runMetadata['ExitCode'] = $process.ExitCode
$runMetadata['Completed'] = (Get-Date).ToString('o')
$runMetadata | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $destination 'completed.json')
Get-Content -LiteralPath $result -TotalCount 30
