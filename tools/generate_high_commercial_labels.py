"""Blender vector-outline lettering. Extract NotoSansCJK-Regular.ttc face0 to an OTF with fontTools first; pass that path after --. No raster texture is generated."""
import bpy, bmesh, sys
from pathlib import Path
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
f=bpy.data.fonts.load(sys.argv[sys.argv.index('--')+1])
# Original fictional tenant identities. Vector outlines only; no bitmap assets.
slot=int(sys.argv[sys.argv.index('--')+2])
labels={33:[('市庭マーケット',0,4,8.64,25,.8,True),('市庭 食と暮らし',2,14.6,8.66,24,1.2,True),('テラスの食卓',-6,45,4.56,16,.8,False)],45:[('駅前小路',0,3.23,5.40,7,.44,True),('駅\n前\n小\n路',4.54,33,5.75,1.05,7,False,1),('駅\n前\n小\n路',4.26,33,5.75,1.05,7,False,3)]+[(str(i+2)+'F '+(['珈琲 凪','洋食 青庭','古書 灯','音楽教室','小料理 糸','そば 月','酒房 宵']+['バー 星屑']*4)[i],0,6.75+3.6*i,5.51,6.3,.50,False) for i in range(11)],69:[('中央百貨店',-5,4,8.64,21,.78,True),('中央百貨店',-7,22,8.64,15,2.1,True),('お食事の階',-7,32.3,8.66,16,.7,False)],74:[('光陽 飲食・娯楽館',0,4,8.64,20,.78,True),('ご案内',-10.6,1.5,11.76,1.5,.35,False),('カラオケ 星の音',-3,53.1,8.76,15,1.5,True)]+[(str(i+2)+'F '+(['そば 七里','和食 こより','洋食 青葉','食堂 まどい','酒場 灯','串焼 ゆら','小料理 月舟']+[ '星の音']*5)[i],8.7,6.9+4.2*i,8.76,4.2,.72,False) for i in range(12)],13:[('ホテル 蒼都',-5,4,8.64,13,.75,True),('HOTEL SOTO',4,67.95,6.51,16,.8,False)],46:[('みなもファッション館',0,4,8.64,24,.78,True),('春の装い',-12.5,16.2,8.78,4.8,.85,False)],76:[('星町百貨館',2,4,8.64,24,.8,True),('星町シネマ',-7.5,29.8,8.58,16,1.55,True),('月の駅',-12,10.1,8.78,4.4,.65,False),('風の庭',-3,10.1,8.78,4.4,.65,False),('明日の街',6,10.1,8.78,4.4,.65,False)],14:[('大央百貨店',0,4.05,8.64,21,0.85,True),('大央百貨店',0,26.7,8.81,12,1.15,False)],32:[('港都ガレリア',1.8,10.8,8.64,14,1.3,True),('レストラン街',0,58.6,5.54,12,0.9,False)],60:[('ひかりカメラ',-1.5,29.5,8.71,17,2.4,True),('電器・家電',-1.5,26,8.71,16,2.0,True),('カメラ・音楽',-1.5,18.2,8.71,16,1.3,False),('暮らしの家電',-1.5,15.7,8.71,16,1.3,False),('ひかりカメラ・電器',0,4,8.64,18,0.7,False)]}[slot]
verts=[];faces=[];groups=[]
for label in labels:
 text,x,y,z,w,h,compact=label[:7];quarter=label[7] if len(label)>7 else 0
 c=bpy.data.curves.new('Fictional tenant label','FONT');c.body=text;c.font=f;c.size=1;c.resolution_u=1;c.align_x='CENTER';c.align_y='CENTER';o=bpy.data.objects.new(text,c);bpy.context.collection.objects.link(o);bpy.context.view_layer.objects.active=o;o.select_set(True)
 bpy.ops.object.convert(target='MESH');m=o.data
 bm=bmesh.new();bm.from_mesh(m);bmesh.ops.triangulate(bm,faces=list(bm.faces));bm.to_mesh(m);bm.free()
 xmin=min(v.co.x for v in m.vertices);xmax=max(v.co.x for v in m.vertices);ymin=min(v.co.y for v in m.vertices);ymax=max(v.co.y for v in m.vertices);sc=min(w/(xmax-xmin),h/(ymax-ymin));off=len(verts)
 for v in m.vertices:
  dx=-(v.co.x-(xmin+xmax)/2)*sc;dy=(v.co.y-(ymin+ymax)/2)*sc
  verts.append((x,y+dy,z-dx) if quarter==1 else (x,y+dy,z+dx) if quarter==3 else (x+dx,y+dy,z))
 for p in m.polygons:
  a,b,c=p.vertices
  # Flip source X, reverse winding to retain +Z facade normal.
  va,vb,vc=(verts[off+j] for j in (a,c,b))
  axis=2 if quarter in (1,3) else 0
  area=abs((vb[axis]-va[axis])*(vc[1]-va[1])-(vb[1]-va[1])*(vc[axis]-va[axis]))
  if area>1.e-7:faces.append((off+a+1,off+c+1,off+b+1));groups.append(compact)
 o.select_set(False)
p=Path(__file__).resolve().parents[1]/'assets_source/models/high_commercial';p.mkdir(parents=True,exist_ok=True)
with (p/(str(slot)+'_letters_v2.obj')).open('w') as out:
 out.write('# Noto Sans CJK Japanese outlines; SIL OFL1.1, see LETTERING.LICENSE. Original fictional text.\n')
 for v in verts:out.write('v '+' '.join(f'{x:.7f}' for x in v)+'\n')
 for f,g in zip(faces,groups):out.write(('g compact\n' if g else 'g detail\n')+'f '+' '.join(map(str,f))+'\n')
print('LETTERING',len(verts),len(faces))
