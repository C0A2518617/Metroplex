"""Reject render/UI imports through the real station simulation include closure."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re

ROOTS = (
    "engine/rail/station_pedestrian_routes.cpp",
    "engine/rail/station_pedestrian_runtime.cpp",
    "engine/rail/station_local_access.h",
    "engine/rail/station_static_equipment.h",
    "engine/rail/station_boarding_marks.h",
    "engine/rail/station_physical_contracts.h",
    "engine/transport/road_pedestrian_access.h",
    "engine/pedestrian/gait.h",
)
INCLUDE = re.compile(r'^\s*#\s*include\s*(["<])([^"\n>]+)[">]', re.MULTILINE)


def audit(root: Path, roots=ROOTS) -> dict:
    root = root.resolve()
    visited, errors = set(), []
    pending = [(name, [name]) for name in roots]
    while pending:
        name, chain = pending.pop()
        if name in visited:
            continue
        visited.add(name)
        if name.startswith(("engine/graphics/", "engine/ui/")):
            errors.append({"reason": "forbidden layer", "chain": chain})
            continue
        try:
            contents = (root / name).read_text(encoding="utf-8-sig")
        except OSError as error:
            errors.append({"reason": str(error), "chain": chain})
            continue
        for delimiter, include in INCLUDE.findall(contents):
            candidate = root / include
            if not candidate.is_file():
                candidate = (root / name).parent / include
            # System headers are outside this repository's dependency graph;
            # project headers remain checked even when angle brackets are used.
            if delimiter == "<" and not candidate.is_file() and not include.startswith(("engine/", "shaders/")):
                continue
            try:
                relative = candidate.resolve().relative_to(root).as_posix()
            except ValueError:
                errors.append({"reason": "include outside source root", "chain": chain + [include]})
                continue
            pending.append((relative, chain + [relative]))
    return {"status": "FAIL" if errors else "PASS", "roots": list(roots),
            "closure": sorted(visited), "errors": errors}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    result = audit(args.root)
    print(json.dumps(result, ensure_ascii=True, indent=2))
    return int(bool(result["errors"]))


if __name__ == "__main__":
    raise SystemExit(main())
