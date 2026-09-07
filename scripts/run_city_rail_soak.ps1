param(
    [Parameter(Mandatory=$true)][string]$SourceSave,
    [string]$OutputRoot = 'out/p110_abiko_months'
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
$sourcePath = (Resolve-Path -LiteralPath $SourceSave).Path
$testRoot = [IO.Path]::GetFullPath((Join-Path $repoRoot $OutputRoot))
New-Item -ItemType Directory -Path $testRoot -Force | Out-Null
$copyPath = Join-Path $testRoot 'source.mplxsave'
if ($sourcePath -eq $copyPath) { throw 'Source must be outside the test output.' }
$sourceHash = (Get-FileHash -LiteralPath $sourcePath).Hash
Copy-Item -LiteralPath $sourcePath -Destination $copyPath
$executable = Join-Path $repoRoot 'build/web-ui-release/bin/metroplex.exe'
function Start-Soak([string]$Name, [string]$Save, [int]$Months, [bool]$Suspended) {
    $profile = Join-Path $testRoot $Name
    $oldLocalData = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $arguments = @('--smoke-test', ('--city-soak-source="' + $Save + '"'), ('--city-soak-months=' + $Months))
        if ($Suspended) { $arguments += '--city-soak-suspended' }
        $process = Start-Process -FilePath $executable -ArgumentList $arguments -WindowStyle Hidden -PassThru
        return [PSCustomObject]@{ Name=$Name; Process=$process; Profile=$profile }
    } finally { $env:LOCALAPPDATA = $oldLocalData }
}
$jobs = @(
    (Start-Soak 'active' $copyPath 6 $false),
    (Start-Soak 'suspended' $copyPath 6 $true),
    (Start-Soak 'checkpoint' $copyPath 3 $false),
    (Start-Soak 'repeat' $copyPath 6 $false)
)
foreach ($job in $jobs) {
    $job.Process.WaitForExit()
    Write-Output "$($job.Name): exit=$($job.Process.ExitCode)"
    if ($job.Process.ExitCode -ne 0) { throw "Soak failed: $($job.Name); see $($job.Profile)" }
}
$checkpoint = Get-ChildItem -LiteralPath (Join-Path $testRoot 'checkpoint/Metroplex/saves') -Recurse -Filter 'city.mplxsave' | Select-Object -First 1
if (!$checkpoint) { throw 'Checkpoint was not written.' }
$resumed = Start-Soak 'resumed' $checkpoint.FullName 3 $false
$resumed.Process.WaitForExit()
Write-Output "resumed: exit=$($resumed.Process.ExitCode)"
if ($resumed.Process.ExitCode -ne 0) { throw 'Resume failed.' }
if ((Get-FileHash -LiteralPath $sourcePath).Hash -ne $sourceHash) { throw 'Original save changed.' }
foreach ($name in @('active','suspended','checkpoint','resumed','repeat')) {
    Write-Output $name
    Import-Csv (Join-Path $testRoot "$name/Metroplex/logs/city_soak.csv") | Select-Object -Last 1 | ConvertTo-Json -Compress
}

$baseline = Import-Csv (Join-Path $testRoot 'active/Metroplex/logs/city_soak.csv') | Select-Object -Last 1
foreach ($name in @('repeat','resumed')) {
    $candidate = Import-Csv (Join-Path $testRoot "$name/Metroplex/logs/city_soak.csv") | Select-Object -Last 1
    foreach ($property in $baseline.PSObject.Properties.Name) {
        $a = [double]::Parse($baseline.$property, [Globalization.CultureInfo]::InvariantCulture)
        $b = [double]::Parse($candidate.$property, [Globalization.CultureInfo]::InvariantCulture)
        if ([double]::IsNaN($a) -or [double]::IsInfinity($a) -or [double]::IsNaN($b) -or [double]::IsInfinity($b) -or [Math]::Abs($a-$b) -gt 1e-8) {
            throw "Continuation/repeat mismatch: $name $property ($a versus $b)"
        }
    }
}
$suspendedRows = Import-Csv (Join-Path $testRoot 'suspended/Metroplex/logs/city_soak.csv')
foreach ($row in $suspendedRows) {
    if ([double]$row.riders -ne 0 -or [double]$row.fares -ne 0) { throw 'Suspended railway generated riders/fares.' }
}
Write-Output 'PASS: repeat and resume agree within 1e-8; suspended riders/fares remain zero; original preserved.'
