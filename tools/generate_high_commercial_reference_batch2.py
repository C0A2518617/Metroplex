"""Reuse published vector labels, adding reference-specific Japanese graphics."""
import bpy,bmesh,math,sys
from pathlib import Path
root=Path(__file__).resolve().parents[1]
font=bpy.data.fonts.load(sys.argv[sys.argv.index('--')+1])
# Minamo's exact alpha-atlas signs use generate_minamo_reference_signs.py.
for slot in (33,):
    vertices=[];faces=[];materials=[];groups=[]
    group='detail'
    for line in (root/f'assets_source/models/high_commercial/{slot}_letters_v2.obj').read_text().splitlines():
        bits=line.split()
        if not bits:continue
        if bits[0]=='v':vertices.append(tuple(map(float,bits[1:4])))
        if bits[0]=='g':group=bits[1]
        if bits[0]=='f':
            indices=tuple(int(x.split('/')[0]) for x in bits[1:])
            if slot==46 and all(15.3<vertices[i-1][1]<17.1 for i in indices):continue
            if slot==46 and all(3.25<vertices[i-1][1]<4.75 for i in indices):continue
            faces.append(indices);materials.append(7);groups.append(group)
    def polygon(points,ink,group='detail'):
        start=len(vertices)+1;vertices.extend(points)
        for i in range(1,len(points)-1):faces.append((start,start+i,start+i+1));materials.append(ink);groups.append(group)
    def ellipse(x,y,z,rx,ry,ink,side=False):
        points=[(x+rx*math.cos(i*math.tau/16),y+ry*math.sin(i*math.tau/16),z) for i in range(16)]
        if side:points=[(-17.17,p[1],x+p[0]-x) for p in points]
        polygon(points,ink)
    def label(text,x,y,z,width,height,ink=20,side=False,group='detail'):
        c=bpy.data.curves.new('Reference reused Japanese letters','FONT');c.body=text;c.font=font;c.resolution_u=1;c.align_x=c.align_y='CENTER'
        ob=bpy.data.objects.new(text,c);bpy.context.collection.objects.link(ob);bpy.context.view_layer.objects.active=ob;ob.select_set(True)
        bpy.ops.object.convert(target='MESH');mesh=ob.data;bm=bmesh.new();bm.from_mesh(mesh);bmesh.ops.triangulate(bm,faces=list(bm.faces));bm.to_mesh(mesh);bm.free()
        xs=[v.co.x for v in mesh.vertices];ys=[v.co.y for v in mesh.vertices];scale=min(width/(max(xs)-min(xs)),height/(max(ys)-min(ys)));off=len(vertices)
        for v in mesh.vertices:
            dx=-(v.co.x-(min(xs)+max(xs))/2)*scale;dy=(v.co.y-(min(ys)+max(ys))/2)*scale
            vertices.append((x,y+dy,z+dx) if side else (x+dx,y+dy,z))
        for p in mesh.polygons:
            a,b,c=p.vertices;va,vb,vc=(vertices[off+k] for k in (a,c,b));axis=2 if side else 0
            area=abs((vb[axis]-va[axis])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[axis]-va[axis]))
            if area>1.e-7:faces.append((off+a+1,off+c+1,off+b+1));materials.append(ink);groups.append(group)
        ob.select_set(False)
    if slot==46:
        label('MINAMO FASHION MALL',5.8,4.05,8.64,14.5,.46)
        label('みなもファッション館',-8.,4.05,8.64,10.8,.52)
        label('レディース',-10.5,28.4,8.33,3.8,.55)
        label('メンズ',-6.1,28.4,8.33,3.6,.55)
        label('雑貨',-6.1,24.,8.33,2.6,.70)
        label('新生活\nフェア',-2.,18.6,8.16,2.3,6.7,15)
        label('SPRING\nFASHION',2.,18.6,8.16,2.2,5.7)
        # Photographed campaigns and sales pockets are dedicated model textures;
        # retain only real three-dimensional lettering and hanging banners here.
    else:
        label('産直マーケット',7.,3.5,15.08,17.,.65,20,False,'compact')
        for x in (-8.,2.,8.):label('お食事',x,2.5,8.30,2.2,.4,20)
        label('新鮮野菜',14.,1.2,9.65,.58,1.3,20)
    output=root/f'assets_source/models/high_commercial/{slot}_letters_flash_v3.obj'
    with output.open('w',encoding='utf-8') as out:
        out.write('# Existing OFL labels reused; additions use Windows Yu Gothic outlines.\n')
        for v in vertices:out.write('v '+' '.join(f'{x:.7f}' for x in v)+'\n')
        for face,ink,group in zip(faces,materials,groups):out.write(f'g {group}\nusemtl asset-slot-{ink}\nf '+' '.join(map(str,face))+'\n')
    print(slot,len(vertices),len(faces),output)
