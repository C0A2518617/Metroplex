#ifndef METROPLEX_BUILDING_PALETTE
#define METROPLEX_BUILDING_PALETTE
// Placement seed is shared by every face and LOD of a building. Multiply
// authored paint; never replace a spec colour. Call only for opaque,
// untextured semantic walls/roofs (not windows, signs, trim or equipment).
float3 buildingPaintMultiplier(uint materialClass,uint seed) {
    uint h=seed*747796405U+2891336453U;
    h=((h>>((h>>28U)+4U))^h)*277803737U;
    h=(h>>22U)^h;
    const float variation=float((h>>16U)&255U)/255.0f;
    if(materialClass==9U || materialClass==11U) {
        // Bijective shuffle of the 6-bit placement seed: Japanese residential
        // and commercial mix: 34% weathered ibushi slate, 22% cool blue-slate,
        // 14% warm cedar-brown, 12.5% terracotta akagawara, 9.4% patinated verdigris,
        // 8.1% rust/ochre.
        const uint roofPalette=(seed*37U+17U)&63U;
        const float3 paint=roofPalette<22U ? float3(.82f,.83f,.85f) :
            roofPalette<36U ? float3(.96f,1.03f,1.12f) :
            roofPalette<45U ? float3(1.06f,.88f,.72f) :
            roofPalette<53U ? float3(1.52f,.88f,.72f) :
            roofPalette<59U ? float3(.78f,1.20f,1.14f) : float3(1.44f,1.04f,.72f);
        return paint*(.90f+variation*.34f);
    }
    // A separate bijective shuffle guarantees only 4/64 off-white seeds.
    // Light beige, warm grey and tan receive sunset without losing authored hue.
    const uint wallPalette=(seed*29U+11U)&63U;
    return (wallPalette<28U ? float3(.864f,.780f,.636f) :
        wallPalette<48U ? float3(.696f,.684f,.648f) :
        wallPalette<60U ? float3(.780f,.600f,.444f) : float3(.90f,.88f,.82f))*
        (.88f+variation*.16f);
}
#endif
