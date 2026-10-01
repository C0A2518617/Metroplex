#!/usr/bin/env python3
"""Compatibility entry point for the relocated Visual Review client."""
from pathlib import Path
import runpy
import sys

ROOT = Path(__file__).resolve().parents[2]
LEGACY = Path(__file__).resolve().parent


def migrated_arguments(arguments):
    # Preserve both caller-relative and absolute legacy image paths.
    image_options = ('-i', '--input', '--images', '-b', '--before', '-r', '--reference')

    def migrate(filename):
        try:
            path = Path(filename).resolve()
        except OSError:
            return filename
        if path.parent == LEGACY and path.name in ('01.webp', '02.webp') and not path.exists():
            return str(ROOT / 'out' / 'visual_review' / 'legacy-inputs' / path.name)
        return filename

    result = []
    image_option = False
    for argument in arguments:
        if argument.startswith('-'):
            image_option = argument in image_options
            option, equals, filename = argument.partition('=')
            if equals and option in image_options:
                argument = option + '=' + migrate(filename)
            elif len(argument) > 2 and argument[:2] in ('-i', '-b', '-r'):
                argument = argument[:2] + migrate(argument[2:])
        elif image_option:
            argument = migrate(argument)
        result.append(argument)
    return result


if __name__ == '__main__':
    sys.dont_write_bytecode = True
    client = runpy.run_path(str(ROOT / 'tools' / 'visual_review' / 'check.py'))
    raise SystemExit(client['main'](migrated_arguments(sys.argv[1:])))
