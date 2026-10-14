"""Gojo rev4: preserve original title/type/pictograms; add exact Noto Japanese wayfinding.
python3 tools/generate_gojo_polish_labels.py [--font /path/to/NotoSansCJK-Bold.ttc]
The checked-in outputs do not require a font at game runtime. Noto is SIL OFL.
"""
from pathlib import Path
import argparse, json
from PIL import Image, ImageDraw, ImageFont
ROOT=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser();parser.add_argument('--font',default='/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc');args=parser.parse_args()
font=ImageFont.truetype(args.font,100,index=0)
verts=[];uvs=[];faces=[];material=0
for line in (ROOT/'assets_source/models/high_commercial/45_letters_v3.obj').read_text().splitlines():
 fields=line.split()
 if not fields:continue
 if fields[0]=='v':verts.append(tuple(map(float,fields[1:])));uvs.append((0,0))
 elif fields[0]=='usemtl':material=int(fields[1].split('-')[-1])
 elif fields[0]=='f':
  indices=tuple(int(v) for v in fields[1:]);p=[verts[i-1] for i in indices];cx=sum(v[0] for v in p)/3;cy=sum(v[1] for v in p)/3
  if (cx<-3.8 and 7<cy<24) or (3.2<cy<4.4):continue
  faces.append((*indices,'detail',material))
# Rescale complete original tenant lettering to fit its new casing, preserving fonts.
for i,(x,y,z) in enumerate(verts):
 if 7.3<y<8.7:x=x*.79+.35
 elif 11.4<y<13.1 and z<5.6:x=x*.80+.40
 elif 15.4<y<17.3 and abs(x)<3.8:x=x*.88
 elif 19.8<y<21.4:x=x*.76+.35
 if x>2.0 and .8<y<1.3 and z>6.3:x-=2.8 # menu label
 if 2.5<x<3.3 and 1.5<y<2.6 and z>5.7:x-=2.94 # restaurant lantern
 verts[i]=(x,y,z)

def stamp(text,color):
 spacing=14
 b=ImageDraw.Draw(Image.new('RGBA',(1,1))).multiline_textbbox((0,0),text,font=font,spacing=spacing,align='center')
 im=Image.new('RGBA',(round(b[2]-b[0]+8),round(b[3]-b[1]+8)))
 ImageDraw.Draw(im).multiline_text((4-b[0],4-b[1]),text,font=font,spacing=spacing,align='center',fill=color)
 return im.crop(im.getbbox())

def quad(image,region,text,color,p,bounds,mat):
 x0,y0,x1,y1=region;s=stamp(text,color);scale=min((x1-x0-32)/s.width,(y1-y0-32)/s.height)
 s=s.resize((round(s.width*scale),round(s.height*scale)),Image.Resampling.LANCZOS);px=x0+16;py=y0+16;image.alpha_composite(s,(px,py))
 w,h=bounds;scale=min(w/s.width,h/s.height);w=s.width*scale;h=s.height*scale;x,y,z=p;offset=len(verts)
 verts.extend([(x+w/2,y-h/2,z),(x+w/2,y+h/2,z),(x-w/2,y+h/2,z),(x-w/2,y-h/2,z)])
 u0,u1=px/image.width,(px+s.width)/image.width;v0,v1=1-(py+s.height)/image.height,1-py/image.height
 uvs.extend([(u0,v0),(u0,v1),(u1,v1),(u1,v0)])
 faces.extend([(offset+1,offset+2,offset+3,'detail',mat),(offset+1,offset+3,offset+4,'detail',mat)])

atlas=Image.new('RGBA',(1024,1536));white=(244,237,211,255);dark=(26,38,36,255)
labels=[('2F 五条事務所',white,(1.1,3.8,5.44),(3.1,.55)),
 ('4F 三平',white,(-4.75,16.55,4.91),(1.23,.42)),
 ('飲\nみ\n放\n題',white,(-4.75,13.9,4.91),(.88,4.25)),
 ('2–6F 共用入口',white,(1.45,3.03,5.40),(1.82,.27)),
 ('EV ↑  階段 →',dark,(1.45,2.47,4.73),(1.53,.17)),
 ('1F 五条食堂',white,(-1,3.29,5.66),(1.8,.24))]
for i,(text,color,p,bounds) in enumerate(labels):
 x=i%2*512;y=i//2*512;quad(atlas,(x,y,x+512,y+512),text,color,p,bounds,34)
texdir=ROOT/'assets_source/textures/buildings';atlas.save(texdir/'commercial_gojo_wayfinding_v4.png',optimize=True)
directory=Image.new('RGBA',(1024,1536));text='五条ビル\n\n6F  ラーメン 龍神\n5F  カラオケ\n    まねきねこ\n4F  居酒屋 三平\n3F  ドラッグストア\n2F  五条事務所\n1F  五条食堂'
quad(directory,(0,0,1024,1536),text,dark,(3.1,1.67,5.235),(.95,1.74),35)
directory.save(texdir/'commercial_gojo_directory_v4.png',optimize=True)
used=sorted({i for a,b,c,_,_ in faces for i in (a,b,c)});remap={old:new+1 for new,old in enumerate(used)}
with (ROOT/'assets_source/models/high_commercial/45_letters_polish_v4.obj').open('w') as out:
 out.write('# Gojo v4. Original Yu Gothic outlines retained; new native Noto Sans CJK alpha wayfinding.\n')
 for i in used:out.write('v '+' '.join(f'{v:.7f}' for v in verts[i-1])+'\n')
 for i in used:out.write('vt '+' '.join(f'{v:.8f}' for v in uvs[i-1])+'\n')
 for a,b,c,g,m in faces:out.write(f'g {g}\nusemtl asset-slot-{m}\nf '+' '.join(f'{remap[i]}/{remap[i]}' for i in (a,b,c))+'\n')
print(json.dumps({'vertices':len(used),'triangles':len(faces),'new_labels':[v[0] for v in labels],'directory':text},ensure_ascii=False))
