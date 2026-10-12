"""Check local render evidence, optionally fetch every image blob from an exact GitHub commit."""
import base64,concurrent.futures,hashlib,json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
HERE=Path(__file__).resolve().parent
records=[]
for slot in (49,50):
 for r in json.loads((HERE/str(slot)/'renders.json').read_text()):
  p=HERE/str(slot)/r['file'];h=hashlib.sha256(p.read_bytes()).hexdigest()
  assert h==r['image_sha256'],str(p)
  mesh=HERE/str(slot)/r['mesh']
  if mesh.exists():assert hashlib.sha256(mesh.read_bytes()).hexdigest()==r['mesh_sha256'],str(mesh)
  records.append({'path':str(p.relative_to(ROOT)),'sha256':h,'git_blob':hashlib.sha1(b'blob '+str(p.stat().st_size).encode()+b'\0'+p.read_bytes()).hexdigest()})
overview=HERE/'first-pair-day-night.png'
if overview.exists():records.append({'path':str(overview.relative_to(ROOT)),'sha256':hashlib.sha256(overview.read_bytes()).hexdigest(),'git_blob':subprocess.check_output(['git','hash-object',str(overview)],cwd=ROOT,text=True).strip()})
result={'images':len(records),'all_local_hashes_match':True,'records':records}
if len(sys.argv)>1:
 commit=sys.argv[1];assert len(commit)==40
 tree=json.loads(subprocess.check_output(['gh','api',f'repos/C0A2518617/Metroplex/git/trees/{commit}?recursive=1']))
 assert not tree.get('truncated')
 remote={e['path']:e['sha'] for e in tree['tree'] if e['type']=='blob'}
 def check(r):
  assert remote[r['path']]==r['git_blob'],r['path']
  blob=json.loads(subprocess.check_output(['gh','api',f"repos/C0A2518617/Metroplex/git/blobs/{r['git_blob']}"]))
  data=base64.b64decode(blob['content']);assert hashlib.sha256(data).hexdigest()==r['sha256'],r['path']
  return r['path']
 with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:result['remote_verified_paths']=list(pool.map(check,records))
 result['commit']=commit;result['all_remote_blobs_match']=True
(HERE/('remote-image-verification.json' if len(sys.argv)>1 else 'local-image-verification.json')).write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps({k:v for k,v in result.items() if k not in ('records','remote_verified_paths')}))
