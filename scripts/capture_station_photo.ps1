param([switch]$SkipBuild, [switch]$Neutral)
$ErrorActionPreference = 'Stop'
$effects = @('--station-skyline')
if (-not $Neutral) { $effects += '--photo-mode' }
$name = if ($Neutral) { 'neutral' } else { 'photo' }
& "$PSScriptRoot/capture_tamagawa_100k.ps1" -SkipBuild:$SkipBuild `
    -OutputDirectory "build/web-ui-release/tamagawa100k/station-photo/$name" `
    -Views rooftops -Hour 17.10 -CameraArguments (@(
        '--capture-x=475', '--capture-z=460', '--capture-height=110',
        '--capture-yaw=1.95', '--capture-pitch=1.08') + $effects)
