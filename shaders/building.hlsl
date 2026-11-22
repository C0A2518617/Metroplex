#include "information_view.hlsli"
struct VertexInput {
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
    uint surface : SURFACE;
    float3 instancePosition : INSTANCE_POSITION;
    float2 rotationScale : INSTANCE_ROTATION;
    float3 instanceSize : INSTANCE_SIZE;
    uint assetId : INSTANCE_ASSET;
    uint visualFlags : INSTANCE_FLAGS;
    float foundationDepth : INSTANCE_FOUNDATION;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation uint surface : SURFACE;
    nointerpolation uint assetId : INSTANCE_ASSET;
    nointerpolation uint visualFlags : INSTANCE_FLAGS;
    float3 worldPosition : TEXCOORD1;
    float3 cameraRelativePosition : TEXCOORD2;
    float baseHeight : TEXCOORD3; // foundation height
};

cbuffer CameraConstants : register(b0) {
    float4 cameraRow0;
    float4 cameraRow1;
    float4 cameraRow2;
    float4 cameraRow3;
    float2 cameraOriginXZ;
    float cameraWorldHeight;
    float waterLevel;
};

cbuffer BuildingTextureConstants : register(b1) { uint textureSliceCountRaw; };
Texture2DArray buildingTextures : register(t0);
Texture2D<float4> buildingNormalMap : register(t7);
SamplerState buildingSampler : register(s0);
#define AUTHORED_LEGACY_TEXTURE buildingTextures
#define AUTHORED_TEXTURE_SAMPLER buildingSampler
#define AUTHORED_TEXTURE_COUNT_RAW textureSliceCountRaw
#include "authored_texture_pool.hlsli"
#define textureSliceCount (textureSliceCountRaw & authored_texture_count_mask)
SamplerComparisonState shadowSampler : register(s1);

cbuffer TerrainMaterialConstants : register(b2) {
    uint debugMode;
    uint fixture;
    uint seedLo;
    uint seedHi;
    uint clipEnabled;
    uint clipPad;
    float clipMinX;
    float clipMinZ;
    float clipMaxX;
    float clipMaxZ;
};

static const uint SurfaceWall = 0U;
static const uint SurfaceRoof = 1U;
static const uint SurfaceWindow = 2U;
static const uint SurfaceEntrance = 3U;
static const uint SurfaceAttachment = 4U;
static const uint SurfaceFoundation = 5U;
static const uint SurfaceTileRoof = 6U;
static const uint SurfaceMetalRoof = 7U;
static const uint SurfaceSolarPanel = 8U;
static const float RAIN_BUILDING_DARKEN = .15f;
static const uint SurfaceSignage = 9U;

#include "sun_shadow.hlsli"
#include "night_window.hlsli"

float informationViewStrengthValue() { return fmod(informationWeatherPacked,2.0f); }
float weatherWetness() { return fmod(floor(informationWeatherPacked*.5f+.0001f),2.0f); }
bool cinemaEnabled() { return informationWeatherPacked >= 4.0f; }
#define cameraEyeRelative float3(clipMinX,clipMinZ,clipMaxX)
#include "cinematic.hlsli"

#include "scene_lighting.hlsli"

uint buildingHash(uint value) {
    value ^= value >> 16U;
    value *= 0x7feb352dU;
    value ^= value >> 15U;
    value *= 0x846ca68bU;
    value ^= value >> 16U;
    return value;
}

uint textureSlice(uint surface, uint assetId, uint flags) {
    const uint materialVariant = (flags >> 8) & 15;
    const uint roofVariant = (flags >> 12) & 15;
    const uint windowVariant = (flags >> 16) & 15;
    uint slice = 2;
    if (surface == SurfaceWall) {
        // Catalog use is encoded in stable id bands. The curated 34-45
        // facade range gives each fallback use a coherent material family;
        // geometry still carries the authoritative storefront/window rhythm.
        if (assetId < 10U) {
            const uint residentialWalls[4] = {33U, 34U, 35U, 36U};
            slice = residentialWalls[(materialVariant + assetId) % 4U];
            if(textureSliceCount>=90U && ((materialVariant+assetId)&1U)!=0U)
                slice=87U; // sprayed mortar, manifest id 88
            if(textureSliceCount>=95U && ((materialVariant+assetId)&3U)==0U)
                slice=92U; // blue-gray fiber-cement siding, manifest id 93
        } else if (assetId < 20U) {
            const uint commercialWalls[4] = {1U, 36U, 43U, 34U};
            slice = commercialWalls[(materialVariant + assetId) % 4U];
            if(textureSliceCount>=90U && ((materialVariant+assetId)&3U)==1U)
                slice=88U; // small ceramic tile, manifest id 89
            if(textureSliceCount>=95U && ((materialVariant+assetId)&3U)==3U)
                slice=93U; // narrow warm brick, manifest id 94
        } else if (assetId < 30U) {
            const uint industrialWalls[4] = {37U, 38U, 44U, 2U};
            slice = industrialWalls[(materialVariant + assetId) % 4U];
        } else if (assetId < 40U) {
            const uint mixedWalls[4] = {36U, 43U, 1U, 34U};
            slice = mixedWalls[(materialVariant + assetId) % 4U];
            if(textureSliceCount>=95U && ((materialVariant+assetId)&3U)==2U)
                slice=93U;
        } else {
            const uint officeWalls[4] = {38U, 43U, 6U, 36U};
            slice = officeWalls[(materialVariant + assetId) % 4U];
            if(textureSliceCount>=90U && ((materialVariant+assetId)&3U)==2U)
                slice=88U;
            if(textureSliceCount>=95U && ((materialVariant+assetId)&3U)==0U)
                slice=94U; // cool precast concrete, manifest id 95
        }
    } else if (surface == SurfaceRoof) {
        slice = 31U; // waterproof concrete flat roof
    } else if (surface == SurfaceWindow) {
        // Only the four dark members of the dark/light window pairs are used
        // as daylight albedo; night occupancy remains procedural below.
        slice = 14U + (windowVariant % 4U) * 2U;
    } else if (surface == SurfaceEntrance) {
        slice = assetId >= 20U && assetId < 30U ? 29U :
            22U + (materialVariant % 4U);
    } else if (surface == SurfaceAttachment) {
        // Opaque rooftop/wall equipment. Slice 28 is chain-link and requires
        // alpha handling that this opaque instanced pass intentionally lacks.
        slice = 29U;
    } else if (surface == SurfaceFoundation) {
        slice = 2U;
    } else if (surface == SurfaceTileRoof) {
        const uint tileRoofs[3] = {5U, 8U, 11U};
        slice = tileRoofs[roofVariant % 3U];
        if(textureSliceCount>=90U && (roofVariant&1U)!=0U)
            slice=89U; // weathered kawara, manifest id 90
    } else if (surface == SurfaceMetalRoof) {
        const uint metalRoofs[4] = {12U, 13U, 30U, 32U};
        slice = metalRoofs[roofVariant % 4U];
    } else if (surface == SurfaceSolarPanel) {
        slice = 14U + (windowVariant % 4U) * 2U;
    } else if (surface == SurfaceSignage) {
        // Manifest ids 58--69 are zero-based slices 57--68. Unlike entrance
        // photography, these contain real business identities and protected
        // typographic margins.
        slice = 57U + ((materialVariant + assetId) % 12U);
    } else {
        slice = 29U;
    }
    return textureSliceCount > 0 ? slice % textureSliceCount : 0;
}

float3 applyVisualState(float3 color, uint flags) {
    const uint valueClass = (flags >> 2) & 3;
    const uint ageClass = (flags >> 4) & 3;
    const uint conditionClass = (flags >> 6) & 3;
    const float valueLift = (float)valueClass * 0.035f;
    const float ageTint = (float)ageClass * 0.025f;
    const float conditionFade = 1.0f - (float)conditionClass * 0.08f;
    color = saturate(color * conditionFade + valueLift);
    color.b = saturate(color.b + ageTint);
    return color;
}

float shadowFactor(float3 worldPosition, float3 normal) {
    return directionalShadowFactor(worldPosition, normal);
}

float buildingSurfaceRoughness(uint surface,uint slice,uint flags,float materialLuma) {
    float roughness=.72f;
    if(surface==SurfaceWindow) roughness=.16f;
    else if(surface==SurfaceSolarPanel) roughness=.24f;
    else if(surface==SurfaceMetalRoof) roughness=.42f;
    else if(surface==SurfaceTileRoof) roughness=.76f;
    else if(surface==SurfaceRoof) roughness=.84f;
    else if(surface==SurfaceEntrance||surface==SurfaceAttachment) roughness=.57f;
    // Stable material/condition variation prevents an entire district from
    // sharing one plastic highlight.  Albedo only modulates microsurface at a
    // deliberately low amplitude; it is not treated as a packed ORM map.
    const float family=float(buildingHash(slice*0x9e3779b9U)&255U)/255.0f-.5f;
    const float age=float((flags>>4U)&3U)/3.0f;
    const float condition=float((flags>>6U)&3U)/3.0f;
    if(surface!=SurfaceWindow&&surface!=SurfaceSolarPanel)
        roughness+=family*.12f+(materialLuma-.5f)*.08f+age*.035f+condition*.045f;
    return clamp(roughness*materialTuning.x,.12f,.92f);
}

float3 applyCityLighting(float3 color, uint surface, uint flags, float3 worldPosition,
    float3 geometricNormal,float roughness,float materialLuma) {
    // Directional/hemisphere diffuse with a GGX specular lobe shared with the
    // cinematic path; no per-building shadow caster or global illumination.
    const float3 lightDirection = normalize(sunDirection);
    const float3 pseudoNormal = normalize(geometricNormal);
    float3 relativeWorld=worldPosition;
    relativeWorld.xz-=cameraOriginXZ;
    const float3 viewToEye=normalize(cameraEyeRelative-relativeWorld);
    const float diffuse = saturate(dot(normalize(pseudoNormal), lightDirection));
    const float ageLift = 1.0f + 0.04f * ((flags >> 4) & 3);
    const float wet=weatherWetness();
    const float cloudSun=cinemaCloudShadow(worldPosition,lightDirection,
        waterTuning.w,vegetationTuning.w,wet);
    const float castShadow = shadowFactor(worldPosition, pseudoNormal);
    const float shadow = castShadow*cloudSun;
    const float3 lighting = sceneAmbientColor() * (0.92f * ageLift) * shadowIndirectScale(castShadow, wet) +
        sunColor * ((diffuse * 0.72f + .30f * saturate(pseudoNormal.y) * eveningLightWeight()) * shadow * daylight);
    const float3 moonDirection = normalize(float3(-lightDirection.x, max(0.32f, lightDirection.y), -lightDirection.z));
    const float moonDiffuse = saturate(dot(normalize(pseudoNormal), moonDirection));
    const float3 moonColor = sceneMoonIrradiance();
    const float rim = pow(1.0f-saturate(dot(pseudoNormal,viewToEye)), 3.0f) *
        pow(saturate(dot(-viewToEye,lightDirection)), 2.0f) * eveningLightWeight();
    const float3 rimLight = color * sunColor * rim * shadow * daylight * .35f;
    const float broadSpec = cinemaSpecularLobe(pseudoNormal, viewToEye, lightDirection,
        roughness, .04f);
    const float moonSpec = cinemaSpecularLobe(pseudoNormal, viewToEye, moonDirection,
        roughness, .04f);
    if (cinemaEnabled()) {
        // Perspective glazing needs the ray from this fragment to the real
        // eye. A camera-forward constant is only correct at screen centre and
        // sent tower-edge panes toward unrelated dark environment directions.
        float3 cameraRelativeWorld=worldPosition;
        cameraRelativeWorld.xz-=cameraOriginXZ;
        float3 n=geometricNormal, v=normalize(cameraEyeRelative-cameraRelativeWorld);
        if((surface==SurfaceTileRoof||surface==SurfaceMetalRoof) &&
            materialTuning.w <= 1.0f && materialTuning.y > 0.0f)
            n=cinemaBump(n,worldPosition,materialLuma,.018f*materialTuning.y);
        const float sunShadow=shadowFactor(worldPosition,n)*cloudSun;
        float3 result=color*cinemaAmbient(n,daylight, nightFactor * nightAmbientScale(),wet)*sceneIndirectScale()*shadowIndirectScale(castShadow,wet)+
            cinemaDirect(color,n,v,lightDirection,roughness,.04f)*sunColor*3.5f*
                (1-wet*.68f)*daylight*sunShadow;
        result += rimLight + color * sunColor * (.30f * saturate(n.y) * eveningLightWeight() * daylight * sunShadow);
        if (surface==SurfaceWindow) {
            float3 reflected=reflect(-v,n);
            // The window atlas supplies restrained pane variation, while the
            // analytic environment supplies readable glazing.  Do not use a
            // darkness mask: it made dark atlas texels remain black stickers.
            float3 chosen;
            [branch] if(buildingGlassEnabled())
                chosen=buildingGlassRadiance(reflected,worldPosition,dot(n,v),true);
            else chosen=cinemaArchitecturalGlazing(reflected,lightDirection,
                sunColor,daylight,wet,roughness,dot(n,v));
            if(debugMode==19U) return chosen;
            result+=chosen;
        }
        else result+=cinemaSurfaceEnvironment(n,v,lightDirection,sunColor,
            daylight,wet,roughness,.04f);
        if(surface==SurfaceWall) {
            result+=buildingFacadeBounce(color,n);
            if(buildingFacadeContrastEnabled()) result*=buildingFacadeContrast(color,n);
        }
        return result;
    }
    float3 lit=saturate(color * (lighting + moonColor * moonDiffuse * 0.34f) +
        broadSpec * 0.72f * sunColor * daylight * shadow +
        moonSpec * 0.34f * moonColor);
    lit += rimLight;
    if(surface==SurfaceWindow) {
        const float3 reflected=reflect(-viewToEye,pseudoNormal);
        lit+=buildingGlassEnabled() ? buildingGlassRadiance(reflected,worldPosition,
            dot(pseudoNormal,viewToEye),true) : cinemaArchitecturalGlazing(reflected,lightDirection,
            sunColor,daylight,weatherWetness(),roughness,dot(pseudoNormal,viewToEye));
    }
    else lit+=cinemaSurfaceEnvironment(pseudoNormal,viewToEye,lightDirection,sunColor,
        daylight,weatherWetness(),roughness,.04f);
    if(surface==SurfaceWall) {
        lit+=buildingFacadeBounce(color,pseudoNormal);
        if(buildingFacadeContrastEnabled()) lit*=buildingFacadeContrast(color,pseudoNormal);
    }
    return lit;
}

PixelInput main(VertexInput input) {
    PixelInput output;
    const float rotation = input.rotationScale.x;
    const float scale = input.rotationScale.y;
    const float c = cos(rotation);
    const float s = sin(rotation);
    float3 local = input.position * input.instanceSize * scale;
    if (input.surface == SurfaceFoundation) {
        local.xz = input.position.xz * input.instanceSize.xz * scale;
        local.y = input.position.y * max(0.18f, input.foundationDepth);
    }
    const float3 rotated = float3(local.x * c - local.z * s, local.y, local.x * s + local.z * c);
    output.worldPosition = input.instancePosition + rotated;
    output.baseHeight = input.instancePosition.y;
    if (disasterShake.w > 0.0f && disasterShake.z > 0.0f) {
        const float radial = 1.0f - smoothstep(disasterShake.z * .35f,
            disasterShake.z, distance(input.instancePosition.xz, disasterShake.xy));
        const float flex = saturate(local.y / 24.0f);
        const float wave = sin(disasterTuning.x * 2.7f +
            dot(input.instancePosition.xz, float2(.071f, .047f)));
        output.worldPosition.xz += float2(1.0f, .43f) * wave * flex *
            radial * disasterShake.w * disasterTuning.y * .09f;
    }
    float3 relative = output.worldPosition;
    relative.xz -= cameraOriginXZ;
    output.cameraRelativePosition = relative;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    // Sign artwork is a complete 4:1 composition, not a repeatable facade
    // material. Physical sign meshes own its aspect and must receive UV 0..1.
    output.uv = input.surface == SurfaceSignage ? input.uv :
        input.uv * max(1.0f, input.instanceSize.x * 0.16f);
    output.surface = input.surface; output.assetId = input.assetId; output.visualFlags = input.visualFlags;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    const uint slice = textureSlice(input.surface, input.assetId, input.visualFlags);
    const float textureFootprint = max(length(ddx(input.uv)), length(ddy(input.uv)));
    const float stabilization = smoothstep(0.025f, 0.18f, textureFootprint);
    // Near texels keep their native mip; only minified facades are biased.
    const float lodBias = lerp(0.15f, 2.10f,
        stabilization);
    const float4 detailedColor = sampleMaterialTextureBias(
        float3(input.uv, (float)slice), lodBias);
    const float broadBias = input.surface == SurfaceWindow ? 2.4f : 1.8f;
    const float4 broadColor = sampleMaterialTextureBias(
        float3(input.uv, (float)slice), lodBias + broadBias);
    // Wall photography carries sub-pixel detail that crawls once a facade is
    // minified, so distant facades blend toward a stable mip average. Up close
    // the texel footprint is small and the full photographic detail is kept.
    // Roofs/foundations retain their original sampling.
    const float aerialStabilization=smoothstep(260.0f,1800.0f,cameraWorldHeight);
    const float windowFloor=lerp(.20f,.10f,aerialStabilization);
    const float wallFloor=lerp(.20f,.14f,aerialStabilization);
    const float wallDetail = input.surface == SurfaceWindow ? lerp(0.92f, windowFloor, stabilization) :
        (input.surface == SurfaceWall ? lerp(0.95f, wallFloor, stabilization) : 1.0f);
    float4 color = float4(lerp(broadColor.rgb, detailedColor.rgb, wallDetail),
        detailedColor.a);
    const float decalDistance = length(input.worldPosition.xz - cameraOriginXZ);
    const float weatherFade = materialTuning.w <= 1.0f ?
        (1.0f - smoothstep(75.0f * decalTuning.x,
            260.0f * decalTuning.x, decalDistance)) * decalTuning.y : 0.0f;
    if (weatherFade > .001f &&
        (input.surface == SurfaceWall || input.surface == SurfaceRoof ||
            input.surface == SurfaceTileRoof || input.surface == SurfaceMetalRoof ||
            input.surface == SurfaceFoundation)) {
        const float weatherBroad=cinemaNoise(input.worldPosition.xz/27.0f+
            input.worldPosition.y*.031f);
        const float weatherMedium=cinemaNoise(input.worldPosition.xz/8.5f+
            input.worldPosition.y*.087f+19.0f);
        color.rgb*=1.0f+(-.045f+weatherBroad*.055f+
            (weatherMedium-.5f)*.035f)*weatherFade;
        if (input.surface == SurfaceWall || input.surface == SurfaceFoundation) {
            const float aboveGround = input.worldPosition.y - input.baseHeight;
            const float footDirt = 1.0f - smoothstep(.15f, 2.5f, aboveGround);
            const float runoffCell = cinemaNoise(input.worldPosition.xz * 2.7f + 17.0f);
            const float drip = pow(saturate(runoffCell - .42f), 2.0f) *
                (1.0f - smoothstep(1.0f, 8.0f, aboveGround));
            const float grime = footDirt * (.16f + weatherMedium * .14f) +
                drip * .42f;
            color.rgb *= 1.0f - grime * weatherFade;
            color.rgb=lerp(color.rgb,color.rgb*float3(.77f,.86f,.64f),
                footDirt*smoothstep(.58f,.76f,weatherMedium)*.24f*weatherFade);
        }
    }
    color.rgb = applyVisualState(color.rgb, input.visualFlags);
    const float materialLuma=dot(color.rgb,float3(.2126f,.7152f,.0722f));
    float roughness=buildingSurfaceRoughness(input.surface,slice,
        input.visualFlags,materialLuma);
    if(input.surface==SurfaceWindow) {
        // Daylight glass has stable room-by-room value and a few closed,
        // warm-neutral curtains. The original atlas alone repeated one flat
        // blue-grey value across whole elevations, especially in High mode.
        const int3 roomCell=int3(floor(input.worldPosition/3.1f));
        uint paneHash=buildingHash(input.assetId*0x9e3779b9U ^
            asuint(roomCell.x)*0xc2b2ae35U ^
            asuint(roomCell.y)*0x27d4eb2fU ^
            asuint(roomCell.z)*0x165667b1U);
        const float shade=float(paneHash&255U)/255.0f;
        const float curtain=smoothstep(.60f,.83f,shade);
        const float pane=clamp(materialLuma,.04f,.42f);
        const float3 neutralGlass=lerp(float3(.029f,.034f,.038f),
            float3(.065f,.068f,.067f),smoothstep(.04f,.42f,pane));
        const float3 curtainedGlass=lerp(neutralGlass,
            float3(.065f,.055f,.044f),curtain*.70f);
        color.rgb=lerp(color.rgb,curtainedGlass,cinemaEnabled() ? .85f : .42f);
    }
    float3 normal=cross(ddx(input.cameraRelativePosition),ddy(input.cameraRelativePosition));
    normal*=rsqrt(max(dot(normal,normal),1.e-20f));
    if(dot(normal,-cameraRow2.xyz)<0.0f) normal=-normal;
    if(input.surface==SurfaceWall||input.surface==SurfaceFoundation||
        input.surface==SurfaceTileRoof||input.surface==SurfaceMetalRoof) {
        const uint family=input.surface==SurfaceTileRoof ? 3U :
            input.surface==SurfaceMetalRoof ? 4U : input.surface==SurfaceFoundation ? 0U :
            (slice==87U||slice==94U ? 0U : 1U);
        const float2 construction=urbanConstructionDetail(input.worldPosition,normal,family);
        color.rgb*=1-construction.y*saturate(decalTuning.y);
        normal=cinemaBump(normal,input.cameraRelativePosition,construction.x,materialTuning.y);
    }
    if (materialTuning.w <= 1.0f && materialTuning.y > 0.0f &&
        (input.surface == SurfaceWall || input.surface == SurfaceFoundation)) {
        const float2 ux = ddx(input.uv), uy = ddy(input.uv);
        const float determinant = ux.x * uy.y - ux.y * uy.x;
        if (abs(determinant) > 1.e-6f) {
            const float3 px = ddx(input.cameraRelativePosition);
            const float3 py = ddy(input.cameraRelativePosition);
            const float3 tangent = normalize((px * uy.y - py * ux.y) / determinant);
            const float3 bitangent = normalize((-px * uy.x + py * ux.x) / determinant);
            const float4 detail = buildingNormalMap.SampleBias(buildingSampler,input.uv,lodBias);
            float3 mapped = detail.xyz * 2.0f - 1.0f;
            float detailStrength=materialTuning.y;
            if (cinemaEnabled() && materialResponse.y > .001f) {
                detailStrength*=1.0f-smoothstep(.06f,.24f,textureFootprint);
                roughness=cinemaFilteredRoughness(roughness,detail.a,
                    detailStrength*saturate(materialResponse.y));
            }
            mapped.xy *= detailStrength;
            normal = normalize(tangent * mapped.x + bitangent * mapped.y +
                normal * max(.05f, mapped.z));
        }
    }
    if (debugMode == 0U && (input.surface == SurfaceRoof ||
        input.surface == SurfaceTileRoof || input.surface == SurfaceMetalRoof)) {
        const float cover = snowOnSurface(input.worldPosition, normal);
        if (cover > .001f) {
            const float snow = snowPatchCoverage(cover, input.worldPosition, 1.35f);
            const float relief = snowMicroRelief(input.worldPosition.xz, .26f);
            color.rgb = snowAlbedo(color.rgb, snow) * (1.0f + relief * snow * .12f);
            normal = cinemaBump(normal, input.cameraRelativePosition, relief, .018f * snow);
            roughness = lerp(roughness, .82f, snow);
        }
    }
    const float rainWet = weatherWetness();
    if (rainWet > .001f && input.surface != SurfaceWindow && input.surface != SurfaceSolarPanel) {
        const float groundDamp = 1.0f-smoothstep(.2f,8.0f,max(0.0f,input.worldPosition.y-input.baseHeight));
        const float rainExposure = saturate(normal.y)*.7f+groundDamp*.3f;
        color.rgb *= 1.0f-RAIN_BUILDING_DARKEN*rainWet*rainExposure;
        roughness = lerp(roughness,min(roughness,.36f),rainWet*rainExposure);
    }
    color.rgb = applyCityLighting(color.rgb,input.surface,input.visualFlags,
        input.worldPosition,normal,roughness,materialLuma);
    // Opt-in branch routing diagnostic. The post pass exposes this scene-linear
    // colour directly, so lighting, fog and tone mapping cannot disguise which
    // building pipeline produced a visible pane.
    if (debugMode == 18U)
        return float4(input.surface == SurfaceWindow ? float3(.03f,.82f,.12f) :
            float3(.22f,.22f,.22f),1.0f);
    if (debugMode == 19U && input.surface != SurfaceWindow)
        return float4(.008f,.008f,.008f,1.0f);
    if (input.surface == SurfaceWindow && nightFactor > 0.001f) {
        // A whole tower no longer switches on as one rectangle. Hash a stable
        // room-sized world cell with the asset/window variants, then apply a
        // use-aware schedule. This mirrors authored-growable windows while
        // keeping the procedural instanced path free of per-room geometry.
        const int roomX = int(floor(input.worldPosition.x / 3.1f));
        const int roomY = int(floor(input.worldPosition.y / 3.0f));
        const int roomZ = int(floor(input.worldPosition.z / 3.1f));
        uint roomHash = buildingHash(input.assetId * 0x9e3779b9U ^
            ((input.visualFlags >> 16U) & 15U) * 0x85ebca6bU);
        roomHash = buildingHash(roomHash ^ asuint(roomX) * 0xc2b2ae35U);
        roomHash = buildingHash(roomHash ^ asuint(roomY) * 0x27d4eb2fU);
        roomHash = buildingHash(roomHash ^ asuint(roomZ) * 0x165667b1U);
        const uint use = input.assetId < 10U ? 0U : input.assetId < 20U ? 1U :
            input.assetId < 30U ? 2U : input.assetId < 40U ? 1U : 3U;
        // Window UVs can span a facade. World-metre bays retain one room per
        // 3.1 x 3.0 m; derivatives and distance integrate them at far LOD.
        const float horizontal=abs(normal.x)>abs(normal.z)?input.worldPosition.z:input.worldPosition.x;
        const float2 roomUv=float2(horizontal/3.1f,-input.worldPosition.y/3.0f);
        float selected;float3 tint;
        nightRoomAppearance(roomUv,use,roomHash,selected,tint);
        color.rgb+=tint*selected*nightRoomRadiance(roomUv,input.worldPosition,roomHash,use)*
            2.8f*nightFactor*disasterTuning.w*nightWindowEmissionScale();
    }
    if (input.surface == SurfaceWall && nightFactor > 0.001f) {
        // Past block scale, a room-sized window quad is smaller than one
        // pixel and disappears even though the building body is still the
        // authoritative LOD. Preserve its integrated luminous energy on the
        // wall carrier; the stable coarse cells read as occupied floors, not
        // as white emissive buildings, and fade out before street distance.
        const float farWindowBlend = smoothstep(420.0f, 1100.0f,
            cameraWorldHeight);
        const int cellX = int(floor(input.worldPosition.x / 13.0f));
        const int cellY = int(floor(input.worldPosition.y / 6.0f));
        const int cellZ = int(floor(input.worldPosition.z / 13.0f));
        uint farHash = buildingHash(input.assetId * 0x9e3779b9U ^
            asuint(cellX) * 0xc2b2ae35U ^ asuint(cellY) * 0x27d4eb2fU ^
            asuint(cellZ) * 0x165667b1U);
        const float occupied = float(farHash & 0xffffU) / 65535.0f;
        const float farDensity = nightFarDensity(input.assetId < 10U ? 0U :
            input.assetId < 20U ? 1U : input.assetId < 30U ? 2U :
            input.assetId < 40U ? 4U : 3U);
        const float occupancyShift = (1.0f - farDensity) * 0.24f;
        const float activeFloor = smoothstep(0.56f + occupancyShift,
            0.78f + occupancyShift, occupied);
        const uint farUse=input.assetId<10U ? 0U : input.assetId<20U ? 1U :
            input.assetId<30U ? 2U : input.assetId<40U ? 1U : 3U;
        const float3 farTint=nightRoomMeanTint(farUse);
        color.rgb += farTint * (0.028f + activeFloor * 0.22f) *
            farWindowBlend * nightFactor * disasterTuning.w *
            saturate(farDensity)*nightWindowEmissionScale();
    }
    // Shared post-process atmosphere owns distance extinction.
    const float informationViewStrength=informationViewStrengthValue();
    if (informationViewStrength > 0.001f) {
        const float luminance = dot(color.rgb, float3(0.299f, 0.587f, 0.114f));
        const float3 backdrop = luminance * float3(0.52f, 0.60f, 0.64f);
        color.rgb = lerp(color.rgb, backdrop, informationBackdropAmount(informationViewStrength));
    }
    if(informationRegionsEnabled!=0U && informationDrawMode==1U)
        color.rgb=applyInformationColor(color.rgb,input.worldPosition,normal,sunDirection,false,false);
    if (debugMode == 0U) {
        color.rgb += float3(1.0f, .63f, .28f) *
            disasterExplosionLight(input.worldPosition.xz,
                input.worldPosition.y) * 2.2f;
    }
    if(cinemaEnabled() && input.surface==SurfaceWindow && color.a>=.999f) color.a=1.4f;
    return color;
}
