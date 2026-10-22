from __future__ import annotations

import argparse
import shutil
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--dxc", default="dxc")
parser.add_argument("--output", type=Path, default=Path("build/shaders"))
args = parser.parse_args()

dxc = shutil.which(args.dxc) or args.dxc
args.output.mkdir(parents=True, exist_ok=True)
shader = Path("shaders/basic.hlsl")
subprocess.run([dxc, "-T", "vs_6_0", "-E", "tileDictionaryVS", str(shader), "-Fo", str(args.output / "tile_dictionary_vs.cso")], check=True)
subprocess.run([dxc, "-T", "vs_6_0", "-E", "tileSharedShapeVS", str(shader), "-Fo", str(args.output / "tile_shared_shape_vs.cso")], check=True)
subprocess.run([dxc, "-T", "vs_6_0", "-E", "main", str(shader), "-Fo", str(args.output / "basic_vs.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "mainPS", str(shader), "-Fo", str(args.output / "basic_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "authoredOpaquePS", str(shader), "-Fo", str(args.output / "authored_opaque_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "opaqueOverlayPS", str(shader), "-Fo", str(args.output / "opaque_overlay_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "opaqueOverlayDepthPS", str(shader), "-Fo", str(args.output / "opaque_overlay_depth_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-E", "transparentOverlayPS", str(shader), "-Fo", str(args.output / "transparent_overlay_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-D", "METROPLEX_COLOURED_GLAZING=1", "-E", "authoredGlazingPS", str(shader), "-Fo", str(args.output / "authored_glazing_ps.cso")], check=True)
subprocess.run([dxc, "-T", "ps_6_0", "-D", "METROPLEX_COLOURED_GLAZING=1", "-D", "METROPLEX_GLASS_SCENE_REFLECTION=1", "-E", "authoredGlazingPS", str(shader), "-Fo", str(args.output / "authored_glazing_photo_ps.cso")], check=True)

# Explicit opt-in runtime pair, never substituted for any legacy shader.
for stage,entry in [("vs","main"),("ps","authoredOpaquePS")]:
    subprocess.run([dxc,"-T",stage+"_6_0","-E",entry,"shaders/wind_hdr_v1.hlsl","-Fo",str(args.output/("wind_hdr_v1_"+stage+".cso"))],check=True)
