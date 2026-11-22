#!/usr/bin/env python3
"""Tile captured scene BMPs into one labelled JPEG: contact_sheet.py <shots.txt> <out.jpg> [cols]."""
import sys
from PIL import Image, ImageDraw

rows = [l.split('|') for l in open(sys.argv[1], encoding='utf-8-sig').read().splitlines() if l.strip()]
cols = int(sys.argv[3]) if len(sys.argv) > 3 else 3
w, h = 640, 360
sheet = Image.new('RGB', (cols * w, ((len(rows) + cols - 1) // cols) * h))
for i, (name, path) in enumerate(rows):
    try:
        im = Image.open(path).convert('RGB').resize((w, h))
    except Exception:
        im = Image.new('RGB', (w, h), (60, 0, 0))
    ImageDraw.Draw(im).text((8, 6), name, fill=(255, 255, 255))
    sheet.paste(im, ((i % cols) * w, (i // cols) * h))
sheet.save(sys.argv[2], quality=88)
