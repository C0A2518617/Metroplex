param(
    [Parameter(Mandatory = $true)]
    [string]$SourceRoot,
    [string]$OutputRoot = "assets_source/audio"
)

$ErrorActionPreference = "Stop"
$source = (Resolve-Path -LiteralPath $SourceRoot).Path
$output = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) $OutputRoot))
$ffmpeg = Get-Command ffmpeg -ErrorAction Stop
$ambientSource = Join-Path $source "ambient"
if (-not (Test-Path -LiteralPath $ambientSource -PathType Container)) {
    $ambientSource = Join-Path $source "環境"
}

$ambient = [ordered]@{
    "カラスが鳴く夕方.mp3" = "crows_evening.wav"
    "シーンと静まり返る教室.mp3" = "quiet_classroom.wav"
    "スズメが鳴く朝.mp3" = "sparrows_morning.wav"
    "雨が降る1.mp3" = "rain.wav"
    "駅改札口.mp3" = "station_gates.wav"
    "夏の山1.mp3" = "summer_mountain.wav"
    "夏の田舎の夜.mp3" = "rural_summer_night.wav"
    "夏の田舎道.mp3" = "rural_summer_road.wav"
    "海岸1.mp3" = "coast_calm_1.wav"
    "海岸4.mp3" = "coast_calm_4.wav"
    "街の道路.mp3" = "city_road.wav"
    "閑静な住宅街1.mp3" = "quiet_residential.wav"
    "休日でごった返す駅構内.mp3" = "crowded_station.wav"
    "公園1.mp3" = "park.wav"
    "工業地帯.mp3" = "industrial.wav"
    "高校のグラウンド.mp3" = "school_ground.wav"
    "高校の教室.mp3" = "school_classroom.wav"
    "春の山.mp3" = "spring_mountain.wav"
    "吹雪.mp3" = "blizzard.wav"
    "水のしたたる洞窟.mp3" = "dripping_cave.wav"
    "大都会.mp3" = "metropolis.wav"
    "地下通路.mp3" = "underground_passage.wav"
    "風が吹く1.mp3" = "wind.wav"
    "夜の繁華街.mp3" = "nightlife.wav"
    "嵐の海.mp3" = "stormy_sea.wav"
}

$ambientOutput = Join-Path $output "ambient"
$effectsOutput = Join-Path $output "sfx"
New-Item -ItemType Directory -Force -Path $ambientOutput, $effectsOutput | Out-Null

foreach ($entry in $ambient.GetEnumerator()) {
    $input = Join-Path $ambientSource $entry.Key
    $destination = Join-Path $ambientOutput $entry.Value
    if (-not (Test-Path -LiteralPath $input -PathType Leaf)) {
        throw "Missing ambient source: $input"
    }
    & $ffmpeg.Source -y -v error -i $input -af "loudnorm=I=-28:TP=-3:LRA=14" `
        -ar 48000 -ac 2 -c:a adpcm_ms -block_size 512 -b:a 393216 $destination
    if ($LASTEXITCODE -ne 0) { throw "ffmpeg failed: $input" }
}

$generator = Join-Path $PSScriptRoot 'generate_project_sfx.py'
& python3 $generator --output $effectsOutput
if ($LASTEXITCODE -ne 0) { throw "Project SFX generation failed: $generator" }

Write-Output "Prepared $($ambient.Count) ambient loops and 9 project-owned effects in $output"
