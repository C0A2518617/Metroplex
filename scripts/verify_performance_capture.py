"""Run a short native capture and independently recompute its statistics."""
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
exe = root / "build/web-ui-release/bin/metroplex.exe"
out = root / "out/p108_capture"
out.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, LOCALAPPDATA=str(out / "profile"))
startup = subprocess.STARTUPINFO() if os.name == "nt" else None
if startup:
    startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0

def run(arguments):
    return subprocess.run([str(exe), *arguments], cwd=root, env=env,
                          startupinfo=startup, timeout=120, capture_output=True)

capture = out / "result.txt"
result = run(["--benchmark-city=50000", "--perf-scenario=city50k", "--perf-warmup=12",
              "--perf-frames=80", "--perf-width=960", "--perf-height=540", "--flat-terrain",
              "--perf-capture=" + str(capture)])
assert result.returncode == 0, result.stderr
fields = dict(line.split("=", 1) for line in capture.read_text().splitlines() if "=" in line)
with Path(str(capture) + ".frames.csv").open() as stream:
    times = sorted(float(row["frame_ms"]) for row in csv.DictReader(stream))
assert len(times) == int(fields["frames"]) == 80
assert all(math.isfinite(t) and t >= 0 for t in times)
def close(key, expected):
    assert math.isclose(float(fields[key]), expected, rel_tol=1e-8, abs_tol=1e-8), (key, fields[key], expected)
close("wall_seconds", sum(times) / 1000)
close("fps", len(times) * 1000 / sum(times))
close("frame_time_p95_ms", times[math.ceil(.95 * len(times))-1])
close("frame_time_p99_ms", times[math.ceil(.99 * len(times))-1])
k = math.ceil(len(times) * .01)
close("fps_1p_low", k * 1000 / sum(times[-k:]))
close("simulation_to_wall_ratio", float(fields["simulation_ticks"]) / 20 / float(fields["wall_seconds"]))
requested = float(fields["requested_simulation_seconds"])
close("simulation_completion_ratio", float(fields["simulation_ticks"]) / 20 / requested if requested else 0)
for key in ["gpu", "build_commit", "build_dirty", "web_ui_enabled", "requested_speed_at_end", "graphics", "vsync"]:
    assert fields[key] != "", key
assert int(fields["requested_speed_at_end"]) == 1
assert fields["build_dirty"] in ("true", "false", "unknown")
assert fields["width"] == "960" and fields["height"] == "540"
invalid = out / "invalid.txt"
invalid.unlink(missing_ok=True)
assert run(["--perf-scenario=typo", "--perf-capture=" + str(invalid)]).returncode != 0
assert not invalid.exists(), "unknown scenario produced a measurement"
manifest = {"executable_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(), "results": fields,
            "verified": "raw frame CSV, FPS, p95/p99, low, simulation ratios, metadata, unknown scenario rejection"}
(out / "verified.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
print("PASS: performance capture independently verified; executable SHA256=" + manifest["executable_sha256"])
