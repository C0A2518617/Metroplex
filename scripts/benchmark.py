from __future__ import annotations

import argparse
import json
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("workload", choices=("population", "buildings", "roads", "chunks", "economy"))
parser.add_argument("count", type=int)
parser.add_argument("--config", choices=("web-ui-release",), default="web-ui-release")
parser.add_argument("--threads", type=int, default=1)
args = parser.parse_args()

root = Path(__file__).resolve().parents[1]
executable = root / "build" / args.config / "bin" / "metroplex_benchmark.exe"
command = [str(executable), args.workload, str(args.count), "--json", "--threads", str(args.threads)]
result = subprocess.run(command, check=True, capture_output=True, text=True)
print(json.dumps(json.loads(result.stdout), indent=2))
