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
        // Bijective shuffle of the 6-bit placement seed: 50/64 dark roofs,
        // 6/64 red-brown, 4/64 blue-green, 4/64 rust (~78/10/6/6%).
        // Wider channel ratios keep minority paint visible on dark tile specs.
        const uint roofPalette=(seed*37U+17U)&63U;
        const float3 paint=roofPalette<34U ? float3(.72f,.73f,.75f) :
            roofPalette<50U ? float3(.98f,1.04f,1.12f) :
            roofPalette<56U ? float3(1.95f,.85f,.65f) :
            roofPalette<60U ? float3(.62f,1.50f,1.48f) : float3(1.85f,1.15f,.65f);
        return paint*(.90f+variation*.34f);
    }
    // A separate bijective shuffle guarantees only 4/64 off-white seeds.
    // Lower diffuse reflectance keeps pale specs warm and settled at sunset;
    // multiplication preserves the authored hues of wood and darker paint.
    const uint wallPalette=(seed*29U+11U)&63U;
    return (wallPalette<28U ? float3(.72f,.65f,.53f) :
        wallPalette<48U ? float3(.58f,.57f,.54f) :
        wallPalette<60U ? float3(.65f,.50f,.37f) : float3(.90f,.88f,.82f))*
        (.88f+variation*.16f);
}
#endif
