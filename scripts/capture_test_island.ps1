param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [string[]]$Features,                       # default: all
    [ValidateRange(0,24)][double]$Hour=10,
    [ValidateSet('clear','rain')][string]$Weather='clear',
    [double]$Height=220, [double]$Pitch=1.0, [double]$Yaw=0.8,
    [switch]$Regenerate
)
# Captures every feature of the synthetic test island (mountain, gorge, cliff,
# beach, marsh, lagoon, ...) with the same camera, then tiles a contact sheet.
# The island is a replacement 1:1 DEM: see scripts/generate_test_island.py.
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$dem=Join-Path $repo 'out/test_island/test_island.mjp'
$marks=Join-Path $repo 'out/test_island/test_island_bookmarks.json'
if($Regenerate -or !(Test-Path $dem) -or !(Test-Path $marks)) { & python3 (Join-Path $PSScriptRoot 'generate_test_island.py'); if($LASTEXITCODE){throw 'island generation failed'} }
$meta=Get-Content -Raw $marks | ConvertFrom-Json
$out=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($OutputRoot)){$OutputRoot}else{Join-Path $repo $OutputRoot}))
New-Item -ItemType Directory -Path $out -Force | Out-Null
# Per-feature overrides (a cliff wants a low, side-on view; the sea a grazing one).
$view=@{
    west_cliff=@{h=140;p=1.25;y=0.0}; south_beach=@{h=110;p=1.2;y=1.57}; sea_stacks=@{h=160;p=1.3;y=0.4}
    mountain=@{h=700;p=1.15;y=0.6}; gorge=@{h=160;p=1.1;y=0.5}; marsh=@{h=90;p=1.15;y=0.8}; lagoon=@{h=240;p=1.1;y=0.3}
    interior=@{h=40;p=1.3;y=0.8}
}
$names=if($Features){$Features}else{@($meta.features.PSObject.Properties.Name)}
$shots=@()
foreach($name in $names) {
    $f=$meta.features.$name; if(-not $f){ throw "unknown feature $name" }
    $v=@{h=$Height;p=$Pitch;y=$Yaw}; if($view.ContainsKey($name)){ $v=$view[$name] }
    $dest=Join-Path $out $name
    if(Test-Path $dest){ Remove-Item -Recurse -Force $dest }
    & (Join-Path $PSScriptRoot 'measure_saved_city.ps1') -FreshTerrain japan-full -JapanDem $dem -OutputRoot $dest `
        -CameraX $f.x -CameraZ $f.z -CameraHeight $v.h -CameraPitch $v.p -CameraYaw $v.y -CameraTarget $f.ground `
        -Hour $Hour -Weather $Weather -SceneCapture -NoUiPreview -Paused -Seconds 40 -WarmupFrames 900 | Out-Null
    $shots+=@{name=$name;bmp=(Join-Path $dest 'result.txt.scene.bmp')}
}
$json=($shots | ForEach-Object { "{0}|{1}" -f $_.name,$_.bmp }) -join "`n"
$list=Join-Path $out 'shots.txt'; Set-Content -LiteralPath $list -Value $json -Encoding utf8
& python3 -c @"
import sys
from PIL import Image, ImageDraw
rows=[l.split('|') for l in open(sys.argv[1],encoding='utf-8').read().splitlines() if l.strip()]
cols=3; w,h=640,360
sheet=Image.new('RGB',(cols*w,((len(rows)+cols-1)//cols)*h))
for i,(name,path) in enumerate(rows):
    try: im=Image.open(path).convert('RGB').resize((w,h))
    except Exception: im=Image.new('RGB',(w,h),(60,0,0))
    ImageDraw.Draw(im).text((8,6),name,fill=(255,255,255))
    sheet.paste(im,((i%cols)*w,(i//cols)*h))
sheet.save(sys.argv[2],quality=88)
"@ $list (Join-Path $out 'sheet.jpg')
Write-Output "sheet: $(Join-Path $out 'sheet.jpg')"
