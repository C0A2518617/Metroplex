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
    if (buildingGlassStrong()) {
        float panelTilt = 0.0f;
        if (panelVariation && shadowQuality > .5f && materialTuning.w <= 1.0f) {
            float3 cell = floor(worldPosition / 3.2f);
            panelTilt = (frac(dot(cell,float3(.1031f,.11369f,.13787f))) - .5f)*.07f;
        }
        const float rayHeight = reflected.y + panelTilt;
        const float sunSide = saturate(dot(reflected.xz,sunDirection.xz)*.7f+.5f);
        const float overcast = saturate(max(weatherWetness(),vegetationTuning.w*.78f));
        const float elevation = smoothstep(-.04f,.65f,rayHeight);
        const float3 horizon = lerp(float3(.49f,.61f,.73f),float3(.83f,.77f,.66f),sunSide);
        float3 sky = lerp(horizon,float3(.14f,.32f,.57f),elevation);
        sky = lerp(sky,lerp(float3(.49f,.54f,.58f),float3(.39f,.46f,.53f),elevation),overcast);
        float skylineHeight = .07f;
        if (daylight > .01f && abs(rayHeight-.08f) < .23f) {
            float azimuth = atan2(reflected.z, reflected.x) * 5.093f;
            // Wrap the panorama at the azimuth seam so an orbit stays continuous.
            float block = floor(frac((azimuth+.5f)/32.0f)*32.0f);
            float hash = frac(block * .1031f);
            hash *= hash + 33.33f;
            skylineHeight += .10f * (frac(hash * (hash + hash))-.5f) *
                (1.0f-smoothstep(.16f,.23f,abs(rayHeight-.08f)));
        }
        // Looking down from a tall building keeps some daylight reflected from
        // roofs and streets, even when the sky itself is below the pane's view.
        const float skyline = 1.0f-smoothstep(skylineHeight-.065f,skylineHeight+.065f,rayHeight);
        const float3 city = lerp(float3(.095f,.13f,.17f),float3(.25f,.26f,.24f),sunSide);
        sky = lerp(sky,city,skyline*lerp(.81f,.67f,overcast));
        return sky * lerp(1.0f.xxx,min(sunColor,1.0f.xxx),.48f) * daylight *
            lerp(1.0f,.64f,eveningLightWeight()) +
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

// Coated residential panes use the same sky lobe at every distance.
// The close path adds one broad cloud evaluation inside that lobe.
float3 coatedTowerGlass(float3 radiance, float3 reflected, float faceView,
    float3 tint, float reflectivity, bool closeView) {
    const float coating=smoothstep(.28f,.56f,reflectivity);
    const float grazing=smoothstep(.08f,.84f,1.0f-saturate(abs(faceView)));
    const float boost=coating*grazing*daylight;
    [branch] if (closeView && boost>.02f && reflected.y>-.05f) {
        const float cloud=cinemaNoise(reflected.xz*3.7f+reflected.y*float2(2.1f,-1.6f));
        const float clearCloud=smoothstep(.42f,.72f,cloud)*smoothstep(-.05f,.34f,reflected.y);
        radiance+=lerp(float3(.16f,.19f,.23f),sunColor*.25f,.45f)*clearCloud*boost*
            (1.0f-.65f*weatherWetness());
    }
    const float neutral=dot(tint,float3(.2126f,.7152f,.0722f));
    return radiance*(1.0f+.34f*boost)*(1.0f+(tint-neutral)*coating*1.1f);
}
#endif
