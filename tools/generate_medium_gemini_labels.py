"""Generate revision3 Japanese vector signs. Run Blender with -- FONT SLOT.

Uses the local Japanese font as an outline source; no font or bitmap is copied.
Revision2 lettering remains unchanged for existing saved buildings.
"""
import sys
import json
import math
from pathlib import Path
import bpy
import bmesh

font_path, slot = sys.argv[sys.argv.index('--') + 1:][:2]
slot = int(slot)
font = bpy.data.fonts.load(font_path)
labels = {
    11: [('青葉文具', -4.24, 2.14, 3.4, 1.25, .18, 20, 'side'),
         ('ご案内', -4.24, 1.80, 3.4, 1.15, .20, 7, 'side'),
         ('2F 青葉ゼミ\n3F 個別指導\n4F 水城設計\n5F 貸事務所', -4.24, 1.15, 3.4, 1.30, .95, 7, 'side')],
    50: [('2F さくら内科', -2.6, 4.20, 6.47, 4.1, .43, 7),
         ('3F こもれび小児科', -2.6, 7.30, 6.47, 4.1, .43, 18),
         ('4F ひかり歯科', -2.6, 10.40, 6.47, 4.1, .43, 7),
         ('5F あおば健診', -2.6, 13.50, 6.47, 4.1, .43, 7),
         ('2F', 1.75, 5.35, 6.075, .88, .68, 24),
         ('さくら内科', -2.6, 5.35, 6.075, 3.8, .72, 24),
         ('3F', 1.75, 8.45, 6.075, .88, .68, 18),
         ('こもれび小児科', -2.6, 8.45, 6.075, 3.8, .72, 18),
         ('4F', 1.75, 11.55, 6.075, .88, .68, 7),
         ('ひかり歯科', -2.6, 11.55, 6.075, 3.8, .72, 7),
         ('5F', 1.75, 14.65, 6.075, .88, .68, 7),
         ('あおば健診', -2.6, 14.65, 6.075, 3.8, .72, 7),
         ('調剤薬局', -1.2, 1.6, 6.10, 2.1, .43, 7),
         ('処方せん受付', -4.6, 1.6, 6.10, 2.4, .43, 7),
         ('診療案内', 4.45, 1.8, 6.20, .64, .18, 18)],
    12: [('学習塾', 7, 13.4, 8.17, 3.5, .88, 7),
         ('歯 科', -7, 13.4, 8.17, 3.5, .88, 7),
         ('個別指導', -4.5, 10.15, 8.17, 3.4, .62, 20),
         ('美容室', -9.5, 10.15, 8.17, 3.4, .62, 20),
         ('事務所', -12.20, 9.45, 1.3, 2.5, .62, 20, 'side'),
         ('駅前商店街', 7, 2.40, 8.25, 4.6, .30, 7)],
    39: [('こ\nは\nく\nビ\nル', -3.47, 7.0, 5.02, .48, 3.8, 7)],
    73: [('宵町食堂', -2.35, 2.48, 5.43, 2.65, .30, 7),
         ('お\n持\nち\n帰\nり', -4.89, 1.63, 5.80, .34, 1.6, 15),
         ('営\n業\n中', -.84, 1.63, 5.80, .34, 1.6, 7),
         ('ご案内', 1.55, 2.13, 4.76, .60, .14, 7),
         ('2F 焼肉\n3F 居酒屋\n4F 食事\n5F カラオケ', 1.55, 1.55, 4.76, .65, .83, 20)],
    53: [('み\nの\nり\nス\nー\nパ\nー', -8.39, 9.10, 8.72, .60, 4.5, 18)],
    58: [('三\n葉\n百\n貨\n店', -8.3, 5.65, 8.95, .52, 1.95, 7),
         ('三\n葉\n百\n貨\n店', 8.3, 5.65, 8.95, .52, 1.95, 7),
         ('大\n感\n謝\n祭', -7.5, 5.65, 8.95, .43, 1.95, 7),
         ('大\n感\n謝\n祭', 9.1, 5.65, 8.95, .43, 1.95, 7)],
    68: [('生活家電\n家具\nインテリア', -7.10, 6.35, 8.62, 2.0, 1.45, 17),
         ('家\n具\nフ\nェ\nア', 9.66, 1.63, 9.10, .34, 1.60, 7),
         ('配\n送\n無\n料', -10.14, 1.63, 9.10, .34, 1.60, 7),
         ('青葉電器', 7.10, 5.70, 8.62, 2.05, .28, 17),
         ('配送無料', -8.0, 1.80, 8.06, .46, .32, 15),
         ('お買得', 2.5, 1.80, 8.06, .46, .32, 15),
         ('特売', -7.9, 1.17, 9.37, .48, .14, 15),
         ('特売', 7.9, 1.17, 9.37, .48, .14, 15),
         ('新生活フェア', -7.0, 2.55, 8.24, 4.5, .28, 7),
         ('配送・設置無料', 7.0, 2.55, 8.24, 4.5, .28, 7)],
    41: [('ビ\nジ\nネ\nス\nホ\nテ\nル\n港\n路', -6.5, 9.6, 6.55, .65, 6.65, 20),
         ('Wi-Fi', -3.0, 1.58, 6.21, .46, .12, 17),
         ('P', -7.20, 1.88, 5.1, .45, .62, 7, 'side')],
    75: [('Wi-Fi', 4.6, 1.90, 6.17, .40, .12, 17)],
}.get(slot, [])
vertices, faces, inks, details = [], [], [], []
for label_index, label in enumerate(labels):
    text, x, y, z, width, height, ink = label[:7]
    side = len(label) > 7 and label[7] == 'side'
    curve = bpy.data.curves.new('Japanese commercial sign', 'FONT')
    curve.body, curve.font, curve.resolution_u = text, font, 1
    curve.align_x = curve.align_y = 'CENTER'
    obj = bpy.data.objects.new(text, curve)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    mesh = obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=list(bm.faces))
    bm.to_mesh(mesh)
    bm.free()
    xs, ys = [v.co.x for v in mesh.vertices], [v.co.y for v in mesh.vertices]
    scale = min(width / (max(xs)-min(xs)), height / (max(ys)-min(ys)))
    start = len(vertices)
    for v in mesh.vertices:
        u = -(v.co.x-(min(xs)+max(xs))/2)*scale
        height_y = y+(v.co.y-(min(ys)+max(ys))/2)*scale
        vertices.append((x, height_y, z+u) if side else (x+u, height_y, z))
    for poly in mesh.polygons:
        a, b, c = poly.vertices
        va, vb, vc = (vertices[start+i] for i in (a, c, b))
        horizontal = 2 if side else 0
        area = abs((vb[horizontal]-va[horizontal])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[horizontal]-va[horizontal]))
        if area > 1.e-7:
            faces.append((start+a+1, start+c+1, start+b+1))
            inks.append(ink)
            details.append(not (slot == 50 and label_index < 4))
    obj.select_set(False)
if slot in (11, 12, 39, 41, 53, 58, 68, 73, 75):
    # Reuse the published OFL glyph outlines without changing revision2 files.
    source = {11:'seminar_tenant_letters_v2.obj',12:'station_plaza_letters_v2.obj',39:'showa_tenant_letters_v2.obj',41:'hotel_letters_v2.obj',53:'supermarket_letters_v2.obj',58:'department_letters_v2.obj',68:'specialist_letters_v2.obj',73:'dining_tenant_letters_v2.obj',75:'amusement_letters_v2.obj'}[slot]
    extra_vertices, extra_faces, extra_inks, extra_details = vertices, faces, inks, details
    vertices, faces, inks, details = [], [], [], []
    source_detail = False
    model_root = Path(__file__).resolve().parents[1] / 'assets_source/models/medium_commercial'
    for line in (model_root / source).read_text(encoding='utf-8').splitlines():
        parts = line.split()
        if parts and parts[0] == 'v':
            point = tuple(map(float, parts[1:4]))
            if slot == 53 and point[1] < 4.0:
                point = (point[0]*.67-1.0, point[1], point[2]+.035)
            if slot == 68 and point[1] > 5.0:
                point = (point[0]*.66, point[1], point[2])
            if slot == 58:
                point = (point[0]-1.2, point[1], point[2]+.025)
            vertices.append(point)
        elif parts and parts[0] == 'g':
            source_detail = 'detail' in parts[1:]
        elif parts and parts[0] == 'f':
            face = tuple(int(value.split('/')[0]) for value in parts[1:4])
            x = sum(vertices[i-1][0] for i in face) / 3
            y = sum(vertices[i-1][1] for i in face) / 3
            if slot == 41 and x < -6.0:
                continue
            if slot == 39 and x < -3.0:
                continue
            ink = 7
            if slot == 39 and x > -3.0 and y < 7.0:
                ink = 20
            if slot == 73 and 3.5 < y < 12.8:
                ink = 20
            if slot in (41, 53):
                ink = 20
            if slot == 58:
                ink = 15 if x > 0 else 17
            faces.append(face)
            inks.append(ink)
            details.append((y >= 3.0 and x >= -3.0) if slot == 39 else source_detail)
    offset = len(vertices)
    vertices.extend(extra_vertices)
    faces.extend(tuple(index + offset for index in face) for face in extra_faces)
    inks.extend(extra_inks)
    details.extend(extra_details)

if slot == 50:
    # Published clinic glyphs are reused on four small side signs. Width and
    # floor spacing are fitted to those signs, without touching old geometry.
    old_vertices=[]
    for line in (Path(__file__).resolve().parents[1] / 'assets_source/models/medium_commercial/clinic_tenant_letters_v2.obj').read_text(encoding='utf-8').splitlines():
        parts=line.split()
        if parts and parts[0]=='v':
            p=tuple(map(float,parts[1:4]));old_vertices.append(p)
        elif parts and parts[0]=='f':
            oldface=[old_vertices[int(k.split('/')[0])-1] for k in parts[1:4]]
            center_y=sum(p[1] for p in oldface)/3
            floor=round((center_y-4.20)/3.1)
            if not 0<=floor<4:continue
            start=len(vertices)
            for x,y,z in oldface:vertices.append((-7.18,y+1.15,(x+2.6)))
            faces.append((start+1,start+2,start+3));inks.append(18 if floor==1 else 7);details.append(True)

def polygon(points, ink, detail=True):
    if len(points)>2 and max(p[2] for p in points)-min(p[2] for p in points)<1.e-8:
        a,b,c=points[:3]
        if (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])<0:
            points=list(reversed(points))
    start = len(vertices)
    vertices.extend(points)
    for n in range(1, len(points)-1):
        faces.append((start+1, start+n+1, start+n+2))
        inks.append(ink)
        details.append(detail)

def ellipse(x, y, z, rx, ry, ink, count=20):
    polygon([(x+rx*math.cos(n*2*math.pi/count), y+ry*math.sin(n*2*math.pi/count), z) for n in range(count)], ink)

if slot == 53:
    # Original fruit emblem: orange, apple, and paired leaves.
    ellipse(6.25, 3.25, 8.57, .32, .34, 19)
    ellipse(6.75, 3.32, 8.575, .28, .32, 15)
    polygon([(6.35,3.60,8.58),(6.40,3.95,8.58),(6.73,3.77,8.58)],18)
    polygon([(6.32,3.58,8.58),(5.95,3.80,8.58),(5.88,3.50,8.58)],18)
    for y in (6.75,9.75,12.75,15.75):
        polygon([(-6.95,y+.18,8.10),(-6.77,y-.18,8.10),(-6.59,y+.18,8.10)],15)
if slot == 58:
    # Original red Mitsuba three-leaf medallion, rather than an anonymous circle.
    ellipse(4.50,3.62,8.84,.56,.56,15)
    ellipse(4.50,3.62,8.845,.45,.45,16)
    for angle in (90,210,330):
        radians=math.radians(angle)
        ellipse(4.50+.20*math.cos(radians),3.62+.20*math.sin(radians),8.85,.17,.20,15,14)
if slot == 68:
    ellipse(7.10,6.70,8.64,.68,.40,17)
    polygon([(6.48,6.7,8.65),(7.1,6.47,8.65),(7.72,6.9,8.65),(7.1,6.67,8.65)],7)
    ellipse(7.50,6.92,8.66,.26,.12,15,12)
    for y in (9.55,13.15,16.75):
        polygon([(5.34,y+.15,8.09),(5.50,y-.15,8.09),(5.66,y+.15,8.09)],15)
if slot == 12:
    for x in (9.5,-4.5,-9.5):
        polygon([(x-.18,15.60,8.10),(x,15.24,8.10),(x+.18,15.60,8.10)],15)
    # The open ends of these thin metal ladder rungs are against their rails.
    # Four longitudinal faces preserve their shape and save 304 triangles.
    def rung(x,y,z,width,thickness):
        x0,x1=x-width/2,x+width/2;y0,y1=y-thickness/2,y+thickness/2;z0,z1=z-thickness/2,z+thickness/2
        for quad in (((x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)),
                     ((x0,y1,z0),(x1,y1,z0),(x1,y0,z0),(x0,y0,z0)),
                     ((x0,y1,z1),(x1,y1,z1),(x1,y1,z0),(x0,y1,z0)),
                     ((x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1))):
            start=len(vertices);vertices.extend(quad)
            faces.extend(((start+1,start+2,start+3),(start+1,start+3,start+4)));inks.extend((21,21));details.extend((True,True))
    for wing in (-7,7):
        for n in range(30):rung(wing-2.725,7+.34*n,-9.98,.55,.035)
        for n in range(8):rung(wing+3.5,17.04+.30*n,-6.43,.64,.04)
if slot in (41,75):
    x,y,z=(-3.0,1.97,6.22) if slot==41 else (4.6,2.24,6.18)
    for radius in (.09,.15,.21):
        for n in range(7):
            a=math.radians(40+n*100/7);b=math.radians(40+(n+1)*100/7)
            polygon([(x+(radius-.013)*math.cos(a),y+(radius-.013)*math.sin(a),z),
                     (x+(radius+.013)*math.cos(a),y+(radius+.013)*math.sin(a),z),
                     (x+(radius+.013)*math.cos(b),y+(radius+.013)*math.sin(b),z),
                     (x+(radius-.013)*math.cos(b),y+(radius-.013)*math.sin(b),z)],17)

# Thin joint strips are actual near geometry, clipped to the existing bearing
# walls so no opaque grid crosses the genuine window apertures.
if slot in (11, 41):
    layout_path = Path(__file__).resolve().parents[1] / 'assets_source/models/medium_commercial/round2-tile-layout.json'
    layout = json.loads(layout_path.read_text(encoding='utf-8'))['buildings'][str(slot)]
    max_strips = {11:900,53:750,58:1000,41:1000}[slot]
    def strips_for(pitch):
        strips=[]
        for part in layout:
            w,h,depth=part['dimensions']
            px,py,pz=part['position']; yaw=math.radians(part['rotation'][1])
            cosine,sine=math.cos(yaw),math.sin(yaw)
            def transform(u,v):
                return (px+u*cosine+(depth/2+.002)*sine,py+v,pz-u*sine+(depth/2+.002)*cosine)
            for n in range(1,int(w/pitch)+1):
                x=-w/2+n*pitch
                if x >= w/2-.012: continue
                strips.append([transform(x-.004,-h/2+.003),transform(x+.004,-h/2+.003),transform(x+.004,h/2-.003),transform(x-.004,h/2-.003)])
            for n in range(1,int(h/(pitch*.5))+1):
                y=-h/2+n*pitch*.5
                if y >= h/2-.012: continue
                strips.append([transform(-w/2+.003,y-.004),transform(w/2-.003,y-.004),transform(w/2-.003,y+.004),transform(-w/2+.003,y+.004)])
        return strips
    pitch=.30
    strips=strips_for(pitch)
    while len(strips)>max_strips:
        pitch+=.02
        strips=strips_for(pitch)
    for points in strips:
        polygon(points,26)
    print('CERAMIC JOINTS',slot,len(strips),pitch)
out = Path(__file__).resolve().parents[1] / f'assets_source/models/medium_commercial/{slot}_letters_v3.obj'
with out.open('w', encoding='utf-8') as stream:
    stream.write('# Japanese glyph outlines, local font source; game geometry only.\n')
    for vertex in vertices:
        stream.write('v ' + ' '.join(f'{value:.7f}' for value in vertex) + '\n')
    for face, ink, detail in zip(faces, inks, details):
        stream.write(('g detail\n' if detail else 'g compact\n') + f'usemtl asset-slot-{ink}\nf ' + ' '.join(map(str, face)) + '\n')
print('MEDIUM LETTERING', slot, len(vertices), len(faces), out)
