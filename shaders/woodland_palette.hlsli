#ifndef METROPLEX_WOODLAND_PALETTE_HLSLI
#define METROPLEX_WOODLAND_PALETTE_HLSLI

// Linear albedo anchors for resolved crowns and the woodland terrain they
// fade into. Relief, species tint and seasonal colour are applied by the caller.
float3 woodlandCanopyAlbedo(float relief, float hue) {
    const float3 cavity = lerp(float3(.048f, .108f, .032f),
        float3(.076f, .128f, .028f), hue);
    const float3 sunlit = lerp(float3(.102f, .198f, .052f),
        float3(.168f, .248f, .054f), hue);
    return lerp(cavity, sunlit, relief);
}

#endif
