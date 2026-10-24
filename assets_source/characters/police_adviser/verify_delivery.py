from pathlib import Path
from PIL import Image
import json,hashlib
P=Path(__file__).resolve().parents[3]
def verify(role,ident):
 root=P/f'assets_source/characters/{role}_adviser';renders=root/'renders';runtime=P/f'workplace/portraits/{ident}'
 report={'states':{},'views':{},'runtimeIdentical':True}
 for name in ['calm','concern','urgent','pleased']:
  with Image.open(renders/(name+'.png')) as im:
   assert im.size==(1024,1024) and im.mode=='RGBA'
   assert im.getchannel('A').getextrema()==(0,255)
  with Image.open(renders/(name+'-avatar.png')) as im:
   assert im.size==(384,384) and im.mode=='RGBA'
   assert im.getchannel('A').getextrema()==(0,255)
   bbox=im.getchannel('A').getbbox();assert bbox[1]>=5,(role,name,'hat clipping',bbox)
  with Image.open(renders/(name+'.webp')) as im:
   assert im.n_frames==96 and im.size==(384,384)
   duration=0
   for frame in range(im.n_frames):im.seek(frame);im.load();duration+=im.info['duration']
   assert duration==4000 and im.mode=='RGBA'
   assert im.getchannel('A').getextrema()==(0,255)
  for ext,src in [('png',name+'-avatar.png'),('webp',name+'.webp')]:
   assert (runtime/(name+'.'+ext)).read_bytes()==(renders/src).read_bytes()
  report['states'][name]={'frames':96,'duration_ms':duration,'transparent':True,'avatarBounds':bbox,'topMarginPixels':bbox[1]}
 for name in ['front','profile','back','full-body']:
  with Image.open(renders/(name+'.png')) as im:
   assert im.mode=='RGBA' and im.getchannel('A').getextrema()==(0,255)
   report['views'][name]=list(im.size)
 assert not list(renders.glob('*.tmp.*'))
 (root/'delivery-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
 print(role,'complete media validated')
if __name__=='__main__':
 import sys
 role='police';verify(role,'daichi-kuroda' if role=='fire' else 'reina-saeki')
