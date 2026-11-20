#!/usr/bin/env python3
"""Generate Metroplex-owned world sounds (traffic, cars, building-select cues).

All audio is synthesized here (no imported recordings), so it carries no third-party
license. Output: PCM16 mono 48 kHz WAV plus world.manifest (SHA-256 per file).
"""

from __future__ import annotations

import argparse
import hashlib
import math
import struct
import wave
from pathlib import Path

SR = 48_000
TAU = 2.0 * math.pi


def noise_stream(seed: int):
    state = seed & 0x7FFFFFFF
    while True:
        state = (state * 1_103_515_245 + 12_345) & 0x7FFFFFFF
        yield state / 0x3FFFFFFF - 1.0


class OnePole:
    def __init__(self, cutoff: float) -> None:
        self.a = 1.0 - math.exp(-TAU * cutoff / SR)
        self.y = 0.0

    def __call__(self, x: float) -> float:
        self.y += self.a * (x - self.y)
        return self.y


def env(i: int, n: int, attack: float, release: float) -> float:
    a = max(1, int(SR * attack))
    r = max(1, int(SR * release))
    return min(1.0, i / a, (n - 1 - i) / r)


def write(path: Path, samples: list[float]) -> str:
    peak = max(1e-9, max(abs(s) for s in samples))
    gain = min(1.0, 0.85 / peak)
    path.parent.mkdir(parents=True, exist_ok=True)
    data = b"".join(struct.pack("<h", round(max(-1.0, min(1.0, s * gain)) * 32767)) for s in samples)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data)
    return hashlib.sha256(path.read_bytes()).hexdigest()


def crossfade_loop(samples: list[float], fade_s: float = 0.4) -> list[float]:
    """Make a seamless loop by blending the tail into the head."""
    f = int(fade_s * SR)
    head, tail = samples[:f], samples[-f:]
    body = samples[:-f]
    for i in range(f):
        w = i / f
        body[i] = head[i] * w + tail[i] * (1.0 - w)
    return body


# ---------------------------------------------------------------- traffic
def traffic_bed(seconds: float = 10.0) -> list[float]:
    n = int((seconds + 0.4) * SR)
    nz = noise_stream(7)
    lo, tire_lp, tire_hp = OnePole(160), OnePole(1600), OnePole(350)
    out = []
    for i in range(n):
        t = i / SR
        x = next(nz)
        rumble = lo(x) * 2.4
        tire = (tire_lp(x) - tire_hp(x)) * 0.9
        swell = 0.65 + 0.35 * math.sin(TAU * 0.13 * t + 1.0) * math.sin(TAU * 0.071 * t)
        engine = 0.10 * math.sin(TAU * 62 * t) + 0.05 * math.sin(TAU * 93 * t + 1.3)
        out.append((rumble + tire + engine) * swell)
    return crossfade_loop(out)


def car_pass(duration: float, f_start: float, f_end: float, seed: int) -> list[float]:
    n = int(duration * SR)
    nz = noise_stream(seed)
    road = OnePole(2200)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / n
        # Doppler: frequency falls as the car passes the listener at t=0.5
        freq = f_start + (f_end - f_start) * (0.5 + 0.5 * math.tanh((t - 0.5) * 7.0))
        phase += TAU * freq / SR
        level = math.exp(-((t - 0.5) ** 2) / 0.045)
        engine = 0.30 * math.sin(phase) + 0.18 * math.sin(2 * phase + 0.4) + 0.08 * math.sin(3 * phase)
        tire = road(next(nz)) * 0.55
        out.append(level * (engine + tire) * env(i, n, 0.05, 0.2))
    return out


def car_horn(duration: float = 0.55, f1: float = 420.0, f2: float = 520.0) -> list[float]:
    n = int(duration * SR)
    out = []
    for i in range(n):
        t = i / SR
        s = 0.0
        for f in (f1, f2):
            for k, a in ((1, 1.0), (2, 0.5), (3, 0.3), (4, 0.15)):
                s += a * math.sin(TAU * f * k * t)
        s = math.tanh(s * 0.7)
        out.append(0.5 * s * env(i, n, 0.012, 0.06))
    return out


def car_idle(seconds: float = 4.0) -> list[float]:
    n = int((seconds + 0.3) * SR)
    nz = noise_stream(11)
    lo = OnePole(260)
    out = []
    for i in range(n):
        t = i / SR
        # 25 Hz firing, slightly irregular
        pulse = math.exp(-((t * 25.0) % 1.0) * 6.0)
        out.append(0.55 * pulse * math.sin(TAU * 55 * t) + 0.25 * lo(next(nz)) + 0.12 * math.sin(TAU * 110 * t))
    return crossfade_loop(out, 0.3)


# ---------------------------------------------------------------- building select cues
def bell(t: float, f: float, decay: float, partials=((1, 1.0), (2.76, 0.35), (5.4, 0.15))) -> float:
    return sum(a * math.sin(TAU * f * k * t) for k, a in partials) * math.exp(-t * decay)


def render(duration: float, fn) -> list[float]:
    n = int(duration * SR)
    return [fn(i, i / SR, n) for i in range(n)]


def select_residential() -> list[float]:
    # soft two-note wooden chime, like a door chime
    return render(0.9, lambda i, t, n: 0.5 * env(i, n, 0.004, 0.2) *
        (bell(t, 784.0, 5.5, ((1, 1), (2, 0.2))) + (bell(t - 0.16, 587.0, 5.0, ((1, 1), (2, 0.2))) if t > 0.16 else 0.0)))


def select_commercial() -> list[float]:
    nz = noise_stream(21)
    # shop bell with a little cash-register-like tick
    return render(0.9, lambda i, t, n: 0.5 * env(i, n, 0.002, 0.2) *
        (bell(t, 2093.0, 6.0, ((1, 1), (2.4, 0.5), (3.9, 0.3))) + (0.4 * next(nz) * math.exp(-t * 80) if t < 0.05 else 0.0)))


def select_industrial() -> list[float]:
    nz = noise_stream(33)
    lo = OnePole(900)
    # metallic clank + low hum
    return render(0.9, lambda i, t, n: 0.6 * env(i, n, 0.002, 0.25) *
        (bell(t, 210.0, 7.0, ((1, 1), (2.1, 0.6), (3.3, 0.5), (4.7, 0.3))) + 0.5 * lo(next(nz)) * math.exp(-t * 18) +
         0.12 * math.sin(TAU * 55 * t) * math.exp(-t * 3.0)))


def select_civic() -> list[float]:
    # calm municipal bell: perfect fifth, slow decay
    return render(1.1, lambda i, t, n: 0.5 * env(i, n, 0.006, 0.3) *
        (bell(t, 523.0, 3.5, ((1, 1), (2, 0.3), (3, 0.1))) + 0.8 * bell(t, 784.0, 3.8, ((1, 1), (2, 0.25)))))


def select_station() -> list[float]:
    # three-note departure chime
    notes = ((659.0, 0.0), (523.0, 0.22), (784.0, 0.44))
    def fn(i, t, n):
        s = 0.0
        for f, start in notes:
            if t >= start:
                s += bell(t - start, f, 4.5, ((1, 1), (2, 0.3)))
        return 0.45 * env(i, n, 0.004, 0.3) * s
    return render(1.3, fn)


def select_park() -> list[float]:
    # two bird chirps
    def chirp(t: float, start: float, f0: float, f1: float) -> float:
        d = 0.11
        u = t - start
        if u < 0 or u > d:
            return 0.0
        k = u / d
        f = f0 + (f1 - f0) * k
        return math.sin(TAU * f * u) * math.sin(math.pi * k) ** 2
    return render(0.8, lambda i, t, n: 0.5 * env(i, n, 0.002, 0.1) *
        (chirp(t, 0.02, 3200, 4600) + chirp(t, 0.18, 4200, 3000) + 0.7 * chirp(t, 0.40, 3600, 5200)))


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    assets = {
        "traffic_bed.wav": traffic_bed(),
        "car_idle.wav": car_idle(),
        "car_pass_1.wav": car_pass(2.4, 190.0, 120.0, 41),
        "car_pass_2.wav": car_pass(3.0, 260.0, 150.0, 43),
        "car_pass_fast.wav": car_pass(1.8, 330.0, 190.0, 47),
        "car_horn.wav": car_horn(),
        "car_horn_double.wav": car_horn(0.28) + [0.0] * 4800 + car_horn(0.28, 440.0, 550.0),
        "select_residential.wav": select_residential(),
        "select_commercial.wav": select_commercial(),
        "select_industrial.wav": select_industrial(),
        "select_civic.wav": select_civic(),
        "select_station.wav": select_station(),
        "select_park.wav": select_park(),
    }
    records = []
    for name, samples in assets.items():
        records.append(f"file|{name}|{write(args.output / name, samples)}|Metroplex procedural world audio v1")
    (args.output / "world.manifest").write_text("\n".join(records) + "\n", encoding="utf-8")
    print(f"Generated {len(assets)} project-owned world sounds in {args.output}")


if __name__ == "__main__":
    main()
