# Rebuild initial-head affected objects against unchanged Release objects, then run from the CTest working directory.
from pathlib import Path
import os,subprocess,json,shlex,shutil
root=Path('/workspace/Metroplex'); old=Path('/tmp/high-commercial-original'); obj=Path('/tmp/high-commercial-old-objects');obj.mkdir(exist_ok=True)
shutil.copytree(root,old,copy_function=lambda a,b:os.symlink(a,b),ignore=shutil.ignore_patterns('.git','build'),dirs_exist_ok=True)
base='c0f85db2cedbee1c693eed150ff9b8bb82bc345b'
for name in ['engine/assets/growable_buildings.cpp','engine/graphics/asset_preview.cpp','engine/graphics/storefront_pedestrians.cpp','engine/assets/photo_building_sites.h','engine/building/direct_construction.h','tests/asset_preview_tests.cpp','tests/asset_command_tests.cpp','tests/core_simulation_tests.cpp']:
 p=old/name
 if p.exists() or p.is_symlink():p.unlink()
 p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(subprocess.check_output(['git','show',base+':'+name],cwd=root))
commands=json.loads((root/'build/web-ui-release/compile_commands.json').read_text())
engine=['engine/assets/growable_buildings.cpp','engine/graphics/asset_preview.cpp','engine/graphics/storefront_pedestrians.cpp','engine/building/parcel_building.cpp','engine/graphics/async_parcel_dressing.cpp','engine/graphics/growable_building_mesh.cpp','engine/graphics/parcel_life_dressing.cpp']
def compile(name):
 cc=next(c for c in commands if c['file']==str(root/name));args=shlex.split(cc['command']);args[1:1]=['-I'+str(old)];args[args.index('-o')+1]=str(obj/(Path(name).name+'.o'));args[-1]=str(old/name)
 with (obj/(Path(name).name+'.log')).open('w') as log:subprocess.run(args,cwd=cc['directory'],stdout=log,stderr=subprocess.STDOUT,check=True)
 print('compiled',name,flush=True)
for name in engine:compile(name)
lib=obj/'libmetroplex_original.a';shutil.copy2(root/'build/web-ui-release/lib/libmetroplex_engine.a',lib)
subprocess.run(['ar','d',str(lib),'high_commercial.cpp.o'],check=True)
subprocess.run(['ar','r',str(lib)]+[str(obj/(Path(n).name+'.o')) for n in engine],check=True)
for kind in ('asset_preview','asset_command','core_simulation'):
 name=f'tests/{kind}_tests.cpp';compile(name);exe=root/f'build/web-ui-release/bin/metroplex_{kind}_tests.baseline'
 subprocess.run(['g++',str(obj/(Path(name).name+'.o')),str(lib),'-pthread','-o',str(exe)],check=True)
 log=root/f'docs/visual-reviews/high-commercial-batch1-2026-10-13/baseline-{kind}.txt'
 with log.open('w') as f:r=subprocess.run([str(exe)],cwd=root/'build/web-ui-release',stdout=f,stderr=subprocess.STDOUT)
 print('baseline',kind,'exit',r.returncode,flush=True)
