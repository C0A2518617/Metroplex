"""Fetch published review into a fresh sparse Git object store and compare exact bytes."""
from pathlib import Path
import hashlib,json,subprocess,sys
root=Path(__file__).resolve().parents[3];p=Path(__file__).resolve().parent
commit=sys.argv[1];dest=Path(sys.argv[2]);assert not dest.exists(), 'Use an empty destination'
remote=subprocess.check_output(['git','remote','get-url','origin'],cwd=root,text=True).strip()
def run(*args):return subprocess.check_output(['git',*args],cwd=dest)
dest.mkdir();run('init','-q');run('remote','add','origin',remote)
run('fetch','--depth=1','--filter=blob:none','origin','refs/heads/codex/systems-visibility-review')
assert run('rev-parse','FETCH_HEAD').decode().strip()==commit
run('sparse-checkout','init','--cone');relative=str(p.relative_to(root))
run('sparse-checkout','set',relative,'assets_source/models/high_commercial')
run('checkout','--detach','FETCH_HEAD')
result=[]
for row in json.loads((p/'image-hashes.json').read_text()):
 name=relative+'/'+row['path'];data=(dest/name).read_bytes();assert data.startswith(b'\x89PNG\r\n\x1a\n')
 h=hashlib.sha256(data).hexdigest();assert h==row['sha256'];oid=run('rev-parse',commit+':'+name).decode().strip()
 assert hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()==oid
 result.append(dict(path=name,sha256=h,git_blob=oid,bytes=len(data)))
models=[]
for f in (root/'assets_source/models/high_commercial').iterdir():
 if f.is_file():
  name=str(f.relative_to(root));a=hashlib.sha256(subprocess.check_output(['git','show',commit+':'+name],cwd=root)).hexdigest();assert hashlib.sha256((dest/name).read_bytes()).hexdigest()==a;models.append(dict(path=name,sha256=a))
report=dict(published_commit=commit,branch='codex/systems-visibility-review',fresh_store=str(dest),verified_image_count=len(result),images=result,verified_model_sources=models,new_lfs_assets=0,lfs_note='No new LFS material. PNG exact paths are ordinary Git; original game LFS policy is retained.')
(p/'remote-verification.json').write_text(json.dumps(report,indent=2)+'\n')
print('PASS fresh remote',commit,len(result),'PNG hashes and',len(models),'model source files')
