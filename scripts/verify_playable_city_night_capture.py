from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from PIL import Image
import subprocess
import time
from pathlib import Path


def run_with_camera_input(command: list[str], working_dir: Path, ready: Path) -> None:
    """Post input only to the capture process, never the user's foreground app."""
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    enum_callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [enum_callback, wintypes.LPARAM]
    user32.EnumWindows.restype = wintypes.BOOL
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.GetWindowThreadProcessId.restype = wintypes.DWORD
    user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user32.GetClassNameW.restype = ctypes.c_int
    user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    user32.PostMessageW.restype = wintypes.BOOL
    injected = 0
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    with subprocess.Popen(command, cwd=working_dir, startupinfo=startup) as process:
        def post_camera_input(hwnd: int, _parameter: int) -> bool:
            nonlocal injected
            owner = wintypes.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
            if owner.value != process.pid:
                return True
            class_name = ctypes.create_unicode_buffer(256)
            user32.GetClassNameW(hwnd, class_name, len(class_name))
            if class_name.value != "MetroplexWindowClass":
                return True
            # Repeated wheel + held camera keys expose any input that leaks into
            # the fixed capture camera during its short rendering warm-up.
            if user32.PostMessageW(hwnd, 0x020A, 120 << 16, 0):  # WM_MOUSEWHEEL
                injected += 1
            user32.PostMessageW(hwnd, 0x0100, ord("W"), 1)  # WM_KEYDOWN
            user32.PostMessageW(hwnd, 0x0100, ord("E"), 1)
            return True

        callback = enum_callback(post_camera_input)
        while process.poll() is None:
            if ready.is_file():
                user32.EnumWindows(callback, 0)
            time.sleep(0.02)
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, command)
    if injected == 0:
        raise RuntimeError("capture input regression did not find its process window")


def image_pixels(path: Path) -> bytes:
    with Image.open(path) as image:
        if image.size != (1920, 1080):
            raise RuntimeError(f"unexpected capture resolution: {image.size}")
        rgb = image.convert("RGB")
        if len(rgb.resize((160, 90)).getcolors(14400) or []) < 400:
            raise RuntimeError(f"capture is blank or visually collapsed: {path}")
        return rgb.tobytes()


def main() -> None:
    parser = argparse.ArgumentParser(description="Four night regressions, one world/renderer initialization")
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    executable = args.executable.resolve()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    names = ["night_default", "night_blue_hour", "night_camera_input", "night_camera_daylight"]
    images = [output / (name + ".png") for name in names]
    for path in images:
        path.unlink(missing_ok=True)
    sequence = output / "sequence.tsv"
    sequence.write_text("".join(f"preset\t{path}\n" for path in images), encoding="utf-8")
    # -1 means use the preset's default, explicitly testing the default path.
    lighting = output / "lighting.tsv"
    lighting.write_text("-1 0\n20.5 0\n-1 0\n10 0\n", encoding="utf-8")
    profile = output / "profile"
    command = [str(executable), "--play-city=50000", "--flat-terrain",
               f"--play-city-capture={images[0]}", "--play-city-capture-view=night", "--capture-deterministic",
               f"--play-city-capture-sequence={sequence}",
               f"--play-city-capture-lighting={lighting}"]
    # Isolate settings, visual inspector overrides, caches and logs from the user.
    previous_local = os.environ.get("LOCALAPPDATA")
    os.environ["LOCALAPPDATA"] = str(profile)
    started = time.perf_counter()
    try:
        run_with_camera_input(command, executable.parent, images[1])
    finally:
        if previous_local is None:
            os.environ.pop("LOCALAPPDATA", None)
        else:
            os.environ["LOCALAPPDATA"] = previous_local
    elapsed = time.perf_counter() - started
    default, blue, input_night, day = map(image_pixels, images)
    hashes = dict(zip(names, (hashlib.sha256(p).hexdigest() for p in (default, blue, input_night, day))))
    timings = [line for line in (profile / "Metroplex/logs/metroplex.log").read_text(encoding="utf-8").splitlines()
               if "Startup stage" in line or "Capture profile:" in line or "Capture frame CPU:" in line]
    (output / "timings.json").write_text(json.dumps(dict(elapsed_seconds=elapsed,
        processes=1, captures=4, hashes=hashes, stages=timings), indent=2), encoding="utf-8")
    if default != blue:
        raise SystemExit(f"night default differs from explicit 20:30: {hashes}")
    if default == day:
        raise SystemExit("night and daylight captures are pixel-identical")
    if default != input_night:
        raise SystemExit(f"fixed capture changed after camera input: {hashes}")
    print(f"playable-city night capture passed: 4 captures / 1 process / {elapsed:.3f}s")


if __name__ == "__main__":
    main()
