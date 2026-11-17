#ifndef METROPLEX_WOODLAND_PALETTE_HLSLI
#define METROPLEX_WOODLAND_PALETTE_HLSLI

// Linear albedo anchors for resolved crowns and the woodland terrain they
// fade into. Relief, species tint and seasonal colour are applied by the caller.
float3 woodlandCanopyAlbedo(float relief, float hue) {
    const float3 cavity = lerp(float3(.047f, .098f, .019f),
        float3(.066f, .116f, .025f), hue);
    const float3 sunlit = lerp(float3(.105f, .203f, .038f),
        float3(.142f, .230f, .050f), hue);
    return lerp(cavity, sunlit, relief);
}

#endif
