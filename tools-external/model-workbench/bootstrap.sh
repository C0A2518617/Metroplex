#!/bin/sh
set -eu
cd "$(dirname "$0")"
command -v python3 >/dev/null 2>&1 || { echo "python3 is required" >&2; exit 1; }
python3 workbench.py selftest
python3 workbench.py doctor
mkdir -p commands projects previews reports build/published
echo "Model Workbench is ready."
