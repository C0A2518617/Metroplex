param(
    [string]$OutputDirectory = '',
    [UInt64]$Seed = 200000,
    [ValidateRange(12,600)][int]$PrepareFrames = 120,
    [switch]$Cinematic,
    [switch]$PlanOnly
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$reviewRoot = [IO.Path]::GetFullPath((Join-Path $root 'out/visual_review'))
if (!$OutputDirectory) {
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
    $OutputDirectory = "out/visual_review/captures/visual24/$stamp-$([Guid]::NewGuid().ToString('N').Substring(0,8))"
}
$output = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($OutputDirectory)) { $OutputDirectory } else { Join-Path $root $OutputDirectory }))
if (!$output.StartsWith($reviewRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Visual capture output must be inside out/visual_review.'
}
$views = @('overview','station','residential','industrial','rail','hero','street','rooftops')
$phases = @(
    @{ Name='day'; Hour=13.5 },
    @{ Name='evening'; Hour=18.25 },
    @{ Name='night'; Hour=21.0 }
)
$plan = [ordered]@{
    recipe='visual24'; build='web-ui-release'; advisory=$true
    output=$output; seed=$Seed; prepare_frames=$PrepareFrames
    views=$views; phases=$phases; expected_images=24
    capture_script='scripts/capture_city_200k.ps1'
}
if ($PlanOnly) { $plan | ConvertTo-Json -Depth 6; exit 0 }
if (Test-Path -LiteralPath $output) { throw 'Use a fresh output directory.' }
New-Item -ItemType Directory -Path $output | Out-Null
$captures = @()
foreach ($phase in $phases) {
    $directory = Join-Path $output $phase.Name
    # The existing capture script resolves its output relative to the repo.
    $relativeDirectory = $directory.Substring($root.Length + 1)
    $parameters = @{
        OutputDirectory=$relativeDirectory; Views=$views; DayHour=$phase.Hour
        Seed=$Seed; PrepareFrames=$PrepareFrames; Cinematic=$Cinematic
    }
    & (Join-Path $PSScriptRoot 'capture_city_200k.ps1') @parameters
    $manifest = Get-Content -Raw -LiteralPath (Join-Path $directory 'capture-manifest.json') | ConvertFrom-Json
    foreach ($capture in $manifest.captures) {
        if (!(Test-Path -LiteralPath $capture.png)) { throw "Missing PNG: $($capture.png)" }
        $captures += [ordered]@{ phase=$phase.Name; capture=$capture }
    }
}
if ($captures.Count -ne 24) { throw "Expected 24 PNG captures, got $($captures.Count)" }
$plan['captures'] = $captures
$plan['note'] = 'Fixed inputs for human or advisory API review. No subjective pass/fail. Readback timings are not play-performance measurements.'
$plan | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $output 'visual24-manifest.json') -Encoding utf8
Write-Output "Visual24: wrote 24 PNG images and metadata under $output"
