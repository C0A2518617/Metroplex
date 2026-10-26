#!/usr/bin/env python3
"""Record the CPU probe with matching official Tracy capture/export tools.

Example:
  python3 tests/profiling_cpu_capture.py --probe /path/to/metroplex_profiling_cpu_probe \
    --capture /path/to/tracy-capture --csvexport /path/to/tracy-csvexport \
    --output-dir /tmp/metroplex-tracy-proof
"""

import argparse
import csv
import io
from pathlib import Path
import subprocess
import tempfile


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--csvexport", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    # Keep every run's evidence, including failed runs, without overwriting a
    # previous capture when this script or its CTest is invoked repeatedly.
    output_dir = Path(tempfile.mkdtemp(prefix="capture-", dir=args.output_dir.resolve()))
    trace = output_dir / "cpu-probe.tracy"
    print(f"Capture evidence directory: {output_dir}", flush=True)

    probe = subprocess.Popen(
        [str(args.probe.resolve()), "--wait-for-profiler"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
    )
    try:
        capture = subprocess.run(
            [str(args.capture.resolve()), "-a", "127.0.0.1", "-o", str(trace), "-s", "5"],
            capture_output=True, text=True, timeout=30,
        )
        (output_dir / "capture.log").write_text(capture.stdout + capture.stderr)
        capture.check_returncode()
        probe_output, _ = probe.communicate(timeout=20)
        (output_dir / "probe.log").write_text(probe_output)
        if probe.returncode != 0 or "Tracy profiler connected" not in probe_output:
            raise RuntimeError(f"probe did not connect successfully: {probe_output}")
    finally:
        if probe.poll() is None:
            probe.kill()
            probe.communicate()

    exported = subprocess.run(
        [str(args.csvexport.resolve()), "-u", str(trace)],
        capture_output=True, text=True, timeout=30, check=True,
    )
    (output_dir / "zones.csv").write_text(exported.stdout)
    rows = list(csv.DictReader(io.StringIO(exported.stdout)))
    expected = {
        "Probe.Cpu.Work": 1,
        "Probe.Cpu.SameScope": 1,
        "Probe.Cpu.Step": 16,
        "Probe.Cpu.PairA": 16,
        "Probe.Cpu.PairB": 16,
    }
    actual = {name: sum(row["name"] == name for row in rows) for name in expected}
    if actual != expected or len(rows) != 50:
        raise RuntimeError(f"recorded zones differ: expected {expected}; actual {actual}; rows {len(rows)}")
    print(f"Recorded and exported all 50 expected CPU zones: {trace}")


if __name__ == "__main__":
    main()
