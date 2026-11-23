param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [string]$Save,                         # a 1:1 Japan save, or use -JapanDem with the test island
    [string]$JapanDem,
    [ValidateSet('','japan','japan-full')][string]$FreshTerrain='',   # miniature or 1:1 Japan without a save
    [double]$CameraX=-9000, [double]$CameraZ=6000, [double]$CameraHeight=160,
    [double]$CameraPitch=1.1, [double]$CameraYaw=0.8, [double]$CameraTarget=5,
    [double]$Hour=10,
    [string[]]$EnvToggles=@()              # e.g. METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL=0 ; one final capture per toggle
)
# Seam metric for the resident-page / overview boundary: captures the representation
# and depth views plus a final image (and one final image per env toggle), then prints
# the inside/outside brightness ratio by direction and by distance.
# See scripts/seam_metric.py. Needs the camera to see both representations.
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
function Capture($name,$debug,$toggle) {
    $dest=Join-Path $repo (Join-Path $OutputRoot $name)
    if(Test-Path $dest){ Remove-Item -Recurse -Force $dest }
    $a=@{OutputRoot=(Join-Path $OutputRoot $name);CameraX=$CameraX;CameraZ=$CameraZ;CameraHeight=$CameraHeight;CameraPitch=$CameraPitch;
        CameraYaw=$CameraYaw;CameraTarget=$CameraTarget;Hour=$Hour;SceneCapture=$true;NoUiPreview=$true;Paused=$true;Seconds=40;WarmupFrames=900}
    if($Save){ $a.Save=$Save } elseif($FreshTerrain -eq 'japan') { $a.FreshTerrain='japan' } else { $a.FreshTerrain='japan-full'; $a.JapanDem=$JapanDem }
    if($debug){ $a.TerrainDebug=$debug }
    $name2=$null; $value2=$null
    if($toggle){ $name2,$value2=$toggle.Split('=',2); Set-Item "Env:$name2" $value2 }
    try { & (Join-Path $PSScriptRoot 'measure_saved_city.ps1') @a | Out-Null }
    finally { if($name2){ Remove-Item "Env:$name2" -ErrorAction SilentlyContinue } }
    return (Join-Path $dest 'result.txt.scene.bmp')
}
if(-not $Save -and -not $JapanDem -and $FreshTerrain -ne 'japan'){ throw 'Specify -Save, -JapanDem or -FreshTerrain japan.' }
$rep=Capture 'representation' 'representation' $null
$depth=Capture 'depth' 'depth' $null
$finals=@(Capture 'final' $null $null)
$i=0; foreach($t in $EnvToggles){ $i++; $finals+=Capture "final-toggle$i" $null $t }
& python3 (Join-Path $PSScriptRoot 'seam_metric.py') $rep $depth @finals
