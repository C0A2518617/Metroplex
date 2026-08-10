from pathlib import Path
import shutil

root = Path(__file__).resolve().parents[1]
for relative in (Path("build/dev"), Path("build/release")):
    target = root / relative
    if target.exists() and target.is_dir():
        print(f"Removing generated build directory: {target}")
        shutil.rmtree(target)
