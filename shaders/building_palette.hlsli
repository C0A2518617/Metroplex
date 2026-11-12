#ifndef METROPLEX_BUILDING_PALETTE
#define METROPLEX_BUILDING_PALETTE
// Placement seed is shared by every face and LOD of a building. Multiply
// authored paint; never replace a spec colour. Call only for opaque,
// untextured semantic walls/roofs (not windows, signs, trim or equipment).
float3 buildingPaintMultiplier(uint materialClass,uint seed) {
    uint h=seed*747796405U+2891336453U;
    h=((h>>((h>>28U)+4U))^h)*277803737U;
    h=(h>>22U)^h;
    const uint palette=h%100U;
    const float shade=.90f+float((h>>16U)&255U)/255.0f*.18f;
    if(materialClass==9U || materialClass==11U) {
        // Bijective shuffle of the 6-bit placement seed: 50/64 dark roofs,
        // 6/64 red-brown, 4/64 blue-green, 4/64 rust (~78/10/6/6%).
        // Wider channel ratios keep minority paint visible on dark tile specs.
        const uint roofPalette=(seed*37U+17U)&63U;
        const float3 paint=roofPalette<34U ? float3(.72f,.73f,.75f) :
            roofPalette<50U ? float3(.83f,.86f,.90f) :
            roofPalette<56U ? float3(1.55f,.68f,.48f) :
            roofPalette<60U ? float3(.48f,1.12f,1.18f) : float3(1.48f,.88f,.45f);
        return paint*shade;
    }
    // Warm beige, grey-white, pale brown and occasional white. Wood keeps
    // its authored hue under these modest gains.
    return (palette<42U ? float3(1.02f,.97f,.86f) :
        palette<74U ? float3(.94f,.96f,.95f) :
        palette<92U ? float3(.91f,.83f,.72f) : float3(1.04f,1.04f,1.02f))*shade;
}
#endif
