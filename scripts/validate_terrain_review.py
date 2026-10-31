#!/usr/bin/env python3
"""Compile terrain/water shader variants without starting the DX12 game."""
from __future__ import annotations
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dxc", default=shutil.which("dxc"))
    args = parser.parse_args()
    if not args.dxc:
        raise SystemExit("DXC not found. Pass --dxc /path/to/dxc (Windows: dxc.exe).")
    root = Path(__file__).resolve().parents[1]
    jobs = [
        ("terrain.hlsl", "main", "vs_6_0", []),
        ("terrain.hlsl", "terrainShadowPS", "ps_6_0", []),
        ("basic.hlsl", "main", "vs_6_0", []),
        ("basic.hlsl", "foliageInstancedVS", "vs_6_0", []),
        ("basic.hlsl", "foliageTransitionPS", "ps_6_0", []),
        ("basic.hlsl", "foliageDepthPS", "ps_6_0", []),
        ("terrain.hlsl", "mainPS", "ps_6_0", ["METROPLEX_TERRAIN_MATERIAL_READ=1"]),
        ("terrain.hlsl", "terrainMaterialWritePS", "ps_6_0", ["METROPLEX_TERRAIN_MATERIAL_WRITE=1"]),
        ("terrain_virtual_material.hlsl", "virtualBakeVS", "vs_6_0", ["METROPLEX_TERRAIN_MATERIAL_WRITE=1"]),
    ]
    for packed in ([], ["METROPLEX_VIRTUAL_PACKED_NORMAL=1"], ["METROPLEX_VIRTUAL_COMPACT=1"]):
        jobs.append(("terrain_virtual_material.hlsl", "virtualBakePS", "ps_6_0",
                     ["METROPLEX_TERRAIN_MATERIAL_WRITE=1"] + packed))
        jobs.append(("terrain_virtual_material.hlsl", "virtualReadPS", "ps_6_0", packed))
        jobs.append(("terrain_virtual_material.hlsl", "virtualReadPS", "ps_6_0",
                     ["METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1", "METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1"] + packed))
    for mode in range(5):
        for source in ("terrain.hlsl", "basic.hlsl"):
            jobs.append((source, "mainPS", "ps_6_0", [f"METROPLEX_WATER_DIAGNOSTIC={mode}"]))
    jobs.append(("terrain.hlsl", "mainPS", "ps_6_0", ["METROPLEX_FOREST_SHELTER=0"]))
    with tempfile.TemporaryDirectory(prefix="metroplex-terrain-review-") as temp:
        for index, (source, entry, profile, defines) in enumerate(jobs):
            print(f"[{index+1}/{len(jobs)}] {source}:{entry} {' '.join(defines)}", flush=True)
            command = [args.dxc, "-T", profile, "-E", entry, str(root/"shaders"/source),
                       "-Fo", str(Path(temp)/f"shader-{index}.cso")]
            for define in defines:
                command += ["-D", define]
            subprocess.run(command, cwd=root, check=True, timeout=180)
    print(f"PASS: {len(jobs)} DXC variants. Compilation only, not a DX12 runtime test.")

if __name__ == "__main__":
    main()
