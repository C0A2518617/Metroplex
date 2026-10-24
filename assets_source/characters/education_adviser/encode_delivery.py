"""Encode Blender-rendered PNG frames as transparent WebP animation.

Run with python3 after render_delivery.py. Requires Pillow with WebP support.
"""
from pathlib import Path
import json,shutil,concurrent.futures
from PIL import Image

ROOT=Path(__file__).resolve().parent
FRAMES=ROOT.parents[2]/'out/education-adviser-production/frames'
OUT=ROOT/'renders'
manifest=json.loads((ROOT/'states.json').read_text(encoding='utf-8'))
def encode(item):
    name,state=item
    files=[FRAMES/f'{f:04d}.png' for f in range(state['start'],state['end']+1)]
    missing=[str(p) for p in files if not p.exists()]
    if missing:raise FileNotFoundError(f'{name}: missing {len(missing)} frames')
    images=[Image.open(p).convert('RGBA') for p in files]
    # Integer durations sum to exactly 4000 ms for 96 frames at 24 fps.
    durations=[round((i+1)*1000/24)-round(i*1000/24) for i in range(96)]
    temporary=OUT/f'{name}.tmp.webp'
    images[0].save(temporary,save_all=True,append_images=images[1:],duration=durations,loop=0,quality=90,method=4,allow_mixed=False)
    shutil.copyfile(files[0],OUT/f'{name}-avatar.png')
    with Image.open(temporary) as check:
        assert check.n_frames==96,(name,check.n_frames)
        assert check.size==(384,384)
        assert check.mode=='RGBA'
    temporary.replace(OUT/f'{name}.webp')
    for image in images:image.close()
    print(name,'96 frames / 4 seconds / RGBA',flush=True)
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as executor:
    list(executor.map(encode,manifest['states'].items()))

# Decode every final frame to verify complete transparent four-second loops.
import hashlib
report={}
for name in manifest['states']:
    path=OUT/(name+'.webp')
    with Image.open(path) as im:
        total=0
        for frame in range(im.n_frames):
            im.seek(frame);im.load();total+=im.info.get('duration',0)
        assert total==4000,(name,total)
        report[name]={'frames':im.n_frames,'durationMs':total,'size':list(im.size),'mode':im.mode,'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
(ROOT/'animation-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
