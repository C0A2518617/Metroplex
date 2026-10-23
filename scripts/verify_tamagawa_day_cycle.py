"""Capture the same real-DX12 neighbourhood in five lighting conditions.

These are visibility/color regression gates, not an automated beauty score.
The engine images are kept unretouched for human side-by-side review.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
from PIL import Image
import subprocess


PHASES = (("dawn", 5.5), ("morning", 8.0), ("noon", 12.0),
          ("sunset", 17.3), ("night", 21.0))


def inspect_bmp(path):
    data = path.read_bytes()
    # Keep the function name for the station-photo script's existing import;
    # WIC PNG captures and legacy BMP fixtures share the same RGB inspection.
    image = Image.open(path).convert("RGB")
    assert image.size == (1920, 1080), "unexpected engine capture extent"
    pixels = image.load()

    def sample(x, y):
        return pixels[x, y]

    city = [sample(x, y) for y in range(300, 1000, 8)
            for x in range(160, 1760, 8)]
    sky = [sample(x, y) for y in range(12, 100, 8)
           for x in range(80, 1840, 8)]
    luma = lambda p: .2126 * p[0] + .7152 * p[1] + .0722 * p[2]
    assert len(set(city)) > 400, f"{path.name}: blank city"
    black = sum(max(p) < 12 for p in city) / len(city)
    white = sum(min(p) > 245 for p in city) / len(city)
    assert black < .35, f"{path.name}: crushed city shadows {black}"
    assert white < .05, f"{path.name}: clipped city highlights {white}"
    return {"sha256": hashlib.sha256(data).hexdigest(),
            "city_luma": sum(map(luma, city)) / len(city),
            "sky_rgb": [sum(p[c] for p in sky) / len(sky) for c in range(3)],
            # Count every pixel: an 8px grid can miss small lit windows and
            # return equal dawn/night counts despite different occupied rooms.
            "warm_lights": sum(r > 150 and g > 95 and r > b * 1.25
                               for y in range(300, 1000)
                               for x in range(160, 1760)
                               for r, g, b in (sample(x, y),)),
            "black_fraction": black, "white_fraction": white}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--view", default="street", choices=("street", "rooftops", "hero"))
    parser.add_argument("--camera-x", type=float)
    parser.add_argument("--camera-z", type=float)
    parser.add_argument("--camera-height", type=float, default=36)
    parser.add_argument("--camera-yaw", type=float, default=.6)
    parser.add_argument("--camera-pitch", type=float, default=1.22)
    args = parser.parse_args()
    exe = args.executable.resolve()
    out = args.output_dir.resolve()
    out.mkdir(parents=True, exist_ok=True)
    startup = None
    if os.name == "nt":
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
    report = {}
    camera = [f"--capture-{name}={getattr(args, 'camera_' + name)}"
              for name in ("x", "z", "height", "yaw", "pitch")
              if getattr(args, 'camera_' + name) is not None]
    for phase, hour in PHASES:
        shot = out / f"{phase}.png"
        shot.unlink(missing_ok=True)
        subprocess.run([str(exe), "--play-city=100000", "--flat-terrain",
                        f"--time-of-day={hour}", f"--play-city-capture-view={args.view}",
                        f"--play-city-capture={shot}"] + camera,
                       cwd=exe.parent, check=True, timeout=60, startupinfo=startup)
        report[phase] = inspect_bmp(shot)
        print(phase, json.dumps(report[phase]), flush=True)
    # Keep diagnostics even when a relational gate fails.
    (out / "metrics.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    assert len({r["sha256"] for r in report.values()}) == 5, "time views collapsed"
    assert report["noon"]["city_luma"] > report["night"]["city_luma"] + 15
    assert report["morning"]["city_luma"] > report["dawn"]["city_luma"] + 10
    assert sum(report["dawn"]["sky_rgb"]) > sum(report["night"]["sky_rgb"]) + 20
    assert report["noon"]["sky_rgb"][2] > report["noon"]["sky_rgb"][0] + 15
    assert report["sunset"]["sky_rgb"][0] > report["sunset"]["sky_rgb"][2]
    assert report["night"]["warm_lights"] > report["dawn"]["warm_lights"]
    print("Five-phase visibility, sky separation and occupied-night gates passed.")


if __name__ == "__main__":
    main()
