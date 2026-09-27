"""Check the fixed-seed move-and-stop vegetation capture.

Usage: python3 scripts/analyze_vegetation_stop.py out/vegetation-stop-visual-...
The six BMPs are captured at probe frames 180, 181, 190, 210, 240, and 300.
"""

import csv
import json
import struct
import sys
from pathlib import Path


def bmp_pixels(path: Path):
    data = path.read_bytes()
    if data[:2] != b"BM" or len(data) < 54:
        raise ValueError(f"invalid BMP: {path}")
    offset = struct.unpack_from("<I", data, 10)[0]
    width, height = struct.unpack_from("<ii", data, 18)
    bits = struct.unpack_from("<H", data, 28)[0]
    compression = struct.unpack_from("<I", data, 30)[0]
    if width <= 0 or height == 0 or bits != 32 or compression != 0:
        raise ValueError(f"expected uncompressed 32-bit BMP: {path}")
    size = width * abs(height) * 4
    if len(data) < offset + size:
        raise ValueError(f"truncated BMP: {path}")
    return width, abs(height), memoryview(data)[offset : offset + size]


def changed_fraction(reference, image, threshold=40):
    width, height, pixels = reference
    if (image[0], image[1]) != (width, height):
        raise ValueError("capture dimensions differ")
    other = image[2]
    changed = 0
    for index in range(0, len(pixels), 4):
        if any(abs(pixels[index + channel] - other[index + channel]) > threshold
               for channel in range(3)):
            changed += 1
    return changed / (width * height)


def main(root: Path):
    report = root / "result.txt"
    values = dict(line.strip().split("=", 1) for line in report.read_text(encoding="utf-8").splitlines()
                  if "=" in line)
    with (root / "result.txt.vegetation-stop.csv").open(newline="", encoding="utf-8") as stream:
        rows = list(csv.DictReader(stream))
    stopped = next(row for row in rows if int(row["probe_frame"]) == 180)
    final = rows[-1]
    stop_resident = int(stopped["resident_instances"])
    final_resident = int(final["resident_instances"])
    retention = stop_resident / final_resident if final_resident else 0.0
    stable_target = max(abs(float(row["target_height"]) - float(stopped["target_height"]))
                        for row in rows if int(row["probe_frame"]) >= 180)
    result = {
        "stop_resident_instances": stop_resident,
        "final_resident_instances": final_resident,
        "resident_at_stop_fraction": round(retention, 4),
        "stopped_target_height_max_delta": round(stable_target, 6),
        "same_world_discarded_batches": int(values["vegetation_async_discarded"]),
        "fps": round(float(values["fps"]), 2),
        "frame_time_p95_ms": round(float(values["frame_time_p95_ms"]), 2),
    }
    captures = [root / f"result.txt.vegetation-stop-{index:03}.bmp" for index in range(6)]
    if all(path.exists() for path in captures):
        images = [bmp_pixels(path) for path in captures]
        fractions = [changed_fraction(images[-1], image) for image in images[:-1]]
        result["changed_pixels_over_40_percent_by_capture"] = [round(value * 100, 3) for value in fractions]
        result["maximum_changed_pixels_percent"] = round(max(fractions) * 100, 3)
        result["visual_pass"] = max(fractions) <= 0.01
    result["coverage_pass"] = retention >= 0.8 and stable_target <= 0.001
    result["worker_pass"] = result["same_world_discarded_batches"] == 0
    result["pass"] = all(result[key] for key in ("coverage_pass", "worker_pass")) and result.get("visual_pass", True)
    (root / "vegetation-stop-analysis.json").write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["pass"] else 1


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 scripts/analyze_vegetation_stop.py OUTPUT_DIRECTORY")
    raise SystemExit(main(Path(sys.argv[1])))
