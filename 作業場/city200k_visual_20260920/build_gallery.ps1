param(
    [Parameter(Mandatory = $true)]
    [string]$CandidateDirectory,
    [string]$BaselineDirectory = 'out/city200k-visual-20260920/baseline',
    [string]$OutputFile = '作業場/city200k_visual_20260920/index.html',
    [string]$CandidateLabel = '未承認候補',
    [ValidateSet('default', 'cinematic')]
    [string]$Mode = 'default',
    [int]$BaselineFrame = 12,
    [int]$CandidateFrame = 120
)

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath '.').Path
$baseline = (Resolve-Path -LiteralPath $BaselineDirectory).Path
$candidate = (Resolve-Path -LiteralPath $CandidateDirectory).Path
$output = [System.IO.Path]::GetFullPath((Join-Path $workspace $OutputFile))

if ($baseline -eq $candidate) { throw 'BaselineDirectory and CandidateDirectory must differ.' }
if (-not (Test-Path -LiteralPath (Join-Path $baseline 'capture-manifest.json'))) {
    throw "baseline capture-manifest.json is missing: $baseline"
}
if (-not (Test-Path -LiteralPath (Join-Path $candidate 'capture-manifest.json'))) {
    throw "candidate capture-manifest.json is missing: $candidate"
}

$baselineManifest = Get-Content -Raw -LiteralPath (Join-Path $baseline 'capture-manifest.json') | ConvertFrom-Json
$candidateManifest = Get-Content -Raw -LiteralPath (Join-Path $candidate 'capture-manifest.json') | ConvertFrom-Json
$candidateCinematic = [bool]$candidateManifest.cinematic
if (($Mode -eq 'cinematic') -ne $candidateCinematic) {
    throw "Mode '$Mode' does not match candidate manifest cinematic=$candidateCinematic"
}

$names = Get-ChildItem -LiteralPath $baseline -File -Filter 'city200k-*.png' |
    Select-Object -ExpandProperty Name | Where-Object { Test-Path -LiteralPath (Join-Path $candidate $_) } | Sort-Object
if ($names.Count -eq 0) { throw 'No matching baseline/candidate PNG pairs were found.' }

function RelativeUri([string]$fromFile, [string]$toFile) {
    $from = [Uri]::new(([System.IO.Path]::GetDirectoryName($fromFile).TrimEnd('\') + '\'))
    $to = [Uri]::new($toFile)
    return [Uri]::UnescapeDataString($from.MakeRelativeUri($to).ToString())
}

$cards = foreach ($name in $names) {
    $before = [System.Net.WebUtility]::HtmlEncode((RelativeUri $output (Join-Path $baseline $name)))
    $after = [System.Net.WebUtility]::HtmlEncode((RelativeUri $output (Join-Path $candidate $name)))
    $title = [System.Net.WebUtility]::HtmlEncode($name)
    "<article><h2>$title</h2><div class=`"pair`"><figure><img src=`"$before`" alt=`"baseline $title`"><figcaption>baseline / frame $BaselineFrame</figcaption></figure><figure><img src=`"$after`" alt=`"candidate $title`"><figcaption>$([System.Net.WebUtility]::HtmlEncode($CandidateLabel)) / frame $CandidateFrame</figcaption></figure></div></article>"
}

$modeText = [System.Net.WebUtility]::HtmlEncode($Mode)
$candidateText = [System.Net.WebUtility]::HtmlEncode($CandidateLabel)
$html = @"
<!doctype html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Metroplex 200K visual comparison</title>
<style>body{font-family:system-ui,"Yu Gothic UI",sans-serif;margin:0;background:#111820;color:#eef4f7}header{padding:24px 3vw;background:#1c2933}main{padding:24px 3vw;display:grid;gap:24px}article{border:1px solid #40515d;background:#18242d;padding:16px}h1,h2{margin-top:0}.warning{color:#ffd38a}.pair{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px}figure{margin:0}img{display:block;width:100%;height:auto;background:#0a0f13}figcaption{padding-top:8px;color:#b9c8d0}@media(max-width:800px){.pair{grid-template-columns:1fr}}</style>
<header><h1>20万人都市 比較準備</h1><p class="warning">候補は未承認です。このHTMLは最終afterを選定しません。</p><p>mode: $modeText / before: baseline frame $BaselineFrame / after: $candidateText frame $CandidateFrame。frame差を含む目視比較であり、厳密なピクセル回帰ではありません。</p></header>
<main>$($cards -join "`n")</main></html>
"@

$parent = Split-Path -Parent $output
New-Item -ItemType Directory -Force -Path $parent | Out-Null
[System.IO.File]::WriteAllText($output, $html, [System.Text.UTF8Encoding]::new($false))
Write-Output "Wrote $output with $($names.Count) image pairs. Candidate remains unapproved."
