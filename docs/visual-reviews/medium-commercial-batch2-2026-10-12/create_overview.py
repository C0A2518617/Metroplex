"""Arrange unscaled source crops and labels; preserve rendered pixels."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
import json,hashlib
root=Path(__file__).resolve().parent
image=Image.new('RGB',(1920,1490),'#182028');draw=ImageDraw.Draw(image)
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',25)
draw.text((20,12),'Metroplex | Japanese medium commercial | batch 2 | revision 2',font=font,fill='white')
records=[]
for col,(slot,name) in enumerate(((11,'Aoba seminar / offices'),(39,'Kohaku Showa tenants'),(73,'Yoimachi dining tower'))):
 for row,condition in enumerate(('day','night')):
  path=root/str(slot)/f'near-{condition}.png';x=col*640;y=50+row*720
  draw.text((x+10,y+5),f'{slot}  {name} | {condition}',font=font,fill='white')
  image.paste(Image.open(path).crop((320,0,960,680)),(x,y+40))
  records.append({'path':str(path.relative_to(root)),'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'crop':[320,0,960,680],'scale':1})
image.save(root/'batch2-day-night.png')
(root/'overview-sources.json').write_text(json.dumps({'sources':records,'note':'Unscaled source crops; labels and layout only; Cycles CPU reference, not DX12 capture'},indent=2)+'\n')
