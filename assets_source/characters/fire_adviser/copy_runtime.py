"""Copy validated UI media to the game's source asset directory."""
from pathlib import Path
import json,shutil
ROOT=Path(__file__).resolve().parent
DEST=ROOT.parents[2]/'workplace/portraits/daichi-kuroda'
report=json.loads((ROOT/'animation-validation.json').read_text(encoding='utf-8'))
assert len(report)==4 and all(x['frames']==96 and x['duration_ms']==4000 for x in report.values())
DEST.mkdir(parents=True,exist_ok=True)
for state in report:
    shutil.copyfile(ROOT/'renders'/(state+'-avatar.png'),DEST/(state+'.png'))
    shutil.copyfile(ROOT/'renders'/(state+'.webp'),DEST/(state+'.webp'))
shutil.copyfile(ROOT/'SOURCE-LICENSES.txt',DEST/'SOURCE-LICENSES.txt')
print('Runtime media delivered: daichi-kuroda')
