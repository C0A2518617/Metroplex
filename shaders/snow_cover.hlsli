float cinemaNoise(float2 p);

// Stylised climate for the 1:1 map. The origin and metres per degree match
// japan_full_world_x/z. The snowy side of the mountain spine is broad on
// purpose, so the regional response has no hard boundaries at map scale.
float snowClimateOffset(float2 worldXZ) {
    if (snowTuning.w < .5f) return 0.0f;
    const float longitude = worldXZ.x / 90426.0f;
    const float latitude = clamp(worldXZ.y / 110540.0f, -6.0f, 10.0f);
    const float spine = clamp(latitude * 1.14f - 2.05f, -7.0f, 1.4f);
    const float japanSea = smoothstep(-.35f, 1.25f, spine - longitude) *
        smoothstep(-4.0f, -1.5f, latitude);
    return latitude * 101.0f + japanSea * 290.0f;
}

float snowRegionalCover(float3 worldPosition) {
    const float winter = saturate(snowTuning.z);
    const float effectiveHeight = worldPosition.y + snowClimateOffset(worldPosition.xz);
    const float snowline = lerp(2650.0f, 1120.0f, winter);
    if (snowTuning.x <= .001f && effectiveHeight < snowline - 210.0f) return 0.0f;
    const float regional = cinemaNoise(worldPosition.xz / 1650.0f + 27.0f);
    const float mountain = smoothstep(snowline - 160.0f, snowline + 260.0f,
        effectiveHeight + (regional - .5f) * 105.0f);
    const float retention = lerp(.60f, 1.0f, smoothstep(-450.0f, 1050.0f, effectiveHeight));
    const float accumulated = saturate(snowTuning.x * (1.12f + regional * .18f)) * retention;
    // A clear cold mountain can retain snow after the latest storm. Blend
    // with new cover continuously, including across the snowline.
    return 1.0f - (1.0f - mountain) * (1.0f - accumulated);
}

float snowOnSurface(float3 worldPosition, float3 normal) {
    const float cover = snowRegionalCover(worldPosition);
    const float northAspect = normal.z;
    return saturate(cover * smoothstep(.44f, .88f, normal.y) *
        (1.0f + northAspect * .24f));
}

// Small bare gaps during buildup and melt. At full cover keep low relief
// variation so hillsides, tiles and fields do not become a flat white wash.
float snowPatchCoverage(float cover, float3 worldPosition, float scale) {
    if (cover <= .001f) return 0.0f;
    const float2 uv = worldPosition.xz / scale;
    const float footprint = max(length(ddx(uv)), length(ddy(uv)));
    const float broad = cinemaNoise(uv + 113.0f);
    const float fine = cinemaNoise(uv * 3.7f - 19.0f);
    const float detail = lerp(.5f, broad * .73f + fine * .27f,
        1.0f - smoothstep(.28f, .92f, footprint));
    const float threshold = lerp(.19f, .68f, detail);
    return smoothstep(threshold - .21f, threshold + .21f, cover) *
        smoothstep(0.0f, .18f, cover);
}

float snowMicroRelief(float2 worldXZ, float scale) {
    const float2 uv = worldXZ / scale;
    const float footprint = max(length(ddx(uv)), length(ddy(uv)));
    return (cinemaNoise(uv - 21.0f) - .5f) *
        (1.0f - smoothstep(.22f, .70f, footprint));
}

float3 snowAlbedo(float3 base, float amount) {
    return lerp(base, float3(.80f, .85f, .90f), saturate(amount));
}
