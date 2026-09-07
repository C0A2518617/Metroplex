param([string]$SourceSave='out/abiko_1408_acceptance/source.mplxsave', [string]$OutputRoot='out/abiko_rail_timing')
$ErrorActionPreference='Stop'
$source=(Resolve-Path -LiteralPath $SourceSave).Path
$hash=(Get-FileHash -LiteralPath $source).Hash
$root=[IO.Path]::GetFullPath($OutputRoot)
New-Item -ItemType Directory -Path $root -Force | Out-Null
$copy=Join-Path $root 'source.mplxsave'
if ($source -eq $copy) {throw 'Separate source required'}
Copy-Item -LiteralPath $source -Destination $copy
$exe=(Resolve-Path 'build/web-ui-release/bin/metroplex.exe').Path
$jobs=@()
foreach ($sets in @(1,2,3)) {
  $profile=Join-Path $root "sets_$sets"
  $prior=$env:LOCALAPPDATA
  try {
    $env:LOCALAPPDATA=$profile
    $args=@('--smoke-test', ('--city-soak-source="'+$copy+'"'), '--city-soak-months=6', "--city-soak-trainsets=$sets")
    $process=Start-Process -FilePath $exe -ArgumentList $args -WindowStyle Hidden -PassThru
    $jobs+= [pscustomobject]@{Sets=$sets; Process=$process; Profile=$profile}
  } finally {$env:LOCALAPPDATA=$prior}
}
foreach ($job in $jobs) {
  $job.Process.WaitForExit()
  if ($job.Process.ExitCode -ne 0) {throw "Failed $($job.Sets): exit $($job.Process.ExitCode)"}
  $rows=Import-Csv (Join-Path $job.Profile 'Metroplex/logs/city_soak.csv')
  $row=$rows[-1]
  $row | Add-Member -NotePropertyName trainsets -NotePropertyValue $job.Sets
  $row | ConvertTo-Json -Compress
  foreach ($r in $rows) {
    foreach ($field in @('frequency','capacity','riders','cash','max_road_vc')) {
      $value=[double]::Parse($r.$field,[Globalization.CultureInfo]::InvariantCulture)
      if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) {throw "Nonfinite $field"}
    }
  }
}
if ((Get-FileHash -LiteralPath $source).Hash -ne $hash) {throw 'Source modified'}
Write-Output "PASS original preserved: $hash"
