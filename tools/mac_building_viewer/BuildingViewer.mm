#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include <simd/simd.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static NSString* const shader_source = @R"METAL(
#include <metal_stdlib>
using namespace metal;
constant float pi=3.14159265359;
struct Vertex { float4 position; float4 normal; float4 color; float2 uv; uint texture_slice; float emission; float alpha; float alpha_cutoff; float reflectivity; float roughness; };
struct Uniforms { float4x4 mvp; float4x4 light_mvp; float4 light_direction; float4 camera_position; float4 render_settings; };
struct Varying { float4 position [[position]]; float4 shadow_position; float3 world_position; float3 normal; float3 light_direction; float3 camera_position; float4 color; float2 uv; uint texture_slice [[flat]]; float emission; float alpha; float alpha_cutoff; float reflectivity; float roughness; float shadow_texel_size; };
vertex Varying building_vertex(uint id [[vertex_id]], constant Vertex* vertices [[buffer(0)]], constant Uniforms& uniforms [[buffer(1)]]) {
    Vertex v=vertices[id]; Varying o; o.position=uniforms.mvp*v.position; o.shadow_position=uniforms.light_mvp*v.position; o.world_position=v.position.xyz; o.normal=v.normal.xyz; o.light_direction=uniforms.light_direction.xyz; o.camera_position=uniforms.camera_position.xyz; o.color=v.color; o.uv=v.uv; o.texture_slice=v.texture_slice; o.emission=v.emission; o.alpha=v.alpha; o.alpha_cutoff=v.alpha_cutoff; o.reflectivity=v.reflectivity; o.roughness=v.roughness; o.shadow_texel_size=uniforms.render_settings.y; return o;
}
struct ShadowVarying { float4 position [[position]]; float2 uv; uint texture_slice [[flat]]; float alpha_cutoff; };
vertex ShadowVarying shadow_vertex(uint id [[vertex_id]], constant Vertex* vertices [[buffer(0)]], constant Uniforms& uniforms [[buffer(1)]]) {
    Vertex v=vertices[id]; ShadowVarying o; o.position=uniforms.light_mvp*v.position; o.uv=v.uv; o.texture_slice=v.texture_slice; o.alpha_cutoff=v.alpha_cutoff; return o;
}
fragment void shadow_fragment(ShadowVarying in [[stage_in]], texture2d_array<float> atlas [[texture(0)]], sampler texture_sampler [[sampler(0)]]) {
    if(in.alpha_cutoff>=0.0) {
        float alpha=atlas.sample(texture_sampler,in.uv,in.texture_slice,bias(-1.0)).a;
        if(alpha<in.alpha_cutoff) discard_fragment();
    }
}
float3 studio_environment(float3 direction) {
    float sky=smoothstep(-0.18,0.82,direction.y);
    float3 lower=float3(0.055,0.065,0.075), upper=float3(0.28,0.36,0.44);
    float horizon=exp2(-20.0*direction.y*direction.y)*0.055;
    return mix(lower,upper,sky)+horizon;
}
float distribution_ggx(float n_dot_h,float roughness) {
    float a=max(roughness*roughness,0.0025),a2=a*a;
    float d=n_dot_h*n_dot_h*(a2-1.0)+1.0;
    return a2/max(pi*d*d,0.00001);
}
float geometry_schlick(float n_dot_x,float roughness) {
    float k=(roughness+1.0);k=k*k*0.125;
    return n_dot_x/max(n_dot_x*(1.0-k)+k,0.00001);
}
float3 fresnel_schlick(float cosine,float3 f0) { return f0+(1.0-f0)*pow(1.0-cosine,5.0); }
fragment float4 building_fragment(Varying in [[stage_in]], texture2d_array<float> atlas [[texture(0)]], depth2d<float> shadow_map [[texture(1)]], sampler texture_sampler [[sampler(0)]]) {
    float4 sampled=in.texture_slice ? atlas.sample(texture_sampler,in.uv,in.texture_slice) : float4(1.0);
    if(in.alpha_cutoff>=0.0) {
        // Coverage in the automatically generated mip can fall below the
        // authored cutout threshold even when a thin glyph is still visible
        // in the source level.  Sample one level sharper and analytically
        // smooth the authored threshold so oblique lettering keeps its
        // strokes without disabling mip filtering for opaque surfaces.
        sampled=atlas.sample(texture_sampler,in.uv,in.texture_slice,bias(-1.0));
        // Core Graphics expands alpha PNGs to premultiplied BGRA. Recover
        // straight colour before SourceAlpha blending; otherwise minified
        // glyph coverage is multiplied twice and filled strokes collapse into
        // a thin, dark fringe.
        sampled.rgb=sampled.a>0.001 ? sampled.rgb/sampled.a : float3(0.0);
        float transition=max(fwidth(sampled.a),1.0/255.0);
        sampled.a=smoothstep(in.alpha_cutoff-transition,in.alpha_cutoff+transition,sampled.a);
        if(sampled.a<=0.001) discard_fragment();
    }
    float3 albedo=max(in.color.rgb*sampled.rgb,0.0);
    float3 normal=normalize(in.normal),light=normalize(in.light_direction),view=normalize(in.camera_position-in.world_position),halfway=normalize(light+view);
    float n_dot_l=saturate(dot(normal,light)),n_dot_v=saturate(dot(normal,view)),n_dot_h=saturate(dot(normal,halfway)),v_dot_h=saturate(dot(view,halfway));
    float3 shadow_ndc=in.shadow_position.xyz/in.shadow_position.w;
    float2 shadow_uv=float2(shadow_ndc.x*0.5+0.5,0.5-shadow_ndc.y*0.5);
    constexpr sampler shadow_sampler(coord::normalized,address::clamp_to_edge,filter::linear,compare_func::less_equal);
    float shadow=1.0;
    if(all(shadow_uv>=0.0) && all(shadow_uv<=1.0) && shadow_ndc.z>=0.0 && shadow_ndc.z<=1.0) {
        float bias=max(0.0007*(1.0-dot(normal,light)),0.00018);
        shadow=0.0;
        for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
            shadow+=shadow_map.sample_compare(shadow_sampler,shadow_uv+float2(x,y)*in.shadow_texel_size,shadow_ndc.z-bias);
        shadow/=9.0;
    }
    float roughness=clamp(in.roughness,0.06,0.98),reflectivity=saturate(in.reflectivity);
    float3 f0=mix(float3(0.025),float3(0.16),reflectivity);
    float3 fresnel=fresnel_schlick(v_dot_h,f0);
    float distribution=distribution_ggx(n_dot_h,roughness);
    float geometry=geometry_schlick(n_dot_v,roughness)*geometry_schlick(n_dot_l,roughness);
    float3 specular=distribution*geometry*fresnel/max(4.0*n_dot_v*n_dot_l,0.001);
    float3 diffuse=albedo*(1.0-fresnel)/pi;
    float hemi=saturate(normal.y*0.5+0.5);
    float3 ambient=albedo*mix(float3(0.10,0.105,0.11),float3(0.22,0.235,0.25),hemi);
    float3 sun=float3(1.0,0.965,0.90)*2.65;
    float3 environment=studio_environment(reflect(-view,normal));
    float3 environment_specular=environment*fresnel*(0.10+0.90*(1.0-roughness)*(1.0-roughness));
    float3 linear=ambient+(diffuse+specular)*sun*n_dot_l*(0.16+0.84*shadow)+environment_specular+albedo*in.emission;
    if(in.alpha<0.999) {
        float grazing=pow(1.0-n_dot_v,5.0);
        float3 glass_base=mix(float3(0.025,0.035,0.043),albedo*0.16,0.35);
        float3 glass_reflection=environment*(0.20+reflectivity*0.55+grazing*0.45)*(1.05-roughness*0.40);
        float glass_alpha=clamp(in.alpha+grazing*0.54,0.10,0.74);
        return float4(glass_base+glass_reflection,glass_alpha);
    }
    return float4(linear,sampled.a);
}
struct FullscreenVarying { float4 position [[position]]; float2 uv; };
vertex FullscreenVarying fullscreen_vertex(uint id [[vertex_id]]) {
    const float2 positions[3]={float2(-1.0,-1.0),float2(3.0,-1.0),float2(-1.0,3.0)};
    FullscreenVarying o;o.position=float4(positions[id],0.999,1.0);o.uv=positions[id]*float2(0.5,-0.5)+0.5;return o;
}
fragment float4 background_fragment(FullscreenVarying in [[stage_in]]) {
    float vertical=smoothstep(0.0,1.0,in.uv.y);
    float radial=saturate(length((in.uv-0.5)*float2(1.0,0.72)));
    float3 color=mix(float3(0.12,0.14,0.155),float3(0.22,0.255,0.28),vertical);
    color*=1.0-0.10*radial;return float4(color,1.0);
}
float3 aces_fitted(float3 color) {
    return saturate((color*(2.51*color+0.03))/(color*(2.43*color+0.59)+0.14));
}
fragment float4 tone_fragment(FullscreenVarying in [[stage_in]], texture2d<float> hdr [[texture(0)]], constant float& exposure [[buffer(0)]]) {
    constexpr sampler linear_sampler(coord::normalized,address::clamp_to_edge,filter::linear);
    float3 color=hdr.sample(linear_sampler,in.uv).rgb*exposure;
    return float4(aces_fitted(color),1.0);
}
)METAL";

struct GPUVertex {
    simd_float4 position, normal, color;
    simd_float2 uv;
    std::uint32_t texture_slice;
    float emission, alpha, alpha_cutoff, reflectivity, roughness;
};
static_assert(sizeof(GPUVertex)==80);
struct Uniforms { simd_float4x4 mvp, light_mvp; simd_float4 light_direction, camera_position, render_settings; };

struct RawVertex {
    simd_float3 position{};
    simd_float4 color{};
    std::uint32_t profile=0, flags=0;
    simd_float2 uv{};
    std::uint32_t asset=0, authored_texture_id=0;
};
struct Camera { simd_float3 eye{}, target{}; float fov=.7330383F, near_clip=.1F; };
struct LoadedScene {
    std::vector<GPUVertex> vertices;
    std::vector<GPUVertex> transparent_vertices;
    std::vector<std::string> texture_paths;
    Camera front, oblique;
    simd_float3 bounds_min{}, bounds_max{};
    std::string building, lod;
};

static std::uint32_t texture_index(const RawVertex& v) {
    if(v.authored_texture_id!=0U)return v.authored_texture_id;
    auto low=(v.flags>>24U)&127U;
    const bool extended=(v.asset&(1U<<23U)) && (v.asset&(1U<<7U)) && !(v.asset&(1U<<30U));
    return low|(extended?128U:0U);
}
static int schedule_state(std::uint32_t schedule,float hour=12.F) {
    if(schedule==3U)return 1;
    float opening=8,closing=schedule==2U?22.5F:20;
    if(schedule==1U){opening=20;closing=2;}
    const bool active=opening<closing?(hour>=opening&&hour<closing):(hour>=opening||hour<closing);
    return active?1:(closing<=hour&&hour<closing+.5F)?2:0;
}
static bool visible(const RawVertex& v) {
    const auto top=v.profile&0xF0000000U;
    if(top!=0x10000000U&&top!=0x30000000U)return true;
    const auto role=top==0x30000000U?0U:(v.profile>>23U)&7U;
    const auto state=schedule_state((v.profile>>26U)&3U);
    if(role==1U)return state==1;if(role==2U)return state!=0;if(role==3U)return state==0;if(role==4U)return state!=1;return true;
}
static float emission(const RawVertex& v) {
    const auto top=v.profile&0xF0000000U;
    const auto role=top==0x10000000U?(v.profile>>23U)&7U:0U;
    const auto state=schedule_state((v.profile>>26U)&3U);
    float light=role==7U?(state==1?1.F:0.F):(state==1?1.F:state==2?.5F:0.F);
    if(role==6U)light=state==0?1.F:0.F;
    return float((v.flags>>16U)&255U)/255.F*3.1F*light;
}

static NSDictionary* json_file(const fs::path& path) {
    NSData* data=[NSData dataWithContentsOfFile:@(path.string().c_str())];
    if(!data)throw std::runtime_error("cannot read JSON: "+path.string());
    NSError* error=nil; id value=[NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
    if(error||![value isKindOfClass:[NSDictionary class]])throw std::runtime_error("invalid JSON object: "+path.string());
    return value;
}
static Camera camera_from_record(NSDictionary* record) {
    Camera result; NSArray* eye=record[@"eye"],*target=record[@"target"];
    // Production building assets and review cameras use the game's left-handed
    // X convention. Reflect both geometry and cameras into Metal's right-handed
    // view space; reflecting only UVs hid this error for bitmap signs while
    // leaving generated lettering backwards.
    result.eye={-(float)[eye[0] doubleValue],(float)[eye[1] doubleValue],(float)[eye[2] doubleValue]};
    result.target={-(float)[target[0] doubleValue],(float)[target[1] doubleValue],(float)[target[2] doubleValue]};
    result.fov=(float)[record[@"vertical_fov"] doubleValue];result.near_clip=(float)[record[@"near_clip"] doubleValue];return result;
}

static LoadedScene load_scene(const fs::path& asset_dir,const std::string& lod) {
    LoadedScene scene;scene.lod=lod;
    NSDictionary* contract=json_file(asset_dir/"viewer-contract.json");
    scene.building=[contract[@"building"] UTF8String];
    std::ifstream input(asset_dir/("shop-"+lod+".mesh"));
    if(!input)throw std::runtime_error("missing LOD mesh: "+(asset_dir/("shop-"+lod+".mesh")).string());
    std::size_t vertex_count=0,index_count=0;if(!(input>>vertex_count>>index_count)||index_count%3)throw std::runtime_error("invalid mesh header");
    std::vector<RawVertex> raw(vertex_count);
    std::string row;std::getline(input,row);
    for(auto& v:raw){
        if(!std::getline(input,row))throw std::runtime_error("truncated mesh vertices");
        std::istringstream values(row);float px,py,pz,cr,cg,cb,ca,u,w;
        if(!(values>>px>>py>>pz>>cr>>cg>>cb>>ca>>v.profile>>v.flags>>u>>w>>v.asset))
            throw std::runtime_error("invalid mesh vertex");
        values>>std::ws;
        if(!values.eof() && !(values>>v.authored_texture_id))
            throw std::runtime_error("invalid stable texture ID");
        std::string trailing;if(values>>trailing)throw std::runtime_error("unexpected mesh vertex data");
        v.position={-px,py,pz};v.color={cr,cg,cb,ca};v.uv={u,w};
    }
    std::vector<std::uint32_t> indices(index_count);for(auto& i:indices)if(!(input>>i)||i>=raw.size())throw std::runtime_error("invalid mesh index");
    fs::path manifest_path([contract[@"texture_manifest"] UTF8String]);if(manifest_path.is_relative())manifest_path=asset_dir/manifest_path;std::ifstream manifest(manifest_path);if(!manifest)throw std::runtime_error("missing texture manifest: "+manifest_path.string());
    std::map<std::uint32_t,std::string> names;
    for(std::string line;std::getline(manifest,line);)if(line.starts_with("texture|")){
        std::vector<std::string> fields;std::stringstream stream(line);
        for(std::string value;std::getline(stream,value,'|');)fields.push_back(value);
        if(fields.size()<=3)throw std::runtime_error("invalid texture manifest entry");
        std::size_t consumed=0;const auto id=std::stoull(fields[1],&consumed);
        if(consumed!=fields[1].size() || id==0 || id>UINT32_MAX ||
            !names.emplace(static_cast<std::uint32_t>(id),fields[3]).second)
            throw std::runtime_error("invalid or duplicate stable texture ID");
    }
    std::set<std::uint32_t> used;for(const auto& v:raw)if(auto t=texture_index(v))used.insert(t);
    std::map<std::uint32_t,std::uint32_t> slices;scene.texture_paths.push_back("");
    fs::path source_root([contract[@"texture_source_root"] UTF8String]);if(source_root.is_relative())source_root=asset_dir/source_root;
    for(auto original:used){if(!names.contains(original))throw std::runtime_error("texture ID outside manifest");const auto& name=names.at(original);auto path=asset_dir/"texture-cache"/name;if(!fs::exists(path))path=source_root/name;if(!fs::exists(path))throw std::runtime_error("missing texture: "+path.string());std::ifstream f(path,std::ios::binary);std::string first(64,'\0');f.read(first.data(),64);if(first.starts_with("version https://git-lfs"))throw std::runtime_error("texture is an LFS pointer: "+path.string());slices[original]=(std::uint32_t)scene.texture_paths.size();scene.texture_paths.push_back(path.string());}
    bool first=true;
    for(std::size_t t=0;t<indices.size();t+=3){const auto& a=raw[indices[t]];if(!visible(a))continue;const auto& b=raw[indices[t+1]];const auto& c=raw[indices[t+2]];auto n=-simd_normalize(simd_cross(b.position-a.position,c.position-a.position));if(!std::isfinite(n.x))n={0,1,0};const bool glass=(a.asset&0x40000080U)==0x40000080U;auto& destination=glass?scene.transparent_vertices:scene.vertices;for(const auto index:{indices[t],indices[t+1],indices[t+2]}){const auto& v=raw[index];GPUVertex out;out.position={v.position.x,v.position.y,v.position.z,1};out.normal={n.x,n.y,n.z,0};out.color=v.color;out.color.w=1.F;out.uv={v.uv.x,1.F-v.uv.y};auto original=texture_index(v);out.texture_slice=original?slices.at(original):0;out.emission=glass?0.F:emission(v);out.alpha=glass?std::clamp(v.color.w,.08F,.28F):1.F;out.alpha_cutoff=(original&&(v.asset&1U)&&!glass)?float((v.asset>>8U)&255U)/255.F:-1.F;out.reflectivity=float(v.flags&255U)/255.F;out.roughness=float((v.flags>>8U)&255U)/255.F;destination.push_back(out);if(first){scene.bounds_min=scene.bounds_max=v.position;first=false;}else{scene.bounds_min=simd_min(scene.bounds_min,v.position);scene.bounds_max=simd_max(scene.bounds_max,v.position);}}}
    NSData* camera_data=[NSData dataWithContentsOfFile:@((asset_dir/"cameras.json").string().c_str())];NSError* error=nil;NSArray* cameras=[NSJSONSerialization JSONObjectWithData:camera_data options:0 error:&error];if(error||![cameras isKindOfClass:[NSArray class]])throw std::runtime_error("invalid cameras.json");bool has_front=false,has_oblique=false;for(NSDictionary* c in cameras){NSString* name=c[@"name"];if([name isEqualToString:@"front"]){scene.front=camera_from_record(c);has_front=true;}if([name isEqualToString:@"near"]){scene.oblique=camera_from_record(c);has_oblique=true;}}if(!has_front||!has_oblique)throw std::runtime_error("cameras.json must contain front and near cameras");
    if(scene.vertices.empty())throw std::runtime_error("mesh contains no visible opaque triangles");return scene;
}

static simd_float4x4 columns(simd_float4 a,simd_float4 b,simd_float4 c,simd_float4 d){simd_float4x4 m;m.columns[0]=a;m.columns[1]=b;m.columns[2]=c;m.columns[3]=d;return m;}
static simd_float4x4 perspective(float fovy,float aspect,float near_z,float far_z){const float y=1.F/std::tan(fovy*.5F),x=y/aspect,z=far_z/(near_z-far_z);return columns((simd_float4){x,0,0,0},(simd_float4){0,y,0,0},(simd_float4){0,0,z,-1},(simd_float4){0,0,z*near_z,0});}
static simd_float4x4 look_at(simd_float3 eye,simd_float3 target){auto z=simd_normalize(eye-target),x=simd_normalize(simd_cross((simd_float3){0,1,0},z)),y=simd_cross(z,x);return columns((simd_float4){x.x,y.x,z.x,0},(simd_float4){x.y,y.y,z.y,0},(simd_float4){x.z,y.z,z.z,0},(simd_float4){-simd_dot(x,eye),-simd_dot(y,eye),-simd_dot(z,eye),1});}
static simd_float4x4 orthographic(float left,float right,float bottom,float top,float near_z,float far_z) {
    return columns((simd_float4){2.F/(right-left),0,0,0},(simd_float4){0,2.F/(top-bottom),0,0},
        (simd_float4){0,0,1.F/(near_z-far_z),0},
        (simd_float4){-(right+left)/(right-left),-(top+bottom)/(top-bottom),near_z/(near_z-far_z),1});
}

// Match the production review light's right-to-left ground shadow while
// keeping enough frontal component to read facade materials.
static constexpr simd_float3 light_direction={.45F,.80F,-.35F};
static simd_float4x4 light_matrix(simd_float3 minimum,simd_float3 maximum) {
    const auto center=(minimum+maximum)*.5F;
    const float radius=std::max(simd_length(maximum-minimum)*.5F,1.F);
    const auto direction=simd_normalize(light_direction);
    const auto view=look_at(center+direction*radius*2.5F,center);
    const auto projection=orthographic(-radius*1.15F,radius*1.15F,-radius*1.15F,radius*1.15F,.1F,radius*5.F);
    return simd_mul(projection,view);
}

static std::vector<GPUVertex> sorted_transparent(const LoadedScene& scene,simd_float3 eye) {
    struct Triangle { float distance; std::array<GPUVertex,3> vertices; };
    std::vector<Triangle> triangles;triangles.reserve(scene.transparent_vertices.size()/3);
    for(std::size_t i=0;i<scene.transparent_vertices.size();i+=3) {
        const auto& a=scene.transparent_vertices[i];const auto& b=scene.transparent_vertices[i+1];const auto& c=scene.transparent_vertices[i+2];
        const simd_float3 center={(a.position.x+b.position.x+c.position.x)/3.F,(a.position.y+b.position.y+c.position.y)/3.F,(a.position.z+b.position.z+c.position.z)/3.F};
        const auto delta=center-eye;
        triangles.push_back({simd_dot(delta,delta),{a,b,c}});
    }
    std::stable_sort(triangles.begin(),triangles.end(),[](const auto& a,const auto& b){return a.distance>b.distance;});
    std::vector<GPUVertex> result;result.reserve(scene.transparent_vertices.size());
    for(const auto& triangle:triangles)result.insert(result.end(),triangle.vertices.begin(),triangle.vertices.end());
    return result;
}

static Camera fit_camera(Camera source,simd_float3 minimum,simd_float3 maximum,float aspect) {
    const auto center=(minimum+maximum)*.5F;
    const auto z=simd_normalize(source.eye-source.target);
    const auto x=simd_normalize(simd_cross((simd_float3){0,1,0},z));
    const auto y=simd_cross(z,x);
    const float tan_y=std::tan(source.fov*.5F),tan_x=tan_y*aspect;
    float distance=source.near_clip+1.F;
    for(unsigned corner=0;corner<8;++corner) {
        const simd_float3 point={corner&1?maximum.x:minimum.x,corner&2?maximum.y:minimum.y,corner&4?maximum.z:minimum.z};
        const auto relative=point-center;
        const float depth=simd_dot(relative,z);
        distance=std::max(distance,depth+std::abs(simd_dot(relative,x))/tan_x*1.08F);
        distance=std::max(distance,depth+std::abs(simd_dot(relative,y))/tan_y*1.08F);
    }
    source.target=center;
    source.eye=center+z*distance;
    return source;
}

static id<MTLTexture> load_atlas(id<MTLDevice> device,const LoadedScene& scene,NSUInteger size) {
    MTLTextureDescriptor* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:size height:size mipmapped:YES];d.textureType=MTLTextureType2DArray;d.arrayLength=scene.texture_paths.size();d.storageMode=MTLStorageModeShared;d.usage=MTLTextureUsageShaderRead;id<MTLTexture> atlas=[device newTextureWithDescriptor:d];
    std::vector<std::uint8_t> pixels(size*size*4,255);MTLRegion region=MTLRegionMake2D(0,0,size,size);[atlas replaceRegion:region mipmapLevel:0 slice:0 withBytes:pixels.data() bytesPerRow:size*4 bytesPerImage:pixels.size()];
    CGColorSpaceRef srgb=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    for(NSUInteger slice=1;slice<scene.texture_paths.size();++slice){NSURL* url=[NSURL fileURLWithPath:@(scene.texture_paths[slice].c_str())];CGImageSourceRef source=CGImageSourceCreateWithURL((__bridge CFURLRef)url,nullptr);if(!source)throw std::runtime_error("cannot decode texture: "+scene.texture_paths[slice]);CGImageRef image=CGImageSourceCreateImageAtIndex(source,0,nullptr);CFRelease(source);if(!image)throw std::runtime_error("cannot decode image pixels: "+scene.texture_paths[slice]);std::fill(pixels.begin(),pixels.end(),0);const auto bitmap_info=static_cast<CGBitmapInfo>(static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst)|static_cast<std::uint32_t>(kCGBitmapByteOrder32Little));CGContextRef context=CGBitmapContextCreate(pixels.data(),size,size,8,size*4,srgb,bitmap_info);if(!context)throw std::runtime_error("cannot create texture decode context");CGContextTranslateCTM(context,0,size);CGContextScaleCTM(context,1,-1);CGContextDrawImage(context,CGRectMake(0,0,size,size),image);CGContextRelease(context);CGImageRelease(image);[atlas replaceRegion:region mipmapLevel:0 slice:slice withBytes:pixels.data() bytesPerRow:size*4 bytesPerImage:pixels.size()];}
    CGColorSpaceRelease(srgb);id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> commands=[queue commandBuffer];id<MTLBlitCommandEncoder> blit=[commands blitCommandEncoder];[blit generateMipmapsForTexture:atlas];[blit endEncoding];[commands commit];[commands waitUntilCompleted];if(commands.status!=MTLCommandBufferStatusCompleted)throw std::runtime_error("failed to generate texture mipmaps");return atlas;
}

struct RenderQuality { std::string name; NSUInteger samples=4,shadow_size=2048,texture_size=1024; };
static RenderQuality render_quality(const std::string& name) {
    if(name=="draft")return {name,1,1024,512};
    if(name=="standard")return {name,4,2048,1024};
    if(name=="high")return {name,4,4096,2048};
    throw std::runtime_error("quality must be draft, standard, or high");
}

@interface MetalRenderer : NSObject<MTKViewDelegate>
-(instancetype)initWithView:(MTKView*)view assetsRoot:(fs::path)root building:(std::string)building lod:(std::string)lod quality:(RenderQuality)quality exposure:(float)exposure;
-(void)selectBuilding:(const std::string&)building;
-(void)orbitDX:(float)dx dy:(float)dy;
-(void)zoom:(float)delta;
@end

@implementation MetalRenderer { MTKView* _view; id<MTLDevice> _device; id<MTLCommandQueue> _queue; id<MTLRenderPipelineState> _pipeline,_background_pipeline,_tone_pipeline,_shadow_pipeline; id<MTLDepthStencilState> _depth,_transparent_depth; id<MTLSamplerState> _sampler; id<MTLBuffer> _vertices,_transparent_vertices; id<MTLTexture> _atlas,_shadow_map,_hdr,_hdr_msaa,_scene_depth; fs::path _root; std::string _building,_lod; LoadedScene _scene; RenderQuality _quality; float _exposure,_yaw,_pitch,_distance; simd_float3 _target; NSUInteger _target_width,_target_height; }
-(instancetype)initWithView:(MTKView*)view assetsRoot:(fs::path)root building:(std::string)building lod:(std::string)lod quality:(RenderQuality)quality exposure:(float)exposure {
    if((self=[super init])) {
        _view=view;_device=view.device;_queue=[_device newCommandQueue];_quality=quality;_exposure=exposure;NSError* error=nil;
        id<MTLLibrary> library=[_device newLibraryWithSource:shader_source options:nil error:&error];
        if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);
        MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];
        pd.vertexFunction=[library newFunctionWithName:@"building_vertex"];
        pd.fragmentFunction=[library newFunctionWithName:@"building_fragment"];
        pd.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA16Float;pd.colorAttachments[0].blendingEnabled=YES;
        pd.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;pd.rasterSampleCount=_quality.samples;
        _pipeline=[_device newRenderPipelineStateWithDescriptor:pd error:&error];
        if(!_pipeline)throw std::runtime_error([[error localizedDescription] UTF8String]);
        MTLRenderPipelineDescriptor* bp=[MTLRenderPipelineDescriptor new];bp.vertexFunction=[library newFunctionWithName:@"fullscreen_vertex"];bp.fragmentFunction=[library newFunctionWithName:@"background_fragment"];bp.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA16Float;bp.rasterSampleCount=_quality.samples;
        _background_pipeline=[_device newRenderPipelineStateWithDescriptor:bp error:&error];if(!_background_pipeline)throw std::runtime_error([[error localizedDescription] UTF8String]);
        MTLRenderPipelineDescriptor* tp=[MTLRenderPipelineDescriptor new];tp.vertexFunction=[library newFunctionWithName:@"fullscreen_vertex"];tp.fragmentFunction=[library newFunctionWithName:@"tone_fragment"];tp.colorAttachments[0].pixelFormat=view.colorPixelFormat;
        _tone_pipeline=[_device newRenderPipelineStateWithDescriptor:tp error:&error];if(!_tone_pipeline)throw std::runtime_error([[error localizedDescription] UTF8String]);
        MTLRenderPipelineDescriptor* sp=[MTLRenderPipelineDescriptor new];
        sp.vertexFunction=[library newFunctionWithName:@"shadow_vertex"];
        sp.fragmentFunction=[library newFunctionWithName:@"shadow_fragment"];
        sp.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
        _shadow_pipeline=[_device newRenderPipelineStateWithDescriptor:sp error:&error];
        if(!_shadow_pipeline)throw std::runtime_error([[error localizedDescription] UTF8String]);
        MTLTextureDescriptor* td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:_quality.shadow_size height:_quality.shadow_size mipmapped:NO];
        td.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;td.storageMode=MTLStorageModePrivate;
        _shadow_map=[_device newTextureWithDescriptor:td];
        MTLDepthStencilDescriptor* dd=[MTLDepthStencilDescriptor new];dd.depthCompareFunction=MTLCompareFunctionLess;dd.depthWriteEnabled=YES;
        _depth=[_device newDepthStencilStateWithDescriptor:dd];dd.depthWriteEnabled=NO;
        _transparent_depth=[_device newDepthStencilStateWithDescriptor:dd];
        MTLSamplerDescriptor* sd=[MTLSamplerDescriptor new];sd.minFilter=MTLSamplerMinMagFilterLinear;sd.magFilter=MTLSamplerMinMagFilterLinear;sd.mipFilter=MTLSamplerMipFilterLinear;sd.sAddressMode=MTLSamplerAddressModeRepeat;sd.tAddressMode=MTLSamplerAddressModeRepeat;
        _sampler=[_device newSamplerStateWithDescriptor:sd];_root=root;_lod=lod;[self selectBuilding:building];
    }
    return self;
}
-(void)ensureTargets:(NSUInteger)width height:(NSUInteger)height {
    if(_target_width==width&&_target_height==height)return;_target_width=width;_target_height=height;
    MTLTextureDescriptor* hdr=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:width height:height mipmapped:NO];hdr.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;hdr.storageMode=MTLStorageModePrivate;_hdr=[_device newTextureWithDescriptor:hdr];
    if(_quality.samples>1){hdr.textureType=MTLTextureType2DMultisample;hdr.sampleCount=_quality.samples;hdr.usage=MTLTextureUsageRenderTarget;_hdr_msaa=[_device newTextureWithDescriptor:hdr];}else _hdr_msaa=nil;
    MTLTextureDescriptor* dd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:width height:height mipmapped:NO];dd.usage=MTLTextureUsageRenderTarget;dd.storageMode=MTLStorageModePrivate;if(_quality.samples>1){dd.textureType=MTLTextureType2DMultisample;dd.sampleCount=_quality.samples;}_scene_depth=[_device newTextureWithDescriptor:dd];
}
-(void)selectBuilding:(const std::string&)building {_building=building;_scene=load_scene(_root/building,_lod);_vertices=[_device newBufferWithBytes:_scene.vertices.data() length:_scene.vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];_transparent_vertices=_scene.transparent_vertices.empty()?nil:[_device newBufferWithBytes:_scene.transparent_vertices.data() length:_scene.transparent_vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];_atlas=load_atlas(_device,_scene,_quality.texture_size);_target=(_scene.bounds_min+_scene.bounds_max)*.5F;auto offset=_scene.oblique.eye-_scene.oblique.target;_distance=simd_length(offset);_yaw=std::atan2(offset.x,offset.z);_pitch=std::asin(std::clamp(offset.y/_distance,-1.F,1.F));_view.window.title=[NSString stringWithFormat:@"Metroplex Viewer — %s rev4 (%s, %s)",building.c_str(),_lod.c_str(),_quality.name.c_str()];}
-(void)orbitDX:(float)dx dy:(float)dy {_yaw-=dx*.008F;_pitch=std::clamp(_pitch+dy*.008F,-1.45F,1.45F);}
-(void)zoom:(float)delta {_distance=std::clamp(_distance*std::exp(delta*.06F),2.F,1000.F);}
-(void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {[self ensureTargets:(NSUInteger)size.width height:(NSUInteger)size.height];}
-(void)drawInMTKView:(MTKView*)view { @autoreleasepool {
    auto drawable=view.currentDrawable;if(!drawable)return;[self ensureTargets:(NSUInteger)view.drawableSize.width height:(NSUInteger)view.drawableSize.height];
    simd_float3 eye=_target+(simd_float3){std::sin(_yaw)*std::cos(_pitch)*_distance,std::sin(_pitch)*_distance,std::cos(_yaw)*std::cos(_pitch)*_distance};
    Uniforms u{simd_mul(perspective(.7330383F,float(view.drawableSize.width/view.drawableSize.height),.1F,10000.F),look_at(eye,_target)),light_matrix(_scene.bounds_min,_scene.bounds_max),{light_direction.x,light_direction.y,light_direction.z,0},{eye.x,eye.y,eye.z,1},{_exposure,1.F/float(_quality.shadow_size),0,0}};
    if(!_scene.transparent_vertices.empty()) {
        auto sorted=sorted_transparent(_scene,eye);
        _transparent_vertices=[_device newBufferWithBytes:sorted.data() length:sorted.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];
    }
    id<MTLCommandBuffer> cb=[_queue commandBuffer];
    MTLRenderPassDescriptor* shadow_pass=[MTLRenderPassDescriptor renderPassDescriptor];
    shadow_pass.depthAttachment.texture=_shadow_map;shadow_pass.depthAttachment.loadAction=MTLLoadActionClear;shadow_pass.depthAttachment.storeAction=MTLStoreActionStore;shadow_pass.depthAttachment.clearDepth=1;
    id<MTLRenderCommandEncoder> shadow=[cb renderCommandEncoderWithDescriptor:shadow_pass];
    [shadow setRenderPipelineState:_shadow_pipeline];[shadow setDepthStencilState:_depth];[shadow setDepthBias:.0015F slopeScale:2.F clamp:.01F];
    [shadow setVertexBuffer:_vertices offset:0 atIndex:0];[shadow setVertexBytes:&u length:sizeof(u) atIndex:1];[shadow setFragmentTexture:_atlas atIndex:0];[shadow setFragmentSamplerState:_sampler atIndex:0];
    [shadow drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_scene.vertices.size()];[shadow endEncoding];
    MTLRenderPassDescriptor* pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.colorAttachments[0].texture=_hdr_msaa?:_hdr;pass.colorAttachments[0].resolveTexture=_hdr_msaa?_hdr:nil;pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=_hdr_msaa?MTLStoreActionMultisampleResolve:MTLStoreActionStore;pass.depthAttachment.texture=_scene_depth;pass.depthAttachment.loadAction=MTLLoadActionClear;pass.depthAttachment.storeAction=MTLStoreActionDontCare;pass.depthAttachment.clearDepth=1;
    id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];[e setRenderPipelineState:_background_pipeline];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e setRenderPipelineState:_pipeline];[e setDepthStencilState:_depth];[e setVertexBuffer:_vertices offset:0 atIndex:0];[e setVertexBytes:&u length:sizeof(u) atIndex:1];[e setFragmentTexture:_atlas atIndex:0];[e setFragmentTexture:_shadow_map atIndex:1];[e setFragmentSamplerState:_sampler atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_scene.vertices.size()];
    if(_transparent_vertices){[e setDepthStencilState:_transparent_depth];[e setVertexBuffer:_transparent_vertices offset:0 atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_scene.transparent_vertices.size()];}
    [e endEncoding];
    MTLRenderPassDescriptor* tone_pass=[MTLRenderPassDescriptor renderPassDescriptor];tone_pass.colorAttachments[0].texture=drawable.texture;tone_pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;tone_pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> tone=[cb renderCommandEncoderWithDescriptor:tone_pass];[tone setRenderPipelineState:_tone_pipeline];[tone setFragmentTexture:_hdr atIndex:0];[tone setFragmentBytes:&_exposure length:sizeof(_exposure) atIndex:0];[tone drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[tone endEncoding];[cb presentDrawable:drawable];[cb commit];
}}
@end

@interface ViewerView : MTKView
@property(nonatomic,strong) MetalRenderer* renderer;
@property NSPoint lastPoint;
@end
@implementation ViewerView
-(BOOL)acceptsFirstResponder{return YES;}
-(void)mouseDown:(NSEvent*)event{self.lastPoint=[self convertPoint:event.locationInWindow fromView:nil];}
-(void)mouseDragged:(NSEvent*)event{NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];[self.renderer orbitDX:p.x-self.lastPoint.x dy:p.y-self.lastPoint.y];self.lastPoint=p;}
-(void)scrollWheel:(NSEvent*)event{[self.renderer zoom:event.scrollingDeltaY];}
-(void)keyDown:(NSEvent*)event{if([event.characters isEqualToString:@"1"])[self.renderer selectBuilding:"minamo"];else if([event.characters isEqualToString:@"2"])[self.renderer selectBuilding:"gojo"];else if([event.characters isEqualToString:@"3"])[self.renderer selectBuilding:"shirakabe"];else [super keyDown:event];}
@end

static id<MTLRenderPipelineState> make_pipeline(id<MTLDevice> device,MTLPixelFormat format,NSUInteger samples) {NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:shader_source options:nil error:&error];if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"building_vertex"];pd.fragmentFunction=[library newFunctionWithName:@"building_fragment"];pd.colorAttachments[0].pixelFormat=format;pd.colorAttachments[0].blendingEnabled=YES;pd.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;pd.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;pd.rasterSampleCount=samples;auto state=[device newRenderPipelineStateWithDescriptor:pd error:&error];if(!state)throw std::runtime_error([[error localizedDescription] UTF8String]);return state;}
static id<MTLRenderPipelineState> make_shadow_pipeline(id<MTLDevice> device) {NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:shader_source options:nil error:&error];if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"shadow_vertex"];pd.fragmentFunction=[library newFunctionWithName:@"shadow_fragment"];pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;auto state=[device newRenderPipelineStateWithDescriptor:pd error:&error];if(!state)throw std::runtime_error([[error localizedDescription] UTF8String]);return state;}
static id<MTLRenderPipelineState> make_fullscreen_pipeline(id<MTLDevice> device,NSString* fragment,MTLPixelFormat format,NSUInteger samples=1) {NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:shader_source options:nil error:&error];if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"fullscreen_vertex"];pd.fragmentFunction=[library newFunctionWithName:fragment];pd.colorAttachments[0].pixelFormat=format;pd.rasterSampleCount=samples;auto state=[device newRenderPipelineStateWithDescriptor:pd error:&error];if(!state)throw std::runtime_error([[error localizedDescription] UTF8String]);return state;}

static void save_png(id<MTLTexture> texture,const fs::path& path) {const auto width=texture.width,height=texture.height,row=width*4;std::vector<std::uint8_t> bytes(row*height);[texture getBytes:bytes.data() bytesPerRow:row fromRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0];CGDataProviderRef provider=CGDataProviderCreateWithData(nullptr,bytes.data(),bytes.size(),nullptr);CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);const auto bitmap_info=static_cast<CGBitmapInfo>(static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst)|static_cast<std::uint32_t>(kCGBitmapByteOrder32Little));CGImageRef image=CGImageCreate(width,height,8,32,row,cs,bitmap_info,provider,nullptr,false,kCGRenderingIntentDefault);NSURL* url=[NSURL fileURLWithPath:@(path.string().c_str())];CGImageDestinationRef dest=CGImageDestinationCreateWithURL((__bridge CFURLRef)url,CFSTR("public.png"),1,nullptr);if(!provider||!cs||!image||!dest)throw std::runtime_error("failed to create PNG encoder: "+path.string());CGImageDestinationAddImage(dest,image,nullptr);if(!CGImageDestinationFinalize(dest))throw std::runtime_error("failed to write PNG: "+path.string());CFRelease(dest);CGImageRelease(image);CGColorSpaceRelease(cs);CGDataProviderRelease(provider);}

static double capture(const fs::path& root,const std::string& building,const std::string& lod,const std::string& view_name,const fs::path& output,NSUInteger width,NSUInteger height,const RenderQuality& quality,float exposure,float camera_scale) {
    const auto start=std::chrono::steady_clock::now();
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();
    if(!device)throw std::runtime_error("Metal device unavailable");
    auto scene=load_scene(root/building,lod);
    id<MTLTexture> atlas=load_atlas(device,scene,quality.texture_size);
    auto pipeline=make_pipeline(device,MTLPixelFormatRGBA16Float,quality.samples);
    auto background_pipeline=make_fullscreen_pipeline(device,@"background_fragment",MTLPixelFormatRGBA16Float,quality.samples);
    auto tone_pipeline=make_fullscreen_pipeline(device,@"tone_fragment",MTLPixelFormatBGRA8Unorm_sRGB);
    auto shadow_pipeline=make_shadow_pipeline(device);
    id<MTLBuffer> vertices=[device newBufferWithBytes:scene.vertices.data() length:scene.vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];
    MTLTextureDescriptor* cd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:width height:height mipmapped:NO];
    cd.usage=MTLTextureUsageRenderTarget;cd.storageMode=MTLStorageModeShared;
    id<MTLTexture> color=[device newTextureWithDescriptor:cd];
    MTLTextureDescriptor* hd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:width height:height mipmapped:NO];hd.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;hd.storageMode=MTLStorageModePrivate;
    id<MTLTexture> hdr=[device newTextureWithDescriptor:hd],multisample_color=nil;
    if(quality.samples>1){hd.textureType=MTLTextureType2DMultisample;hd.sampleCount=quality.samples;hd.usage=MTLTextureUsageRenderTarget;multisample_color=[device newTextureWithDescriptor:hd];}
    MTLTextureDescriptor* dd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:width height:height mipmapped:NO];
    if(quality.samples>1){dd.textureType=MTLTextureType2DMultisample;dd.sampleCount=quality.samples;}dd.usage=MTLTextureUsageRenderTarget;dd.storageMode=MTLStorageModePrivate;
    id<MTLTexture> depth=[device newTextureWithDescriptor:dd];
    MTLTextureDescriptor* shadow_descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:quality.shadow_size height:quality.shadow_size mipmapped:NO];
    shadow_descriptor.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;shadow_descriptor.storageMode=MTLStorageModePrivate;
    id<MTLTexture> shadow_map=[device newTextureWithDescriptor:shadow_descriptor];
    MTLRenderPassDescriptor* pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=multisample_color?:hdr;pass.colorAttachments[0].resolveTexture=multisample_color?hdr:nil;
    pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=multisample_color?MTLStoreActionMultisampleResolve:MTLStoreActionStore;
    pass.depthAttachment.texture=depth;pass.depthAttachment.loadAction=MTLLoadActionClear;pass.depthAttachment.storeAction=MTLStoreActionDontCare;pass.depthAttachment.clearDepth=1;
    MTLDepthStencilDescriptor* dsd=[MTLDepthStencilDescriptor new];dsd.depthCompareFunction=MTLCompareFunctionLess;dsd.depthWriteEnabled=YES;
    id<MTLDepthStencilState> depth_state=[device newDepthStencilStateWithDescriptor:dsd];
    dsd.depthWriteEnabled=NO;id<MTLDepthStencilState> transparent_depth=[device newDepthStencilStateWithDescriptor:dsd];
    MTLSamplerDescriptor* sd=[MTLSamplerDescriptor new];sd.minFilter=sd.magFilter=MTLSamplerMinMagFilterLinear;sd.mipFilter=MTLSamplerMipFilterLinear;sd.sAddressMode=sd.tAddressMode=MTLSamplerAddressModeRepeat;
    id<MTLSamplerState> sampler=[device newSamplerStateWithDescriptor:sd];
    auto camera=view_name=="front"?scene.front:scene.oblique;
    camera=fit_camera(camera,scene.bounds_min,scene.bounds_max,float(width)/float(height));
    camera.eye=camera.target+(camera.eye-camera.target)*camera_scale;
    auto sorted=sorted_transparent(scene,camera.eye);
    id<MTLBuffer> transparent=sorted.empty()?nil:[device newBufferWithBytes:sorted.data() length:sorted.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];
    Uniforms u{simd_mul(perspective(camera.fov,float(width)/float(height),camera.near_clip,10000.F),look_at(camera.eye,camera.target)),light_matrix(scene.bounds_min,scene.bounds_max),{light_direction.x,light_direction.y,light_direction.z,0},{camera.eye.x,camera.eye.y,camera.eye.z,1},{exposure,1.F/float(quality.shadow_size),0,0}};
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];
    MTLRenderPassDescriptor* shadow_pass=[MTLRenderPassDescriptor renderPassDescriptor];
    shadow_pass.depthAttachment.texture=shadow_map;shadow_pass.depthAttachment.loadAction=MTLLoadActionClear;shadow_pass.depthAttachment.storeAction=MTLStoreActionStore;shadow_pass.depthAttachment.clearDepth=1;
    id<MTLRenderCommandEncoder> shadow=[cb renderCommandEncoderWithDescriptor:shadow_pass];
    [shadow setRenderPipelineState:shadow_pipeline];[shadow setDepthStencilState:depth_state];[shadow setDepthBias:.0015F slopeScale:2.F clamp:.01F];[shadow setVertexBuffer:vertices offset:0 atIndex:0];[shadow setVertexBytes:&u length:sizeof(u) atIndex:1];[shadow setFragmentTexture:atlas atIndex:0];[shadow setFragmentSamplerState:sampler atIndex:0];[shadow drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene.vertices.size()];[shadow endEncoding];
    id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];
    [e setRenderPipelineState:background_pipeline];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e setRenderPipelineState:pipeline];[e setDepthStencilState:depth_state];[e setVertexBuffer:vertices offset:0 atIndex:0];[e setVertexBytes:&u length:sizeof(u) atIndex:1];[e setFragmentTexture:atlas atIndex:0];[e setFragmentTexture:shadow_map atIndex:1];[e setFragmentSamplerState:sampler atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene.vertices.size()];
    if(transparent){[e setDepthStencilState:transparent_depth];[e setVertexBuffer:transparent offset:0 atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene.transparent_vertices.size()];}
    [e endEncoding];
    MTLRenderPassDescriptor* tone_pass=[MTLRenderPassDescriptor renderPassDescriptor];tone_pass.colorAttachments[0].texture=color;tone_pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;tone_pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> tone=[cb renderCommandEncoderWithDescriptor:tone_pass];[tone setRenderPipelineState:tone_pipeline];[tone setFragmentTexture:hdr atIndex:0];[tone setFragmentBytes:&exposure length:sizeof(exposure) atIndex:0];[tone drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[tone endEncoding];[cb commit];[cb waitUntilCompleted];
    if(cb.status!=MTLCommandBufferStatusCompleted)throw std::runtime_error("Metal command failed");
    save_png(color,output);
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    const double gpu_ms=cb.GPUEndTime>cb.GPUStartTime?(cb.GPUEndTime-cb.GPUStartTime)*1000.0:-1.0;
    std::cout<<"backend=Metal\ndevice="<<[[device name] UTF8String]<<"\nbuilding="<<building<<"\nlod="<<lod<<"\nopaque_vertices="<<scene.vertices.size()<<"\ntransparent_vertices="<<scene.transparent_vertices.size()<<"\ntextures="<<scene.texture_paths.size()-1<<"\nquality="<<quality.name<<"\ntexture_size="<<quality.texture_size<<"\nmsaa_samples="<<quality.samples<<"\nalpha_source=premultiplied-bgra\nalpha_mask_filter=unpremultiply-lod-bias-smoothstep\ntransparent_order=back-to-front\nshadow_map="<<quality.shadow_size<<"\nhdr=RGBA16Float\ntone_map=ACES-fitted\nexposure="<<exposure<<"\ncamera_scale="<<camera_scale<<"\ngpu_ms="<<gpu_ms<<"\ncapture_ms="<<elapsed<<"\noutput="<<output<<"\n";
    return elapsed;
}

int main(int argc,const char* argv[]) {
    @autoreleasepool {
        try {
            fs::path root="out/mac-building-viewer/assets",output;
            std::string building="minamo",lod="near",view="oblique",quality_name="standard";
            NSUInteger width=960,height=540;
            float exposure=1.F,camera_scale=1.F;
            bool validate=false;
            for(int i=1;i<argc;++i) {
                std::string a=argv[i];
                auto need=[&](){if(i+1>=argc)throw std::runtime_error("missing value for "+a);return std::string(argv[++i]);};
                if(a=="--assets-root")root=need();
                else if(a=="--building")building=need();
                else if(a=="--lod")lod=need();
                else if(a=="--view")view=need();
                else if(a=="--capture")output=need();
                else if(a=="--width")width=std::stoul(need());
                else if(a=="--height")height=std::stoul(need());
                else if(a=="--quality")quality_name=need();
                else if(a=="--exposure")exposure=std::stof(need());
                else if(a=="--camera-scale")camera_scale=std::stof(need());
                else if(a=="--validate")validate=true;
                else if(a=="--help") {
                    std::cout<<"usage: metroplex_building_viewer [--assets-root DIR] [--building NAME] [--lod near|compact|far] [--quality draft|standard|high] [--exposure 0.25..4] [--camera-scale 0.65..2] [--capture FILE.png --view front|oblique --width N --height N] [--validate]\nknown exports: minamo, gojo, shirakabe; interactive: drag=orbit, wheel=zoom, 1=Minamo, 2=Gojo, 3=Shirakabe\n";
                    return 0;
                } else throw std::runtime_error("unknown option: "+a);
            }
            if(building.empty()||building=="."||building==".."||building.find('/')!=std::string::npos||building.find('\\')!=std::string::npos)throw std::runtime_error("building must be a single exported asset directory name");
            if(lod!="near"&&lod!="compact"&&lod!="far")throw std::runtime_error("LOD must be near, compact, or far");
            if(view!="front"&&view!="oblique")throw std::runtime_error("view must be front or oblique");
            if(width<16||height<16||width>16384||height>16384)throw std::runtime_error("capture dimensions must be between 16 and 16384");
            if(!std::isfinite(exposure)||exposure<.25F||exposure>4.F)throw std::runtime_error("exposure must be between 0.25 and 4");
            if(!std::isfinite(camera_scale)||camera_scale<.65F||camera_scale>2.F)throw std::runtime_error("camera scale must be between 0.65 and 2");
            const auto quality=render_quality(quality_name);
            if(validate) {
                auto s=load_scene(root/building,lod);
                std::cout<<"valid building="<<s.building<<" lod="<<lod
                    <<" opaque_triangles="<<s.vertices.size()/3
                    <<" transparent_triangles="<<s.transparent_vertices.size()/3
                    <<" textures="<<s.texture_paths.size()-1
                    <<" handedness=production-left-to-metal-right uv_u=production\n";
                return 0;
            }
            if(!output.empty()) {
                if(!output.parent_path().empty())fs::create_directories(output.parent_path());
                capture(root,building,lod,view,output,width,height,quality,exposure,camera_scale);
                return 0;
            }
            id<MTLDevice> device=MTLCreateSystemDefaultDevice();
            if(!device)throw std::runtime_error("Metal device unavailable");
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            NSRect frame=NSMakeRect(0,0,1280,800);
            NSWindow* window=[[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
            ViewerView* view_widget=[[ViewerView alloc] initWithFrame:frame device:device];
            view_widget.colorPixelFormat=MTLPixelFormatBGRA8Unorm_sRGB;
            view_widget.depthStencilPixelFormat=MTLPixelFormatInvalid;
            view_widget.sampleCount=1;
            view_widget.preferredFramesPerSecond=60;
            MetalRenderer* renderer=[[MetalRenderer alloc] initWithView:view_widget assetsRoot:root building:building lod:lod quality:quality exposure:exposure];
            view_widget.renderer=renderer;
            view_widget.delegate=renderer;
            window.contentView=view_widget;
            [window makeKeyAndOrderFront:nil];
            [window makeFirstResponder:view_widget];
            [NSApp activateIgnoringOtherApps:YES];
            [NSApp run];
            return 0;
        } catch(const std::exception& e) {
            std::cerr<<"error: "<<e.what()<<"\n";
            return 2;
        }
    }
}
