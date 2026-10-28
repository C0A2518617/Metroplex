"""Run the mandatory build/test entry point, saving full output locally."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid

from summarize_dev_log import summarize
from check_receipt import configuration_manifest, execution_receipt, file_manifest, source_manifest


def run_check(root: Path, action: str, artifact_inputs=()) -> int:
    folder = root / "out" / "dev-check"
    folder.mkdir(parents=True, exist_ok=True)
    started_at = datetime.now(timezone.utc).isoformat()
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    log = folder / f"{action}-{stamp}-{uuid.uuid4().hex[:8]}.log"
    print(json.dumps({"status": "started", "action": action, "log": str(log)}, separators=(",", ":")), flush=True)
    before = source_manifest(root)
    config_before = configuration_manifest(root)
    # Only the fixed, validated build action enters cmd. File redirection is
    # handled by Python, so log paths are never interpolated into shell code.
    with log.open("xb") as output:
        process = subprocess.run(
            [os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", "build.bat", action],
            cwd=root, stdout=output, stderr=subprocess.STDOUT,
            creationflags=subprocess.CREATE_NO_WINDOW, check=False,
        )
    code = process.returncode
    Path(str(log) + ".exit.json").write_text(json.dumps({"exit_code": code}), encoding="utf-8")
    summary = summarize(log, code)
    after = source_manifest(root)
    artifacts = file_manifest(root, artifact_inputs)
    artifacts["explicit_scope_supplied"] = bool(artifact_inputs)
    artifacts["complete"] = (bool(artifact_inputs) and artifacts["complete"]
                             and all(entry["state"] == "file" for entry in artifacts["files"]))
    receipt = execution_receipt(action, code, log, summary, before, after, config_before,
                                configuration_manifest(root), artifacts)
    receipt["cwd"] = str(root.resolve())
    receipt["command"] = ["build.bat", action]
    receipt["completed_at"] = datetime.now(timezone.utc).isoformat()
    receipt["started_at"] = started_at
    Path(str(log) + ".receipt.json").write_text(json.dumps(receipt, ensure_ascii=True, indent=2) + "\n", encoding="utf-8")
    summary["suite_result"] = receipt["suite_result"]
    summary["source_stable"] = receipt["source_stable"]
    summary["receipt"] = str(log) + ".receipt.json"
    serialized = json.dumps(summary, ensure_ascii=False, separators=(",", ":"))
    Path(str(log) + ".summary.json").write_text(serialized + "\n", encoding="utf-8")
    # The Windows console may use cp932 while decoded compiler diagnostics
    # contain replacement characters. Preserve the receipt and exit status.
    print(json.dumps(summary, ensure_ascii=True, separators=(",", ":")))
    return code


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "test"), nargs="?", default="build")
    parser.add_argument("--artifact-input", action="append", default=[], help="Artifact file to hash after execution; repeat for additional files (explicit scope only)")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("build.bat requires Windows")
    return run_check(Path(__file__).resolve().parent.parent, args.action, args.artifact_input)


if __name__ == "__main__":
    sys.exit(main())
