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
    # Baseline uses the exact previous prototype implementation but the new
    # fixture/exporter, so BOTH sides exercise real clipped production plans.
    paths=['engine/assets/two_tone_house_refinement.h','engine/graphics/townhouse_lot.h']
    current={name:(work/name).read_bytes() for name in paths}
    for name in paths:
        (work/name).write_bytes(subprocess.check_output(['git','show',f'3c913443247fe169454751944cd5846827f92039:{name}'],cwd=root))
    # The old builder returned void and did not accept a saved seed.
    cpp=work/'engine/graphics/parcel_life_dressing.cpp';current_cpp=cpp.read_bytes()
    cpp.write_bytes(subprocess.check_output(['git','show','3c913443247fe169454751944cd5846827f92039:engine/graphics/parcel_life_dressing.cpp'],cwd=root))
    review=work/'tools/townhouse_lot_review.cpp';current_review=review.read_text()
    # Baseline API has no new layout fields. Use its historical exporter with
    # production ground-plan setup inserted and baseline-only assertions off.
    old_review=subprocess.check_output(['git','show','3c913443247fe169454751944cd5846827f92039:tools/townhouse_lot_review.cpp'],cwd=root,text=True)
    start=current_review.index('graphics::parcel_ground::Plan ground_plan;')
    end=current_review.index('ctx.entrance_local=',start)
    old_review=old_review.replace('ctx.ground_boundary=graphics::parcel_ground::corners(parcel.footprint);',current_review[start:end])
    old_review=old_review.replace('        if(changed) {','        if(false) {')
    review.write_text(old_review)
    subprocess.run(['cmake','--preset','release'],cwd=work,check=True)
    for version in ['before','after']:
        if version=='after':
            for name,data in current.items():(work/name).write_bytes(data)
            cpp.write_bytes(current_cpp);review.write_text(current_review)
        subprocess.run(['cmake','--build','build/release','--target','metroplex_townhouse_lot_review','-j','4'],cwd=work,check=True)
        subprocess.run([str(work/'build/release/bin/metroplex_townhouse_lot_review'),str(work/'assets_source'),str(out/version)],cwd=work,check=True)
    # Renderer resolves LFS textures through the original authenticated checkout.
    subprocess.run(['python3',str(root/'scripts/review_townhouse_lots.py'),'--before',str(out/'before'),'--after',str(out/'after'),'--output',str(out/'comparison'),'--fetch-textures'],cwd=root,check=True)
