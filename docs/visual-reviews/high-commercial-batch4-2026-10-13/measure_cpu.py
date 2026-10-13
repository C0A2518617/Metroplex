"""Run only after renderer/compiler/test workers finish; wall time, not GPU timing."""
from pathlib import Path
import subprocess,json,re,statistics,hashlib
p=Path(__file__).resolve().parent;root=p.parents[2];samples=[]
for run in range(3):
 out=Path('/tmp')/f'high-commercial-batch4-cpu-{run}'
 subprocess.run([str(root/'build/web-ui-release/bin/metroplex_high_commercial_review'),'assets_source',str(out),'33'],cwd=root,check=True)
 text=(out/'metrics.txt').read_text()
 for layer,verts,tris,ms in re.findall(r'block12_layer=(\d+) vertices=(\d+) triangles=(\d+) generation_cpu_ms=([\d.]+)',text):
  samples.append(dict(run=run,layer=int(layer),vertices=int(verts),triangles=int(tris),generation_cpu_ms=float(ms),GPU='unmeasured'))
summary={}
for layer in (0,1,4):
 rows=[r for r in samples if r['layer']==layer];times=[r['generation_cpu_ms'] for r in rows]
 assert len({(r['vertices'],r['triangles']) for r in rows})==1
 summary[str(layer)]=dict(min_ms=min(times),median_ms=statistics.median(times),max_ms=max(times),vertices=rows[0]['vertices'],triangles=rows[0]['triangles'])
report=dict(note='New33/45 pair repeated6x,12 seeds, no rotation. In-process warmed asset cache after individual review builds; measures batch mesh generation wall time. Three new processes. Own render/compiler/test jobs stopped; shared host load is not controlled. Not GPU/frame timing.',samples=samples,summary=summary)
(p/'quiet-cpu-generation.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(summary,indent=2))
