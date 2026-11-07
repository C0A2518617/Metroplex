// Shared, world-space presentation cover. It is applied after terrain material
// caching, so changing weather never rebuilds a terrain or city mesh. The
// kilometre-scale climate field and altitude response are continuous across LOD.
float snowRegionalCover(float3 worldPosition) {
    // Most lowland scenes have no snow. Avoid the geographic field entirely
    // there; the lowest seasonal mountain snowline starts around 500 metres.
    if (snowTuning.x <= .001f && worldPosition.y < 480.0f) return 0.0f;
    const float region = .91f + .09f * sin(worldPosition.x * .00037f +
        worldPosition.z * .00023f);
    const float highland = lerp(.88f, 1.0f, saturate(worldPosition.y / 1200.0f));
    const float snowline = 1500.0f - 900.0f * saturate(snowTuning.z);
    const float mountain = smoothstep(snowline - 110.0f, snowline + 110.0f,
        worldPosition.y);
    const float accumulated = saturate(snowTuning.x * 1.38f - .06f) * highland;
    return saturate(max(mountain, accumulated) * region);
}
float snowOnSurface(float3 worldPosition, float3 normal) {
    return snowRegionalCover(worldPosition) * smoothstep(.42f, .82f, normal.y);
}
float3 snowAlbedo(float3 base, float amount) {
    return lerp(base, float3(.83f, .87f, .91f), saturate(amount));
}
