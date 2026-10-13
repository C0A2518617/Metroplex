"""Create the rev3 tenant lettering using local Japanese vector outlines in Blender.
Run: blender -b --python tools/generate_ekimae_reference_labels.py -- FONT_PATH
"""
import sys
import math
from pathlib import Path
import bpy
import bmesh

font = bpy.data.fonts.load(sys.argv[sys.argv.index('--') + 1])
labels = [('五条ビル', 0, 25.1, 5.58, 6.5, 1.25,7,False),
          ('ラーメン屋', 1.7, 20.6, 5.54, 2.9, .66,7,False),
          ('龍神', -1.65, 20.6, 5.54, 2.8, 1.1,21,True),
          ('カラオケ\nまねきねこ', .65, 16.4, 5.54, 4.8, 1.42,20,False),
          ('居酒屋 三平', 0, 12.2, 5.54, 6.6, 1.05,21,False),
          ('ドラッグストア', 0, 8.0, 5.54, 6.5, 1.05,20,False),
          ('O P E N', 0, 3.8, 5.54, 4.5, .82,7,False),
          ('飲\nみ\n放\n題', -4.75, 17.0, 4.89, 1.18, 9.9,22,True),
          ('酒', -2.8, 2.05, 6.10, .40, .60,7,False),
          ('酒', 2.9, 2.05, 6.10, .40, .60,7,False),
          ('酒', -2.9, 12.2, 6.29, .36, .65,21,False),
          ('酒', -3.15, .72, 7.23, .38, .58,20,False),
          ('おすすめ', 2.7, 1.10, 7.10, .55, .12,7,False),
          ('営業中', -2.92, 2.25, 5.27, .54, .19,20,False),
          ('本日', -2.92, 1.55, 5.27, .54, .19,21,False),
          ('定食', -2.92, .85, 5.27, .54, .19,21,False),
          ('五条', -1, 2.62, 5.59, .72, .22,7,False)]
vertices, faces, materials = [], [], []
def text_mesh(text, inflate=0):
    curve = bpy.data.curves.new('Japanese tenant lettering', 'FONT')
    curve.body, curve.font, curve.resolution_u = text, font, 1
    curve.offset=inflate
    curve.align_x = curve.align_y = 'CENTER'
    ob = bpy.data.objects.new(text, curve)
    bpy.context.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.convert(target='MESH')
    mesh = ob.data
    bm = bmesh.new(); bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=list(bm.faces))
    bm.to_mesh(mesh); bm.free()
    ob.select_set(False)
    return mesh

for text, x, y, z, width, height, material, outline in labels:
    mesh=text_mesh(text)
    xs,ys=[v.co.x for v in mesh.vertices],[v.co.y for v in mesh.vertices]
    scale = min(width / (max(xs)-min(xs)), height / (max(ys)-min(ys)))
    layers=[(text_mesh(text,.018),7,z)] if outline else []
    layers.append((mesh,material,z+.035 if outline else z))
    for shape,ink,depth in layers:
        offset=len(vertices)
        for v in shape.vertices:
            vertices.append((x-(v.co.x-(min(xs)+max(xs))/2)*scale,
                             y+(v.co.y-(min(ys)+max(ys))/2)*scale,depth))
        for p in shape.polygons:
            a,b,c=p.vertices;va,vb,vc=(vertices[offset+i] for i in (a,c,b))
            area=abs((vb[0]-va[0])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[0]-va[0]))
            if area>1.e-7:faces.append((offset+a+1,offset+c+1,offset+b+1));materials.append(ink)

def polygon(points,ink):
    start=len(vertices)+1;vertices.extend(points)
    for i in range(1,len(points)-1):faces.append((start,start+i,start+i+1));materials.append(ink)

def ellipse(x,y,z,rx,ry,ink,n=16):
    polygon([(x+rx*math.cos(i*2*math.pi/n),y+ry*math.sin(i*2*math.pi/n),z) for i in range(n)],ink)

# Original simple beckoning-cat and beer pictograms, using the same material slots.
ellipse(-2.65,16.09,5.55,.31,.44,7)
ellipse(-2.65,16.66,5.55,.35,.31,7)
for x in [-2.91,-2.39]:polygon([(x-.10,16.8,5.55),(x+.10,16.8,5.55),(x,17.12,5.55)],7)
for x in [-2.78,-2.52]:ellipse(x,16.69,5.57,.035,.055,21,8)
ellipse(-2.65,16.54,5.58,.045,.035,20,8)
ellipse(-2.22,16.36,5.55,.13,.22,7)
ellipse(-2.65,16.25,5.57,.22,.045,20)
ellipse(-2.65,16.21,5.59,.05,.05,22,8)
polygon([(-5.12,9.73,4.90),(-4.38,9.73,4.90),(-4.38,10.95,4.90),(-5.12,10.95,4.90)],7)
polygon([(-5.04,9.81,4.92),(-4.46,9.81,4.92),(-4.46,10.83,4.92),(-5.04,10.83,4.92)],18)
ellipse(-4.24,10.31,4.90,.22,.39,7)
ellipse(-4.24,10.31,4.92,.13,.27,15)
for x in [-5.03,-4.82,-4.61]:ellipse(x,10.91,4.95,.20,.16,7)
ellipse(-1.5,29.1,-1.70,.23,.16,15)
polygon([(-1.64,29.13,-1.68),(-1.5,28.99,-1.68),(-1.36,29.13,-1.68),(-1.5,29.06,-1.68)],7)
output = Path(__file__).resolve().parents[1] / 'assets_source/models/high_commercial/45_letters_v3.obj'
with output.open('w', encoding='utf-8') as f:
    f.write('# Japanese outlines from Windows Yu Gothic; generated game mesh.\ng detail\n')
    for x,y,z in vertices:
        f.write('v '+' '.join(f'{p:.7f}' for p in (x,y,5+(z-5)*.78))+'\n')
    for face,ink in zip(faces,materials):
        f.write(f'usemtl asset-slot-{ink}\nf '+' '.join(map(str, face))+'\n')
print('LETTERING', len(vertices), len(faces), output)
