from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Compatibility helper for the canonical build.bat")
    parser.add_argument("--config", choices=("web-ui-release", "dev", "release"), default="web-ui-release")
    parser.add_argument("--clean", action="store_true")
    args = parser.parse_args(argv)
    if args.config != "web-ui-release":
        print(f"[Metroplex] Legacy --config {args.config}: using mandatory web-ui-release via build.bat.", file=sys.stderr)
    root = Path(__file__).resolve().parents[1]
    action = "rebuild" if args.clean else "build"
    return subprocess.run([os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", "build.bat", action],
                          cwd=root, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
