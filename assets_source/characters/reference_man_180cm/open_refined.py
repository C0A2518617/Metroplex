import bpy,addon_utils
from pathlib import Path
folder=Path(__file__).resolve().parent
s=bpy.data.scenes['Reference Man | refined 180 cm'];bpy.context.window.scene=s
r=bpy.data.objects['MAN_180cm_REFINED']
for ob in r.children:
    if ob.name.startswith(('Head and neck |','Trousers | continuous','Left hand |','Right hand |')):
        for md in ob.modifiers:
            if md.type=='SUBSURF':md.levels=0;md.render_levels=0
    if ob.type=='CURVE' and ob.data.bevel_depth<.0004:ob.data.bevel_resolution=0
if not hasattr(bpy.types,'BLENDERMCP_OT_StartServer'):
    addon_utils.enable('blender_mcp',default_set=False,persistent=True)
bpy.ops.blendermcp.start_server()
bpy.ops.wm.save_as_mainfile(filepath=str(folder/'reference_man_180cm.blend'))
(folder/'recovery_status.txt').write_text('Opened refined scene, reduced redundant subdivision, started MCP, and saved.\n',encoding='utf-8')
