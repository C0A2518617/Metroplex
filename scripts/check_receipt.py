"""Content evidence for dev_check; this is not a complete runtime reuse identity."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import subprocess


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def file_manifest(root: Path, paths) -> dict:
    entries = []
    complete = True
    for name in sorted(set(paths)):
        path = root / name
        try:
            if path.is_symlink():
                entries.append({"path": name, "state": "symlink", "target": str(path.readlink())})
                complete = False  # The referenced bytes are outside this entry's content proof.
            elif not path.exists():
                entries.append({"path": name, "state": "absent"})
            elif path.is_file():
                entries.append({"path": name, "state": "file", "sha256": sha256_file(path)})
            else:
                entries.append({"path": name, "state": "unsupported"})
                complete = False
        except OSError as error:
            entries.append({"path": name, "state": "unreadable", "error": str(error)})
            complete = False
    digest = hashlib.sha256(json.dumps(entries, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
    return {"complete": complete, "sha256": digest, "files": entries}


def source_manifest(root: Path) -> dict:
    try:
        result = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                                cwd=root, capture_output=True, check=False)
        if result.returncode != 0:
            raise OSError(f"git ls-files exited {result.returncode}")
        paths = [name.decode("utf-8", errors="surrogateescape") for name in result.stdout.split(b"\0") if name]
        manifest = file_manifest(root, paths)
        manifest["scope"] = "git tracked and nonignored untracked paths; ignored inputs excluded"
        if not paths:
            manifest["complete"] = False
        return manifest
    except OSError as error:
        return {"complete": False, "sha256": None, "files": [], "error": str(error)}


CONFIG_PATHS = ("build.bat", "CMakeLists.txt", "CMakePresets.json", "CMakeUserPresets.json",
                "build/web-ui-release/CMakeCache.txt")


def configuration_manifest(root: Path) -> dict:
    manifest = file_manifest(root, CONFIG_PATHS)
    for entry in manifest["files"]:
        entry["required"] = entry["path"] in CONFIG_PATHS[:3]
        if entry["required"] and entry["state"] == "absent":
            manifest["complete"] = False
    return manifest


def execution_receipt(action, code, log, summary, before, after, config_before, config_after, artifacts):
    stable = before["complete"] and after["complete"] and before["sha256"] == after["sha256"]
    config_stable = (config_before.get("complete", False) and config_after.get("complete", False)
                     and config_before.get("sha256") == config_after.get("sha256"))
    # A zero parent exit alone does not prove that CTest ran any tests.
    match = re.fullmatch(r"100% tests passed, 0 tests failed out of ([1-9][0-9]*)", summary.get("test_result") or "")
    progress = summary.get("tests") or {}
    completed = bool(match and progress.get("completed") == progress.get("total") == int(match[1])
                     and not summary.get("skipped_or_not_run_matches", 0))
    suite = "FAIL" if code != 0 else ("PASS" if action == "test" and stable and config_stable and completed else "NOT_PROVEN")
    if action != "test":
        suite = "NOT_RUN"
    return {"schema_version": 1, "action": action, "executed": True, "exit_code": code,
            "command_result": "PASS" if code == 0 else "FAIL", "suite_result": suite,
            "source_stable": stable, "configuration_stable": config_stable, "source_before": before, "source_after": after,
            "configuration_before": config_before, "configuration_after": config_after,
            "artifacts_after": artifacts, "log": str(log.resolve()), "log_sha256": sha256_file(log),
            "reuse_proof": False,
            "scope": "Recorded file contents only; no complete runtime, fixture, toolchain or environment identity. No automatic reuse."}
