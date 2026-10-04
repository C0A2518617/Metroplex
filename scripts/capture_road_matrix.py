"""Capture shipping road geometry on one map in one process, then review it."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
CELLS = [("straight",0,0), ("cross",160,0), ("t_junction",320,0),
         ("acute_30_branch",480,0), ("right_angle",0,180),
         ("curve",160,180), ("y_junction",320,180), ("five_arms",480,180)]


def main():
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--evaluate", action="store_true")
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    if not args.skip_build:
        subprocess.run(["cmd", "/c", "build.bat", "build"], cwd=ROOT, check=True)
    output = (args.output_dir or ROOT / "out/visual_review/captures/road_matrix" /
              datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")).resolve()
    output.mkdir(parents=True, exist_ok=False)
    sequence = output / "sequence.tsv"
    shots = []
    pitch, fov, eye_height = .55, math.radians(42), 70.0
    height = 2 * eye_height / math.cos(pitch) * math.tan(fov/2)
    for index, (name,x,z) in enumerate(CELLS,1):
        shots.append(dict(id=f"{index:02d}_{name}", camera=[x,eye_height,
            z-eye_height*math.tan(pitch),height,0,pitch,fov]))
    # A wide proof of all cells belonging to the same loaded world.
    shots.append(dict(id="09_world_overview", camera=[240,550,90-550*math.tan(.25),2*550/math.cos(.25)*math.tan(fov/2),0,.25,fov]))
    images = [output / (shot["id"] + ".png") for shot in shots]
    sequence.write_text("".join("\t".join(map(str,shot["camera"])) + f"\t{image}\n"
        for shot,image in zip(shots,images)), encoding="utf-8")
    executable = ROOT / "build/web-ui-release/bin/metroplex.exe"
    exe_hash = hashlib.sha256(executable.read_bytes()).hexdigest()
    command = [str(executable), "--play-city=50000",
        "--visual-scene=road-matrix", "--flat-terrain", "--seed=2048",
        "--time-of-day=10", "--play-city-capture-view=overview", "--capture-deterministic",
        f"--play-city-capture={images[0]}", f"--play-city-capture-sequence={sequence}"]
    environment = dict(os.environ, LOCALAPPDATA=str(output / "profile"))
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    started = time.perf_counter()
    subprocess.run(command, cwd=ROOT, env=environment, startupinfo=startup,
                   check=True, timeout=180)
    if hashlib.sha256(executable.read_bytes()).hexdigest() != exe_hash:
        raise RuntimeError("executable changed during capture")
    for image in images:
        if not image.is_file() or image.stat().st_size < 1000:
            raise RuntimeError(f"missing/empty capture: {image}")
    manifest = dict(build="web-ui-release", processes=1, world_initializations=1,
        seed=2048, elapsed_seconds=time.perf_counter()-started,
        executable_sha256=exe_hash, command=command, shots=[dict(shot,
            image=str(image), sha256=hashlib.sha256(image.read_bytes()).hexdigest())
            for shot,image in zip(shots,images)])
    (output / "manifest.json").write_text(json.dumps(manifest,indent=2),encoding="utf-8")
    gallery = '<!doctype html><meta charset="utf-8"><title>Road matrix</title><style>body{background:#182028;color:white;font:16px sans-serif}img{max-width:95vw}figure{margin:24px}</style>'
    for shot,image in zip(shots,images):
        links = (f' <a href="{shot["id"]}_review.txt">Review text</a> '
                 f'<a href="{shot["id"]}_review.json">JSON</a>') if args.evaluate else ""
        gallery += f'<figure><figcaption>{shot["id"]}{links}</figcaption><a href="{image.name}"><img loading="lazy" src="{image.name}"></a></figure>'
    (output / "index.html").write_text(gallery,encoding="utf-8")
    print(f"Captured {len(images)} PNGs / one map / one process in {manifest['elapsed_seconds']:.3f}s: {output}",flush=True)
    if args.evaluate:
        # Each call matches the requested -i IMAGE -t real_like_japan --text.
        for shot,image in zip(shots,images):
            review = ROOT / "tools/visual_review/check.bat"
            result = subprocess.run(["cmd", "/c", str(review), "-i", str(image),
                "-t", "real_like_japan", "--text", "--context",
                "道路形状の検証専用マップです。建物・車両・都市背景の不足は対象外とし、路面、車線、歩道、交差点、信号・電柱の接続や重なりを評価してください。",
                "--output", str(output / (shot["id"] + "_review.json"))],
                cwd=ROOT, check=True, capture_output=True, encoding="utf-8")
            (output / (shot["id"] + "_review.txt")).write_text(result.stdout,encoding="utf-8")
            print(result.stdout,flush=True)
        manifest["review_preset"] = "real_like_japan"
        manifest["review_files"] = [shot["id"] + "_review.json" for shot in shots]
        (output / "manifest.json").write_text(json.dumps(manifest,indent=2),encoding="utf-8")


if __name__ == "__main__":
    main()
