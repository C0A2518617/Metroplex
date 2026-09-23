#!/usr/bin/env python3
"""Run the P1-03 Standard New Game acceptance save through fresh processes."""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import pathlib
import subprocess
import sys


DIFFICULTIES = ("easy", "normal", "hard")


def run(command: list[str]) -> tuple[int, str]:
    completed = subprocess.run(command, text=True, capture_output=True, check=False)
    output = (completed.stdout + completed.stderr).strip()
    return completed.returncode, output


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", required=True, type=pathlib.Path)
    parser.add_argument("--output-dir", required=True, type=pathlib.Path)
    args = parser.parse_args()
    probe = args.probe.resolve()
    output_dir = args.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)

    rows: list[dict[str, object]] = []
    log_lines: list[str] = []
    for difficulty in DIFFICULTIES:
        save = output_dir / f"standard_acceptance_{difficulty}.mplxsave"
        create_code, create_output = run(
            [str(probe), "create-standard-acceptance", str(save), difficulty]
        )
        validate_code, validate_output = run(
            [str(probe), "validate-standard-acceptance", str(save), difficulty]
        ) if create_code == 0 else (1, "skipped because creation failed")
        digest = hashlib.sha256(save.read_bytes()).hexdigest() if save.is_file() else ""
        passed = create_code == 0 and validate_code == 0
        rows.append({
            "difficulty": difficulty,
            "passed": passed,
            "save": str(save),
            "sha256": digest,
            "create_exit": create_code,
            "validate_exit": validate_code,
        })
        log_lines.extend([
            f"[{difficulty}] create exit={create_code}", create_output,
            f"[{difficulty}] validate exit={validate_code}", validate_output, "",
        ])

    timestamp = dt.datetime.now(dt.timezone.utc).isoformat()
    passed = all(bool(row["passed"]) for row in rows)
    report = {
        "schema": 1,
        "generated_at_utc": timestamp,
        "probe": str(probe),
        "fresh_process_per_phase": True,
        "passed": passed,
        "results": rows,
    }
    (output_dir / "p1_03_acceptance.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    (output_dir / "p1_03_acceptance.log").write_text(
        "\n".join(log_lines), encoding="utf-8"
    )
    markdown = [
        "# P1-03 automated acceptance evidence",
        "",
        f"Generated: `{timestamp}`",
        "",
        "Each create and validate phase ran in a separate process.",
        "",
        "| Difficulty | Result | Save SHA-256 |",
        "|---|---|---|",
    ]
    for row in rows:
        markdown.append(
            f"| {row['difficulty']} | {'PASS' if row['passed'] else 'FAIL'} | `{row['sha256']}` |"
        )
    markdown.extend([
        "",
        "The probe checks an initially empty Standard city, non-Sandbox unlocks, road and residential zoning, independently placed power/water/sewage facilities and lines, connected service, default-duration parcel construction, production migration into completed homes without population injection, live municipal revenue, normal Settlement progression, civic unlock, two stations, depot, active local service, tutorial completion, city save, and subsystem reconstruction after load.",
        "",
        "Tutorial record_action calls are semantic API adapters for scenario events; they are not evidence of DOM input delivery. Physical WebView clicks are covered by the separate real-app acceptance path, and the independent five-person novice study remains a manual acceptance item.",
    ])
    (output_dir / "p1_03_acceptance.md").write_text(
        "\n".join(markdown) + "\n", encoding="utf-8"
    )
    print(f"P1-03 acceptance {'PASS' if passed else 'FAIL'}: {output_dir}")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
