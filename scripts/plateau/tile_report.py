#!/usr/bin/env python3
"""PLATEAU 2022 CityGML tile -> building statistics (jsonl) + wall-texture colours (jsonl).
Only statistics are stored. Usage:
  python3 scripts/plateau/tile_report.py <tile.gml> --zip <zip-url> --out out/plateau/stats/<tile> [--max-textures 400]
Output: <out>.bldg.jsonl  (h, area, w, d, flat roof ratio, lod2, zone)
        <out>.tex.jsonl   (wall/roof texture mean colour, dominant colour, size)"""
import argparse, io, json, math, os, random, sys, zipfile
import xml.etree.ElementTree as ET
sys.path.insert(0, os.path.dirname(__file__))
from remote_zip import RemoteFile
from PIL import Image

G = '{http://www.opengis.net/gml}'
def local(tag): return tag.rsplit('}', 1)[-1]

def project(v):
    pts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v) - 2, 3)]
    lat0 = pts[0][0]; kx = 111320.0 * math.cos(math.radians(lat0)); ky = 110540.0
    return [(p[1] * kx, p[0] * ky, p[2]) for p in pts]

def newell(p):
    nx = ny = nz = 0.0
    for i in range(len(p) - 1):
        a, b = p[i], p[i + 1]
        nx += (a[1] - b[1]) * (a[2] + b[2]); ny += (a[2] - b[2]) * (a[0] + b[0]); nz += (a[0] - b[0]) * (a[1] + b[1])
    l = math.sqrt(nx * nx + ny * ny + nz * nz)
    return (nx / l, ny / l, nz / l, l / 2) if l > 1e-9 else (0, 0, 1, 0)

def area2d(p):
    return abs(sum(p[i][0] * p[i + 1][1] - p[i + 1][0] * p[i][1] for i in range(len(p) - 1))) / 2

def min_box(p):
    best = None
    for i in range(len(p) - 1):
        dx, dy = p[i + 1][0] - p[i][0], p[i + 1][1] - p[i][1]; l = math.hypot(dx, dy)
        if l < 1e-6: continue
        ux, uy = dx / l, dy / l
        us = [q[0] * ux + q[1] * uy for q in p]; vs = [-q[0] * uy + q[1] * ux for q in p]
        w, d = max(us) - min(us), max(vs) - min(vs)
        if best is None or w * d < best[0] * best[1]: best = (w, d)
    return best or (0, 0)

def posv(poly):
    el = poly.find('.//' + G + 'posList')
    return [float(x) for x in el.text.split()] if el is not None and el.text else None

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('gml'); ap.add_argument('--zip'); ap.add_argument('--out', required=True)
    ap.add_argument('--max-textures', type=int, default=400); a = ap.parse_args()
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    surf = {}  # polygon id -> surface kind
    nb = 0
    with open(a.out + '.bldg.jsonl', 'w', encoding='utf-8') as out:
        for _, e in ET.iterparse(a.gml, events=('end',)):
            if local(e.tag) != 'Building': continue
            h = None; fp = None; zone = None; roof_area = flat_area = 0.0; lod2 = False
            for ch in e:
                t = local(ch.tag)
                if t == 'measuredHeight' and ch.text: h = float(ch.text)
                elif t == 'lod0RoofEdge' or (t == 'lod0FootPrint' and fp is None):
                    poly = ch.find('.//' + G + 'Polygon'); v = posv(poly) if poly is not None else None
                    if v and len(v) >= 12: fp = project(v)
                elif t == 'lod2Solid': lod2 = True
                elif t == 'buildingDetailAttribute':
                    for x in ch.iter():
                        if local(x.tag) == 'districtsAndZonesType': zone = (x.text or '').strip()
                elif t == 'boundedBy':
                    for s in ch:
                        kind = local(s.tag)
                        for poly in s.iter(G + 'Polygon'):
                            pid = poly.get(G + 'id')
                            if pid: surf[pid] = kind
                            if kind == 'RoofSurface':
                                v = posv(poly)
                                if v and len(v) >= 12:
                                    nx, ny, nz, ar = newell(project(v)); roof_area += ar
                                    if abs(nz) > 0.97: flat_area += ar
            rec = {'h': h, 'lod2': lod2, 'zone': zone}
            if fp and len(fp) >= 4:
                rec['area'] = round(area2d(fp), 1); w, d = min_box(fp); rec['w'], rec['d'] = round(max(w, d), 1), round(min(w, d), 1)
            if roof_area > 0: rec['flat'] = round(flat_area / roof_area, 2)
            out.write(json.dumps(rec) + '\n'); nb += 1; e.clear()
    print('buildings', nb, 'surfaces', len(surf), file=sys.stderr)
    tex = {}
    for _, e in ET.iterparse(a.gml, events=('end',)):
        if local(e.tag) != 'ParameterizedTexture': continue
        uri = None; kinds = {}
        for x in e.iter():
            t = local(x.tag)
            if t == 'imageURI': uri = (x.text or '').strip()
            elif t == 'target':
                k = surf.get((x.get('uri') or '').lstrip('#'))
                if k: kinds[k] = kinds.get(k, 0) + 1
        if uri and kinds: tex[uri] = max(kinds, key=kinds.get)
        e.clear()
    print('textures', len(tex), file=sys.stderr)
    items = [(u, k) for u, k in tex.items() if k in ('WallSurface', 'RoofSurface')]
    random.Random(1).shuffle(items); items = items[:a.max_textures]
    z = zipfile.ZipFile(RemoteFile(a.zip)) if a.zip else None
    base = '13100_tokyo23-ku_2022_citygml_1_2_op/udx/bldg/'
    n = 0
    with open(a.out + '.tex.jsonl', 'w', encoding='utf-8') as out:
        for uri, kind in items:
            try:
                data = z.read(base + uri)
                im = Image.open(io.BytesIO(data)).convert('RGB'); sz = im.size
                sm = im.resize((16, 16)); px = list(sm.getdata())
                mean = tuple(round(sum(p[i] for p in px) / len(px)) for i in range(3))
                bk = {}
                for p in px: bk.setdefault((p[0] // 48, p[1] // 48, p[2] // 48), []).append(p)
                dom = max(bk.values(), key=len); domc = tuple(round(sum(p[i] for p in dom) / len(dom)) for i in range(3))
                out.write(json.dumps({'kind': kind, 'mean': mean, 'dom': domc, 'size': sz}) + '\n'); n += 1
            except Exception as ex:
                print('tex fail', uri, ex, file=sys.stderr)
    print('texture colours', n, file=sys.stderr)

main()
