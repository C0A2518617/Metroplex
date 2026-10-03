"""Apply the reviewed final fitting to the saved second revision."""
import bpy,math,json
from math import sin,cos,sqrt,pi,exp
from mathutils import Vector
from pathlib import Path
folder=Path(__file__).resolve().parent
s=bpy.data.scenes['Reference Man | refined 180 cm'];bpy.context.window.scene=s
r=bpy.data.objects['MAN_180cm_REFINED']
text=(folder/'refine_character.py').read_text(encoding='utf-8')
exec(text[text.index('def G('):text.index('def normal_fix(')],globals())
coatprof=[(.54,.216,.187,.029,.64),(.64,.217,.176,.021,.60),(.81,.215,.156,.008,.51),(.94,.205,.136,0,.47),(.995,.185,.128,0,.47),(1.10,.158,.123,0,.47),(1.26,.166,.128,.002,.52),(1.37,.179,.123,.004,.59),(1.435,.180,.105,.006,.68),(1.462,.164,.088,.009,.73),(1.492,.121,.076,.008,.80),(1.525,.070,.068,.005,.85)]
if not r.get('fitting_final'):
    for ob in r.children:
        if ob.name.startswith('Coat inner facing behind lapel'):
            side=1 if sum(v.co.x for v in ob.data.vertices)>0 else -1
            for j in range(32):
                v=j/31;z=lerp(1.43,1.523,v);rx,ry,cy,alpha=profile(coatprof,z);edge=rx*sin(alpha)
                inner=lerp(edge*1.12,max(.044,edge*.74),sin(pi*v/2))
                for i in range(14):
                    x=lerp(inner,edge*1.18,i/13);ob.data.vertices[j*14+i].co=(side*x,cy-ry*sqrt(max(.03,1-(x/rx)**2))-.0035,z)
            ob.data.update()
        elif ob.name.startswith('Shirt collar | curved leaf'):
            for v in ob.data.vertices:v.co.y-=.005
        elif ob.name.startswith('Trousers | continuous'):
            for v in ob.data.vertices:
                p=v.co;p.y+=.014*G(p.z,.895,.08)*G(p.x,0,.11)*clamp(-p.y/.09)
            ob.data.update()
        elif ob.name.startswith('Trouser fly seam'):
            for bp in ob.data.splines[0].bezier_points:
                p=bp.co;p.y+=.014*G(p.z,.895,.08)*G(p.x,0,.11)*clamp(-p.y/.09)
    buttons=[o for o in r.children if o.name.startswith('Coat horn button')]
    holes=[o for o in r.children if o.name.startswith('Button recessed stitch hole')]
    for b in buttons:
        group=sorted([o for o in holes if o.location.x*b.location.x>0 and abs(o.location.z-b.location.z)<.003],key=lambda o:(o.location.x,o.location.z))
        for idx,o in enumerate(group):o.location=b.location+Vector((-.0022 if idx<2 else .0022,-.003,-.0022 if idx%2==0 else .0022))
    r['fitting_final']=True
bpy.context.view_layer.update()
s.render.resolution_x=1200;s.render.resolution_y=1400;s.render.resolution_percentage=100
s.render.filepath=str(folder/'reference_man_180cm.png')
for a in bpy.context.screen.areas:
    if a.type=='VIEW_3D':
        rv=a.spaces.active.region_3d;rv.view_location=(0,0,.92);rv.view_distance=3;rv.view_rotation=s.camera.rotation_euler.to_quaternion();rv.update();a.tag_redraw()
bpy.ops.wm.save_as_mainfile(filepath=str(folder/'reference_man_180cm.blend'))
print('Final fitting saved.')
# Start the installed MCP server using its registered operator, if present.
try:
    candidates=[x for x in dir(bpy.ops) if 'mcp' in x.lower()]
    for namespace in candidates:
        ops=getattr(bpy.ops,namespace)
        for opname in dir(ops):
            if 'start' in opname.lower() and 'server' in opname.lower():
                getattr(ops,opname)();print('MCP started:',namespace,opname)
except Exception as e:print('MCP startup:',e)
