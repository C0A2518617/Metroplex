"""Arrange unscaled source crops and labels; preserve rendered pixels."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
import json,hashlib
root=Path(__file__).resolve().parent
image=Image.new('RGB',(2700,1490),'#182028');draw=ImageDraw.Draw(image)
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',25)
draw.text((20,12),'Metroplex | Japanese medium commercial | batch 3 | revision 2',font=font,fill='white')
records=[]
for col,(slot,name) in enumerate(((53,'Minori supermarket'),(58,'Mitsuba department store'),(12,'Minato station plaza'))):
 for row,condition in enumerate(('day','night')):
  path=root/str(slot)/f'near-{condition}.png';x=col*900;y=50+row*720
  draw.text((x+10,y+5),f'{slot}  {name} | {condition}',font=font,fill='white')
  image.paste(Image.open(path).crop((190,0,1090,680)),(x,y+40))
  records.append({'path':str(path.relative_to(root)),'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'crop':[190,0,1090,680],'scale':1})
image.save(root/'batch3-day-night.png')
(root/'overview-sources.json').write_text(json.dumps({'sources':records,'note':'Unscaled source crops; labels and layout only; Cycles CPU reference, not DX12 capture'},indent=2)+'\n')
