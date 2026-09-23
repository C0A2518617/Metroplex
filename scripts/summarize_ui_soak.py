import csv, json, math, sys
from pathlib import Path
root = Path(sys.argv[1])
completed = json.loads((root/"completed.json").read_text(encoding="utf-8-sig"))
assert completed["ExitCode"] == 0, "Soak did not exit successfully"
fields = dict(line.split("=",1) for line in (root/"result.txt").read_text().splitlines() if "=" in line)
if "authored_upload_readback_verified" in fields:
    assert fields["authored_upload_readback_verified"] == "1", "GPU upload readback was not verified"
if "dynamic_transport_readback_verified" in fields:
    assert fields["dynamic_transport_readback_verified"] == "1", "Dynamic transport GPU readback was not verified"
if "gpu_shadow_ms" in fields:
    phases = [float(fields[f"gpu_{phase}_ms"]) for phase in
              ("shadow", "terrain_roads", "buildings", "water", "post", "native_ui")]
    assert all(math.isfinite(value) and value >= 0 for value in phases), "Invalid GPU phase timing"
    assert sum(phases) <= float(fields["gpu_ms"]) + .001, "GPU phases exceed whole frame"
frames = list(csv.DictReader((root/"result.txt.frames.csv").open()))
telemetry = list(csv.DictReader((root/"result.txt.telemetry.csv").open()))
processes = list(csv.DictReader((root/"process_tree.csv").open()))
assert frames and telemetry and processes, "Missing soak samples"
assert sum(float(f["frame_ms"]) for f in frames) / 1000 >= completed["Seconds"] - .1, "Capture ended too early"
by_speed = {}
for speed in sorted(set(f["speed"] for f in frames), key=int):
    times = sorted(float(f["frame_ms"]) for f in frames if f["speed"] == speed)
    by_speed[speed] = {"frames":len(times), "seconds":sum(times)/1000, "fps":len(times)*1000/sum(times), "p99_ms":times[math.ceil(.99*len(times))-1],
                       "maximum_ms":max(times), "frames_over_100ms":sum(t > 100 for t in times),
                       "frames_over_500ms":sum(t > 500 for t in times)}
simulation_by_speed = {}
for previous, current in zip(telemetry, telemetry[1:]):
    if previous["speed"] != current["speed"]:
        continue
    wall = float(current["seconds"]) - float(previous["seconds"])
    ticks = int(current["tick"]) - int(previous["tick"])
    speed = previous["speed"]
    if wall <= 0 or ticks < 0:
        continue
    group = simulation_by_speed.setdefault(speed, {"wall_seconds":0.0, "ticks":0})
    group["wall_seconds"] += wall
    group["ticks"] += ticks
for speed, group in simulation_by_speed.items():
    requested = group["wall_seconds"] * int(speed)
    simulated = group["ticks"] / 20.0
    group["simulated_seconds"] = simulated
    group["requested_seconds"] = requested
    group["completion_ratio"] = simulated / requested if requested else 0.0
    group["ticks_per_wall_second"] = group["ticks"] / group["wall_seconds"]
ready_seen = False
for row in telemetry:
    assert int(row["save_failures"]) == 0
    if row["web_ready"] == "1":
        ready_seen = True
    elif ready_seen:
        raise AssertionError("Web UI lost readiness after startup")
assert ready_seen, "Web UI never became ready"
result = {"completion":completed,"metrics":fields,"speed_groups":by_speed,
          "simulation_speed_groups":simulation_by_speed,"last_telemetry":telemetry[-1]}
for key in ("working_set","private_bytes","dedicated_gpu_bytes"):
    values = [int(row[key]) for row in processes if row.get(key)]
    result[key] = {"first":values[0], "last":values[-1], "maximum":max(values)} if values else None
def trend(rows, key):
    samples = [(float(row["seconds"]), int(row[key])) for row in rows if row.get(key)]
    if len(samples) < 4:
        return None
    window = min(4, max(2, len(samples)//4))
    first_mean = sum(value for _, value in samples[:window]) / window
    last_mean = sum(value for _, value in samples[-window:]) / window
    tail = samples[len(samples)//2:]
    mean_x = sum(x for x, _ in tail) / len(tail)
    mean_y = sum(y for _, y in tail) / len(tail)
    denominator = sum((x-mean_x)**2 for x, _ in tail)
    slope_per_second = (sum((x-mean_x)*(y-mean_y) for x, y in tail) /
                        denominator) if denominator else 0.0
    slope_mib_per_minute = slope_per_second * 60 / (1024*1024)
    return {"samples":len(samples), "first_window_mean":round(first_mean),
            "last_window_mean":round(last_mean),
            "window_growth_bytes":round(last_mean-first_mean),
            "tail_slope_mib_per_minute":slope_mib_per_minute,
            "plateau_candidate":abs(slope_mib_per_minute) <= 8.0}
result["memory_trends"] = {key:trend(processes, key) for key in
                           ("working_set","private_bytes","dedicated_gpu_bytes")}
result["app_memory_trends"] = {key:trend(telemetry, key) for key in
                               ("working_set","private_bytes","local_vram")}
if "autosave_successes" in fields:
    assert int(fields["autosave_failures"]) == 0
    assert int(fields["autosave_successes"]) == int(fields["autosave_requests"])
    result["autosave"] = {key:float(fields[key]) if key.endswith("_ms") else int(fields[key])
                          for key in ("autosave_requests","autosave_successes",
                                      "autosave_failures","autosave_last_capture_ms",
                                      "autosave_last_write_ms","autosave_max_capture_ms",
                                      "autosave_max_write_ms")}
if completed.get("ConstructionCycle"):
    assert fields.get("construction_cycle_requested") == "1"
    assert fields.get("construction_cycle_completed") == "1", fields.get("construction_cycle_stage")
    for key in ("construction_road_built", "construction_zone_built",
                "construction_civic_built", "construction_station_built",
                "construction_track_built", "construction_save_reloaded"):
        assert fields.get(key) == "1", f"Construction acceptance failed: {key}"
    assert int(fields["construction_ui_clicks"]) >= 14
    assert int(fields["construction_world_clicks"]) >= 10
    assert int(fields["construction_road_segments_added"]) > 0
    assert int(fields["construction_rail_edges_added"]) > 0
    assert fields["construction_saved_hash"] == fields["construction_reloaded_hash"]
    result["construction_acceptance"] = {
        key: fields[key] for key in fields if key.startswith("construction_")
    }
result["notes"] = "Process-tree working sets include shared pages; use private bytes for allocation trends. DXGI local VRAM is parent-only; dedicated_gpu_bytes includes child processes. With ConstructionCycle, the fixed selector harness clicks the shipped Web UI and world input follows the ordinary authoritative construction path."
(root/"summary.json").write_text(json.dumps(result,indent=2),encoding="utf-8")
print(json.dumps(result,indent=2))
