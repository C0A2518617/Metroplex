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
$effectsSource = Join-Path $source "sfx"
if (-not (Test-Path -LiteralPath $ambientSource -PathType Container)) {
    $ambientSource = Join-Path $source "環境"
}
if (-not (Test-Path -LiteralPath $effectsSource -PathType Container)) {
    $effectsSource = Join-Path $source "効果音"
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

$effects = [ordered]@{
    "click.mp3" = "click.wav"
    "error.mp3" = "error.wav"
    "trainEruption.mp3" = "train_eruption.wav"
    "trainKlaxon.mp3" = "train_klaxon.wav"
    "warning.mp3" = "warning.wav"
    "level_crossing_original.wav" = "level_crossing.wav"
    "rail_joint_fujikawa_original.wav" = "train_rail_joint.wav"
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

foreach ($entry in $effects.GetEnumerator()) {
    $input = Join-Path $effectsSource $entry.Key
    $destination = Join-Path $effectsOutput $entry.Value
    if (-not (Test-Path -LiteralPath $input -PathType Leaf)) {
        throw "Missing effect source: $input"
    }
    if ($entry.Value -eq "level_crossing.wav") {
        # The supplied source is one warning pulse. Shape both ends and pad it
        # to a stable 650 ms cadence so infinite XAudio2 playback has no seam click.
        & $ffmpeg.Source -y -v error -i $input `
            -af "highpass=f=120,lowpass=f=8500,loudnorm=I=-20:TP=-3:LRA=8,afade=t=in:st=0:d=0.008,afade=t=out:st=0.425:d=0.038,apad=pad_dur=0.187" `
            -t 0.650 -ar 48000 -ac 1 -c:a pcm_s16le $destination
    } elseif ($entry.Value -eq "train_rail_joint.wav") {
        # Preserve the supplied cab-recording impact and a short tail of its
        # body roar.  The runtime repeats this 420 ms grain according to train
        # speed; silent shaped ends prevent the grain boundary from clicking.
        & $ffmpeg.Source -y -v error -i $input `
            -af "pan=mono|c0=0.62*c0+0.38*c1,highpass=f=48,lowpass=f=3600,loudnorm=I=-20:TP=-3:LRA=7,afade=t=in:st=0:d=0.004,afade=t=out:st=0.350:d=0.066,apad=pad_dur=0.004" `
            -t 0.420 -ar 48000 -ac 1 -c:a pcm_s16le $destination
    } else {
        & $ffmpeg.Source -y -v error -i $input -af "loudnorm=I=-20:TP=-2:LRA=8" `
            -ar 48000 -ac 1 -c:a pcm_s16le $destination
    }
    if ($LASTEXITCODE -ne 0) { throw "ffmpeg failed: $input" }
}

$runningSource = Join-Path $effectsSource "train_running_fujikawa_original.wav"
if (-not (Test-Path -LiteralPath $runningSource -PathType Leaf)) {
    throw "Missing long train-running source: $runningSource"
}
$runningDestination = Join-Path $effectsOutput "train_running_bed.wav"
$bridgeDestination = Join-Path $effectsOutput "train_bridge_bed.wav"

# The long recording contains ordinary running and two substantially louder
# bridge passages. Build independently seamless beds: normal rail must not
# acquire bridge resonance just because the source timeline reached that part.
& $ffmpeg.Source -y -v error -i $runningSource -filter_complex `
    "[0:a]pan=mono|c0=0.55*c0+0.45*c1,atrim=start=1.5:end=15.5,asetpts=PTS-STARTPTS[n0];[0:a]pan=mono|c0=0.55*c0+0.45*c1,atrim=start=50:end=72,asetpts=PTS-STARTPTS[n1];[n0][n1]acrossfade=d=1.5:c1=tri:c2=tri,highpass=f=45,lowpass=f=4800,acompressor=threshold=0.08:ratio=2.5:attack=15:release=180,loudnorm=I=-23:TP=-4:LRA=6[base];[base]asplit=3[h][m][t];[h]atrim=start=0:end=1,asetpts=PTS-STARTPTS[head];[m]atrim=start=1:end=33.5,asetpts=PTS-STARTPTS[mid];[t]atrim=start=33.5:end=34.5,asetpts=PTS-STARTPTS[tail];[tail][head]acrossfade=d=1:c1=tri:c2=tri[wrap];[wrap][mid]concat=n=2:v=0:a=1,afade=t=in:st=0:d=0.012,afade=t=out:st=32.488:d=0.012[out]" `
    -map "[out]" -ar 48000 -ac 1 -c:a pcm_s16le $runningDestination
if ($LASTEXITCODE -ne 0) { throw "ffmpeg failed: $runningSource (normal bed)" }

& $ffmpeg.Source -y -v error -i $runningSource -filter_complex `
    "[0:a]pan=mono|c0=0.55*c0+0.45*c1,atrim=start=17:end=26,asetpts=PTS-STARTPTS[b0];[0:a]pan=mono|c0=0.55*c0+0.45*c1,atrim=start=34:end=47.5,asetpts=PTS-STARTPTS[b1];[b0][b1]acrossfade=d=1.5:c1=tri:c2=tri,highpass=f=42,lowpass=f=5200,acompressor=threshold=0.09:ratio=3:attack=12:release=220,loudnorm=I=-23:TP=-4:LRA=7[base];[base]asplit=3[h][m][t];[h]atrim=start=0:end=1,asetpts=PTS-STARTPTS[head];[m]atrim=start=1:end=20,asetpts=PTS-STARTPTS[mid];[t]atrim=start=20:end=21,asetpts=PTS-STARTPTS[tail];[tail][head]acrossfade=d=1:c1=tri:c2=tri[wrap];[wrap][mid]concat=n=2:v=0:a=1,afade=t=in:st=0:d=0.012,afade=t=out:st=18.988:d=0.012[out]" `
    -map "[out]" -ar 48000 -ac 1 -c:a pcm_s16le $bridgeDestination
if ($LASTEXITCODE -ne 0) { throw "ffmpeg failed: $runningSource (bridge bed)" }

Write-Output "Prepared $($ambient.Count) ambient loops, $($effects.Count) effects, and 2 train beds in $output"
