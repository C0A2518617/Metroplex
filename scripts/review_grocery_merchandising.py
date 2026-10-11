"""Revision-selectable merchandising review; historical wear adapter unchanged."""
import argparse,hashlib,json,shutil,subprocess,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import review_grocery_wear as wear

def main():
    argv=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True)
    p.add_argument('--mesh-source',type=Path,default=wear.ROOT/'out/visual-reviews/grocery-merchandising')
    p.add_argument('--camera',type=Path);p.add_argument('--state',choices=['day-open','night-open','closing','closed'],default='day-open')
    p.add_argument('--layer',choices=['near','compact','far'],default='near')
    p.add_argument('--revision',type=int,default=5);p.add_argument('--samples',type=int,default=32);p.add_argument('--threads',type=int,default=2);p.add_argument('--blender',action='store_true')
    a=p.parse_args(argv);a.output=a.output.resolve();a.output.mkdir(parents=True,exist_ok=True)
    if not a.blender:
        for name in dict.fromkeys(('grocery-8-near.mesh',f'grocery-8-{a.layer}.mesh','grocery-8-metrics.txt')):shutil.copy2(a.mesh_source/name,a.output/name)
        wear.base.prepare_textures(a.output)
        h=wear.sha(wear.HEADER);(a.output/'wear-sampler.cpp').write_text(wear.CPP)
        subprocess.run(['c++','-std=c++20','-O2','-I',str(wear.ROOT),str(a.output/'wear-sampler.cpp'),'-o',str(a.output/'wear-sampler')],check=True)
        assert h==wear.sha(wear.HEADER)
        (a.output/'sampler-identity.json').write_text(json.dumps({'header_sha256':h,'sampler_cpp_sha256':wear.sha(a.output/'wear-sampler.cpp'),'executable_sha256':wear.sha(a.output/'wear-sampler')},indent=2))
        command=['blender','-b','-t',str(a.threads),'--python-exit-code','1','--python',str(Path(__file__).resolve()),'--','--blender','--output',str(a.output),'--revision',str(a.revision),'--state',a.state,'--samples',str(a.samples),'--threads',str(a.threads),'--layer',a.layer]
        if a.camera:command+=['--camera',str(a.camera.resolve())]
        with (a.output/'cycles-merchandising.log').open('w') as log:subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)
        return
    original_identity=wear.identity
    def identity():
        result=original_identity();result['scripts/review_grocery_merchandising.py']=wear.sha(Path(__file__))
        result['scripts/grocery_material_contract.py']=wear.sha(wear.ROOT/'scripts/grocery_material_contract.py')
        new_header=wear.ROOT/'engine/assets/grocery_merchandising.h'
        if new_header.exists():result['engine/assets/grocery_merchandising.h']=wear.sha(new_header)
        return result
    wear.identity=identity
    original_render=wear.base.render
    def render(args):
        args.expected_revision=a.revision
        return original_render(args)
    wear.base.render=render
    if a.state in ('closing','closed'):wear.base.STATES['night-open']=wear.base.STATES[a.state]
    sys.argv=[str(Path(__file__)),'--','--blender','--output',str(a.output),'--samples',str(a.samples),'--threads',str(a.threads),'--layer',a.layer]
    if a.camera:sys.argv+=['--camera',str(a.camera.resolve())]
    if a.state!='day-open':sys.argv+=['--night']
    wear.main()
    path=a.output/'render-evidence.json';records=json.loads(path.read_text())
    if a.state in ('closing','closed'):
        for r in records:
            old=a.output/r['render_file'];r['render_file']=r['render_file'].replace('night-open',a.state);old.rename(a.output/r['render_file']);r['view']=r['view'].replace('night-open',a.state)
    for r in records:r['requested_state']=a.state
    path.write_text(json.dumps(records,indent=2))

if __name__=='__main__':main()
