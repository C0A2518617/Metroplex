"""Versioned original Japanese sign graphics, alpha-mask PNG and indexed OBJ.
Run: python3 tools/generate_low_commercial_reference_labels.py
"""
from pathlib import Path
import math
import json
from PIL import Image, ImageDraw, ImageFont

ROOT=Path(__file__).resolve().parents[1]
FONT=ImageFont.truetype('C:/Windows/Fonts/YuGothB.ttc',128)
# Existing material counts, then the ten reference materials in the header.
BASE={8:51,9:25,10:17,56:16,59:17,66:16,67:19,82:20,91:17,92:16,93:16}
# text, centre x/y/z, available width/height, reference material offset.
LABELS={
8:[('青葉青果',-.25,2.94,1.685,2.30,.26,3),('青葉青果',-.25,2.49,2.477,1.38,.105,9),('店主の\nおすすめ',1.78,.70,2.86,.34,.55,9),('産\n地\n直\n送',1.68,1.57,2.42,.23,1.04,9)],
9:[('喫茶 こもれび',-1,2.69,3.277,2.45,.29,3),('珈琲・軽食',-1,2.96,3.277,1.27,.10,3),('営\n業\n中',-.14,.61,3.82,.27,.53,9),('こもれび',1.34,2.51,3.452,1.03,.10,9)],
10:[('こはるマート',0,2.98,3.78,4.80,.36,5),('KOHARU',2.94,3.08,3.78,1.0,.15,4),('食品・日用品',2.94,2.88,3.78,1.0,.12,5),('食品・日用品',-2.94,3.08,3.78,.92,.13,4),('酒・たばこ',-2.94,2.88,3.78,.92,.13,5),('たばこ',.33,2.16,3.293,.55,.24,9),('た\nば\nこ',-1.70,1.38,4.215,.31,1.20,9),('お\n弁\n当',3.77,1.38,4.215,.31,1.20,9)],
56:[('ベーカリー 麦',-.65,2.77,3.18,2.68,.29,3),('焼きたてパン',-.65,2.58,3.18,1.35,.095,3),('ベーカリー 麦',-.65,2.39,3.627,2.44,.11,9),('営業中',-2.23,.79,3.71,.34,.15,9),('焼きたて',-2.23,.52,3.71,.33,.10,9),('@wheat',.72,2.77,3.184,.20,.31,3),('@wheat',-2.02,2.77,3.184,.20,.31,3),('@wheat',1.47,2.34,3.30,.12,.18,3)],
59:[('ファミリーレストラン ほしの',4.72,3.65,3.63,3.7,.40,3),('ほしの',7.65,3.36,6.505,1.55,.38,3),('お食事',7.65,3.11,6.505,.80,.13,3),('営業中',2.35,.99,4.13,.38,.18,9),('MENU',2.35,.71,4.13,.33,.13,9)],
66:[('ひかり薬局',-.60,3.35,3.635,5.45,.60,4),('処方せん受付',-1.10,1.22,3.24,3.46,.22,4),('処\n方\nせ\nん',-4.20,.88,4.25,.25,.96,4),('健康相談',-2.65,1.79,3.265,.51,.16,9),('保険調剤',-1.60,1.79,3.265,.51,.16,9),('受付',-.55,1.79,3.265,.51,.16,9)],
67:[('営業中',-.75,.85,4.08,.30,.14,9),('お食事処',1.16,2.28,3.695,.97,.21,9)],
82:[('カフェ＆雑貨 碧',-.50,2.84,3.34,4.98,.37,9),('茶 珈 琲',.47,2.21,3.055,1.04,.19,9),('営業中',-1.02,.84,3.49,.30,.15,9),('MENU',-1.02,.56,3.49,.28,.11,9)],
91:[('理容 ナカムラ',-.20,2.78,2.98,3.40,.30,3),('BARBER NAKAMURA',-.20,2.57,2.98,2.22,.09,3)],
92:[('そらクリーニング',0,2.89,2.91,4.10,.36,6),('SORA CLEANING',0,2.61,2.93,2.34,.10,9),('ク\nリ\nー\nニ\nン\nグ',2.49,1.49,3.235,.32,1.31,9)],
93:[('中華 みなと',.20,2.87,3.317,4.18,.39,9),('ラーメン・餃子・定食',-1.93,2.86,3.317,.91,.36,9),('中華 みなと',-.65,2.45,3.757,3.3,.11,9),('営\n業\n中',-2.72,.55,4.025,.22,.47,9),('中\n華',-2.47,2.04,3.515,.20,.36,9)]}

COMPACT={8:{0},9:{0,1},10:{0,1,2,3,4},56:{0,1},59:{0,1,2},66:{0},82:{0},91:{0,1},92:{0,1},93:{0,1}}
INK={3:(35,30,24,255),4:(28,100,75,255),5:(180,25,16,255),6:(18,65,110,255),9:(250,245,231,255)}
for slot,labels in LABELS.items():
 vertices=[];faces=[];materials=[];groups=[];uvs=[];cells=[]
 grid=math.ceil(math.sqrt(len(labels)));edge=grid*512
 atlas=Image.new('RGBA',(edge,edge),(0,0,0,0))
 if slot==56:
  vertices=[(-2.68,3.035,-3.38),(2.68,3.035,-3.38),(0,3.760,-3.38),(-2.68,3.035,2.78),(2.68,3.035,2.78),(0,3.760,2.78)]
  faces=[(3,2,1),(4,5,6),(1,2,5),(1,5,4),(1,4,6),(1,6,3),(3,6,5),(3,5,2)];materials=[BASE[slot]]*len(faces);groups=['compact']*len(faces);uvs=[None]*len(vertices)
 for index,(text,x,y,z,width,height,ink) in enumerate(labels):
  if text=='@wheat':
   stamp=Image.new('RGBA',(180,300),(0,0,0,0));draw=ImageDraw.Draw(stamp);draw.line([(35,288),(106,32)],fill=INK[ink],width=9)
   for level in range(6):
    cx=100-level*8;cy=51+level*30
    draw.polygon([(cx,cy+20),(cx-41,cy+6),(cx-50,cy-20),(cx-13,cy-5)],fill=INK[ink]);draw.polygon([(cx+2,cy+20),(cx+41,cy+2),(cx+47,cy-23),(cx+13,cy-4)],fill=INK[ink])
  else:
   measure=ImageDraw.Draw(atlas);bounds=measure.multiline_textbbox((0,0),text,font=FONT,spacing=18,align='center')
   stamp=Image.new('RGBA',(math.ceil(bounds[2]-bounds[0]+8),math.ceil(bounds[3]-bounds[1]+8)),(0,0,0,0))
   ImageDraw.Draw(stamp).multiline_text((4-bounds[0],4-bounds[1]),text,font=FONT,fill=INK[ink],spacing=18,align='center')
  stamp=stamp.crop(stamp.getbbox());pixel_scale=min(480/stamp.width,480/stamp.height)
  stamp=stamp.resize((max(1,round(stamp.width*pixel_scale)),max(1,round(stamp.height*pixel_scale))),Image.Resampling.LANCZOS)
  left=(index%grid)*512+16;top=(index//grid)*512+16;atlas.alpha_composite(stamp,(left,top))
  scale=min(width/stamp.width,height/stamp.height);w=stamp.width*scale;h=stamp.height*scale
  offset=len(vertices);vertices.extend([(x+w/2,y-h/2,z),(x+w/2,y+h/2,z),(x-w/2,y+h/2,z),(x-w/2,y-h/2,z)])
  u0,u1=left/edge,(left+stamp.width)/edge;v0,v1=1-top/edge,1-(top+stamp.height)/edge
  uvs.extend([(u0,v1),(u0,v0),(u1,v0),(u1,v1)])
  faces.extend([(offset+1,offset+2,offset+3),(offset+1,offset+3,offset+4)]);materials.extend([BASE[slot]+10]*2);groups.extend(['compact' if index in COMPACT.get(slot,set()) else 'detail']*2)
  cells.append({'text':text,'pixel_rect':[left,top,stamp.width,stamp.height],'position':[x,y,z],'metres':[w,h]})
 # Dedicated ChatGPT product atlases on the real open display structures.
 if slot in {56,59,67,93}:
  cols,rows=(3,2) if slot==56 else (3,3)
  for cell in range(6 if slot==56 else 9):
   row,col=cell//3,cell%3;u0,u1=(col+.035)/cols,(col+.965)/cols;v0,v1=1-(row+.035)/rows,1-(row+.965)/rows
   start=len(vertices)
   if slot==56:
    x=-1.45+(cell%2)*1.60;y=.49+(cell//2)*.38;z=1.75;w=1.43;depth=.57;angle=math.radians(20)
    vertices.extend((x+dx,y-dz*math.sin(angle),z+dz*math.cos(angle)) for dx,dz in [(-w/2,depth/2),(w/2,depth/2),(w/2,-depth/2),(-w/2,-depth/2)])
    uvs.extend([(u0,v0),(u0,v1),(u1,v1),(u1,v0)])
   else:
    centre=3.34 if slot==59 else -1.73 if slot==67 else -1.86
    pitch=.38 if slot==59 else .29 if slot==67 else .25;w=pitch*.92;x=centre+(col-1)*pitch;y=.64+row*.42
    z=4.055 if slot==59 else 4.14 if slot==67 else 3.705
    vertices.extend([(x+w/2,y-w/2,z),(x+w/2,y+w/2,z),(x-w/2,y+w/2,z),(x-w/2,y-w/2,z)]);uvs.extend([(u0,v1),(u0,v0),(u1,v0),(u1,v1)])
   faces.extend([(start+1,start+2,start+3),(start+1,start+3,start+4)]);materials.extend([BASE[slot]+11]*2);groups.extend(['detail']*2)
 output=ROOT/f'assets_source/models/daily_shops/reference_{slot}.obj'
 if not faces:continue
 with output.open('w',encoding='utf-8') as f:
  f.write('# Original Japanese typeset alpha-mask sign quads; version1.\ng compact\n')
  for v in vertices:f.write('v '+' '.join(f'{value:.7f}' for value in v)+'\n')
  for uv in uvs:f.write('vt '+' '.join(f'{v:.8f}' for v in (uv or (0,0)))+'\n')
  for face,mat,group in zip(faces,materials,groups):f.write(f'g {group}\nusemtl asset-slot-{mat}\nf '+' '.join(f'{i}/{i}' for i in face)+'\n')
 png=ROOT/f'assets_source/textures/buildings/commercial_low_{slot}_signs_v1.png';atlas.save(png,optimize=True)
 png.with_suffix('.json').write_text(json.dumps({'version':1,'font':'Windows Yu Gothic Bold','source':'Original fictional business text; generated typesetting, no source-image pixels','atlas_size':[edge,edge],'cells':cells},ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
 print(slot,len(vertices),len(faces),output)
