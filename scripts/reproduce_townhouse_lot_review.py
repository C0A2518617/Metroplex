"""Isolated, repeatable before/after export and CPU comparison.
Requires CMake, Ninja, C++20, Blender, Pillow, Git LFS on PATH.
Never changes the source checkout or an existing comparison directory.
"""
import argparse, io, subprocess, tarfile, tempfile
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('--output',type=Path,required=True)
a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.output.resolve()
out.mkdir(parents=True,exist_ok=False)
revision=subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip()
with tempfile.TemporaryDirectory(prefix='townhouse-lot-') as temporary:
    work=Path(temporary)
    archive=subprocess.check_output(['git','archive',revision],cwd=root)
    with tarfile.open(fileobj=io.BytesIO(archive)) as source:source.extractall(work,filter='data')
    header=work/'engine/assets/two_tone_house_refinement.h';new=header.read_bytes()
    header.write_bytes(subprocess.check_output(['git','show','6519e5e34ba4333fd3c70949cc46b71e44b70bb4:engine/assets/two_tone_house_refinement.h'],cwd=root))
    subprocess.run(['cmake','--preset','release'],cwd=work,check=True)
    for version in ['before','after']:
        if version=='after':header.write_bytes(new)
        subprocess.run(['cmake','--build','build/release','--target','metroplex_townhouse_lot_review','-j','4'],cwd=work,check=True)
        subprocess.run([str(work/'build/release/bin/metroplex_townhouse_lot_review'),str(work/'assets_source'),str(out/version)],cwd=work,check=True)
    # Renderer resolves LFS textures through the original authenticated checkout.
    subprocess.run(['python3',str(root/'scripts/review_townhouse_lots.py'),'--before',str(out/'before'),'--after',str(out/'after'),'--output',str(out/'comparison'),'--fetch-textures'],cwd=root,check=True)
