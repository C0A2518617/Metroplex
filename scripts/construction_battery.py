#!/usr/bin/env python3
"""Run construction scripts in isolated cities and report step/window CPU hitches.

Standard library only. The existing runner remains responsible for city startup,
profile isolation, perf capture and process cleanup. All artifacts stay in out/.
"""
import argparse
from collections import defaultdict
import csv
from datetime import datetime
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BATTERIES = ROOT / "scripts/build_scripts/battery"
REFERENCE = Path(os.environ.get("METROPLEX_REFERENCE_LOG", str(ROOT / "out/reference/metroplex.log")))
STEP = re.compile(r"^build_script_step_(\d+)_(frame|seconds|command|result|reason)=(.*)$")
MARKER = re.compile(r"BuildScript: step (\d+) (begin|exec) frame=(\d+) t=([\d.]+) cmd=(.*?)(?: result=(\w+)(?: reason=(.*))?)?$")
HITCH = re.compile(r"Hitch: (\S+) ([\d.]+) ms")
STAMP = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)(?:\.\d+)?\]")


def read_perf(path):
    steps, values = {}, {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            values[key] = value
        if match := STEP.match(line):
            steps.setdefault(int(match[1]), {})[match[2]] = match[3]
    for number, step in steps.items():
        if not {"frame", "seconds", "command"} <= step.keys():
            raise ValueError(f"incomplete step {number}: {path}")
    return steps, values


def read_hitches(path, steps):
    """Begin markers include synchronous commits; exec is a legacy fallback.

    Log order, rather than rounded timestamps, defines the window. Pick the last
    matching run if an appended log contains repeated frame/command markers.
    """
    lines = path.read_text(encoding="utf-8-sig", errors="replace").splitlines()
    markers = [(i, m) for i, line in enumerate(lines) if (m := MARKER.search(line))]
    use_begin = any(m[2] == "begin" for _, m in markers)
    starts = []
    for i, m in markers:
        number = int(m[1])
        if number in steps and m[2] == ("begin" if use_begin else "exec"):
            step = steps[number]
            if m[3] == step["frame"] and m[5] == step["command"] and abs(float(m[4]) - float(step["seconds"])) < 0.00001:
                if number == min(steps):
                    starts = []
                starts.append((i, number))
    result = {n: defaultdict(list) for n in steps}
    for index, (start, number) in enumerate(starts):
        end = starts[index + 1][0] if index + 1 < len(starts) else len(lines)
        for line in lines[start + 1:end]:
            # Unmatched/new run markers must end attribution too.
            if (m := MARKER.search(line)) and m[2] == ("begin" if use_begin else "exec"):
                break
            if hitch := HITCH.search(line):
                result[number][hitch[1]].append(float(hitch[2]))
    return result, {n for _, n in starts}, use_begin


def finite_ms(value):
    number = float(value)
    if not math.isfinite(number) or number < 0:
        raise ValueError(f"invalid duration: {value}")
    return number


def components(row):
    parts = []
    for key, value in row.items():
        if key and key.endswith("_ms") and key != "frame_ms" and value:
            try:
                parts.append((finite_ms(value), key))
            except ValueError:
                continue
    return ", ".join(f"{key}={ms:.2f}" for ms, key in sorted(parts, reverse=True)[:3]) or "—"


def analyze_run(directory):
    meta = json.loads((directory / "battery_run.json").read_text(encoding="utf-8"))
    # runner keeps the game log inside its isolated LOCALAPPDATA profile.
    logs = list((directory / "profile").rglob("metroplex.log"))
    log = directory / "metroplex.log"
    if not log.exists():
        if len(logs) != 1:
            raise ValueError(f"expected one metroplex.log, found {len(logs)}")
        log = logs[0]
    has_perf = (directory / "perf.txt").is_file()
    if has_perf:
        steps, perf = read_perf(directory / "perf.txt")
    else:
        # Preserve useful rejection/commit evidence if startup or WebView fails
        # before capture finalization. Never invent missing frame data.
        steps, perf = {}, {}
        for line in log.read_text(encoding="utf-8-sig", errors="replace").splitlines():
            if (m := MARKER.search(line)) and m[2] == "exec":
                steps[int(m[1])] = dict(frame=m[3], seconds=m[4], command=m[5],
                                        result=m[6] or "unknown", reason=m[7] or "?")
    if not steps:
        raise ValueError("no executed build-script steps")
    hitches, markers, has_begin = read_hitches(log, steps)
    frames = []
    if (directory / "perf.txt.frames.csv").is_file():
        with (directory / "perf.txt.frames.csv").open(encoding="utf-8-sig", newline="") as file:
            reader = csv.DictReader(file)
            if not {"sample_rendered_frame", "frame_ms"} <= set(reader.fieldnames or []):
                raise ValueError("frames CSV lacks sample_rendered_frame/frame_ms")
            frames = list(reader)
    for row in frames:
        finite_ms(row["frame_ms"])
    ordered = sorted(steps.items())
    windows = []
    for index, (number, step) in enumerate(ordered):
        end = int(ordered[index + 1][1]["frame"]) if index + 1 < len(ordered) else math.inf
        window = [r for r in frames if int(step["frame"]) <= int(r["sample_rendered_frame"]) < end]
        worst = max(window, key=lambda r: float(r["frame_ms"]), default=None)
        windows.append(dict(number=number, **step, hitches=hitches[number],
                            max_frame=float(worst["frame_ms"]) if worst else None,
                            breakdown=components(worst) if worst else "no matching frames",
                            marker=number in markers, frames=len(window)))
    missing = sorted(set(range(1, meta["planned_steps"] + 1)) - steps.keys())
    return dict(directory=directory, meta=meta, windows=windows, perf=perf,
                missing=missing, has_begin=has_begin, has_perf=has_perf)


def reference_hitches(path, start, end):
    result = defaultdict(list)
    if path.is_file():
        for line in path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
            stamp, hitch = STAMP.match(line), HITCH.search(line)
            if stamp and start <= stamp[1] <= end and hitch:
                result[hitch[1]].append(float(hitch[2]))
    return result


def cell(value):
    return str(value).replace("|", "\\|").replace("\n", " ")


def stats(values):
    return f"{max(values):.1f} / {sum(values):.1f} / {len(values)}" if values else "—"


def reference_cell(name, reference):
    if reference.get(name):
        return stats(reference[name])
    # Only supplied observations, never invented totals or missing exact samples.
    supplied = {"terrain-hydrology": "330–453 ms", "terrain-water-geography": "138–148 ms",
                "terrain-deferred-flush": "627 / 797 ms", "building-render-refresh": "55–150 ms ×126",
                "commands": "44–57 ms", "parcel-formation": "41 ms", "rail-commit": "26 ms"}
    return ("提示抜粋: " + supplied[name]) if name in supplied else "—"


def render_report(runs, failures, reference, reference_note):
    lines = ["# 建設バッテリー", "", "各ステップは開始マーカーから次の開始まで。フレームは実行フレーム以上・次の実行フレーム未満、最後は capture 終了まで。",
             "Hitch は最大 / 合計 / 回数 (ms)。入れ子の scope は重複するため、合計は停止時間そのものではない。",
             "rejected / noop は建設成功として比較しない。フレーム内訳は最大フレームの上位3項目、perf全体内訳は参考値。",
             f"3080 実測: {reference_note}。未取得の名前は依頼時の提示抜粋を表示。", ""]
    totals = defaultdict(lambda: defaultdict(list))
    for run in runs:
        meta = run["meta"]
        label = f"{meta['battery']} / {meta['variant']} / {meta['repeat']}"
        lines += [f"## {label}", "", f"出力: `{run['directory']}`", "",
                  f"人口={run['perf'].get('actual_population', '?')}, 地形={run['perf'].get('terrain_fixture', '?')}; flags={meta['flags']}", ""]
        if run["missing"]:
            lines += [f"**未実行ステップ: {run['missing']}。runner終了理由と計測時間を確認して再実行する。**", ""]
        if not run["has_perf"]:
            lines += ["**perf capture 未完了: 以下は途中ログのみ。フレーム時間と実人口は未取得。runner.log で終了理由を確認する。**", ""]
        if not run["has_begin"]:
            lines += ["**旧 exec マーカーのみ: 操作内の同期 Hitch は窓に含められない。新しい実行ファイルで再計測する。**", ""]
        lines += ["| step | command | result / reason | 最大frame ms | 最大frame内訳 ms | Hitch 最大 / 合計 / 回数 | 3080 実測 |",
                  "| --- | --- | --- | ---: | --- | --- | --- |"]
        for window in run["windows"]:
            names = sorted(window["hitches"], key=lambda n: max(window["hitches"][n]), reverse=True)
            hitch_text = "; ".join(f"{n}: {stats(window['hitches'][n])}" for n in names) or "—"
            ref_text = "; ".join(f"{n}: {reference_cell(n, reference)}" for n in names if reference_cell(n, reference) != "—") or "—"
            result = window.get("result", "unknown") + " / " + window.get("reason", "?")
            if not window["marker"]:
                result += " (開始ログ欠落)"
            row = [window["number"], window["command"], result,
                   f"{window['max_frame']:.2f}" if window["max_frame"] is not None else "—",
                   window["breakdown"], hitch_text, ref_text]
            lines.append("| " + " | ".join(map(cell, row)) + " |")
            for name, values in window["hitches"].items():
                totals[meta["variant"]][name].extend(values)
        whole = {k: v for k, v in run["perf"].items() if k.endswith("_ms")}
        lines += ["", "perf.txt 全体内訳 上位: " + components(dict(whole)) + "", ""]
    lines += ["## 全体で重い順", "", "variant ごとに分け、各名前の最大 ms 降順。建設拒否や背景成長を含む観測窓の集計。", "",
              "| variant | Hitch名 | 最大 ms | 合計 ms | 回数 | 3080 実測 (最大 / 合計 / 回数) |",
              "| --- | --- | ---: | ---: | ---: | --- |"]
    for variant, names in sorted(totals.items()):
        for name, values in sorted(names.items(), key=lambda item: max(item[1]), reverse=True):
            lines.append(f"| {cell(variant)} | {name} | {max(values):.1f} | {sum(values):.1f} | {len(values)} | {reference_cell(name, reference)} |")
    if failures:
        lines += ["", "## 実行・解析エラー", ""] + [f"- {cell(f)}" for f in failures]
    return "\n".join(lines) + "\n"


def script_schedule(path):
    steps = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        words = line.split("#", 1)[0].split()
        if words and words[0] != "origin":
            at = finite_ms(words[0])
            if len(words) < 2 or (steps and at < steps[-1]):
                raise ValueError(f"invalid schedule: {path}")
            steps.append(at)
    if not steps:
        raise ValueError(f"empty battery: {path}")
    return steps


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/web-ui-release/bin/metroplex.exe")
    parser.add_argument("--runner", type=Path, default=ROOT / "out/water-black/runner.py")
    parser.add_argument("--output", type=Path, help="out/以下。既定 out/battery/<日時>")
    parser.add_argument("--battery", action="append", help="battery/*.txt のstem。複数指定可、省略時は全種類")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--flag", action="append", help="on側だけのゲーム引数。既定 --sync-terrain-water。--flag=--foo の形")
    parser.add_argument("--no-ab", action="store_true", help="off側1条件だけを実行")
    parser.add_argument("--city-source", type=Path, help="開始セーブ(人口0の新規ゲームなど)。省略時は固定の人口1000フィクスチャ(景観の青写真つき)")
    parser.add_argument("--extra", action="append", default=[], help="両条件に渡すゲーム引数。--extra=--foo の形")
    parser.add_argument("--tail-seconds", type=float, default=12, help="最後のステップ後の観測時間 (既定12秒)")
    parser.add_argument("--seconds", type=float, help="capture秒数を延長 (自動値より短くはできない)")
    parser.add_argument("--timeout", type=float, default=900, help="runnerのゲームプロセスtimeout秒")
    parser.add_argument("--analyze-only", action="store_true", help="--outputの既存結果からreport.mdを再生成")
    parser.add_argument("--reference-log", type=Path, default=REFERENCE)
    parser.add_argument("--reference-start", default="2026-11-04 15:30:00")
    parser.add_argument("--reference-end", default="2026-11-04 15:33:59")
    args = parser.parse_args(argv)
    if args.repeat < 1 or not math.isfinite(args.tail_seconds) or args.tail_seconds < 5:
        parser.error("repeat >= 1, tail-seconds >= 5 が必要")
    if not math.isfinite(args.timeout) or args.timeout <= 0 or (args.seconds is not None and (not math.isfinite(args.seconds) or args.seconds <= 0)):
        parser.error("seconds / timeout は正の有限値")
    if args.analyze_only and not args.output:
        parser.error("--analyze-only には --output が必要")
    output = (args.output or ROOT / "out/battery" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")).resolve()
    if not output.is_relative_to((ROOT / "out").resolve()):
        parser.error("出力はリポジトリの out/ 以下を指定")
    failures = []
    if not args.analyze_only:
        scripts = sorted(BATTERIES.glob("*.txt"))
        if args.battery:
            available = {p.stem: p for p in scripts}
            unknown = set(args.battery) - available.keys()
            if unknown:
                parser.error(f"unknown batteries: {sorted(unknown)}; available: {sorted(available)}")
            scripts = [available[name] for name in dict.fromkeys(args.battery)]
        if not args.exe.is_file() or not args.runner.is_file():
            parser.error("exe / runner が見つからない。--exe / --runner を指定")
        output.mkdir(parents=True, exist_ok=False)
        flags = args.flag if args.flag is not None else ["--sync-terrain-water"]
        variants = [("off", [])] if args.no_ab else [("off", []), ("on", flags)]
        for script in scripts:
            schedule = script_schedule(script)
            # The soak clock includes the short ready/warmup release before script t=0.
            seconds = max(schedule[-1] + args.tail_seconds + 15, args.seconds or 0)
            for repeat in range(1, args.repeat + 1):
                for variant, extra in variants:
                    directory = output / f"{script.stem}-{variant}-{repeat:02d}"
                    command = [sys.executable, "-I", str(args.runner.resolve()), "--exe", str(args.exe.resolve()),
                               "--output", str(directory), *(["--city-source", str(args.city_source.resolve())] if args.city_source else ["--city", "1000", "--terrain", "natural"]), "--live", "--speed", "1",
                               "--seconds", str(seconds), "--timeout", str(args.timeout), "--still", "--no-scene-capture", "--performance-only",
                               f"--extra=--perf-build-script={script.resolve()}", "--extra=--hitch-threshold-ms=5"]
                    command += [f"--extra={flag}" for flag in args.extra + extra]
                    print(f"Running {script.stem} / {variant} / {repeat} ({seconds:g}s)", flush=True)
                    log_path = output / f"{directory.name}.runner.log"
                    with log_path.open("w", encoding="utf-8") as log:
                        completed = subprocess.run(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=False)
                    directory.mkdir(exist_ok=True)
                    meta = dict(battery=script.stem, variant=variant, repeat=repeat, flags=args.extra + extra,
                                planned_steps=len(schedule), script_sha256=hashlib.sha256(script.read_bytes()).hexdigest(),
                                command=command, returncode=completed.returncode)
                    (directory / "battery_run.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")
                    if completed.returncode:
                        failures.append(f"{directory.name}: runner exit={completed.returncode}; {log_path.name}")
    runs = []
    for manifest in sorted(output.glob("*/battery_run.json")):
        try:
            run = analyze_run(manifest.parent)
            runs.append(run)
            if run["meta"]["returncode"] and args.analyze_only:
                failures.append(f"{manifest.parent.name}: runner exit={run['meta']['returncode']}")
            if run["missing"]:
                failures.append(f"{manifest.parent.name}: unexecuted steps {run['missing']}")
            incomplete = [w["number"] for w in run["windows"] if not w["marker"] or not w["frames"]]
            if incomplete:
                failures.append(f"{manifest.parent.name}: missing marker/frame windows {incomplete}")
        except (OSError, ValueError, KeyError, csv.Error) as exc:
            failures.append(f"{manifest.parent.name}: {exc}")
    if not runs:
        failures.append("解析できる実行結果がない")
    reference = reference_hitches(args.reference_log, args.reference_start, args.reference_end)
    note = f"{args.reference_log} [{args.reference_start}–{args.reference_end}]" if reference else "参照ログ未取得 / 対象時刻内のHitchなし"
    report = output / "report.md"
    report.write_text(render_report(runs, failures, reference, note), encoding="utf-8")
    print(report)
    return 1 if failures else 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    try:
        sys.exit(main())
    except (OSError, ValueError, csv.Error) as error:
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)
