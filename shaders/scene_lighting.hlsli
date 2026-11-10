#ifndef METROPLEX_SCENE_LIGHTING
#define METROPLEX_SCENE_LIGHTING
float3 sceneAmbientColor() {
    return lerp(float3(0.105f, 0.120f, 0.150f) * nightAmbientScale(),
        float3(0.255f, 0.305f, 0.375f), daylight) * sceneIndirectScale();
}

// Building-only controls: bit 3 selects the legacy glazing for A/B capture.
static const float buildingFacadeFill = .18f;
static const float buildingGlassBase = .34f;
static const float buildingGlassGrazing = .60f;
bool buildingGlassEnabled() { return (uint(materialResponse.w + .5f) & 8U) == 0U; }
float3 buildingFacadeBounce(float3 albedo, float3 normal) {
    return albedo * buildingFacadeFill * daylight * saturate(1.0f-abs(normal.y));
}
float3 buildingGlassEnvironment(float3 reflected, float3 worldPosition, bool panelVariation) {
    // Constant-colour fallback on low quality or distant detail bands.
    [branch] if (shadowQuality <= .5f || materialTuning.w > 1.0f)
        return float3(.34f,.40f,.46f)*lerp(float3(1,1,1),sunColor,.35f)*daylight+
            sceneAmbientColor()*.12f*(1.0f-daylight);
    // Panel-sized, deterministic angular variation; no texture fetch or temporal noise.
    float tilt=0.0f;
    if (panelVariation && shadowQuality > .5f && materialTuning.w <= 1.0f) {
        float3 cell=floor(worldPosition/3.2f);
        tilt=(frac(dot(cell,float3(.1031f,.11369f,.13787f)))*2.0f-1.0f)*.045f;
    }
    float elevation=saturate((reflected.y+tilt+.12f)*1.5f);
    // Below the horizon, neighbouring buildings obscure part of the sky.
    float obstruction=lerp(.48f,1.0f,saturate((reflected.y+tilt+.18f)*5.0f));
    float3 sky=lerp(float3(.56f,.59f,.60f),float3(.20f,.32f,.46f),elevation);
    sky=lerp(sky,float3(.42f,.44f,.46f),weatherWetness()*.55f);
    // Sun colour carries the scene's warm dusk tint; ambient supplies night.
    float3 daySky=sky*lerp(float3(1,1,1),sunColor,.35f);
    float3 nightSky=sceneAmbientColor()*.12f;
    return (daySky*daylight+nightSky*(1.0f-daylight))*obstruction;
}
float3 buildingGlassRadiance(float3 reflected, float3 worldPosition, float faceView, bool panelVariation) {
    float grazing=pow(1.0f-saturate(abs(faceView)),5.0f);
    return buildingGlassEnvironment(reflected,worldPosition,panelVariation)*
        (buildingGlassBase+buildingGlassGrazing*grazing);
}
#endif
