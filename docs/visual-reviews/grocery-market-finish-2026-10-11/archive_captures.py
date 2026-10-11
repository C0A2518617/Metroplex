from pathlib import Path
import sys,json,hashlib,shutil
from PIL import Image,ImageDraw,ImageFont
sys.path.insert(0,'scripts')
import review_grocery_wear as wear
root=Path('.');base=root/'out/visual-reviews/grocery-market-finish';dest=root/'docs/visual-reviews/grocery-market-finish-2026-10-11'
expected=wear.identity()
for file in ('scripts/review_grocery_merchandising.py','scripts/grocery_material_contract.py','engine/assets/grocery_merchandising.h','scripts/review_grocery_market_finish.py','engine/assets/grocery_market_finish.h','engine/assets/grocery_market_lettering.h','engine/assets/grocery_market_lettering_data.h','engine/assets/generate_grocery_market_lettering.py','engine/assets/grocery_market_lettering.LICENSE'):expected[file]=wear.sha(root/file)
main=[('whole-lot','Whole lot / chosen manual angle / 1280 x 720'),('maximum-zoom','Literal maximum zoom / 1280 x 720'),('day-entry','Day entry / 12:00 / 1000 x 1000'),('night-open','Night open / 19:30 / 1000 x 1000'),('closed','Closed / 01:00 / 1000 x 1000')]
supplement=[('closing','Closing / Near / 20:15'),('compact-day','Open / actual Compact / 12:00'),('far-day','Open / actual Far / 12:00'),('far-closed','Closed / actual Far / 01:00')]
manifest={'result':'PASS','scope':'Actual revision6 production meshes; Cycles CPU material/light approximation, not DX12. Full uncropped frames.','sources_after':expected,'frames':[],'comparisons':[]};records={}
for label,title in main+supplement:
 folder=base/('final-'+label);r=json.loads((folder/'render-evidence.json').read_text())[0];records[label]=r
 assert r['source_sha256']==expected,(label,'sources')
 assert r['samples']==32 and r['revision']==6 and r['uncropped']
 assert wear.sha(folder/r['mesh'])==r['mesh_sha256']
 assert wear.sha(base/r['mesh'])==r['mesh_sha256']
 assert r['sampler_identity']['header_sha256']==expected['shaders/retail_surface_wear.h']
 assert len(r['wear_masks'])==3
 for m in r['wear_masks']:assert m['jacobian_nine_point_finite_difference_max_relative_error']<1e-5
 layer='compact' if label=='compact-day' else 'far' if label.startswith('far-') else 'near'
 assert r['mesh']==f'grocery-8-{layer}.mesh'
 state=0 if 'closed' in label else 2 if label=='closing' else 1
 assert r['operational_state']==state
 if state!=1:assert r['visible_role_triangles']['1']==0
 if state==0:assert r['visible_role_triangles']['2']==0
 png=folder/r['render_file'];jpg=dest/f'after-{label}.jpg'
 with Image.open(png) as im:im.convert('RGB').save(jpg,quality=94,subsampling=0)
 shutil.copy2(folder/'render-evidence.json',dest/f'after-{label}-evidence.json')
 manifest['frames'].append({'label':label,'png_sha256':wear.sha(png),'jpeg_sha256':wear.sha(jpg),'mesh':r['mesh'],'mesh_sha256':r['mesh_sha256'],'revision':6,'state':state,'samples':32,'static_role0_triangles':r['visible_role_triangles']['0']})
for label,title in main:
 oldfolder=base/'before'/label;b=json.loads((oldfolder/'render-evidence.json').read_text())[0];a=records[label]
 assert b['revision']==5 and b['samples']==32
 assert set(b['texture_identity'])-set(a['texture_identity'])==set(map(str,range(110,116))),(label,'only six replaced price textures removed')
 assert not set(a['texture_identity'])-set(b['texture_identity'])
 for key,value in a['texture_identity'].items():assert b['texture_identity'][key]==value,(label,key,'retained texture identity')
 assert wear.sha(oldfolder/b['mesh'])==b['mesh_sha256']
 for file,h in b['source_sha256'].items():assert wear.sha(base/'before/source-snapshot'/file)==h
 for key in ('camera_position','camera_target','resolution','projection','hour'):assert b[key]==a[key],(label,key)
 if 'camera_contract' in b:assert b['camera_contract']==a['camera_contract']
 manifest['comparisons'].append({'label':label,'before_png_sha256':wear.sha(oldfolder/b['render_file']),'camera_equal':True,'retained_texture_identity_equal':True,'removed_texture_ids':[110,111,112,113,114,115],'replacement':'production glyph quads','before_source_snapshot_verified':True})
assert records['day-entry']['visible_role_triangles']['0']==records['closed']['visible_role_triangles']['0']==records['closing']['visible_role_triangles']['0']
manifest['static_geometry_check']='Near role0 triangles identical Open/Closing/Closed; shutter hides rear shelves in Closed images, retained static geometry is data evidence.'
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',30);small=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',24)
sheet=Image.new('RGB',(2560,4850),'#e5e9e7');draw=ImageDraw.Draw(sheet)
draw.text((24,10),'ID8 grocery / market finish / production meshes / Cycles CPU (not DX12)',fill='#182322',font=font)
draw.text((24,58),'BEFORE / revision 5',fill='#182322',font=font);draw.text((1304,58),'AFTER / revision 6',fill='#182322',font=font)
y=110
for label,title in main:
 draw.text((24,y+7),title+' / same camera, lighting and 32 samples',fill='#182322',font=small);y+=50
 for col,kind in enumerate(('before','after')):
  folder=base/'before'/label if col==0 else base/('final-'+label)
  r=json.loads((folder/'render-evidence.json').read_text())[0]
  with Image.open(folder/r['render_file']) as im:sheet.paste(im.convert('RGB'),(col*1280+(1280-im.width)//2,y))
 y+=(720 if label in ('whole-lot','maximum-zoom') else 1000)+10
sheet.save(dest/'grocery-market-finish-comparison.jpg',quality=94,subsampling=0)
contact=Image.new('RGB',(2000,2120),'#e5e9e7');d=ImageDraw.Draw(contact)
for i,(label,title) in enumerate(supplement):
 x=(i%2)*1000;y=(i//2)*1060
 d.text((x+15,y+12),title+' / CPU',fill='#182322',font=small)
 r=records[label]
 with Image.open(base/('final-'+label)/r['render_file']) as im:contact.paste(im.convert('RGB'),(x,y+50))
contact.save(dest/'grocery-market-finish-lod-state-contact.jpg',quality=94,subsampling=0)
manifest['comparison_sha256']=wear.sha(dest/'grocery-market-finish-comparison.jpg')
manifest['lod_state_contact_sha256']=wear.sha(dest/'grocery-market-finish-lod-state-contact.jpg')
(dest/'archive-manifest.json').write_text(json.dumps(manifest,indent=2))
print('PASS nine final32 frames, five strict before/after pairs, actual Compact/Far, static role0 retained')
