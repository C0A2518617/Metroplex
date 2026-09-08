param([string]$OutputDirectory='build/japan-streetscape-final')
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$exe=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
& "$PSScriptRoot/capture_model_quality.ps1" -OutputDirectory $OutputDirectory -Kinds streetscape,business,industrial -Hours 12,0
& "$PSScriptRoot/capture_model_quality.ps1" -OutputDirectory $OutputDirectory -Kinds utility -Indices 3,5,6 -Hours 12,0
foreach($index in @(0,1,2)) { foreach($hour in @(12,0)) {
 $destination=Join-Path $repo "$OutputDirectory/streetscape-close-$index-$hour"
 $arguments=@("--asset-utility-capture=`"$destination`"",'--quality-kind=streetscape',"--quality-index=$index",'--quality-close',"--time-of-day=$hour")
 $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -Wait
 if($process.ExitCode -ne 0) {throw "Close capture failed: $index / $hour"}
 Write-Output "close $index $hour OK"
}}
foreach($view in @('rail','residential')) { foreach($hour in @(12,0)) {
 $destination=Join-Path $repo "$OutputDirectory/city-$view-$hour.bmp"
 $arguments=@('--play-city=50000','--flat-terrain',"--time-of-day=$hour","--play-city-capture-view=$view","--play-city-capture=`"$destination`"")
 $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -Wait
 if($process.ExitCode -ne 0) {throw "City capture failed: $view / $hour"}
 Write-Output "city $view $hour OK"
}}
