from __future__ import annotations

import argparse
import json
import subprocess
from datetime import datetime
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent


def git(*args: str) -> str:
    return subprocess.run(
        ("git", *args), cwd=ROOT, check=True, text=True, capture_output=True
    ).stdout.strip()


def parse_capture(path: Path) -> dict[str, float | int | str]:
    values: dict[str, float | int | str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        key, separator, raw = line.partition("=")
        if not separator:
            continue
        try:
            number = float(raw)
            values[key] = int(number) if number.is_integer() else number
        except ValueError:
            values[key] = raw
    return values


def require(condition: bool, message: str, failures: list[str]) -> None:
    if not condition:
        failures.append(message)


parser = argparse.ArgumentParser(description="Verify the playable Metroplex 50K fixture")
parser.add_argument("--output", type=Path, default=Path("out/verification/latest"))
args = parser.parse_args()

output = (ROOT / args.output).resolve()
output.mkdir(parents=True, exist_ok=True)
capture = output / "playable_city_50000.txt"
capture.unlink(missing_ok=True)

executable = ROOT / "build/web-ui-release/bin/metroplex.exe"
if not executable.is_file():
    raise SystemExit(f"missing executable: {executable}")

command = [
    str(executable),
    "--play-city=50000",
    "--perf-scenario=verify-head-city50k",
    f"--perf-capture={capture}",
    "--perf-warmup=2",
    "--perf-frames=8",
    "--flat-terrain",
]
subprocess.run(command, cwd=ROOT, check=True)
if not capture.is_file():
    raise SystemExit("Metroplex exited without writing the expected performance capture")

metrics = parse_capture(capture)
failures: list[str] = []
require(metrics.get("target_population") == 50_000, "target population is not 50,000", failures)
population = int(metrics.get("fixture_population", 0))
require(45_000 <= population <= 55_000, f"playable population is implausible: {population}", failures)
for key, expected in {
    "fixture_parcels": 1_024,
    "fixture_buildings": 1_024,
    "fixture_residential_buildings": 718,
    "fixture_commercial_buildings": 102,
    "fixture_industrial_buildings": 102,
    "fixture_office_buildings": 102,
    "fixture_residential_capacity": 50_000,
    "fixture_employment_capacity": 34_000,
    "fixture_road_segments": 2_112,
}.items():
    require(metrics.get(key) == expected, f"{key}: expected {expected}, got {metrics.get(key)}", failures)
require(float(metrics.get("fps", 0.0)) > 0.0, "performance capture reported no rendered frames", failures)
require(int(metrics.get("authored_building_vertices", 0)) > 0, "authored building geometry is empty", failures)

summary = {
    "schema": 1,
    "generated_at": datetime.now().astimezone().isoformat(),
    "result": "fail" if failures else "pass",
    "branch": git("branch", "--show-current"),
    "commit": git("rev-parse", "HEAD"),
    "commit_subject": git("log", "-1", "--pretty=%s"),
    "working_tree": git("status", "--short").splitlines(),
    "build_preset": "web-ui-release",
    "command": command,
    "capture": str(capture.relative_to(ROOT)),
    "metrics": metrics,
    "failures": failures,
}
(output / "summary.json").write_text(
    json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
)
(output / "summary.txt").write_text(
    "\n".join(
        [
            f"result={summary['result']}",
            f"branch={summary['branch']}",
            f"commit={summary['commit']}",
            f"population={population}",
            f"buildings={metrics.get('fixture_buildings')}",
            f"jobs={metrics.get('fixture_employment_capacity')}",
            f"roads={metrics.get('fixture_road_segments')}",
            f"fps={metrics.get('fps')}",
            *(f"failure={failure}" for failure in failures),
        ]
    )
    + "\n",
    encoding="utf-8",
)

print((output / "summary.txt").read_text(encoding="utf-8"), end="")
if failures:
    raise SystemExit(1)
