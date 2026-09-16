"""Compare GPU autofocus against the depth of the cursor's rendered pixel."""
import argparse
import os
from pathlib import Path
import subprocess
from verify_photo_dof_edges import pixels


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--executable', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    startup = None
    if os.name == 'nt':
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
    focus_values = []
    for index, (u, v) in enumerate(((.35, .3), (.65, .8))):
        path = output / f'focus-{index}.bmp'
        subprocess.run([str(args.executable.resolve()), '--play-city=100000',
            '--flat-terrain', '--play-city-capture-view=rooftops', '--photo-focus-test',
            f'--photo-focus-u={u}', f'--photo-focus-v={v}',
            f'--play-city-capture={path}', f'--play-city-save={output / "probe.city"}'],
            check=True, timeout=90, startupinfo=startup)
        width, height, rgb = pixels(path)
        selected = rgb(int(width*u), int(height*v))
        # R: resolved GPU focus. G: independently loaded depth at this pixel.
        assert abs(selected[0]-selected[1]) <= 1, f'Focus misses cursor surface: {selected}'
        assert 0 < selected[0] < 250, f'Expected an actual surface, not sky: {selected}'
        for x, y in ((50, 50), (width//2, height//2), (width-50, height-50)):
            assert abs(rgb(x,y)[0]-selected[0]) <= 1, 'Focus is not a single focal plane'
        focus_values.append(selected[0])
    assert abs(focus_values[0]-focus_values[1]) >= 4, f'Cursor movement failed to change focus: {focus_values}'
    print('GPU cursor autofocus passed; selected depth codes:', focus_values)


if __name__ == '__main__':
    main()
