"""Blender vector-outline lettering. Extract NotoSansCJK-Regular.ttc face0 to an OTF with fontTools first; pass that path after --. No raster texture is generated."""
import bpy, bmesh, sys
from pathlib import Path
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
f=bpy.data.fonts.load(sys.argv[sys.argv.index('--')+1])
# Original fictional tenant identities. Vector outlines only; no bitmap assets.
slot=int(sys.argv[sys.argv.index('--')+2])
labels={11: [('青葉文具', -1.9, 2.87, 4.82, 3.5, 0.38), ('2F 青葉ゼミ', -1.9, 4.22, 4.78, 3.3, 0.4), ('3F 個別指導', -1.9, 7.22, 4.78, 3.3, 0.4), ('4F 水城設計', -1.9, 10.5, 3.58, 3.3, 0.4), ('5F 事務所', -1.9, 13.5, 3.58, 3.3, 0.4)], 39: [('こはく時計店', -1.615, 2.77, 4.82, 2.9, 0.37), ('2F 洋裁さくら', -0.8, 3.6, 4.88, 3.1, 0.33), ('3F つばめ商事', -0.8, 6.300000000000001, 4.88, 3.1, 0.33), ('4F 貸事務所', -0.8, 9.0, 4.88, 3.1, 0.33), ('5F ひより画室', -0.8, 11.700000000000001, 4.88, 3.1, 0.33), ('こ\nは\nく', -3.47, 7, 5, 0.48, 3.8)], 73: [('宵町食堂', -2.315, 3.17, 4.82, 4.2, 0.4), ('2F 焼肉 七輪亭', 0.45, 3.98, 4.88, 5.5, 0.44), ('3F 居酒屋 宵の花', 0.45, 7.13, 4.88, 5.5, 0.44), ('4F 食事処 こみち', 0.45, 10.28, 4.88, 5.5, 0.44), ('5F カラオケ 月灯', 0.45, 13.43, 4.88, 5.5, 0.44), ('焼\n肉', -3.45, 5.0, 5.17, 0.8, 2.45), ('居\n酒\n屋', -3.45, 8.15, 5.17, 0.8, 2.45), ('食\n事', -3.45, 11.3, 5.17, 0.8, 2.45), ('歌', -3.45, 14.45, 5.17, 0.8, 2.45), ('カラオケ 月灯', 0, 17.7, 2.92, 5.1, 0.95)]}[slot]
verts=[];faces=[]
for text,x,y,z,w,h in labels:
 c=bpy.data.curves.new('Fictional tenant label','FONT');c.body=text;c.font=f;c.size=1;c.resolution_u=1;c.align_x='CENTER';c.align_y='CENTER';o=bpy.data.objects.new(text,c);bpy.context.collection.objects.link(o);bpy.context.view_layer.objects.active=o;o.select_set(True)
 bpy.ops.object.convert(target='MESH');m=o.data
 bm=bmesh.new();bm.from_mesh(m);bmesh.ops.triangulate(bm,faces=list(bm.faces));bm.to_mesh(m);bm.free()
 xmin=min(v.co.x for v in m.vertices);xmax=max(v.co.x for v in m.vertices);ymin=min(v.co.y for v in m.vertices);ymax=max(v.co.y for v in m.vertices);sc=min(w/(xmax-xmin),h/(ymax-ymin));off=len(verts)
 for v in m.vertices:verts.append((x-(v.co.x-(xmin+xmax)/2)*sc,y+(v.co.y-(ymin+ymax)/2)*sc,z))
 for p in m.polygons:
  a,b,c=p.vertices
  # Flip source X, reverse winding to retain +Z facade normal.
  va,vb,vc=(verts[off+j] for j in (a,c,b))
  area=abs((vb[0]-va[0])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[0]-va[0]))
  if area>1.e-7:faces.append((off+a+1,off+c+1,off+b+1))
 o.select_set(False)
p=Path(__file__).resolve().parents[1]/'assets_source/models/medium_commercial';p.mkdir(parents=True,exist_ok=True)
with (p/({11:'seminar',39:'showa',73:'dining'}[slot]+'_tenant_letters_v2.obj')).open('w') as out:
 out.write('# Noto Sans CJK Japanese outlines; SIL OFL1.1, see LETTERING.LICENSE. Original fictional text.\n')
 for v in verts:out.write('v '+' '.join(f'{x:.7f}' for x in v)+'\n')
 for f in faces:out.write('f '+' '.join(map(str,f))+'\n')
print('LETTERING',len(verts),len(faces))
