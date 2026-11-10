#ifndef METROPLEX_SCENE_LIGHTING
#define METROPLEX_SCENE_LIGHTING
float3 sceneAmbientColor() {
    return lerp(float3(0.105f, 0.120f, 0.150f) * nightAmbientScale(),
        float3(0.255f, 0.305f, 0.375f), daylight) * sceneIndirectScale();
}

// Building-only controls: bit 3 selects the legacy glazing for A/B capture.
static const float buildingFacadeFill = .18f; // legacy A/B
static const float facadeDarkScale = .72f;
static const float facadeLightScale = 1.0f;
static const float facadeLumaLow = .08f;
static const float facadeLumaHigh = .72f;
static const float facadeWindowEdgeOcclusion = .22f;
static const float facadeUndersideOcclusion = .28f;
static const float facadeEdgeWidth = .10f;
static const float buildingGlassBase = .34f;
static const float buildingGlassGrazing = .60f;
bool buildingGlassStrong() { return (uint(materialResponse.w + .5f) & 32U) != 0U; }
uint nightWindowMode() { uint flags=uint(materialResponse.w+.5f); return (flags&256U)!=0U ? 0U : (flags&512U)!=0U ? 1U : 2U; }
bool aviationLightsEnabled() { return (uint(materialResponse.w+.5f)&1024U)==0U; }
bool buildingGlassEnabled() { return (uint(materialResponse.w + .5f) & 8U) == 0U; }
bool buildingFacadeContrastEnabled() { return (uint(materialResponse.w + .5f) & 16U) == 0U; }
float3 buildingFacadeBounce(float3 albedo, float3 normal) {
    // Preserve the old path for A/B comparison; the new response scales the
    // existing illumination instead of adding an independent daylight floor.
    return buildingFacadeContrastEnabled() ? 0.0f.xxx :
        albedo * buildingFacadeFill * daylight * saturate(1.0f-abs(normal.y));
}
float buildingFacadeContrast(float3 albedo, float3 normal) {
    float luma=dot(albedo,float3(.2126f,.7152f,.0722f));
    float scale=lerp(facadeDarkScale,facadeLightScale,
        smoothstep(facadeLumaLow,facadeLumaHigh,luma));
    return lerp(1.0f,scale,daylight*saturate(1.0f-abs(normal.y)));
}
float buildingFacadeAO(uint materialClass, float3 normal, float2 uv) {
    // No neighbourhood or depth data is available here. WindowGlass planes
    // have 0..1 UVs; their upper and side edges approximate the reveal.
    // Down-facing wall/trim/metal surfaces approximate slab undersides.
    if (shadowQuality <= .5f || materialTuning.w > 1.0f) return 1.0f;
    float occlusion=0.0f;
    if (materialClass==7U || materialClass==8U) {
        float edge=min(min(uv.x,1.0f-uv.x),uv.y);
        occlusion=facadeWindowEdgeOcclusion*(1.0f-smoothstep(0.0f,facadeEdgeWidth,edge));
    } else if ((materialClass>=1U && materialClass<=6U) || materialClass==10U || materialClass==15U) {
        occlusion=facadeUndersideOcclusion*saturate(-normal.y);
    }
    return 1.0f-occlusion*daylight;
}
float3 buildingGlassEnvironment(float3 reflected, float3 worldPosition, bool panelVariation) {
    // Strong mode retains the directional skyline at every quality. The
    // distant fallback avoids panel hashing and sky gradient work.
    if (buildingGlassStrong()) {
        float elevation = saturate((reflected.y + .12f) * 1.5f);
        if (shadowQuality <= .5f || materialTuning.w > 1.0f) elevation = .40f;
        else if (panelVariation) {
            float3 cell = floor(worldPosition / 3.2f);
            elevation = saturate(elevation + (frac(dot(cell,float3(.1031f,.11369f,.13787f)))*2.0f-1.0f)*.09f);
        }
        float3 sky = lerp(float3(.78f,.83f,.84f), float3(.24f,.53f,.78f), elevation);
        sky = lerp(sky,float3(.48f,.53f,.55f),weatherWetness()*.55f);
        // Blocky, deterministic panorama at the horizon. Direction, rather
        // than camera position, anchors it as an infinitely distant skyline.
        // The panel tilt above gives neighbouring panes distinct reflections.
        {
            float azimuth = atan2(reflected.z, reflected.x) * 5.093f;
            float block = floor(azimuth);
            float hash = frac(block * .1031f);
            hash *= hash + 33.33f;
            float height = .035f + .24f * frac(hash * (hash + hash));
            float panelOffset = panelVariation && shadowQuality > .5f && materialTuning.w <= 1.0f ?
                (elevation - saturate((reflected.y + .12f) * 1.5f)) * .45f : 0.0f;
            float skyline = 1.0f - smoothstep(height - .025f, height + .025f, reflected.y + panelOffset);
            float3 city = float3(.12f,.18f,.23f) * lerp(float3(1,1,1),sunColor,.65f);
            sky = lerp(sky,city,skyline * .78f);
        }
        // The scene's sun colour tracks sunset; night retains only a dim sky.
        return sky * lerp(float3(1,1,1),sunColor,.48f) * daylight +
            (float3(.012f,.018f,.032f)+float3(.045f,.024f,.010f)*(1.0f-smoothstep(.02f,.22f,abs(reflected.y)))) * (1.0f-daylight);
    }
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
    float horizon=1.0f-smoothstep(.02f,.22f,abs(reflected.y));
    float3 nightSky=float3(.012f,.018f,.030f)+float3(.045f,.024f,.010f)*horizon;
    return (daySky*daylight+nightSky*(1.0f-daylight))*obstruction;
}
float3 buildingGlassRadiance(float3 reflected, float3 worldPosition, float faceView, bool panelVariation) {
    float grazing=pow(1.0f-saturate(abs(faceView)),5.0f);
    float strength = buildingGlassStrong() ? .62f + .38f*grazing :
        buildingGlassBase + buildingGlassGrazing*grazing;
    float3 environment=buildingGlassEnvironment(reflected,worldPosition,panelVariation);
    // A sparse, stable suggestion of neighbouring lit windows at grazing angles.
    if(nightWindowMode()==2U && panelVariation && shadowQuality>.5f && materialTuning.w<=1.0f) {
        const float horizontal=atan2(reflected.z,reflected.x)*35.0f;
        const float column=floor(horizontal);
        const float random=frac(sin(column*12.9898f)*43758.5453f);
        const float stripe=1.0f-smoothstep(.035f,.11f,abs(frac(horizontal)-.5f));
        const float height=1.0f-smoothstep(.03f,.25f,abs(reflected.y));
        environment+=float3(.07f,.08f,.10f)*stripe*height*step(.80f,random)*(1.0f-daylight);
    }
    return environment*strength;
}
// Use the original authored tint, before room and lighting darken it. Roughness
// and reflectivity retain their influence even when two panes have the same tint.
float buildingGlassMaterialScale(float3 tint, float roughness, float reflectivity) {
    if (!buildingGlassStrong()) return 1.0f;
    float luma = dot(tint,float3(.2126f,.7152f,.0722f));
    float clearGlass = smoothstep(.16f,.28f,luma);
    return lerp(.55f,1.05f,clearGlass) *
        lerp(1.12f,.82f,saturate(roughness)) * lerp(.85f,1.15f,saturate(reflectivity));
}
#endif
