param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet(1,10)][int[]]$Speeds=@(1,10),
    [ValidateRange(15,3600)][int]$Seconds=30
)
# Keep the release regression camera identical between runs. Each run owns a
# fresh profile; measure_shinkyo refuses to overwrite an existing destination.
$ErrorActionPreference='Stop'
foreach ($speed in $Speeds) {
    & "$PSScriptRoot/measure_shinkyo.ps1" -City hachiyo `
        -OutputRoot (Join-Path $OutputRoot "x$speed") -Seconds $Seconds `
        -Cases running-pan -Speed $speed -CameraX 3840 -CameraZ 3072 `
        -CameraHeight 300 -CameraPitch 0.88 -CameraYaw 0.36 `
        -PlayerView -Cap60 -CityLoop -PanSpeed 30 -ZoomSweep `
        -MaxSimulationPauseMs 100
}
