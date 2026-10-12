"""Arrange existing review pixels only: no generated/repainted game imagery."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont,ImageOps
import hashlib,json
HERE=Path(__file__).resolve().parent
FONT='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc'
rows=[(8,6,'八百屋','Corner Grocery',HERE.parent/'grocery-market-finish-2026-10-11/after-whole-lot.jpg'),
(9,2,'喫茶店','喫茶こもれび',HERE.parent/'cafe-refinement-2026-10-12/after-near-day.png'),
(82,2,'青緑タイルの古い店舗','Teal Tile Shutter House',HERE/'82/near-day.png'),
(59,2,'ファミレス','ほしの',HERE/'59/near-day.png'),
(10,2,'コンビニ','Koharu Corner Mart',HERE/'10/near-day.png'),
(56,2,'町のパン屋','ベーカリー 麦',HERE/'56/near-day.png'),
(66,2,'小型ドラッグストア','ひかり薬局',HERE/'66/near-day.png'),
(67,2,'長屋型店舗','Sakura Three Shop Row',HERE/'67/near-day.png'),
(91,1,'理髪店','Nakamura Neighborhood Barber',HERE/'91/near-day.png'),
(92,1,'クリーニング店','Sora Neighborhood Dry Cleaner',HERE/'92/near-day.png'),
(93,1,'町中華','MINATO',HERE/'93/near-day.png')]
W,H=1984,1992;cw,ch=640,440;pad=16;top=140
canvas=Image.new('RGB',(W,H),'#eeeae1');draw=ImageDraw.Draw(canvas)
font=lambda size:ImageFont.truetype(FONT,size)
draw.text((24,18),'METROPLEX  /  日本の日常をつくる11種類',font=font(46),fill='#253832')
draw.text((26,84),'低密度商業  ·  実モデルの昼景  ·  店舗ごとに縮尺は異なります',font=font(24),fill='#59645d')
records=[]
for n,(slot,rev,jp,name,source) in enumerate(rows):
 x=pad+(n%3)*(cw+pad);y=top+(n//3)*(ch+pad)
 draw.rectangle((x,y,x+cw,y+ch),fill='#ffffff')
 original=Image.open(source).convert('RGB');thumb=ImageOps.contain(original,(cw,360),Image.Resampling.LANCZOS)
 canvas.paste(thumb,(x+(cw-thumb.width)//2,y+(360-thumb.height)//2))
 draw.text((x+16,y+367),f'{n+1:02d}  {jp}',font=font(28),fill='#233a31')
 draw.text((x+16,y+408),f'ID{slot}  rev{rev}  /  {name}',font=font(19),fill='#59645d')
 records.append({'slot':slot,'revision':rev,'label':jp,'source':str(source.relative_to(HERE.parent)),'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'original_size':list(original.size),'resize':'contain; no crop, retouch or synthesized pixels'})
x=pad+2*(cw+pad);y=top+3*(ch+pad)
draw.rectangle((x,y,x+cw,y+ch),fill='#dce5dc')
for offset,text,size in [(36,'11 TYPES / 11店舗種別',32),(107,'八百屋・喫茶店は既存完成モデルを維持',22),(157,'長屋の3区画は1種類として計上',22),(207,'旧revisionは保存・復元用に保持',22),(278,'Linux CPU参考レンダー',26),(324,'Windows / DX12 実機確認は未実施',22)]:draw.text((x+24,y+offset),text,font=font(size),fill='#314b3d')
draw.text((24,1960),'画像合成は検証済みの既存レンダーの整列のみ。実際のGPU性能・街全体の動作を示す画像ではありません。',font=font(18),fill='#59645d')
output=HERE/'all-eleven-shops.png';canvas.save(output,optimize=True)
(HERE/'all-eleven-shops-sources.json').write_text(json.dumps({'method':'Pillow layout of existing reference renders with labels; no image generation or model edits','output_sha256':hashlib.sha256(output.read_bytes()).hexdigest(),'size':[W,H],'sources':records},ensure_ascii=False,indent=2)+'\n')
