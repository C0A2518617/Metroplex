#!/usr/bin/env python3
"""One-command verification pack for a machine (a 3080 box, a laptop, ...).

Runs, in order: machine info, tests (optional), the construction batteries on a new world, a big-city capture,
then writes summary.md and a zip of every log. Standard library only. Everything lands in out/verify/<stamp>-<pc>/
and, when OneDrive is present, a copy goes to <OneDrive>/Metroplex/records/<stamp>-<pc>/.

Usage (from the repository root, after .\\build.bat build):
    scripts\\verify_machine.bat                 full pack
    scripts\\verify_machine.bat --quick         about 10 minutes: two batteries, short big-city run
    scripts\\verify_machine.bat --skip-tests    skip build.bat test-fast
    scripts\\verify_machine.bat --bigcity-save D:\\path\\bigcity.mplxsave
"""
import argparse
import csv
import datetime
import os
import re
import shutil
import statistics
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / "build" / "web-ui-release" / "bin" / "metroplex.exe"
NEWWORLD = ROOT / "out" / "newworld" / "result" / "named-city.mplxsave"
# Reference numbers measured on the 7530U (Radeon iGPU) on 2026-11-05, master d112c5ce.
REFERENCE_7530U = {
    "bigcity_p99_ms": 44.0, "bigcity_gpu_ms": 40.0, "bigcity_scale": 0.35,
    "empty_p50_ms": 15.0,
}
BATTERIES_FULL = ["rail_ground", "rail_hills", "rail_structures", "stations_depot", "roads", "zones", "terrain", "growth"]
BATTERIES_QUICK = ["rail_hills", "stations_depot"]
BIGCITY_CANDIDATES = [
    ROOT / "out" / "zm-both" / "checkpoint.mplxsave",
]


def powershell(command):
    result = subprocess.run(["powershell", "-NoProfile", "-Command", command], capture_output=True, text=True,
                            encoding="utf-8", errors="replace")
    return result.stdout.strip()


def machine_info():
    lines = [
        f"computer: {os.environ.get('COMPUTERNAME', '?')}",
        "cpu: " + powershell("(Get-CimInstance Win32_Processor | Select-Object -First 1).Name"),
        "cores/threads: " + powershell("$p=Get-CimInstance Win32_Processor | Select-Object -First 1; \"$($p.NumberOfCores)/$($p.NumberOfLogicalProcessors)\""),
        "ram_gb: " + powershell("[math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1GB,1)"),
        "gpu: " + powershell("(Get-CimInstance Win32_VideoController | ForEach-Object { $_.Name + ' (driver ' + $_.DriverVersion + ')' }) -join '; '"),
        "os: " + powershell("(Get-CimInstance Win32_OperatingSystem).Caption + ' ' + (Get-CimInstance Win32_OperatingSystem).Version"),
    ]
    git = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "status", "--porcelain"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    branch = subprocess.run(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    lines.append(f"git: {branch} {git}{' (uncommitted changes present)' if dirty else ''}")
    return "\n".join(lines)


def kill_game():
    subprocess.run(["powershell", "-NoProfile", "-Command",
                    "Get-Process metroplex -ErrorAction SilentlyContinue | Stop-Process -Force"], capture_output=True)


def percentiles(frames_csv, skip=200):
    rows = list(csv.DictReader(open(frames_csv, encoding="utf-8")))[skip:]
    values = sorted(float(r["frame_ms"]) for r in rows if r.get("frame_ms"))
    if not values:
        return None
    n = len(values)
    p = lambda q: values[max(0, int(n * q) - 1)]
    return {"frames": n, "p50": values[n // 2], "p99": p(0.99), "p999": p(0.999), "max": values[-1]}


def run_logged(command, log_path, timeout):
    print(">", " ".join(str(c) for c in command), flush=True)
    with open(log_path, "w", encoding="utf-8", errors="replace") as log:
        try:
            return subprocess.run(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            log.write("\nTIMEOUT\n")
            return 124


def ensure_newworld(out_dir):
    if NEWWORLD.exists():
        return True
    shutil.rmtree(ROOT / "out" / "newworld", ignore_errors=True)
    code = run_logged([sys.executable, "-I", str(ROOT / "scripts" / "test_natural_new_game.py"), "--exe", str(EXE),
                       "--output", str(ROOT / "out" / "newworld")], out_dir / "newworld.log", 900)
    return code == 0 and NEWWORLD.exists()


def find_bigcity(arg):
    candidates = [Path(arg).resolve()] if arg else []
    candidates += BIGCITY_CANDIDATES
    onedrive = os.environ.get("OneDrive") or str(Path.home() / "OneDrive")
    candidates.append(Path(onedrive) / "Metroplex" / "saves" / "bigcity-9600.mplxsave")
    for candidate in candidates:
        if candidate.exists():
            return candidate
    return None


def run_bigcity(save, out_dir, name, env_extra, seconds, warmup):
    directory = out_dir / name
    shutil.rmtree(directory, ignore_errors=True)
    (directory / "profile").mkdir(parents=True)
    (directory / "temp").mkdir()
    env = os.environ.copy()
    env.update(env_extra)
    env["LOCALAPPDATA"] = str(directory / "profile")
    env["TEMP"] = env["TMP"] = str(directory / "temp")
    command = [str(EXE), f"--perf-city-source={save}", "--perf-scenario=static", "--perf-ui-soak",
               f"--perf-profile={directory / 'profile'}", f"--perf-capture={directory / 'perf.txt'}",
               f"--perf-seconds={seconds}", f"--perf-warmup={warmup}", "--perf-width=1920", "--perf-height=1080",
               "--perf-camera-height=145", "--perf-camera-x=0", "--perf-camera-z=0", "--perf-camera-pitch=0.72",
               "--perf-camera-yaw=0", "--perf-camera-fov=0.7330382858376184", "--perf-fixed-speed=1",
               "--perf-warmup-paused", "--perf-no-ui-preview", "--perf-still-camera", "--perf-fixed-ui"]
    kill_game()
    print(">", name, flush=True)
    try:
        subprocess.run(command, cwd=EXE.parent, env=env, timeout=600, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        pass
    kill_game()
    perf = directory / "perf.txt"
    result = {}
    if perf.exists():
        for line in perf.read_text(encoding="utf-8", errors="replace").splitlines():
            if "=" in line:
                key, _, value = line.partition("=")
                result[key] = value
    frames = directory / "perf.txt.frames.csv"
    if frames.exists():
        result["_percentiles"] = percentiles(frames, skip=20)
    logs = list(directory.rglob("metroplex.log"))
    if logs:
        scales = re.findall(r"3D render resolution: .*scale=([\d.]+)", logs[0].read_text(encoding="utf-8", errors="replace"))
        result["_final_scale"] = scales[-1] if scales else "?"
    return result


def battery_summary(out_dir):
    lines = []
    for directory in sorted(out_dir.glob("*-off-01")):
        csv_path = directory / "perf.txt.frames.csv"
        if csv_path.exists():
            stats = percentiles(csv_path)
            if stats:
                lines.append(f"| {directory.name[:-7]} | {stats['frames']} | {stats['p50']:.1f} | {stats['p99']:.1f} | "
                             f"{stats['p999']:.1f} | {stats['max']:.0f} | {1000.0 / stats['p99']:.1f} |")
    return lines


def hitch_ranking(out_dir, limit=14):
    totals = {}
    for log in out_dir.glob("*-off-01/profile/Metroplex/logs/metroplex.log"):
        for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
            match = re.search(r"Hitch: (\S+) ([\d.]+) ms", line)
            if match:
                entry = totals.setdefault(match.group(1), [0, 0.0, 0.0])
                entry[0] += 1
                entry[1] += float(match.group(2))
                entry[2] = max(entry[2], float(match.group(2)))
    rows = sorted(totals.items(), key=lambda kv: -kv[1][2])[:limit]
    return [f"| {name} | {v[0]} | {v[2]:.0f} | {v[1]:.0f} |" for name, v in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--quick", action="store_true")
    parser.add_argument("--skip-tests", action="store_true")
    parser.add_argument("--no-battery", action="store_true")
    parser.add_argument("--no-bigcity", action="store_true")
    parser.add_argument("--bigcity-save")
    parser.add_argument("--out")
    args = parser.parse_args()
    if not EXE.exists():
        print(f"metroplex.exe not found at {EXE}. Run .\\build.bat build first.")
        return 2
    stamp = datetime.datetime.now().strftime("%Y%m%d%H%M")
    pc = os.environ.get("COMPUTERNAME", "pc")
    out_dir = (Path(args.out) if args.out else ROOT / "out" / "verify" / f"{stamp}-{pc}").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    summary = [f"# Verification pack {stamp} {pc}", "", "## Machine", "```", machine_info(), "```", ""]
    print("\n".join(summary), flush=True)

    if not args.skip_tests:
        print("== tests (build.bat test-fast)", flush=True)
        code = run_logged(["powershell", "-NoProfile", "-Command", ".\\build.bat test-fast"], out_dir / "test-fast.log", 1800)
        tail = (out_dir / "test-fast.log").read_text(encoding="utf-8", errors="replace").splitlines()[-12:]
        failed = [l.strip() for l in tail if "(Failed)" in l or "(Timeout)" in l or "FAILED" in l]
        summary += ["## Tests (test-fast)", f"exit code {code}", "```", *(failed or ["no failures listed"]), "```",
                    "Known failure on every machine: metroplex_visual_inspector_tests.", ""]

    if not args.no_battery:
        print("== construction batteries", flush=True)
        if not ensure_newworld(out_dir):
            summary += ["## Batteries", "Could not create the new-world save (see newworld.log).", ""]
        else:
            battery_dir = out_dir / "battery"
            names = BATTERIES_QUICK if args.quick else BATTERIES_FULL
            command = [sys.executable, "-I", str(ROOT / "scripts" / "construction_battery.py"), "--no-ab",
                       "--city-source", str(NEWWORLD), "--output", str(battery_dir)]
            for name in names:
                command += ["--battery", name]
            run_logged(command, out_dir / "battery.log", 7200)
            summary += ["## Construction batteries (new world, population 0)", "",
                        "| scenario | frames | p50 ms | p99 ms | p99.9 ms | max ms | 1% low fps |", "|---|---:|---:|---:|---:|---:|---:|",
                        *battery_summary(battery_dir), "",
                        "Largest hitches (name, count, max ms, sum ms). 3080 reference from the dev laptop: terrain-hydrology 330-450 ms "
                        "and terrain-deferred-flush 627-797 ms per 4-lane rail before the asynchronous fix.", "",
                        "| hitch | count | max ms | sum ms |", "|---|---:|---:|---:|", *hitch_ranking(battery_dir), ""]

    if not args.no_bigcity:
        print("== big city", flush=True)
        save = find_bigcity(args.bigcity_save)
        if save is None:
            summary += ["## Big city (population about 9,600)", "Save not found. Pass --bigcity-save or put it at "
                        "OneDrive/Metroplex/saves/bigcity-9600.mplxsave.", ""]
        else:
            seconds, warmup = (15, 100) if args.quick else (40, 400)
            summary += ["## Big city (population about 9,600, 1920x1080, camera 145 m)", f"save: {save}", "",
                        "| run | p50 ms | p99 ms | 1% low fps | gpu ms | building colour ms | final render scale |", "|---|---:|---:|---:|---:|---:|---:|"]
            for name, env_extra in (("bigcity-default", {}),
                                    ("bigcity-fixed-resolution", {"METROPLEX_DYNAMIC_RESOLUTION": "0"})):
                result = run_bigcity(save, out_dir, name, env_extra, seconds, warmup)
                pc_stats = result.get("_percentiles") or {}
                if pc_stats:
                    summary.append(f"| {name} | {pc_stats['p50']:.1f} | {pc_stats['p99']:.1f} | {1000.0 / pc_stats['p99']:.1f} | "
                                   f"{float(result.get('gpu_ms', 0)):.1f} | {float(result.get('gpu_early_building_tiles_ms', 0)):.1f} | "
                                   f"{result.get('_final_scale', '?')} |")
                else:
                    summary.append(f"| {name} | no data (see {name}/) | | | | | |")
            ref = REFERENCE_7530U
            summary += ["", f"Reference (7530U laptop, default run): p99 {ref['bigcity_p99_ms']} ms, gpu {ref['bigcity_gpu_ms']} ms, "
                        f"final scale {ref['bigcity_scale']}. A faster GPU should keep the scale near 1.0 and the p99 below 20 ms.", ""]

    (out_dir / "summary.md").write_text("\n".join(summary), encoding="utf-8")
    archive = out_dir.with_suffix(".zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zf:
        for path in out_dir.rglob("*"):
            if path.is_file() and not any(part in ("temp", "webview2", "EBWebView") for part in path.parts) \
                    and path.suffix not in (".mplxsave", ".bak") and path.stat().st_size < 60 * 1024 * 1024:
                zf.write(path, path.relative_to(out_dir.parent))
    onedrive = os.environ.get("OneDrive") or str(Path.home() / "OneDrive")
    target = Path(onedrive) / "Metroplex" / "records" / out_dir.name
    if Path(onedrive).exists():
        try:
            target.mkdir(parents=True, exist_ok=True)
            shutil.copy2(out_dir / "summary.md", target / "summary.md")
            shutil.copy2(archive, target / archive.name)
            print(f"copied to {target}")
        except OSError as error:
            print(f"could not copy to OneDrive: {error}")
    print(f"\nDone. Summary: {out_dir / 'summary.md'}\nZip: {archive}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
