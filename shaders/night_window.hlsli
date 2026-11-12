#ifndef METROPLEX_NIGHT_WINDOW
#define METROPLEX_NIGHT_WINDOW
// Shared close/aerial room response. Colours are linear-light equivalents of
// #ffb35a--#ff8a2a, #fff4e0, #cfe4ff, pale fluorescent green, #6aa8ff,
// and occasional pink/violet. No branded artwork or external texture needed.
float3 nightRoomTint(uint use, uint room) {
    const float r=float((room>>16U)&65535U)/65535.0f;
    const float warm=use==0U ? .64f : use==1U ? .27f : use==3U ? .15f : .32f;
    const float white=use==0U ? .84f : use==1U ? .55f : use==3U ? .72f : .65f;
    const float cool=use==0U ? .93f : use==1U ? .75f : use==3U ? .90f : .87f;
    return r<warm ? lerp(float3(1,.254f,.023f),float3(1,.451f,.102f),r/warm) :
        r<white ? float3(1,.905f,.745f) : r<cool ? float3(.624f,.776f,1) :
        r<.965f ? float3(.62f,1,.68f) : r<.988f ? float3(.145f,.392f,1) :
        r<.995f ? float3(1,.27f,.62f) : float3(.55f,.30f,1);
}
float3 nightRoomMeanTint(uint use) {
    return use==0U ? float3(.9309f,.5238f,.3351f) :
        use==1U ? float3(.8212f,.7312f,.6040f) :
        use==3U ? float3(.8857f,.7858f,.6906f) : float3(.8593f,.6896f,.5828f);
}
float nightRoomChance(uint use) {
    const float rate=use==0U ? .62f : use==1U ? .68f : use==3U ? .64f : .55f;
    // About 30% of rooms at the onset of twilight. Grow toward the existing
    // per-use night occupancy; full night colours and rates are unchanged.
    const float evening=lerp(.30f,rate,smoothstep(.08f,.70f,nightFactor));
    return saturate(lerp(.08f,evening,smoothstep(0.0f,.08f,nightFactor))*nightNearDensity(use));
}
float nightRoomDetail(float2 uv,float3 worldPosition) {
    const float footprint=max(length(ddx(uv)),length(ddy(uv)));
    return (1-smoothstep(.06f,.30f,footprint)) *
        (1-smoothstep(180.0f,420.0f,length(worldPosition.xz-cameraOriginXZ)));
}
void nightRoomAppearance(float2 uv,float3 worldPosition,uint use,uint room,out float schedule,out float3 tint) {
    const float detail=nightRoomDetail(uv,worldPosition);
    const float chance=nightRoomChance(use);
    [branch] if (detail<.001f) {
        schedule=chance*1.05f;
        tint=nightRoomMeanTint(use);
        return;
    }
    uint brightnessHash=room^0xa511e9b3U;
    brightnessHash=(brightnessHash^(brightnessHash>>16U))*0x7feb352dU;
    brightnessHash=(brightnessHash^(brightnessHash>>15U))*0x846ca68bU;
    const float brightness=lerp(.75f,1.35f,float((brightnessHash^(brightnessHash>>16U))&255U)/255.0f);
    schedule=lerp(chance*1.05f,step(float(room&65535U)/65535.0f,chance)*brightness,detail);
    // Average lit colour and occupancy before windows become sub-pixel.
    tint=lerp(nightRoomMeanTint(use),nightRoomTint(use,room),detail);
}

// Texture replacement seam: replace this function's body with the future
// window_room atlas sample (512-square source, cover crop, SampleGrad/mips).
// Input coordinates are already varied per room; return neutral HDR room
// luminance, leaving palette, occupancy and distance filtering to the caller.
float sampleNightRoom(float2 uv,uint room,uint use) {
    const float2 offset=float2(float((room>>4U)&255U),float((room>>12U)&255U))/255.0f;
    const float folds=.78f+.22f*cos((uv.x+offset.x)*31.4159f);
    const float shelf=1.0f-.32f*(1.0f-smoothstep(.025f,.105f,abs(uv.y-(.60f+offset.y*.18f))));
    const float wall=lerp(.50f,.23f,smoothstep(.18f,.95f,uv.y))*folds*shelf;
    const float2 lampCenter=float2(.25f+offset.x*.5f,.20f+offset.y*.20f);
    const float lamp=1.0f-smoothstep(.04f,.32f,length((uv-lampCenter)*float2(1.15f,1.8f)));
    const float ceiling=(1.0f-smoothstep(.12f,.29f,uv.y))*(use==3U ? .9f : .35f);
    return wall*1.35f+lamp*1.0f+ceiling;
}
float nightRoomRadiance(float2 uv,float3 worldPosition,uint room,uint use) {
    const float detail=nightRoomDetail(uv,worldPosition);
    [branch] if (detail<.001f) return .72f;
    float2 roomUv=frac(uv);
    roomUv.x=(room&0x40000000U)!=0U ? 1.0f-roomUv.x : roomUv.x;
    const float2 offset=float2(float((room>>4U)&255U),float((room>>12U)&255U))/255.0f;
    roomUv=roomUv*.74f+offset*.26f;
    return lerp(.72f,sampleNightRoom(roomUv,room,use),detail);
}
#endif
