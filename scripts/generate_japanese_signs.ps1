$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$destination=Join-Path (Split-Path $PSScriptRoot -Parent) 'assets_source/textures/buildings'
$labels=@{
 'sign_shop'='さくら商店'; 'sign_factory'='中央工業'; 'sign_office'='事務所';
 'sign_parking'='月極駐車場'; 'sign_bicycle'='駐輪場'; 'sign_park'='児童公園';
 'sign_entrance'='入口'; 'sign_slow'='徐行'
}
foreach($name in $labels.Keys) {
 $bitmap=[System.Drawing.Bitmap]::new(1024,256)
 $graphics=[System.Drawing.Graphics]::FromImage($bitmap)
 $graphics.Clear([System.Drawing.Color]::FromArgb(235,235,219))
 $graphics.TextRenderingHint=[System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
 $font=[System.Drawing.Font]::new('Yu Gothic',104,[System.Drawing.FontStyle]::Bold,[System.Drawing.GraphicsUnit]::Pixel)
 $brush=[System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(24,63,63))
 $format=[System.Drawing.StringFormat]::new()
 $format.Alignment=[System.Drawing.StringAlignment]::Center
 $format.LineAlignment=[System.Drawing.StringAlignment]::Center
 $graphics.DrawString($labels[$name],$font,$brush,[System.Drawing.RectangleF]::new(16,8,992,240),$format)
 $bitmap.Save((Join-Path $destination "$name.png"),[System.Drawing.Imaging.ImageFormat]::Png)
 $format.Dispose();$brush.Dispose();$font.Dispose();$graphics.Dispose();$bitmap.Dispose()
}
