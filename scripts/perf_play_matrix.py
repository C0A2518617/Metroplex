#!/usr/bin/env python3
"""Measure visible 1080p play from the same population-zero save on Windows."""
import argparse
import csv
import ctypes
from ctypes import wintypes as w
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import time

from construction_battery import read_perf

ROOT = Path(__file__).resolve().parents[1]
CASES = ("idle", "roads", "rail", "growth")


def schedule(case, coastal_play=False, city_funds=False):
    if case == "idle":
        return [], None
    if case == "growth":
        return [
            "0 zone_frontage 40 2 380 18 residential 2",
            "4 zone_frontage 40 -18 380 -2 commercial 1",
            "8 speed 10",
        ], 3
    actions = [] if coastal_play else ["0 terrain_level -350 320 450 10"]
    first_step = len(actions)+1
    start, left, top, width, spacing = (0, 30, 60, 45, 80) if coastal_play else (8, -620, 120, 80, 100)
    for i in range(24):
        row, col = divmod(i, 8)
        z, x = top + row * spacing, left + col * width
        if case == "rail":
            cmd = f"rail {x} {z} {x+width} {z} lanes={1 if city_funds else 2} ground"
        else:
            cmd = f"road {x} {z} {x+width} {z} local"
        actions.append(f"{start+i*2.5:g} {cmd}")
    return actions, first_step


def visible_window(pid):
    user32 = ctypes.WinDLL("user32")
    user32.GetForegroundWindow.restype = w.HWND
    user32.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
    user32.IsWindowVisible.argtypes = [w.HWND]
    user32.IsIconic.argtypes = [w.HWND]
    user32.GetClientRect.argtypes = [w.HWND, ctypes.POINTER(w.RECT)]
    foreground = user32.GetForegroundWindow()
    found = []
    callback = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)

    @callback
    def visit(hwnd, _):
        owner = w.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        rect = w.RECT()
        if (owner.value == pid and user32.IsWindowVisible(hwnd)
                and not user32.IsIconic(hwnd) and user32.GetClientRect(hwnd, ctypes.byref(rect))
                and rect.right >= 800 and rect.bottom >= 500):
            found.append({"width":rect.right,"height":rect.bottom,"foreground":hwnd == foreground})
        return True

    user32.EnumWindows(visit, 0)
    return max(found, key=lambda p: p["width"]*p["height"], default=None)


class Counters:
    """PDH reports sampled utilisation directly, including per-process 3D engines."""
    class Value(ctypes.Structure):
        _fields_ = [("status",w.DWORD),("value",ctypes.c_double)]

    def __init__(self):
        self.dll = ctypes.WinDLL("pdh")
        self.query = w.HANDLE()
        self.cpu, self.gpu = w.HANDLE(), w.HANDLE()
        if self.dll.PdhOpenQueryW(None,0,ctypes.byref(self.query)) != 0:
            return
        for path,counter in [(r"\Processor(_Total)\% Processor Time", self.cpu),
                             (r"\GPU Engine(*)\Utilization Percentage",self.gpu)]:
            self.dll.PdhAddEnglishCounterW(self.query,ctypes.c_wchar_p(path),0,ctypes.byref(counter))
        self.dll.PdhCollectQueryData(self.query)

    def sample(self,pid):
        if not self.query or self.dll.PdhCollectQueryData(self.query) != 0:
            return {}
        result = {}
        value = self.Value()
        if self.cpu and self.dll.PdhGetFormattedCounterValue(self.cpu,0x200,None,ctypes.byref(value)) == 0:
            if value.status <= 1:
                result["system_cpu_pct"] = value.value
        if self.gpu:
            size,count = w.DWORD(),w.DWORD()
            self.dll.PdhGetFormattedCounterArrayW(self.gpu,0x200,ctypes.byref(size),ctypes.byref(count),None)
            if size.value:
                class Item(ctypes.Structure):
                    _fields_ = [("name",ctypes.c_wchar_p),("value",Counters.Value)]
                buf = ctypes.create_string_buffer(size.value)
                if self.dll.PdhGetFormattedCounterArrayW(self.gpu,0x200,ctypes.byref(size),ctypes.byref(count),buf) == 0:
                    items = ctypes.cast(buf,ctypes.POINTER(Item))
                    values = [items[i].value.value for i in range(count.value)
                              if items[i].value.status <= 1 and items[i].name.startswith(f"pid_{pid}_")
                              and items[i].name.endswith("_engtype_3D")]
                    if values:
                        result["game_peak_3d_engine_pct"] = max(values)
        return result

    def close(self):
        if self.query:
            self.dll.PdhCloseQuery(self.query)


def read_rows(path):
    with path.open(encoding="utf-8-sig",newline="") as file:
        return list(csv.DictReader(file))


def summarize(case, directory, actions, first_step):
    steps, perf = read_perf(directory/"perf.txt")
    rows = read_rows(directory/"perf.txt.frames.csv")
    if len(rows) != int(perf["frames"]):
        raise ValueError("incomplete frame capture")
    start = int(steps[first_step]["frame"]) if first_step in steps else None
    lead_ms = 0
    if start is not None:
        lead_ms = sum(float(r["frame_ms"]) for r in rows if int(r["sample_rendered_frame"]) < start)
        rows = [r for r in rows if int(r["sample_rendered_frame"]) >= start]
    # Include the full frame that crosses the 64-second boundary.
    measured = []
    duration = 0
    for row in rows:
        ms = float(row["frame_ms"])
        if not math.isfinite(ms) or ms <= 0:
            raise ValueError(f"invalid frame time {ms}")
        measured.append(row)
        duration += ms
        if duration >= 64000:
            break
    ordered = sorted(float(r["frame_ms"]) for r in measured)
    if not ordered:
        raise ValueError("no measured frames")
    def percentile(p):
        return ordered[math.ceil(len(ordered)*p)-1]
    def low(p):
        return 1000/statistics.mean(ordered[-math.ceil(len(ordered)*p):])
    def sample_stats(values):
        return {"n":len(values),"mean":statistics.mean(values),
                "median":statistics.median(values),"max":max(values)} if values else None
    telemetry = read_rows(directory/"perf.txt.telemetry.csv")
    measured_telemetry = [r for r in telemetry if lead_ms <= float(r["seconds"])*1000 <= lead_ms+duration]
    population = [int(r["population"]) for r in telemetry if r.get("population")]
    measured_population = [int(r["population"]) for r in measured_telemetry]
    errors = []
    if duration < 60000:
        errors.append("less than 60 measured seconds")
    if len(steps)!=len(actions) or any(s.get("result")!="success" for s in steps.values()):
        errors.append("missing or unsuccessful scheduled command")
    if not population or population[0]!=0 or (case!="growth" and any(population)):
        errors.append("population-zero fixture mismatch")
    if case == "growth" and (not measured_population or max(measured_population)==0):
        errors.append("no observed growth")
    if any(abs(float(r["render_scale"])-1)>1e-5 for r in measured):
        errors.append("internal resolution changed")
    usage = json.loads((directory/"os-samples.json").read_text(encoding="utf-8"))
    completed = next((line for line in reversed((directory/"stdout.log").read_text(encoding="utf-8",errors="replace").splitlines())
                      if "Perf capture wrote" in line),None)
    wall_end = ((directory/"perf.txt").stat().st_mtime if completed is None else
                datetime.fromisoformat(completed[1:completed.index("]")]).replace(tzinfo=timezone.utc).timestamp())
    wall_start = wall_end-float(perf["wall_seconds"])+lead_ms/1000
    usage = [s for s in usage if wall_start+2 <= s["utc_seconds"] <= wall_start+duration/1000]
    if not usage or not all(s.get("window",{}).get("foreground") for s in usage):
        errors.append("foreground game window not observed throughout sampled measurement")
    if perf.get("width")!="1920" or perf.get("height")!="1080":
        errors.append("output resolution mismatch")
    if perf.get("graphics")!="1":
        errors.append("Medium quality preset mismatch")
    cpu_fields = ("simulation_ms","render_call_ms","native_ui_ms","web_snapshot_ms",
                  "overview_install_ms","terrain_stream_cpu_ms","water_stream_cpu_ms",
                  "terrain_upload_ms","water_upload_ms","rail_set_ms","vegetation_install_ms",
                  "building_detail_stage_ms","input_frame_wait_ms","loop_input_wait_ms",
                  "resource_creation_ms","frame_fence_wait_ms","present_ms","commands_ms",
                  "rail_worker_ms","gpu_ms","gpu_ground_ms","gpu_post_ms")
    timings = {}
    for key in cpu_fields:
        vals = [float(r[key]) for r in measured if r.get(key) not in (None,"")]
        if key.startswith("gpu_"):
            vals = [v for v in vals if v>0]
        timings[key] = sample_stats(vals)
    summary = {
        "case":case,"valid":not errors,"errors":errors,"elapsed_seconds":duration/1000,
        "frames":len(ordered),"average_fps":len(ordered)*1000/duration,
        "median_fps":1000/statistics.median(ordered),"p95_ms":percentile(.95),
        "p99_ms":percentile(.99),"p999_ms":percentile(.999),"1pct_low_fps":low(.01),
        "0_1pct_low_fps":low(.001),"max_ms":ordered[-1],
        "stalls":{str(t):sum(x>=t for x in ordered) for t in (50,100,250,1000)},
        "population_start":population[0] if population else None,
        "population_end":measured_population[-1] if measured_population else None,"gpu":perf.get("gpu"),
        "measurement_tick_first":int(measured[0]["absolute_tick_begin"]),
        "measurement_tick_last":int(measured[-1]["absolute_tick_end"]),
        "visual_budget_tier_frames_full_capture":{str(tier):int(perf[f"gpu_budget_tier_{tier}_frames"])
                                            for tier in range(4) if f"gpu_budget_tier_{tier}_frames" in perf},
        "os_alignment":"capture report write time" if completed is None else "capture completion log",
        "timings_ms":timings,
        "os_during_measurement":{k:sample_stats([s[k] for s in usage if k in s])
                         for k in ("system_cpu_pct","game_peak_3d_engine_pct")},
        "native_telemetry_bytes":{k:sample_stats([int(r[k]) for r in measured_telemetry if int(r.get(k,0))>0])
                                  for k in ("working_set","private_bytes","local_vram")},
        "executed":steps,
    }
    (directory/"summary.json").write_text(json.dumps(summary,indent=2),encoding="utf-8")
    return summary


def run_case(args, case):
    directory = (args.output/case).resolve()
    directory.mkdir(parents=True,exist_ok=False)
    profile = directory/"profile"/"Metroplex"
    profile.mkdir(parents=True)
    (profile/"visual_inspector.ini").write_text("renderPurpose=0\nrenderScale=1\ndynamicResolutionMinimum=1\n",encoding="ascii")
    actions, first_step = schedule(case, args.coastal_play, args.city_funds)
    script = directory/"actions.txt"
    script.write_text("\n".join(actions)+"\n",encoding="utf-8")
    cmd = [str(args.exe.resolve()),f"--perf-city-source={args.save.resolve()}","--perf-ui-soak",
           f"--perf-profile={profile.parent}",
           "--perf-scenario=static",f"--perf-capture={directory/'perf.txt'}",
           "--perf-seconds=78","--perf-warmup=120",
           "--perf-require-ready-scene","--perf-require-ready-building-details","--perf-fixed-speed=1",
           "--perf-fixed-ui","--perf-no-ui-preview","--perf-still-camera",
           "--borderless","--perf-width=1920","--perf-height=1080","--perf-camera-height=280",
           f"--perf-camera-x={210 if args.coastal_play or case=='growth' else -350}",
           f"--perf-camera-z={0 if case=='growth' else 140 if args.coastal_play else 280}","--perf-camera-pitch=0.93",
           "--time-of-day=12","--weather=clear",
           f"--hitch-threshold-ms={25 if args.coastal_play else 8}",*args.extra]
    if not args.coastal_play and case != "growth":
        cmd.append("--perf-warmup-paused")
    if actions:
        cmd.append(f"--perf-build-script={script}")
        if args.city_funds:
            cmd.append("--perf-build-script-city-funds")
    record = {"cmd":cmd,"save_sha256":hashlib.sha256(args.save.read_bytes()).hexdigest(),
              "exe_sha256":hashlib.sha256(args.exe.read_bytes()).hexdigest(),
              "virtual_material_override":os.environ.get("METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL"),
              "shader_hashes":{p.name:hashlib.sha256(p.read_bytes()).hexdigest()
                               for p in sorted((args.exe.parent/"shaders").glob("*.cso"))}}
    (directory/"run.json").write_text(json.dumps(record,indent=2),encoding="utf-8")
    env = dict(os.environ,LOCALAPPDATA=str(profile.parent))
    counters = Counters()
    samples = []
    completed_at = None
    exit_after_capture = False
    with (directory/"stdout.log").open("w",encoding="utf-8") as log:
        game = subprocess.Popen(cmd,cwd=args.exe.parent,env=env,stdout=log,stderr=subprocess.STDOUT)
        t0 = time.monotonic()
        try:
            while game.poll() is None:
                elapsed = time.monotonic()-t0
                if elapsed>args.timeout:
                    raise TimeoutError(f"{case}: game exceeded {args.timeout}s")
                if completed_at is None and all((directory/name).is_file() for name in
                        ("perf.txt","perf.txt.frames.csv","perf.txt.telemetry.csv")):
                    completed_at = elapsed
                if completed_at is not None and elapsed-completed_at > 12:
                    exit_after_capture = True
                    break
                sample = {"launch_seconds":elapsed,"utc_seconds":time.time(),**counters.sample(game.pid)}
                window = visible_window(game.pid)
                if window:
                    sample["window"] = window
                samples.append(sample)
                try:
                    game.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    pass
        finally:
            if game.poll() is None:
                game.kill()
                game.wait()
            counters.close()
            (directory/"os-samples.json").write_text(json.dumps(samples,indent=2),encoding="utf-8")
    if exit_after_capture:
        (directory/"exit.txt").write_text("Stopped isolated game after completed capture and 12s shutdown wait.\n",encoding="ascii")
    elif game.returncode:
        raise RuntimeError(f"{case}: game exit {game.returncode}")
    return summarize(case,directory,actions,first_step)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe",type=Path,default=ROOT/"build/web-ui-release/bin/metroplex.exe")
    parser.add_argument("--save",type=Path,required=True)
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--case",action="append",choices=CASES)
    parser.add_argument("--coastal-play",action="store_true",
                        help="Matsuzaki Connections fixture, continuous construction without terrain preparation")
    parser.add_argument("--city-funds",action="store_true",
                        help="Use normal save finances and a single-track construction workload")
    parser.add_argument("--extra",action="append",default=[])
    parser.add_argument("--timeout",type=int,default=300)
    args = parser.parse_args()
    args.exe = args.exe.resolve(strict=True)
    args.save = args.save.resolve(strict=True)
    failed = False
    for case in args.case or CASES:
        print(f"START {case}",flush=True)
        try:
            summary = run_case(args,case)
            failed |= not summary["valid"]
            print(f"{case}: p99={summary['p99_ms']:.3f}ms valid={summary['valid']} {summary['errors']}",flush=True)
        except (OSError,RuntimeError,ValueError,KeyError,StopIteration) as exc:
            failed = True
            print(f"{case}: {exc}",flush=True)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
