param([string[]]$OnlyNames = @())
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$destination=Join-Path (Split-Path $PSScriptRoot -Parent) 'assets_source/textures/buildings'
$signs=@(
 @{Name='sign_metroplex_tower';Text='メトロプレックスタワー';Sub='OFFICE / 総合受付';Font='Yu Gothic';Weight='Regular';Bg='#DDE4E3';Ink='#233D48';Accent='#637D80'},
 @{Name='sign_civic_market';Text='シビック百貨';Sub='食品・暮らし・ファッション';Font='Yu Mincho';Weight='Bold';Bg='#EDE3D0';Ink='#45382C';Accent='#98713D'},
 @{Name='sign_shop';Text='さくら商店';Sub='暮らしの品と食品';Font='Yu Gothic';Weight='Bold';Bg='#E9E2CF';Ink='#24474A';Accent='#B24B35'},
 @{Name='sign_factory';Text='中央工業';Sub='金属加工・設備';Font='Yu Gothic';Weight='Bold';Bg='#D9DEE0';Ink='#26363D';Accent='#D18B2C'},
 @{Name='sign_office_design';Text='青葉設計';Sub='建築・デザイン';Font='Yu Gothic';Weight='Bold';Bg='#E6EADD';Ink='#244C44';Accent='#4B8B7A'},
 @{Name='sign_office_software';Text='新川ソフト';Sub='SOFTWARE / SYSTEMS';Font='Meiryo';Weight='Bold';Bg='#E6EBF0';Ink='#273E69';Accent='#427DA7'},
 @{Name='sign_office_business';Text='港ビジネスセンター';Sub='総合受付';Font='Yu Gothic';Weight='Bold';Bg='#E9E2D8';Ink='#473F38';Accent='#AA6C39'},
 @{Name='sign_industry_workshop';Text='旭製作所';Sub='加工・組立';Font='Yu Gothic';Weight='Bold';Bg='#DCE5E0';Ink='#244B48';Accent='#31817C'},
 @{Name='sign_industry_logistics';Text='港倉庫';Sub='保管・配送';Font='Yu Gothic';Weight='Bold';Bg='#E4E9ED';Ink='#2D4766';Accent='#D79D37'},
 @{Name='sign_industry_foundry';Text='中央鋳造';Sub='鋳造・金属加工';Font='Yu Gothic';Weight='Bold';Bg='#E8DED2';Ink='#50372C';Accent='#A64C31'},
 @{Name='sign_office';Text='東都事務所';Sub='総合受付';Font='Meiryo';Weight='Regular';Bg='#E5E8E4';Ink='#263A46';Accent='#426E80'},
 @{Name='sign_parking';Text='月極駐車場';Sub='契約者専用';Font='Yu Gothic';Weight='Bold';Bg='#E8E7DF';Ink='#263A46';Accent='#3978A8'},
 @{Name='sign_bicycle';Text='駐輪場';Sub='自転車はこちら';Font='Yu Gothic';Weight='Bold';Bg='#E8E7DF';Ink='#263A46';Accent='#3A896C'},
 @{Name='sign_park';Text='児童公園';Sub='火気使用禁止';Font='Yu Gothic';Weight='Bold';Bg='#E4E8D8';Ink='#294B37';Accent='#659348'},
 @{Name='sign_entrance';Text='入口';Sub='ENTRANCE';Font='Meiryo';Weight='Bold';Bg='#E9E8E2';Ink='#253B48';Accent='#477A91'},
 @{Name='sign_slow';Text='徐 行';Sub='歩行者優先';Font='Yu Gothic';Weight='Bold';Bg='#F0E8D5';Ink='#583229';Accent='#C07433'},
 @{Name='sign_grocery_aoba';Text='青葉青果';Sub='野菜・果物・乾物';Font='Yu Mincho';Weight='Bold';Bg='#EEE4C9';Ink='#244535';Accent='#58834B'},
 @{Name='sign_diner_minato';Text='お食事処 みなと';Sub='定食・丼もの';Font='Yu Mincho';Weight='Bold';Bg='#E9DDC8';Ink='#493128';Accent='#A94B38'},
 @{Name='sign_barber_nakamura';Text='理容 ナカムラ';Sub='BARBER NAKAMURA';Font='Yu Gothic';Weight='Bold';Bg='#E6E8E5';Ink='#233946';Accent='#35729B'},
 @{Name='sign_cafe_komorebi';Text='喫茶 こもれび';Sub='COFFEE & LUNCH';Font='Yu Mincho';Weight='Regular';Bg='#E8DDC7';Ink='#49392C';Accent='#8A6844'},
 @{Name='sign_pharmacy_hikari';Text='ひかり薬局';Sub='処方せん受付';Font='Meiryo';Weight='Bold';Bg='#E8EFE8';Ink='#285547';Accent='#45A078'},
 @{Name='sign_bakery_mugi';Text='ベーカリー 麦';Sub='焼きたてパン';Font='Yu Gothic';Weight='Bold';Bg='#F0E1C8';Ink='#563A29';Accent='#C57A35'},
 @{Name='sign_realtor_machi';Text='まち不動産';Sub='賃貸・売買・管理';Font='Meiryo';Weight='Bold';Bg='#E4E9EC';Ink='#243F53';Accent='#3F78A0'},
 @{Name='sign_clinic_sakura';Text='さくらクリニック';Sub='内科・小児科';Font='Meiryo';Weight='Regular';Bg='#EDF0EC';Ink='#315064';Accent='#B05A67'},
 @{Name='sign_tenant_yamate';Text='山手ビル';Sub='OFFICE / TENANT';Font='Yu Gothic';Weight='Bold';Bg='#DDE2E4';Ink='#273740';Accent='#A67C3D'},
 @{Name='sign_tenant_education';Text='学習教室';Sub='個別指導・学びの場';Font='Yu Gothic';Weight='Bold';Bg='#18304F';Ink='#F4F6FA';Accent='#86AACB'},
 @{Name='sign_izakaya_yoi';Text='居酒屋 宵';Sub='酒と季節料理';Font='Yu Mincho';Weight='Bold';Bg='#382D28';Ink='#F2E2C5';Accent='#B8513E'},
 @{Name='sign_ramen_hachiban';Text='中華そば 八番';Sub='自家製麺';Font='Yu Gothic';Weight='Bold';Bg='#E9D8BC';Ink='#4B2D23';Accent='#B33C2E'},
 @{Name='sign_laundry_sora';Text='コインランドリー 空';Sub='WASH & DRY';Font='Meiryo';Weight='Bold';Bg='#E4EBEE';Ink='#28506A';Accent='#4C91B6'},
 @{Name='sign_department_mitsuba';Text='三葉百貨店';Sub='MITSUBA / 食品・暮らし・ファッション';Font='Yu Mincho';Weight='Bold';Bg='#E9E3D7';Ink='#342F2B';Accent='#7A2636'},
 @{Name='sign_family_hoshino';Text='ほしの';Sub='ファミリーレストラン';Font='Yu Gothic';Weight='Bold';Bg='#F0E4CA';Ink='#4C342C';Accent='#66773B'},
 @{Name='sign_electronics_hikari';Text='ヒカリカメラ';Sub='家電・カメラ・パソコン';Font='Meiryo';Weight='Bold';Bg='#F1ECE5';Ink='#A5232A';Accent='#D54436'},
 @{Name='sign_civic_fire';Text='中央消防署';Sub='消防・救急';Font='Yu Gothic';Weight='Bold';Bg='#ECEDE9';Ink='#333B40';Accent='#A74137'},
 @{Name='sign_civic_koban';Text='駅前交番';Sub='KOBAN';Font='Yu Gothic';Weight='Bold';Bg='#E6E8E8';Ink='#263C50';Accent='#405974'},
 @{Name='sign_civic_police';Text='中央警察署';Sub='POLICE';Font='Yu Gothic';Weight='Bold';Bg='#E8E9E5';Ink='#2D3D4D';Accent='#947945'},
 @{Name='sign_civic_clinic';Text='さくらクリニック';Sub='内科・小児科';Font='Meiryo';Weight='Regular';Bg='#F0F1EB';Ink='#3C5862';Accent='#A86671'},
 @{Name='sign_civic_hospital';Text='市立中央病院';Sub='総合受付・救急入口';Font='Yu Gothic';Weight='Bold';Bg='#EAEDE9';Ink='#304E58';Accent='#5E8984'},
 @{Name='sign_civic_school';Text='市立みどり学園';Sub='MIDORI SCHOOL';Font='Yu Gothic';Weight='Bold';Bg='#EAE7DF';Ink='#304B3D';Accent='#678560'}
)
function Convert-Color([string]$hex) { return [System.Drawing.ColorTranslator]::FromHtml($hex) }
function New-FittedFont($graphics,[string]$family,[string]$text,[float]$maximumWidth,[float]$maximumHeight,[System.Drawing.FontStyle]$style) {
 for($size=112;$size -ge 54;$size-=2) {
  $font=[System.Drawing.Font]::new($family,$size,$style,[System.Drawing.GraphicsUnit]::Pixel)
  $measured=$graphics.MeasureString($text,$font,[System.Drawing.PointF]::Empty,[System.Drawing.StringFormat]::GenericTypographic)
  if($measured.Width -le $maximumWidth -and $measured.Height -le $maximumHeight) { return $font }
  $font.Dispose()
 }
 return [System.Drawing.Font]::new($family,52,$style,[System.Drawing.GraphicsUnit]::Pixel)
}
foreach($sign in $signs) {
 if($OnlyNames.Count -gt 0 -and $sign.Name -notin $OnlyNames) { continue }
 $bitmap=[System.Drawing.Bitmap]::new(1024,256)
 $graphics=[System.Drawing.Graphics]::FromImage($bitmap)
 $graphics.SmoothingMode=[System.Drawing.Drawing2D.SmoothingMode]::HighQuality
 $graphics.TextRenderingHint=[System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
 $graphics.Clear((Convert-Color $sign.Bg))
 $accent=[System.Drawing.SolidBrush]::new((Convert-Color $sign.Accent));$ink=[System.Drawing.SolidBrush]::new((Convert-Color $sign.Ink));$border=[System.Drawing.Pen]::new((Convert-Color $sign.Ink),4)
 $graphics.FillRectangle($accent,0,0,22,256);$graphics.FillRectangle($accent,1002,0,22,256);$graphics.DrawRectangle($border,10,10,1003,235)
 $style=if($sign.Weight -eq 'Bold') {[System.Drawing.FontStyle]::Bold} else {[System.Drawing.FontStyle]::Regular}
 $font=New-FittedFont $graphics $sign.Font $sign.Text 850 132 $style
 $subfont=[System.Drawing.Font]::new('Yu Gothic',30,[System.Drawing.FontStyle]::Regular,[System.Drawing.GraphicsUnit]::Pixel)
 $format=[System.Drawing.StringFormat]::new([System.Drawing.StringFormat]::GenericTypographic);$format.Alignment=[System.Drawing.StringAlignment]::Center;$format.LineAlignment=[System.Drawing.StringAlignment]::Center
 $graphics.DrawString($sign.Text,$font,$ink,[System.Drawing.RectangleF]::new(62,22,900,145),$format);$graphics.FillRectangle($accent,315,176,394,3);$graphics.DrawString($sign.Sub,$subfont,$ink,[System.Drawing.RectangleF]::new(62,177,900,55),$format)
 if($sign.Name -eq 'sign_tenant_education') {
  $small=[System.Drawing.Bitmap]::new(512,128)
  $scaled=[System.Drawing.Graphics]::FromImage($small)
  $scaled.InterpolationMode=[System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $scaled.DrawImage($bitmap,0,0,512,128)
  $small.Save((Join-Path $destination "$($sign.Name).png"),[System.Drawing.Imaging.ImageFormat]::Png)
  $scaled.Dispose();$small.Dispose()
 } else {
  $bitmap.Save((Join-Path $destination "$($sign.Name).png"),[System.Drawing.Imaging.ImageFormat]::Png)
 }
 $format.Dispose();$subfont.Dispose();$font.Dispose();$border.Dispose();$ink.Dispose();$accent.Dispose();$graphics.Dispose();$bitmap.Dispose()
}

$verticalSigns=@(
 @{Name='sign_vertical_izakaya';Glyphs=@('居','酒','屋');Font='Yu Mincho';Bg='#382D28';Ink='#F2E2C5';Accent='#B8513E'},
 @{Name='sign_vertical_ramen';Glyphs=@('中','華','そ','ば');Font='Yu Gothic';Bg='#E9D8BC';Ink='#4B2D23';Accent='#B33C2E'},
 @{Name='sign_vertical_cafe';Glyphs=@('喫','茶');Font='Yu Mincho';Bg='#E8DDC7';Ink='#49392C';Accent='#8A6844'},
 @{Name='sign_vertical_tenant';Glyphs=@('テ','ナ','ン','ト');Font='Yu Gothic';Bg='#DDE2E4';Ink='#273740';Accent='#A67C3D'},
 @{Name='sign_vertical_electronics_hikari';Glyphs=@('ヒ','カ','リ','カ','メ','ラ');Font='Meiryo';Bg='#F1ECE5';Ink='#A5232A';Accent='#D54436';Fit=$true}
)
foreach($sign in $verticalSigns) {
 if($OnlyNames.Count -gt 0 -and $sign.Name -notin $OnlyNames) { continue }
 $bitmap=[System.Drawing.Bitmap]::new(256,1024);$graphics=[System.Drawing.Graphics]::FromImage($bitmap)
 $graphics.SmoothingMode=[System.Drawing.Drawing2D.SmoothingMode]::HighQuality;$graphics.TextRenderingHint=[System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit;$graphics.Clear((Convert-Color $sign.Bg))
 $accent=[System.Drawing.SolidBrush]::new((Convert-Color $sign.Accent));$ink=[System.Drawing.SolidBrush]::new((Convert-Color $sign.Ink));$border=[System.Drawing.Pen]::new((Convert-Color $sign.Ink),4)
 $graphics.FillRectangle($accent,0,0,18,1024);$graphics.FillRectangle($accent,238,0,18,1024);$graphics.DrawRectangle($border,9,9,237,1005)
 $format=[System.Drawing.StringFormat]::new([System.Drawing.StringFormat]::GenericTypographic);$format.Alignment=[System.Drawing.StringAlignment]::Center;$format.LineAlignment=[System.Drawing.StringAlignment]::Center
 # One multiline layout keeps the Japanese baseline and glyph metrics together;
 # drawing boxed glyphs individually can select an empty DrawString overload in
 # Windows PowerShell and also makes kana spacing visibly mechanical.
 $verticalText=($sign.Glyphs | ForEach-Object { [string]$_ }) -join [Environment]::NewLine
 $font=if($sign.Fit) { New-FittedFont $graphics $sign.Font $verticalText 190 820 ([System.Drawing.FontStyle]::Bold) } else { [System.Drawing.Font]::new($sign.Font,126,[System.Drawing.FontStyle]::Bold,[System.Drawing.GraphicsUnit]::Pixel) }
 $graphics.DrawString($verticalText,$font,$ink,[System.Drawing.RectangleF]::new(28,78,200,820),$format)
 $graphics.FillRectangle($accent,56,920,144,5);$bitmap.Save((Join-Path $destination "$($sign.Name).png"),[System.Drawing.Imaging.ImageFormat]::Png)
 $format.Dispose();$font.Dispose();$border.Dispose();$ink.Dispose();$accent.Dispose();$graphics.Dispose();$bitmap.Dispose()
}
