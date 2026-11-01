"""Prepare the owner-supplied railway cues for the XAudio2 runtime.

Run from the repository root with ``python3 scripts/prepare_rail_audio_assets.py``.
The source recordings remain untouched in assets_source/audio_sources/rail_recordings. The 48 kHz mono PCM16
derivatives are the files staged by the web-ui-release build.
"""

from __future__ import annotations

import hashlib
import pathlib
import shutil
import subprocess


ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets_source" / "audio_sources" / "rail_recordings"
DESTINATION = ROOT / "assets_source" / "audio" / "rail"
FILES = (
    "01_central_glide.wav",
    "02_yokohama_transfer.wav",
    "03_longline_evening.wav",
    "04_inner_bay.wav",
    "05_highland_shift.wav",
    "06_upper_valley.wav",
    "07_outer_bay_arpeggio.wav",
    "08_ryomo_bloom.wav",
    "09_narita_short.wav",
    "approach_chime_3s.wav",
    "clickety-clack01.wav",
    "door_lock.wav",
    "door_moving.wav",
    "notice_train.wav",
)


def main() -> None:
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        raise SystemExit("ffmpeg is required to prepare rail audio")
    missing = [name for name in FILES if not (SOURCE / name).is_file()]
    if missing:
        raise SystemExit("missing source audio: " + ", ".join(missing))
    DESTINATION.mkdir(parents=True, exist_ok=True)
    manifest = ["# source|source-sha256|runtime|runtime-sha256|conversion"]
    for name in FILES:
        source = SOURCE / name
        target = DESTINATION / name
        temporary = target.with_suffix(".tmp.wav")
        # The supplied household door movement is far quieter than the lock
        # and the platform announcement. Raise only its runtime derivative;
        # its measured 0.127 peak leaves ample headroom at this gain.
        gain = 3.5 if name == "door_moving.wav" else 1.0
        conversion = "48000 Hz mono PCM16"
        command = [ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                   "-i", str(source), "-map", "0:a:0", "-ar", "48000", "-ac", "1"]
        if gain != 1.0:
            command.extend(["-filter:a", f"volume={gain}"])
            conversion += f"; gain {gain}x"
        command.extend(["-c:a", "pcm_s16le", str(temporary)])
        subprocess.run(
            command,
            check=True,
        )
        temporary.replace(target)
        source_hash = hashlib.sha256(source.read_bytes()).hexdigest().upper()
        target_hash = hashlib.sha256(target.read_bytes()).hexdigest().upper()
        manifest.append(
            f"{name}|{source_hash}|{name}|{target_hash}|{conversion}"
        )
    (DESTINATION / "prepared.manifest").write_text(
        "\n".join(manifest) + "\n", encoding="utf-8"
    )
    print(f"Prepared {len(FILES)} rail audio files in {DESTINATION}")


if __name__ == "__main__":
    main()
