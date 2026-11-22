#if defined(METROPLEX_TERRAIN_MATERIAL_WRITE)
#define METROPLEX_VIRTUAL_MATERIAL_BAKE 1
#else
#define METROPLEX_VIRTUAL_MATERIAL_READ 1
#endif
#include "terrain.hlsl"
#if defined(METROPLEX_VIRTUAL_MATERIAL_BAKE)
cbuffer VirtualMaterialConstants:register(b5) {float4 virtualTile;float4 virtualHeight;};
PixelInput virtualBakeVS(VertexInput input) {
    PixelInput output=main(input);
    const float2 uv=(output.worldPosition.xz-virtualTile.xy)/virtualTile.z;
    const float depth=(virtualHeight.y-output.worldPosition.y)/max(.001f,virtualHeight.y-virtualHeight.x);
    output.position=float4(uv.x*2-1,1-uv.y*2,depth,1);return output;
}
struct VirtualOutput {float4 color:SV_Target0;float4 normal:SV_Target1;};
VirtualOutput virtualBakePS(PixelInput input) {
    mainPS(input);VirtualOutput o;o.color=terrainMaterialColor;o.normal=terrainMaterialNormal;
#if defined(METROPLEX_VIRTUAL_COMPACT)
    o.normal=float4(virtualEncodeNormal(normalize(o.normal.xyz)),o.normal.w,o.color.a);
#elif defined(METROPLEX_VIRTUAL_PACKED_NORMAL)
    o.normal.xyz=normalize(o.normal.xyz)*.5f+.5f;
#endif
    return o;
}
#else
float4 virtualReadPS(PixelInput input):SV_Target {return mainPS(input);}
struct VirtualFullscreen {float4 position:SV_POSITION;float2 uv:TEXCOORD0;};
VirtualFullscreen virtualFullscreenVS(uint id:SV_VertexID) {
    VirtualFullscreen o;o.uv=float2((id<<1)&2,id&2);
    o.position=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);return o;
}
struct VirtualOutput {float4 color:SV_Target0;float4 normal:SV_Target1;};
VirtualOutput virtualMipPS(VirtualFullscreen input) {
    VirtualOutput o;
    o.color=virtualColors.SampleLevel(roadTextureSampler,float3(input.uv,0),0);
    o.normal=virtualNormals.SampleLevel(roadTextureSampler,float3(input.uv,0),0);
#if defined(METROPLEX_VIRTUAL_COMPACT)
    // Filter decoded directions before re-encoding the next mip. Runtime
    // anisotropic oct interpolation remains a separately measured quality tradeoff.
    const int2 sourcePixel=int2(input.position.xy)*2;
    const float3 n00=virtualDecodeNormal(virtualNormals.Load(int4(sourcePixel,0,0)).xy);
    const float3 n10=virtualDecodeNormal(virtualNormals.Load(int4(sourcePixel+int2(1,0),0,0)).xy);
    const float3 n01=virtualDecodeNormal(virtualNormals.Load(int4(sourcePixel+int2(0,1),0,0)).xy);
    const float3 n11=virtualDecodeNormal(virtualNormals.Load(int4(sourcePixel+int2(1,1),0,0)).xy);
    const float3 normalSum=n00+n10+n01+n11;
    o.normal.xy=virtualEncodeNormal(length(normalSum)>.0001f ? normalize(normalSum) : float3(0,1,0));
#elif defined(METROPLEX_VIRTUAL_PACKED_NORMAL)
    o.normal.xyz=normalize(o.normal.xyz*2.0f-1.0f)*.5f+.5f;
#else
    o.normal.xyz=normalize(o.normal.xyz);
#endif
    return o;
}
#endif
