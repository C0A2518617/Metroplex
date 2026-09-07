from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import subprocess
import time
from pathlib import Path


def run_with_camera_input(command: list[str], working_dir: Path) -> None:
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
    with subprocess.Popen(command, cwd=working_dir) as process:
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
            user32.EnumWindows(callback, 0)
            time.sleep(0.02)
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, command)
    if injected == 0:
        raise RuntimeError("capture input regression did not find its process window")


def capture(executable: Path, output: Path, hour: float | None,
            exercise_input: bool = False) -> bytes:
    output.unlink(missing_ok=True)
    command = [
        str(executable),
        "--play-city=50000",
        "--flat-terrain",
        f"--play-city-capture={output}",
        "--play-city-capture-view=night",
    ]
    if hour is not None:
        command.append(f"--time-of-day={hour}")
    if exercise_input:
        run_with_camera_input(command, executable.parent)
    else:
        subprocess.run(command, cwd=executable.parent, check=True)
    if not output.is_file() or output.stat().st_size <= 54:
        raise RuntimeError(f"capture was not written: {output}")
    return output.read_bytes()


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


parser = argparse.ArgumentParser(
    description="Verify that the playable-city night view defaults to the store blue hour"
)
parser.add_argument("--executable", type=Path, required=True)
parser.add_argument("--output-dir", type=Path, required=True)
args = parser.parse_args()

executable = args.executable.resolve()
output_dir = args.output_dir.resolve()
if not executable.is_file():
    raise SystemExit(f"missing executable: {executable}")
output_dir.mkdir(parents=True, exist_ok=True)

default_night = capture(executable, output_dir / "night_default.bmp", None)
explicit_blue_hour = capture(executable, output_dir / "night_blue_hour.bmp", 20.5)
explicit_day = capture(executable, output_dir / "night_camera_daylight.bmp", 10)
input_night = capture(executable, output_dir / "night_camera_input.bmp", None, True)

if default_night != explicit_blue_hour:
    raise SystemExit(
        "night capture did not default to the 20:30 store lighting: "
        f"default={digest(default_night)} blue_hour={digest(explicit_blue_hour)}"
    )
if default_night == explicit_day:
    raise SystemExit("night and daylight captures are pixel-identical")
if default_night != input_night:
    raise SystemExit(
        "fixed capture camera changed in response to input: "
        f"default={digest(default_night)} input={digest(input_night)}"
    )

print(
    "playable-city night capture passed: "
    f"night={digest(default_night)} daylight={digest(explicit_day)}"
)
