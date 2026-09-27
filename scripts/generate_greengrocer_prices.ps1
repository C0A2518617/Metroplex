param()
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$destination = Join-Path (Split-Path $PSScriptRoot -Parent) 'assets_source/textures/buildings'
$labels = @(
    @{ File = 'sign_price_komatsuna.png'; Name = '小松菜'; Price = '120円'; Paper = 'yellow' },
    @{ File = 'sign_price_ninjin.png'; Name = 'にんじん'; Price = '180円'; Paper = 'white' },
    @{ File = 'sign_price_cabbage.png'; Name = 'キャベツ'; Price = '250円'; Paper = 'yellow' },
    @{ File = 'sign_price_tomato.png'; Name = 'トマト'; Price = '198円'; Paper = 'white' },
    @{ File = 'sign_price_mikan.png'; Name = 'みかん'; Price = '298円'; Paper = 'yellow' },
    @{ File = 'sign_price_potato.png'; Name = 'じゃがいも'; Price = '199円'; Paper = 'white' }
)
foreach ($label in $labels) {
    $bitmap = [System.Drawing.Bitmap]::new(512, 256)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $paper = if ($label.Paper -eq 'white') {
        [System.Drawing.Color]::FromArgb(250, 249, 237)
    } else {
        [System.Drawing.Color]::FromArgb(250, 234, 151)
    }
    $graphics.Clear($paper)
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $ink = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(35, 50, 40))
    $red = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(186, 43, 31))
    $accent = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(186, 43, 31))
    $border = [System.Drawing.Pen]::new([System.Drawing.Color]::FromArgb(65, 64, 52), 5)
    $nameFont = [System.Drawing.Font]::new('Yu Gothic', 64, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
    $priceFont = [System.Drawing.Font]::new('Yu Gothic', 88, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
    $format = [System.Drawing.StringFormat]::new()
    $format.Alignment = [System.Drawing.StringAlignment]::Center
    $format.LineAlignment = [System.Drawing.StringAlignment]::Center
    $graphics.DrawRectangle($border, 6, 6, 500, 244)
    $graphics.FillRectangle($accent, 18, 111, 476, 5)
    $graphics.DrawString($label.Name, $nameFont, $ink, [System.Drawing.RectangleF]::new(18, 5, 476, 106), $format)
    $graphics.DrawString($label.Price, $priceFont, $red, [System.Drawing.RectangleF]::new(12, 119, 488, 125), $format)
    $bitmap.Save((Join-Path $destination $label.File), [System.Drawing.Imaging.ImageFormat]::Png)
    $format.Dispose(); $priceFont.Dispose(); $nameFont.Dispose()
    $border.Dispose(); $accent.Dispose(); $red.Dispose(); $ink.Dispose(); $graphics.Dispose(); $bitmap.Dispose()
}
