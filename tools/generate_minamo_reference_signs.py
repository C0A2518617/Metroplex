"""Exact original Minamo typography using the same Yu Gothic alpha-atlas method as small shops."""
from pathlib import Path
import json,math
from PIL import Image,ImageDraw,ImageFont
from minamo_display_geometry import append_displays
from minamo_fan_geometry import append_geometry as append_fans
ROOT=Path(__file__).resolve().parents[1]
TEMPLATE_PATH=Path(__file__).with_name('minamo_sign_template.json')
TEMPLATE=json.loads(TEMPLATE_PATH.read_text(encoding='utf-8'))
LABELS=TEMPLATE['labels']
FONTS={name:ImageFont.truetype(path,TEMPLATE['font_pixels']) for name,path in TEMPLATE['fonts'].items()}
CELL=TEMPLATE['cell_pixels'];PADDING=TEMPLATE['padding_pixels']

def typography(label):
 """Lay out native type independently of the background artwork and 3D geometry."""
 font=FONTS[label['weight']];text=label['text'];layout=label['layout']
 if layout=='vertical':text='\n'.join(text)
 spacing=42 if layout=='vertical' else 20
 draw=ImageDraw.Draw(Image.new('RGBA',(1,1)))
 b=draw.multiline_textbbox((0,0),text,font=font,spacing=spacing,align='center')
 stamp=Image.new('RGBA',(math.ceil(b[2]-b[0]+8),math.ceil(b[3]-b[1]+8)),(0,0,0,0))
 ImageDraw.Draw(stamp).multiline_text((4-b[0],4-b[1]),text,font=font,spacing=spacing,align='center',fill=tuple(label['ink']))
 stamp=stamp.crop(stamp.getbbox())
 if layout=='rotate-cw':stamp=stamp.transpose(Image.Transpose.ROTATE_270)
 return stamp

grid=math.ceil(math.sqrt(len(LABELS)));edge=grid*CELL
atlas=Image.new('RGBA',(edge,edge),(0,0,0,0));vertices=[];uvs=[];faces=[];cells=[]
identity=Image.new('RGBA',(2048,512),(0,0,0,0));identity_cells=[]
banner_type=Image.new('RGBA',(1024,2048),(0,0,0,0));banner_cells=[]
for i,label in enumerate(LABELS):
 text=label['text'];x,y,z=label['position'];w,h=label['bounds'];group=label['group']
 stamp=typography(label)
 if i<2:
  # The renderer loads every building texture into a 512x512 array slice.
  # A separate two-row identity atlas prevents long names shrinking to six
  # texels high inside the general 5x5 atlas before alpha testing.
  s=min((identity.width-2*PADDING)/stamp.width,(identity.height/2-2*PADDING)/stamp.height)
 elif i in (9,10):s=min((banner_type.width/2-2*PADDING)/stamp.width,(banner_type.height-2*PADDING)/stamp.height)
 else:s=min((CELL-2*PADDING)/stamp.width,(CELL-2*PADDING)/stamp.height)
 stamp=stamp.resize((max(1,round(stamp.width*s)),max(1,round(stamp.height*s))),Image.Resampling.LANCZOS)
 if i<2:
  px=PADDING;py=i*(identity.height//2)+PADDING;identity.alpha_composite(stamp,(px,py))
  texture_width,texture_height=identity.size;material=51;texture='commercial_minamo_identity_v2'
 elif i in (9,10):
  px=(i-9)*(banner_type.width//2)+PADDING;py=PADDING;banner_type.alpha_composite(stamp,(px,py))
  texture_width,texture_height=banner_type.size;material=52;texture='commercial_minamo_banner_type_v2'
 else:
  px=(i%grid)*CELL+PADDING;py=(i//grid)*CELL+PADDING;atlas.alpha_composite(stamp,(px,py))
  texture_width=texture_height=edge;material=32;texture='commercial_minamo_signs_v1'
 s=min(w/stamp.width,h/stamp.height);w=stamp.width*s;h=stamp.height*s;start=len(vertices)
 vertices.extend([(x+w/2,y-h/2,z),(x+w/2,y+h/2,z),(x-w/2,y+h/2,z),(x-w/2,y-h/2,z)])
 u0,u1=px/texture_width,(px+stamp.width)/texture_width;v0,v1=1-py/texture_height,1-(py+stamp.height)/texture_height
 uvs.extend([(u0,v1),(u0,v0),(u1,v0),(u1,v1)])
 faces.extend([(start+1,start+2,start+3,group,material),(start+1,start+3,start+4,group,material)])
 cell=dict(text=text,position=[x,y,z],pixel_rect=[px,py,stamp.width,stamp.height],metres=[w,h],group=group,layout=label['layout'],weight=label['weight'],texture=texture,material=material)
 cells.append(cell)
 if i<2:identity_cells.append(cell)
 if i in (9,10):banner_cells.append(cell)
path=ROOT/'assets_source/textures/buildings/commercial_minamo_signs_v1.png';atlas.save(path,optimize=True)
path.with_suffix('.json').write_text(json.dumps(dict(font='Windows Yu Gothic Bold / Medium',template=str(TEMPLATE_PATH.relative_to(ROOT)).replace('\\','/'),source='Original exact Minamo business typography; native template with separate background artwork',cells=cells),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
identity_path=path.with_name('commercial_minamo_identity_v2.png');identity.save(identity_path,optimize=True)
identity_path.with_suffix('.json').write_text(json.dumps(dict(font='Windows Yu Gothic Bold',template=str(TEMPLATE_PATH.relative_to(ROOT)).replace('\\','/'),source='Native exact typography, two-row identity atlas for the fixed 512px runtime texture array',cells=identity_cells),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
banner_path=path.with_name('commercial_minamo_banner_type_v2.png');banner_type.save(banner_path,optimize=True)
banner_path.with_suffix('.json').write_text(json.dumps(dict(font='Windows Yu Gothic Medium',template=str(TEMPLATE_PATH.relative_to(ROOT)).replace('\\','/'),source='Native exact typography, two-column banner atlas for the fixed 512px runtime texture array',cells=banner_cells),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
# Closed rounded rubber handrail belts distinguish escalators from open stairs.
# Shared material38 is the dedicated Minamo rubber slot, appended after atlas32.
for level in range(5):
 direction=-1 if level%2 else 1
 angle=math.radians(direction*35.36246);cosine,sine=math.cos(angle),math.sin(angle)
 for z in (5.94,7.06):
  start=len(vertices)
  for radius in (.34,.235):
   for end,first in ((1,-90),(-1,90)):
    for step in range(4):
     theta=math.radians(first+60*step)
     x=end*3.8013155+radius*math.cos(theta);y=radius*math.sin(theta)
     vertices.append((x*cosine-y*sine,4.8+4.4*level+2.75+x*sine+y*cosine,z));uvs.append((0,0))
  for edge in range(8):
   following=(edge+1)%8
   a,b,c,e=start+edge+1,start+following+1,start+8+following+1,start+8+edge+1
   if z<6:faces.extend([(a,c,b,'detail',38),(a,e,c,'detail',38)])
   else:faces.extend([(a,b,c,'detail',38),(a,c,e,'detail',38)])
display_metrics=append_displays(vertices,uvs,faces)
append_fans(vertices,uvs,faces)
with (ROOT/'assets_source/models/high_commercial/46_letters_flash_v3.obj').open('w',encoding='utf-8') as f:
 f.write('# Dedicated Minamo exact typography, same alpha-atlas contract as small shops.\n')
 for p in vertices:f.write('v '+' '.join(f'{v:.7f}' for v in p)+'\n')
 for uv in uvs:f.write('vt '+' '.join(f'{v:.8f}' for v in uv)+'\n')
 for a,b,c,group,material in faces:f.write(f'g {group}\nusemtl asset-slot-{material}\nf {a}/{a} {b}/{b} {c}/{c}\n')
print('Minamo',len(vertices),'vertices',len(faces),'triangles',path)
print('Shallow sales displays:',json.dumps(display_metrics))
