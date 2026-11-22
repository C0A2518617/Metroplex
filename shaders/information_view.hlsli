#ifndef METROPLEX_INFORMATION_VIEW
#define METROPLEX_INFORMATION_VIEW
ByteAddressBuffer informationRegions : register(t4);
cbuffer InformationViewConstants : register(b4) {
    uint informationRegionsEnabled;
    uint informationDrawMode; // 0 ordinary, 1 building, 2 terrain, 3 overview
    float informationOpacity; // player multiplier, .25-1.5 (1 = designed strength)
};
// How far the rest of the city fades behind an info view.
float informationBackdropAmount(float strength) { return saturate(strength*informationOpacity); }
uint informationCellHash(uint2 key) {
    uint h=key.x*0x9e3779b9U^key.y*0x85ebca6bU;
    h^=h>>16U;h*=0x7feb352dU;h^=h>>15U;
    return h;
}
uint4 informationCell(int2 coordinate,uint4 header,out float4 average) {
    average=0;
    if(header.x==0xFFFFFFFFU) return 0;
    uint slot=informationCellHash(asuint(coordinate))&header.x;
    const uint maxProbes=min(header.x,65535U);
    [loop] for(uint probe=0;probe<=maxProbes;++probe) {
        const uint address=header.y+slot*32U;
        const uint4 entry=informationRegions.Load4(address);
        if(entry.w==0U) return 0;
        if(all(entry.xy==asuint(coordinate))) {
            average=asfloat(informationRegions.Load4(address+16U));
            return entry;
        }
        slot=(slot+1U)&header.x;
    }
    return 0;
}
float4 informationColor(float2 worldXZ,bool ground,bool aggregate) {
    if(informationRegionsEnabled==0U||informationDrawMode==0U) return 0;
    const uint4 header=informationRegions.Load4(0U);
    const int2 cell=int2(floor(worldXZ/64.0f));
    float4 average;
    const uint4 entry=informationCell(cell,header,average);
    if(aggregate) {
        if(entry.w!=0U) return average;
        // Coarse overview footprints can cross their source parcel cells.
        // Neighbour cells retain their aggregate colour without a view radius.
        float4 sum=0;float count=0;
        [unroll] for(int z=-1;z<=1;++z) [unroll] for(int x=-1;x<=1;++x) {
            float4 value;const uint4 adjacent=informationCell(cell+int2(x,z),header,value);
            if(adjacent.w!=0U) {sum+=value;count+=1;}
        }
        return count>0 ? sum/count : 0;
    }
    float4 selected=0;float closest=1.e30f;
    [loop] for(uint i=0;i<entry.w;++i) {
        const uint index=informationRegions.Load(header.z+(entry.z+i)*4U);
        const uint address=header.w+index*48U;
        const float4 bounds=asfloat(informationRegions.Load4(address));
        const float4 rotationRG=asfloat(informationRegions.Load4(address+16U));
        const float4 BA=asfloat(informationRegions.Load4(address+32U));
        const float2 delta=worldXZ-bounds.xy;
        const float2 local=float2(dot(delta,rotationRG.xy),
            dot(delta,float2(-rotationRG.y,rotationRG.x)));
        const float2 extent=max(.01f.xx,bounds.zw+(ground ? -.12f : 1.0f));
        const float score=max(abs(local.x)/extent.x,abs(local.y)/extent.y);
        if(score<=1.0f && score<closest) {
            closest=score;selected=float4(rotationRG.zw,BA.xy);
        }
    }
    return selected;
}
float3 applyInformationColor(float3 original,float3 worldPosition,float3 normal,
    float3 sunlight,bool ground,bool aggregate) {
    const float4 value=informationColor(worldPosition.xz,ground,aggregate);
    const float alpha=saturate(value.a*(ground ? .58f : 1.0f)*informationOpacity);
    const float shading=.42f+saturate(normal.y*.5f+.5f)*.25f+
        saturate(dot(normal,normalize(sunlight)))*.40f;
    return lerp(original,value.rgb*shading,alpha);
}
#endif
