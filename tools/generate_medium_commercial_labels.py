"""Blender vector-outline lettering. Extract NotoSansCJK-Regular.ttc face0 to an OTF with fontTools first; pass that path after --. No raster texture is generated."""
import bpy, bmesh, sys
from pathlib import Path
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
f=bpy.data.fonts.load(sys.argv[sys.argv.index('--')+1])
# Original fictional tenant identities. Vector outlines only; no bitmap assets.
labels=[('2F さくら内科',-2.6,4.20,6.47,4.1,.43),('3F こもれび小児科',-2.6,7.30,6.47,4.1,.43),('4F ひかり歯科',-2.6,10.40,6.47,4.1,.43),('5F あおば健診',-2.6,13.50,6.47,4.1,.43)]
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
with (p/'clinic_tenant_letters_v2.obj').open('w') as out:
 out.write('# Noto Sans CJK Japanese outlines; SIL OFL1.1, see LETTERING.LICENSE. Original fictional text.\n')
 for v in verts:out.write('v '+' '.join(f'{x:.7f}' for x in v)+'\n')
 for f in faces:out.write('f '+' '.join(map(str,f))+'\n')
print('LETTERING',len(verts),len(faces))
