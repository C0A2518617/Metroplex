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


def run_check(root: Path, action: str) -> int:
    folder = root / "out" / "dev-check"
    folder.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    log = folder / f"{action}-{stamp}-{uuid.uuid4().hex[:8]}.log"
    print(json.dumps({"status": "started", "action": action, "log": str(log)}, separators=(",", ":")), flush=True)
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
    serialized = json.dumps(summary, ensure_ascii=False, separators=(",", ":"))
    Path(str(log) + ".summary.json").write_text(serialized + "\n", encoding="utf-8")
    # The Windows console may use cp932 while decoded compiler diagnostics
    # contain replacement characters. Preserve the receipt and exit status.
    print(json.dumps(summary, ensure_ascii=True, separators=(",", ":")))
    return code


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "test"), nargs="?", default="build")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("build.bat requires Windows")
    return run_check(Path(__file__).resolve().parent.parent, args.action)


if __name__ == "__main__":
    sys.exit(main())
