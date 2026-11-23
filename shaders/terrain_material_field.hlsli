#include "terrain_surface_contract.h"
ByteAddressBuffer terrainMaterialField : register(t6);

float4 terrainSurfaceWaterWeights(uint kind) {
    return float4(kind==0U ? 1.0f : 0.0f, kind==1U ? 1.0f : 0.0f,
        kind==2U ? 1.0f : 0.0f, kind==3U ? 1.0f : 0.0f);
}
uint terrainSurfaceWaterKind(float4 weights) {
    return terrain_surface_water_kind(weights.x,weights.y,weights.z,weights.w);
}

void decodeTerrainField(uint3 data, out float3 material, out float3 woodland,
    out float3 normal, out float bank) {
    const uint visual=data.x, type=(visual>>6U)&3U, cover=(visual>>3U)&7U;
    const float proximity=float(cover)/7.0f;
    material=float3(type!=0U?1.0f-proximity:0.0f,
        float(visual&7U)/7.0f,type!=0U?float(type):-float(cover+1U));
    woodland=type!=0U?0.0f.xxx:float3(cover==3U,cover==4U,cover==5U);
    const float nx=float(int(data.y<<16U)>>16)/32767.0f;
    const float nz=float(int(data.y)>>16)/32767.0f;
    normal=float3(nx,sqrt(saturate(1.0f-nx*nx-nz*nz)),nz);
    bank=asfloat(data.z);
}

float applyTerrainMaterialField(inout PixelInput input, float seaLevel, bool keepMacroGeometry) {
    const uint columns=terrainMaterialField.Load(16U);
    const uint rows=terrainMaterialField.Load(20U);
    if (columns<2U || rows<2U || input.waterDepth>=0.0f) return 0.0f;
    const float2 origin=asfloat(terrainMaterialField.Load2(0U));
    const float spacing=asfloat(terrainMaterialField.Load(8U));
    const float edgeBlend=asfloat(terrainMaterialField.Load(12U));
    const float2 grid=(input.worldPosition.xz-origin)/spacing;
    if (any(grid<0.0f) || any(grid>float2(columns-1U,rows-1U))) return 0.0f;
    const float2 edge=min(grid,float2(columns-1U,rows-1U)-grid)*spacing;
    const float blend=smoothstep(0.0f,edgeBlend,min(edge.x,edge.y));
    if (blend<=0.0f) return 0.0f;
    const uint2 cell=min(uint2(floor(grid)),uint2(columns-2U,rows-2U));
    const float2 f=grid-float2(cell);
    float3 material=0.0f.xxx,woodland=0.0f.xxx,normal=0.0f.xxx;
    float bank=0.0f, curvature=0.0f, validWeight=0.0f;
    float4 waterKinds=0.0f.xxxx;
    // Corners are classified wet or dry once, at 16 m. Interpolating that
    // binary flag draws the sea edge as a 16 m staircase. Shoreline cells of
    // an ocean are resolved below from the actual mesh height instead.
    uint wetOcean=0U, wetOther=0U, dryCorners=0U;
    [unroll] for (uint z=0U;z<2U;++z) [unroll] for (uint x=0U;x<2U;++x) {
        const float weight=(x==0U?1.0f-f.x:f.x)*(z==0U?1.0f-f.y:f.y);
        const uint address=(8U+((cell.y+z)*columns+cell.x+x)*3U)*4U;
        float3 m,w,n; float b;
        const uint3 data=terrainMaterialField.Load3(address);
        decodeTerrainField(data,m,w,n,b);
        const float valid=(data.x&0x100U)!=0U?1.0f:0.0f;
        const float coverWeight=weight*valid;
        material+=m*coverWeight;
        waterKinds+=terrainSurfaceWaterWeights((data.x>>6U)&3U)*coverWeight;
        woodland+=w*coverWeight;
        bank+=b*coverWeight;
        validWeight+=coverWeight;
        if (valid>0.0f) {
            const uint cornerType=(data.x>>6U)&3U;
            const bool wetCorner=cornerType!=0U && ((data.x>>3U)&7U)==0U;
            // A land corner with a shore-proximity marker (type set, proximity
            // above zero: the Japanese coast recipe) already carries a gradual
            // beach; only unmarked dry corners (type 0) are resolved here.
            if (wetCorner) { if (cornerType==1U) ++wetOcean; else ++wetOther; }
            else if (cornerType==0U) ++dryCorners;
            else ++wetOther;
        }
        curvature+=m.y*weight;
        normal+=n*weight;
    }
    // Normals and curvature are sampled from the continuous heightfield even
    // outside the finite authored atlas. Land cover and banks require valid
    // semantic samples, fading to the original mesh across a mixed cell.
    // Japan keeps the macro curvature and normal of its meshes: the field samples a 16 m baseline.
    if (!keepMacroGeometry) input.materialAux.y=lerp(input.materialAux.y,curvature,blend);
    const float coverBlend=blend*validWeight;
    if (validWeight>0.0f) {
        const float inverseValid=1.0f/validWeight;
        // Continuous membership, discrete winner: Ocean + River never makes Lake.
        input.waterKindWeights=lerp(input.waterKindWeights,
            waterKinds*inverseValid,coverBlend);
        input.materialAux.xz=lerp(input.materialAux.xz,
            material.xz*inverseValid,coverBlend);
        input.woodlandWeights=lerp(input.woodlandWeights,
            woodland*inverseValid,coverBlend);
        // Japan carries no planar bank distance in the field (it would read as shore everywhere);
        // its meshes classify shores from real water probes.
        if (!keepMacroGeometry) input.shoreDistance=lerp(input.shoreDistance,
            max(0.0f,bank*inverseValid),coverBlend);
        if (wetOcean>0U && wetOther==0U && dryCorners>0U) {
            const float aboveWater=input.worldPosition.y-seaLevel;
            const float underwater=1.0f-smoothstep(-.02f,.02f,aboveWater);
            const float deep=smoothstep(-.05f,-.40f,aboveWater);
            // Seabed (ocean type) below the waterline, ordinary beach above.
            input.waterKindWeights=lerp(terrainSurfaceWaterWeights(0U),terrainSurfaceWaterWeights(1U),underwater);
            input.materialAux.x=lerp(min(input.materialAux.x,.55f),1.0f,deep);
        }
    }
    if (!keepMacroGeometry) input.worldNormal=normalize(lerp(input.worldNormal,normalize(normal),blend));
    return blend;
}
