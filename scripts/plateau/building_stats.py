#!/usr/bin/env python3
"""Extract per-building statistics from PLATEAU CityGML bldg files (zip or gml).

Usage: python3 -I scripts/plateau/building_stats.py <bldg.zip|file.gml>... -o out/plateau/x.jsonl
One JSON line per building: height, storeys, usage, year, roof, footprint area, oriented-box dims, lod2.
Only statistics are kept; no geometry is stored.
"""
import argparse, io, json, math, sys, zipfile
import xml.etree.ElementTree as ET

NS = {'bldg': 'http://www.opengis.net/citygml/building/2.0', 'gml': 'http://www.opengis.net/gml',
      'gen': 'http://www.opengis.net/citygml/generics/2.0'}
B = '{%s}' % NS['bldg']
G = '{%s}' % NS['gml']

def project(coords):
    # lat lon h triples -> local meters
    lat0 = coords[0][0]
    kx = 111320.0 * math.cos(math.radians(lat0)); ky = 110540.0
    return [(c[1] * kx, c[0] * ky) for c in coords]

def area(pts):
    s = 0.0
    for i in range(len(pts) - 1):
        s += pts[i][0] * pts[i + 1][1] - pts[i + 1][0] * pts[i][1]
    return abs(s) / 2

def min_box(pts):
    # minimum-area oriented bounding box via rotating over edge directions
    best = None
    for i in range(len(pts) - 1):
        dx, dy = pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]
        l = math.hypot(dx, dy)
        if l < 1e-6: continue
        ux, uy = dx / l, dy / l
        us = [p[0] * ux + p[1] * uy for p in pts]; vs = [-p[0] * uy + p[1] * ux for p in pts]
        w, d = max(us) - min(us), max(vs) - min(vs)
        if best is None or w * d < best[0] * best[1]: best = (w, d)
    return best or (0, 0)

def ring(poly):
    el = poly.find('.//' + G + 'posList')
    if el is None or not el.text: return None
    v = [float(x) for x in el.text.split()]
    return [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v) - 2, 3)]

def child_text(e, tag):
    c = e.find(B + tag)
    return c.text.strip() if c is not None and c.text else None

def parse(stream, out, source):
    n = 0
    for _, e in ET.iterparse(stream, events=('end',)):
        if e.tag != B + 'Building': continue
        rec = {'src': source}
        h = child_text(e, 'measuredHeight')
        rec['h'] = float(h) if h else None
        s = child_text(e, 'storeysAboveGround')
        rec['floors'] = int(s) if s and s.lstrip('-').isdigit() and int(s) > 0 else None
        rec['usage'] = child_text(e, 'usage')
        rec['year'] = child_text(e, 'yearOfConstruction')
        rec['roof'] = child_text(e, 'roofType')
        rec['class'] = child_text(e, 'class')
        rec['lod2'] = e.find(B + 'lod2Solid') is not None or e.find(B + 'boundedBy') is not None
        fp = e.find(B + 'lod0FootPrint')
        if fp is None: fp = e.find(B + 'lod0RoofEdge')
        r = ring(fp) if fp is not None else None
        if r and len(r) >= 4:
            p = project(r)
            rec['area'] = round(area(p), 1)
            w, d = min_box(p)
            rec['w'], rec['d'] = round(max(w, d), 1), round(min(w, d), 1)
        out.write(json.dumps(rec, ensure_ascii=False) + '\n'); n += 1
        e.clear()
    return n

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('inputs', nargs='+'); ap.add_argument('-o', required=True)
    a = ap.parse_args(); total = 0
    with open(a.o, 'w', encoding='utf-8') as out:
        for path in a.inputs:
            if path.endswith('.zip'):
                z = zipfile.ZipFile(path)
                for name in z.namelist():
                    if name.endswith('.gml'):
                        with z.open(name) as f: total += parse(f, out, name[:8])
                        print(name, total, file=sys.stderr)
            else:
                with open(path, 'rb') as f: total += parse(f, out, path)
    print('buildings', total)
main()
