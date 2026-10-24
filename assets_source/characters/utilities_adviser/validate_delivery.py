"""Validate all delivered transparent animations. Run with python3."""
from pathlib import Path
from PIL import Image
import hashlib,json
ROOT=Path(__file__).resolve().parent
manifest=json.loads((ROOT/'states.json').read_text(encoding='utf-8'))
report={}
for name in manifest['states']:
    path=ROOT/'renders'/f'{name}.webp'
    with Image.open(path) as image:
        assert image.n_frames==96 and image.size==(384,384)
        duration=0;top=384
        for index in range(image.n_frames):
            image.seek(index);rgba=image.convert('RGBA');duration+=image.info['duration']
            bbox=rgba.getchannel('A').point(lambda x:255 if x>64 else 0).getbbox()
            assert bbox;top=min(top,bbox[1])
        assert duration==4000 and top>=3
    with Image.open(ROOT/'renders'/f'{name}-avatar.png') as avatar:
        assert avatar.mode=='RGBA' and avatar.size==(384,384)
    report[name]={'frames':96,'durationMs':duration,'size':[384,384],'alpha':True,
        'minimumTopMarginPx':top,'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
(ROOT/'animation-validation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print('All four states: 96 frames, 4000 ms, transparent 384px and unclipped headgear.')
