#!/usr/bin/env python3
"""Generate Metroplex-owned PCM16 sound effects without external source audio."""

from __future__ import annotations

import argparse
import hashlib
import math
import struct
import wave
from pathlib import Path


SAMPLE_RATE = 48_000


def clamp(value: float) -> float:
    return max(-0.96, min(0.96, value))


def fade(sample: int, total: int, attack: float = 0.006, release: float = 0.035) -> float:
    attack_samples = max(1, int(SAMPLE_RATE * attack))
    release_samples = max(1, int(SAMPLE_RATE * release))
    return min(1.0, sample / attack_samples, (total - 1 - sample) / release_samples)


def deterministic_noise(index: int) -> float:
    value = (index * 1_103_515_245 + 12_345) & 0x7FFFFFFF
    return value / 0x3FFFFFFF - 1.0


def render(duration: float, function) -> list[float]:
    total = round(duration * SAMPLE_RATE)
    return [clamp(function(index, index / SAMPLE_RATE, total)) for index in range(total)]


def write_wave(path: Path, samples: list[float]) -> str:
    path.parent.mkdir(parents=True, exist_ok=True)
    frames = b"".join(struct.pack("<h", round(clamp(sample) * 32767)) for sample in samples)
    with wave.open(str(path), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(SAMPLE_RATE)
        output.writeframes(frames)
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def click(index: int, time: float, total: int) -> float:
    decay = math.exp(-time * 46.0)
    tone = math.sin(2.0 * math.pi * (1850.0 - 900.0 * time) * time)
    return fade(index, total, 0.001, 0.012) * decay * (0.54 * tone + 0.12 * deterministic_noise(index))


def error(index: int, time: float, total: int) -> float:
    pulse = 1.0 if time < 0.13 or 0.19 <= time < 0.32 else 0.0
    local = time if time < 0.13 else max(0.0, time - 0.19)
    envelope = min(1.0, local / 0.008) * math.exp(-local * 8.0) * pulse
    return 0.34 * envelope * (math.sin(2 * math.pi * 196 * time) + 0.45 * math.sin(2 * math.pi * 147 * time))


def warning(index: int, time: float, total: int) -> float:
    local = time % 0.20
    active = 1.0 if local < 0.12 else 0.0
    envelope = min(1.0, local / 0.006) * math.exp(-local * 12.0) * active
    frequency = 784.0 if time < 0.20 else 659.25
    return 0.48 * envelope * (math.sin(2 * math.pi * frequency * time) + 0.22 * math.sin(4 * math.pi * frequency * time))


def train_eruption(index: int, time: float, total: int) -> float:
    envelope = fade(index, total, 0.025, 0.20) * (1.0 - math.exp(-time * 7.0))
    sweep = 220.0 + 260.0 * min(1.0, time / 0.75)
    shimmer = math.sin(2 * math.pi * sweep * time) + 0.42 * math.sin(2 * math.pi * sweep * 1.5 * time)
    return 0.34 * envelope * shimmer


def train_klaxon(index: int, time: float, total: int) -> float:
    envelope = fade(index, total, 0.035, 0.16)
    vibrato = 1.0 + 0.004 * math.sin(2 * math.pi * 5.2 * time)
    return 0.31 * envelope * (
        math.sin(2 * math.pi * 370.0 * vibrato * time)
        + 0.82 * math.sin(2 * math.pi * 466.16 * vibrato * time)
        + 0.18 * math.sin(2 * math.pi * 740.0 * time)
    )


def level_crossing(index: int, time: float, total: int) -> float:
    if time >= 0.455:
        return 0.0
    envelope = min(1.0, time / 0.006) * math.exp(-time * 7.0) * min(1.0, (0.455 - time) / 0.035)
    bell = math.sin(2 * math.pi * 760.0 * time) + 0.52 * math.sin(2 * math.pi * 1520.0 * time)
    return 0.38 * envelope * bell


def rail_joint(index: int, time: float, total: int) -> float:
    value = 0.0
    for start, strength in ((0.018, 1.0), (0.218, 0.72)):
        local = time - start
        if 0.0 <= local < 0.14:
            body = math.sin(2 * math.pi * 112.0 * local) + 0.48 * math.sin(2 * math.pi * 287.0 * local)
            value += strength * math.exp(-local * 31.0) * (0.40 * body + 0.12 * deterministic_noise(index))
    return fade(index, total, 0.003, 0.025) * value


def train_bed(index: int, time: float, total: int, bridge: bool) -> float:
    frequencies = (38.0, 57.0, 83.0, 121.0) if bridge else (43.0, 61.0, 79.0, 103.0)
    weights = (0.24, 0.16, 0.10, 0.055)
    value = sum(weight * math.sin(2 * math.pi * frequency * time + position * 0.71)
                for position, (frequency, weight) in enumerate(zip(frequencies, weights)))
    joint_rate = 2.0 if bridge else 2.5
    phase = (time * joint_rate) % 1.0
    impact = math.exp(-phase * 30.0) * math.sin(2 * math.pi * (155.0 if bridge else 205.0) * time)
    resonance = 0.12 * math.sin(2 * math.pi * (19.0 if bridge else 27.0) * time)
    seam = min(1.0, index / 96.0, (total - 1 - index) / 96.0)
    return seam * (value + 0.20 * impact + resonance)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--feedback-only", action="store_true", help="Generate construction feedback without replacing recorded train assets")
    args = parser.parse_args()
    if args.feedback_only:
        records = []
        for name, frequency in (("construction.wav", 330.0), ("demolition.wav", 165.0)):
            samples = render(0.24, lambda i, t, n: fade(i, n) * math.exp(-t * 14) *
                (0.32 * math.sin(2 * math.pi * frequency * t) + 0.10 * deterministic_noise(i)))
            digest = write_wave(args.output / name, samples)
            records.append(f"file|{name}|{digest}|Metroplex procedural construction feedback v1")
        (args.output / "feedback.manifest").write_text("\n".join(records) + "\n", encoding="utf-8")
        print("Generated construction and demolition feedback (other assets unchanged)")
        return
    assets = {
        "click.wav": render(0.10, click),
        "error.wav": render(0.40, error),
        "warning.wav": render(0.40, warning),
        "train_eruption.wav": render(1.10, train_eruption),
        "train_klaxon.wav": render(1.20, train_klaxon),
        "level_crossing.wav": render(0.65, level_crossing),
        "train_rail_joint.wav": render(0.42, rail_joint),
        "train_running_bed.wav": render(6.0, lambda i, t, n: train_bed(i, t, n, False)),
        "train_bridge_bed.wav": render(6.0, lambda i, t, n: train_bed(i, t, n, True)),
    }
    records = []
    for name, samples in assets.items():
        digest = write_wave(args.output / name, samples)
        records.append(f"file|{name}|{digest}|Metroplex procedural generator v1")
    (args.output / "generated.manifest").write_text("\n".join(records) + "\n", encoding="utf-8")
    print(f"Generated {len(assets)} project-owned PCM16 effects in {args.output}")


if __name__ == "__main__":
    main()
