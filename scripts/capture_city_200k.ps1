param(
    [ValidateSet('200000','new200k')][string]$City = '200000',
    [string]$OutputDirectory = 'out/city200k-visual-20260920/baseline',
    [string[]]$Views = @('street','rooftops','hero'),
    [double]$DayHour = 13.5,
    [switch]$IncludeEvening,
    [double]$EveningHour = 18.25,
    [UInt64]$Seed = 200000,
    [switch]$Cinematic,
    [switch]$MetropolitanDistricts,
    [ValidateRange(12,600)][int]$PrepareFrames = 120,
    [ValidateSet('none','stages','depth')][string]$TerrainDebug = 'none',
    [string[]]$ExtraArguments = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
$exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
$probe = Join-Path $root 'build/web-ui-release/bin/metroplex_shipping_probe.exe'
if (!(Test-Path -LiteralPath $exe)) { throw "Missing required web-ui-release executable: $exe" }
if (!(Test-Path -LiteralPath $probe)) { throw "Missing shipping probe: $probe" }
New-Item -ItemType Directory -Force -Path $output | Out-Null

$captures = @()
$jobs = @()
foreach ($view in $Views) { $jobs += [pscustomobject]@{ View=$view; Hour=$DayHour; Lighting='day' } }
if ($IncludeEvening) { $jobs += [pscustomobject]@{ View='hero'; Hour=$EveningHour; Lighting='evening' } }

foreach ($job in $jobs) {
    $hourText = $job.Hour.ToString('0.00',[Globalization.CultureInfo]::InvariantCulture)
    $stem = "city200k-$($job.View)-$($job.Lighting)-$hourText"
    $bmp = Join-Path $output ($stem + '.bmp')
    $png = Join-Path $output ($stem + '.png')
    $save = Join-Path $output 'city200k.city'
    $profile = Join-Path $output ('profile-' + $job.View + '-' + $job.Lighting)
    New-Item -ItemType Directory -Force -Path $profile | Out-Null
    $stdout = Join-Path $output ($stem + '-stdout.log')
    $stderr = Join-Path $output ($stem + '-stderr.log')
    $arguments = @("--play-city=$City",'--flat-terrain',"--seed=$Seed",
        "--time-of-day=$hourText", "--play-city-capture-view=$($job.View)",
        "--play-city-capture-frame=$PrepareFrames",
        ('--play-city-capture="' + $bmp + '"'), ('--play-city-save="' + $save + '"'))
    if ($Cinematic) { $arguments += '--cinematic' }
    if ($MetropolitanDistricts) { $arguments += '--metropolitan-districts' }
    if ($TerrainDebug -ne 'none') { $arguments += "--terrain-debug=$TerrainDebug" }
    $arguments += $ExtraArguments
    $previousLocal = $env:LOCALAPPDATA
    $started = Get-Date
    try {
        $env:LOCALAPPDATA = $profile
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    } finally { $env:LOCALAPPDATA = $previousLocal }
    $null = $process.Handle
    if (!$process.WaitForExit(180000)) { $process.Kill(); throw "Capture timed out: $($job.View)" }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $bmp)) {
        throw "Capture failed: $($job.View), exit $($process.ExitCode). See $stderr"
    }
    Add-Type -AssemblyName System.Drawing
    $sourceImage = [Drawing.Image]::FromFile($bmp)
    try { $sourceImage.Save($png,[Drawing.Imaging.ImageFormat]::Png) } finally { $sourceImage.Dispose() }
    Remove-Item -LiteralPath $bmp
    $gameLog = Join-Path $profile 'Metroplex/logs/metroplex.log'
    if (Test-Path -LiteralPath $gameLog) {
        Copy-Item -LiteralPath $gameLog -Destination (Join-Path $output ($stem + '-metroplex.log')) -Force
    }
    $captures += [ordered]@{
        view=$job.View; lighting=$job.Lighting; hour=$job.Hour; seed=$Seed
        cinematic=[bool]$Cinematic; prepare_frames=$PrepareFrames; terrain_debug=$TerrainDebug
        elapsed_seconds=[Math]::Round(((Get-Date)-$started).TotalSeconds,3)
        png=$png; png_sha256=(Get-FileHash -LiteralPath $png -Algorithm SHA256).Hash
        arguments=$arguments
    }
    Write-Output "$($job.View) $($job.Lighting): $png"
}

$inspection = Join-Path $output 'city200k-save-inspection.txt'
& $probe inspect-city (Join-Path $output 'city200k.city') 2>&1 | Set-Content -LiteralPath $inspection -Encoding utf8
if ($LASTEXITCODE -ne 0) { throw "Saved city inspection failed: $LASTEXITCODE" }
$shaderHashes = [ordered]@{}
Get-ChildItem -LiteralPath (Join-Path (Split-Path $exe) 'shaders') -Filter '*.cso' |
    Sort-Object Name | ForEach-Object {
        $shaderHashes[$_.Name] = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
    }
@{
    requested_population=200000; city=$City; seed=$Seed; build='web-ui-release'
    cinematic=[bool]$Cinematic; prepare_frames=$PrepareFrames; terrain_debug=$TerrainDebug
    executable=$exe; executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    shader_sha256=$shaderHashes
    executable_last_write=(Get-Item -LiteralPath $exe).LastWriteTime.ToString('o')
    save=(Join-Path $output 'city200k.city'); save_inspection=$inspection
    captures=$captures; created=(Get-Date).ToString('o')
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $output 'capture-manifest.json') -Encoding utf8
