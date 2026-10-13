"""Generate independent vector sign meshes for the fixed Gemini references (14/60/69).
Run Blender in background with this script. No raster or archived OBJ is modified.
"""
from pathlib import Path
import math
import bpy
import bmesh

font=bpy.data.fonts.load('C:/Windows/Fonts/YuGothB.ttc')
ROOT=Path(__file__).resolve().parents[1]

def generate(slot,labels):
    vertices=[];faces=[];materials=[];groups=[]
    def polygon(points,ink,compact=False):
        first=len(vertices)+1;vertices.extend(points)
        for i in range(1,len(points)-1):faces.append((first,first+i,first+i+1));materials.append(ink);groups.append(compact)
    def rectangle(x,y,z,w,h,ink):polygon([(x-w/2,y-h/2,z),(x+w/2,y-h/2,z),(x+w/2,y+h/2,z),(x-w/2,y+h/2,z)],ink)
    def ellipse(x,y,z,rx,ry,ink,n=16):polygon([(x+rx*math.cos(i*2*math.pi/n),y+ry*math.sin(i*2*math.pi/n),z) for i in range(n)],ink)
    def camera(x,y,z,w):
        rectangle(x,y,z,w,w*.63,19);rectangle(x+w*.18,y+w*.34,z,w*.26,w*.13,19)
        ellipse(x,y,z+.014,w*.25,w*.25,9);ellipse(x,y,z+.027,w*.19,w*.19,19);ellipse(x,y,z+.04,w*.11,w*.11,21)
        rectangle(x-w*.31,y+w*.18,z+.03,w*.15,w*.07,20)
    for label in labels:
        text,x,y,z,w,h,ink,compact,*quarter=label;q=quarter[0] if quarter else 0
        curve=bpy.data.curves.new('Independent Japanese reference lettering','FONT');curve.body=text;curve.font=font;curve.size=1;curve.resolution_u=1;curve.align_x=curve.align_y='CENTER'
        ob=bpy.data.objects.new(text,curve);bpy.context.collection.objects.link(ob);bpy.context.view_layer.objects.active=ob;ob.select_set(True);bpy.ops.object.convert(target='MESH');mesh=ob.data
        bm=bmesh.new();bm.from_mesh(mesh);bmesh.ops.triangulate(bm,faces=list(bm.faces));bm.to_mesh(mesh);bm.free()
        xs=[v.co.x for v in mesh.vertices];ys=[v.co.y for v in mesh.vertices];scale=min(w/(max(xs)-min(xs)),h/(max(ys)-min(ys)));off=len(vertices)
        for v in mesh.vertices:
            dx=-(v.co.x-(max(xs)+min(xs))/2)*scale;dy=(v.co.y-(max(ys)+min(ys))/2)*scale
            vertices.append((x,y+dy,z+dx) if q==3 else (x+dx,y+dy,z))
        for p in mesh.polygons:
            a,b,c=p.vertices;va,vb,vc=[vertices[off+i] for i in (a,c,b)];axis=2 if q==3 else 0
            area=abs((vb[axis]-va[axis])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[axis]-va[axis]))
            if area>1.e-7:faces.append((off+a+1,off+c+1,off+b+1));materials.append(ink);groups.append(compact)
        ob.select_set(False)
    if slot==14:
        for x,y,z,r in [(9.1,4.05,8.70,.33),(5.0,26.7,8.84,.45)]:
            ellipse(x,y,z,r,r,16);ellipse(x,y,z+.01,r*.82,r*.82,15)
            for angle in range(0,360,60):
                a=math.radians(angle);rectangle(x+math.cos(a)*r*.51,y+math.sin(a)*r*.51,z+.02,.07,.17,16)
    if slot==60:
        camera(6,26.65,8.84,2.8);camera(5.2,16.3,8.84,2.45)
        rectangle(-5.2,16.15,8.83,3.5,2.0,19);rectangle(-5.2,16.15,8.85,3.2,1.7,21);rectangle(-5.2,15.03,8.83,1.0,.25,19)
        rectangle(-8.0,16.4,8.83,1.1,2.5,9);rectangle(-8.0,16.4,8.85,.83,2.15,21)
        for x in [-10.8,10.8]:
            rectangle(x,1.3,11.46,.77,1.9,17)
    if slot in (32,13):
        samples=[(-2.25,26.5,5.18),(2.25,37.0,5.18),(-2.25,54.5,5.18)] if slot==32 else [(-5.16,25.6,6.21),(5.83,43.6,6.21),(-5.16,58.0,6.21)]
        for x,y,z in samples:polygon([(x-.33,y+.25,z),(x+.33,y+.25,z),(x,y-.30,z)],17)
    if slot==69:
        # A curved cantilever cloth awning belongs to this old department store only.
        for step in range(8):
            a=step*math.pi/16;b=(step+1)*math.pi/16
            ya,za=3.0+1.3*math.sin(a),8.4+1.9*math.cos(a);yb,zb=3.0+1.3*math.sin(b),8.4+1.9*math.cos(b)
            polygon([(-19,ya,za),(5,ya,za),(5,yb,zb),(-19,yb,zb)],1)
            for x in [-18.9,-14.9,-10.9,-6.9,-2.9,1.1,4.9]:polygon([(x-.025,ya+.01,za+.01),(x+.025,ya+.01,za+.01),(x+.025,yb+.01,zb+.01),(x-.025,yb+.01,zb+.01)],4)
        for x in [-19,5]:
            cap=[(x,3,8.4)]+[(x,3+1.3*math.sin(i*math.pi/16),8.4+1.9*math.cos(i*math.pi/16)) for i in range(9)]
            polygon(cap if x<0 else list(reversed(cap)),1)
        # Thin diamond wire has an actual open silhouette; the existing posts supply support.
        for side,start,width,constant in [(False,-18.75,23.5,7.95),(True,-13.75,21.5,-18.95)]:
            for slope in [-1,1]:
                for i in range(-2,int(width/.4)+3):
                    u=start+i*.4;v=u+slope*.8
                    if min(u,v)<start or max(u,v)>start+width:continue
                    if side:polygon([(constant,34.4,u-.012),(constant,34.4,u+.012),(constant,35.2,v+.012),(constant,35.2,v-.012)],4)
                    else:polygon([(u-.012,34.4,constant),(u+.012,34.4,constant),(v+.012,35.2,constant),(v-.012,35.2,constant)],4)
    if slot==76:
        # Film artwork is a dedicated photographic texture in the building document.
        for row in range(4):rectangle(-7.5,24.8+row*.52,8.55,11.5,.025,19)
        for col in range(8):rectangle(-13.0+col*1.55,25.7,8.55,.025,2.15,19)
    out=ROOT/'assets_source/models/high_commercial'/f'{slot}_letters_flash_v3.obj'
    with out.open('w',encoding='utf-8') as stream:
        stream.write('# Original Japanese retail vector lettering; Windows Yu Gothic bold outlines. New reference successor only.\n')
        for point in vertices:stream.write('v '+' '.join(f'{v:.7f}' for v in point)+'\n')
        previous=None
        for face,ink,compact in zip(faces,materials,groups):
            tag=(ink,compact)
            if tag!=previous:stream.write(('g compact\n' if compact else 'g detail\n')+f'usemtl asset-slot-{ink}\n');previous=tag
            stream.write('f '+' '.join(map(str,face))+'\n')
    print(f'REFERENCE_LABELS {slot} {len(vertices)} vertices {len(faces)} triangles {out}')

generate(14,[('大央百貨店',0,4.05,8.70,17.8,.85,20,True),('大央百貨店',0,26.7,8.84,9.0,1.15,20,True),
             ('営業時間',-10,3.1,8.68,1.4,.22,19,False),('大\n央\n百\n貨\n店',-17.92,1.7,9.74,.37,2.25,20,False),('大\n央\n百\n貨\n店',16.8,1.7,9.74,.37,2.25,20,False)])
generate(60,[('ひかりカメラ',-1.5,29.6,8.80,17.5,2.35,20,True),('カメラ・免税',-1.8,26.9,8.81,11.6,.78,17,False),('TAX FREE  電器・家電',-1.8,25.9,8.81,11.8,.72,19,False),
             ('デジタルカメラ・オーディオ・生活家電',-1.5,18.65,8.81,18.3,.81,20,True),('新品から\n中古まで',2.8,16.3,8.84,2.1,1.78,19,False),
             ('セール',-1.5,6.4,8.72,6.0,1.55,17,True),('超特価!\n新製品販売中!',6.0,6.4,8.71,5.6,1.30,20,False),('営業時間\n12:00 - 20:00',-9.0,6.4,8.71,4.0,.91,20,False),
             ('ひかりカメラ・電器',0,4,8.66,18,.70,20,True),('セ\nー\nル',-10.8,1.3,11.49,.66,1.68,20,False),('セ\nー\nル',10.8,1.3,11.49,.66,1.68,20,False),
             ('セ\nー\nル',-.52,2.2,11.73,.65,2.2,20,False),('免\n税',7.48,2.2,11.73,.65,1.8,20,False)])
generate(69,[('中央百貨店',-7,3.45,10.41,17,.8,20,True),('中',-7,28,8.85,1.95,1.95,16,True),
             ('中\n央\n百\n貨\n店',-16.3,21.9,8.83,1.9,12.5,20,False),('お食事の階',-7,35.8,7.97,16,1.70,17,False),
             ('大\n感\n謝\n祭\n・\n新\n春\n市',-19.72,22,-10.5,1.75,15.6,17,False,3),
             ('お\nす\nす\nめ',-12,1.1,10.92,.51,1.3,17,False),('営\n業\n中',-3,1.1,10.92,.51,1.3,17,False),
             ('中',-19.78,28,-.4,1.9,1.9,16,False,3),('中央',-19.08,3.45,9.2,1.5,.4,20,False,3)])
generate(32,[('港都ガレリア',1.8,10.8,8.65,14,1.3,20,True),('レストラン街',0,58.6,5.55,12,.95,20,True),
             ('港都ガレリア',-12.25,10.8,-2,12,1.1,20,True,3),('レ\nス\nト\nラ\nン',9.35,36.7,5.80,.65,3.9,20,False),
             ('和\n食',9.35,29.7,5.80,.65,3.9,20,False),('珈\n琲',9.35,22.7,5.80,.65,3.9,20,False),
             ('お食事のご案内',-9.60,27.5,-7,1.5,4.5,20,False,3),('ご案内',-10.5,1.95,11.38,.95,.3,19,False),
             ('ガ\nレ\nリ\nア',-11.8,7.8,8.88,.65,5.8,19,False),('店舗のご案内',-6.8,8.5,8.54,2.9,.30,20,False),('2F-10F',-6.8,7.5,8.54,2.7,.55,20,False)])
generate(13,[('コマースプラザホテル',4,66.2,6.51,19,1.12,20,True),('COMMERCE PLAZA HOTEL',4,65.0,6.51,16,.40,20,False),
             ('コマースプラザホテル',-5,4.05,8.65,13,.7,20,False),('コマースプラザホテル',8,3.96,15.08,16,.65,20,False),
             ('フロント',-5,2.7,10.78,2.8,.35,20,False),('館内のご案内',-11.5,2.13,10.28,.93,.22,19,False),
             ('CP',17,10.7,8.60,1.5,.8,20,False),('HOTEL',17,9.75,8.60,1.8,.30,20,False),('受\n付',-18.6,9.2,8.65,.55,2.5,20,False)])
tenants74=['そば・うどん','焼鳥','居酒屋','カフェ','創作料理','個室ダイニング','和食','焼肉','ダーツバー','中華料理','居酒屋','カラオケ 星の音']
inks74=[19,20,19,19,19,19,19,20,20,18,19,20]
generate(74,[('カラオケ',5.0,57.2,9.02,9.0,1.95,17,True),('星の音',-5.0,57.2,9.02,8.5,1.95,20,True),
             ('光陽飲食・娯楽ビル',0,4,8.65,20,.78,19,True),('ご案内',-10.6,1.5,11.77,1.5,.35,20,False),('受 付',-5,2.6,10.77,3.0,.3,20,False)]
            +[(tenant,6.0,6.9+4.2*i,8.80,8.5,1.65,inks74[i],False) for i,tenant in enumerate(tenants74)]
            +[(f'{i+2}F',11.0,6.9+4.2*i,8.80,.75,.75,inks74[i],False) for i in range(12)]
            +[('\n'.join(text),12.65,6.9+4.2*i,8.83,.75,3.2,ink,False) for i,text,ink in [(2,'酒',19),(6,'和',19),(11,'歌',20)]])
generate(76,[('星町百貨店',2,4,8.65,24,.8,20,True),('星町シネマ',-7.5,29.8,8.60,16,1.55,20,True),
             ('月の駅',-12,10.1,8.86,4.4,.65,20,False),('風の庭',-3,10.1,8.86,4.4,.65,20,False),('明日の街',6,10.1,8.86,4.4,.65,20,False),
             ('星町シネマ',-18.36,32.3,-2.5,15,1.55,22,False,3),('上映案内',-18.36,28.3,-2.5,13,1.35,20,False,3),
             ('S\nA\nL\nE',-14.1,2.1,11.73,.52,2.1,20,False)])
