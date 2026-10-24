"""Validate rendered outputs and copy only final UI assets into Metroplex."""
from pathlib import Path
from PIL import Image
import json,shutil,hashlib
ROOT=Path(__file__).resolve().parent
PROJECT=ROOT.parents[2]
OUT=ROOT/'renders'
RUNTIME=PROJECT/'workplace/portraits/yui-fujimoto'
RUNTIME.mkdir(parents=True,exist_ok=True)
manifest=json.loads((ROOT/'states.json').read_text(encoding='utf-8'))
assert (ROOT/'animation-validation.json').exists()
report={}
for name in manifest['states']:
    for suffix,size in [('.png',(1024,1024)),('-avatar.png',(384,384))]:
        with Image.open(OUT/(name+suffix)) as im:
            assert im.mode=='RGBA' and im.size==size
            assert im.getchannel('A').getextrema()[0]==0 and im.getbbox()
    for suffix in ['.png','.webp']:
        src=OUT/(name+('-avatar.png' if suffix=='.png' else suffix))
        dst=RUNTIME/(name+suffix);shutil.copyfile(src,dst)
        assert hashlib.sha256(src.read_bytes()).digest()==hashlib.sha256(dst.read_bytes()).digest()
        report[dst.name]={'bytes':dst.stat().st_size,'sha256':hashlib.sha256(dst.read_bytes()).hexdigest()}
for name in ['front','profile','back','full-body']:
    with Image.open(OUT/(name+'.png')) as im:assert im.mode=='RGBA' and im.getbbox()
shutil.copyfile(ROOT/'SOURCE-LICENSES.txt',RUNTIME/'SOURCE-LICENSES.txt')
(ROOT/'render-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print('Final source PNGs and four transparent loops validated; runtime assets copied.')
