"""Exercise the production Web UI custom commands with CMake/Ninja in isolation.

No Node packages, native compiler, or shared build tree are needed. The fake npm
records commands and emits bundle files; Ninja still executes the real graph.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "cmake/MetroplexWebUi.cmake"


def run(args: list[str], *, ok: bool = True) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(args, text=True, capture_output=True)
    if ok and result.returncode:
        raise AssertionError(f"{args}\n{result.stdout}\n{result.stderr}")
    return result


def tool(name: str, cache_key: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    cache = ROOT / "build/web-ui-release/CMakeCache.txt"
    if cache.exists():
        match = re.search(rf"^{cache_key}:[^=]+=(.+)$", cache.read_text(encoding="utf-8"), re.M)
        if match and Path(match[1]).is_file():
            return match[1]
    raise RuntimeError(f"{name} unavailable; supply --{name}")


def exercise(cmake: str, ninja: str, tests: bool) -> None:
    with tempfile.TemporaryDirectory(prefix="metroplex-web-graph-") as temporary:
        root = Path(temporary)
        source = root / "source with spaces"
        build = root / "build with spaces"
        source.mkdir()
        (source / "cmake").mkdir()
        shutil.copyfile(MODULE, source / "cmake/MetroplexWebUi.cmake")
        # Independently assert package script inputs and the audited filesystem
        # contracts, rather than deriving expected invalidations from the graph.
        package = json.loads((ROOT / "workplace/ui/package.json").read_text(encoding="utf-8"))
        script_inputs = re.findall(r"node --check ([^ &]+)",
                                   " ".join(package["scripts"].values()))
        type_inputs = sorted({"workplace/" + path.removeprefix("../")
                              for path in script_inputs})
        type_check_inputs = {"workplace/" + path.removeprefix("../") for path in
            re.findall(r"node --check ([^ &]+)", package["scripts"]["check:types"])}
        test_inputs = ["workplace/localization.js", "workplace/legacy/material-theme.js",
                       "workplace/final.html", "workplace/styles/legacy.css",
                       "workplace/icons/build-thumbnails/Power.png", "engine/app/main.cpp",
                       "engine/app/web_ui_mapping.cpp",
                       "engine/ui/web_message_contract.cpp", "engine/ui/rml_construction.cpp", "engine/ui/tutorial.cpp",
                       "engine/game/game_session.cpp"]
        test_inputs += [path.relative_to(ROOT).as_posix() for path in (ROOT / "workplace/legacy").glob("*.js")]
        external = sorted(set(type_inputs + test_inputs))
        inputs = external + ["workplace/ui/src/main.tsx", "workplace/ui/src/styles.css",
                             "workplace/ui/package.json", "workplace/ui/package-lock.json",
                             "workplace/ui/tsconfig.json", "workplace/ui/vite.config.ts"]
        for relative in inputs:
            path = source / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("fixture\n", encoding="utf-8")
        # Reuse the real manifest and stager so function output paths must remain
        # visible to the caller, just as in the product CMakeLists.txt.
        shutil.copyfile(ROOT / "cmake/MetroplexRuntimeAssets.cmake",
                        source / "cmake/MetroplexRuntimeAssets.cmake")
        (source / "scripts").mkdir()
        shutil.copyfile(ROOT / "scripts/runtime_assets.json", source / "scripts/runtime_assets.json")
        manifest = json.loads((source / "scripts/runtime_assets.json").read_text(encoding="utf-8"))
        for entry in manifest["entries"]:
            if entry["group"] != "web" or entry["source"].startswith("@"):
                continue
            path = source / entry["source"]
            if entry["kind"] == "tree":
                path = path / "fixture.txt"
            path.parent.mkdir(parents=True, exist_ok=True)
            if not path.exists():
                path.write_text("stage fixture", encoding="utf-8")
        for name in ("icons.png", "icons.js"):
            (source / name).write_text("icon fixture", encoding="utf-8")
        fake = root / "fake_npm.py"
        fake.write_text('''import json, pathlib, sys, time, uuid
root = pathlib.Path(__file__).parent
args = sys.argv[1:]
action = args[1] if args[0] == "run" else args[0]
# Separate records avoid competing append offsets in parallel Windows processes.
calls = root / "calls"
calls.mkdir(exist_ok=True)
record = {"action": action, "started_ns": time.monotonic_ns()}
with (calls / (uuid.uuid4().hex + ".json")).open("x", encoding="utf-8") as log:
    json.dump(record, log)
if (root / "fail").exists(): sys.exit(1)
if action == "build":
    out = pathlib.Path(args[args.index("--outDir") + 1])
    out.mkdir(parents=True, exist_ok=True)
    for name in ["metroplex-ui.js", "metroplex-ui.css"]:
        (out / name).write_text("bundle")
''', encoding="utf-8")
        npm = root / ("npm.cmd" if os.name == "nt" else "npm")
        npm.write_text((f'@"{sys.executable}" "{fake}" %*\n' if os.name == "nt" else
                        f'#!/bin/sh\nexec "{sys.executable}" "{fake}" "$@"\n'), encoding="utf-8")
        npm.chmod(0o755)
        (source / "CMakeLists.txt").write_text('''cmake_minimum_required(VERSION 3.25)
project(WebUiGraph NONE)
include(cmake/MetroplexWebUi.cmake)
metroplex_add_web_ui_bundle()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/runtime")
set(METROPLEX_WEB_UI_ICON_PNG "${PROJECT_SOURCE_DIR}/icons.png")
set(METROPLEX_WEB_UI_ICON_METADATA "${PROJECT_SOURCE_DIR}/icons.js")
include(cmake/MetroplexRuntimeAssets.cmake)
metroplex_stage_group(staged_web web)
add_dependencies(staged_web metroplex_web_ui_bundle)
''', encoding="utf-8")
        run([cmake, "-S", str(source), "-B", str(build), "-G", "Ninja",
             f"-DCMAKE_MAKE_PROGRAM={ninja}", f"-DMETROPLEX_NPM_EXECUTABLE={npm}",
             f"-DMETROPLEX_WEB_UI_RUN_TESTS={'ON' if tests else 'OFF'}"])
        command = [cmake, "--build", str(build), "--target", "staged_web"]
        calls = root / "calls"
        check = "check" if tests else "check:types"

        def expect(expected: list[str], *, success: bool = True) -> None:
            before = set(calls.glob("*.json"))
            result = run(command, ok=success)
            records = [json.loads(path.read_text(encoding="utf-8"))
                       for path in set(calls.glob("*.json")) - before]
            records.sort(key=lambda record: record["started_ns"])
            actual = [record["action"] for record in records]
            # Checking and bundling both depend on npm installation, but are
            # independent of each other and may finish in either Ninja order.
            # Preserve exact command counts and the required install barrier.
            assert sorted(actual) == sorted(expected), (tests, expected, actual, result.stdout)
            if "ci" in expected:
                assert actual[0] == "ci", (tests, actual, result.stdout)
            assert (result.returncode == 0) == success, result.stdout

        def change(relative: str) -> None:
            path = source / relative
            # Ensure input is newer even on a filesystem with coarse mtimes.
            time.sleep(0.02)
            path.write_text(path.read_text(encoding="utf-8") + "changed\n", encoding="utf-8")

        expect(["ci", check, "build"])
        for name in ("metroplex-ui.js", "metroplex-ui.css"):
            assert (build / "runtime/web_ui/app" / name).read_text() == "bundle"
        expect([])
        for relative in inputs:
            change(relative)
            if relative.endswith(("package.json", "package-lock.json")):
                expected = ["ci", check, "build"]
            elif relative.endswith("pro-camera.js") and not tests:
                expected = ["build"]
            elif not tests and relative in test_inputs and relative not in type_check_inputs:
                expected = []
            elif relative.startswith("workplace/ui/src/") or relative.endswith("vite.config.ts"):
                expected = [check, "build"]
            elif relative.endswith("pro-camera.js"):
                expected = [check, "build"] if tests else ["build"]
            else:
                expected = [check]
            expect(expected)
            expect([])
        # An unrelated native source must not invalidate the UI graph.
        (source / "engine/unrelated.cpp").write_text("unrelated", encoding="utf-8")
        expect([])
        # CONFIGURE_DEPENDS must detect a newly added modular source.
        (source / "workplace/ui/src/new.ts").write_text("new", encoding="utf-8")
        expect([check, "build"])
        expect([])
        (source / "workplace/ui/src/new.ts").unlink()
        expect([check, "build"])
        expect([])
        legacy_added = source / "workplace/legacy/new-contract.js"
        legacy_added.write_text("new legacy fixture", encoding="utf-8")
        expect([check] if tests else [])
        expect([])
        legacy_added.unlink()
        expect([check] if tests else [])
        expect([])
        # Failed checks must leave the success stamp unchanged and retry.
        stamp = build / "generated/web_ui/check.stamp"
        previous = stamp.stat().st_mtime_ns
        change("workplace/runtime.js")
        (root / "fail").touch()
        expect([check], success=False)
        assert stamp.stat().st_mtime_ns == previous
        (root / "fail").unlink()
        expect([check])
        expect([])
        print(f"PASS: tests={'ON' if tests else 'OFF'}, all explicit inputs, no-op, source discovery, staging, failure retry", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake")
    parser.add_argument("--ninja")
    args = parser.parse_args()
    cmake = args.cmake or tool("cmake", "CMAKE_COMMAND")
    ninja = args.ninja or tool("ninja", "CMAKE_MAKE_PROGRAM")
    for tests in (True, False):
        exercise(cmake, ninja, tests)


if __name__ == "__main__":
    main()
