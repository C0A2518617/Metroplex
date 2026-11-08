"""Reference side destination: blue two-line service, Takao, native font proportions."""
import json
import bpy
import numpy as np
from PIL import Image, ImageDraw, ImageFont

SIZE=(1400,400)
PHYSICAL_SIZE=(.875,.250)
CENTER_Z=3.235
MATERIAL_NAME='Side destination | Chuo Special Rapid Takao'

def create_side_sign(ctx):
    texdir=ctx['TEX']
    im=Image.new('RGBA',SIZE,(0,0,0,0));d=ImageDraw.Draw(im)
    # Outer face 3.5:1; active face 1302:340, about 3.83:1 as in the reference.
    d.rounded_rectangle((0,0,1399,399),radius=55,fill=(9,13,15,255))
    d.rounded_rectangle((9,9,1390,390),radius=47,outline=(31,38,40,255),width=5)
    d.rectangle((48,30,1349,369),fill=(4,7,9,255))
    d.rectangle((48,30,547,369),fill=(7,64,205,255))
    layout=[]
    for text,fontfile,fs,cx,cy in [('中央','YuGothM.ttc',172,298,119),('特快','YuGothM.ttc',172,298,284),
                                ('高','YuGothM.ttc',245,720,166),('尾','YuGothM.ttc',245,1190,166),
                                ('Takao','segoeui.ttf',105,955,321)]:
        font=ImageFont.truetype('C:/Windows/Fonts/'+fontfile,fs)
        bb=d.textbbox((0,0),text,font=font)
        # Native font rasterisation: same scale on X and Y, no resizing of text.
        x=cx-(bb[2]-bb[0])/2-bb[0];y=cy-(bb[3]-bb[1])/2-bb[1]
        d.text((x,y),text,font=font,fill=(224,238,255,255))
        layout.append({'text':text,'font':fontfile,'font_px':fs,'scale_x':1,'scale_y':1,
                       'glyph_bbox_px':list(bb),'center_px':[cx,cy]})
    im.save(texdir/'side_takao_native.png')
    a=np.array(im);yy,xx=np.mgrid[:SIZE[1],:SIZE[0]]
    active=(xx>=48)&(xx<1350)&(yy>=30)&(yy<370)
    dots=((xx%8-3.5)**2+(yy%8-3.5)**2)<12.5
    aperture=np.where(active,np.where(dots,1,.23),1)
    a[:,:,:3]=np.clip(a[:,:,:3].astype(float)*aperture[:,:,None],0,255).astype('uint8')
    Image.fromarray(a).save(texdir/'side_takao_on.png')
    # Emission only belongs to the active LED field, never the rubber surround.
    emission=a.copy();emission[~active,:3]=0;emission[:,:,3]=255
    Image.fromarray(emission).save(texdir/'side_takao_emission.png')
    off=im.copy();ImageDraw.Draw(off).rectangle((48,30,1349,369),fill=(4,7,9,255))
    off.save(texdir/'side_takao_off.png')
    (ctx['HERE']/'side_sign_layout.json').write_text(json.dumps({
        'reference':'User side destination photo, 2026-11-08',
        'text':['中央','特快','高','尾','Takao'],'pixel_size':SIZE,'physical_size_m':PHYSICAL_SIZE,
        'outer_aspect_ratio':3.5,'active_aspect_ratio':1302/340,
        'pixels_per_metre':[SIZE[i]/PHYSICAL_SIZE[i] for i in range(2)],
        'text_resize_operation':False,'layout':layout},ensure_ascii=False,indent=2),encoding='utf-8')
    mat=ctx['material'](MATERIAL_NAME,(1,1,1),0,.24)
    nt=mat.node_tree;p=nt.nodes['Principled BSDF']
    tex=nt.nodes.new('ShaderNodeTexImage');tex.name='Side destination texture'
    tex.image=bpy.data.images.load(str(texdir/'side_takao_on.png'),check_existing=True);tex.image.pack()
    tex.interpolation='Linear';tex.extension='EXTEND'
    # Rounded corners are actual shell topology, not a floating alpha decal.
    nt.links.new(tex.outputs['Color'],p.inputs['Base Color'])
    glow=nt.nodes.new('ShaderNodeTexImage');glow.name='Side destination emission'
    glow.image=bpy.data.images.load(str(texdir/'side_takao_emission.png'),check_existing=True);glow.image.pack()
    glow.interpolation='Linear';glow.extension='EXTEND'
    nt.links.new(glow.outputs['Color'],p.inputs['Emission Color']);p.inputs['Emission Strength'].default_value=.9
    image=bpy.data.images.load(str(texdir/'side_takao_off.png'),check_existing=True);image.pack();image.use_fake_user=True
    return mat
