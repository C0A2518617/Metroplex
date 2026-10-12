"""Check local render evidence, optionally fetch every image blob from an exact GitHub commit."""
import hashlib,json,os,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
HERE=Path(__file__).resolve().parent
records=[]
source_mesh_checks=0
for slot in (68,41,75,49,50,'block12'):
 rows=json.loads((HERE/str(slot)/'renders.json').read_text())
 assert len(rows)==(1 if slot in (49,50,'block12') else 23)
 assert len({r['file'] for r in rows})==len(rows)
 for r in rows:
  p=HERE/str(slot)/r['file'];h=hashlib.sha256(p.read_bytes()).hexdigest()
  assert h==r['image_sha256'],str(p)
  mesh=HERE/str(slot)/r['mesh']
  if mesh.exists():
   assert hashlib.sha256(mesh.read_bytes()).hexdigest()==r['mesh_sha256'],str(mesh)
   source_mesh_checks+=1
  records.append({'path':str(p.relative_to(ROOT)),'sha256':h,'git_blob':hashlib.sha1(b'blob '+str(p.stat().st_size).encode()+b'\0'+p.read_bytes()).hexdigest()})
for name in ('all11-day.png','all11-night.png'):
 overview=HERE/name
 assert overview.exists(),name
 records.append({'path':str(overview.relative_to(ROOT)),'sha256':hashlib.sha256(overview.read_bytes()).hexdigest(),'git_blob':subprocess.check_output(['git','hash-object',str(overview)],cwd=ROOT,text=True).strip()})
new_images=len(records)
# The all-eleven overview reuses fourteen already-published views; verify those too.
known={r['path'] for r in records}
for source in json.loads((HERE/'overview-sources.json').read_text())['records']:
 p=ROOT/source['path'];data=p.read_bytes();h=hashlib.sha256(data).hexdigest()
 assert h==source['sha256'],str(p)
 if source['path'] not in known:
  records.append({'path':source['path'],'sha256':h,'git_blob':hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()})
  known.add(source['path'])
result={'checked_source_mesh_records':source_mesh_checks,'new_images':new_images,'prior_source_images':len(records)-new_images,'images':len(records),'all_local_hashes_match':True,'records':records}
if len(sys.argv)>1:
 commit=sys.argv[1];assert len(commit)==40
 # A fresh Git object database verifies the remote bytes without using local objects.
 # GitHub API access is unavailable in this environment; authenticated Git works.
 with tempfile.TemporaryDirectory(prefix='metroplex-image-remote-') as temp:
  env=dict(os.environ,GIT_LFS_SKIP_SMUDGE='1')
  subprocess.run(['git','init','--bare',temp],check=True,stdout=subprocess.DEVNULL)
  subprocess.run(['git','-C',temp,'fetch','--depth=1','https://github.com/C0A2518617/Metroplex.git',commit],env=env,check=True,stdout=subprocess.DEVNULL)
  fetched=subprocess.check_output(['git','-C',temp,'rev-parse','FETCH_HEAD'],text=True).strip()
  assert fetched==commit
  result['remote_verified_paths']=[]
  for r in records:
   data=subprocess.check_output(['git','-C',temp,'show',commit+':'+r['path']])
   assert hashlib.sha256(data).hexdigest()==r['sha256'],r['path']
   assert hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()==r['git_blob']
   result['remote_verified_paths'].append(r['path'])
 result['verification_transport']='fresh bare Git fetch; no local object alternates/cache'
 result['commit']=commit;result['all_remote_blobs_match']=True
(HERE/('remote-image-verification.json' if len(sys.argv)>1 else 'local-image-verification.json')).write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps({k:v for k,v in result.items() if k not in ('records','remote_verified_paths')}))
