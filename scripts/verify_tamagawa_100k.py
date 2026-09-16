"""Real-DX12 regression: the 100K fixture must render and produce a loadable save.

Pixel gates reject empty/black captures, not judge artistic quality. Human review
of street, skyline and distant terrain remains necessary.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess


def pixels(path):
    data = path.read_bytes()
    assert data[:2] == b'BM', 'expected engine BMP'
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    assert (width, abs(height)) == (1920, 1080) and bits in (24, 32)
    stride = ((width * bits + 31) // 32) * 4
    assert len(data) >= offset + stride * abs(height)
    samples = []
    for y in range(360, 1080, 12):
        row = 1079-y if height > 0 else y
        for x in range(0, width, 12):
            i = offset + row * stride + x * (bits//8)
            samples.append(tuple(data[i:i+3]))
    assert len(set(samples)) > 400, 'city is blank or visually collapsed'
    assert sum(max(p) > 25 for p in samples) > len(samples)*.70, 'city is black'
    return hashlib.sha256(data).hexdigest()


def check_close_horizon(path):
    """Fixed shallow camera: coarse structure boxes must not invade the skyline.

    Compare the known clear upper-left horizon to the same row on the right;
    this tolerates changes to overall exposure without approving giant proxies.
    The ordinary city-content gates still run separately.
    """
    data = path.read_bytes()
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    assert (width, abs(height)) == (1920, 1080) and bits in (24, 32)
    stride = ((width * bits + 31) // 32) * 4
    mismatches = total = 0
    for y in range(70, 111, 4):
        row = 1079-y if height > 0 else y
        ref = offset + row * stride + 1700 * (bits//8)
        for x in range(100, 651, 4):
            i = offset + row * stride + x * (bits//8)
            mismatches += max(abs(data[i+c]-data[ref+c]) for c in range(3)) > 25
            total += 1
    assert mismatches < total * .02, 'coarse structure proxies intrude into close-camera horizon'


parser = argparse.ArgumentParser()
parser.add_argument('--executable', type=Path, required=True)
parser.add_argument('--output-dir', type=Path, required=True)
args = parser.parse_args()
exe = args.executable.resolve()
out = args.output_dir.resolve()
out.mkdir(parents=True, exist_ok=True)
save = out / 'tamagawa100k.city'
hashes = []
for name, view, hour in [('street', 'street', 16.8),
                         ('street_repeat', 'street', 16.8),
                         ('rooftops', 'rooftops', 17.1)]:
    shot = out / (name+'.bmp')
    shot.unlink(missing_ok=True)
    subprocess.run([str(exe), '--play-city=100000', '--flat-terrain',
                    f'--time-of-day={hour}', f'--play-city-capture-view={view}',
                    f'--play-city-capture={shot}', f'--play-city-save={save}'],
                   cwd=exe.parent, check=True, timeout=60)
    hashes.append(pixels(shot))
assert hashes[0] == hashes[1], '100K street capture is not deterministic'
assert hashes[0] != hashes[2], 'street and rooftop cameras are identical'
shallow = out / 'rooftops_shallow.bmp'
shallow.unlink(missing_ok=True)
subprocess.run([str(exe), '--play-city=100000', '--flat-terrain',
                '--time-of-day=17.45', '--play-city-capture-view=rooftops',
                '--capture-x=510', '--capture-z=450', '--capture-height=175',
                '--capture-yaw=2.35', '--capture-pitch=1.16',
                f'--play-city-capture={shallow}'], cwd=exe.parent, check=True, timeout=60)
pixels(shallow)
check_close_horizon(shallow)
assert save.is_file() and save.stat().st_size > 10000, '100K save missing'
subprocess.run([str(exe), f'--validate-save={save}'],
               cwd=exe.parent, check=True, timeout=30)
print('100K street/repeat/rooftops/shallow-horizon + saved-city validation passed:', *hashes)
