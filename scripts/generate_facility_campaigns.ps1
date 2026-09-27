param([string[]]$OnlyNames = @())
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$destination = Join-Path (Split-Path $PSScriptRoot -Parent) 'assets_source/textures/buildings'
# Original, typeset campaign templates. Content and layout are independent of
# the wall mounting geometry; generating twice produces the same six designs.
$campaigns = @(
    @{Name='sign_campaign_civic_sale'; Layout='sale'; Width=2048; Height=512; Bg='#FFE32C'; Ink='#C52620'},
    @{Name='sign_campaign_civic_food'; Layout='vertical'; Width=512; Height=2048; Bg='#F6F0DC'; Ink='#19564C'; Accent='#CB582B'; Brand='シビック百貨'; Title='北海道物産展'; Sub="地下１階`n食品催事場"; English='HOKKAIDO FAIR'},
    @{Name='sign_campaign_civic_living'; Layout='vertical'; Width=512; Height=2048; Bg='#225C4B'; Ink='#FFF7DE'; Accent='#D8B565'; Brand='シビック百貨'; Title='暮らしの道具市'; Sub="６階`n特設会場"; English='LIVING & CRAFT'},
    @{Name='sign_campaign_office_exhibition'; Layout='vertical'; Width=512; Height=2048; Bg='#E8ECE6'; Ink='#243F52'; Accent='#4E8784'; Brand='METROPLEX'; Title='都市と建築展'; Sub="１階ギャラリー`n入場無料"; English='CITY / ARCHITECTURE'},
    @{Name='sign_campaign_office_directory'; Layout='directory'; Width=2048; Height=512; Bg='#233C50'; Ink='#F1F0DF'},
    @{Name='sign_campaign_civic_program'; Layout='program'; Width=768; Height=1024; Bg='#FAF5E9'; Ink='#343B38'}
)
function Color([string]$hex) { [Drawing.ColorTranslator]::FromHtml($hex) }
function Rect($g,[string]$hex,[float]$x,[float]$y,[float]$w,[float]$h) {
    $brush=[Drawing.SolidBrush]::new((Color $hex))
    try { $g.FillRectangle($brush,$x,$y,$w,$h) } finally { $brush.Dispose() }
}
function Text($g,[string]$value,[string]$hex,[float]$x,[float]$y,[float]$w,[float]$h,
        [float]$size,[string]$family='Yu Gothic',[string]$weight='Bold',[string]$align='Center') {
    $format=[Drawing.StringFormat]::new([Drawing.StringFormat]::GenericTypographic)
    $format.Alignment=[Drawing.StringAlignment]::$align
    $format.LineAlignment=[Drawing.StringAlignment]::Center
    $brush=[Drawing.SolidBrush]::new((Color $hex))
    $font=$null
    try {
        do {
            if ($font) { $font.Dispose() }
            $font=[Drawing.Font]::new($family,$size,[Drawing.FontStyle]::$weight,[Drawing.GraphicsUnit]::Pixel)
            $measure=$g.MeasureString($value,$font,[Drawing.PointF]::Empty,[Drawing.StringFormat]::GenericTypographic)
            $fits=$measure.Width -le $w -and $measure.Height -le $h
            $size-=2
        } while (!$fits -and $size -ge 14)
        $g.DrawString($value,$font,$brush,[Drawing.RectangleF]::new($x,$y,$w,$h),$format)
    } finally { if ($font) {$font.Dispose()}; $brush.Dispose(); $format.Dispose() }
}
foreach ($c in $campaigns) {
    if ($OnlyNames.Count -gt 0 -and $c.Name -notin $OnlyNames) { continue }
    $bitmap=[Drawing.Bitmap]::new($c.Width,$c.Height)
    $g=[Drawing.Graphics]::FromImage($bitmap)
    try {
        $g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.TextRenderingHint=[Drawing.Text.TextRenderingHint]::AntiAliasGridFit
        $g.Clear((Color $c.Bg))
        switch ($c.Layout) {
            'sale' {
                Rect $g '#C52620' 0 0 2048 84
                Text $g 'CIVIC MARKET  /  AUTUMN FAIR' '#FFFFFF' 64 10 1470 65 44
                Text $g '秋の大感謝祭' $c.Ink 56 105 1495 244 208
                Text $g '食品・暮らし・ファッション' '#423021' 65 368 1450 84 63
                Rect $g '#C52620' 0 489 2048 23
                $brush=[Drawing.SolidBrush]::new((Color '#C52620'))
                try {$g.FillEllipse($brush,1605,102,378,378)} finally {$brush.Dispose()}
                Text $g '最大' '#FFFFFF' 1630 127 325 85 67
                Text $g '50%' '#FFFFFF' 1620 194 350 170 125 'Arial'
                Text $g 'OFF' '#FFFFFF' 1660 360 260 88 75
            }
            'vertical' {
                Rect $g $c.Accent 0 0 512 185
                Text $g $c.Brand '#FFFFFF' 24 36 464 100 52
                Rect $g $c.Accent 20 215 6 1465
                Rect $g $c.Accent 486 215 6 1465
                $vertical=($c.Title.ToCharArray() | ForEach-Object {[string]$_}) -join [Environment]::NewLine
                Text $g $vertical $c.Ink 82 230 348 1425 172 'Yu Mincho'
                Rect $g $c.Accent 0 1720 512 328
                Text $g $c.Sub '#FFFFFF' 20 1750 472 178 56
                Text $g $c.English '#FFFFFF' 26 1950 460 56 28
            }
            'directory' {
                Rect $g '#79A59F' 0 0 25 512
                Text $g 'METROPLEX TOWER  /  BUSINESS DIRECTORY' '#B8D2CA' 68 20 1910 65 42 'Yu Gothic' 'Regular' 'Near'
                Text $g '入居企業のご案内' $c.Ink 68 98 1870 178 126 'Yu Gothic' 'Regular' 'Near'
                Rect $g '#79A59F' 68 300 1890 3
                Text $g '青葉設計  ｜  新川ソフト  ｜  港デザイン' $c.Ink 68 329 1890 100 64
                Text $g '総合受付 1F     INFORMATION' '#B8D2CA' 68 435 1890 46 32
            }
            'program' {
                Rect $g '#7C3340' 0 0 768 143
                Text $g 'シビック百貨' '#FFFFFF' 30 28 708 90 68
                Text $g '催しのご案内' $c.Ink 40 170 688 100 74
                $rows=@(@('B1','北海道物産展'),@('1F','秋の大感謝祭'),@('6F','暮らしの道具市'),@('10F','レストラン街'))
                for ($i=0;$i -lt $rows.Count;$i++) {
                    $y=310+$i*142
                    Rect $g '#7C3340' 40 $y 128 104
                    Text $g $rows[$i][0] '#FFFFFF' 44 $y 120 104 57
                    Text $g $rows[$i][1] $c.Ink 193 $y 535 104 57 'Yu Gothic' 'Bold' 'Near'
                    Rect $g '#DCD2BF' 40 ($y+121) 688 2
                }
                Text $g '皆さまのご来店をお待ちしております' '#7C3340' 35 928 698 55 30
            }
        }
        $path=Join-Path $destination ($c.Name+'.png')
        $bitmap.Save($path,[Drawing.Imaging.ImageFormat]::Png)
        Write-Output "Generated $($c.Name) $($c.Width)x$($c.Height)"
    } finally {$g.Dispose(); $bitmap.Dispose()}
}
