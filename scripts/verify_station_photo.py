"""Real DX12 A/B gate: station remains readable while distant detail softens.

This checks rendering behaviour, not artistic merit. Keep both untouched BMPs.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
from verify_tamagawa_day_cycle import inspect_bmp


def detail(path, bounds):
    data = path.read_bytes()
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    stride = ((width * bits + 31) // 32) * 4
    def luma(x, y):
        row = abs(height)-1-y if height > 0 else y
        i = offset + row*stride + x*(bits//8)
        b, g, r = data[i:i+3]
        return .2126*r + .7152*g + .0722*b
    values = []
    x0, y0, x1, y1 = bounds
    for y in range(y0, y1, 3):
        for x in range(x0, x1, 3):
            c = luma(x,y)
            values.append(abs(luma(x-1,y)-2*c+luma(x+1,y)) / max(25, c))
    return sum(values)/len(values)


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
    report={}
    for mode in ('neutral','photo'):
        target=output/(mode+'.bmp')
        command=[str(args.executable.resolve()),'--play-city=100000','--flat-terrain',
            '--station-skyline','--time-of-day=17.10','--play-city-capture-view=rooftops',
            '--capture-x=475','--capture-z=460','--capture-height=110',
            '--capture-yaw=1.95','--capture-pitch=1.08',f'--play-city-capture={target}',
            f'--play-city-save={output / "skyline.city"}']
        if mode=='photo': command.append('--photo-mode')
        subprocess.run(command,check=True,timeout=60,startupinfo=startup)
        report[mode]=inspect_bmp(target)
        report[mode]['far_detail']=detail(target,(500,90,1750,230))
        report[mode]['station_detail']=detail(target,(740,450,1170,640))
    far=report['photo']['far_detail']/max(1e-9,report['neutral']['far_detail'])
    station=report['photo']['station_detail']/max(1e-9,report['neutral']['station_detail'])
    report['far_detail_ratio']=far
    report['station_detail_ratio']=station
    (output/'comparison.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    assert report['photo']['sha256'] != report['neutral']['sha256'], 'Photo toggle has no effect'
    assert far < .85, f'Distant detail not softened: {far}'
    assert station > .65, f'Station over-blurred: {station}'
    subprocess.run([str(args.executable.resolve()),f'--validate-save={output / "skyline.city"}'],
                   check=True,timeout=30,startupinfo=startup)
    print(f'Photo A/B passed: far detail={far:.3f}, station detail={station:.3f}')


if __name__=='__main__':
    main()
