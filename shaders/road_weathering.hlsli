#ifndef METROPLEX_ROAD_WEATHERING
#define METROPLEX_ROAD_WEATHERING

// Presentation-only road age. No construction age or directional traffic
// arrives in this vertex stream, so use stable world cells and road class.
// Full detail uses nine cell distances, with no texture fetches. Budget tiers
// retain only broad patches, wheel paths and dry material response.
bool roadWeatheringAsphalt(PixelInput input) {
    const uint element=(input.roadFlags>>8U)&255U;
    const uint furniture=(1U<<26U)|(1U<<27U)|(1U<<28U)|(1U<<29U)|(1U<<30U)|(1U<<31U);
    return input.roadProfile!=0U && input.traffic==0U &&
        (input.roadFlags&furniture)==0U && (input.roadFlags&4U)==0U &&
        (element==0U || element==4U || element==22U) &&
        ((input.roadFlags>>16U)&255U)==0U;
}

float roadWeatheringFade(PixelInput input) {
    const float distance=length(input.worldPosition.xz-cameraOriginXZ);
    const float footprint=max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
    return (1-smoothstep(45.f,105.f,distance))*(1-smoothstep(.08f,.55f,footprint));
}

float roadWeatheringWheel(PixelInput input) {
    // materialTint RG is the existing per-lane lateral offset/width in metres.
    // At junctions it carries no lane record; avoid inventing crossing ruts.
    if ((input.roadFlags&1U)!=0U || input.materialTint.b<1.f) return 0;
    const float offset=min(.76f,max(.5f,input.materialTint.g)*.27f);
    const float distance=abs(abs(input.materialTint.r)-offset);
    const float aa=max(.025f,fwidth(input.materialTint.r));
    return 1-smoothstep(.08f,.22f+aa,distance);
}

float roadWeatheringAge(PixelInput input) {
    const float age=water_hash01(input.worldPosition.xz,seedLo^seedHi^0x524F4144U,17.f);
    // Local streets show a little more ageing; arterials show less cracking.
    const float hierarchy=input.roadProfile>=4U ? .42f : input.roadProfile>=3U ? .66f : .90f;
    return (.25f+.75f*age)*hierarchy;
}

float3 roadWeatheringAlbedo(PixelInput input,float3 asphalt,float detailFade) {
    if (!roadWeatheringAsphalt(input)) return asphalt;
    const float fade=detailFade*roadWeatheringFade(input);
    [branch] if (fade<.001f) return asphalt;
    const uint seed=seedLo^seedHi^0x41535048U;
    const float age=roadWeatheringAge(input);
    const float2 p=input.worldPosition.xz;
    const float2 cell=floor(p/6.f);
    const float2 uv=frac(p/6.f);
    const float patchChoice=water_hash01(cell,seed,1.f);
    const float aa=max(.002f,max(fwidth(uv.x),fwidth(uv.y)));
    const float2 rect=smoothstep(.12f-aa,.12f+aa,uv)*
        (1-smoothstep(float2(.72f,.85f)-aa,float2(.72f,.85f)+aa,uv));
    const float patch=rect.x*rect.y*smoothstep(.82f,.91f,patchChoice);
    // Slightly different, squared asphalt repairs with a subdued tar seam.
    asphalt*=1+patch*(patchChoice>.95f ? .10f : -.16f)*fade;
    const float wheel=roadWeatheringWheel(input);
    const float oilNoise=water_hash01(p,seed^0x4F494CU,1.7f);
    const float laneCentre=(input.materialTint.b>=1.f && (input.roadFlags&1U)==0U) ?
        1-smoothstep(.12f,.48f,abs(input.materialTint.r)) : 0;
    asphalt*=1-fade*(wheel*.035f+laneCentre*smoothstep(.58f,.84f,oilNoise)*.12f*age);
#if METROPLEX_AUTHORED_LIGHT
    return asphalt;
#else
    [branch] if (materialResponse.x<.34f || decalTuning.y<.65f || materialTuning.w>1.f) return asphalt;

    // Warped cellular edge distance creates irregular alligator cracks.
    // Fade by derivatives before the millimetre lines become subpixel moire.
    const float2 q=p/1.10f+float2(sin(p.y*.47f),sin(p.x*.41f))*.13f;
    const float2 base=floor(q);
    float nearest=10.f,second=10.f;
    [unroll] for (int z=-1;z<=1;++z) [unroll] for (int x=-1;x<=1;++x) {
        const float2 c=base+float2(x,z);
        const float2 jitter=float2(water_hash01(c,seed,1.f),water_hash01(c,seed^0x85ebca6bU,1.f));
        const float d=length(c+.2f+jitter*.6f-q);
        second=max(nearest,min(second,d));nearest=min(nearest,d);
    }
    const float footprint=max(length(ddx(p)),length(ddy(p)));
    const float crackAA=max(.002f,footprint/1.1f);
    const float crack=(1-smoothstep(.006f,.012f+crackAA,second-nearest))*
        (1-smoothstep(.025f,.13f,footprint));
    const float damaged=smoothstep(.56f,.83f,water_hash01(p,seed^0x43524143U,4.8f))*age;
    const float lateral=abs(input.roadCoordinates.x);
    const float edgePath=.88f+.012f*sin(input.roadCoordinates.y*.9f)+
        .007f*sin(input.roadCoordinates.y*2.7f);
    const float edgeAA=max(.001f,fwidth(lateral));
    const float edgeCrack=(1-smoothstep(.0015f,.003f+edgeAA,abs(lateral-edgePath)))*
        (1-smoothstep(.02f,.09f,footprint));
    return asphalt*(1-fade*(crack*damaged*.28f+edgeCrack*age*.22f));
#endif
}

float roadWeatheringRoughness(PixelInput input,float roughness,float wetness,float snow,out float f0) {
    f0=.04f;
    if (!roadWeatheringAsphalt(input) || wetness>=.999f || snow>=.999f) return roughness;
    const float fade=roadWeatheringFade(input)*(1-snow);
    const float grain=fade>.001f ? water_hash01(input.worldPosition.xz,seedLo^seedHi^0x47524954U,.38f) : .5f;
    const float wheel=roadWeatheringWheel(input)*fade;
    const float dry=clamp(.90f+(grain-.5f)*.10f*fade-wheel*.075f,.81f,.96f);
    const float weather=saturate(max(wetness,snow));
    // Aggregate asphalt absorbs much of the broad return. The previous fixed
    // .04 return also lit every dry patch with the same moon/sky sheen.
    f0=lerp(.018f+.010f*wheel,.04f,weather);
    // A global material roughness multiplier used to turn every dry road into
    // the same glossy sheet. The dry floor is physical; rain/slush keep the
    // original wet roughness, darkening and screen-reflection guide exactly.
    return lerp(max(roughness,dry),roughness,weather);
}

#endif
