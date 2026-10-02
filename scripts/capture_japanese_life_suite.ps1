param([switch]$SkipBuild, [switch]$UiOnly, [string]$OutputDirectory = '')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if (!$OutputDirectory) {
    $OutputDirectory=Join-Path $root ('out/visual_review/captures/japanese-life/'+[DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ'))
}
$output=[IO.Path]::GetFullPath($OutputDirectory)
$allowed=[IO.Path]::GetFullPath((Join-Path $root 'out/visual_review'))+[IO.Path]::DirectorySeparatorChar
if (!$output.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase) -or
    (!$UiOnly -and (Test-Path -LiteralPath $output)) -or
    ($UiOnly -and !(Test-Path -LiteralPath (Join-Path $output 'comparison/capture-manifest.json')))) {
    throw 'Use a fresh output directory inside out/visual_review, or UiOnly on an existing scene capture.'
}
if (!$SkipBuild) { & (Join-Path $root 'build.bat') build; if($LASTEXITCODE) {throw 'web-ui-release build failed'} }
if (!$UiOnly) {New-Item -ItemType Directory -Path $output | Out-Null}
$source=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'capture_city_new200k.recipe.json') | ConvertFrom-Json
$combined=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'capture_city_new200k.recipe.json') | ConvertFrom-Json
$combined.recipe='japanese-life-fifty-items'
foreach($period in @(@{id='dusk';hour=17.25},@{id='night';hour=20.0},@{id='aerial';hour=14.0})) {
    $recipe=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'capture_city_new200k.recipe.json') | ConvertFrom-Json
    $recipe.recipe='japanese-life-'+$period.id
    if($period.id -eq 'aerial') {
        $recipe.shots=@($recipe.shots[1],$recipe.shots[3])
    } else {
        $recipe.shots=@($recipe.shots | Where-Object {$_.id -in @('01-residential-street','05-rail-crossing')})
    }
    foreach($shot in $recipe.shots) {
        $shot.hour=$period.hour
        $shot.id=$period.id+'-'+$shot.id
        $shot | Add-Member -NotePropertyName photo_dof -NotePropertyValue ($period.id -eq 'aerial')
    }
    $recipe.context='生活設備の視認性、夕夜の発光、列車、住宅/中層/遠景の階層を確認。内部機能を画像から断定しない。'
    $combined.shots+=@($recipe.shots)
}
# Keep rail and narrow-road assets readable in dedicated, real-city views.
# These follow the twelve reference views, allowing the active gates to settle.
$combined.shots+=@(
    [PSCustomObject]@{id='rail-life-day-closed';view='rail';hour=14.0;group='rail';camera=@{x=832;y=8;z=626;yaw_degrees=0;pitch_degrees=75;view_height=30}},
    [PSCustomObject]@{id='rail-life-night-closed';view='rail';hour=20.0;group='rail';camera=@{x=832;y=8;z=626;yaw_degrees=0;pitch_degrees=75;view_height=30}},
    [PSCustomObject]@{id='narrow-street-life';view='street';hour=14.0;group='housing';camera=@{x=752.4173204388347;y=4;z=508.28990015162856;yaw_degrees=16.124096509802598;pitch_degrees=83;view_height=20}}
)
$recipePath=Join-Path $output 'suite.recipe.json'
$combined | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 -LiteralPath $recipePath
if (!$UiOnly) { & (Join-Path $PSScriptRoot 'capture_city_new200k.ps1') -SkipBuild -RecipePath $recipePath -OutputDirectory (Join-Path $output 'comparison') }
$exe=Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
$hash=(Get-FileHash -LiteralPath $exe).Hash
$uiDirectory=Join-Path $output 'simulation'
New-Item -ItemType Directory -Path $uiDirectory | Out-Null
$manifest=@()
foreach($view in @('noise','land-price','traffic','utilities','selection-vehicle','selection-pedestrian','city-news')) {
    $image=Join-Path $uiDirectory ($view+'.png')
    $profile=Join-Path $uiDirectory ($view+'-profile')
    $previousLocal=$env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA=$profile
        $arguments=@('--play-city=new200k','--flat-terrain','--seed=200000','--time-of-day=14.0',
            ('--ui-screenshot="'+$image+'"'),('--ui-screenshot-view='+$view),'--ui-screenshot-delay-seconds=3',
            '--capture-x=795','--capture-z=610','--capture-height=110','--capture-yaw=4.85','--capture-pitch=0.85')
        $process=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $arguments -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $uiDirectory ($view+'.stdout.log')) `
            -RedirectStandardError (Join-Path $uiDirectory ($view+'.stderr.log'))
    } finally { $env:LOCALAPPDATA=$previousLocal }
    $started=[DateTime]::UtcNow
    while (!$process.WaitForExit(1000)) {
        if(([DateTime]::UtcNow-$started).TotalSeconds -gt 300) {
            $process.Kill();throw ('UI capture timed out: '+$view)
        }
    }
    $process.WaitForExit()
    if($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $image)) {throw ('UI capture failed: '+$view)}
    if((Get-FileHash -LiteralPath $exe).Hash -ne $hash) {throw 'Executable changed during capture'}
    $manifest+=@{view=$view;image=$image;sha256=(Get-FileHash -LiteralPath $image).Hash;arguments=$arguments;executable_sha256=$hash;build_preset='web-ui-release'}
    Write-Output ('[Japanese life] UI captured: '+$view)
}
$manifest | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $uiDirectory 'capture-manifest.json')
$gallery=@('<!doctype html><meta charset="utf-8"><title>日本の街・50項目改善</title>',
    '<style>body{background:#171e25;color:#edf3f6;font:16px sans-serif;margin:24px}img{width:100%;max-width:1920px}figure{margin:32px 0}a{color:#80cbdf}.pair{display:grid;grid-template-columns:1fr 1fr;gap:12px}.pair figure{margin:8px 0}h2{margin-top:48px}p{line-height:1.7}@media(max-width:850px){.pair{grid-template-columns:1fr}}</style>',
    '<h1>日本の街・生活感とシミュレーション</h1><p>web-ui-release。元6構図＋夕景・夜景・被写界深度付き俯瞰＋都市データ・対象情報。撮影条件と実行ファイルのハッシュは各capture-manifestに記録。</p>')
if (Test-Path -LiteralPath (Join-Path $output 'audit.html')) {
    $gallery+='<p><a href="audit.html">50項目の実装・不足一覧</a>。機能の存在と画像での視認性を別々に記録しています。</p>'
}
$gallery+='<h2>元画像との比較</h2>'
foreach($shot in $source.shots) {
    $before='../../new200k/20261002T123901Z-50ad8747/'+$shot.id+'.png'
    $after='comparison/'+$shot.id+'.png'
    $gallery+='<h3>'+[Net.WebUtility]::HtmlEncode($shot.id)+'</h3><div class="pair"><figure><figcaption>元画像</figcaption><a href="'+$before+'"><img loading="lazy" src="'+$before+'"></a></figure><figure><figcaption>変更後・同じカメラ</figcaption><a href="'+$after+'"><img loading="lazy" src="'+$after+'"></a></figure></div>'
}
$gallery+='<h2>夕景・夜景・俯瞰・シミュレーション</h2>'
foreach($directory in @('comparison','simulation')) {
    foreach($file in Get-ChildItem -LiteralPath (Join-Path $output $directory) -Filter '*.png' -File) {
        if($directory -eq 'comparison' -and $file.BaseName -in @($source.shots.id)) {continue}
        $relative=$directory+'/'+$file.Name
        $gallery+='<figure><figcaption>'+[Net.WebUtility]::HtmlEncode($relative)+'</figcaption><a href="'+$relative+'"><img loading="lazy" src="'+$relative+'"></a></figure>'
    }
}
$gallery | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'index.html')
Write-Output ('Japanese life suite: '+$output)
