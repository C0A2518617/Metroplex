"""GPU silhouette regression through the shipping HDR preparation/DoF passes.

Synthetic chart, not a store screenshot. A far silhouette must soften, a near
silhouette must spread over in-focus background, and an in-focus foreground
must remain opaque/sharp. These catch the old 'blur only inside the cutout'.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess


def pixels(path):
    data = path.read_bytes()
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    stride = ((width * bits + 31) // 32) * 4
    def rgb(x, y):
        row = abs(height) - 1 - y if height > 0 else y
        index = offset + row * stride + x * (bits // 8)
        b, g, r = data[index:index + 3]
        return (r, g, b)
    return width, abs(height), rgb


def check_chart(sharp_path, bokeh_path):
    width, height, sharp = pixels(sharp_path)
    bw, bh, bokeh = pixels(bokeh_path)
    assert (width, height) == (bw, bh) == (1920, 1080)
    # White far building against dark far sky: a continuous edge, not a hard
    # silhouette surrounding a blurred interior. Also disallow ringing.
    edge = round(width * .30)
    far = [bokeh(x, height // 6)[0] for x in range(edge-16, edge+17)]
    far_sharp = [sharp(x, height // 6)[0] for x in range(edge-16, edge+17)]
    jumps = [far[i+1]-far[i] for i in range(len(far)-1)]
    assert max(jumps) < 35, f'Far silhouette remains hard: {jumps}'
    assert min(jumps) >= -3, f'Far edge has ringing: {jumps}'
    transition = sum(35 < value < 177 for value in far)
    assert 6 <= transition <= 22, f'Wrong blur width: {transition}'
    assert max(abs(a-b) for a,b in zip(far_sharp,far_sharp[1:])) > 120
    # Defocused orange foreground extends across the original silhouette onto
    # a sharp blue background. Neither an unblurred mask nor a dark halo passes.
    edge = round(width * .45)
    near = [bokeh(x, height // 2)[0] for x in range(edge-16, edge+17)]
    assert bokeh(edge+3,height//2)[0] > sharp(edge+3,height//2)[0] + 15, \
        'Foreground disk did not spread outside the silhouette'
    assert max(abs(a-b) for a,b in zip(near,near[1:])) < 45, \
        f'Near composite leaves a hard edge: {near}'
    assert min(near) >= 18 and max(near) <= 219, 'Dark/bright fringe'
    # Focused green occluder in front of defocused background stays opaque;
    # no out-of-focus white colour bleeds into its centre or softens its edge.
    y = height * 5 // 6
    focus_error = max(abs(a-b) for x in range(930,990)
                      for a,b in zip(sharp(x,y),bokeh(x,y)))
    assert focus_error <= 2, f'Focused subject contaminated: {focus_error}'
    focus_edge = [bokeh(x,y)[1] for x in range(991,1005)]
    assert max(abs(a-b) for a,b in zip(focus_edge,focus_edge[1:])) >= 15, \
        'Focused edge was blurred'
    return dict(far_transition_pixels=transition, far_max_jump=max(jumps),
                near_max_jump=max(abs(a-b) for a,b in zip(near,near[1:])),
                focus_error=focus_error, far_profile=far, near_profile=near)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--executable',type=Path,required=True)
    parser.add_argument('--output-dir',type=Path,required=True)
    args=parser.parse_args()
    output=args.output_dir.resolve()
    output.mkdir(parents=True,exist_ok=True)
    startup=None
    if os.name=='nt':
        startup=subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow=subprocess.SW_HIDE
    for mode in ('sharp','bokeh'):
        command=[str(args.executable.resolve()),'--play-city=100000','--flat-terrain',
                 '--play-city-capture-view=rooftops','--photo-dof-test',
                 f'--play-city-capture={output / (mode+".bmp")}',
                 f'--play-city-save={output / "chart.city"}']
        if mode=='sharp': command.append('--photo-dof-test-sharp')
        subprocess.run(command,check=True,timeout=60,startupinfo=startup)
    report=check_chart(output/'sharp.bmp',output/'bokeh.bmp')
    try:
        check_chart(output/'sharp.bmp',output/'sharp.bmp')
    except AssertionError:
        pass
    else:
        raise AssertionError('The edge gate accepted unblurred silhouettes')
    (output/'edges.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('GPU DoF silhouette/coverage/focus gates passed:',report)


if __name__=='__main__':
    main()
