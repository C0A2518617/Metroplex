param(
    [string]$OutputDirectory = 'build/web-ui-release/tamagawa100k',
    [switch]$SkipBuild,
    [string[]]$Views = @('street','rooftops','hero'),
    [double]$Hour = 17.1,
    [string[]]$CameraArguments = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
New-Item -ItemType Directory -Force -Path $output | Out-Null
if (-not $SkipBuild) {
    & "$root/build.bat" build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed' }
}
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
foreach ($view in $Views) {
    $hourText = $Hour.ToString('0.00',[Globalization.CultureInfo]::InvariantCulture)
    $image = Join-Path $output "tamagawa100k-$view-$hourText.bmp"
    $save = Join-Path $output 'tamagawa100k.city'
    $arguments = @('--play-city=100000','--flat-terrain',
        "--time-of-day=$hourText", "--play-city-capture-view=$view",
        "--play-city-capture=`"$image`"", "--play-city-save=`"$save`"") + $CameraArguments
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
        -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(120000)) { throw "Capture timed out: $view (PID $($process.Id))" }
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $image)) {
        throw "Capture failed: $view, exit $($process.ExitCode)"
    }
    Write-Output "$view : $image"
}
