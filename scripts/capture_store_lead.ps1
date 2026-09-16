param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
# Reproduce the selected lead screenshot in the actual game renderer.
# No geometry hiding, image crop, added sky, or external colour grading.
& "$PSScriptRoot/capture_tamagawa_100k.ps1" -SkipBuild:$SkipBuild `
    -OutputDirectory 'build/web-ui-release/tamagawa100k/store-lead-20260911/final' `
    -Views rooftops -Hour 17.10 -CameraArguments @(
        '--capture-x=475', '--capture-z=460', '--capture-height=105',
        '--capture-yaw=1.95', '--capture-pitch=1.00')
