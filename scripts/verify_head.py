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
    # Use the registered fixed-camera scenario; arbitrary labels are rejected.
    "--perf-scenario=static",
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
require(metrics.get("fixture_game_mode") == "sandbox",
        f"playable fixture is not a sandbox: {metrics.get('fixture_game_mode')}", failures)
require(metrics.get("fixture_all_tools_unlocked") == 1,
        "playable fixture does not expose every implemented construction tool", failures)
require(metrics.get("fixture_civic_unlocked") == 1,
        "playable fixture keeps Public Safety/Education locked", failures)
population = int(metrics.get("fixture_population", 0))
require(45_000 <= population <= 55_000, f"playable population is implausible: {population}", failures)
for key, expected in {
    "fixture_residential_capacity": 50_000,
    "fixture_employment_capacity": 34_000,
}.items():
    require(metrics.get(key) == expected, f"{key}: expected {expected}, got {metrics.get(key)}", failures)
parcels = int(metrics.get("fixture_parcels", 0))
buildings = int(metrics.get("fixture_buildings", 0))
open_spaces = int(metrics.get("fixture_open_space_parcels", 0))
total_city_parcels = int(metrics.get("fixture_total_city_parcels", 0))
residential = int(metrics.get("fixture_residential_buildings", 0))
commercial = int(metrics.get("fixture_commercial_buildings", 0))
industrial = int(metrics.get("fixture_industrial_buildings", 0))
office = int(metrics.get("fixture_office_buildings", 0))
high_rises = int(metrics.get("fixture_high_rise_buildings", 0))
roads = int(metrics.get("fixture_road_segments", 0))
require(400 <= parcels <= 1_400, f"playable parcel count is implausible: {parcels}", failures)
require(buildings == parcels, f"not every buildable parcel has a building: {buildings}/{parcels}", failures)
require(residential + commercial + industrial + office == buildings,
        "playable building use counts do not sum to the building count", failures)
require(residential > max(commercial, industrial, office) and min(commercial, industrial, office) > 0,
        "playable land-use mix is missing or residential is not the dominant use", failures)
require(total_city_parcels == parcels + open_spaces and open_spaces >= 40,
        "reserved open-space parcels are missing or stale", failures)
require(metrics.get("fixture_district_types") == 6, "not all six city districts are represented", failures)
require(metrics.get("fixture_open_space_types") == 8,
        "not all eight open-space types, including rail corridor, are represented", failures)
require(high_rises > 0 and high_rises * 5 < buildings,
        f"high-rise distribution is not a local minority: {high_rises}/{buildings}", failures)
require(int(metrics.get("fixture_curved_road_segments", 0)) > 0,
        "playable road network has no curved segments", failures)
require(int(metrics.get("fixture_diagonal_road_segments", 0)) ==
        int(metrics.get("fixture_station_aligned_road_segments", -1)),
        "playable road network contains a diagonal outside the station avenue", failures)
require(int(metrics.get("fixture_station_aligned_road_segments", 0)) >= 6,
        "central station has no coherent rail-aligned frontage street", failures)
require(int(metrics.get("fixture_station_aligned_frontage_parcels", 0)) >= 6,
        "central station avenue lacks an aligned building frontage", failures)
require(int(metrics.get("fixture_station_transition_greenways", 0)) >= 6,
        "station/grid direction change lacks a continuous transition greenway", failures)
require(int(metrics.get("fixture_station_transition_plazas", 0)) >= 2,
        "central station has no dedicated avenue-side arrival plaza", failures)
require(int(metrics.get("fixture_station_transition_mobility_courts", 0)) >= 2,
        "central station avenue lacks bicycle/taxi transition courts", failures)
require(int(metrics.get("fixture_station_public_realm_surfaces", 0)) >= 8,
        "central station public-realm occupancy is not registered", failures)
require(int(metrics.get("fixture_omitted_grid_segments", 0)) >= 450,
        "playable road network does not form sparse superblocks", failures)
require(int(metrics.get("fixture_void_blocks", 0)) > 0,
        "playable city has no irregular edge or internal voids", failures)
require(int(metrics.get("fixture_rail_edges", 0)) >= 23 and
        int(metrics.get("fixture_rail_stations", 0)) == 4,
        "playable city rail axis or stations are missing", failures)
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
):
    require(metrics.get(key) == 0, f"{key}: expected 0, got {metrics.get(key)}", failures)
require(metrics.get("fixture_rail_crossings") == 4,
        f"fixture_rail_crossings: expected 4, got {metrics.get('fixture_rail_crossings')}", failures)
require(int(metrics.get("landscape_rail_boundary_fence_spans", 0)) > 0,
        "playable rail corridor has no continuous boundary fence spans", failures)
require(metrics.get("landscape_rail_boundary_openings") == 7,
        "playable rail boundary must open only at four crossings and three stations", failures)
require(int(metrics.get("landscape_rail_intersecting_block_surfaces_clipped", 0)) > 0,
        "rail-intersecting district ground still passes below the railway", failures)
require(int(metrics.get("landscape_rail_adjacent_lot_surfaces_clipped", 0)) > 0,
        "rail-adjacent lot surface clipping is inactive", failures)
require(metrics.get("landscape_rail_crossing_rail_head_surfaces") ==
        int(metrics.get("fixture_rail_crossings", 0)) * 4,
        "every legal crossing must retain four visible embedded rail heads", failures)
require(int(metrics.get("landscape_station_public_realm_protected_blocks", 0)) >= 4,
        "station public realm is not registered in second-stage landscape occupancy", failures)
require(int(metrics.get("landscape_station_adjacent_lot_surfaces_clipped", 0)) > 0,
        "station-adjacent lot surface collision clipping is inactive", failures)
central_large_surfaces = int(
    metrics.get("landscape_central_property_large_surfaces", 0))
central_large_use_divisions = int(
    metrics.get("landscape_central_property_large_use_divisions", 0))
require(central_large_surfaces > 0 and
        central_large_use_divisions == central_large_surfaces,
        "a large central property remains an undivided material slab", failures)
central_forecourts = int(
    metrics.get("landscape_central_property_forecourts", 0))
central_side_accesses = int(
    metrics.get("landscape_central_property_side_accesses", 0))
station_property_surfaces = int(
    metrics.get("landscape_station_property_public_realm_surfaces", 0))
require(central_forecourts > 0 and
        central_forecourts == central_large_surfaces,
        "a large central property has no broad frontage court", failures)
require(central_side_accesses == central_forecourts,
        "a large non-station central property has no bounded side access", failures)
central_single_residual_courts = int(
    metrics.get("landscape_central_single_building_residual_courts", 0))
central_single_residual_divisions = int(
    metrics.get("landscape_central_single_building_residual_divisions", 0))
require(central_single_residual_courts > 0 and
        central_single_residual_divisions == central_single_residual_courts,
        "a single-building central residual court remains a featureless pad", failures)
central_irregular_reuses = int(
    metrics.get("landscape_central_irregular_block_reuses", 0))
require(0 < central_irregular_reuses <= 8,
        "non-rectangular central components have no bounded residual reuse", failures)
central_residual_strip_reuses = int(
    metrics.get("landscape_central_residual_strip_reuses", 0))
require(0 < central_residual_strip_reuses <= 8,
        "narrow but substantial central residual strips remain untreated", failures)
central_irregular_microcourts = int(
    metrics.get("landscape_central_irregular_microcourts", 0))
central_irregular_microcourt_divisions = int(
    metrics.get("landscape_central_irregular_microcourt_divisions", 0))
require(0 < central_irregular_microcourts <= 12 and
        central_irregular_microcourt_divisions == central_irregular_microcourts,
        "diagonal central residuals lack bounded divided forecourts", failures)
industrial_property_surfaces = int(
    metrics.get("landscape_industrial_property_surfaces", 0))
industrial_property_blocks = int(
    metrics.get("landscape_industrial_property_surface_blocks", 0))
industrial_property_accesses = int(
    metrics.get("landscape_industrial_property_accesses", 0))
industrial_property_work_zones = int(
    metrics.get("landscape_industrial_property_work_zones", 0))
require(industrial_property_surfaces > 0 and industrial_property_blocks > 0,
        "industrial building ownership surfaces are missing", failures)
require(industrial_property_surfaces >= industrial_property_blocks,
        "industrial property surface count is below its completed block count", failures)
require(industrial_property_accesses <= industrial_property_surfaces,
        "industrial property access count exceeds its ownership surfaces", failures)
require(0 < industrial_property_work_zones <= industrial_property_surfaces,
        "industrial property work-zone coverage is missing or invalid", failures)
require(int(metrics.get("fixture_maximum_road_node_degree", 0)) <= 4,
        "playable road graph contains a five-or-more-arm junction", failures)
require(int(metrics.get("fixture_maximum_same_footprint_run", 99)) <= 2,
        "parcel footprint repetition exceeds the production limit", failures)
require(500 <= roads <= 750, f"playable road hierarchy is too sparse or too dense: {roads}", failures)
require(float(metrics.get("fps", 0.0)) > 0.0, "performance capture reported no rendered frames", failures)
require(int(metrics.get("authored_building_vertices", 0)) > 0, "authored building geometry is empty", failures)
require(int(metrics.get("authored_building_vertices", 0)) <= 1_200_000,
        "combined authored mesh exceeds its vertex limit", failures)
require(int(metrics.get("authored_building_triangles", 0)) <= 1_200_000,
        "combined authored mesh exceeds its index/triangle limit", failures)
require(int(metrics.get("authored_building_dressed_props", 0)) > 0,
        "building facade/roof dressing is empty", failures)
require(int(metrics.get("landscape_vertices", 0)) > 0,
        "open-space landscape geometry is empty", failures)
require(int(metrics.get("parcel_life_props", 0)) > 0,
        "parcel-edge street-life geometry is empty", failures)
require(int(metrics.get("parcel_life_budget_rejected", 0)) == 0,
        "parcel-edge dressing exceeded its geometry budget", failures)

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
            f"buildings={buildings}",
            f"open_spaces={open_spaces}",
            f"jobs={metrics.get('fixture_employment_capacity')}",
            f"roads={roads}",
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
