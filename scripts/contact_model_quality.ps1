param([string]$Root='build/japan-streetscape-final',[string[]]$Kinds=@('streetscape','business','industrial','utility'))
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$rootPath=(Resolve-Path -LiteralPath $Root).Path
foreach($kind in $Kinds) {
 $indices=@(Get-ChildItem -LiteralPath $rootPath -Directory | ForEach-Object {
  if($_.Name -match "^$kind-(\d+)-12-front$") {[int]$Matches[1]}
 } | Sort-Object -Unique)
 for($offset=0;$offset -lt $indices.Count;$offset+=6) {
  $pageIndices=@($indices | Select-Object -Skip $offset -First 6)
  $sheet=[System.Drawing.Bitmap]::new(1536,($pageIndices.Count*240))
  $graphics=[System.Drawing.Graphics]::FromImage($sheet)
  $graphics.Clear([System.Drawing.Color]::FromArgb(24,30,34))
  $font=[System.Drawing.Font]::new('Segoe UI',12)
  for($row=0;$row -lt $pageIndices.Count;$row++) {
   $index=$pageIndices[$row];$column=0
   foreach($view in @('front','rear')) {foreach($hour in @(12,0)) {
    $path=Join-Path $rootPath "$kind-$index-$hour-$view/asset_utilities_6_noon.png"
    if(!(Test-Path -LiteralPath $path)) {
     $path=Join-Path $rootPath "$kind-$index-$hour-$view/asset_utilities_6_noon.bmp"
    }
    $bitmap=[System.Drawing.Image]::FromFile($path)
    $graphics.DrawImage($bitmap,[System.Drawing.Rectangle]::new(($column*384),($row*240+24),384,216))
    $graphics.DrawString("$kind $index / $view / $hour",$font,[System.Drawing.Brushes]::White,($column*384+5),($row*240+2))
    $bitmap.Dispose();$column++
   }}
  }
  $sheet.Save((Join-Path $rootPath "$kind-contact-$offset.png"),[System.Drawing.Imaging.ImageFormat]::Png)
  $font.Dispose();$graphics.Dispose();$sheet.Dispose()
 }
}
