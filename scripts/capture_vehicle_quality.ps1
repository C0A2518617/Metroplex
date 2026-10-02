param(
    [string]$OutputDirectory = 'out/visual_review/vehicle-quality',
    [ValidateRange(0,7)][int]$Style = 1,
    [ValidateSet('reference','front','side','rear','rear-quarter')]
    [string[]]$Views = @('reference','front','side','rear'),
    [ValidateSet(0,1,2)][int[]]$Lods = @(0,1,2),
    [ValidateSet('white','silver','graphite','black','red','blue','green','champagne','dark')]
    [string[]]$Paints = @('white','dark'),
    [ValidateRange(0,24)][double[]]$Hours = @(12,0),
    [ValidateRange(.5,2.0)][double]$Zoom = 1.0,
    [switch]$Resume,
    [switch]$Cinematic
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
$output = if ([IO.Path]::IsPathRooted($OutputDirectory)) {
    [IO.Path]::GetFullPath($OutputDirectory)
} else { [IO.Path]::GetFullPath((Join-Path $repo $OutputDirectory)) }
New-Item -ItemType Directory -Force -Path $output | Out-Null
$zoomText = $Zoom.ToString('0.##',[Globalization.CultureInfo]::InvariantCulture)
$results = [Collections.Generic.List[object]]::new()
foreach ($lod in $Lods) {
    foreach ($paint in $Paints) {
        foreach ($hour in $Hours) {
            $hourText = $hour.ToString('0.##',[Globalization.CultureInfo]::InvariantCulture)
            foreach ($view in $Views) {
                $mode = if ($Cinematic) { 'cinematic' } else { 'standard' }
                $case = "style-$Style-lod-$lod-$paint-hour-$hourText-$view-zoom-$zoomText-$mode"
                $directory = Join-Path $output $case
                $manifestPath = Join-Path $directory 'asset_utility_capture.txt'
                $imagePath = Join-Path $directory 'vehicle_style.png'
                if (!($Resume -and (Test-Path -LiteralPath $manifestPath) -and
                        (Test-Path -LiteralPath $imagePath))) {
                    New-Item -ItemType Directory -Force -Path $directory | Out-Null
                    $profile = Join-Path $directory 'profile'
                    New-Item -ItemType Directory -Force -Path $profile | Out-Null
                    $arguments = @("--asset-utility-capture=`"$directory`"",
                        '--quality-kind=vehicle-style', "--quality-index=$Style",
                        "--quality-view=$view", "--quality-lod=$lod", "--quality-paint=$paint",
                        "--quality-zoom=$zoomText", "--time-of-day=$hourText", '--flat-terrain')
                    if ($Cinematic) { $arguments += '--cinematic' }
                    $savedLocalAppData = $env:LOCALAPPDATA
                    try {
                        $env:LOCALAPPDATA = $profile
                        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
                            -WindowStyle Hidden -PassThru `
                            -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
                            -RedirectStandardError (Join-Path $directory 'stderr.log')
                    } finally { $env:LOCALAPPDATA = $savedLocalAppData }
                    $processHandle = $process.Handle
                    $started = Get-Date
                    while (-not $process.WaitForExit(10000)) {
                        if (((Get-Date) - $started).TotalSeconds -gt 180) {
                            $process.Kill()
                            $process.WaitForExit()
                            throw "Vehicle capture timed out: $case"
                        }
                    }
                    $process.WaitForExit()
                    if ($process.ExitCode -ne 0) { throw "Vehicle capture failed: $case ($($process.ExitCode))" }
                }
                if (!(Test-Path -LiteralPath $manifestPath) -or !(Test-Path -LiteralPath $imagePath)) {
                    throw "Vehicle capture is missing its PNG or manifest: $case"
                }
                $metadata = @{}
                foreach ($line in Get-Content -LiteralPath $manifestPath) {
                    $keyValue = $line -split '=',2
                    if ($keyValue.Length -eq 2) { $metadata[$keyValue[0]] = $keyValue[1] }
                }
                if ($metadata['vehicle_view'] -ne $view -or [int]$metadata['vehicle_lod'] -ne $lod -or
                    $metadata['vehicle_paint'] -ne $paint -or $metadata['file'] -ne 'vehicle_style.png') {
                    throw "Vehicle capture metadata does not match requested view/LOD/paint: $case"
                }
                $expectedPitch = [Math]::PI * .5 - $(if ($view -in @('reference','rear-quarter')) { .16 } else { .07 })
                $expectedYaw = switch ($view) {
                    'front' { -[Math]::PI * .5 }
                    'side' { [Math]::PI }
                    'rear' { [Math]::PI * .5 }
                    'rear-quarter' { .85 + [Math]::PI * 2 }
                    default { .85 + [Math]::PI }
                }
                $actualPitch = [double]::Parse($metadata['camera_pitch'],[Globalization.CultureInfo]::InvariantCulture)
                $actualYaw = [double]::Parse($metadata['camera_yaw'],[Globalization.CultureInfo]::InvariantCulture)
                $actualTarget = [double]::Parse($metadata['camera_target_height'],[Globalization.CultureInfo]::InvariantCulture)
                if ([Math]::Abs($actualPitch-$expectedPitch) -gt .00002 -or
                    [Math]::Abs([Math]::IEEERemainder($actualYaw-$expectedYaw,[Math]::PI*2)) -gt .00002 -or
                    $metadata['camera_allow_horizon'] -ne '1' -or $actualTarget -le 0.0) {
                    throw "Vehicle capture camera was changed after specimen framing: $case"
                }
                $results.Add([pscustomobject][ordered]@{
                    Case=$case; Image=$imagePath; View=$view; LOD=$lod; Paint=$paint; Hour=$hourText;
                    Zoom=$zoomText; Pitch=$metadata['camera_pitch']; Yaw=$metadata['camera_yaw'];
                    TargetHeight=$metadata['camera_target_height']; FrameHeight=$metadata['camera_world_height'];
                    PixelHash=$metadata['pixel_hash']
                })
                Write-Output "OK $case"
            }
        }
    }
}
$results | Export-Csv -LiteralPath (Join-Path $output 'capture-matrix.csv') -NoTypeInformation -Encoding utf8
Write-Output "COMPLETE captures=$($results.Count) output=$output"
