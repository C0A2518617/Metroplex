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
        // 76% charcoal/slate, 9% red-brown, 7% blue-green, 8% rust.
        const float3 paint=palette<52U ? float3(.72f,.73f,.74f) :
            palette<76U ? float3(.83f,.86f,.88f) :
            palette<85U ? float3(1.15f,.77f,.65f) :
            palette<92U ? float3(.66f,.97f,.96f) : float3(1.08f,.83f,.62f);
        return paint*shade;
    }
    // Warm beige, grey-white, pale brown and occasional white. Wood keeps
    // its authored hue under these modest gains.
    return (palette<42U ? float3(1.02f,.97f,.86f) :
        palette<74U ? float3(.94f,.96f,.95f) :
        palette<92U ? float3(.91f,.83f,.72f) : float3(1.04f,1.04f,1.02f))*shade;
}
#endif
