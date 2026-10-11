"""Revision6 production mesh review entry point; historical adapters unchanged.
Runtime material adapters are shared with the native implementation where possible.
No source-photo transfer, image retouching, commit or upload.
"""
import argparse,json,shutil,subprocess,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import review_grocery_merchandising as merchandising
wear=merchandising.wear


def main():
    argv=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]
    p=argparse.ArgumentParser()
    p.add_argument('--output',type=Path,required=True)
    p.add_argument('--mesh-source',type=Path,default=wear.ROOT/'out/visual-reviews/grocery-market-finish')
    p.add_argument('--camera',type=Path)
    p.add_argument('--state',choices=['day-open','night-open','closing','closed'],default='day-open')
    p.add_argument('--layer',choices=['near','compact','far'],default='near')
    p.add_argument('--revision',type=int,default=6)
    p.add_argument('--samples',type=int,default=32)
    p.add_argument('--threads',type=int,default=2)
    p.add_argument('--blender',action='store_true')
    a=p.parse_args(argv);a.output=a.output.resolve();a.output.mkdir(parents=True,exist_ok=True)
    child=['--blender','--output',str(a.output),'--revision',str(a.revision),'--state',a.state,'--layer',a.layer,'--samples',str(a.samples),'--threads',str(a.threads)]
    if a.camera:child+=['--camera',str(a.camera.resolve())]
    if not a.blender:
        for name in dict.fromkeys(('grocery-8-near.mesh',f'grocery-8-{a.layer}.mesh','grocery-8-metrics.txt')):
            shutil.copy2(a.mesh_source/name,a.output/name)
        wear.base.prepare_textures(a.output)
        h=wear.sha(wear.HEADER);(a.output/'wear-sampler.cpp').write_text(wear.CPP)
        subprocess.run(['c++','-std=c++20','-O2','-I',str(wear.ROOT),str(a.output/'wear-sampler.cpp'),'-o',str(a.output/'wear-sampler')],check=True)
        assert h==wear.sha(wear.HEADER)
        (a.output/'sampler-identity.json').write_text(json.dumps({'header_sha256':h,'sampler_cpp_sha256':wear.sha(a.output/'wear-sampler.cpp'),'executable_sha256':wear.sha(a.output/'wear-sampler')},indent=2))
        command=['blender','-b','-t',str(a.threads),'--python-exit-code','1','--python',str(Path(__file__).resolve()),'--',*child]
        with (a.output/'cycles-market-finish.log').open('w') as log:
            subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)
        return
    previous_identity=wear.identity
    def identity():
        result=previous_identity()
        result['scripts/review_grocery_market_finish.py']=wear.sha(Path(__file__))
        asset=wear.ROOT/'engine/assets/grocery_market_finish.h'
        if asset.exists():result['engine/assets/grocery_market_finish.h']=wear.sha(asset)
        for relative in ('engine/assets/grocery_market_lettering.h','engine/assets/grocery_market_lettering_data.h','engine/assets/generate_grocery_market_lettering.py','engine/assets/grocery_market_lettering.LICENSE'):
            result[relative]=wear.sha(wear.ROOT/relative)
        return result
    wear.identity=identity
    sys.argv=[str(Path(__file__)),'--',*child]
    merchandising.main()


if __name__=='__main__':main()
