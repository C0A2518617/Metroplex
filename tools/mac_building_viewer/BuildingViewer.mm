#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include <simd/simd.h>
#include <algorithm>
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
struct Vertex { float4 position; float4 normal; float4 color; float2 uv; uint texture_slice; float emission; float alpha; float alpha_cutoff; };
struct Uniforms { float4x4 mvp; float4 light_direction; };
struct Varying { float4 position [[position]]; float3 normal; float4 color; float2 uv; uint texture_slice [[flat]]; float emission; float alpha; float alpha_cutoff; };
vertex Varying building_vertex(uint id [[vertex_id]], constant Vertex* vertices [[buffer(0)]], constant Uniforms& uniforms [[buffer(1)]]) {
    Vertex v=vertices[id]; Varying o; o.position=uniforms.mvp*v.position; o.normal=v.normal.xyz; o.color=v.color; o.uv=v.uv; o.texture_slice=v.texture_slice; o.emission=v.emission; o.alpha=v.alpha; o.alpha_cutoff=v.alpha_cutoff; return o;
}
fragment float4 building_fragment(Varying in [[stage_in]], texture2d_array<float> atlas [[texture(0)]], sampler texture_sampler [[sampler(0)]]) {
    float4 sampled=in.texture_slice ? atlas.sample(texture_sampler,in.uv,in.texture_slice) : float4(1.0);
    if(in.alpha_cutoff>=0.0 && sampled.a<in.alpha_cutoff) discard_fragment();
    float4 albedo=in.color*sampled;
    float diffuse=max(dot(normalize(in.normal),normalize(-float3(0.35,-0.8,0.45))),0.0);
    float3 linear=albedo.rgb*(0.30+0.85*diffuse)+albedo.rgb*in.emission;
    return float4(linear,sampled.a*in.alpha);
}
)METAL";

struct GPUVertex {
    simd_float4 position, normal, color;
    simd_float2 uv;
    std::uint32_t texture_slice;
    float emission, alpha, alpha_cutoff;
};
static_assert(sizeof(GPUVertex)==80);
struct Uniforms { simd_float4x4 mvp; simd_float4 light_direction; };

struct RawVertex {
    simd_float3 position{};
    simd_float4 color{};
    std::uint32_t profile=0, flags=0;
    simd_float2 uv{};
    std::uint32_t asset=0;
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
    for(auto& v:raw){float px,py,pz,cr,cg,cb,ca,u,w;if(!(input>>px>>py>>pz>>cr>>cg>>cb>>ca>>v.profile>>v.flags>>u>>w>>v.asset))throw std::runtime_error("truncated mesh vertices");v.position={-px,py,pz};v.color={cr,cg,cb,ca};v.uv={u,w};}
    std::vector<std::uint32_t> indices(index_count);for(auto& i:indices)if(!(input>>i)||i>=raw.size())throw std::runtime_error("invalid mesh index");
    fs::path manifest_path([contract[@"texture_manifest"] UTF8String]);if(manifest_path.is_relative())manifest_path=asset_dir/manifest_path;std::ifstream manifest(manifest_path);if(!manifest)throw std::runtime_error("missing texture manifest: "+manifest_path.string());
    std::vector<std::string> names;for(std::string line;std::getline(manifest,line);)if(line.starts_with("texture|")){std::vector<std::string> p;std::stringstream s(line);for(std::string x;std::getline(s,x,'|');)p.push_back(x);if(p.size()>3)names.push_back(p[3]);}
    std::set<std::uint32_t> used;for(const auto& v:raw)if(auto t=texture_index(v))used.insert(t);
    std::map<std::uint32_t,std::uint32_t> slices;scene.texture_paths.push_back("");
    fs::path source_root([contract[@"texture_source_root"] UTF8String]);if(source_root.is_relative())source_root=asset_dir/source_root;
    for(auto original:used){if(original>names.size())throw std::runtime_error("texture slice outside manifest");const auto& name=names[original-1];auto path=asset_dir/"texture-cache"/name;if(!fs::exists(path))path=source_root/name;if(!fs::exists(path))throw std::runtime_error("missing texture: "+path.string());std::ifstream f(path,std::ios::binary);std::string first(64,'\0');f.read(first.data(),64);if(first.starts_with("version https://git-lfs"))throw std::runtime_error("texture is an LFS pointer: "+path.string());slices[original]=(std::uint32_t)scene.texture_paths.size();scene.texture_paths.push_back(path.string());}
    bool first=true;
    for(std::size_t t=0;t<indices.size();t+=3){const auto& a=raw[indices[t]];if(!visible(a))continue;const auto& b=raw[indices[t+1]];const auto& c=raw[indices[t+2]];auto n=-simd_normalize(simd_cross(b.position-a.position,c.position-a.position));if(!std::isfinite(n.x))n={0,1,0};const bool glass=(a.asset&0x40000080U)==0x40000080U;auto& destination=glass?scene.transparent_vertices:scene.vertices;for(const auto index:{indices[t],indices[t+1],indices[t+2]}){const auto& v=raw[index];GPUVertex out;out.position={v.position.x,v.position.y,v.position.z,1};out.normal={n.x,n.y,n.z,0};out.color=glass?(simd_float4){.04F,.055F,.065F,1.F}:v.color;out.color.w=1.F;out.uv={v.uv.x,1.F-v.uv.y};auto original=texture_index(v);out.texture_slice=original?slices.at(original):0;out.emission=glass?0.F:emission(v);out.alpha=glass?.62F:1.F;out.alpha_cutoff=(original&&(v.asset&1U)&&!glass)?float((v.asset>>8U)&255U)/255.F:-1.F;destination.push_back(out);if(first){scene.bounds_min=scene.bounds_max=v.position;first=false;}else{scene.bounds_min=simd_min(scene.bounds_min,v.position);scene.bounds_max=simd_max(scene.bounds_max,v.position);}}}
    NSData* camera_data=[NSData dataWithContentsOfFile:@((asset_dir/"cameras.json").string().c_str())];NSError* error=nil;NSArray* cameras=[NSJSONSerialization JSONObjectWithData:camera_data options:0 error:&error];if(error||![cameras isKindOfClass:[NSArray class]])throw std::runtime_error("invalid cameras.json");bool has_front=false,has_oblique=false;for(NSDictionary* c in cameras){NSString* name=c[@"name"];if([name isEqualToString:@"front"]){scene.front=camera_from_record(c);has_front=true;}if([name isEqualToString:@"near"]){scene.oblique=camera_from_record(c);has_oblique=true;}}if(!has_front||!has_oblique)throw std::runtime_error("cameras.json must contain front and near cameras");
    if(scene.vertices.empty())throw std::runtime_error("mesh contains no visible opaque triangles");return scene;
}

static simd_float4x4 columns(simd_float4 a,simd_float4 b,simd_float4 c,simd_float4 d){simd_float4x4 m;m.columns[0]=a;m.columns[1]=b;m.columns[2]=c;m.columns[3]=d;return m;}
static simd_float4x4 perspective(float fovy,float aspect,float near_z,float far_z){const float y=1.F/std::tan(fovy*.5F),x=y/aspect,z=far_z/(near_z-far_z);return columns((simd_float4){x,0,0,0},(simd_float4){0,y,0,0},(simd_float4){0,0,z,-1},(simd_float4){0,0,z*near_z,0});}
static simd_float4x4 look_at(simd_float3 eye,simd_float3 target){auto z=simd_normalize(eye-target),x=simd_normalize(simd_cross((simd_float3){0,1,0},z)),y=simd_cross(z,x);return columns((simd_float4){x.x,y.x,z.x,0},(simd_float4){x.y,y.y,z.y,0},(simd_float4){x.z,y.z,z.z,0},(simd_float4){-simd_dot(x,eye),-simd_dot(y,eye),-simd_dot(z,eye),1});}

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

static id<MTLTexture> load_atlas(id<MTLDevice> device,const LoadedScene& scene) {
    constexpr NSUInteger size=512;MTLTextureDescriptor* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:size height:size mipmapped:YES];d.textureType=MTLTextureType2DArray;d.arrayLength=scene.texture_paths.size();d.storageMode=MTLStorageModeShared;d.usage=MTLTextureUsageShaderRead;id<MTLTexture> atlas=[device newTextureWithDescriptor:d];
    std::vector<std::uint8_t> pixels(size*size*4,255);MTLRegion region=MTLRegionMake2D(0,0,size,size);[atlas replaceRegion:region mipmapLevel:0 slice:0 withBytes:pixels.data() bytesPerRow:size*4 bytesPerImage:pixels.size()];
    CGColorSpaceRef srgb=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    for(NSUInteger slice=1;slice<scene.texture_paths.size();++slice){NSURL* url=[NSURL fileURLWithPath:@(scene.texture_paths[slice].c_str())];CGImageSourceRef source=CGImageSourceCreateWithURL((__bridge CFURLRef)url,nullptr);if(!source)throw std::runtime_error("cannot decode texture: "+scene.texture_paths[slice]);CGImageRef image=CGImageSourceCreateImageAtIndex(source,0,nullptr);CFRelease(source);if(!image)throw std::runtime_error("cannot decode image pixels: "+scene.texture_paths[slice]);std::fill(pixels.begin(),pixels.end(),0);const auto bitmap_info=static_cast<CGBitmapInfo>(static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst)|static_cast<std::uint32_t>(kCGBitmapByteOrder32Little));CGContextRef context=CGBitmapContextCreate(pixels.data(),size,size,8,size*4,srgb,bitmap_info);if(!context)throw std::runtime_error("cannot create texture decode context");CGContextTranslateCTM(context,0,size);CGContextScaleCTM(context,1,-1);CGContextDrawImage(context,CGRectMake(0,0,size,size),image);CGContextRelease(context);CGImageRelease(image);[atlas replaceRegion:region mipmapLevel:0 slice:slice withBytes:pixels.data() bytesPerRow:size*4 bytesPerImage:pixels.size()];}
    CGColorSpaceRelease(srgb);id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> commands=[queue commandBuffer];id<MTLBlitCommandEncoder> blit=[commands blitCommandEncoder];[blit generateMipmapsForTexture:atlas];[blit endEncoding];[commands commit];[commands waitUntilCompleted];if(commands.status!=MTLCommandBufferStatusCompleted)throw std::runtime_error("failed to generate texture mipmaps");return atlas;
}

@interface MetalRenderer : NSObject<MTKViewDelegate>
-(instancetype)initWithView:(MTKView*)view assetsRoot:(fs::path)root building:(std::string)building lod:(std::string)lod;
-(void)selectBuilding:(const std::string&)building;
-(void)orbitDX:(float)dx dy:(float)dy;
-(void)zoom:(float)delta;
@end

@implementation MetalRenderer { MTKView* _view; id<MTLDevice> _device; id<MTLCommandQueue> _queue; id<MTLRenderPipelineState> _pipeline; id<MTLDepthStencilState> _depth,_transparent_depth; id<MTLSamplerState> _sampler; id<MTLBuffer> _vertices,_transparent_vertices; id<MTLTexture> _atlas; fs::path _root; std::string _building,_lod; LoadedScene _scene; float _yaw,_pitch,_distance; simd_float3 _target; }
-(instancetype)initWithView:(MTKView*)view assetsRoot:(fs::path)root building:(std::string)building lod:(std::string)lod { if((self=[super init])){_view=view;_device=view.device;_queue=[_device newCommandQueue];NSError* error=nil;id<MTLLibrary> library=[_device newLibraryWithSource:shader_source options:nil error:&error];if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"building_vertex"];pd.fragmentFunction=[library newFunctionWithName:@"building_fragment"];pd.colorAttachments[0].pixelFormat=view.colorPixelFormat;pd.colorAttachments[0].blendingEnabled=YES;pd.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;pd.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;pd.rasterSampleCount=view.sampleCount;_pipeline=[_device newRenderPipelineStateWithDescriptor:pd error:&error];if(!_pipeline)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLDepthStencilDescriptor* dd=[MTLDepthStencilDescriptor new];dd.depthCompareFunction=MTLCompareFunctionLess;dd.depthWriteEnabled=YES;_depth=[_device newDepthStencilStateWithDescriptor:dd];dd.depthWriteEnabled=NO;_transparent_depth=[_device newDepthStencilStateWithDescriptor:dd];MTLSamplerDescriptor* sd=[MTLSamplerDescriptor new];sd.minFilter=MTLSamplerMinMagFilterLinear;sd.magFilter=MTLSamplerMinMagFilterLinear;sd.mipFilter=MTLSamplerMipFilterLinear;sd.sAddressMode=MTLSamplerAddressModeRepeat;sd.tAddressMode=MTLSamplerAddressModeRepeat;_sampler=[_device newSamplerStateWithDescriptor:sd];_root=root;_lod=lod;[self selectBuilding:building];}return self; }
-(void)selectBuilding:(const std::string&)building {_building=building;_scene=load_scene(_root/building,_lod);_vertices=[_device newBufferWithBytes:_scene.vertices.data() length:_scene.vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];_transparent_vertices=_scene.transparent_vertices.empty()?nil:[_device newBufferWithBytes:_scene.transparent_vertices.data() length:_scene.transparent_vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];_atlas=load_atlas(_device,_scene);_target=(_scene.bounds_min+_scene.bounds_max)*.5F;auto offset=_scene.oblique.eye-_scene.oblique.target;_distance=simd_length(offset);_yaw=std::atan2(offset.x,offset.z);_pitch=std::asin(std::clamp(offset.y/_distance,-1.F,1.F));_view.window.title=[NSString stringWithFormat:@"Metroplex Viewer — %s rev4 (%s)",building.c_str(),_lod.c_str()];}
-(void)orbitDX:(float)dx dy:(float)dy {_yaw-=dx*.008F;_pitch=std::clamp(_pitch+dy*.008F,-1.45F,1.45F);}
-(void)zoom:(float)delta {_distance=std::clamp(_distance*std::exp(delta*.06F),2.F,1000.F);}
-(void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {}
-(void)drawInMTKView:(MTKView*)view { @autoreleasepool {auto drawable=view.currentDrawable;auto pass=view.currentRenderPassDescriptor;if(!drawable||!pass)return;simd_float3 eye=_target+(simd_float3){std::sin(_yaw)*std::cos(_pitch)*_distance,std::sin(_pitch)*_distance,std::cos(_yaw)*std::cos(_pitch)*_distance};Uniforms u{simd_mul(perspective(.7330383F,float(view.drawableSize.width/view.drawableSize.height),.1F,10000.F),look_at(eye,_target)),{.35F,-.8F,.45F,0}};id<MTLCommandBuffer> cb=[_queue commandBuffer];id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];[e setRenderPipelineState:_pipeline];[e setDepthStencilState:_depth];[e setVertexBuffer:_vertices offset:0 atIndex:0];[e setVertexBytes:&u length:sizeof(u) atIndex:1];[e setFragmentTexture:_atlas atIndex:0];[e setFragmentSamplerState:_sampler atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_scene.vertices.size()];if(_transparent_vertices){[e setDepthStencilState:_transparent_depth];[e setVertexBuffer:_transparent_vertices offset:0 atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_scene.transparent_vertices.size()];}[e endEncoding];[cb presentDrawable:drawable];[cb commit];}}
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
-(void)keyDown:(NSEvent*)event{if([event.characters isEqualToString:@"1"])[self.renderer selectBuilding:"minamo"];else if([event.characters isEqualToString:@"2"])[self.renderer selectBuilding:"gojo"];else [super keyDown:event];}
@end

static id<MTLRenderPipelineState> make_pipeline(id<MTLDevice> device,MTLPixelFormat format,NSUInteger samples) {NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:shader_source options:nil error:&error];if(!library)throw std::runtime_error([[error localizedDescription] UTF8String]);MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"building_vertex"];pd.fragmentFunction=[library newFunctionWithName:@"building_fragment"];pd.colorAttachments[0].pixelFormat=format;pd.colorAttachments[0].blendingEnabled=YES;pd.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;pd.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;pd.rasterSampleCount=samples;auto state=[device newRenderPipelineStateWithDescriptor:pd error:&error];if(!state)throw std::runtime_error([[error localizedDescription] UTF8String]);return state;}

static void save_png(id<MTLTexture> texture,const fs::path& path) {const auto width=texture.width,height=texture.height,row=width*4;std::vector<std::uint8_t> bytes(row*height);[texture getBytes:bytes.data() bytesPerRow:row fromRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0];CGDataProviderRef provider=CGDataProviderCreateWithData(nullptr,bytes.data(),bytes.size(),nullptr);CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);const auto bitmap_info=static_cast<CGBitmapInfo>(static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst)|static_cast<std::uint32_t>(kCGBitmapByteOrder32Little));CGImageRef image=CGImageCreate(width,height,8,32,row,cs,bitmap_info,provider,nullptr,false,kCGRenderingIntentDefault);NSURL* url=[NSURL fileURLWithPath:@(path.string().c_str())];CGImageDestinationRef dest=CGImageDestinationCreateWithURL((__bridge CFURLRef)url,CFSTR("public.png"),1,nullptr);if(!provider||!cs||!image||!dest)throw std::runtime_error("failed to create PNG encoder: "+path.string());CGImageDestinationAddImage(dest,image,nullptr);if(!CGImageDestinationFinalize(dest))throw std::runtime_error("failed to write PNG: "+path.string());CFRelease(dest);CGImageRelease(image);CGColorSpaceRelease(cs);CGDataProviderRelease(provider);}

static double capture(const fs::path& root,const std::string& building,const std::string& lod,const std::string& view_name,const fs::path& output,NSUInteger width,NSUInteger height) {
    const auto start=std::chrono::steady_clock::now();
    constexpr NSUInteger samples=4;
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();
    if(!device)throw std::runtime_error("Metal device unavailable");
    auto scene=load_scene(root/building,lod);
    id<MTLTexture> atlas=load_atlas(device,scene);
    auto pipeline=make_pipeline(device,MTLPixelFormatBGRA8Unorm_sRGB,samples);
    id<MTLBuffer> vertices=[device newBufferWithBytes:scene.vertices.data() length:scene.vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];
    id<MTLBuffer> transparent=scene.transparent_vertices.empty()?nil:[device newBufferWithBytes:scene.transparent_vertices.data() length:scene.transparent_vertices.size()*sizeof(GPUVertex) options:MTLResourceStorageModeShared];
    MTLTextureDescriptor* cd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:width height:height mipmapped:NO];
    cd.usage=MTLTextureUsageRenderTarget;cd.storageMode=MTLStorageModeShared;
    id<MTLTexture> color=[device newTextureWithDescriptor:cd];
    cd.textureType=MTLTextureType2DMultisample;cd.sampleCount=samples;cd.storageMode=MTLStorageModePrivate;
    id<MTLTexture> multisample_color=[device newTextureWithDescriptor:cd];
    MTLTextureDescriptor* dd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:width height:height mipmapped:NO];
    dd.textureType=MTLTextureType2DMultisample;dd.sampleCount=samples;dd.usage=MTLTextureUsageRenderTarget;dd.storageMode=MTLStorageModePrivate;
    id<MTLTexture> depth=[device newTextureWithDescriptor:dd];
    MTLRenderPassDescriptor* pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=multisample_color;pass.colorAttachments[0].resolveTexture=color;
    pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionMultisampleResolve;pass.colorAttachments[0].clearColor=MTLClearColorMake(.16,.20,.23,1);
    pass.depthAttachment.texture=depth;pass.depthAttachment.loadAction=MTLLoadActionClear;pass.depthAttachment.storeAction=MTLStoreActionDontCare;pass.depthAttachment.clearDepth=1;
    MTLDepthStencilDescriptor* dsd=[MTLDepthStencilDescriptor new];dsd.depthCompareFunction=MTLCompareFunctionLess;dsd.depthWriteEnabled=YES;
    id<MTLDepthStencilState> depth_state=[device newDepthStencilStateWithDescriptor:dsd];
    dsd.depthWriteEnabled=NO;id<MTLDepthStencilState> transparent_depth=[device newDepthStencilStateWithDescriptor:dsd];
    MTLSamplerDescriptor* sd=[MTLSamplerDescriptor new];sd.minFilter=sd.magFilter=MTLSamplerMinMagFilterLinear;sd.mipFilter=MTLSamplerMipFilterLinear;sd.sAddressMode=sd.tAddressMode=MTLSamplerAddressModeRepeat;
    id<MTLSamplerState> sampler=[device newSamplerStateWithDescriptor:sd];
    auto camera=view_name=="front"?scene.front:scene.oblique;
    camera=fit_camera(camera,scene.bounds_min,scene.bounds_max,float(width)/float(height));
    Uniforms u{simd_mul(perspective(camera.fov,float(width)/float(height),camera.near_clip,10000.F),look_at(camera.eye,camera.target)),{.35F,-.8F,.45F,0}};
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];
    [e setRenderPipelineState:pipeline];[e setDepthStencilState:depth_state];[e setVertexBuffer:vertices offset:0 atIndex:0];[e setVertexBytes:&u length:sizeof(u) atIndex:1];[e setFragmentTexture:atlas atIndex:0];[e setFragmentSamplerState:sampler atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene.vertices.size()];
    if(transparent){[e setDepthStencilState:transparent_depth];[e setVertexBuffer:transparent offset:0 atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:scene.transparent_vertices.size()];}
    [e endEncoding];[cb commit];[cb waitUntilCompleted];
    if(cb.status!=MTLCommandBufferStatusCompleted)throw std::runtime_error("Metal command failed");
    save_png(color,output);
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"backend=Metal\ndevice="<<[[device name] UTF8String]<<"\nbuilding="<<building<<"\nlod="<<lod<<"\nopaque_vertices="<<scene.vertices.size()<<"\ntransparent_vertices="<<scene.transparent_vertices.size()<<"\ntextures="<<scene.texture_paths.size()-1<<"\nmsaa_samples="<<samples<<"\ncapture_ms="<<elapsed<<"\noutput="<<output<<"\n";
    return elapsed;
}

int main(int argc,const char* argv[]) {
    @autoreleasepool {
        try {
            fs::path root="out/mac-building-viewer/assets",output;
            std::string building="minamo",lod="near",view="oblique";
            NSUInteger width=960,height=540;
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
                else if(a=="--validate")validate=true;
                else if(a=="--help") {
                    std::cout<<"usage: metroplex_building_viewer [--assets-root DIR] [--building minamo|gojo] [--lod near|compact|far] [--capture FILE.png --view front|oblique --width N --height N] [--validate]\ninteractive: drag=orbit, wheel=zoom, 1=Minamo, 2=Gojo\n";
                    return 0;
                } else throw std::runtime_error("unknown option: "+a);
            }
            if(building!="minamo"&&building!="gojo")throw std::runtime_error("building must be minamo or gojo");
            if(lod!="near"&&lod!="compact"&&lod!="far")throw std::runtime_error("LOD must be near, compact, or far");
            if(view!="front"&&view!="oblique")throw std::runtime_error("view must be front or oblique");
            if(width<16||height<16||width>16384||height>16384)throw std::runtime_error("capture dimensions must be between 16 and 16384");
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
                capture(root,building,lod,view,output,width,height);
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
            view_widget.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
            view_widget.sampleCount=4;
            view_widget.clearColor=MTLClearColorMake(.16,.20,.23,1);
            view_widget.preferredFramesPerSecond=60;
            MetalRenderer* renderer=[[MetalRenderer alloc] initWithView:view_widget assetsRoot:root building:building lod:lod];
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
