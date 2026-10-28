"""Track preset inputs; Ninja itself tracks CMake files and glob membership."""
import hashlib
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
build = root / "build/web-ui-release"
stamp = build / "metroplex-preset.sha256"
digest = hashlib.sha256()
for path in (root / "CMakePresets.json", root / "CMakeUserPresets.json"):
    digest.update(path.name.encode())
    digest.update(b"\0")
    data = path.read_bytes() if path.exists() else b"<missing>"
    # Included preset files may contain macros and arbitrary relative paths;
    # conservatively rerun CMake rather than risk missing their changes.
    if path.exists() and json.loads(data).get("include"):
        if sys.argv[1:] == ["write"]:
            stamp.unlink(missing_ok=True)
            sys.exit(0)
        sys.exit(1)
    digest.update(data)
    digest.update(b"\0")
cache = build / "CMakeCache.txt"
digest.update(cache.read_bytes() if cache.is_file() else b"<missing>")
value = digest.hexdigest()
if sys.argv[1:] == ["write"]:
    stamp.write_text(value, encoding="ascii")
elif sys.argv[1:] == ["check"]:
    valid = (build / "build.ninja").is_file() and (build / "CMakeCache.txt").is_file()
    valid = valid and stamp.is_file() and stamp.read_text(encoding="ascii") == value
    sys.exit(0 if valid else 1)
else:
    sys.exit("usage: preset_fingerprint.py check|write")
