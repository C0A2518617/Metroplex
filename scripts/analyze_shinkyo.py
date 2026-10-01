"""Read-only comparison of measure_shinkyo.ps1 captures (run with python3)."""
import argparse
import csv
import math
from pathlib import Path
from statistics import mean

INFO_VIEWS = frozenset(("none", "economy", "land-value", "power", "water",
                        "sewage", "air", "other"))


def parse_frame(row: dict[str, str]) -> dict[str, float | str]:
    """Keep the named info view while requiring every timing/count field to be numeric."""
    result: dict[str, float | str] = {}
    for key, value in row.items():
        if key == "info_view":
            if value not in INFO_VIEWS:
                raise ValueError(f"unknown info_view: {value!r}")
            result[key] = value
        else:
            number = float(value)
            if not math.isfinite(number):
                raise ValueError(f"nonfinite frame field {key}: {value!r}")
            result[key] = number
    return result


def simulation_pauses(frames: list[dict[str, float]]) -> list[float]:
    """Consecutive rendered time without a sim tick; excludes intentional pause.

    Older captures lack step counts, so retain their zero-simulation-time proxy.
    At normal speed a short run is expected from the 20 Hz fixed simulation.
    """
    runs: list[float] = []
    duration = 0.0
    for row in frames:
        if row["speed"] > 0 and row.get("simulation_steps", row["simulation_ms"]) == 0:
            duration += row["frame_ms"]
        else:
            if duration:
                runs.append(duration)
            duration = 0.0
    if duration:
        runs.append(duration)
    return runs


def analyze(root: Path, expected_speed: int = 1, allow_simulation_lag: bool = False,
            max_simulation_pause_ms: float | None = None, expected_fixture: str = "Shinkyo") -> None:
    reports = sorted(root.glob("*/result.txt"))
    if not reports:
        raise ValueError(f"No case reports in {root}")
    for report in reports:
        data = dict(line.split("=", 1) for line in report.read_text().splitlines() if "=" in line)
        with Path(str(report) + ".frames.csv").open(newline="") as handle:
            frames = [parse_frame(row) for row in csv.DictReader(handle)]
        assert frames and len(frames) == int(data["frames"]), "frame count mismatch"
        phases = ("simulation_ms", "web_snapshot_ms", "native_ui_ms", "render_call_ms", "frame_cap_ms", "other_ms")
        subsets = tuple(key for key in ("overview_prepare_ms", "render_prewarm_ms") if key in frames[0])
        for row in frames:
            assert abs(row["frame_ms"] - sum(row[key] for key in phases)) < 1e-6, "frame accounting mismatch"
            assert row["other_ms"] > -0.1, "overlapping/misaligned phase timing"
            assert sum(row[key] for key in subsets) <= row["other_ms"] + 0.1, "sub-timing exceeds parent other_ms"
        paused = report.parent.name.startswith("paused-")
        assert data["web_ui_enabled"] == "1", "Web UI must be enabled"
        assert data["fixture_name"] == expected_fixture, "wrong fixture"
        if expected_fixture == "Hachiyo 80M":
            assert int(data["fixture_initial_residents"]) == 80_000_000, "incorrect initial regional population"
            assert int(data["fixture_buildings"]) >= 19_000, "incomplete eight-city fixture"
            assert int(data["authored_building_skipped_limits"]) == 0, "regional building budget exhausted"
            assert int(data["authored_building_missing_revisions"]) == 0, "missing regional building assets"
        assert all(row["speed"] == (0 if paused else expected_speed) for row in frames), "speed changed during case"
        assert (int(data["simulation_ticks"]) == 0) == paused, "incorrect pause mode"
        if "simulation_steps" in frames[0]:
            assert sum(row["simulation_steps"] for row in frames) == int(data["simulation_ticks"]), "simulation step accounting mismatch"
        if not paused:
            if not allow_simulation_lag:
                assert 0.95 <= float(data["simulation_completion_ratio"]) <= 1.05, "incorrect simulation rate"
            if data["transport_async_enabled"] == "1":
                assert int(data["transport_async_completed"]) > 0, "no async results published"
                assert int(data["transport_async_max_age_ticks"]) == int(data.get("transport_async_publication_delay_ticks", "1")), "publication boundary changed"
        pauses = simulation_pauses(frames)
        wait_frames = (str(int(sum(row["transport_wait"] for row in frames)))
                       if "transport_wait" in frames[0] else "unavailable")
        print(f"  simulation pauses: runs={len(pauses)} >100ms={sum(value > 100 for value in pauses)} "
              f"longest={max(pauses, default=0):.2f}ms total={sum(pauses):.2f}ms "
              f"transport-wait-frames={wait_frames}")
        if max_simulation_pause_ms is not None:
            assert math.isfinite(max_simulation_pause_ms) and max_simulation_pause_ms >= 0, "invalid simulation pause budget"
            assert max(pauses, default=0) <= max_simulation_pause_ms, "simulation motion pause exceeded budget"
        worst = max(frames, key=lambda row: row["frame_ms"])
        # Regional views intentionally omit local vehicle/pedestrian jobs.
        # Older reports predate the explicit visibility field; >=15km height
        # is unambiguously beyond their local-road range at every aspect ratio.
        actors_required = data.get("local_road_layer_enabled",
            "0" if float(data["camera_height"]) >= 15000 else "1") == "1"
        if data.get("road_activity_async_enabled") == "1" and actors_required:
            assert int(data["road_activity_async_completed"]) > 0, "actor worker never published"
            assert int(data["road_activity_async_running"]) <= 1 and int(data["road_activity_async_queued"]) <= 1, "actor queue unbounded"
            if "road_activity_async_expired" in data:
                assert float(data["road_activity_async_max_publication_age_ms"]) <= 250, "stale actor pose published"
                if float(data["camera_height"]) < 320:
                    # The legacy 1500 m arc exits Shinkyo; do not mistake an
                    # empty out-of-city endpoint for an actor worker failure.
                    # CityLoop remains in the city and must never publish empty.
                    in_city_endpoint = data.get("perf_wide_pan") != "1" or data.get("perf_city_loop") == "1"
                    # In current captures async road activity enables compact
                    # instances. The old mesh then contains flow ribbons only,
                    # so its vertex/empty counters cannot establish actor draw.
                    compact_instances = all(key in data for key in (
                        "road_activity_async_actor_completed",
                        "compact_actor_visible_last_frame",
                        "compact_actor_draws_last_frame"))
                    if compact_instances:
                        assert int(data["road_activity_async_actor_completed"]) > 0, "actor worker never published instances"
                        assert (int(data["road_activity_async_max_published_vehicles"]) +
                                int(data["road_activity_async_max_published_pedestrians"])) > 0, "actor worker published no actors"
                        if in_city_endpoint:
                            assert int(data["compact_actor_visible_last_frame"]) > 0, "no compact actors visible"
                            assert int(data["compact_actor_draws_last_frame"]) > 0, "no compact actor draws"
                    else:
                        if "road_activity_async_nonempty_completed" in data:
                            assert int(data["road_activity_async_nonempty_completed"]) > 0, "actor worker only published empty meshes"
                        if in_city_endpoint:
                            assert int(data["road_activity_async_last_vertices"]) > 0, "actor mesh empty"
                        if data.get("perf_city_loop") == "1":
                            assert int(data["road_activity_async_empty_completed"]) == 0, "in-city actors disappeared during traversal"
            print("  actor worker: completed=" + data["road_activity_async_completed"] +
                  " discarded=" + data["road_activity_async_discarded"] +
                  " coalesced=" + data["road_activity_async_coalesced"] +
                  " max-publication-age-ms=" + data["road_activity_async_max_publication_age_ms"])
        print(f"{root.name}/{report.parent.name}: async={data['transport_async_enabled']} "
              f"FPS={float(data['fps']):.1f} p99={float(data['frame_time_p99_ms']):.2f}ms "
              f"1%low={float(data['fps_1p_low']):.1f} max={worst['frame_ms']:.2f}ms "
              f">100ms={sum(row['frame_ms'] > 100 for row in frames)} "
              f"completion={float(data['simulation_completion_ratio']):.3f}")
        print(f"  requested=x{0 if paused else expected_speed} "
              f"effective=x{float(data['simulation_completion_ratio']) * expected_speed:.3f} "
              f"frames>20ms={100 * sum(row['frame_ms'] > 20 for row in frames) / len(frames):.1f}% "
              f"frames>33.3ms={100 * sum(row['frame_ms'] > 1000 / 30 for row in frames) / len(frames):.1f}%")
        print("  mean: " + " ".join(f"{key}={mean(row[key] for row in frames):.3f}" for key in phases))
        print("  worst: " + " ".join(f"{key}={worst[key]:.3f}" for key in phases))
        if subsets:
            print("  subsets of other (not additive): " + " ".join(
                f"{key}={mean(row[key] for row in frames):.3f}" for key in subsets))
        coarse = tuple(key for key in ("pump_ms", "pre_sim_ms", "post_sim_ms", "prepare_draw_ms", "road_activity_ms") if key in frames[0])
        if coarse:
            print("  coarse CPU regions (overlap LOD/native UI subsets): " + " ".join(
                f"{key}={mean(row[key] for row in frames):.3f}" for key in coarse))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roots", type=Path, nargs="+")
    parser.add_argument("--expected-speed", type=int, choices=(1, 2, 10, 100), default=1)
    parser.add_argument("--expected-fixture", choices=("Shinkyo", "Hachiyo 80M"), default="Shinkyo")
    parser.add_argument("--allow-simulation-lag", action="store_true",
                        help="Report speed shortfall in stress tests without accepting it as full speed")
    parser.add_argument("--max-simulation-pause-ms", type=float,
                        help="Fail on consecutive rendered time without sim ticks; excludes intentional pause")
    args = parser.parse_args()
    for root in args.roots:
        analyze(root, args.expected_speed, args.allow_simulation_lag, args.max_simulation_pause_ms, args.expected_fixture)
