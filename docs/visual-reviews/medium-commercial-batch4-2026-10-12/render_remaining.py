"""Resume only missing or stale views; never accept a changed source mesh/image."""
from pathlib import Path
import json,hashlib,subprocess,sys
HERE=Path(__file__).resolve().parent
main=['near-day','near-night','near-closed','front-day','rear-day','left-day','right-day','roof-day','medium-day','compact-day','compact-night','far-day','palette0-day','palette1-day','palette2-day','route-day','far-night','far-closed','medium-night','medium-closed','compact-closed']
distant=['actual-mid-day','actual-far-day']
for slot in map(int,sys.argv[1:] or ('68','75')):
 folder=HERE/str(slot);valid=set()
 cameras={c['name']:c for c in json.loads((folder/'cameras.json').read_text())}
 for r in json.loads((folder/'renders.json').read_text()):
  mesh=folder/r['mesh'];pic=folder/r['file']
  if hashlib.sha256(mesh.read_bytes()).hexdigest()==r['mesh_sha256'] and hashlib.sha256(pic.read_bytes()).hexdigest()==r['image_sha256'] and r['camera']==cameras.get(r['camera']['name']):valid.add(Path(r['file']).stem)
 for script,views in (('render.py',main),('render_distance.py',distant)):
  missing=[v for v in views if v not in valid]
  if not missing:continue
  busy=False
  for proc in Path('/proc').iterdir():
   if not proc.name.isdigit():continue
   try:
    if (proc/'comm').read_text().strip()=='blender' and (proc/'stat').read_text().split(') ')[1].split()[0]!='Z':busy=True
   except (FileNotFoundError,ProcessLookupError):pass
  threads=2 if busy else 4
  print(slot,script,'threads',threads,'views',missing,flush=True)
  with Path('/tmp/batch4-resume-'+str(slot)+'-'+script+'.log').open('w') as log:
   subprocess.run(['blender','-b','-t',str(threads),'--python',str(HERE/script),'--',str(folder),str(slot),*missing],check=True,stdout=log,stderr=subprocess.STDOUT)
