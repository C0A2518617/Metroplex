"""Fraction of clipped (near-white) pixels in spec-shot images. Usage: night_clip_metric.py img..."""
import sys
from PIL import Image
for p in sys.argv[1:]:
    im=Image.open(p).convert('RGB'); px=im.getdata(); n=len(px)
    clip=sum(1 for r,g,b in px if min(r,g,b)>=245)
    bright=sum(1 for r,g,b in px if max(r,g,b)>=250)
    print(f"{p.split('spec_shots')[-1]}: white={clip/n*100:.2f}% bright={bright/n*100:.2f}%")
