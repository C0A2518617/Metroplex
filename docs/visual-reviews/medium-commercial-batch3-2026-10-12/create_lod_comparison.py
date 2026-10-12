"""Compare identical game cameras at original pixel scale; labels/layout only."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
import json,hashlib
r=Path(__file__).resolve().parent;im=Image.new('RGB',(1920,1270),'#182028');d=ImageDraw.Draw(im);f=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',22);records=[]
d.text((15,10),'Compact review | forced 65m view | same camera, unscaled crops | not automatic Mid band',font=f,fill='white')
for row,slot in enumerate((11,39,73)):
 for col,(name,label) in enumerate((('near-65','Near unchanged'),('before-65','Previous Compact'),('after-65','New Compact'))):
  p=r/str(slot)/('lod-'+name+'.png');x=col*640;y=50+row*400
  d.text((x+12,y+5),f'{slot} | {label}',font=f,fill='white');im.paste(Image.open(p).crop((320,130,960,490)),(x,y+38));records.append({'source':str(p.relative_to(r)),'sha256':hashlib.sha256(p.read_bytes()).hexdigest(),'crop':[320,130,960,490],'scale':1})
im.save(r/'compact-comparison.png');(r/'compact-comparison-sources.json').write_text(json.dumps(records,indent=2))
