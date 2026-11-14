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
    const float3 nightTint=r<warm ? lerp(float3(1,.254f,.023f),float3(1,.451f,.102f),r/warm) :
        r<white ? float3(1,.905f,.745f) : r<cool ? float3(.624f,.776f,1) :
        r<.965f ? float3(.62f,1,.68f) : r<.988f ? float3(.145f,.392f,1) :
        r<.995f ? float3(1,.27f,.62f) : float3(.55f,.30f,1);
    const float duskWarm=use==3U ? .78f : .86f;
    const float3 duskTint=r<duskWarm ?
        lerp(float3(1,.29f,.045f),float3(1,.49f,.14f),r/duskWarm) :
        r<.98f ? float3(1,.86f,.66f) : float3(.72f,.82f,1);
    return lerp(nightTint,duskTint,eveningLightWeight());
}
float3 nightRoomMeanTint(uint use) {
    const float3 nightTint=use==0U ? float3(.9309f,.5238f,.3351f) :
        use==1U ? float3(.8212f,.7312f,.6040f) :
        use==3U ? float3(.8857f,.7858f,.6906f) : float3(.8593f,.6896f,.5828f);
    const float duskWarm=use==3U ? .78f : .86f;
    const float3 duskTint=float3(1,.39f,.0925f)*duskWarm+
        float3(1,.86f,.66f)*(.98f-duskWarm)+float3(.72f,.82f,1)*.02f;
    return lerp(nightTint,duskTint,eveningLightWeight());
}
float nightQuietHours() {
    const float hour=lightPadding0*24.0f;
    return max(smoothstep(22.0f,23.8f,hour),1.0f-smoothstep(5.25f,6.25f,hour));
}
float nightRoomChance(uint use) {
    const float rate=use==0U ? .48f : use==1U ? .52f : use==3U ? .40f : .45f;
    // Early twilight starts near 30%; the sunset plateau is 28% of rooms.
    // Retain the use-specific schedule once the evening envelope fades.
    const float evening=lerp(.30f,rate,smoothstep(.08f,.70f,nightFactor));
    const float chance=lerp(.08f,evening,smoothstep(0.0f,.08f,nightFactor));
    // Dusk: light gathers where people are. Shops and the station front stay
    // lit, offices half, homes sparse, so roofs and hills keep their dusk dark.
    const float dusk=use==1U ? .85f : use==3U ? .45f : .20f;
    const float quietRate=use==0U ? .56f : use==1U ? .34f : use==3U ? .24f : .49f;
    return saturate(lerp(chance,dusk,eveningLightWeight())*nightNearDensity(use)*
        lerp(1.0f,quietRate,nightQuietHours()));
}
float nightWindowEmissionScale() {
    const float hour=lightPadding0*24.0f;
    const float activeEvening=smoothstep(17.0f,20.0f,hour)*(1.0f-smoothstep(21.5f,23.0f,hour));
    const float aerial = smoothstep(120.0f,420.0f,cameraWorldHeight);
    return (1.0f+.35f*eveningLightWeight()+.16f*activeEvening)*
        lerp(1.0f,.60f,aerial)*
        lerp(1.0f,.62f,nightQuietHours());
}
float nightRoomDetail(float2 uv,float3 worldPosition) {
    const float footprint=max(length(ddx(uv)),length(ddy(uv)));
    return (1-smoothstep(.06f,.30f,footprint)) *
        (1-smoothstep(180.0f,420.0f,length(worldPosition.xz-cameraOriginXZ)));
}
void nightRoomAppearance(float2 uv,uint use,uint room,out float schedule,out float3 tint) {
    // Keep rooms individually lit while their windows still cover several
    // pixels. Interior patterns can fade at a shorter distance.
    const float footprint=max(length(ddx(uv)),length(ddy(uv)));
    const float detail=1.0f-smoothstep(.18f,.65f,footprint);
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
