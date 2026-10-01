"""Bake real reference triangles orthographically to a padded equipment atlas.

Run with python3. No third-party packages; OBJ source and PNG output are
deterministic. Coordinates are panel-local x/y/depth, with +depth facing camera.
The resulting albedo includes soft studio shading of the modelled fine relief.
"""
from pathlib import Path
import math
import struct
import zlib

SIZE = 512
PANEL = SIZE // 2
GUTTER = 4
triangles = []


def box(panel, x, y, z, w, h, d, color):
    points = [(x + sx*w/2, y + sy*h/2, z + sz*d/2)
              for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]
    for face in ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
                 (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
        for a, b, c in ((0, 1, 2), (0, 2, 3)):
            triangles.append((panel, points[face[a]], points[face[b]], points[face[c]], color))


def disk(panel, x, y, z, radius, color, segments=48):
    for i in range(segments):
        a, b = i*math.tau/segments, (i+1)*math.tau/segments
        triangles.append((panel, (x, y, z),
                          (x+radius*math.cos(a), y+radius*math.sin(a), z),
                          (x+radius*math.cos(b), y+radius*math.sin(b), z), color))


def make_reference():
    for panel in range(4):
        box(panel, 0, 0, -.04, 1, 1, .05, (158, 166, 165))
    # Raised angled louver lips with dark recesses.
    for i in range(10):
        y = -.40+i*.088
        box(0, 0, y, 0, .85, .064, .04, (62, 70, 73))
        box(0, 0, y+.018, .035, .88, .018, .065, (178, 184, 179))
    # Fan shroud, individually modelled pitched fan blades, and grille bars.
    disk(1, 0, 0, .005, .43, (52, 58, 61))
    for i in range(12):
        a = i*math.tau/12
        pts = [(r*math.cos(a+t), r*math.sin(a+t), z)
               for r, t, z in ((.09, 0, .04), (.36, -.10, .025), (.36, .23, .08), (.09, .26, .04))]
        for a0, b0, c0 in ((0, 1, 2), (0, 2, 3)):
            triangles.append((1, pts[a0], pts[b0], pts[c0], (157, 164, 162)))
    disk(1, 0, 0, .095, .09, (189, 194, 189))
    for i in range(-5, 6):
        y=i*.065
        width=2*math.sqrt(.40**2-y*y)
        box(1, 0, y, .11, width, .009, .012, (187, 192, 185))
    # Water-tank seam flanges and bolt heads.
    for pos in (-.30, .30):
        box(2, pos, 0, .02, .022, .96, .04, (194, 199, 190))
        box(2, 0, pos, .02, .96, .022, .04, (194, 199, 190))
        for other in (-.40, -.10, .10, .40):
            disk(2, pos, other, .052, .016, (81, 88, 89), 6)
            disk(2, other, pos, .052, .016, (81, 88, 89), 6)
    # Cabinet door recess, hinges and handle.
    box(3, 0, 0, 0, .78, .84, .025, (67, 76, 76))
    box(3, 0, 0, .018, .74, .80, .025, (176, 180, 164))
    for y in (-.29, .29):
        box(3, -.37, y, .045, .045, .09, .035, (107, 114, 112))
    box(3, .27, 0, .06, .026, .14, .055, (64, 70, 69))


def bake():
    pixels = bytearray([0] * (SIZE*SIZE*3))
    depth = [-math.inf] * (SIZE*SIZE)
    for panel, a, b, c, color in triangles:
        ox, oy = (panel % 2)*PANEL, (panel // 2)*PANEL
        scale = PANEL-2*GUTTER-1
        p = [(ox+GUTTER+(v[0]+.5)*scale, oy+GUTTER+(.5-v[1])*scale, v[2]) for v in (a, b, c)]
        area=(p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[1][1]-p[0][1])*(p[2][0]-p[0][0])
        if abs(area)<1e-10:
            continue
        ab=[b[i]-a[i] for i in range(3)]; ac=[c[i]-a[i] for i in range(3)]
        n=(ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0])
        norm=math.sqrt(sum(v*v for v in n))
        shade=.68+.32*max(0, (n[0]*-.35+n[1]*.45+abs(n[2])*.82)/norm)
        rgb=bytes(min(255, round(channel*shade)) for channel in color)
        for y in range(max(oy+GUTTER, math.floor(min(v[1] for v in p))), min(oy+PANEL-GUTTER, math.ceil(max(v[1] for v in p))+1)):
            for x in range(max(ox+GUTTER, math.floor(min(v[0] for v in p))), min(ox+PANEL-GUTTER, math.ceil(max(v[0] for v in p))+1)):
                u=((p[1][0]-x)*(p[2][1]-y)-(p[1][1]-y)*(p[2][0]-x))/area
                v=((p[2][0]-x)*(p[0][1]-y)-(p[2][1]-y)*(p[0][0]-x))/area
                w=1-u-v
                if min(u,v,w)<-1e-8:
                    continue
                z=u*p[0][2]+v*p[1][2]+w*p[2][2]; index=y*SIZE+x
                if z>=depth[index]:
                    depth[index]=z; pixels[index*3:index*3+3]=rgb
    # Extrude edge texels into every gutter, preventing cross-panel mip seams.
    for panel in range(4):
        ox,oy=panel%2*PANEL,panel//2*PANEL
        for y in range(oy,oy+PANEL):
            for x in range(ox,ox+PANEL):
                sx=max(ox+GUTTER,min(ox+PANEL-GUTTER-1,x))
                sy=max(oy+GUTTER,min(oy+PANEL-GUTTER-1,y))
                pixels[(y*SIZE+x)*3:(y*SIZE+x)*3+3]=pixels[(sy*SIZE+sx)*3:(sy*SIZE+sx)*3+3]
    return pixels


def write_png(path, pixels):
    def chunk(kind, data):
        return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
    raw=b''.join(b'\0'+pixels[y*SIZE*3:(y+1)*SIZE*3] for y in range(SIZE))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',SIZE,SIZE,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))


if __name__ == '__main__':
    make_reference()
    root=Path(__file__).resolve().parents[1]/'assets_source/textures/buildings'
    write_png(root/'rooftop_equipment_projection_bake.png',bake())
    obj=[]
    for i,(panel,a,b,c,color) in enumerate(triangles):
        obj.append(f'g panel_{panel}')
        obj.extend(f'v {v[0]+(panel%2)*1.2:.6f} {v[1]-(panel//2)*1.2:.6f} {v[2]:.6f}' for v in (a,b,c))
        obj.append(f'f {i*3+1} {i*3+2} {i*3+3}')
    (root/'rooftop_equipment_bake_source.obj').write_text('\n'.join(obj)+'\n',encoding='utf-8')
    print(f'Baked {len(triangles)} reference triangles to {SIZE}x{SIZE}; source OBJ retained.')
