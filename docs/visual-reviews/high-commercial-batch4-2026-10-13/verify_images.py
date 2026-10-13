"""Run before moving reproducible raw meshes out of the review directory."""
from pathlib import Path
import json,hashlib
p=Path(__file__).resolve().parent
report=[]
for slot in ('33','45','32','block12','context45'):
 records=json.loads((p/slot/'renders.json').read_text());expected=1 if slot in ('block12','context45') else 26
 assert len(records)==expected,(slot,len(records))
 assert len({r['file'] for r in records})==expected
 for r in records:
  assert r['samples']==16 and r['resolution']==[1280,720] and not r['denoising']
  assert hashlib.sha256((p/slot/r['mesh']).read_bytes()).hexdigest()==r['mesh_sha256'],(slot,r['file'],'source')
  assert hashlib.sha256((p/slot/r['file']).read_bytes()).hexdigest()==r['image_sha256'],(slot,r['file'],'image')
 report.append(dict(slot=slot,verified_frames=expected,all_current_source_hashes=True,all_image_hashes=True))
(p/'image-verification.json').write_text(json.dumps(report,indent=2)+'\n')
print('PASS',sum(x['verified_frames'] for x in report),'final-source rendered images; contact sheets separately hashed')
