"""Write a capture JSON's look settings into its isolated runtime profile.

K1 can call write_capture_look(profile, recipe) before starting the game, or
run this module as a CLI. It does not launch Metroplex or change user settings.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path


LOOK_RANGES = {
    'lookGradeStrength': (0.0, 1.0),
    'tiltShift': (0.0, 1.0),
    'tiltShiftStrength': (0.0, 1.0),
    'tiltShiftCenter': (0.0, 1.0),
    'tiltShiftWidth': (0.05, 1.0),
    'sunAzimuthOffset': (-180.0, 180.0),
    'eveningSunStrength': (0.0, 3.0),
}


def capture_look_values(recipe: dict) -> dict[str, float]:
    look = recipe.get('look', {})
    if not isinstance(look, dict):
        raise ValueError('look must be an object')
    values = {}
    for key, value in look.items():
        if key not in LOOK_RANGES:
            raise ValueError(f'unknown capture look setting: {key}')
        if key == 'tiltShift' and isinstance(value, bool):
            value = int(value)
        low, high = LOOK_RANGES[key]
        if isinstance(value, bool) or not isinstance(value, (int, float)) or not low <= value <= high or not math.isfinite(value):
            raise ValueError(f'look.{key} must be a finite number in [{low}, {high}]')
        if key == 'tiltShift' and value not in (0, 1):
            raise ValueError('look.tiltShift must be true, false, 0 or 1')
        values[key] = float(value)
    return values


def write_capture_look(profile: Path, recipe: dict) -> Path | None:
    values = capture_look_values(recipe)
    if not values:
        return None
    target = Path(profile) / 'Metroplex' / 'visual_inspector.ini'
    existing = target.read_text(encoding='utf-8-sig').splitlines() if target.exists() else []
    # Preserve the caller's unrelated render settings on repeated captures.
    lines = [line for line in existing if line.partition('=')[0].strip() not in values]
    lines.extend(f'{key}={value:.9g}' for key, value in values.items())
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    return target


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recipe', type=Path)
    parser.add_argument('--profile', type=Path, required=True, help='LOCALAPPDATA root of the capture')
    args = parser.parse_args()
    try:
        recipe = json.loads(args.recipe.read_text(encoding='utf-8-sig'))
        if not isinstance(recipe, dict):
            raise ValueError('capture recipe must be an object')
        target = write_capture_look(args.profile, recipe)
        if target:
            print(target)
        return 0
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    raise SystemExit(main())
