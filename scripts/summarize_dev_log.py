"""Bounded, local summaries of build.bat/CTest output; never print the full log."""
from __future__ import annotations

import argparse
from collections import deque
import io
import json
from pathlib import Path
import re

ERROR = re.compile(r"(?:fatal error|\berror(?:\s+[A-Z]+\d+|:)|\[ERROR\]|^FAILED:|\*\*\*(?:Failed|Exception|Timeout)|CMake Error|ninja: build stopped)", re.I)
TEST = re.compile(r"^\s*(\d+)/(\d+)\s+Test\s+#\d+:")
RESULT = re.compile(r"\d+% tests passed, \d+ tests failed out of \d+")
NOT_RUN = re.compile(r"\*\*\*\s*(?:Not Run|Skipped|Disabled)|The following tests did not run|\(Disabled\)|Test not available without configuration", re.I)


def summarize(path: Path, exit_code: int | None = None) -> dict:
    """Stream even large logs; bound retained diagnostics and each output line."""
    before: deque[dict] = deque(maxlen=3)
    context: list[dict] = []
    after = 0
    errors = 0
    not_run = 0
    lines = 0
    progress = None
    result = None
    elapsed = None
    phase = None
    tail: deque[dict] = deque(maxlen=5)
    if not path.is_file():
        return {"status": "missing", "log": str(path)}
    with path.open("rb") as raw:
        prefix = raw.read(4)
        raw.seek(0)
        encoding = "utf-16" if prefix.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
        with io.TextIOWrapper(raw, encoding=encoding, errors="replace") as stream:
            for lines, text in enumerate(stream, 1):
                text = text.rstrip()
                entry = {"line": lines, "text": text[:300]}
                if len(text) > 300:
                    entry["text"] += " [truncated; see local log]"
                tail.append(entry)
                is_error = ERROR.search(text) is not None
                if NOT_RUN.search(text):
                    not_run += 1
                if is_error:
                    errors += 1
                if is_error and not context:
                    context = list(before) + [entry]
                    after = 5
                elif after:
                    context.append(entry)
                    after -= 1
                before.append(entry)
                if match := TEST.search(text):
                    progress = {"completed": int(match[1]), "total": int(match[2]), "last": entry["text"]}
                if match := RESULT.search(text):
                    result = match[0]
                if "Total Test time (real) =" in text:
                    elapsed = text.strip()[:100]
                if text.startswith("[Metroplex]"):
                    phase = entry["text"]
    summary = {
        "status": "unrecorded" if exit_code is None else ("passed" if exit_code == 0 else "failed"),
        "exit_code": exit_code,
        "log": str(path.resolve()),
        "bytes": path.stat().st_size,
        "lines": lines,
        "phase": phase,
        "tests": progress,
        "test_result": result,
        "test_time": elapsed,
        "error_matches": errors,
        "skipped_or_not_run_matches": not_run,
    }
    # A completion-looking line alone cannot prove the parent command succeeded.
    if exit_code != 0 and context:
        summary["first_error_context"] = context
    elif exit_code is not None and exit_code != 0:
        summary["failure_tail"] = list(tail)
    return summary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    receipt = Path(str(args.log) + ".exit.json")
    code = None
    if receipt.is_file():
        code = json.loads(receipt.read_text(encoding="utf-8-sig"))["exit_code"]
    print(json.dumps(summarize(args.log, code), ensure_ascii=False, separators=(",", ":")))


if __name__ == "__main__":
    main()
