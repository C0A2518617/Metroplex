"""GPU regression of shipping aerial perspective and selective shadow grading."""
import argparse
import os
from pathlib import Path
import subprocess
from verify_photo_dof_edges import pixels


def check_chart(path):
    width, height, rgb = pixels(path)
    def sample(column, row):
        return rgb(int((column+.5)*width/6), int((row+.5)*height/4))
    contrast = [sum(b-a for a, b in zip(sample(c, 0), sample(c, 1)))/3 for c in range(6)]
    assert abs(contrast[0]-contrast[5]) <= 1, 'Near district or disabled effect changed'
    assert all(contrast[i] > contrast[i+1]+1 for i in range(4)), contrast
    assert .5 < contrast[4]/contrast[0] < .72, f'Far contrast reduction is wrong: {contrast}'
    for row in (0, 1):
        assert max(abs(a-b) for a, b in zip(sample(0, row), sample(5, row))) <= 1
    blue_before, blue_after = sample(0, 2), sample(1, 2)
    assert blue_after[2]-blue_after[0] < .65*(blue_before[2]-blue_before[0]), 'Blue shadows not calmed'
    weights = (.2126, .7152, .0722)
    assert abs(sum((b-a)*w for a, b, w in zip(blue_before, blue_after, weights))) < 1.5, 'Shadow brightness changed'
    assert max(abs(a-b) for a, b in zip(blue_before, sample(2, 2))) <= 1, 'Night palette changed'
    assert max(abs(a-b) for a, b in zip(sample(0, 3), sample(1, 3))) <= 1, 'Warm highlights changed'
    print('GPU aerial perspective passed:', contrast, 'blue shadow:', blue_before, '->', blue_after)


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
    path = output/'aerial-chart.bmp'
    subprocess.run([str(args.executable.resolve()), '--play-city=100000', '--flat-terrain',
        '--play-city-capture-view=rooftops', '--metropolis-aerial-test',
        f'--play-city-capture={path}', f'--play-city-save={output / "chart.city"}'],
        check=True, timeout=90, startupinfo=startup)
    check_chart(path)


if __name__ == '__main__':
    main()
