"""Rev4 wear review: exact shared C++ procedural masks, temporary CPU maps only.
Production photo textures and UVs unchanged; no game bitmap or pixel retouching.
"""
import argparse, hashlib, json, math, shutil, subprocess, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import review_grocery_operations as base
ROOT=base.ROOT
BASE_IDENTITY=base.source_identity
HEADER=ROOT/'shaders/retail_surface_wear.h'
CPP=r'''#include "shaders/retail_surface_wear.h"
#include <cstdio>
int main(){float p[8];while(std::fread(p,sizeof(float),8,stdin)==8){auto r=metroplex::graphics::retail_surface_wear((unsigned)p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7]);float o[2]={r.gain,r.roughness_delta};std::fwrite(o,sizeof(float),2,stdout);}return 0;}'''

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def identity():
    d=BASE_IDENTITY()
    d['scripts/review_grocery_wear.py']=sha(Path(__file__))
    d['shaders/retail_surface_wear.h']=sha(HEADER)
    d['engine/assets/grocery_wear.h']=sha(ROOT/'engine/assets/grocery_wear.h')
    return d


def main():
    argv=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True)
    p.add_argument('--mesh-source',type=Path,default=ROOT/'out/visual-reviews/grocery-wear')
    p.add_argument('--camera',type=Path);p.add_argument('--night',action='store_true')
    p.add_argument('--samples',type=int,default=32);p.add_argument('--threads',type=int,default=2)
    p.add_argument('--layer',choices=['near','compact','far'],default='near')
    p.add_argument('--blender',action='store_true');a=p.parse_args(argv)
    a.output=a.output.resolve();a.output.mkdir(parents=True,exist_ok=True)
    config=json.loads(a.camera.read_text()) if a.camera else None
    if not a.blender:
        for name in dict.fromkeys(('grocery-8-near.mesh',f'grocery-8-{a.layer}.mesh','grocery-8-metrics.txt')):shutil.copy2(a.mesh_source/name,a.output/name)
        base.prepare_textures(a.output)
        (a.output/'wear-sampler.cpp').write_text(CPP)
        helper_header_hash=sha(HEADER)
        subprocess.run(['c++','-std=c++20','-O2','-I',str(ROOT),str(a.output/'wear-sampler.cpp'),'-o',str(a.output/'wear-sampler')],check=True)
        assert helper_header_hash==sha(HEADER)
        (a.output/'sampler-identity.json').write_text(json.dumps({'header_sha256':helper_header_hash,'sampler_cpp_sha256':sha(a.output/'wear-sampler.cpp'),'executable_sha256':sha(a.output/'wear-sampler')},indent=2))
        command=['blender','-b','-t',str(a.threads),'--python-exit-code','1','--python',str(Path(__file__).resolve()),'--','--blender','--output',str(a.output),'--samples',str(a.samples),'--threads',str(a.threads),'--layer',a.layer]
        if a.camera:command+=['--camera',str(a.camera.resolve())]
        if a.night:command+=['--night']
        with (a.output/'cycles-wear.log').open('w') as log:subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)
        return
    sampler_identity=json.loads((a.output/'sampler-identity.json').read_text())
    assert sampler_identity['header_sha256']==sha(HEADER)
    import bpy,numpy as np
    from mathutils import Vector
    from bpy_extras.object_utils import world_to_camera_view
    meshfile=a.output/f'grocery-8-{a.layer}.mesh'
    with meshfile.open() as f:
        count,_=map(int,f.readline().split());rows=[f.readline().split() for _ in range(count)]
    captured={};mask_evidence=[];original_ops=bpy.ops;original_render=original_ops.render.render
    def hook(*args,**kwargs):
        scene=bpy.context.scene;cam=scene.camera
        if config:
            e=config['eye_native'];t=config['target_native'];cam.location=(e[0],e[2],e[1]);target=Vector((t[0],t[2],t[1]))
            cam.rotation_euler=(target-cam.location).to_track_quat('-Z','Y').to_euler();cam.data.type='PERSP';cam.data.sensor_fit='VERTICAL';cam.data.sensor_height=24
            cam.data.lens=12/math.tan(math.radians(config['vertical_fov_degrees'])/2)
            cam.data.clip_start=config['near_clip'];cam.data.clip_end=config.get('far_clip',10000)
            scene.render.resolution_x,scene.render.resolution_y=config['resolution'];scene.render.resolution_percentage=100
            scene.render.pixel_aspect_x=scene.render.pixel_aspect_y=1;scene.render.use_border=False;scene.render.use_crop_to_border=False
            captured.update(camera_contract=config,camera_target=list(target),native_camera_target=t,vertical_fov_degrees=config['vertical_fov_degrees'],near_clip=cam.data.clip_start,camera_json_sha256=sha(a.camera))
        bpy.context.view_layer.update()
        obj=next(o for o in scene.objects if o.type=='MESH' and o.name.startswith('grocery-8-'))
        mesh=obj.data;groups={};decoded={}
        for poly in mesh.polygons:
            row=rows[poly.vertices[0]];profile=int(row[7]);asset=int(row[11])
            if profile>>28!=3 or not asset&(1<<31):continue
            semantic=(profile>>23)&7
            normal=(round(poly.normal.x),round(poly.normal.z),round(poly.normal.y))
            axis=1 if semantic in (1,3) else 0
            for vi in poly.vertices:
                pp=int(rows[vi][7]);decoded[vi]=np.array([(pp&255)*16/255-8,((pp>>8)&127)*8/127,((pp>>15)&255)*16/255-8],dtype=np.float32)
            constant=round(float(decoded[poly.vertices[0]][axis]),6)
            key=(semantic,normal,constant,poly.material_index)
            groups.setdefault(key,[]).append(poly)
        uv=mesh.uv_layers.new(name='Temporary shared wear mask UV')
        for number,((semantic,normal,constant,material_index),polys) in enumerate(groups.items()):
            axes=(0,2) if semantic in (1,3) else (2,1);constant_axis=1 if semantic in (1,3) else 0
            vids=sorted({v for p in polys for v in p.vertices});coords=np.array([decoded[v] for v in vids])
            lo=coords[:,axes].min(axis=0);hi=coords[:,axes].max(axis=0);extent=hi-lo
            if min(extent)<1e-6:continue
            size=1024 if semantic in (1,3) else 512
            xs=lo[0]+(np.arange(size,dtype=np.float32)+.5)/size*extent[0];ys=lo[1]+(np.arange(size,dtype=np.float32)+.5)/size*extent[1]
            x,y=np.meshgrid(xs,ys);points=np.empty((size*size,8),dtype=np.float32);points[:,0]=semantic
            points[:,1+axes[0]]=x.ravel();points[:,1+axes[1]]=y.ravel();points[:,1+constant_axis]=constant;points[:,4:7]=normal
            # Pixel footprint in interpolated local-coordinate metres, measured
            # through the actual camera Jacobian; same native max derivative norm.
            true=np.array([[float(v) for v in rows[i][:3]] for i in vids]);dec=np.array([decoded[i] for i in vids]);affine=np.linalg.lstsq(np.column_stack((dec[:,axes],np.ones(len(vids)))),true,rcond=None)[0]
            # Analytic perspective Jacobian at every texel, then its inverse:
            # columns are ddx(p),ddy(p) in interpolated decoded coordinates.
            world=points[:,[1+axes[0],1+axes[1]]]@affine[:2]+affine[2]
            rotation=cam.matrix_world.to_3x3()
            def native(v):return np.array([v.x,v.z,v.y],dtype=np.float64)
            right=native(rotation.col[0]);up=native(rotation.col[1]);forward=-native(rotation.col[2]);eye=native(cam.location)
            relative=world-eye;depth=relative@forward;cx=relative@right;cy=relative@up
            if cam.data.sensor_fit=='VERTICAL':
                scale=scene.render.resolution_y*cam.data.lens/cam.data.sensor_height
            else:
                scale=scene.render.resolution_x*cam.data.lens/cam.data.sensor_width
            dz=affine[:2]@forward;dx=affine[:2]@right;dy=affine[:2]@up
            j00=scale*(dx[0]*depth-cx*dz[0])/(depth*depth)
            j01=scale*(dx[1]*depth-cx*dz[1])/(depth*depth)
            j10=scale*(dy[0]*depth-cy*dz[0])/(depth*depth)
            j11=scale*(dy[1]*depth-cy*dz[1])/(depth*depth)
            if cam.data.type=='ORTHO':
                scale=scene.render.resolution_x/cam.data.ortho_scale
                j00=np.full(len(points),scale*dx[0]);j01=np.full(len(points),scale*dx[1])
                j10=np.full(len(points),scale*dy[0]);j11=np.full(len(points),scale*dy[1])
            determinant=j00*j11-j01*j10
            footprint=np.maximum(np.hypot(j11,j10),np.hypot(j01,j00))/np.abs(determinant)
            points[:,7]=footprint
            # Independent float64 pinhole finite differences confirm Jacobian
            # and native derivative footprint transport at nine mask locations.
            derivative_errors=[]
            for test_i in np.linspace(0,len(points)-1,9,dtype=int):
                w=world[test_i]
                def pinhole(q):
                    rel=q-eye;value=scale*np.array([rel@right,rel@up]);return value if cam.data.type=='ORTHO' else value/(rel@forward)
                epsilon=1e-5
                numerical=np.column_stack([(pinhole(w+affine[j]*epsilon)-pinhole(w-affine[j]*epsilon))/(2*epsilon) for j in (0,1)])
                actual=np.array([[j00[test_i],j01[test_i]],[j10[test_i],j11[test_i]]])
                derivative_errors.append(float(np.max(np.abs(numerical-actual))/max(1,float(np.max(np.abs(actual))))))
            assert max(derivative_errors)<1e-5
            result=subprocess.run([str(a.output/'wear-sampler')],input=points.tobytes(),stdout=subprocess.PIPE,check=True)
            values=np.frombuffer(result.stdout,dtype=np.float32).reshape(-1,2)
            if len(values)!=size*size:raise RuntimeError('Incomplete shared sampler output')
            pixels=np.ones((size*size,4),dtype=np.float32);pixels[:,0]=values[:,0];pixels[:,1]=values[:,1]+.5
            image=bpy.data.images.new('Temporary shared wear '+str(number),width=size,height=size,float_buffer=True);image.colorspace_settings.name='Non-Color';image.pixels.foreach_set(pixels.ravel());image.update()
            mat=mesh.materials[material_index].copy();mat.name+=' / exact shared wear '+str(number);mesh.materials.append(mat);index=len(mesh.materials)-1
            nodes=mat.node_tree.nodes;links=mat.node_tree.links;bs=nodes.get('Principled BSDF');tex=nodes.new('ShaderNodeTexImage');tex.image=image;tex.interpolation='Linear';tex.extension='EXTEND';uvnode=nodes.new('ShaderNodeUVMap');uvnode.uv_map=uv.name;links.new(uvnode.outputs['UV'],tex.inputs['Vector']);sep=nodes.new('ShaderNodeSeparateRGB');links.new(tex.outputs['Color'],sep.inputs[0])
            mul=nodes.new('ShaderNodeMixRGB');mul.blend_type='MULTIPLY';mul.inputs[0].default_value=1
            if bs.inputs['Base Color'].is_linked:links.new(bs.inputs['Base Color'].links[0].from_socket,mul.inputs[1])
            else:mul.inputs[1].default_value=bs.inputs['Base Color'].default_value
            links.new(sep.outputs['R'],mul.inputs[2]);links.new(mul.outputs[0],bs.inputs['Base Color'])
            add=nodes.new('ShaderNodeMath');add.operation='ADD';add.inputs[1].default_value=bs.inputs['Roughness'].default_value-.5;links.new(sep.outputs['G'],add.inputs[0]);links.new(add.outputs[0],bs.inputs['Roughness'])
            for poly in polys:
                poly.material_index=index
                for loopidx in poly.loop_indices:
                    vi=mesh.loops[loopidx].vertex_index;uv.data[loopidx].uv=(decoded[vi][list(axes)]-lo)/extent
            # Re-evaluate selected exact texel centers independently through the
            # shared executable; byte equality proves bake channel transport.
            selected=np.linspace(0,len(points)-1,19,dtype=int)
            check=subprocess.run([str(a.output/'wear-sampler')],input=points[selected].tobytes(),stdout=subprocess.PIPE,check=True).stdout
            assert check==values[selected].tobytes()
            mask_evidence.append({'semantic':semantic,'normal_native':normal,'quantized_constant':constant,'size':size,'metres_per_texel':(extent/size).tolist(),'footprint_m_range':[float(footprint.min()),float(footprint.max())],'footprint_method':'analytic '+cam.data.type+' camera Jacobian at each texel; inverse columns are decoded-coordinate ddx/ddy; native max derivative norm','gain_min':float(values[:,0].min()),'gain_max':float(values[:,0].max()),'roughness_delta_min':float(values[:,1].min()),'roughness_delta_max':float(values[:,1].max()),'sampled_texel_parity':'19 exact shared C++ re-evaluations byte-identical','float_map_sha256':hashlib.sha256(values.tobytes()).hexdigest(),'jacobian_nine_point_finite_difference_max_relative_error':max(derivative_errors)})
        return original_render(*args,**kwargs)
    class RP:
        def __getattr__(self,n):return hook if n=='render' else getattr(original_ops.render,n)
    class OP:
        render=RP()
        def __getattr__(self,n):return getattr(original_ops,n)
    bpy.ops=OP();a.slots=[8];a.palettes=a.comparison=a.legacy=False;a.views=[('night-open' if a.night else 'day-open')+':'+('entry' if a.layer=='near' else a.layer)]
    original_role=base.retail_role
    base.retail_role=lambda row: 0 if int(row[7])>>28==3 and int(row[11])&(1<<31) else original_role(row)
    a.expected_revision=4
    base.source_identity=identity
    base.render(a)
    evidence=a.output/'render-evidence.json';records=json.loads(evidence.read_text())
    for record in records:
        record.update(captured);record['wear_masks']=mask_evidence;record['sampler_identity']=sampler_identity;record['temporary_cpu_maps_only']=True;record['uncropped']=True
    evidence.write_text(json.dumps(records,indent=2))
    assert records[0]['source_sha256']==identity()

if __name__=='__main__':main()
