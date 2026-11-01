"""Summarize capture-free camera diagnostics (stdlib only).

Subphases overlap their parents; do not sum the rows. GPU queries are delayed
readbacks and cannot attribute a CPU stall to the same CSV row's GPU work.
"""

import argparse
import csv
import json
import math
from pathlib import Path
from statistics import fmean


def percentile(values, fraction):
    ordered = sorted(values)
    return ordered[max(0, math.ceil(len(ordered) * fraction) - 1)]


def summarize(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        raw = list(csv.DictReader(source))
    if not raw:
        raise ValueError(f"No samples: {path}")
    fields = [key for key in raw[0] if key.endswith("_ms")]
    rows = [{key: float(row[key]) for key in fields} for row in raw]
    times = [row["frame_ms"] for row in rows]
    threshold = percentile(times, .99)
    slow = [row for row in rows if row["frame_ms"] >= threshold]
    ordinary = [row for row in rows if row["frame_ms"] < threshold]
    phases = {}
    for key in fields:
        values = [row[key] for row in rows]
        slow_mean = fmean(row[key] for row in slow)
        ordinary_mean = fmean(row[key] for row in ordinary) if ordinary else 0
        phases[key] = dict(mean=fmean(values), p99=percentile(values, .99),
                           maximum=max(values), tail_mean=slow_mean,
                           ordinary_mean=ordinary_mean, tail_delta=slow_mean-ordinary_mean)
    if "loop_input_wait_ms" in fields:
        # Use the wait measured at this loop entry, not the previous renderer's
        # input_frame_wait_ms (which is intentionally one iteration earlier).
        residual = [row["loop_prefix_ms"]-row["loop_input_wait_ms"]-row["pump_ms"] for row in rows]
        phases["loop_services_residual_ms"] = dict(
            mean=fmean(residual), p99=percentile(residual, .99), maximum=max(residual))
    top = sorted(range(len(rows)), key=lambda index: times[index], reverse=True)[:12]
    return dict(source=str(path.resolve()), samples=len(rows), fps=1000/fmean(times),
                fps_1p_low=1000/fmean(sorted(times, reverse=True)[:max(1, math.ceil(len(times)*.01))]),
                frame_p95_ms=percentile(times, .95), frame_p99_ms=threshold,
                over_33ms=sum(value > 1000/30 for value in times),
                phases=phases, top_frames=[dict(sample_index=index, **rows[index]) for index in top])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frames", type=Path, nargs="+")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    results = [summarize(path) for path in args.frames]
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(results, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    for result in results:
        print(f"{result['source']}: {result['samples']} frames, {result['fps']:.2f} FPS, "
              f"p99 {result['frame_p99_ms']:.2f} ms, >33.33 ms {result['over_33ms']}")
        ranked = sorted(((key, value) for key, value in result["phases"].items()
                         if "tail_delta" in value and key != "frame_ms"),
                        key=lambda item: item[1]["tail_delta"], reverse=True)
        for key, value in ranked[:14]:
            print(f"  {key:32} mean {value['mean']:7.2f} max {value['maximum']:7.2f} "
                  f"tail delta {value['tail_delta']:+7.2f}")


if __name__ == "__main__":
    main()
