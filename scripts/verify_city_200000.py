from __future__ import annotations

import argparse
from pathlib import Path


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


parser = argparse.ArgumentParser(
    description="Verify the deterministic Metroplex 200K regional city"
)
parser.add_argument("capture", type=Path)
args = parser.parse_args()

metrics = parse_capture(args.capture)
failures: list[str] = []


def require(condition: bool, message: str) -> None:
    if not condition:
        failures.append(message)


target = int(metrics.get("target_population", 0))
population = int(metrics.get("fixture_population", 0))
buildings = int(metrics.get("fixture_buildings", 0))
parcels = int(metrics.get("fixture_parcels", 0))
roads = int(metrics.get("fixture_road_segments", 0))
high_rises = int(metrics.get("fixture_high_rise_buildings", 0))

require(metrics.get("scenario") == "city200k",
        f"capture is not the 200K scenario: {metrics.get('scenario')}")
require(metrics.get("fixture_game_mode") == "sandbox",
        f"playable fixture is not a sandbox: {metrics.get('fixture_game_mode')}")
require(metrics.get("fixture_all_tools_unlocked") == 1,
        "playable fixture does not expose every implemented construction tool")
require(metrics.get("fixture_civic_unlocked") == 1,
        "playable fixture keeps Public Safety/Education locked")
require(metrics.get("build") == "Release",
        f"capture is not a Release build: {metrics.get('build')}")
require(metrics.get("width") == 1920 and metrics.get("height") == 1050,
        f"capture resolution is not 1920x1050: "
        f"{metrics.get('width')}x{metrics.get('height')}")
require(target == 200_000, f"target population is not 200,000: {target}")
require(180_000 <= population <= 200_000,
        f"runtime population is outside the 200K acceptance band: {population}")
require(metrics.get("fixture_residential_capacity") == 200_000,
        "residential capacity is not exactly 200,000")
require(metrics.get("fixture_employment_capacity") == 136_000,
        "employment capacity is not exactly 136,000")
require(1_600 <= buildings <= 2_200,
        f"regional-city building count is implausible: {buildings}")
require(buildings == parcels,
        f"not every regional buildable parcel has a building: {buildings}/{parcels}")
require(1_200 <= roads <= 1_550,
        f"regional road-network scale is implausible: {roads}")
require(high_rises >= 12,
        f"regional skyline has too few high-rises: {high_rises}")
require(metrics.get("fixture_district_types") == 6,
        "not all six regional districts are represented")
require(int(metrics.get("fixture_open_space_parcels", 0)) >= 250,
        "regional city has insufficient reserved open space")

for key in (
    "fixture_building_road_violations",
    "fixture_building_rail_violations",
    "fixture_building_overlap_violations",
    "fixture_unauthorized_rail_crossings",
    "fixture_road_rail_buffer_violations",
    "fixture_station_public_realm_road_violations",
    "fixture_station_public_realm_rail_violations",
    "fixture_station_public_realm_building_violations",
    "fixture_station_public_realm_open_space_violations",
    "landscape_periurban_road_clearance_violations",
    "landscape_periurban_rail_clearance_violations",
    "landscape_periurban_building_clearance_violations",
):
    require(metrics.get(key) == 0,
            f"{key}: expected 0, got {metrics.get(key)}")

require(float(metrics.get("fps", 0.0)) >= 60.0,
        f"regional-city average FPS is below 60: {metrics.get('fps')}")
require(float(metrics.get("fps_1p_low", 0.0)) >= 59.5,
        f"regional-city 1% low is below the rounded 60 FPS gate: "
        f"{metrics.get('fps_1p_low')}")
require(float(metrics.get("cpu_ms", 999.0)) <= 16.67,
        f"regional-city CPU frame time exceeds 16.67 ms: {metrics.get('cpu_ms')}")
require(float(metrics.get("gpu_ms", 999.0)) <= 16.67,
        f"regional-city GPU frame time exceeds 16.67 ms: {metrics.get('gpu_ms')}")
require(int(metrics.get("authored_building_vertices", 0)) <= 1_200_000,
        "regional authored building mesh exceeds the production vertex budget")
require(int(metrics.get("parcel_life_budget_rejected", 0)) == 0,
        "regional parcel-life dressing exceeded its geometry budget")

if failures:
    for failure in failures:
        print(f"failure={failure}")
    raise SystemExit(1)

print("result=pass")
print(f"population={population}")
print(f"buildings={buildings}")
print(f"roads={roads}")
print(f"high_rises={high_rises}")
print(f"fps={metrics.get('fps')}")
print(f"fps_1p_low={metrics.get('fps_1p_low')}")
