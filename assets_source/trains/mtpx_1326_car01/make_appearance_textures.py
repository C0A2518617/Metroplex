"""Native-font LCD and Blender-rendered occupancy overlays (no exterior reflections)."""
from pathlib import Path
import json, random, math
import bpy
from PIL import Image, ImageDraw, ImageFont
import numpy as np

HERE=Path(__file__).resolve().parent
TEX=HERE/'textures'
FONT='C:/Windows/Fonts/YuGothM.ttc'

def lcd(service='快速', destination='東京', latin='Tōkyō', run='1326K', *,
        service_latin='Rapid', service_color=(0,83,84), texdir=TEX, layout_dir=HERE):
    # 1000 px/metre on BOTH axes: no resampling, stretch, condense or text transform.
    size=(2240,400)
    im=Image.new('RGB',size,(6,12,17));d=ImageDraw.Draw(im)
    d.rounded_rectangle((45,36,460,364),radius=7,fill=service_color)
    layout=[]
    for text,max_size,region,cy in [(service,160,(60,445),143),(service_latin,61,(60,445),300),
                                  (destination,184,(560,1580),147),(latin,64,(560,1580),310),
                                  (run,130,(1660,2195),216)]:
        fs=max_size
        while True:
            f=ImageFont.truetype(FONT,fs);bb=d.textbbox((0,0),text,font=f)
            if bb[2]-bb[0]<=region[1]-region[0] or fs<=12:break
            fs-=1
        # Font rasterisation at its original aspect. Only translation + point size.
        x=(region[0]+region[1]-(bb[2]-bb[0]))/2-bb[0]
        y=cy-(bb[3]-bb[1])/2-bb[1]
        d.text((x,y),text,font=f,fill=(222,244,239))
        layout.append({'text':text,'font_px':fs,'glyph_bbox_px':list(bb),'scale_x':1,'scale_y':1})
    im.save(texdir/'lcd_native_font.png')
    a=np.asarray(im).astype(np.float32)
    yy,xx=np.mgrid[:400,:2240]
    # Gentle dot aperture; normal linear filtering/mipmaps collapse it at distance.
    dots=np.where(((xx%4-1.5)**2+(yy%4-1.5)**2)<3.0,1.0,.36)
    Image.fromarray(np.clip(a*dots[:,:,None],0,255).astype(np.uint8)).save(texdir/'lcd_on.png')
    Image.new('RGB',size,(5,10,14)).save(texdir/'lcd_off.png')
    (layout_dir/'lcd_layout.json').write_text(json.dumps({'font':FONT,'pixel_size':size,
        'physical_size_m':[2.24,.4],'pixels_per_metre':[1000,1000],
        'text_resize_operation':False,'layout':layout},ensure_ascii=False,indent=2),encoding='utf-8')

def metal_maps():
    rng=np.random.default_rng(1326)
    # Tangent normal and roughness textures survive GLB export, unlike procedural noise.
    w,h=1024,512
    grain=rng.normal(0,1,(h,1))*.9+rng.normal(0,.13,(h,w))
    normal=np.zeros((h,w,3),dtype=np.uint8);normal[:,:,0]=128
    normal[:,:,1]=np.clip(128+grain*3.3,0,255);normal[:,:,2]=255
    Image.fromarray(normal).save(TEX/'steel_brushed_normal.png')
    rough=np.clip(78+grain*3,60,96).astype(np.uint8)
    Image.fromarray(rough).save(TEX/'steel_roughness.png')

def crowd_overlays():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s=bpy.context.scene;s.render.engine='CYCLES';s.cycles.samples=1
    s.render.threads_mode='FIXED';s.render.threads=10
    s.view_settings.view_transform='Standard';s.render.film_transparent=True
    s.render.image_settings.file_format='PNG';s.render.image_settings.color_mode='RGBA'
    s.render.resolution_x=4096;s.render.resolution_y=512;s.render.resolution_percentage=100
    cam=bpy.data.objects.new('Atlas camera',bpy.data.cameras.new('Atlas camera'))
    s.collection.objects.link(cam);s.camera=cam;cam.location=(0,-10,2.485)
    cam.rotation_euler=(math.pi/2,0,0);cam.data.type='ORTHO';cam.data.ortho_scale=8
    atlas=bpy.data.images.load(str(TEX/'passenger_sprites.png'))
    m=bpy.data.materials.new('Passenger sprite');m.use_nodes=True
    n=m.node_tree.nodes;n.clear();out=n.new('ShaderNodeOutputMaterial');mix=n.new('ShaderNodeMixShader')
    tr=n.new('ShaderNodeBsdfTransparent');em=n.new('ShaderNodeEmission');tex=n.new('ShaderNodeTexImage');tex.image=atlas
    links=m.node_tree.links;links.new(tex.outputs['Alpha'],mix.inputs[0]);links.new(tr.outputs[0],mix.inputs[1])
    links.new(tex.outputs['Color'],em.inputs[0]);links.new(em.outputs[0],mix.inputs[2]);links.new(mix.outputs[0],out.inputs[0])
    sprites=[]
    # Alpha bounds within each known grid cell: retain each generated figure's native aspect.
    src=Image.open(TEX/'passenger_sprites.png').convert('RGBA');W,H=src.size
    for i in range(12):
        c,r=i%4,i//4;cell=(c*W//4,r*H//3,(c+1)*W//4,(r+1)*H//3)
        a=src.crop(cell).getchannel('A');bb=a.point(lambda v:255 if v>96 else 0).getbbox()
        box=(cell[0]+bb[0],cell[1]+bb[1],cell[0]+bb[2],cell[1]+bb[3])
        sprites.append(box)
    objects=[]
    for variant in range(4):
        rng=random.Random(1300+variant)
        # Progressive occupancy: keep existing passengers stable when another is added.
        for seated in (True,False):
            positions=[-.70,-.23,.25,.72] if seated else [-.76,-.22,.35,.78,-.48,.10,.56]
            for j,x in enumerate(positions):
                index=(variant+j)%4 if seated else 4+(variant*3+j*5)%8
                bb=sprites[index];height=1.32 if seated else 1.72+rng.uniform(-.08,.07)
                width=height*(bb[2]-bb[0])/(bb[3]-bb[1])
                x=max(-.97+width/2,min(.97-width/2,x))
                cx=-3+variant*2+x;z0=1.12;depth=.18 if seated else -.03-j*.007
                v=[(cx-width/2,depth,z0),(cx+width/2,depth,z0),(cx+width/2,depth,z0+height),(cx-width/2,depth,z0+height)]
                data=bpy.data.meshes.new('Sprite');data.from_pydata(v,[],[(0,1,2,3)]);data.materials.append(m)
                uv=data.uv_layers.new();u0,u1=bb[0]/W,bb[2]/W;v0,v1=1-bb[3]/H,1-bb[1]/H
                for k,value in enumerate([(u0,v0),(u1,v0),(u1,v1),(u0,v1)]):uv.data[k].uv=value
                ob=bpy.data.objects.new('Passenger',data);s.collection.objects.link(ob)
                # At 25% seats are partly filled; 50% all seats plus some standing.
                threshold=(25 if j<2 else 50) if seated else 50+j*25
                objects.append((ob,threshold))
    # Geometry is clipped to each atlas tile by camera rendering with holdout strips
    # avoided via bounded passenger centres/widths. Crop padding is transparent.
    for state in range(0,201,25):
        for ob,threshold in objects:ob.hide_render=state<threshold
        s.render.filepath=str(TEX/f'crowd_{state:03}.png');bpy.ops.render.render(write_still=True)
        print('CROWD',state,flush=True)
    manifest={'states':list(range(0,201,25)),'capacity_reference':170,'tile_columns':4,
              'texture_size':[4096,512],'tile_size':[1024,512],
              'layout':'Four seeded window variants; shared empty interior; separate reflective glazing.',
              'off':'Interior illumination off, independent of occupancy; interior visibility is separate.'}
    (HERE/'appearance_manifest.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')

if __name__=='__main__':
    lcd();metal_maps();crowd_overlays()
