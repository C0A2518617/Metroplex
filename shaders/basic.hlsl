#ifndef METROPLEX_WIND_HDR_V1
#define METROPLEX_WIND_HDR_V1 0
#endif
// Compile heavy glass work only into its explicitly selected PSO.
#ifndef METROPLEX_COLOURED_GLAZING
#define METROPLEX_COLOURED_GLAZING 0
#endif
#ifndef METROPLEX_GLASS_SCENE_REFLECTION
#define METROPLEX_GLASS_SCENE_REFLECTION 0
#endif
// Only the budget-selected authored opaque PSOs compile this specialization.
// Coverage, alpha sampling and baked-LOD decisions must remain identical.
#ifndef METROPLEX_AUTHORED_LIGHT
#define METROPLEX_AUTHORED_LIGHT 0
#endif

#include "vehicle_material.h"
#include "station_material.h"
#include "station_lighting.h"
#include "road_actor_layout.h"
#include "junction_signal_phase.h"
#include "maintenance_cover_material.h"
#include "parcel_material.h"
#include "glazing_optics.h"
#include "retail_operations.h"
#include "minamo_lighting.hlsli"
#include "retail_surface_wear.h"
#include "vegetation_lod.h"
#include "vegetation_billboard.h"
#include "vegetation_terrain_normal.h"
#include "woodland_palette.hlsli"
#include "information_view.hlsli"

struct VertexInput {
    float3 position : POSITION;
    float4 vertexColor : COLOR0;
    float2 roadCoordinates : TEXCOORD0;
    uint roadProfile : ROAD_PROFILE;
    uint roadFlags : ROAD_FLAGS;
    uint assetMaterial : ASSET_MATERIAL;
    uint authoredTextureId : AUTHORED_TEXTURE_ID;
#if METROPLEX_WIND_HDR_V1
    float emissionHdrV1 : EMISSION_HDR_V1;
#endif
    uint traffic : TRAFFIC0;
};

float4 trafficColor(uint value) {
    if (value == 29) return float4(0.08f, 0.42f, 0.90f, 1.0f);
    if (value == 30) return float4(0.02f, 0.16f, 0.72f, 1.0f);
    if (value == 31) return float4(0.82f, 0.10f, 0.10f, 1.0f);
    if (value == 20) return float4(0.07f, 0.22f, 0.42f, 1.0f);
    if (value == 22) return float4(0.10f, 0.28f, 0.36f, 1.0f);
    if (value == 23) return float4(0.08f, 0.20f, 0.28f, 1.0f);
    if (value == 21) return float4(0.66f, 0.30f, 0.88f, 1.0f);
    // Satellite/overview structures use subdued roof colors instead of zone
    // colors. Their real footprint and land use drive the aerial composite.
    if (value == 42) return float4(0.38f, 0.40f, 0.42f, 1.0f); // residential
    if (value == 43) return float4(0.31f, 0.35f, 0.38f, 1.0f); // commercial
    if (value == 44) return float4(0.48f, 0.46f, 0.41f, 1.0f); // industrial
    if (value == 45) return float4(0.34f, 0.37f, 0.39f, 1.0f); // mixed
    if (value == 46) return float4(0.28f, 0.32f, 0.37f, 1.0f); // office
    if (value == 47) return float4(0.14f, 0.15f, 0.16f, 1.0f); // overview road
    if (value == 48) return float4(0.20f, 0.19f, 0.18f, 1.0f); // overview rail
    if (value == 49) return float4(0.36f, 0.37f, 0.36f, 1.0f); // overview station
    if (value >= 10 && value <= 16) {
        float t = (value - 10) / 6.0f;
        return float4(0.10f + 0.18f * t, 0.22f + 0.30f * t, 0.12f + 0.12f * t, 1.0f);
    }
    if (value == 255) return float4(0.15f, 0.85f, 1.0f, 1.0f);
    // Values 1-5 only exist while the traffic information view is active.
    // Keep 0 as ordinary asphalt and make every congestion band legible.
    if (value == 0) return float4(0.13f, 0.15f, 0.18f, 1.0f);
    if (value == 1) return float4(0.10f, 0.78f, 0.42f, 1.0f);
    if (value == 2) return float4(0.65f, 0.82f, 0.18f, 1.0f);
    if (value == 3) return float4(0.98f, 0.68f, 0.10f, 1.0f);
    if (value == 4) return float4(0.96f, 0.28f, 0.10f, 1.0f);
    return float4(0.72f, 0.04f, 0.12f, 1.0f);
}

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float3 worldPosition : TEXCOORD0;
    nointerpolation uint traffic : TEXCOORD1;
    float2 roadCoordinates : TEXCOORD2;
    nointerpolation uint roadProfile : TEXCOORD3;
    nointerpolation uint roadFlags : TEXCOORD4;
    float4 materialTint : TEXCOORD5;
    nointerpolation uint assetMaterial : TEXCOORD6;
    float3 cameraRelativePosition : TEXCOORD7;
    float3 foliageNormal : TEXCOORD8;
    nointerpolation uint2 vegetationData : TEXCOORD9;
    nointerpolation uint authoredTextureId : TEXCOORD14;
    nointerpolation uint2 authoredTextureBinding : TEXCOORD15;
    nointerpolation float4 retailCircuits : TEXCOORD10; // Per-primitive work/sales/emission/state.
    float3 retailLowIrradiance : TEXCOORD11; // Low uses vertex lighting; High/Photo retain per-pixel falloff.
    nointerpolation float3 canopyAnchor : TEXCOORD16;
    nointerpolation float roadSnowWear : TEXCOORD17;
    float4 canopyLighting : TEXCOORD13; // world terrain normal; interpolated cloud visibility
#if METROPLEX_WIND_HDR_V1
    nointerpolation float emissionHdrV1 : TEXCOORD12;
#endif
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

cbuffer RoadTextureConstants : register(b1) { uint roadTextureSliceCountRaw; };
Texture2DArray roadTextures : register(t0);
Texture2DArray forestImpostorAtlas : register(t15);
Texture2DArray propImpostorAtlas : register(t8);
Texture2DArray japaneseRoadSignAtlas : register(t9);
Texture2D<float4> roadNormalMap : register(t7);
Texture2D<float4> opaqueScene : register(t2);
Texture2D<float> opaqueDepth : register(t3);
SamplerState roadTextureSampler : register(s0);
#define AUTHORED_LEGACY_TEXTURE roadTextures
#define AUTHORED_TEXTURE_SAMPLER roadTextureSampler
#define AUTHORED_TEXTURE_COUNT_RAW roadTextureSliceCountRaw
#include "authored_texture_pool.hlsli"
#include "building_surface_texture.h"
#define roadTextureSliceCount (roadTextureSliceCountRaw & authored_texture_count_mask)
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

// Water is drawn in its own pass with clipping disabled, so the last four
// terrain constants safely carry water-only camera/time data without growing
// the already full 64-DWORD root signature.
#define cameraEyeRelative float3(clipMinX, clipMinZ, clipMaxX)
#define waterAnimationTime clipMaxZ

#include "sun_shadow.hlsli"

float informationViewStrengthValue() { return fmod(informationWeatherPacked, 2.0f); }
float weatherWetness() { return fmod(floor(informationWeatherPacked * 0.5f + 0.0001f),2.0f); }
bool cinemaEnabled() { return informationWeatherPacked >= 4.0f; }
#include "cinematic.hlsli"

float3 roughVehiclePaintEnvironment(float3 reflected, float3 sun, float3 tint,
    float day, float wet, float roughness) {
    // Integrate a small, stable cone instead of pasting a sharp sky/cloud
    // image onto paint. This runs only on explicitly coated vehicle bodies.
    const float3 axis=abs(reflected.y)<.95f ? float3(0,1,0) : float3(1,0,0);
    const float3 tangent=normalize(cross(axis,reflected));
    const float3 bitangent=cross(reflected,tangent);
    const float spread=max(.08f,roughness*.85f);
    return (cinemaGlazingEnvironment(reflected,sun,tint,day,wet)+
        cinemaGlazingEnvironment(normalize(reflected+tangent*spread),sun,tint,day,wet)+
        cinemaGlazingEnvironment(normalize(reflected-tangent*spread),sun,tint,day,wet)+
        cinemaGlazingEnvironment(normalize(reflected+bitangent*spread),sun,tint,day,wet)+
        cinemaGlazingEnvironment(normalize(reflected-bitangent*spread),sun,tint,day,wet))*.20f;
}

#include "scene_lighting.hlsli"

uint hash_u32(uint value) {
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value;
}

float hash_corner(int x, int z, uint seed) {
    uint h = hash_u32(asuint(x) ^ seed);
    h = hash_u32(h ^ asuint(z) * 0x9e3779b9U);
    return float(h) * (1.0f / 4294967295.0f);
}

float water_hash01(float2 world, uint seed, float scale) {
    const float2 grid = world / max(scale, 1.0f);
    const int2 cell = int2(floor(grid));
    const float2 f = grid - float2(cell);
    const float2 t = f * f * (3.0f - 2.0f * f);
    const float a = hash_corner(cell.x, cell.y, seed);
    const float b = hash_corner(cell.x + 1, cell.y, seed);
    const float c = hash_corner(cell.x, cell.y + 1, seed);
    const float d = hash_corner(cell.x + 1, cell.y + 1, seed);
    return lerp(lerp(a, b, t.x), lerp(c, d, t.x), t.y);
}

float2 water_scene_dimensions() {
    uint width, height;
    opaqueScene.GetDimensions(width, height);
    return float2(max(width, 1U), max(height, 1U));
}

float4 load_opaque_scene(float2 uv) {
    const float2 dimensions = water_scene_dimensions();
    const int2 pixel = int2(clamp(uv * dimensions, float2(0.0f, 0.0f), dimensions - 1.0f));
    return opaqueScene.Load(int3(pixel, 0));
}

float load_opaque_depth(float2 uv) {
    uint width, height;
    opaqueDepth.GetDimensions(width, height);
    const float2 dimensions = float2(max(width, 1U), max(height, 1U));
    const int2 pixel = int2(clamp(uv * dimensions, float2(0.0f, 0.0f), dimensions - 1.0f));
    return opaqueDepth.Load(int3(pixel, 0));
}

// Solve clip-space rows directly, covering perspective and orthographic
// cameras without adding a second inverse matrix to the root constants.
bool water_bed_position(float2 uv,float depth,out float3 position) {
    const float3 ndc=float3(uv.x*2-1,1-uv.y*2,depth);
    const float4 a=cameraRow0-ndc.x*cameraRow3;
    const float4 b=cameraRow1-ndc.y*cameraRow3;
    const float4 c=cameraRow2-ndc.z*cameraRow3;
    const float determinant=dot(a.xyz,cross(b.xyz,c.xyz));
    position=0;
    if(depth>=.999999f || abs(determinant)<1.e-16f) return false;
    position=(-a.w*cross(b.xyz,c.xyz)-b.w*cross(c.xyz,a.xyz)-
        c.w*cross(a.xyz,b.xyz))/determinant;
    return all(isfinite(position));
}

// Bound screen-space reflection to validated opaque depth intersections.
// Camera-relative coordinates support both the orthographic editor and gameplay.
bool glass_project(float3 p, out float2 uv, out float gap) {
    const float4 q = float4(p, 1);
    const float4 clip = float4(dot(cameraRow0,q),dot(cameraRow1,q),
        dot(cameraRow2,q),dot(cameraRow3,q));
    uv = float2(clip.x, -clip.y) / max(clip.w,1.e-6f) * .5f + .5f;
    gap = -1.e6f;
    if (clip.w <= 0 || any(uv <= .002f) || any(uv >= .998f)) return false;
    const float depth = load_opaque_depth(uv);
    if (depth >= .99999f) return false;
    const float perspective = dot(cameraRow3.xyz,cameraRow3.xyz);
    if (perspective < 1.e-10f)
        gap = (clip.z / clip.w - depth) / max(length(cameraRow2.xyz),1.e-8f);
    else {
        const float a = dot(cameraRow2.xyz,cameraRow3.xyz) / perspective;
        const float b = cameraRow2.w - a * cameraRow3.w;
        const float denominator = depth-a;
        if (abs(denominator) < 1.e-8f) return false;
        gap = clip.w - b / denominator;
    }
    return true;
}

float3 glass_scene_reflection(float3 origin, float3 direction, float3 fallback) {
    float previous = .08f;
    float2 uv; float previousGap;
    bool previousValid = glass_project(origin+direction*previous,uv,previousGap);
    [loop] for (uint i=0U;i<16U;++i) {
        const float t = .15f + .25f * (i+1U) * (i+1U);
        float gap;
        const bool valid = glass_project(origin+direction*t,uv,gap);
        if (valid && previousValid && previousGap < 0 && gap >= 0) {
            float low=previous, high=t;
            [unroll] for(uint j=0U;j<6U;++j) {
                const float mid=(low+high)*.5f;
                float2 midUv;float midGap;
                if(glass_project(origin+direction*mid,midUv,midGap) && midGap>=0)
                    high=mid;
                else low=mid;
            }
            float2 hitUv;float hitGap;
            if(glass_project(origin+direction*high,hitUv,hitGap) &&
                hitGap>=0 && hitGap < .12f+.003f*high) {
                // Fade only confidence near the screen boundary, not artwork.
                const float edge=min(min(hitUv.x,hitUv.y),min(1-hitUv.x,1-hitUv.y));
                return lerp(fallback,load_opaque_scene(hitUv).rgb,saturate(edge*25));
            }
        }
        previous=t;previousGap=gap;previousValid=valid;
    }
    return fallback;
}

bool trace_water_reflection(float3 origin, float3 direction, out float3 reflection) {
    const int maximumSteps = shadowQuality > 1.5f ? 28 : (shadowQuality > 0.5f ? 18 : 10);
    float distanceAlongRay = max(0.65f, cameraWorldHeight * 0.0025f);
    const float maximumDistance = clamp(cameraWorldHeight * 1.35f, 80.0f, 1800.0f);
    [loop] for (int step = 0; step < 28; ++step) {
        if (step >= maximumSteps || distanceAlongRay > maximumDistance) break;
        const float3 rayPosition = origin + direction * distanceAlongRay;
        const float4 world = float4(rayPosition, 1.0f);
        const float4 clip = float4(dot(cameraRow0, world), dot(cameraRow1, world),
            dot(cameraRow2, world), dot(cameraRow3, world));
        if (clip.w <= 0.0f) break;
        const float3 ndc = clip.xyz / clip.w;
        const float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
        if (any(uv <= 0.002f) || any(uv >= 0.998f)) break;
        const float sceneDepth = load_opaque_depth(uv);
        const float delta = ndc.z - sceneDepth;
        const float thickness = 0.0018f + distanceAlongRay / maximumDistance * 0.009f;
        if (sceneDepth < 0.9998f && delta >= -0.001f && delta <= thickness) {
            reflection = load_opaque_scene(uv).rgb;
            return true;
        }
        distanceAlongRay += max(0.75f, distanceAlongRay * 0.16f);
    }
    reflection = 0.0f.xxx;
    return false;
}

#include "combustion_effects.h"

bool buildingFireParticle(uint material) {
    return material >= 0x46495210U && material <= 0x46495212U;
}

// Analytic curl of a trigonometric vector potential. Each component is
// independent of its own axis, making the field divergence free.
float3 fireCurl(float3 p) {
    return float3(cos(p.y + 1.7f) - sin(p.z + .4f),
        cos(p.z + 2.3f) - sin(p.x + .8f),
        cos(p.x + 1.1f) - sin(p.y + 1.4f));
}

float fireNoise(float2 p) {
    const float2 cell = floor(p), f0 = frac(p);
    const float2 f = f0 * f0 * (3 - 2 * f0);
    const float4 hash = frac(sin(float4(dot(cell,float2(127.1f,311.7f)),
        dot(cell+float2(1,0),float2(127.1f,311.7f)),
        dot(cell+float2(0,1),float2(127.1f,311.7f)),
        dot(cell+1,float2(127.1f,311.7f)))) * 43758.5453f);
    return lerp(lerp(hash.x,hash.y,f.x),lerp(hash.z,hash.w,f.x),f.y);
}

PixelInput main(VertexInput input) {
    PixelInput output;
    const bool roadWire = input.assetMaterial == 0x57495245U && input.roadProfile != 0U &&
        ((input.roadFlags >> 8U) & 255U) == 14U;
    const bool railWire = input.traffic == 21U && input.assetMaterial == (1U << 6U);
    const uint wireOffset = roadWire || railWire ? input.authoredTextureId : 0U;
    if (roadWire || railWire) input.authoredTextureId = 0U;
    output.canopyLighting=float4(0.0f,0.0f,0.0f,-1.0f);
    output.canopyAnchor=0.0f.xxx;
    // The exact grass marker avoids treating packed tree leaf normals as turf.
    if (input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial & 0xffff0000U)==0x08040000U)
        input.vertexColor.rgb = applySeasonalTurf(input.vertexColor.rgb, 1.0f);
    const bool stableBicycle=input.traffic==254U && input.roadProfile==0xe5000000U;
    if(stableBicycle)input.roadProfile=0U;
    const uint bakedProfile = input.traffic==254U &&
        (input.roadProfile&0xfe000000U)==0xe6000000U ? input.roadProfile : 0U;
    if(bakedProfile!=0U)input.roadProfile=0U;
#if METROPLEX_WIND_HDR_V1
    output.emissionHdrV1 = input.emissionHdrV1;
#endif
    const bool referenceHouse=input.traffic==254U && (input.roadFlags&0x80000000U)!=0U &&
        (input.assetMaterial&(1U<<25U))!=0U && (input.roadProfile&0xc0000000U)==0xc0000000U;
    const bool referenceCafe=input.traffic==254U && (input.roadFlags&0x80000000U)!=0U &&
        (input.assetMaterial&(1U<<25U))!=0U && (input.roadProfile&0xc0000000U)==0x80000000U;
    const bool referenceWorkshop=input.traffic==254U && (input.roadFlags&0x80000000U)!=0U &&
        (input.assetMaterial&(1U<<31U))!=0U && (input.roadProfile&0xc0000000U)==0x40000000U &&
        !retail_profile(input.roadProfile,input.assetMaterial);
    const bool referenceIndustrial=input.traffic==254U && (input.roadFlags&0x80000000U)!=0U &&
        (input.assetMaterial&(1U<<31U))!=0U && (input.roadProfile&0xf0000000U)==0x20000000U;
    const bool referenceRetail=input.traffic==254U && (input.roadFlags&0x80000000U)!=0U &&
        retail_profile(input.roadProfile,input.assetMaterial);
    const uint retailWear=retail_wear_profile(input.roadProfile,input.assetMaterial)?retail_wear_semantic(input.roadProfile):0U;
    const bool tallRetail=referenceRetail && (input.roadProfile&0xf0000000U)==0x50000000U;
    const uint retailMetadata=(retail_schedule_index(input.roadProfile)<<3U)|retail_role(input.roadProfile)|(retailWear<<5U)|(tallRetail?256U:0U);
    const float retailSpan=(tallRetail||retailWear==7U)?64.0f:16.0f;
    const float3 retailLocal=float3(float(input.roadProfile&255U)*(retailSpan/255.0f)-retailSpan*.5f,
        float((input.roadProfile>>8U)&127U)*((tallRetail?64.0f:retailWear==7U?128.0f:retailWear==6U?32.0f:8.0f)/127.0f),
        float((input.roadProfile>>15U)&255U)*(retailSpan/255.0f)-retailSpan*.5f);
    output.retailCircuits=0;
    output.retailLowIrradiance=0;
    [branch] if(tallRetail) {
        const uint schedule=retail_schedule_index(input.roadProfile);
        const float hour=lightPadding0*24.0f;
        output.retailCircuits=float4(minamo_circuit_factor(5U,schedule,hour),
            minamo_circuit_factor(7U,schedule,hour),
            minamo_circuit_factor(retail_role(input.roadProfile),schedule,hour),
            float(retail_state(schedule,hour)));
        [branch] if(!cinemaEnabled())output.retailLowIrradiance=minamoRetailIrradiance(retailLocal,output.retailCircuits,nightFactor);
    }
    const uint industrialIndex=(input.roadProfile>>24U)&15U;
    const float3 industrialLocal=float3(input.roadProfile&255U,
        (input.roadProfile>>8U)&255U,(input.roadProfile>>16U)&255U)*(64.0f/255.0f)-32.0f;
    const float3 houseLocal=float3(input.roadProfile&1023U,
        (input.roadProfile>>10U)&1023U,(input.roadProfile>>20U)&1023U)*(16.0f/1023.0f)-8.0f;
    if(referenceHouse || referenceCafe || referenceWorkshop || referenceIndustrial || referenceRetail) input.roadProfile=0U;
    // Only explicitly tagged hanging conductors move. Poles, attachments and
    // span endpoints remain fixed; UVs store span t and a stable span phase.
    // Static sun-shadow pages retain their last sampled cable position. The
    // at-most 4 cm phase difference is a bounded approximation; never invalidate the city
    // shadow cache or rebuild wire meshes to chase this ambient animation.
    if (roadWire && vegetationTuning.z >= 1.0f) {
        const float t=saturate(input.roadCoordinates.x);
        const float envelope=16.0f*t*t*(1.0f-t)*(1.0f-t);
        const float distanceToFocus=length(input.position.xz-cameraOriginXZ);
        const float fade=(1.0f-smoothstep(80.0f,240.0f,distanceToFocus))*
            (1.0f-smoothstep(350.0f,850.0f,cameraWorldHeight));
        const float phase=input.roadCoordinates.y;
        const float sway=(sin(waterTuning.w*.48f+phase)+
            .28f*sin(waterTuning.w*.81f+phase*1.31f))*.012f;
        input.position.xz+=float2(.93478f,.35522f)*sway*envelope*fade*
            (1.0f+weatherWetness()*.25f);
    }
    const bool smoke=input.assetMaterial==0x534d4b45U;
    float smokeOpacity=0;
    const bool fire = buildingFireParticle(input.assetMaterial);
    float fireOpacity = 0;
    float smokeAge = 0;
    // The same prevailing breeze shapes all nearby sources; the seeded curl
    // adds billows without sending adjacent puffs in unrelated directions.
    const float3 wind = float3(.94f,0,.34f);
    if (fire) {
        const float phase = float(input.roadProfile & 65535U) / 65536.0f;
        const float scale = input.vertexColor.r;
        const float intensity = input.vertexColor.g;
        const float sourceDistance=length(input.position-
            float3(cameraOriginXZ.x,0,cameraOriginXZ.y)-cameraEyeRelative);
        const float t = waterAnimationTime;
        const float3 right = normalize(cameraRow0.xyz), up = normalize(cameraRow1.xyz);
        const float2 uv = input.roadCoordinates;
        const float3 rnd = float3(input.roadFlags & 255U,
            (input.roadFlags >> 8U) & 255U,(input.roadFlags >> 16U) & 255U)/255.0f;
        if (input.assetMaterial == 0x46495210U) {
            const bool attached=input.vertexColor.b<0;
            const float age=attached ? 0 : combustion_age(t,phase,8.5f+rnd.x*2.5f);
            smokeAge=age;
            const float growth=attached ? .60f : combustion_smoke_growth(age);
            const float radius=scale*growth*(.68f+intensity*.32f);
            const float plumeHeight=clamp(input.vertexColor.a*2.3f,scale*6,scale*15);
            const float rise=combustion_smoke_rise(age);
            const float3 curl=fireCurl(float3(age*5+rnd.x*7,rnd.y*9,t*.18f+rnd.z*5));
            input.position+=wind*scale*(rise*2.6f)+float3(0,rise*plumeHeight,0)+
                float3(curl.x,0,curl.z)*scale*age*.38f;
            // The attached layer starts exactly at the authored roof/outlet.
            // New moving puffs rise slowly until their smooth birth completes.
            const float halfHeight=attached ? combustion_attached_half_height(radius,plumeHeight) :
                radius*(.98f+rnd.z*.16f);
            input.position+=right*uv.x*radius+up*(uv.y+1)*halfHeight;
            const float life=attached ? .24f : combustion_smoke_life(age)*(1-age*.35f);
            fireOpacity=life*(.24f+intensity*.34f);
        } else if (input.assetMaterial == 0x46495211U) {
            const float pulse = .84f + .10f*sin(t*(4+rnd.x*3)+phase*39) +
                .06f*sin(t*11+phase*71);
            const float radius = scale*(.42f+intensity*.58f)*pulse;
            const bool baseFire=input.vertexColor.b>.5f;
            const float height = radius*(baseFire ? .74f+rnd.z*.20f : 1.8f+rnd.z*.8f);
            const float v = uv.y*.5f+.5f;
            // Zero displacement at the source. Sway/advection grows upward,
            // preserving the attached white-hot foot as tongues roll above it.
            input.position += (wind*.22f+float3(sin(t*2.6f+phase*17)*.19f,0,
                cos(t*2.2f+phase*23)*.13f))*radius*v*v;
            const float3 verticalRight = normalize(float3(right.x,0,right.z));
            input.position += verticalRight*uv.x*radius + float3(0,v*height,0);
            fireOpacity = (.54f+intensity*.36f)*(.88f+rnd.y*.12f);
        } else {
            const float life = .85f+rnd.x*1.35f;
            const float age = combustion_age(t,phase,life);
            const float elapsed = age*life;
            const float3 curl = fireCurl(float3(age*4+rnd.x*21,rnd.y*17,age*3+rnd.z*19));
            const float3 velocity = float3((rnd.x-.45f)*1.4f,2.2f+rnd.y*2.2f,(rnd.z-.5f)*1.4f);
            input.position += scale*(velocity*elapsed + wind*.22f*elapsed*elapsed +
                float3(0,-.55f*elapsed*elapsed,0) + curl*age*.30f);
            const float radius = clamp(scale*(.007f+rnd.z*.010f),.014f,.065f);
            input.position += right*uv.x*radius + up*uv.y*radius*(1+rnd.y*.7f);
            fireOpacity = smoothstep(0,.06f,age)*(1-smoothstep(.28f,1,age))*intensity*
                combustion_distance_fade(sourceDistance,180.0f)*saturate(vegetationTuning.z);
        }
        // The event's existing quantized intensity also fades ignition and
        // extinction, avoiding a half-opaque flame at the smallest nonzero bin.
        fireOpacity*=combustion_smooth(0,.20f,intensity)*combustion_distance_fade(sourceDistance,
            input.assetMaterial==0x46495211U ? 1200.0f : 5000.0f);
    }
    if(smoke) {
        const float sourceDistance=length(input.position-
            float3(cameraOriginXZ.x,0,cameraOriginXZ.y)-cameraEyeRelative);
        const float3 rnd=float3(input.roadFlags&255U,(input.roadFlags>>8U)&255U,
            (input.roadFlags>>16U)&255U)/255.0f;
        const float age=combustion_age(waterAnimationTime,
            float(input.roadProfile&65535U)/65536.0f,5.5f+rnd.x);
        smokeAge=age;
        const float rise=combustion_industrial_rise(age);
        const float radius=combustion_industrial_radius(age);
        const float3 curl=fireCurl(float3(age*4+rnd.x*5,rnd.y*7,waterAnimationTime*.18f));
        input.position+=wind*rise*5.0f+float3(curl.x*age*.18f,rise*10.0f,curl.z*age*.18f);
        input.position+=normalize(cameraRow0.xyz)*input.roadCoordinates.x*radius+
            normalize(cameraRow1.xyz)*input.roadCoordinates.y*radius;
        smokeOpacity=combustion_smoke_life(age)*(.45f-age*.06f)*
            combustion_distance_fade(sourceDistance,1300.0f);
    }
    if (input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial&0xffff0000U)==0x08040000U) {
        const float3 relativeGrass=float3(input.position.x-cameraOriginXZ.x,
            input.position.y,input.position.z-cameraOriginXZ.y);
        const float depth=dot(cameraRow3,float4(relativeGrass,1));
        const float fade=(1.0f-smoothstep(45.0f,70.0f,depth))*
            (1.0f-smoothstep(100.0f,200.0f,cameraWorldHeight));
        const float root=asfloat(input.roadFlags);
        input.position.y=root+(input.position.y-root)*fade-.04f*(1.0f-fade);
    }
    if (input.traffic == 254U && input.roadProfile == 0U &&
        (input.assetMaterial & (1U << 27U)) != 0U &&
        (input.assetMaterial & 0x30000000U) == 0U) {
        const float phase = float(input.assetMaterial & 255U) * .02464f;
        const float flex = float((input.assetMaterial >> 8U) & 255U) / 255.0f;
        const float sway = sin(waterAnimationTime * 1.1f + phase) * .055f +
            sin(waterAnimationTime * 2.3f + phase * 1.7f) * .012f;
        input.position.xz += float2(1.0f,.38f) * sway * flex * flex;
    }
    // Authored growable bodies carry the window-schedule bit. Their streamed
    // world vertices have no retained local origin, so keep this displacement
    // small; instanced buildings above use true height-dependent flex.
    if (disasterShake.w > 0.0f && disasterShake.z > 0.0f &&
        (input.assetMaterial & (1U << 22U)) != 0U &&
        input.roadProfile == 0U) {
        const float radial = 1.0f - smoothstep(disasterShake.z * .35f,
            disasterShake.z, distance(input.position.xz, disasterShake.xy));
        const float wave = sin(disasterTuning.x * 2.7f +
            dot(input.position.xz, float2(.071f, .047f)));
        input.position.xz += float2(1.0f, .43f) * wave * radial *
            disasterShake.w * disasterTuning.y * .022f;
    }
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    float4 world = float4(relative, 1.0f);
    [branch] if (wireOffset != 0U && clipPad != 0x57495253U && gpuWorkTuning.w > 0.f) {
        const int packed = int(wireOffset);
        const float3 offset = float3((packed << 22) >> 22, (packed << 12) >> 22,
            (packed << 2) >> 22) / 1024.0f;
        const float metresPerPixel = 2.0f * max(0.0f, dot(cameraRow3, world)) /
            max(1.0f, gpuWorkTuning.w * length(cameraRow1.xyz));
        // Keep the conductors distinct when adjacent wires approach a pixel.
        // Farther away, return to the physical few-centimetre conductor: a
        // whole-pixel line per conductor turned every street into a thick
        // black grid from aerial views. Subpixel wires resolve to a faint
        // line under temporal AA, as real distant cables do.
        const float pixelFloor = 1.0f - smoothstep(railWire ? .14f : .10f,
            railWire ? .55f : .40f, metresPerPixel);
        const float radius = min(.45f, metresPerPixel * (railWire ? .72f : .55f)) * pixelFloor;
        if (railWire) {
            const float3 axis = float3(input.roadCoordinates.x, 0.f, input.roadCoordinates.y);
            const float3 forward = dot(cameraRow3.xyz, cameraRow3.xyz) > .5f ?
                relative - cameraEyeRelative : cross(cameraRow0.xyz, cameraRow1.xyz);
            const float3 side = cross(forward, axis);
            const float sideLengthSquared = dot(side, side);
            if (sideLengthSquared > 1.e-8f) {
                const float3 facingOffset = side * rsqrt(sideLengthSquared) * max(.012f, radius);
                world.xyz += facingOffset - offset;
            }
        } else {
            world.xyz += offset * max(0.f, radius * rsqrt(max(dot(offset, offset), 1.e-8f)) - 1.f);
        }
    }
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    // 254 is the authored-overlay sentinel. Preview and data-view meshes carry
    // their semantic RGBA in the vertex stream; treating every preview as the
    // road-selection value (255) used to turn all zoning cells cyan.
    const bool authoredRailColor = input.traffic == 21U || input.traffic == 29U ||
        input.traffic == 30U || input.traffic == 31U || input.traffic == 50U ||
        input.traffic == 51U || input.traffic == 52U || input.traffic == 53U ||
        (input.traffic >= 60U && input.traffic <= 69U);
    const bool snowRoad = input.roadProfile != 0U &&
        input.traffic >= 128U && input.traffic < 160U;
    const uint traffic = snowRoad ? (input.traffic >= 144U ? 40U : 0U) : input.traffic;
    output.roadSnowWear = snowRoad ? float(input.traffic & 15U) / 15.0f : 0.0f;
    output.color = traffic == 254U || authoredRailColor ?
        input.vertexColor : trafficColor(traffic);
    output.worldPosition = input.position;
    output.traffic = traffic;
    output.roadCoordinates = input.roadCoordinates;
    const bool smoothActor = (input.traffic == 30U || input.traffic == 31U || input.traffic == 50U) &&
        (input.roadFlags & (1U << 15U)) != 0U;
    output.roadProfile = smoothActor ? 0U : input.roadProfile;
    output.roadFlags = input.roadFlags;
    if(input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial&0xffff0000U)==0x08040000U) output.roadFlags=0U;
    output.materialTint = input.vertexColor;
    // 2+sky visibility is a runtime floor payload, not transparency or HDR alpha.
    if(referenceRetail && input.vertexColor.a>=1.99f) output.color.a=1.0f;
    if(is_station_fixture_bounce(input.traffic,input.roadProfile,input.roadFlags,input.assetMaterial))
        output.color.a=1.0f;
    output.assetMaterial = railWire ? 0U : input.assetMaterial;
    output.authoredTextureId = input.authoredTextureId;
    output.authoredTextureBinding = (input.authoredTextureId & 0x000fffffU) != 0U ?
        authoredTextureBinding(input.authoredTextureId & 0x000fffffU) : uint2(0U,0U);
    float2 oct=input.roadCoordinates;
    if(input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial&0x0c000000U)==0x0c000000U &&
        (input.assetMaterial&0x10000000U)==0U)
        oct=float2((input.assetMaterial>>16U)&31U,(input.assetMaterial>>21U)&31U)*(2.0f/31.0f)-1;
    float3 foliageN=float3(oct.x,1-abs(oct.x)-abs(oct.y),oct.y);
    if(foliageN.y<0) foliageN.xz=(1-abs(foliageN.zx))*float2(oct.x<0?-1:1,oct.y<0?-1:1);
    output.foliageNormal=normalize(foliageN);
    if(smoothActor) output.foliageNormal=normalize(float3(
        input.roadProfile & 1023U,(input.roadProfile >> 10U) & 1023U,
        (input.roadProfile >> 20U) & 1023U) * (2.0f/1023.0f)-1.0f);
    if(referenceHouse || referenceCafe || referenceWorkshop) output.foliageNormal=houseLocal;
    if(referenceIndustrial) output.foliageNormal=industrialLocal;
    if(referenceRetail) output.foliageNormal=retailLocal;
    // Interpolate the small camera-relative coordinates independently. Taking
    // derivatives after interpolation of absolute map coordinates loses the
    // sub-pixel differences on distant lots, turning flat walls into speckles.
    output.cameraRelativePosition = relative;
    output.vegetationData = uint2(referenceHouse?0x484f5553U:referenceCafe?0x43414645U:referenceWorkshop?0x53484f50U:referenceIndustrial?0x494e4455U:referenceRetail?0x5245544cU:0U, referenceIndustrial?industrialIndex:referenceRetail?retailMetadata:0U);
    if(bakedProfile!=0U)output.vegetationData=uint2(0x42414b45U,bakedProfile);
    if(stableBicycle){
        output.vegetationData=asuint(input.roadCoordinates); // nointerpolation anchor
        output.foliageNormal=float3(0,-32768.0f,0);
        output.roadCoordinates=0;
    }
    if (fire) {
        if (input.assetMaterial == 0x46495210U) output.materialTint.b=smokeAge;
        output.color.a = fireOpacity;
        if (clipPad != 0x534d4bU) output.position = float4(0,0,-1,1);
    }
    if(smoke) {
        output.materialTint.b=smokeAge;
        output.color.a=smokeOpacity;
        // No smoke in opaque/depth/shadow passes. The renderer replays only
        // these exact triangle spans after solids using no depth writes.
        if(clipPad!=0x534d4bU) output.position=float4(0,0,-1,1);
    }
    return output;
}

struct FoliageInstanceInput {
    float3 translation : INSTANCE_POSITION;
    float scale : INSTANCE_SCALE;
    float yaw : INSTANCE_YAW;
    uint landCover : INSTANCE_COVER;
    uint2 stableId : INSTANCE_ID;
};

struct ActorInterpolationInput {
    float3 previousPosition : POSITION1;
};

struct CompactActorInstanceInput {
    float3 position : INSTANCE_POSITION;
    uint yawBasis : INSTANCE_YAW;
    float3 previousPosition : INSTANCE_PREVIOUS_POSITION;
    uint previousYawBasis : INSTANCE_PREVIOUS_YAW;
    float4 tint : INSTANCE_TINT;
    uint2 stableId : INSTANCE_ID;
    uint templateKey : INSTANCE_TEMPLATE;
    uint gaitSines : INSTANCE_GAIT;
};

float2 unpack_unit_pair(uint packed) {
    return float2(packed&65535U,packed>>16U)*(2.0f/65535.0f)-1.0f;
}

struct TileDictionaryAttribute {
    float4 color;
    float2 roadCoordinates;
    uint roadProfile;
    uint roadFlags;
    uint assetMaterial;
    uint authoredTextureId;
};
ByteAddressBuffer tileAttributes : register(t10);
struct TileDictionaryInput {
    float3 position : POSITION;
    uint attribute : TILE_ATTRIBUTE;
};
PixelInput tileDictionaryVS(TileDictionaryInput packed) {
    // Surface tag occupies the unused upper eight attribute-index bits.
    // Position, UV, colour and material retain their original float32 bits.
    uint3 attribute=tileAttributes.Load3((packed.attribute&0x00ffffffU)*12U);
    uint styleOffset=attribute.z*4U;
    uint4 color=tileAttributes.Load4(styleOffset);
    uint4 material=tileAttributes.Load4(styleOffset+16U);
    VertexInput input=(VertexInput)0;
    input.position=packed.position;input.vertexColor=asfloat(color);
    input.roadCoordinates=asfloat(attribute.xy);input.roadProfile=material.x;
    input.roadFlags=material.y;input.assetMaterial=material.z;input.authoredTextureId=material.w;
    input.traffic=packed.attribute>>24U;
    return main(input);
}

PixelInput tileSharedShapeVS(uint vertex : SV_VertexID) {
    uint3 offsets=tileAttributes.Load3(0U)*4U;
    uint packedAttribute;
    VertexInput input=(VertexInput)0;
    if ((vertex&0x80000000U)!=0U) {
        uint record=offsets.y+((vertex&0x7fffffffU)>>3U)*44U;
        float2 xz=asfloat(tileAttributes.Load2(record+(vertex&3U)*8U));
        float y=asfloat(tileAttributes.Load(record+32U+((vertex>>2U)&1U)*4U));
        input.position=float3(xz.x,y,xz.y);
        packedAttribute=tileAttributes.Load(record+40U);
    } else {
        uint4 v=tileAttributes.Load4(offsets.x+vertex*16U);
        input.position=asfloat(v.xyz);packedAttribute=v.w;
    }
    uint3 attribute=tileAttributes.Load3(offsets.z+(packedAttribute&0x00ffffffU)*12U);
    uint style=offsets.z+attribute.z*4U;
    input.vertexColor=asfloat(tileAttributes.Load4(style));
    uint4 material=tileAttributes.Load4(style+16U);
    input.roadCoordinates=asfloat(attribute.xy);input.roadProfile=material.x;
    input.roadFlags=material.y;input.assetMaterial=material.z;input.authoredTextureId=material.w;input.traffic=packedAttribute>>24U;
    return main(input);
}

// Stock traffic has no authored-building, smoke, cable or retail deformation.
// CPU validation gates this entry; keep projection, material words and packed
// normals identical to main(), including the instance yaw applied below.
PixelInput stockActorVertex(VertexInput input) {
    PixelInput output=(PixelInput)0;
    float3 relative=input.position;
    relative.xz-=cameraOriginXZ;
    const float4 world=float4(relative,1.0f);
    output.position=float4(dot(cameraRow0,world),dot(cameraRow1,world),dot(cameraRow2,world),dot(cameraRow3,world));
    output.color=input.vertexColor;
    output.worldPosition=input.position;
    output.traffic=input.traffic;
    output.roadCoordinates=input.roadCoordinates;
    const bool smoothActor=input.traffic==50U&&(input.roadFlags&(1U<<15U))!=0U;
    output.roadProfile=smoothActor?0U:input.roadProfile;
    output.roadFlags=input.roadFlags;
    output.materialTint=input.vertexColor;
    output.assetMaterial=input.assetMaterial;
    output.authoredTextureId=input.authoredTextureId;
    output.authoredTextureBinding=(input.authoredTextureId & 0x000fffffU)!=0U ?
        authoredTextureBinding(input.authoredTextureId & 0x000fffffU) : uint2(0U,0U);
    const float2 oct=input.roadCoordinates;
    float3 normal=float3(oct.x,1-abs(oct.x)-abs(oct.y),oct.y);
    if(normal.y<0)normal.xz=(1-abs(normal.zx))*float2(oct.x<0?-1:1,oct.y<0?-1:1);
    output.foliageNormal=normalize(normal);
    if(smoothActor)output.foliageNormal=normalize(float3(input.roadProfile&1023U,
        (input.roadProfile>>10U)&1023U,(input.roadProfile>>20U)&1023U)*(2.0f/1023.0f)-1.0f);
    output.cameraRelativePosition=relative;
    return output;
}

PixelInput compactActorVertex(VertexInput input, CompactActorInstanceInput instance, bool stockOnly) {
    const float interpolation=saturate(asfloat(clipPad));
    // The authored gait samples are evaluated once per actor on the CPU.
    // Linear interpolation remains continuous across the phase wrap and
    // avoids transcendental operations for each colour and shadow vertex.
    if(road_actor_instance_template_is_authored_pedestrian(instance.templateKey) &&
        instance.gaitSines!=0U && input.traffic==50U) {
        const float2 gait=unpack_unit_pair(instance.gaitSines);
        const float stride=lerp(gait.x,gait.y,interpolation);
        const float leg=input.roadCoordinates.x;
        const float arm=input.roadCoordinates.y;
        // Skin around two connected leg bones, rather than translating each
        // vertex by a height ramp (which stretched knees and tilted the soles).
        // Both colour and shadow passes use the same articulated silhouette.
        float2 direction=float2(0.0f,1.0f);
        if(abs(leg)>0.001f) {
            const float side=sign(leg),swing=stride*side;
            const float2 hip=float2(0.0f,0.99f);
            const float2 ankle=float2(0.27f*swing,0.075f+0.085f*max(0.0f,swing));
            const float2 delta=ankle-hip;
            const float boneDistance=max(0.001f,length(delta));
            const float2 along=delta/boneDistance;
            const float bend=sqrt(max(0.0f,0.48f*0.48f-boneDistance*boneDistance*0.25f));
            const float2 knee=(hip+ankle)*0.5f+float2(-along.y,along.x)*bend;
            const float y=input.position.y;
            const float lower=saturate((0.56f-y)/0.10f);
            const float2 upperDirection=normalize(hip-knee);
            const float2 lowerDirection=normalize(knee-ankle);
            const float2 upper=knee+upperDirection*(y-0.5325f);
            const float2 lowerPoint=ankle+lowerDirection*(y-0.075f);
            float2 posed=lerp(upper,lowerPoint,lower);
            direction=normalize(lerp(upperDirection,lowerDirection,lower));
            // Foot leather keeps a horizontal sole at contact. Only the trouser
            // leg bends; the complete shoe follows its ankle without shearing.
            const float shoe=1.0f-smoothstep(0.12f,0.20f,y);
            posed=lerp(posed,ankle+float2(0.0f,y-0.075f),shoe);
            direction=normalize(lerp(direction,float2(0.0f,1.0f),shoe));
            posed+=float2(direction.y,-direction.x)*input.position.x;
            const float attachment=saturate((0.99f-y)/0.12f);
            input.position.xy=lerp(input.position.xy,posed,attachment);
            direction=normalize(lerp(float2(0.0f,1.0f),direction,attachment));
        } else if(abs(arm)>0.001f) {
            const float sine=-0.22f*stride*sign(arm);
            const float cosine=sqrt(max(0.0f,1.0f-sine*sine));
            const float attachment=saturate(abs(arm)*4.0f);
            const float2 local=input.position.xy-float2(0.0f,1.48f);
            const float2 rotated=float2(cosine*local.x+sine*local.y,
                -sine*local.x+cosine*local.y)+float2(0.0f,1.48f);
            input.position.xy=lerp(input.position.xy,rotated,attachment);
            direction=normalize(lerp(float2(0.0f,1.0f),float2(sine,cosine),attachment));
        }
        float3 normal=float3(input.roadProfile&1023U,(input.roadProfile>>10U)&1023U,
            (input.roadProfile>>20U)&1023U)*(2.0f/1023.0f)-1.0f;
        normal.xy=float2(direction.y*normal.x+direction.x*normal.y,
            -direction.x*normal.x+direction.y*normal.y);
        const uint3 packedNormal=(uint3)round(saturate(normal*0.5f+0.5f)*1023.0f);
        input.roadProfile=packedNormal.x|(packedNormal.y<<10U)|(packedNormal.z<<20U);
    }
    const float3 translation=lerp(instance.previousPosition,instance.position,interpolation);
    const float2 previousBasis=unpack_unit_pair(instance.previousYawBasis);
    const float2 currentBasis=unpack_unit_pair(instance.yawBasis);
    float2 basis;
    if(dot(previousBasis,currentBasis)<-0.95f) {
        // Near a half-turn, ordinary normalized lerp passes through zero.
        const float turnCross=previousBasis.x*currentBasis.y-previousBasis.y*currentBasis.x;
        const float2 midpoint=(turnCross<0.0f ? -1.0f : 1.0f)*
            float2(-previousBasis.y,previousBasis.x);
        basis=interpolation<0.5f ? lerp(previousBasis,midpoint,interpolation*2.0f) :
            lerp(midpoint,currentBasis,(interpolation-0.5f)*2.0f);
    } else {
        basis=lerp(previousBasis,currentBasis,interpolation);
    }
    basis*=rsqrt(max(dot(basis,basis),1.0e-8f));
    const float cosine=basis.x, sine=basis.y;
    const float2 local=input.position.xz;
    input.position.xz=float2(local.x*cosine-local.y*sine,
        local.x*sine+local.y*cosine)+translation.xz;
    input.position.y+=translation.y;
    // CPU grouping and GPU material/gait dispatch use the same template layout.
    if(road_actor_instance_template_is_vehicle(instance.templateKey) && input.traffic==50U &&
        vehicle_material_from(input.roadFlags)==vehicle_material_paint)
        input.vertexColor.rgb*=instance.tint.rgb;
    input.vertexColor.a*=instance.tint.a;
    PixelInput output;
    if(stockOnly) output=stockActorVertex(input);
    else output=main(input);
    const float2 normalXZ=output.foliageNormal.xz;
    output.foliageNormal.xz=float2(normalXZ.x*cosine-normalXZ.y*sine,
        normalXZ.x*sine+normalXZ.y*cosine);
    return output;
}

PixelInput actorInstancedVS(VertexInput input, CompactActorInstanceInput instance) {
    return compactActorVertex(input,instance,false);
}
PixelInput aerialActorInstancedVS(VertexInput input, CompactActorInstanceInput instance) {
    return compactActorVertex(input,instance,true);
}

PixelInput actorInterpolatedVS(VertexInput input, ActorInterpolationInput previous) {
    input.position = lerp(previous.previousPosition, input.position,
        saturate(asfloat(clipPad)));
    return main(input);
}

// The depth shader consumes positions, cutout coordinates and transition
// metadata, but no shaded color, canopy lighting or surface normal. Preserve
// the ordinary path for the reserved baked-material ID, which its shared
// prepass shader can interpret specially.
bool residentFoliageDepthOnly(uint instanceId) {
    return clipPad==vegetation_resident_colour_marker &&
        (clipEnabled & vegetation_resident_prepass_bit)!=0U &&
        instanceId!=0x42414b45U;
}

// Resident tree prototypes contain only rooted wood and foliage. Keep their
// vertex path independent of the authored building/actor material dispatcher.
// Projection, leaf flex and packed normals match main().
PixelInput residentFoliageVertex(VertexInput input, bool depthOnly) {
    PixelInput output=(PixelInput)0;
    output.canopyLighting=float4(0,0,0,-1);
    output.canopyAnchor=0.0f.xxx;
#if METROPLEX_WIND_HDR_V1
    output.emissionHdrV1=input.emissionHdrV1;
#endif
    if ((input.assetMaterial & (1U<<27U))!=0U &&
        (input.assetMaterial & 0x30000000U)==0U) {
        const float phase=float(input.assetMaterial & 255U)*.02464f;
        const float flex=float((input.assetMaterial>>8U)&255U)/255.0f;
        const float sway=sin(waterAnimationTime*1.1f+phase)*.055f+
            sin(waterAnimationTime*2.3f+phase*1.7f)*.012f;
        input.position.xz+=float2(1,.38f)*sway*flex*flex;
    }
    if(disasterShake.w>0 && disasterShake.z>0 && (input.assetMaterial & (1U<<22U))!=0U) {
        const float radial=1-smoothstep(disasterShake.z*.35f,disasterShake.z,
            distance(input.position.xz,disasterShake.xy));
        const float wave=sin(disasterTuning.x*2.7f+dot(input.position.xz,float2(.071f,.047f)));
        input.position.xz+=float2(1,.43f)*wave*radial*disasterShake.w*disasterTuning.y*.022f;
    }
    float3 relative=input.position;relative.xz-=cameraOriginXZ;
    const float4 world=float4(relative,1);
    output.position=float4(dot(cameraRow0,world),dot(cameraRow1,world),dot(cameraRow2,world),dot(cameraRow3,world));
    output.color=input.vertexColor;output.materialTint=input.vertexColor;
    output.worldPosition=input.position;output.cameraRelativePosition=relative;
    output.traffic=254U;output.roadCoordinates=input.roadCoordinates;
    output.roadFlags=input.roadFlags;output.assetMaterial=input.assetMaterial;
    output.foliageNormal=float3(0,1,0);
    [branch] if(!depthOnly) {
        float2 oct=input.roadCoordinates;
        if((input.assetMaterial & 0x0c000000U)==0x0c000000U &&
            (input.assetMaterial & 0x10000000U)==0U)
            oct=float2((input.assetMaterial>>16U)&31U,(input.assetMaterial>>21U)&31U)*(2.0f/31.0f)-1;
        float3 n=float3(oct.x,1-abs(oct.x)-abs(oct.y),oct.y);
        if(n.y<0)n.xz=(1-abs(n.zx))*float2(oct.x<0?-1:1,oct.y<0?-1:1);
        output.foliageNormal=normalize(n);
    }
    return output;
}

PixelInput foliageInstancedVS(VertexInput input, FoliageInstanceInput instance) {
    if (clipPad == 0x4c464f4cU) {
        // Landscape crown cards share a radius-normalized mesh. Its vertex
        // alpha stores the relative card centre height until instancing.
        const float phase = float(instance.landCover) * (6.283185307179586f / 255.0f);
        float sine, cosine;
        sincos(phase, sine, cosine);
        const float2 p = input.position.xz * instance.scale;
        input.position.xz = float2(p.x*cosine-p.y*sine,p.x*sine+p.y*cosine) + instance.translation.xz;
        input.position.y = instance.translation.y + clamp(input.vertexColor.a * instance.yaw +
            input.position.y * instance.scale, 0.0f, instance.yaw);
        const float4 tint = float4(instance.stableId.x & 65535U, instance.stableId.x >> 16U,
            instance.stableId.y & 65535U, instance.stableId.y >> 16U) / 65535.0f;
        input.vertexColor = float4(input.vertexColor.rgb * tint.rgb, tint.a);
        input.assetMaterial |= instance.landCover;
        PixelInput output = main(input);
        const float2 normal = output.foliageNormal.xz;
        output.foliageNormal.xz = float2(normal.x*cosine-normal.y*sine,normal.x*sine+normal.y*cosine);
        return output;
    }
    const bool depthOnly=residentFoliageDepthOnly(instance.stableId.x);
    const bool standProxy=(instance.landCover & (1U<<20U))!=0U;
    if (clipPad == vegetation_resident_colour_marker ||
        clipPad == vegetation_resident_shadow_marker) {
        const float2 centerRelative = instance.translation.xz - cameraOriginXZ;
        const float distanceSquared=dot(centerRelative,centerRelative);
        bool insideCanopyDetail=true;
        if(clipPad==vegetation_resident_colour_marker) {
            // Use the root and a stable world-space seed for the whole crown.
            // A partially resolved forest thins into its terrain canopy
            // smoothly; placement and the shadow representation stay intact.
            const float4 root=float4(centerRelative.x,instance.translation.y,centerRelative.y,1.0f);
            const float feature=abs(instance.scale)*(standProxy?48.0f:10.5f);
            const float pixels=feature*gpuWorkTuning.w*.5f*length(cameraRow1.xyz)/
                max(1.0f,dot(cameraRow3,root));
            const float fadeStartSquared=vegetation_canopy_distance_start*vegetation_canopy_distance_start;
            if(pixels<vegetation_canopy_fade_end_pixels || distanceSquared>fadeStartSquared) {
                const uint2 cell=asuint(int2(floor(instance.translation.xz*16.0f)));
                const float threshold=(float(hash_u32(cell.x^hash_u32(cell.y))&65535U)+.5f)/65536.0f;
                const float pixelCoverage=smoothstep(vegetation_canopy_fade_start_pixels,
                    vegetation_canopy_fade_end_pixels,pixels);
                const float distanceCoverage=1.0f-smoothstep(fadeStartSquared,
                    vegetation_resident_maximum_distance_squared,distanceSquared);
                insideCanopyDetail=threshold<min(pixelCoverage,distanceCoverage);
            }
        }
        if (!insideCanopyDetail || !vegetation_resident_instance_selected(clipPad,
            distanceSquared, instance.landCover, decalTuning.z)) {
            // All vertices of a rejected instance share this position, so the
            // primitive is degenerate and outside the depth clip volume. Skip
            // transforms, wind, material work and rasterization entirely.
            PixelInput rejected = (PixelInput)0;
            rejected.position = float4(0.0f, 0.0f, -1.0f, 1.0f);
            return rejected;
        }
    }
    if(standProxy) {
        // The stand mesh carries crown indices in its otherwise uniform
        // traffic stream. Decode nine 6-bit half-metre root heights from the
        // instance ID, then restore the ordinary foliage material semantic.
        const bool unsupportedCrown=input.traffic<9U &&
            ((instance.landCover>>(23U+input.traffic))&1U)==0U;
        if(unsupportedCrown || (input.traffic==9U && (instance.landCover & (1U<<21U))==0U)) {
            PixelInput rejected=(PixelInput)0;
            rejected.position=float4(0.0f,0.0f,-1.0f,1.0f);
            return rejected;
        }
        const uint rootIndex=input.traffic==9U ? 4U : input.traffic;
        if((instance.landCover & (1U<<22U))!=0U) {
            // Enlarge each crown about its own grid center, not the stand
            // origin. Root-height offsets are decoded only after this step.
            const float2 crownCenter=input.traffic==9U ? 0.0f.xx :
                float2(float(int(input.traffic%3U)-1),float(int(input.traffic/3U)-1))*10.0f;
            input.position.xz=crownCenter+(input.position.xz-crownCenter)*1.5f;
            input.position.y*=1.5f;
        }
        input.position.y+=float(vegetation_stand_height_units(
            instance.stableId.x,instance.stableId.y,rootIndex))*.5f;
        input.traffic=254U;
    }
    const float sine = sin(instance.yaw), cosine = cos(instance.yaw);
    const uint vegetationCover = instance.landCover & 255U;
    // Broaden foliage in forest groves and lake-edge scrub. Keep rooted wood,
    // ordinary riparian trees and the stand prototype at their authored width.
    const bool broadenCrown=vegetation_broaden_crown(instance.landCover,input.assetMaterial);
    const float2 local = input.position.xz * instance.scale * (broadenCrown ? 1.25f : 1.0f);
    input.position.xz = float2(local.x * cosine - local.y * sine,
        local.x * sine + local.y * cosine) + instance.translation.xz;
    const float heightScale=vegetation_height_scale(instance.landCover);
    input.position.y = input.position.y * instance.scale * heightScale + instance.translation.y;
    [branch] if(!depthOnly) {
        float randomTint=standProxy ? 1.0f :
            0.94f+float(instance.stableId.x & 255U)*(0.10f/255.0f);
        if(!standProxy && clipPad==vegetation_resident_colour_marker) {
            const float normalizedDistance=length(instance.translation.xz-cameraOriginXZ)/max(decalTuning.z,.01f);
            randomTint=lerp(randomTint,1.0f,smoothstep(600.0f,2200.0f,normalizedDistance)*.25f);
        }
        const float3 coverTint = vegetationCover == 5U ? float3(.72f,.82f,.74f) :
            (vegetationCover == 4U ? float3(.88f,1.04f,.92f) :
            (vegetationCover == 6U ? float3(1.08f,1.02f,.86f) : 1.0f.xxx));
        input.vertexColor.rgb *= randomTint * coverTint;
    }
    PixelInput output = residentFoliageVertex(input,depthOnly);
    [branch] if(!depthOnly && clipPad==vegetation_resident_colour_marker) {
        // One shared upper-crown receiver survives mesh/card/billboard LOD
        // changes; internal polygon layering must not change average sunlight.
        output.canopyAnchor=instance.translation+float3(0,11.5f*instance.scale*heightScale,0);
        // The 9-bit field describes the sampled world terrain, not the tree's
        // local orientation. Stands use the represented roots' mean normal.
        const uint normalWord=standProxy ?
            ((instance.stableId.y>>vegetation_terrain_normal_stand_high_shift)&vegetation_terrain_normal_mask) :
            ((instance.landCover>>vegetation_terrain_normal_source_shift)&vegetation_terrain_normal_mask);
        if(vegetation_terrain_normal_valid(normalWord)) {
            const float nx=vegetation_terrain_normal_x(normalWord);
            const float nz=vegetation_terrain_normal_z(normalWord);
            const float3 terrainNormal=float3(nx,sqrt(max(0.0f,1.0f-nx*nx-nz*nz)),nz);
            output.canopyLighting.xyz=terrainNormal*rsqrt(max(dot(terrainNormal,terrainNormal),1e-8f));
        }
        // Cloud field is broad compared with a crown. Interpolate visibility
        // from world-space vertices rather than repeating the field per pixel.
        output.canopyLighting.w=cinemaCloudShadow(output.worldPosition,normalize(sunDirection),
            waterTuning.w,vegetationTuning.w,weatherWetness());
    }
    // Zero denotes ordinary non-instanced geometry. Store LOD+1 so the shared
    // colour/shadow transition can distinguish a Near instance from roads and
    // authored meshes that also use foliageDepthPS.
    output.vegetationData = uint2(instance.stableId.x,
        vegetation_lod_transition_data(clipPad, instance.landCover));
    // Species IDs 0 and 7 are black/red pine. Keep this bit in both colour
    // and shadow draws so the same needle-card silhouette owns both passes.
    const uint treeSpecies=(instance.landCover>>10U)&31U;
    if(!standProxy && (treeSpecies==0U || treeSpecies==7U))
        output.vegetationData.y|=1U<<24U;
    if(clipPad==vegetation_resident_colour_marker && (clipEnabled & 6U)!=0U) {
        output.vegetationData.y|=(clipEnabled & 4U)!=0U ? (1U<<15U) : (1U<<14U);
        output.vegetationData.y|=((clipEnabled>>8U)&255U)<<16U;
    }
    [branch] if(!depthOnly) {
        if(heightScale<1.0f) {
            // Normals use the inverse transpose of the non-uniform local scale.
            const float inverseWidth=broadenCrown ? .8f : 1.0f;
            output.foliageNormal=normalize(float3(output.foliageNormal.x*inverseWidth,
                output.foliageNormal.y/heightScale,output.foliageNormal.z*inverseWidth));
        }
        const float2 normalXZ = output.foliageNormal.xz;
        output.foliageNormal.xz = float2(normalXZ.x * cosine - normalXZ.y * sine,
            normalXZ.x * sine + normalXZ.y * cosine);
    }
    return output;
}

struct FoliageBillboardInput {
    float4 extent : INSTANCE_CROWN;
    float4 tint : INSTANCE_TINT;
};

static const uint forestImpostorMaterial = 0x01000000U;

PixelInput foliageBillboardVS(VertexInput input,FoliageInstanceInput instance,
    FoliageBillboardInput crown) {
    const float3 right=normalize(cameraRow0.xyz),up=normalize(cameraRow1.xyz);
    const float heightScale=vegetation_height_scale(instance.landCover);
    const float widthScale=vegetation_broaden_crown(instance.landCover,input.assetMaterial)?1.25f:1.0f;
    const float sine=sin(instance.yaw),cosine=cos(instance.yaw);
    const float3 extent=crown.extent.xyz*float3(widthScale,heightScale,widthScale);
    // Project the fitted ellipsoid, including its horizontal area in an
    // overhead view. This is a facing outline, not a vertically fixed card.
    const float3 localRight=float3(right.x*cosine+right.z*sine,right.y,-right.x*sine+right.z*cosine);
    const float3 localUp=float3(up.x*cosine+up.z*sine,up.y,-up.x*sine+up.z*cosine);
    const float horizontal=length(localRight*extent),vertical=length(localUp*extent);
    const bool textured = clipPad == vegetation_resident_colour_marker;
    float2 outline=input.position.xy;
    if (textured) outline = float2(input.roadCoordinates.x*2.0f-1.0f,
        1.0f-input.roadCoordinates.y*2.0f)*1.15f;
    else outline.x*=1.0f-crown.tint.w*.22f*saturate(outline.y);
    float3 offset=right*(outline.x*horizontal)+up*(outline.y*vertical);
    // A centre-depth plane can disappear behind the coarse terrain while the
    // source crown's front surface remains visible. Keep the exact outline,
    // but give its centre fan the fitted ellipsoid's front depth. Perspective
    // correction follows the pixel's eye ray, preserving its screen position.
    float3 toEye=-normalize(cameraRow2.xyz);
    if(textured && dot(cameraRow3.xyz,cameraRow3.xyz)>.5f) {
        const float3 worldPoint=instance.translation+
            (offset+float3(0,crown.extent.w*heightScale,0))*instance.scale;
        toEye=normalize(float3(cameraOriginXZ.x,0,cameraOriginXZ.y)+cameraEyeRelative-worldPoint);
    }
    const float3 localOffset=float3(offset.x*cosine+offset.z*sine,offset.y,-offset.x*sine+offset.z*cosine);
    const float3 localRay=float3(toEye.x*cosine+toEye.z*sine,toEye.y,-toEye.x*sine+toEye.z*cosine);
    const float3 p=localOffset/max(extent,1e-5f.xxx),v=localRay/max(extent,1e-5f.xxx);
    const float frontDepth=vegetation_billboard_front_depth(dot(v,v),dot(p,v),dot(p,p)-1.0f);
    offset+=toEye*frontDepth;
    // Gradient of the fitted world-scaled ellipsoid. Extent already includes
    // crown width and scrub height, so applying the common inverse transpose
    // again would distort this normal. Rotate its local gradient only once.
    float3 worldNormal=float3(0,1,0);
    [branch] if(!residentFoliageDepthOnly(instance.stableId.x)) {
        const float3 localNormal=(localOffset+localRay*frontDepth)/max(extent*extent,1e-10f.xxx);
        worldNormal=normalize(float3(localNormal.x*cosine-localNormal.z*sine,
            localNormal.y,localNormal.x*sine+localNormal.z*cosine));
    }
    // Undo the common foliage instance transform here; it preserves exact
    // source identity, growth, tint, terrain normal, dither and shadow owner.
    offset.xz=float2(offset.x*cosine+offset.z*sine,-offset.x*sine+offset.z*cosine)/widthScale;
    offset.y=offset.y/heightScale+crown.extent.w;
    input.position=offset;
    input.vertexColor=textured ? 1.0f.xxxx : float4(crown.tint.rgb,1.0f);
    if (textured) input.assetMaterial |= forestImpostorMaterial;
    PixelInput output=foliageInstancedVS(input,instance);
    output.foliageNormal=worldNormal;
    // Shadow pass: mark the solid fitted outline so its caster can be thinned.
    if (!textured) output.roadSnowWear=-8.0f;
    if (textured) {
        // Use the optical axis for the impostor image and use the eye ray
        // above for parallax depth. The sampled image stays aligned with the
        // camera-facing carrier (including during jitter).
        const float3 forward = normalize(cameraRow2.xyz);
        const float yaw = (dot(forward.xz,forward.xz) > 1e-6f ?
            atan2(forward.x,forward.z) : atan2(-right.z,right.x)) + instance.yaw;
        const float azimuth = frac(yaw * .1591549431f) * 8.0f;
        const float elevation = asin(saturate(-forward.y)) * 1.273239545f;
        const uint species = (instance.landCover >> 10U) & 31U;
        output.roadSnowWear = azimuth;
        output.retailCircuits.xy = float2(elevation, float(species * 24U));
    }
    return output;
}

float4 forestImpostorSample(PixelInput input) {
    const float2 uv = input.roadCoordinates;
    const float azimuth = input.roadSnowWear;
    const float elevation = input.retailCircuits.x;
    const float azimuth0 = floor(azimuth);
    const float azimuth1 = azimuth0 < 7.0f ? azimuth0 + 1.0f : 0.0f;
    const float lower = min(floor(elevation),1.0f);
    const float base = input.retailCircuits.y + 8.0f * lower;
    const float4 a = forestImpostorAtlas.Sample(roadTextureSampler,float3(uv,base+azimuth0));
    const float4 b = forestImpostorAtlas.Sample(roadTextureSampler,float3(uv,base+azimuth1));
    const float4 c = forestImpostorAtlas.Sample(roadTextureSampler,float3(uv,base+8.0f+azimuth0));
    const float4 d = forestImpostorAtlas.Sample(roadTextureSampler,float3(uv,base+8.0f+azimuth1));
    return lerp(lerp(a,b,frac(azimuth)),lerp(c,d,frac(azimuth)),saturate(elevation-lower));
}

void clipForestImpostor(PixelInput input,float alpha) {
    // Reuse the same material and edit cutout in both passes. The atlas
    // mips store mean coverage, including the holes between leaf cards.
    clip(alpha - .31f);
    if ((clipEnabled & 1U) != 0U &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
}

float3 surfaceNormal(PixelInput input) {
    if(input.vegetationData.x==0x42414b45U && (input.vegetationData.y&0x00800000U)!=0U)
        return input.foliageNormal;
    if ((input.traffic == 30U || input.traffic == 31U || input.traffic == 50U) &&
        (input.roadFlags & (1U << 15U)) != 0U)
        return normalize(input.foliageNormal);
    const float3 dx = ddx(input.cameraRelativePosition);
    const float3 dy = ddy(input.cameraRelativePosition);
    const float3 crossProduct = cross(dx, dy);
    // Keep degenerate/sub-pixel triangles finite as well as vertical walls
    // stable. Preserve the existing upward convention for two-sided meshes.
    float3 normal = crossProduct * rsqrt(max(dot(crossProduct, crossProduct), 1.0e-20f));
    if (normal.y < -0.01f) normal = -normal;
    return normal;
}

float antialiasedBand(float value, float center, float halfWidth) {
    const float width = max(fwidth(value), 0.001f);
    return 1.0f - smoothstep(halfWidth, halfWidth + width * 1.5f, abs(value - center));
}

float dashMask(float distanceAlongRoad, float dashLength, float gapLength) {
    const float period = max(0.1f, dashLength + gapLength);
    const float phase = frac(distanceAlongRoad / period) * period;
    const float width = max(fwidth(distanceAlongRoad), 0.002f);
    return 1.0f - smoothstep(dashLength, dashLength + width * 1.5f, phase);
}


bool junctionSignalLamp(PixelInput input) {
    return (input.assetMaterial & 0xffff0000U) == junction_signal_material_marker &&
        (input.roadFlags & (1U << 30U)) != 0U;
}

bool junctionSignalActive(PixelInput input) {
    // CPU controller: junction_traffic_control.h. No render mesh updates are
    // required when an aspect changes. The existing light CBV reserves this
    // clock in waterTuning.z, independent of time-of-day and water animation.
    const float phase = fmod(waterTuning.z + input.roadCoordinates.x, junction_signal_cycle_seconds);
    const uint kind = input.assetMaterial & 255U;
    if (kind >= 3U) {
        return kind == 4U ? junction_signal_pedestrian_green_lit(phase) :
            junction_signal_pedestrian_stage(phase) == 0U;
    }
    const bool priority = (input.assetMaterial & junction_signal_priority_bit) != 0U;
    return kind == junction_signal_vehicle_stage(phase, priority);
}

#include "road_weathering.hlsli"
static const float RAIN_PUDDLE_ROUGHNESS = .08f;
static const float RAIN_PUDDLE_DISTANCE = 100.0f;
static const float RAIN_RIPPLE_STRENGTH = .12f;


// These values match corridor::RoadAppearance and the road mesh flags.
uint roadAppearance(uint flags) { return (flags >> 21U) & 3U; }
float3 roadAsphaltColor(uint appearance, uint profile) {
    if (appearance == 1U) return float3(.215f,.213f,.201f);
    if (appearance == 2U) return float3(.145f,.158f,.169f);
    if (profile >= 3U) return float3(.146f,.155f,.160f);
    return float3(.18f,.19f,.20f);
}
float3 roadConcreteColor(uint appearance) {
    return appearance == 3U ? float3(.26f,.275f,.28f) : float3(.29f,.30f,.30f);
}
float3 roadBarrierColor(uint appearance, bool guardrail, uint finish) {
    if (finish == 11U) return float3(.55f,.59f,.60f); // Galvanized steel
    if (finish == 12U) return float3(.78f,.79f,.73f); // Ivory paint
    if (finish == 13U) return float3(.22f,.167f,.124f); // Brown paint
    if (finish == 14U) return float3(.46f,.47f,.445f); // Concrete parapet
    if (appearance == 2U) return float3(.20f,.155f,.123f);
    if (appearance == 3U) return guardrail ? float3(.58f,.62f,.64f) : float3(.68f,.73f,.74f);
    return guardrail ? float3(.55f,.57f,.58f) : float3(.82f,.84f,.82f);
}
float3 roadCrosswalkColor(uint appearance) {
    if (appearance == 1U) return float3(.65f,.655f,.617f);
    if (appearance == 2U) return float3(.84f,.815f,.75f);
    return float3(.70f,.71f,.68f);
}

float3 roadMaterial(PixelInput input) {
    if (junctionSignalLamp(input)) {
        if (!junctionSignalActive(input)) return float3(.018f,.025f,.025f);
        const uint kind = input.assetMaterial & 255U;
        return kind == 2U || kind == 4U ? float3(.025f,.86f,.28f) :
            kind == 1U ? float3(.98f,.49f,.03f) : float3(.94f,.055f,.025f);
    }
    const uint profile = input.roadProfile;
    const uint appearance = roadAppearance(input.roadFlags);
    const float lateral = input.roadCoordinates.x;
    const float longitudinal = input.roadCoordinates.y;
    const bool junction = (input.roadFlags & 1U) != 0U;
    const bool corridorBand = (input.roadFlags & 2U) != 0U;
    const uint bandElement = (input.roadFlags >> 8U) & 0xffU;
    const uint bandSurface = (input.roadFlags >> 16U) & 31U;
    const bool bandMarking = (input.roadFlags & 4U) != 0U;
    float3 asphalt = bandSurface == 1U ? roadConcreteColor(appearance) :
        roadAsphaltColor(appearance,profile);
    // These bands replace asphalt unconditionally before returning their
    // colour. Markings still need the complete asphalt base for their fade.
    // The flags are nointerpolation, so this is uniform for a primitive.
    const bool asphaltOverwritten = corridorBand && !bandMarking &&
        (((bandElement >= 1U && bandElement <= 3U) ||
          (bandElement >= 5U && bandElement <= 13U) ||
          bandElement == 15U || bandElement == 17U) ||
         (bandElement == 0U && bandSurface == 1U) ||
         ((bandElement == 4U || bandElement == 22U) &&
          (bandSurface == 1U || bandSurface == 2U)) ||
         (input.roadFlags & 8U) != 0U);
    const float roadFootprint=max(length(ddx(input.worldPosition.xz)),
        length(ddy(input.worldPosition.xz)));
    // Photographic road decals belong only to the near material band. World
    // distance and pixel footprint both fade them before they become moire.
    const float decalDistance = min(
        length(input.worldPosition.xz - cameraOriginXZ),
        length(input.cameraRelativePosition.xz - cameraEyeRelative.xz));
    const float decalRange = 1.0f - smoothstep(90.0f * decalTuning.x,
        280.0f * decalTuning.x, decalDistance);
    const float detailFade = materialTuning.w <= 1.0f ?
        (1.0f - smoothstep(.18f, 1.4f,
            roadFootprint / decalTuning.x)) * decalTuning.y * decalRange : 0.0f;
    const uint roadSeed = seedLo ^ (seedHi * 0x9e3779b9U) ^ 0x51f15e5dU;
    float asphaltPatch = 0.0f;
    [branch] if (!asphaltOverwritten) {
    [branch] if (detailFade > 0.0f) {
        const float asphaltGrain = water_hash01(input.worldPosition.xz, roadSeed, 0.28f) - 0.5f;
        asphaltPatch = water_hash01(input.worldPosition.xz + float2(13.7f, -9.1f),
            roadSeed ^ 0x85ebca6bU, 3.2f) - 0.5f;
        asphalt *= 1.0f + detailFade * (asphaltGrain * 0.19f + asphaltPatch * 0.25f);
    }
    if (roadTextureSliceCount >= 3U && detailFade > 0.0f) {
        // The porous wearing course on fast roads exposes coarser aggregate.
        const float tileMetres = profile >= 3U ? 4.6f : 3.6f;
        const float3 asphaltTexture = sampleMaterialTexture(
            float3(input.worldPosition.xz / tileMetres, 0.0f)).rgb;
        const float textureLuma = dot(asphaltTexture, float3(0.299f, 0.587f, 0.114f));
        // Preserve the authored road-class value while borrowing aggregate,
        // small cracks and repairs from the supplied photograph.
        asphalt *= lerp(1.0f, 0.72f + textureLuma * 0.85f,
            detailFade * (profile >= 3U ? .82f : .68f));
    }

    const float laneDetail = junction ? 0.0f :
        detailFade * roadMouthWeight(input.assetMaterial, longitudinal);
    // Repairs belong to the shared pavement in world space, including the
    // junction. Only grime and wear aligned to a lane fade at the road mouth.
    [branch] if (roadTextureSliceCount >= 22U && detailFade > .001f &&
        input.traffic == 0U) {
        const float2 repairUv = input.worldPosition.xz / 17.0f;
        const float3 repairTex = sampleMaterialTextureBias(
            float3(repairUv, 19.0f), .45f).rgb;
        const float repairLuma = dot(repairTex, float3(.2126f, .7152f, .0722f));
        const float repair = saturate((.18f - repairLuma) * 5.0f);
        asphalt *= 1.0f - detailFade * repair * .29f;
        [branch] if (laneDetail > .001f) {
            const float2 wheelUv = float2(lateral * .5f + .5f, longitudinal / 25.0f);
            const float3 wheelTex = sampleMaterialTextureBias(
                float3(wheelUv, 20.0f), .55f).rgb;
            const float wheelLuma = dot(wheelTex, float3(.2126f, .7152f, .0722f));
            asphalt *= 1.0f - laneDetail * saturate((.19f - wheelLuma) * 4.0f) * .16f;
        }
    }

    if (laneDetail > .001f) {
        const float tracks = exp2(-180.0f*pow(abs(lateral)-.28f,2.0f)) +
            exp2(-180.0f*pow(abs(lateral)-.59f,2.0f));
        const float wear = water_hash01(input.worldPosition.xz,roadSeed ^ 0x57454152U,7.0f);
        asphalt *= 1.0f - tracks * (.035f+.035f*wear) * laneDetail;
        asphalt *= 1.0f - smoothstep(.78f,.98f,abs(lateral))*.10f*laneDetail;
        // Sparse service-trench seams and tar repairs remain visible at street
        // scale. The stable road-local field leaves long untreated sections.
        const float section=cinemaNoise(float2(longitudinal/13.0f,float(profile)*7.1f));
        const float trench=antialiasedBand(lateral,.66f,.012f)*smoothstep(.47f,.64f,section);
        const float crackPath=.08f*sin(longitudinal*.31f)+.035f*sin(longitudinal*1.73f);
        const float crack=antialiasedBand(lateral,crackPath-.19f,.0025f)*
            smoothstep(.63f,.77f,section);
        asphalt*=1-(trench*.22f+crack*.28f)*laneDetail;
    }
    }
    asphalt = roadWeatheringAlbedo(input, asphalt, detailFade);
    if (corridorBand) {
        const uint elementType = (input.roadFlags >> 8U) & 0xffU;
        const uint surfaceType = bandSurface;
        const bool laneMarking = (input.roadFlags & 4U) != 0U;
        const bool elementBoundary = (input.roadFlags & 8U) != 0U;
        const bool dashedMarking = (input.roadFlags & 16U) != 0U;
        const bool yellowMarking = (input.roadFlags & 32U) != 0U;
        const bool tactilePaving = (input.roadFlags & (1U << 24U)) != 0U;
        const bool curbFace = (input.roadFlags & (1U << 23U)) != 0U;
        const bool stopLine = (input.roadFlags & (1U << 6U)) != 0U;
        const bool crosswalk = (input.roadFlags & (1U << 7U)) != 0U;
        const bool guardrail = (input.roadFlags & (1U << 26U)) != 0U;
        const bool pedestrianFence = (input.roadFlags & (1U << 27U)) != 0U;
        const bool streetLight = (input.roadFlags & (1U << 28U)) != 0U;
        const bool lampHead = (input.roadFlags & (1U << 29U)) != 0U;
        const bool trafficSignal = (input.roadFlags & (1U << 30U)) != 0U;
        const bool roadsideProp = (input.roadFlags & (1U << 31U)) != 0U;

        float3 bandColor = surfaceType == 1U ? roadConcreteColor(appearance) :
            (surfaceType == 2U ? float3(0.43f, 0.44f, 0.42f) :
            (surfaceType == 3U ? float3(0.30f, 0.27f, 0.24f) : asphalt));
        // Japanese one-lane pedestrian margins are Concrete shoulders. Honour
        // the encoded surface instead of repainting every shoulder as asphalt.
        const bool concreteShoulder = (elementType == 4U || elementType == 22U) && surfaceType == 1U;
        const bool pavedShoulder = (elementType == 4U || elementType == 22U) && surfaceType == 2U;
        if ((elementType == 1U && !curbFace && !tactilePaving) || concreteShoulder || pavedShoulder) {
            const uint finish = roadWalkFinish(surfaceType,appearance);
            const float3 base = concreteShoulder ? float3(.414f,.424f,.399f) :
                roadWalkBaseColor(finish,appearance);
            bandColor = roadWalkMaterial(input,base,finish,concreteShoulder && !junction,
                detailFade,roadFootprint,roadSeed);
        }
        else if (elementType == 0U && surfaceType == 1U && !laneMarking)
            bandColor = roadWalkMaterial(input,bandColor,6U,false,detailFade,roadFootprint,roadSeed);
        else if (elementType == 2U) { // Median
            const float concreteVariation = water_hash01(input.worldPosition.xz, roadSeed ^ 0xc2b2ae35U, 0.8f) - 0.5f;
            bandColor = float3(0.30f, 0.305f, 0.295f) + concreteVariation * 0.045f * detailFade;
        }
        else if (elementType == 3U) bandColor = float3(0.16f, 0.17f, 0.17f); // Separator
        else if (elementType == 4U && surfaceType == 0U) {
            bandColor = asphalt * (0.76f + asphaltPatch * 0.08f * detailFade); // Shoulder
            if (roadTextureSliceCount >= 3U && detailFade > 0.0f) {
                const float3 dirtTexture = sampleMaterialTexture(
                    float3(input.worldPosition.xz / 2.8f, 1.0f)).rgb;
                bandColor = lerp(bandColor, dirtTexture * 0.43f, detailFade * 0.22f);
            }
        }
        else if (elementType == 5U) bandColor = float3(0.15f, 0.16f, 0.17f); // Parking
        else if (elementType == 6U) bandColor = float3(0.24f, 0.31f, 0.20f); // Decoration
        else if (elementType == 7U) { // Designated blue cycling pavement
            bandColor = roadWalkMaterial(input,float3(.142f,.286f,.383f),5U,false,
                detailFade,roadFootprint,roadSeed);
        }
        else if (elementType == 8U || elementType == 9U) bandColor = float3(0.20f, 0.19f, 0.19f);
        else if (elementType == 10U) bandColor = float3(0.325f, 0.335f, 0.32f); // Platform
        else if (elementType == 11U) { // Retaining wall
            const float concreteNoise = water_hash01(input.worldPosition.xz + input.worldPosition.yy,
                roadSeed ^ 0x7f4a7c15U, 0.55f) - 0.5f;
            const float horizontalJoint = 1.0f - smoothstep(0.035f, 0.075f,
                abs(frac(input.worldPosition.y / 0.72f) - 0.5f));
            const float verticalJoint = 1.0f - smoothstep(0.025f, 0.065f,
                abs(frac(longitudinal / 1.80f) - 0.5f));
            bandColor = float3(0.39f, 0.40f, 0.38f) + concreteNoise * 0.055f * detailFade;
            bandColor *= 1.0f - max(horizontalJoint, verticalJoint) * 0.16f * detailFade;
        }
        else if (elementType == 12U) { // Exposed cut/fill earth
            const float soilFine = water_hash01(input.worldPosition.xz,
                roadSeed ^ 0x94d049bbU, 0.22f) - 0.5f;
            const float soilPatch = water_hash01(input.worldPosition.xz + float2(7.3f, -11.8f),
                roadSeed ^ 0xbf58476dU, 1.6f) - 0.5f;
            bandColor = float3(0.31f, 0.235f, 0.15f) *
                (1.0f + detailFade * (soilFine * 0.20f + soilPatch * 0.24f));
            if (roadTextureSliceCount >= 3U && detailFade > 0.0f) {
                const float3 dirtTexture = sampleMaterialTexture(
                    float3(input.worldPosition.xz / 2.4f, 1.0f)).rgb;
                bandColor = lerp(bandColor, dirtTexture * float3(0.66f, 0.56f, 0.42f),
                    detailFade * 0.34f);
            }
        }
        else if (elementType == 13U) { // Japanese roadside drainage channel
            const float drainJoint = 1.0f - smoothstep(0.035f, 0.075f,
                abs(frac(longitudinal / 0.60f) - 0.5f));
            bandColor = lerp(float3(0.205f, 0.215f, 0.205f), float3(0.12f, 0.135f, 0.13f),
                0.45f + drainJoint * 0.35f * detailFade);
        }

        if (elementType == 15U) { // Flush residential gutter covers / catch basins
            const float alongAA = max(fwidth(longitudinal), .001f);
            const float acrossAA = max(fwidth(lateral), .002f);
            const float seamDistance = min(frac(longitudinal / .60f),
                1.0f - frac(longitudinal / .60f)) * .60f;
            const float seam = 1.0f - smoothstep(.007f, .007f + alongAA, seamDistance);
            const float edge = 1.0f - smoothstep(.035f, .035f + acrossAA,
                min(lateral, 1.0f - lateral));
            // A catch basin approximately every 12 m; the other 60 cm cells
            // remain concrete covers. These colors do not depend on decals.
            const float coverCell = fmod(floor(longitudinal / .60f), 20.0f);
            const float grating = coverCell == 5.0f ? 1.0f : 0.0f;
            const float barPhase = abs(frac(longitudinal / .075f) - .5f);
            const float bars = 1.0f - smoothstep(.11f, .11f + alongAA / .075f, barPhase);
            const float3 metalGrid = lerp(float3(.065f, .075f, .075f),
                float3(.43f, .47f, .46f), max(bars, edge));
            const float grain = water_hash01(input.worldPosition.xz, roadSeed, .20f) - .5f;
            const float3 cover = float3(.46f, .47f, .45f) + grain * .035f * detailFade;
            const float3 detailed = lerp(cover, metalGrid, grating) *
                (1.0f - max(seam, edge) * .38f);
            // The curb-side shadow and accumulated soil make the flat ribbon
            // read as a channel without lowering it into the terrain.
            const float curbShade = 1.0f - smoothstep(.02f, .32f, lateral);
            const float roadJoin = smoothstep(.91f, .99f, lateral);
            bandColor = detailed * (1.0f - curbShade * .30f - roadJoin * .16f);
            bandColor = lerp(bandColor, float3(.25f, .255f, .20f),
                curbShade * (.12f + grain * .10f * detailFade));
        }
        if (maintenance_cover_element(elementType)) {
            const float footprint=max(fwidth(lateral),fwidth(longitudinal));
            const MaintenanceCoverColor cover=maintenance_cover_color(elementType,
                lateral,longitudinal,footprint,detailFade);
            bandColor=float3(cover.r,cover.g,cover.b);
        }
        if (elementType == 17U) { // Small asphalt repair, not painted road control
            const float grain = water_hash01(input.worldPosition.xz, roadSeed, .12f) - .5f;
            bandColor = float3(.145f,.16f,.17f) + grain * .025f * detailFade;
        }
        if (tactilePaving) {
            const float2 tactileCell = frac(input.worldPosition.xz / 0.12f) - 0.5f;
            const float raisedDot = 1.0f - smoothstep(0.13f, 0.28f, length(tactileCell));
            bandColor = lerp(float3(0.73f, 0.57f, 0.06f), float3(0.96f, 0.82f, 0.18f),
                (0.35f + raisedDot * 0.65f) * max(detailFade, 0.4f));
        }
        if (curbFace) {
            const float damp=cinemaNoise(float2(longitudinal*.43f,
                input.worldPosition.y*5.0f));
            bandColor = lerp(float3(.20f,.215f,.20f),float3(.36f,.37f,.345f),
                .38f+damp*.62f);
            if (elementType == 1U) {
                // Existing face vertices carry bottom=0, top=1: the upper
                // 1.5 cm of a 14 cm curb catches light like a small bevel.
                const float bevel = smoothstep(.88f, .98f, lateral);
                bandColor = lerp(bandColor, float3(.46f,.47f,.44f), bevel * .55f);
            }
        }
        if (guardrail || pedestrianFence) {
            bandColor = roadBarrierColor(appearance,guardrail,surfaceType);
            [branch] if (detailFade > .001f) {
                const float2 surface = input.worldPosition.xz + input.worldPosition.yy;
                const float grain = water_hash01(surface,roadSeed^0x5a494e43U,.16f);
                const float rust = water_hash01(surface,roadSeed^0x52555354U,.49f);
                bandColor *= 1.0f + (grain-.5f)*.09f*detailFade;
                const float3 stain = surfaceType == 14U ? float3(.25f,.27f,.22f) :
                    float3(.29f,.145f,.074f);
                bandColor = lerp(bandColor,stain,smoothstep(.92f,.995f,rust)*detailFade*.24f);
            }
        }
        if (streetLight) bandColor = float3(0.22f, 0.24f, 0.25f);
        if (lampHead) bandColor = float3(1.0f, 0.88f, 0.56f);
        if (roadsideProp) {
            bandColor = elementType == 10U ? float3(0.78f, 0.06f, 0.045f) :
                (elementType == 6U ? float3(0.82f, 0.10f, 0.045f) :
                (elementType == 5U ? float3(0.91f, 0.91f, 0.86f) :
                (elementType == 7U ? float3(0.06f, 0.16f, 0.34f) :
                float3(0.16f, 0.18f, 0.18f))));
            // Utility hardware carries its concrete/metal/cable palette in
            // vertex color; do not turn the entire assembly into black steel.
            if (elementType == 14U) bandColor = input.materialTint.rgb;
        }
        if (trafficSignal) {
            bandColor = elementType == 7U ? float3(1.0f, 0.04f, 0.025f) :
                (elementType == 6U ? float3(1.0f, 0.56f, 0.025f) :
                (elementType == 10U ? float3(0.04f, 0.92f, 0.22f) :
                float3(0.10f, 0.12f, 0.115f)));
        }

        if (elementBoundary) bandColor = float3(0.085f, 0.09f, 0.095f);
        if (laneMarking) {
            const float dashLength = profile >= 4U ? 6.0f : (profile >= 3U ? 5.0f : 3.0f);
            const float gapLength = profile >= 4U ? 9.0f : (profile >= 3U ? 5.0f : 3.0f);
            float mask = dashedMarking ? dashMask(longitudinal, dashLength, gapLength) : 1.0f;
            if (crosswalk) {
                // A zebra is one junction patch, not a stack of tiny geometry
                // strips. Derivatives soften its sub-pixel stripe edges while
                // the height fade removes the pattern before the Near LOD
                // becomes a noisy moire at metropolitan zoom.
                const float stripeDuty = saturate(input.roadCoordinates.y);
                const float stripeDistance = abs(frac(input.roadCoordinates.x) - 0.5f);
                const float stripeHalfWidth = stripeDuty * 0.5f;
                const float stripeAa = max(fwidth(input.roadCoordinates.x) * 0.70f, 0.001f);
                const float stripeMask = 1.0f - smoothstep(
                    max(0.0f, stripeHalfWidth - stripeAa),
                    stripeHalfWidth + stripeAa, stripeDistance);
                const float crosswalkVisibility = 1.0f -
                    smoothstep(110.0f, 190.0f, cameraWorldHeight);
                mask *= stripeMask * crosswalkVisibility;
            }
            float3 markingColor = yellowMarking ? float3(0.92f, 0.76f, 0.18f) :
                (crosswalk ? roadCrosswalkColor(appearance) :
                (stopLine ? float3(0.76f, 0.77f, 0.74f) : float3(0.82f, 0.83f, 0.80f)));
            if (!yellowMarking && roadTextureSliceCount >= 3U && detailFade > 0.0f) {
                const float3 paintTexture = sampleMaterialTexture(
                    float3(input.worldPosition.xz / 0.75f, 2.0f)).rgb;
                const float paintLuma = dot(paintTexture, float3(0.299f, 0.587f, 0.114f));
                markingColor *= lerp(1.0f, 0.72f + paintLuma * 0.34f, detailFade * 0.55f);
            }
            if (roadTextureSliceCount >= 22U && detailFade > .001f) {
                const float2 chipUv = input.worldPosition.xz / 1.8f;
                const float3 chipTex = sampleMaterialTextureBias(
                    float3(chipUv, 21.0f), .5f).rgb;
                const float chipLuma = dot(chipTex, float3(.2126f, .7152f, .0722f));
                const float lostPaint = smoothstep(.28f, .58f, chipLuma);
                mask *= 1.0f - lostPaint * detailFade * .62f;
            }
            const float scuff=cinemaNoise(input.worldPosition.xz/.43f+31.0f);
            const float tire=exp2(-150.0f*pow(abs(lateral)-.31f,2));
            markingColor*=1-(smoothstep(.57f,.82f,scuff)*.20f+tire*.13f)*detailFade;
            // Paint smaller than a pixel must fade before the mesh LOD drops
            // it, otherwise camera motion turns it into temporal glitter.
            float markingVisibility = 1.0f - smoothstep(240.0f, 700.0f,
                cameraWorldHeight);
            if (dashedMarking) {
                markingVisibility *= 1.0f - smoothstep(120.0f, 210.0f,
                    cameraWorldHeight);
            }
            bandColor = lerp(surfaceType == 1U ? roadConcreteColor(appearance) : asphalt,
                markingColor, mask * markingVisibility);
        }
        if (input.traffic == 255U) return lerp(bandColor, float3(0.15f, 0.85f, 1.0f), 0.78f);
        if (elementType == 0U && !laneMarking && !elementBoundary) {
            if (input.traffic == 1U) bandColor = lerp(bandColor, float3(0.10f, 0.78f, 0.42f), 0.78f);
            else if (input.traffic == 2U) bandColor = lerp(bandColor, float3(0.65f, 0.82f, 0.18f), 0.80f);
            else if (input.traffic == 3U) bandColor = lerp(bandColor, float3(0.98f, 0.68f, 0.10f), 0.84f);
            else if (input.traffic == 4U) bandColor = lerp(bandColor, float3(0.96f, 0.28f, 0.10f), 0.88f);
            else if (input.traffic == 5U) bandColor = lerp(bandColor, float3(0.72f, 0.04f, 0.12f), 0.92f);
        }
        return bandColor;
    }

    // A restrained shoulder/curb makes the road/terrain boundary readable
    // without another mesh or draw call.
    const float edge = junction ? 0.0f : antialiasedBand(abs(lateral), 0.94f, profile == 1 ? 0.07f : 0.045f);
    float3 color = lerp(asphalt, profile == 1 ? float3(0.40f, 0.41f, 0.40f) : float3(0.72f, 0.72f, 0.68f), edge * detailFade);

    if (!junction && detailFade > 0.0f) {
        float yellow = 0.0f;
        float white = 0.0f;
        if (profile == 2) {
            yellow = antialiasedBand(lateral, 0.0f, 0.025f) * dashMask(longitudinal, 2.2f, 2.0f);
        } else if (profile == 3) {
            yellow = max(antialiasedBand(lateral, -0.065f, 0.018f), antialiasedBand(lateral, 0.065f, 0.018f));
            white = max(antialiasedBand(lateral, -0.52f, 0.018f), antialiasedBand(lateral, 0.52f, 0.018f)) *
                dashMask(longitudinal, 2.8f, 2.2f);
        } else if (profile == 4) {
            color = lerp(color, float3(0.055f, 0.06f, 0.07f), antialiasedBand(lateral, 0.0f, 0.10f) * detailFade);
            white = max(antialiasedBand(lateral, -0.43f, 0.016f), antialiasedBand(lateral, 0.43f, 0.016f)) *
                dashMask(longitudinal, 3.5f, 2.2f);
            white = max(white, max(antialiasedBand(lateral, -0.82f, 0.014f), antialiasedBand(lateral, 0.82f, 0.014f)));
        }
        color = lerp(color, float3(0.92f, 0.76f, 0.18f), saturate(yellow * detailFade));
        color = lerp(color, float3(0.88f, 0.89f, 0.86f), saturate(white * detailFade));
    }

    // Traffic values are emitted only while its information view is active,
    // so the strong tint cannot leak into normal city presentation.
    if (input.traffic == 255U) return lerp(color, float3(0.15f, 0.85f, 1.0f), 0.78f);
    if (input.traffic == 1U) color = lerp(color, float3(0.10f, 0.78f, 0.42f), 0.78f);
    else if (input.traffic == 2U) color = lerp(color, float3(0.65f, 0.82f, 0.18f), 0.80f);
    else if (input.traffic == 3U) color = lerp(color, float3(0.98f, 0.68f, 0.10f), 0.84f);
    else if (input.traffic == 4U) color = lerp(color, float3(0.96f, 0.28f, 0.10f), 0.88f);
    else if (input.traffic == 5U) color = lerp(color, float3(0.72f, 0.04f, 0.12f), 0.92f);
    return color;
}

float streetLampPool(PixelInput input, uint profile) {
    if (profile == 0U || (input.assetMaterial & 0x80000000U) == 0U)
        return 0.0f;
    const float spacing = profile >= 4U ? 38.0f :
        (profile >= 3U ? 28.0f : (profile >= 2U ? 34.0f : 26.0f));
    const float furnitureStart = float(input.assetMaterial & 0x7fffU) * 0.5f;
    const float furnitureEnd = float((input.assetMaterial >> 15U) & 0x7fffU) * 0.5f;
    const bool shortLocal = profile == 1U &&
        furnitureEnd - furnitureStart < spacing * 0.75f;
    const float firstLamp = shortLocal ? (furnitureStart + furnitureEnd) * 0.5f :
        furnitureStart + spacing * 0.5f;
    const float lastLamp = shortLocal ? firstLamp : furnitureEnd - spacing * 0.25f;
    const uint element = (input.roadFlags >> 8U) & 0xffU;
    const bool maintenance = input.roadProfile != 0U && (maintenance_cover_element(element) || element == 17U);
    // Material UVs are local to the cover; tint RG carries parent-road coordinates.
    const float2 lampCoordinates = maintenance ? input.materialTint.rg : input.roadCoordinates;
    const float lampIndex = round((lampCoordinates.y - firstLamp) / spacing);
    const float lampPosition = firstLamp + lampIndex * spacing;
    const bool validLamp = lampIndex >= 0.0f && lampPosition <= lastLamp + 0.26f;
    const float alongDistance = abs(lampCoordinates.y - lampPosition);
    const uint segmentParity = (input.assetMaterial >> 30U) & 1U;
    const bool minimumSide = (uint(abs(lampIndex)) + segmentParity) % 2U == 0U;
    const float lampSide = minimumSide ? -0.88f : 0.88f;
    const float longitudinalFalloff = 1.0f - smoothstep(spacing * 0.06f,
        spacing * 0.43f, alongDistance);
    const float lateralFalloff = 1.0f - smoothstep(0.04f, 1.92f,
        abs(lampCoordinates.x - lampSide));
    float3 relative=input.worldPosition;relative.xz-=cameraOriginXZ;
    const float depth=dot(cameraRow3,float4(relative,1));
    // The near field is lit from actual lamp heads in the shared scene pass.
    // Keep only the distant aggregate approximation, with an overlap fade.
    const bool perspective=dot(cameraRow3.xyz,cameraRow3.xyz)>.5f;
    const float aggregate=perspective?lerp(0.62f,1.0f,smoothstep(140.0f,220.0f,depth)):1.0f;
    return validLamp ? longitudinalFalloff * lateralFalloff * aggregate *
        roadMouthWeight(input.assetMaterial, lampCoordinates.y) : 0.0f;
}

// Match street_lamp_colour() in graphics/street_lighting.h. Exact near-field
// sources use the lamp vertex tint; the distant road/actor field uses the
// parent road's stable hierarchy palette.
float3 streetLampColour(uint profile) {
    if (profile >= 4U) return float3(.90f, .95f, 1.0f);
    if (profile >= 3U) return float3(1.0f, .95f, .86f);
    if (profile >= 2U) return float3(1.0f, .86f, .66f);
    return float3(1.05f, .76f, .44f);
}

float3 streetLampDiffuse(float3 albedo, float3 normal, float pool, uint profile) {
    // Bounded overhead diffuse fill, not emissive paint. Local-light
    // occlusion is not represented by this analytical lamp field.
    const float incidence = .22f + .78f * saturate(normal.y);
    const float aerial = smoothstep(100.0f,450.0f,cameraWorldHeight);
    return saturate(albedo) * streetLampColour(profile) *
        (pool * nightFactor * incidence * lerp(.82f,1.35f,aerial) * lerp(1.0f,1.65f,eveningLightWeight()));
}

uint windowRoomHash(PixelInput input, float3 normal) {
    const uint pattern = (input.assetMaterial >> 18U) & 15U;
    const uint opening = (input.assetMaterial >> 2U) & 63U;
    const int2 cell = int2(floor(input.roadCoordinates + .0001f));
    const uint face = abs(normal.x) > abs(normal.z) ?
        (normal.x >= 0 ? 1U : 2U) : (normal.z >= 0 ? 3U : 4U);
    uint h = hash_u32(pattern * 0x9e3779b9U ^ face * 0x85ebca6bU ^
        opening * 0x165667b1U);
    h = hash_u32(h ^ asuint(cell.x) * 0xc2b2ae35U);
    return hash_u32(h ^ asuint(cell.y) * 0x27d4eb2fU);
}

#include "night_window.hlsli"
#include "building_palette.hlsli"

void detailedNightWindow(PixelInput input, float3 normal, uint use, out float schedule, out float3 tint) {
    // Adjacent modeled panes can reuse the same UVs and material. World-space
    // cells keep their schedules distinct even when those inputs are shared.
    const int3 cell=int3(floor(input.worldPosition/float3(3.1f,3.2f,3.1f)));
    const uint room=hash_u32(windowRoomHash(input,normal) ^ asuint(cell.x)*0x9e3779b9U ^
        asuint(cell.y)*0x85ebca6bU ^ asuint(cell.z)*0xc2b2ae35U);
    nightRoomAppearance(input.roadCoordinates,use,room,schedule,tint);
}

float detailedWindowRadiance(PixelInput input, float3 normal, uint use) {
    return nightRoomRadiance(input.roadCoordinates,input.worldPosition,windowRoomHash(input,normal),use);
}

// The far mesh tags broad walls that replace a modeled window grid.
// Reconstruct the same openings in both the full and aerial shaders.
bool hasFarFacadeWindows(PixelInput input, float3 normal) {
    // 0x5a: tall broad wall; 0x5b: low-rise far-massing wall (dimmer night rooms).
    const uint marker = input.assetMaterial & 0xff01U;
    return (marker == 0x5a00U || marker == 0x5b00U) && abs(normal.y) < .40f;
}

float3 farFacadeWindows(PixelInput input, float3 normal, inout float3 albedo) {
    const float2 tangent=normalize(float2(normal.z,-normal.x));
    const float2 facade=float2(dot(input.worldPosition.xz,tangent)/3.25f,input.worldPosition.y/3.2f);
    const float2 cell=floor(facade);
    const float2 local=frac(facade)-.5f;
    const float footprint=max(length(ddx(facade)),length(ddy(facade)));
    const float aa=clamp(footprint,.008f,.15f);
    const float detail=1.0f-smoothstep(.26f,.80f,footprint);
    const float opening=lerp(.38f,(1.0f-smoothstep(.34f-aa,.34f+aa,abs(local.x)))*
        (1.0f-smoothstep(.28f-aa,.28f+aa,abs(local.y))),detail);
    albedo=lerp(albedo,float3(.046f,.054f,.060f),opening*.92f);
    if (nightFactor<=.001f || nightWindowMode()==0U) return 0.0f.xxx;

    const uint use=(input.assetMaterial>>16U)&3U;
    const float wall=dot(input.worldPosition.xz,normal.xz);
    const uint room=hash_u32(asuint(int(cell.x))*0x9e3779b9U ^
        asuint(int(cell.y))*0x85ebca6bU ^ asuint(int(round(wall)))*0xc2b2ae35U);
    const float chance=saturate(nightRoomChance(use)*nightDensity1.z);
    const float selected=step(float(room&65535U)/65535.0f,chance);
    // Integrate each bay once it becomes sub-pixel, while retaining the same
    // occupation pattern as the camera moves across a readable facade.
    const float3 roomLight=lerp(nightRoomMeanTint(use)*chance,
        nightRoomTint(use,room)*selected,detail);
    const float lowRise = (input.assetMaterial & 0xff00U) == 0x5b00U ? .55f : 1.0f;
    return roomLight*opening*1.35f*nightFactor*disasterTuning.w*nightWindowEmissionScale()*lowRise;
}

#include "reference_house_lighting.hlsli"
#include "reference_cafe_lighting.hlsli"
#include "reference_workshop_lighting.hlsli"
#include "industrial_interior_lighting.hlsli"
#include "building_weathering.hlsli"
#include "building_interior.hlsli"

float windowCurtainTransmission(float2 uv, uint roomHash) {
    // Broad, derivative-filtered curtains: no fine stripe pattern to shimmer
    // in motion. V=0 is the top of the authored window quads.
    const float2 p = frac(uv);
    const float2 aa = max(fwidth(uv), .015f);
    const uint style = (roomHash >> 24U) & 3U;
    const float opening = lerp(.18f, .70f, float((roomHash >> 8U) & 255U) / 255.0f);
    float clearPane = 1.0f;
    if (style == 1U) clearPane = 1.0f - smoothstep(opening-aa.x, opening+aa.x, abs(p.x-.5f)*2.0f);
    if (style == 2U) clearPane = smoothstep(opening-aa.y, opening+aa.y, p.y);
    if (style == 3U) clearPane = .32f;
    const float transmission = lerp(.18f, 1.0f, clearPane);
    const float footprint = max(aa.x, aa.y);
    return lerp(transmission, style == 0U ? 1.0f : .48f,
        smoothstep(.08f, .40f, footprint));
}

float storefrontUvPhysicalAspect(PixelInput input) {
    const float2 uvDx=ddx(input.roadCoordinates),uvDy=ddy(input.roadCoordinates);
    const float3 worldDx=ddx(input.worldPosition),worldDy=ddy(input.worldPosition);
    const float determinant=uvDx.x*uvDy.y-uvDy.x*uvDx.y;
    if(abs(determinant)<1.0e-7f) return 1.0f;
    const float inverseDeterminant=rcp(determinant);
    const float3 worldPerU=(worldDx*uvDy.y-worldDy*uvDx.y)*inverseDeterminant;
    const float3 worldPerV=(-worldDx*uvDy.x+worldDy*uvDx.x)*inverseDeterminant;
    const float metresU=length(worldPerU),metresV=length(worldPerV);
    if(!isfinite(metresU)||!isfinite(metresV)||metresV<1.0e-5f) return 1.0f;
    return clamp(metresU/metresV,.08f,12.0f);
}

float2 storefrontInteriorCoverUv(float2 sourceUv,float panePhysicalAspect) {
    // The generated room plates are 3:2. Crop them like CSS cover instead of
    // stretching them to the authored pane; this is particularly important
    // for the laundry's circular doors and for transformed shopfronts.
    const float imageAspect=1.5f;
    float2 uv=saturate(sourceUv);
    if(panePhysicalAspect>imageAspect)
        uv.y=(uv.y-.5f)*(imageAspect/panePhysicalAspect)+.5f;
    else
        uv.x=(uv.x-.5f)*(panePhysicalAspect/imageAspect)+.5f;
    return saturate(uv);
}

float4 storefrontInterior(float2 sourceUv,uint family,float footprint,
    float panePhysicalAspect) {
    const float2 uv=saturate(sourceUv);
    const float edge=min(min(uv.x,1.0f-uv.x),min(uv.y,1.0f-uv.y));
    const float opening=smoothstep(.025f,.065f,edge);
    const float detailFade=1.0f-smoothstep(.035f,.16f,footprint);
    const float3 depthBase=family==0U ? float3(.13f,.105f,.065f) :
        family==1U ? float3(.105f,.075f,.050f) :
        family==2U ? float3(.075f,.090f,.095f) : float3(.105f,.090f,.070f);
    float feature=0.0f;
    float3 featureColor=depthBase;
    if(family==0U) {
        const float shelf=max(1.0f-smoothstep(.010f,.035f,abs(uv.y-.28f)),
            1.0f-smoothstep(.010f,.035f,abs(uv.y-.49f)));
        const float goods=smoothstep(.18f,.38f,frac(uv.x*7.0f))*(1.0f-
            smoothstep(.62f,.82f,frac(uv.x*7.0f)))*step(.20f,uv.y)*step(uv.y,.57f);
        feature=max(shelf,goods)*detailFade;
        featureColor=float3(.38f,.30f,.12f);
    } else if(family==1U) {
        const float counter=(1.0f-smoothstep(.010f,.035f,abs(uv.y-.31f)))*step(.16f,uv.x)*
            step(uv.x,.88f);
        const float backBar=(1.0f-smoothstep(.008f,.025f,abs(uv.y-.58f)))*step(.44f,uv.x);
        feature=max(counter,backBar)*detailFade;
        featureColor=float3(.31f,.20f,.12f);
    } else if(family==2U) {
        const float2 machineUv=float2(frac(uv.x*3.0f)-.5f,uv.y-.43f);
        const float2 physicalDoorUv=float2(machineUv.x*panePhysicalAspect/3.0f,
            machineUv.y);
        const float machineBody=(1.0f-smoothstep(.36f,.40f,max(abs(machineUv.x),abs(machineUv.y))))*
            step(.12f,uv.x)*step(uv.x,.88f);
        const float roundDoor=1.0f-smoothstep(.155f,.195f,length(physicalDoorUv));
        feature=max(machineBody*.32f,roundDoor)*detailFade;
        featureColor=float3(.24f,.31f,.32f);
    } else {
        const float plinth=(1.0f-smoothstep(.012f,.045f,abs(uv.y-.25f)))*step(.10f,uv.x)*
            step(uv.x,.90f);
        const float display=(1.0f-smoothstep(.24f,.29f,
            max(abs(frac(uv.x*4.0f)-.5f),abs(uv.y-.43f))))*step(.14f,uv.y);
        feature=max(plinth,display*.42f)*detailFade;
        featureColor=float3(.30f,.25f,.18f);
    }
    const float ceilingShade=lerp(.72f,1.0f,smoothstep(.18f,.82f,uv.y));
    return float4(lerp(depthBase*ceilingShade,featureColor,feature)*opening,
        opening*(.32f+feature*.48f));
}

// Shared by terrain/placed-prop and authored-building vegetation. These draw
// paths bind different arrays: road slices 13/14, manifest slices 55/56.
// A single resolver keeps colour and shadow alpha on the same actual asset.
bool vegetationCompactTextureHeap() {
    // Terrain adds forest-floor/scree after the existing leaf/bark slices.
    return roadTextureSliceCount == 15U || roadTextureSliceCount == 17U ||
        roadTextureSliceCount == 19U || roadTextureSliceCount == 22U ||
        roadTextureSliceCount == 23U || roadTextureSliceCount == 24U ||
        roadTextureSliceCount == 25U || roadTextureSliceCount == 26U ||
        roadTextureSliceCount == 28U || roadTextureSliceCount == 29U;
}
bool vegetationTexturesAvailable() {
    return vegetationCompactTextureHeap() || roadTextureSliceCount >= 57U;
}
float vegetationLeafSlice() { return vegetationCompactTextureHeap() ? 13.0f : 55.0f; }
float vegetationBarkSlice() { return vegetationCompactTextureHeap() ? 14.0f : 56.0f; }
bool vegetationUsesPineCard(PixelInput input) {
    return vegetationCompactTextureHeap() && roadTextureSliceCount>=26U &&
        (input.vegetationData.y & (1U<<24U))!=0U;
}
float vegetationLeafSliceForInput(PixelInput input) {
    return vegetationUsesPineCard(input) ? 25.0f : vegetationLeafSlice();
}
float3 vegetationLeafRepresentativeColor(float slice) {
    // The leaf slices' terminal mip is explicitly stored as linear-space
    // premultiplied RGB plus mean coverage. Dividing by coverage therefore
    // recovers the alpha-weighted visible colour even when transparent source
    // pixels contain non-black RGB; ordinary texture slices keep normal mips.
    // SampleLevel clamps 20 to the terminal mip for either texture-array size.
    const float4 atlasMean=sampleMaterialTextureLevel(
        float3(.5f,.5f,slice),20.0f);
    return saturate(atlasMean.rgb/max(atlasMean.a,.015f));
}
bool leafSpray(PixelInput input) {
    return input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial&0x0c000000U)==0x0c000000U;
}
float leafSprayMask(PixelInput input, out float4 leafSample) {
    leafSample=0.0f.xxxx;
    const float2 p=input.roadCoordinates;
    if(vegetationTexturesAvailable()) {
        const float2 uv=p*.5f+.5f;
        const bool pine=vegetationUsesPineCard(input);
        // Fine needle textures are highly minified in coastal stands. A
        // slightly coarser mip improves cache locality and reduces shimmer;
        // colour and shadow still sample the same coverage and mip.
        leafSample=sampleMaterialTextureBias(
            float3(uv,vegetationLeafSliceForInput(input)),pine?1.10f:.35f);
        const float alpha=leafSample.a;
        // A modest derivative allowance preserves thin serrated edges through
        // the generated mip chain without expanding the opaque card border.
        float cutoff=max(.06f,(pine?.20f:.34f)-fwidth(alpha)*.55f);
        // Far crown cards shrink to a handful of pixels. Their leaf atlas has
        // ~.345 mean alpha, almost exactly the near-card .34 cutoff: ordinary
        // mip filtering then makes whole distant crowns flicker or disappear.
        // Restore filtered coverage only for the Far tree LOD; leave authored,
        // Near/Mid and shadow-only cards on their existing source silhouette.
        if ((input.vegetationData.y & (1U<<13U))!=0U &&
            (input.vegetationData.y & 255U)==3U) {
            const float footprint=max(length(ddx(p)),length(ddy(p)));
            const float minification=smoothstep(.18f,.80f,footprint);
            cutoff=lerp(cutoff,min(cutoff,.14f),minification);
        }
        return alpha-cutoff;
    }
    // A card represents one leafy terminal spray, not seven oversized leaves.
    // Thirty small, overlapping blades retain roughly half coverage while
    // leaving enough negative space for real depth and masked shadows.
    float shape=min(.90f-abs(p.x),.018f-abs(p.y*.72f));
    [unroll] for(uint index=0U;index<30U;++index) {
        const uint row=index/6U, column=index-row*6U;
        const float jitter=frac(sin(float(index)*37.17f+11.3f)*43758.5453f)-.5f;
        const float2 center=float2(-.82f+float(column)*.328f+jitter*.055f,
            -.76f+float(row)*.38f-jitter*.045f);
        const float angle=(float((index*7U)%13U)-6.0f)*.115f+
            ((index&1U)!=0U?.34f:-.34f);
        const float c=cos(angle),s=sin(angle);
        const float2 d=p-center;
        const float2 leaf=float2(c*d.x+s*d.y,-s*d.x+c*d.y)/
            float2(.205f,.105f);
        shape=max(shape,(1.0f-dot(leaf,leaf))*.10f);
        // Short petioles connect the leaf mass without making an opaque card.
        const float2 stem=float2(d.x,d.y*.72f);
        shape=max(shape,min(.16f-abs(stem.x),.012f-abs(stem.y))*.08f);
    }
    return shape;
}
float leafSprayMask(PixelInput input) {
    float4 ignored;
    return leafSprayMask(input,ignored);
}
void clipFoliageLodTransition(PixelInput input, float2 viewOriginXZ) {
    if(input.foliageNormal.y < -16000.0f)return;
    if(input.vegetationData.x==0x42414b45U)return;
    // Authored factories reuse this word for their room schedule ordinal.
    // The shared shadow pass must not interpret ordinal 3 as Far foliage.
    if (input.vegetationData.y == 0U ||
        (input.traffic == 254U && (input.assetMaterial & (1U << 31U)) != 0U &&
            (input.vegetationData.x == 0x494e4455U || input.vegetationData.x == 0x5245544cU))) return;
    // Full resident shadow crowns have no colour transition. Avoid distance,
    // smoothstep and dither hash work when none of the later clips can run.
    [branch] if (!vegetation_has_lod_transition(input.vegetationData.y) &&
        (input.vegetationData.y & ((3U<<11U)|(3U<<14U)))==0U) return;
    const float rawDistanceXZ = length(input.worldPosition.xz - viewOriginXZ);
    const float distanceXZ = rawDistanceXZ /
        max(decalTuning.z, .01f);
    const uint lod = (input.vegetationData.y & 255U) - 1U;
    const uint readyMask = (input.vegetationData.y >> 8U) & 7U;
    const uint standFlags=input.vegetationData.y & (3U<<11U);
    const uint tinyFlags=input.vegetationData.y & (3U<<14U);
    const uint tinyWeight=(input.vegetationData.y>>16U)&255U;
    // Most distant crowns are complete silhouettes, outside every ownership
    // overlap. No dither hash or smoothstep contributes to their result.
    const bool distanceTransition=(lod<=1U && distanceXZ>=650 && distanceXZ<=950 && (readyMask&3U)==3U) ||
        (lod>=1U && distanceXZ>=2200 && distanceXZ<=3000 && (readyMask&6U)==6U);
    const bool tinyTransition=tinyFlags!=0U &&
        !((tinyFlags & (1U<<15U))!=0U && tinyWeight==255U);
    [branch] if(standFlags==0U && !distanceTransition && !tinyTransition) return;
    const float nearToMid = smoothstep(650.0f, 950.0f, distanceXZ);
    const float midToFar = smoothstep(2200.0f, 3000.0f, distanceXZ);
    const int2 cell = int2(floor(input.worldPosition.xz * 1.73f));
    const uint ditherHash = hash_u32(asuint(cell.x) ^ hash_u32(asuint(cell.y)) ^
        input.vegetationData.x);
    const float threshold = (float(ditherHash & 65535U) + 0.5f) / 65536.0f;
    if(standFlags!=0U) {
        // Source and stand use the same world-space pattern, independent of
        // tree identity, so coverage transfers only to an uploaded stand.
        const float standThreshold=(float(hash_u32(asuint(cell.x) ^ hash_u32(asuint(cell.y))) & 65535U)+.5f)/65536.0f;
        const float standFade=vegetation_stand_transition(distanceXZ);
        clip((standFlags & (1U<<12U))!=0U ?
            (standThreshold<standFade?1.0f:-1.0f) :
            (standThreshold>=standFade?1.0f:-1.0f));
    }
    if(tinyFlags!=0U) {
        const float tinyBlend=float((input.vegetationData.y>>16U)&255U)/255.0f;
        clip((tinyFlags & (1U<<15U))!=0U ?
            (threshold<tinyBlend?1.0f:-1.0f) :
            (threshold>=tinyBlend?1.0f:-1.0f));
    }
    // Complementary dither is safe only when both adjacent representations
    // are ready. Otherwise CPU visibility supplied one fallback that must not
    // be clipped merely because an async neighbour is absent.
    if (lod <= 1U && distanceXZ >= 650.0f && distanceXZ <= 950.0f &&
        (readyMask & 3U) == 3U)
        clip(lod == 0U ? (threshold >= nearToMid ? 1.0f : -1.0f) :
            (threshold < nearToMid ? 1.0f : -1.0f));
    else if (lod >= 1U && distanceXZ >= 2200.0f && distanceXZ <= 3000.0f &&
        (readyMask & 6U) == 6U)
        clip(lod == 1U ? (threshold >= midToFar ? 1.0f : -1.0f) :
            (threshold < midToFar ? 1.0f : -1.0f));
}

void clipSmallOptionalProp(PixelInput input, float2 viewOriginXZ) {
    if(input.foliageNormal.y < -16000.0f && input.foliageNormal.y > -32000.0f)return;
    const bool stableBicycle=input.foliageNormal.y < -32000.0f;
    // Effect flags contain random seeds, not roadside material bits. Without
    // this dispatch guard some entire plumes acquire the 380-640 m prop fade.
    if (buildingFireParticle(input.assetMaterial) || input.assetMaterial==0x534d4b45U) return;
    // City dressing uses the dedicated bit31+bit6 pair. Bit31 alone is the
    // existing authored-material identity shared by whole buildings, and
    // must never drive a small-prop fade. Roadside furniture already has its
    // own semantic flag; keep signal heads and luminaires at long distance.
    const bool cityProp = is_optional_city_prop(input.traffic,input.roadProfile,input.assetMaterial);
    const bool roadsideProp = input.roadProfile != 0U &&
        (input.roadFlags & (1U << 31U)) != 0U &&
        (input.roadFlags & ((1U << 28U) | (1U << 29U) | (1U << 30U))) == 0U;
    if (!cityProp && !roadsideProp) return;
    const float scale = max(.5f, waterTuning.y);
    const float distanceXZ = length((stableBicycle?asfloat(input.vegetationData):input.worldPosition.xz) - viewOriginXZ);
    const float fadeStart = cityProp ? 160.0f : 380.0f;
    const float fadeEnd = cityProp ? 320.0f : 640.0f;
    const float visibility = 1.0f - smoothstep(fadeStart * scale,
        fadeEnd * scale, distanceXZ);
    const int2 cell = stableBicycle?int2(floor(input.position.xy)):int2(floor(input.worldPosition.xz * 2.0f));
    const uint random = hash_u32(asuint(cell.x) ^ hash_u32(asuint(cell.y)));
    const float threshold = (float(random & 65535U) + .5f) / 65536.0f;
    clip(visibility - threshold);
}

bool authoredPedestrian(PixelInput input) {
    return input.traffic == 50U && input.assetMaterial == 0x4e504346U;
}

void clipAuthoredPedestrianFade(PixelInput input) {
    if (input.color.a >= .999f) return;
    // Screen-space coverage preserves the guard-band fade while keeping this
    // fully opaque mesh out of the expensive blended replay. The same cutout
    // applies to its shadow; no translucent caster survives at alpha zero.
    const float2 pixel=floor(input.position.xy);
    const float threshold=frac(52.9829189f*frac(dot(pixel,
        float2(.06711056f,.00583715f))));
    clip(saturate(input.color.a)-threshold-.0001f);
}

bool trueOverlayTransparency(PixelInput input) {
    return is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial) ||
        (input.color.a < .999f && !authoredPedestrian(input)) ||
        input.assetMaterial == 0x534d4b45U ||
        is_vehicle_clear_glazing(input.traffic,input.roadFlags);
}

bool japaneseRoadSign(PixelInput input) {
    return input.roadProfile != 0U &&
        (input.roadFlags & (1U << 31U)) != 0U &&
        ((input.roadFlags >> 8U) & 0xffU) == 21U;
}

float4 japaneseRoadSignArt(PixelInput input) {
    const uint tile = input.assetMaterial & 3U;
    const float2 atlasUv = (float2(float(tile & 1U), float(tile >> 1U)) +
        saturate(input.roadCoordinates)) * .5f;
    return japaneseRoadSignAtlas.SampleBias(roadTextureSampler, float3(atlasUv, 0.0f), .15f);
}

bool authoredRetail(PixelInput input) {
    return input.traffic==254U && input.vegetationData.x==0x5245544cU &&
        (input.assetMaterial&0x80000000U)!=0U;
}
uint authoredRetailState(PixelInput input) {
    if((input.vegetationData.y&256U)!=0U)return uint(input.retailCircuits.w+.5f);
    return retail_state((input.vegetationData.y>>3U)&3U,lightPadding0*24.0f);
}
void clipRetailOperation(PixelInput input) {
    if(authoredRetail(input))
        clip(retail_role_visible(input.vegetationData.y&7U,authoredRetailState(input))?1.0f:-1.0f);
}

// A bake is a material transfer, not a different lighting model. Keep the
// original untextured bicycle's roughness and use the same aerial shader.
// E6 is the offline evaluator's forced candidate, E7 a certified runtime pair.
bool bakedLodLow(PixelInput input) {
    return input.foliageNormal.y > -16000.0f && input.vegetationData.x==0x42414b45U && (input.vegetationData.y&0x00800000U)!=0U;
}
void prepareBakedLod(inout PixelInput input, bool aerial) {
    if(input.foliageNormal.y < -32000.0f){
        clipSmallOptionalProp(input,cameraOriginXZ);
        input.vegetationData=0;
        input.foliageNormal.y=-16384.0f; // already clipped; keep other material dispatch clean
        return;
    }
    if(input.vegetationData.x!=0x42414b45U)return;
    const uint profile=input.vegetationData.y;
    const bool low=(profile&0x00800000U)!=0U;
    const bool forced=(profile&0xff000000U)==0xe6000000U;
    if(forced)clip(low?1.0f:-1.0f); // evaluator source is a shadow-only companion
    if(!forced && (((profile>>16U)&127U)==0U || !aerial)) {
        clip(low?-1.0f:1.0f);
        return;
    }
    if(!forced) {
        float amount=0;
        if(aerial && !cinemaEnabled() && weatherWetness()<.001f && gpuWorkTuning.w>0) {
            const bool perspective=dot(cameraRow3.xyz,cameraRow3.xyz)>.5f;
            const float depth=dot(cameraRow3,float4(input.cameraRelativePosition,1));
            const float focal=gpuWorkTuning.w*.5f*length(cameraRow1.xyz);
            const float safeDepth=max(.001f,depth-4.0f);
            const float lateral=length(input.cameraRelativePosition-cameraEyeRelative);
            const float ppm=perspective?focal/safeDepth*sqrt(1+pow((lateral+4)/safeDepth,2)):focal;
            const float cap=float((profile>>16U)&127U)/16.0f;
            // The first adapter is tested on [2, cap] display pixels/metre.
            // Never extrapolate approval to untested subpixel raster phases.
            if(cap>=4 && ppm>=2)amount=smoothstep(2.0f,2.25f,ppm)*(1-smoothstep(cap*.5f,cap*.8f,ppm));
        }
        const uint2 pixel=uint2(input.position.xy);
        const float threshold=(float(hash_u32(pixel.x^hash_u32(pixel.y))&65535U)+.5f)/65536.0f;
        clip((low?threshold<amount:threshold>=amount)?1.0f:-1.0f);
    }
    if(low) {
        const float3 uv=float3(input.roadCoordinates,179.0f);
        // Each small chart owns its geometry coverage. Sampling level zero
        // avoids another chart leaking through a coarse shared atlas mip.
        const float3 base=sampleMaterialTextureLevel(uv,0).rgb;
        float3 normal=sampleMaterialTextureLevel(uv+float3(0,0,1),0).rgb*2-1;
        const float angle=float(profile&65535U)*(6.28318530718f/65535.0f);
        const float2 n=normal.xz;
        normal.xz=float2(n.x*cos(angle)-n.y*sin(angle),n.x*sin(angle)+n.y*cos(angle));
        float3 geometric=cross(ddx(input.cameraRelativePosition),ddy(input.cameraRelativePosition));
        normal*=dot(normal,geometric)<0?-1:1;
        if(normal.y<-.01f)normal=-normal;
        input.foliageNormal=normal*rsqrt(max(dot(normal,normal),1.e-20f));
        input.color=float4(base,1);
        input.roadFlags=0x8000df05U;
        input.assetMaterial&=0x80000040U; // preserve only the city prop identity
        input.roadCoordinates=0;
    }
}
void foliageDepthPS(PixelInput input) {
    if(bakedLodLow(input))discard; // source shadows do not change with camera LOD
    // A far crown is cast as one opaque ellipse outline, while Near/Mid/Far
    // card crowns cast only their leaf coverage (~1/3). Thin the outline to a
    // comparable canopy transmittance; the shadow filter averages the pattern,
    // so a distant stand no longer shades the ground much darker than near trees.
    if (input.roadSnowWear < -7.0f) {
        const uint2 texel=uint2(input.position.xy);
        const float threshold=(float(hash_u32(texel.x^hash_u32(texel.y*0x9e3779b9U))&65535U)+.5f)/65536.0f;
        clip(.55f-threshold);
    }
    clipRetailOperation(input);
    // Clear glazing contributes only a little reflected colour; its room and
    // furniture must remain visible and must not receive a solid pane shadow.
    if(is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial)) discard;
    if(is_vehicle_clear_glazing(input.traffic,input.roadFlags)) discard;
    // The shadow VS uses the quantized light-camera origin in b0. The renderer
    // therefore supplies the exact view-camera origin through these otherwise
    // unused shadow-pass b2 values. Resident Near/Mid casters deliberately
    // retain the legacy full-caster policy through their zero readiness bits;
    // sharing colour readiness here would fade toward an absent Far caster.
    clipFoliageLodTransition(input, float2(clipMinX, clipMinZ));
    // Optional props use the same texel-snapped origin as this shadow map.
    // Within a light cell its cached cutout is now exact; colour still uses
    // the unsnapped view origin. The fade differs only by that bounded snap.
    clipSmallOptionalProp(input, cameraOriginXZ);
    // Preserve the supplied sign silhouette in the shadow map as well.
    if (japaneseRoadSign(input)) clip(japaneseRoadSignArt(input).a - .20f);
    if (input.roadProfile != 0U &&
        ((input.roadFlags >> 8U) & 0xffU) == 19U) discard;
    // Mid-distance parcel props use a cutout atlas in the building texture
    // array. Match the colour pass alpha test so a flat card never casts a
    // rectangular shadow around its painted silhouette.
    const uint textureId = (input.roadFlags >> 24U) & 0x7fU;
    if (input.traffic == 254U && input.roadProfile == 0U &&
        textureId == 121U &&
        (input.assetMaterial & 1U) != 0U) {
        const float alpha = propImpostorAtlas.Sample(roadTextureSampler,
            float3(input.roadCoordinates, 0.0f)).a;
        const float cutoff = float((input.assetMaterial >> 8U) & 0xffU) / 255.0f;
        clip(alpha - cutoff);
    }
    if ((input.authoredTextureId & 0x000fffffU)!=0U &&
        !is_building_surface_texture(input.authoredTextureId & 0x000fffffU) && input.traffic==254U &&
        input.roadProfile==0U && (input.assetMaterial&1U)!=0U) {
        const float alpha=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
            input.roadCoordinates,.90f).a;
        clip(alpha-float((input.assetMaterial>>8U)&255U)/255.0f);
    }
    if (input.traffic == 31U && (input.authoredTextureId & 0x000fffffU) != 0U &&
        (input.assetMaterial & 0x8000ff00U) > 0x80000000U) {
        const float alpha = sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
            input.roadCoordinates, .35f).a;
        clip(alpha - float((input.assetMaterial >> 8U) & 255U) / 255.0f);
    }
    if(leafSpray(input)) clip(leafSprayMask(input));
}
void opaqueOverlayDepthPS(PixelInput input) {
    // The dynamic transport stream mixes opaque vehicles/pedestrians with
    // smoke and guard-band fades. Only physical opaque surfaces may enter the
    // sun depth map; otherwise a faded quad becomes a rectangular caster.
    clip(trueOverlayTransparency(input) ? -1.0f : 1.0f);
    if (authoredPedestrian(input)) clipAuthoredPedestrianFade(input);
    foliageDepthPS(input);
}

// Only validated rigid actors and lamp lenses can reach this PS.
// Keep the ordinary alpha/glazing coverage.
void stockActorDepthPS(PixelInput input) {
    clip(input.color.a < .999F || is_vehicle_clear_glazing(input.traffic, input.roadFlags) ? -1.F : 1.F);
}
// Integrate a periodic facade opening over the actual pixel footprint. Far
// buildings retain their mean glass coverage instead of sparkling or losing
// every window when their storeys become smaller than a pixel.
float pvOpeningIntegral(float t, float lo, float hi) {
    return floor(t) * (hi - lo) + clamp(frac(t) - lo, 0.0f, hi - lo);
}

float pvOpening(float t, float lo, float hi) {
    const float width = max(fwidth(t), .002f);
    return saturate((pvOpeningIntegral(t + width * .5f, lo, hi) -
        pvOpeningIntegral(t - width * .5f, lo, hi)) / width);
}

float3 pvBuildingMaterial(PixelInput input) {
    const uint kind = input.traffic - 60U;
    const uint family = kind / 3U;
    const uint tier = kind % 3U;
    // PV geometry reserves bit 24 for Manhattan and the low 24 for the
    // building identity. This contract is isolated from authored asset flags.
    const bool manhattan = (input.assetMaterial & 0x01000000U) != 0U;
    const uint buildingSeed = hash_u32(input.assetMaterial & 0x00ffffffU);
    const float variation = float(buildingSeed & 255U) / 255.0f;
    const float3 normal = surfaceNormal(input);
    const bool roof = abs(normal.y) > .50f;
    float3 masonry;
    if (family == 0U) {
        masonry = manhattan ? lerp(float3(.33f,.18f,.12f), float3(.56f,.45f,.31f), variation) :
            lerp(float3(.49f,.46f,.41f), float3(.76f,.73f,.66f), variation);
        if (tier == 2U) masonry = lerp(masonry, float3(.64f,.65f,.62f), .54f);
    } else if (family == 1U) {
        masonry = manhattan ? lerp(float3(.46f,.35f,.25f), float3(.65f,.59f,.47f), variation) :
            lerp(float3(.52f,.53f,.51f), float3(.72f,.68f,.59f), variation);
    } else {
        masonry = lerp(float3(.46f,.49f,.50f), float3(.70f,.70f,.66f), variation);
    }
    float3 albedo = masonry;
    float pane = 0.0f;
    float signage = 0.0f;
    float occupied = .45f;
    float3 signColor = 0.0f.xxx;
    float roughness = .82f;
    if (roof) {
        const float3 gravel = lerp(float3(.27f,.28f,.27f), float3(.44f,.43f,.39f), variation);
        albedo = family == 0U && tier == 0U && !manhattan ?
            lerp(float3(.19f,.23f,.27f), float3(.36f,.30f,.25f), variation) : gravel;
    } else {
        const float2 tangent = normalize(float2(-normal.z, normal.x));
        const float axis = dot(input.worldPosition.xz, tangent) + variation * 19.0f;
        const float height = input.worldPosition.y;
        // R: domestic openings / apartment balconies / tower loggias.
        // C: wide shopfronts / stacked tenant floors / hotel window bays.
        // O: ribbon windows / framed curtain wall / narrow tower mullions.
        float bay = 3.4f, storey = 3.05f, x0 = .23f, x1 = .69f, y0 = .23f, y1 = .78f;
        if (kind == 1U) { bay = 3.3f; x0 = .12f; x1 = .83f; y0 = .24f; y1 = .82f; }
        if (kind == 2U) { bay = 3.0f; x0 = .10f; x1 = .88f; y0 = .16f; y1 = .82f; }
        if (kind == 3U) { bay = 4.8f; storey = 3.9f; x0 = .08f; x1 = .90f; y0 = .10f; y1 = .79f; }
        if (kind == 4U) { bay = 3.9f; storey = 3.6f; x0 = .10f; x1 = .90f; y0 = .22f; y1 = .82f; }
        if (kind == 5U) { bay = 2.8f; storey = 3.5f; x0 = .19f; x1 = .80f; y0 = .13f; y1 = .84f; }
        if (kind == 6U) { bay = 5.4f; storey = 3.7f; x0 = .035f; x1 = .96f; y0 = .27f; y1 = .82f; }
        if (kind == 7U) { bay = 2.1f; storey = 3.85f; x0 = .07f; x1 = .93f; y0 = .12f; y1 = .86f; }
        if (kind == 8U) { bay = 1.65f; storey = 3.9f; x0 = .055f; x1 = .945f; y0 = .08f; y1 = .91f; }
        const float2 grid = float2(axis / bay, height / storey);
        pane = pvOpening(grid.x, x0, x1) * pvOpening(grid.y, y0, y1);
        const float floorBand = pvOpening(grid.y, .0f, family == 0U && tier > 0U ? .13f : .065f);
        albedo *= 1.0f - floorBand * (family == 0U ? .25f : .15f);
        // Manhattan brick courses stay fine and restrained; Tokyo apartments
        // have broad pale balcony slabs and recessed glazing.
        if (manhattan && family == 0U && tier < 2U) {
            const float mortar = pvOpening(height / .23f, .0f, .045f);
            albedo = lerp(albedo, masonry * 1.12f, mortar * .35f);
        }
        const float3 glass = family == 0U ? float3(.12f,.19f,.22f) :
            lerp(float3(.12f,.22f,.28f), float3(.22f,.32f,.36f), variation);
        const float skyReflection = .82f + .18f * saturate(normal.x * .4f + normal.z * .6f + .5f);
        albedo = lerp(albedo, glass * skyReflection, pane);
        roughness = lerp(.82f, family == 2U ? .29f : .43f, pane);
        const float fine = 1.0f - smoothstep(.35f, 1.5f, max(fwidth(grid.x), fwidth(grid.y)));
        const int2 room = int2(floor(grid));
        const float roomRandom = hash_corner(room.x, room.y, buildingSeed);
        const float nearDensity = nightNearDensity(family == 0U ? 0U :
            family == 1U ? 1U : 3U);
        const float roomThreshold = (family == 2U ? .60f : .44f) +
            (1.0f - nearDensity) * .24f;
        occupied = lerp(.45f, step(roomThreshold, roomRandom), fine);
        if (family == 1U && tier < 2U && !manhattan) {
            // Stacked narrow commercial premises are characteristic of the
            // station's east side. Signs occupy spandrels, never entire walls.
            const float tenant = pvOpening(axis / 8.0f, .08f, .76f);
            signage = tenant * pvOpening(grid.y, .83f, .96f) *
                (1.0f - smoothstep(28.0f, 45.0f, height));
            signColor = variation < .33f ? float3(.66f,.10f,.065f) :
                variation < .67f ? float3(.06f,.25f,.47f) : float3(.80f,.55f,.12f);
            albedo = lerp(albedo, signColor, signage * .90f);
        }
    }
    const float3 sunDir = normalize(sunDirection);
    const float shadow = (daylight > 0.001f && dot(normal, sunDir) > 0.0f) ?
        directionalShadowFactor(input.worldPosition, normal) : 1.0f;
    const float3 view = -normalize(cameraRow2.xyz);
    float3 lit = albedo * cinemaAmbient(normal, daylight, nightFactor * nightAmbientScale(), weatherWetness());
    lit += cinemaDirect(albedo, normal, view, sunDir, roughness,
        lerp(.025f,.06f,pane)) * sunColor * 3.5f * daylight * shadow;
    const float3 roomLight = family == 2U ? float3(.86f,.88f,.72f) : float3(1.0f,.70f,.38f);
    lit += roomLight * pane * occupied * nightFactor * disasterTuning.w *
        saturate(nightNearDensity(family == 0U ? 0U : family == 1U ? 1U : 3U)) *
        (family == 1U ? .50f : .36f);
    lit += signColor * signage * nightFactor * .65f;
    return lit;
}

float particleDetail(PixelInput input) {
    const float footprint=max(length(ddx(input.roadCoordinates)),length(ddy(input.roadCoordinates)));
    return combustion_detail(vegetationTuning.z,
        length(input.cameraRelativePosition-cameraEyeRelative),footprint);
}

float2 particleBillows(float2 uv,float2 flow,float detail) {
    const float coarse=fireNoise(uv*2.15f+flow);
    float fine=.5f;
    [branch] if(detail>.001f)
        fine=lerp(.5f,fireNoise(uv*5.4f+flow*1.37f+
            float2(coarse-.5f,.5f-coarse)*.8f),detail);
    return float2(coarse,fine);
}

float4 shadePlume(PixelInput input,bool industrial) {
    const float2 uv=input.roadCoordinates;
    const float3 rnd=float3(input.roadFlags&255U,(input.roadFlags>>8U)&255U,
        (input.roadFlags>>16U)&255U)/255.0f;
    const float age=input.materialTint.b;
    const float detail=particleDetail(input)*(industrial ? saturate(vegetationTuning.z-2) : 1);
    // Slowly rolling noise follows the common flow while each seeded outlet
    // retains its own shape. Two value-noise evaluations maximum, one on Low
    // or unresolved/far particles. Industrial uses a second octave only on
    // Cinematic; there are no texture or shadow-map samples.
    const float2 flow=float2(rnd.x*11+age*.8f,
        rnd.z*17-waterAnimationTime*(industrial ? .19f : .14f));
    const float2 plumeUv=uv+float2(uv.y*.16f,0);
    float2 billow;
    [branch] if(industrial) {
        // Retain the existing integer-hash noise cost on ordinary industrial
        // smoke; moving to the flame's sine hash would change that budget.
        billow=float2(water_hash01(plumeUv*2.15f+flow,37U,1.0f),.5f);
        [branch] if(detail>.001f)
            billow.y=lerp(.5f,water_hash01(plumeUv*5.4f+flow*1.37f+
                float2(billow.x-.5f,.5f-billow.x)*.8f,37U,1.0f),detail);
    } else billow=particleBillows(plumeUv,flow,detail);
    const float2 shape=uv*float2(.96f,1.02f);
    const float boundary=1-dot(shape,shape)+(billow.x-.5f)*.60f+(billow.y-.5f)*.24f;
    const float edge=smoothstep(0,.62f,boundary);
    const float density=edge*(.22f+.78f*smoothstep(.16f,.80f,billow.x*.72f+billow.y*.28f));
    const float alpha=1-exp2(-density*input.color.a*2.3f);
    clip(alpha-.002f);
    const float3 toEye=normalize(cameraEyeRelative-input.cameraRelativePosition);
    const float3 normal=normalize(normalize(cameraRow0.xyz)*uv.x*.65f+
        normalize(cameraRow1.xyz)*uv.y*.65f+toEye*sqrt(saturate(1-dot(uv,uv))+.05f));
    const float wrapped=saturate(dot(normal,normalize(sunDirection))*.55f+.45f);
    const float rim=pow(saturate(dot(-toEye,normalize(sunDirection))),4)*(1-density);
    const float entrainment=smoothstep(.10f,.90f,age);
    const float3 albedo=industrial ? float3(.56f,.58f,.60f) :
        lerp(float3(.075f,.072f,.068f),float3(.24f,.25f,.26f),entrainment);
    // Dense soot darkens its own centre; diffuse sky and sunward rims give the
    // plume volume. Ambient stays restrained at night rather than self-lit gray.
    float3 light=sceneAmbientColor()*(.60f+.20f*uv.y)+
        sunColor*daylight*(.24f+wrapped*.80f+rim*.24f)*(1-density*.42f);
    float3 color=albedo*light;
    if(!industrial) {
        // Analytic near-source firelight only, decaying with plume age. Actual
        // receiver warmth uses the existing HDR bloom/night-spill facilities.
        const float warmth=(1-entrainment)*exp2(-age*6)*input.materialTint.g;
        color+=float3(.16f,.033f,.004f)*warmth*(1-saturate(uv.y)*.65f);
    }
    return float4(color,alpha);
}

// Gravel needs a steeper bounded gradient than the general-purpose .22 cap.
float3 ballastBump(float3 n, float3 p, float height, float metres) {
    const float3 dx = ddx(p), dy = ddy(p);
    const float3 r1 = cross(dy, n), r2 = cross(n, dx);
    const float det = dot(dx, r1);
    float3 gradient = (ddx(height) * r1 + ddy(height) * r2) *
        (abs(det) > 1.e-8f ? metres / det : 0.0f);
    gradient *= min(1.0f, .50f / max(length(gradient), 1.e-5f));
    return normalize(n - gradient);
}

float3 authoredSurfaceEnvironment(float3 n,float3 v,float3 sun,float3 tint,
    float day,float wet,float roughness,float f0) {
#if METROPLEX_AUTHORED_LIGHT
    // Keep broad indirect specular energy and Fresnel without the cloud noise
    // and solar lobes. Window radiance keeps cinemaArchitecturalGlazing below.
    const float sky=saturate(n.y*.5f+.5f);
    const float3 broad=lerp(float3(.13f,.14f,.14f),float3(.26f,.31f,.38f),sky)*day+
        float3(.010f,.016f,.028f)*(1-day);
    const float nv=saturate(abs(dot(n,v)));
    const float fresnel=f0+(1-f0)*pow(1-nv,5);
    return broad*fresnel*(1-.48f*roughness);
#else
    return cinemaSurfaceEnvironment(n,v,sun,tint,day,wet,roughness,f0);
#endif
}

float3 shadeVegetationSurface(PixelInput input, float4 leafCardSample, float wetness, float3 lit) {
        // Legacy vegetation/props were flat vertex colour with no sun response.
        // Give these meshes the same light as the buildings around them.
        float3 n=surfaceNormal(input);
        if ((input.assetMaterial & 0x08000000U) != 0U)
            n=normalize(input.foliageNormal);
        float3 albedo=input.color.rgb;
        // Exact 27..25 marker 101: near atlas cards can naturally set bit25
        // through their packed normal, but also carry bit26. Requiring bit26
        // clear prevents their UVs from being mistaken for proxy oct normals.
        const bool opaqueForestProxy=input.traffic==254U&&input.roadProfile==0U&&
            (input.assetMaterial&0x0e000000U)==0x0a000000U;
        const bool authoredHedge=input.traffic==254U&&input.roadProfile==0U&&
            (input.assetMaterial&0x2e000000U)==0x2a000000U;
        const bool bakedCrown=opaqueForestProxy && (input.assetMaterial & forestImpostorMaterial)!=0U &&
            (input.vegetationData.y & (1U<<15U))!=0U;
        const bool foliage=leafSpray(input)||opaqueForestProxy||
            (albedo.g>albedo.r*1.35f&&albedo.g>albedo.b*1.4f);
        const float canopyDistance=foliage ? length(input.cameraRelativePosition-cameraEyeRelative) : 0.0f;
        // Only resident color foliage carries bit 13; authored plants and
        // shadow-only draws retain their existing material response.
        const bool residentCrown=foliage && (input.vegetationData.y & (1U<<13U))!=0U;
        const float crownDepth=residentCrown ? smoothstep(450.0f,1800.0f,canopyDistance) : 0.0f;
        const float canopyLightingBlend=residentCrown?.22f*smoothstep(150.0f,650.0f,canopyDistance):0.0f;
        const float macroNormalLength2=dot(input.canopyLighting.xyz,input.canopyLighting.xyz);
        const float3 sharedCanopyNormal=macroNormalLength2>.25f?
            input.canopyLighting.xyz*rsqrt(macroNormalLength2):float3(0,1,0);
        // Match the broad lighting envelope without replacing leaf/ellipsoid
        // normals. Full normal replacement erased all crown volume by 180m.
        n=normalize(lerp(n,sharedCanopyNormal,canopyLightingBlend));
        float leafSnow=0.0f;
        if (foliage && debugMode == 0U) {
            // Snow occupies the upper branch surfaces. Thin leaves below
            // still transmit light through their own pigment.
            const float cover = snowRegionalCover(input.worldPosition);
            if (cover > .001f) {
                const float crown = smoothstep(.18f, .90f, n.y) *
                    (1.0f - crownDepth * .30f);
                leafSnow = snowPatchCoverage(cover * crown,
                    input.worldPosition + float3(0.0f, 0.0f, input.worldPosition.y * .43f), 1.9f) * .75f;
            }
        }
        if(foliage) {
            // Card-local leaf-scale mottling survives vertex interpolation but
            // fades naturally with derivatives. It is albedo variation, never
            // emissive noise, and the same analytic mask still owns coverage.
            if(bakedCrown) {
                albedo = leafCardSample.rgb * input.color.rgb / max(leafCardSample.a,.01f);
            } else if(leafSpray(input)&&vegetationTexturesAvailable()) {
                // Vertex colour remains a crown-level tint/occlusion term;
                // the atlas supplies real leaf colour, veins and imperfections.
                // The needle source is much darker than the old broadleaf
                // atlas in linear space; preserve a deep green pine without
                // turning the whole coastal canopy nearly black.
                const float3 pineBalance=vegetationUsesPineCard(input) ?
                    float3(1.55f,1.55f,1.35f) : 1.0f.xxx;
                albedo=leafCardSample.rgb*pineBalance*(.65f+input.color.rgb*1.25f);
            } else if(authoredHedge&&vegetationTexturesAvailable()) {
                // Opaque clipped-box hedges reuse the real leaf atlas without
                // inheriting card alpha topology. World-metre projection keeps
                // the leaf scale consistent across differently sized courts.
                // Dominant-axis projection gives the horizontal clipped top a
                // real XZ footprint instead of collapsing it to a one-pixel
                // stripe, while each vertical face keeps a metre-scale XY/ZY
                // leaf field without requiring extra geometry UV channels.
                const float3 hedgeAxis=abs(n);
                const float2 hedgeUv=(hedgeAxis.y>.65f ? input.worldPosition.xz :
                    (hedgeAxis.x>hedgeAxis.z ? input.worldPosition.zy :
                        input.worldPosition.xy))/.75f;
                const float footprint=max(length(ddx(hedgeUv)),length(ddy(hedgeUv)));
                const float hedgeLod=lerp(.30f,1.35f,
                    smoothstep(.14f,.62f,footprint));
                // ID 92 is an opaque clipped-broadleaf BaseColor authored for
                // this carrier. Older arrays fall back to the alpha leaf atlas
                // with transparent texels filled by its representative colour.
                float3 leafColor;
                if(roadTextureSliceCount>=92U) {
                    leafColor=sampleMaterialTextureBias(
                        float3(hedgeUv,91.0f),hedgeLod).rgb;
                } else {
                    const float4 leafTexture=sampleMaterialTextureBias(
                        float3(hedgeUv,vegetationLeafSlice()),hedgeLod);
                    const float coverage=smoothstep(.06f,.34f,leafTexture.a);
                    leafColor=lerp(vegetationLeafRepresentativeColor(vegetationLeafSlice()),
                        leafTexture.rgb,coverage);
                }
                albedo=leafColor*(.68f+input.color.rgb*1.18f);
                n=cinemaBump(n,input.cameraRelativePosition,
                    dot(leafColor,float3(.2126f,.7152f,.0722f)),.028f);
            } else if(opaqueForestProxy&&vegetationTexturesAvailable()) {
                // Mid/far proxy colour inherits the same real atlas albedo and
                // crown tint response as near cards, but remains opaque: bit26
                // is deliberately absent, so coverage/shadow topology is not
                // changed at the LOD boundary.
                albedo=vegetationLeafRepresentativeColor(vegetationLeafSliceForInput(input))*(
                    .65f+input.color.rgb*1.25f);
                if(vegetationUsesPineCard(input)) albedo*=float3(1.55f,1.55f,1.35f);
                // Subpixel crowns lose most internal leaf highlights. Keep
                // their average canopy colour legible at district distance.
                // Tiny crowns and stands use the source leaf albedo directly;
                // the old aerial brightness boost made them lime green.
                if(!residentCrown && (input.vegetationData.y & ((1U<<12U)|(1U<<15U)))==0U)
                    albedo*=1.0f+0.40f*smoothstep(900.0f,2800.0f,canopyDistance);
            } else {
                const float footprint=max(length(ddx(input.roadCoordinates)),
                    length(ddy(input.roadCoordinates)));
                const float detailFade=1.0f-smoothstep(.10f,.48f,footprint);
                const float leafDetail=cinemaNoise(input.roadCoordinates*7.5f+
                    float2(float(input.assetMaterial&255U)*.013f,4.7f));
                albedo*=.88f+leafDetail*.20f*detailFade;
            }
            // Stable per-tree tint is shared by near cards and opaque Mid/Far
            // proxies. Four geometric species and CPU height variation remain
            // authoritative; this only adds restrained leaf-pigment variation.
            const uint treeSeed=input.vegetationData.x!=0U ? input.vegetationData.x :
                hash_u32(asuint(floor(input.worldPosition.x * .19f)) ^
                    asuint(floor(input.worldPosition.z * .19f)));
            const float pigment=float(hash_u32(treeSeed^0x4c454146U)&65535U)/65535.0f;
            if (residentCrown && opaqueForestProxy) {
                // Keep atlas mottling, but bring the area-averaged canopy
                // towards the terrain palette as leaf detail falls below a
                // pixel. Blend in albedo space so dusk and shadows still work.
                const float atlasRelief = saturate(albedo.g * 9.0f);
                const float relief = saturate(.25f + .45f * atlasRelief + .2f * saturate(n.y));
                albedo = lerp(albedo, woodlandCanopyAlbedo(relief, pigment), .76f * crownDepth);
            }
            const float pigmentStrength=vegetationTuning.x*(1.0f-.2f*crownDepth);
            const float warm=(2.0f*pigment-1.0f)*pigmentStrength;
            albedo*=float3(1.0f+warm*.14f,1.0f-warm*.07f,
                1.0f-warm*.16f)*
                (1.0f+(pigment-.5f)*.24f*pigmentStrength);
            // Koyo: in the autumn window about 40% of crowns turn maple red,
            // 30% ginkgo/zelkova yellow-orange and the rest stay evergreen.
            // Luminance is kept so canopy value structure survives.
            {
                const float autumnColour=saturate(seasonalGround.y*1.1f);
                const float species=float(hash_u32(treeSeed^0x4b4f594fU)&65535U)/65535.0f;
                const float leafLuma=dot(albedo,float3(.2126f,.7152f,.0722f));
                const float3 koyo=species<.40f ? leafLuma*float3(3.20f,.75f,.35f) :
                    (species<.70f ? leafLuma*float3(2.40f,1.90f,.35f) : albedo);
                const float onset=saturate(autumnColour*(.65f+pigment*.70f));
                albedo=lerp(albedo,koyo,onset);
            }
            if(opaqueForestProxy && !bakedCrown) {
                const float terrainBlend=saturate(vegetationTuning.y*.18f)*
                    smoothstep(550.0f,1900.0f,canopyDistance);
                albedo=lerp(albedo,float3(.10f,.17f,.095f),terrainBlend);
            }
            albedo=lerp(albedo,albedo*float3(1.02f,.93f,.89f),.22f);
        }
        const float3 leafPigment=albedo;
        albedo=snowAlbedo(albedo,leafSnow);
        // Distant, resident crowns lose their internal leaf layers to pixel
        // filtering. Retain a soft underside occlusion and reduce the ambient
        // and transmission lift as those layers merge into a canopy mass.
        const float crownHemisphere=saturate(n.y*.5f+.5f);
        albedo*=lerp(1.0f,.64f+.36f*crownHemisphere,crownDepth);
        const float crownShadowBlend=residentCrown?.20f*smoothstep(250.0f,900.0f,canopyDistance):0.0f;
        float shadow=directionalShadowFactor(lerp(input.worldPosition,input.canopyAnchor,crownShadowBlend),n);
        if(foliage) shadow=lerp(shadow,1.0f,lerp(.20f,.32f,crownDepth));
        float3 canopyNormal=n;
        const float macroLength2=dot(input.canopyLighting.xyz,input.canopyLighting.xyz);
        if(residentCrown && macroLength2>.25f) {
            const float3 terrainNormal=input.canopyLighting.xyz*rsqrt(macroLength2);
            // Preserve near leaves and their hemisphere occlusion while distant
            // direct light follows the actual terrain-facing canopy envelope.
            const float3 mixedNormal=lerp(n,terrainNormal,.35f*crownDepth);
            const float mixedLength2=dot(mixedNormal,mixedNormal);
            canopyNormal=mixedLength2>1e-6f ? mixedNormal*rsqrt(mixedLength2) : terrainNormal;
        }
        const float3 foliageNormal = foliage ? normalize(lerp(canopyNormal, float3(0.0f, 1.0f, 0.0f), 0.28f)) : n;
        // Cloud visibility attenuates solar light independently of the local
        // crown shadow softening. Skylight and moonlight remain available.
        const float3 sunDir=normalize(sunDirection);
        const float cloudSun=residentCrown && input.canopyLighting.w>=0.0f ?
            saturate(input.canopyLighting.w) : cinemaCloudShadow(input.worldPosition,sunDir,
                waterTuning.w,vegetationTuning.w,wetness);
        // Filtering a distribution of leaf normals into one canopy normal
        // must retain its mean projected area, rather than aligning every leaf
        // with that normal and increasing the absorbed/returned solar energy.
        const float canopySolarArea=1.0f-.24f*crownDepth;
        lit=albedo*cinemaAmbient(foliageNormal,daylight, nightFactor * nightAmbientScale(),wetness)*sceneIndirectScale()*(foliage ? 1.24f-.34f*crownDepth+.14f*crownHemisphere : 1.0f)*shadowIndirectScale(shadow,wetness);
        const float3 solarLight=sunColor*daylight*cloudSun*canopySolarArea;
        const float sunFacing=dot(canopyNormal,sunDir);
        if (foliage) {
            // A grazing neutral GGX lobe treated the whole crown like a wax
            // sculpture. Broad, pigment-bound leaf reflection and thinner
            // backlit transmission keep green detail even against the sun.
            const float3 viewFromEye=normalize(input.cameraRelativePosition-cameraEyeRelative);
            const float sunBehind=saturate(dot(viewFromEye,sunDir));
            const float front=saturate(sunFacing);
            const float thinLeaf=leafSpray(input) || bakedCrown ? 1.0f : .62f;
            const float wax=front*front*(1.0f-sunBehind*sunBehind)*(.075f+wetness*.045f);
            const float transmission=(saturate(-sunFacing)*.28f+
                sunBehind*sunBehind*(.18f+.16f*(1.0f-front)))*
                thinLeaf*(1.0f-.38f*crownDepth)*(1.0f-leafSnow);
            lit+=albedo*solarLight*(front+wax)*shadow*(1.0f-wetness*.56f);
            lit+=leafPigment*float3(1.06f,1.24f,.44f)*solarLight*transmission*
                lerp(.42f,1.0f,shadow);
        } else if (cinemaEnabled()) {
            lit+=cinemaDirect(albedo,canopyNormal,-normalize(cameraRow2.xyz),sunDir,.85f,.028f)*
                solarLight*3.5f*(1-wetness*.68f)*shadow;
        } else {
            lit+=albedo*solarLight*saturate(sunFacing)*shadow;
        }
        lit *= 1.0f-wetness*(foliage ? .10f : .04f);
        // The complementary dither already weights coverage during transition;
        // shade each surviving billboard sample at its full target value.
        if (!bakedCrown && (input.vegetationData.y & (1U<<15U))!=0U)
            lit*=seasonalGround.w;
    return lit;
}

float buildingSurfaceTextureMultiplier(PixelInput input, uint id) {
    if (input.authoredTextureBinding.x == authored_texture_missing_pool) return 1.0f;
    const float3 normal = abs(surfaceNormal(input));
    float2 uv = normal.y >= max(normal.x,normal.z) ? input.worldPosition.xz :
        normal.x >= normal.z ? input.worldPosition.zy : input.worldPosition.xy;
    float repeat = .8f;
    float strength = .50f;
    switch (id) {
        case surface_steel: case surface_painted_metal: repeat=2.6f; strength=.36f; break;
        case surface_wood: repeat=1.6f; strength=.65f; break;
        case surface_tile: case surface_slate: case surface_brick: repeat=.52f; strength=.72f; break;
        case surface_metal_roof: repeat=.63f; strength=.65f; break;
        case surface_paint: case surface_plastic: repeat=2.3f; strength=.27f; break;
        case surface_glass: repeat=1.3f; strength=.095f; break;
        case surface_water:
            uv=input.worldPosition.xz+float2(.18f,-.12f)*waterAnimationTime;
            repeat=.58f; strength=.35f; break;
        case surface_ceramic_cell: repeat=1.2f; strength=.54f; break;
    }
    const float detail=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,uv*repeat,.45f).r;
    // A middle-grey mean makes the detail independent of the base pigment.
    return 1.0f + (detail-.5f)*strength;
}

float4 shadeSurface(PixelInput input) {
    clipRetailOperation(input);
    clipSmallOptionalProp(input, cameraOriginXZ);
    if (buildingFireParticle(input.assetMaterial)) {
        const float2 uv = input.roadCoordinates;
        if(input.assetMaterial==0x46495210U) return shadePlume(input,false);
        if (input.assetMaterial == 0x46495211U) {
            const float phase=float(input.roadProfile&65535U)/65536.0f;
            const float3 rnd=float3(input.roadFlags&255U,(input.roadFlags>>8U)&255U,
                (input.roadFlags>>16U)&255U)/255.0f;
            const float t=waterAnimationTime;
            const float v=uv.y*.5f+.5f;
            const float detail=particleDetail(input);
            const float2 flow=float2(rnd.x*17,rnd.z*19-t*(1.15f+rnd.y*.45f));
            const float2 billow=particleBillows(float2(uv.x,v*1.35f),flow,detail);
            float filament=.5f;
            // Cinematic alone resolves finer tip filaments, and only when a
            // near flame covers enough pixels. High keeps the old two octaves.
            [branch] if(vegetationTuning.z>2.5f && detail>.001f)
                filament=lerp(.5f,fireNoise(float2(uv.x*10,v*13)+flow*1.7f),detail);
            const bool baseFire=input.materialTint.b>.5f;
            const float curl=(billow.x-.5f)*(.10f+v*.62f)+
                sin(v*6-t*2.7f+phase*13)*v*.13f;
            const float width=lerp(baseFire ? .98f : .84f,.12f,v);
            const float lateral=abs(uv.x+curl);
            const float density=1-lateral/max(.12f,width)-v*.42f+
                (billow.x-.5f)*(.24f+v*.95f)+(billow.y-.5f)*v*.55f+
                (filament-.5f)*v*.20f;
            const float erosion=smoothstep(-.12f,.25f,density);
            const float tip=1-smoothstep(.70f+billow.x*.15f,1,v);
            const float alpha=input.color.a*erosion*smoothstep(0,.012f,v)*tip;
            clip(alpha-.002f);
            // A continuous pale core with translucent orange edge fragments.
            // Only the core carries strong HDR energy; an opaque red cone
            // cannot reproduce the hot white/yellow centre of the reference.
            const float hot=smoothstep(.12f,.88f,density)*
                (1-.78f*smoothstep(.16f,.93f,v));
            float3 emission=lerp(float3(1.45f,.14f,.003f),float3(4.8f,1.75f,.09f),
                smoothstep(.04f,.48f,hot));
            emission=lerp(emission,float3(7.2f,5.5f,2.8f),smoothstep(.36f,.90f,hot));
            return float4(emission,alpha);
        }
        // Embers need only their analytic soft shape, not the two unused
        // fire-noise octaves formerly evaluated before this branch.
        const float alpha = input.color.a*(1-smoothstep(.05f,1,dot(uv,uv)));
        clip(alpha-.002f);
        return float4(5.5f,1.45f,.12f,alpha);
    }
    // Colour and alpha use the same texture read. Alpha-tested crowns cover
    // much of the screen, so sampling the card again after clip is expensive.
    float4 leafCardSample=0.0f.xxxx;
    if(leafSpray(input)) clip(leafSprayMask(input,leafCardSample));
    if(input.assetMaterial==0x534d4b45U) return shadePlume(input,true);
    if ((clipEnabled & 1U) != 0U &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
    if (input.roadProfile != 0U && roadTextureSliceCount >= 19U &&
        ((input.roadFlags >> 8U) & 0xffU) == 19U) {
        const float4 paint = sampleMaterialTextureBias(
            float3(input.roadCoordinates, 17.0f), .3f);
        clip(paint.a - .18f);
        const float3 whitePaint = paint.rgb * lerp(.19f, .82f, daylight);
        return float4(whitePaint, 1.0f);
    }
    if (japaneseRoadSign(input)) {
        const float4 art = japaneseRoadSignArt(input);
        clip(art.a - .20f);
        const bool back = (input.assetMaterial & 4U) != 0U;
        const float3 face = back ? float3(.38f, .40f, .39f) : art.rgb;
        return float4(face * lerp(.18f, .88f, daylight), 1.0f);
    }
    // A sign's pole and face remain geometry; crisp numerals come from the
    // authored glyph atlas, not seven-segment box meshes.
    if (input.roadProfile != 0U && roadTextureSliceCount >= 19U &&
        (input.roadFlags & (1U << 31U)) != 0U &&
        ((input.roadFlags >> 8U) & 0xffU) == 18U) {
        const uint digit = min(input.assetMaterial, 9U);
        const float2 glyphUv = float2((float(digit % 5U) + input.roadCoordinates.x) / 5.0f,
            (float(digit / 5U) + input.roadCoordinates.y) / 2.0f);
        const float4 ink = sampleMaterialTextureBias(
            float3(glyphUv, 18.0f), .2f);
        clip(ink.a - .18f);
        clip(1.0f - dot(ink.rgb, float3(.2126f,.7152f,.0722f)) - .18f);
        return float4(float3(.018f,.020f,.023f), 1.0f);
    }
    if (input.roadProfile != 0U && roadTextureSliceCount >= 19U &&
        (input.roadFlags & (1U << 2U)) != 0U &&
        ((input.roadFlags >> 8U) & 0xffU) == 20U) {
        const uint digit = min(input.assetMaterial, 9U);
        const float2 glyphUv = float2((float(digit % 5U) + input.roadCoordinates.x) / 5.0f,
            (float(digit / 5U) + input.roadCoordinates.y) / 2.0f);
        const float4 ink = sampleMaterialTextureBias(
            float3(glyphUv, 18.0f), .2f);
        clip(ink.a - .18f);
        clip(1.0f - dot(ink.rgb, float3(.2126f,.7152f,.0722f)) - .18f);
        return float4(float3(.76f,.78f,.77f) * lerp(.24f, 1.0f, daylight), 1.0f);
    }
    const float wetness = weatherWetness();
    float reflectionGuide = 0.0f;
    float3 lit = input.roadProfile != 0U ? roadMaterial(input) : input.color.rgb;
    if (input.roadProfile == 0U && input.traffic == 40U) lit = float3(0.25f, 0.27f, 0.29f);
    if (input.roadProfile == 0U && input.traffic == 41U) lit = float3(0.16f, 0.17f, 0.18f);
    const uint stationSurface = (input.roadFlags >> 16U) & 0xffU;
    // Train glazing is now emitted as explicit Tokyo commuter door, saloon and
    // cab panes. The former shader-cut rhythm belonged to one broad side band
    // and made real door/window proportions disappear at close range.
    if (input.roadProfile == 0U && input.traffic == 29U &&
        (input.roadFlags & 0x80000000U) == 0U && roadTextureSliceCount >= 8U &&
        (stationSurface >= 1U && stationSurface <= 4U)) {
        const float detailFade = 1.0f - smoothstep(80.0f, 280.0f, cameraWorldHeight);
        const bool tactileSurface = stationSurface == 3U || stationSurface == 4U;
        const float textureScale = tactileSurface ? 1.15f : (stationSurface == 2U ? 6.0f : 4.5f);
        // Use a face-aligned world projection: XZ alone collapses vertical
        // station walls to one texture row. Ground/tactile surfaces retain
        // their existing mapping, and wall detail remains stable as viewed.
        const float3 stationNormal = abs(surfaceNormal(input));
        const float2 stationPlane = stationNormal.y >= max(stationNormal.x, stationNormal.z) ?
            input.worldPosition.xz : (stationNormal.x >= stationNormal.z ?
                input.worldPosition.zy : input.worldPosition.xy);
        const float2 materialUv = stationPlane / textureScale;
        // Without mipmaps, suppress sampling once the projected footprint is
        // too large. This preserves world-space stability without shimmer.
        const float footprint = max(length(ddx(materialUv)), length(ddy(materialUv)));
        const float sampleFade = detailFade * (1.0f - smoothstep(0.18f, 0.55f, footprint));
        const float slice = stationSurface == 4U ? 7.0f :
            (stationSurface == 3U ? 6.0f : (stationSurface == 2U ? 4.0f : 3.0f));
        const float3 stationTexture = sampleMaterialTexture(
            float3(materialUv, slice)).rgb;
        const float3 materialValue = tactileSurface ?
            (0.82f + stationTexture * 0.38f) : (0.72f + stationTexture * 0.55f);
        if (tactileSurface) {
            // Construction-local 300 mm tiles with five 60 mm dot rows. The
            // first row stays 30 mm inside the strip, at any world heading.
            const float2 paving = input.roadCoordinates;
            const float2 cell = frac(paving / .06f) - .5f;
            const float aa = max(fwidth(paving.x), fwidth(paving.y));
            const float dot = 1.0f - smoothstep(.011f, .011f + max(.001f, aa), length(cell) * .06f);
            const float stripe = station_material_band(paving.y - .03f, .06f, .009f, fwidth(paving.y));
            const float raised = stationSurface == 3U ? dot : stripe;
            const float joint = max(station_material_band(paving.x, .30f, .0015f, fwidth(paving.x)),
                station_material_band(paving.y, .30f, .0015f, fwidth(paving.y)));
            const float fade = station_material_detail_fade(aa, .06f);
            lit *= 1.0f - joint * .16f - raised * .14f * fade;
            const float tactileLuminance=lit.r*.2126f+lit.g*.7152f+lit.b*.0722f;
            lit=lerp(tactileLuminance.xxx,lit,.90f);
        } else lit *= lerp(1.0f.xxx, materialValue, sampleFade * .68f);
    }
    // Station poster and vending fronts use an authored mipmapped albedo atlas.
    // UVs are attached to the panel instead of projected from world position.
    if(input.traffic == 29U && input.roadProfile == 0U &&
        stationSurface == 18U && roadTextureSliceCount > 23U) {
        const float3 albedo=sampleMaterialTexture(
            float3(input.roadCoordinates,23.0f)).rgb;
        lit *= albedo;
    }
    const bool parcelGroundSurface = is_parcel_ground_surface(input.traffic,
        input.roadProfile, input.assetMaterial);
    if (parcelGroundSurface) {
        const uint rawGroundTexture = input.assetMaterial & 0x7fU;
        const bool implicitGrassParcel = rawGroundTexture == 0U &&
            input.color.g > input.color.r * 1.08f && input.color.g > input.color.b * 1.08f;
        const uint encodedGroundTexture = implicitGrassParcel ? 41U : rawGroundTexture;
        // Two continuous, metre-scale fields keep large hardstands and vacant
        // lots from reading as a single flat debug colour.  The low amplitude
        // is intentional: it supplies weathering without drawing a square per
        // generator cell, and remains stable at the store-camera overview.
        const uint groundSeed = seedLo ^ seedHi ^ encodedGroundTexture * 0x9e3779b9U;
        const float broadGround = water_hash01(input.worldPosition.xz,
            groundSeed, 19.0f) * 0.62f + water_hash01(input.worldPosition.xz,
            groundSeed ^ 0x85ebca6bU, 47.0f) * 0.38f;
        // Macro weathering must survive the wide store camera; only the
        // photographic grain should disappear with distance. This gives a
        // large yard two or three broad values instead of one debug-like fill.
        const float groundWorldFootprint=max(length(ddx(input.worldPosition.xz)),
            length(ddy(input.worldPosition.xz)));
        const float broadGroundFade=1.0f-smoothstep(12.0f,58.0f,groundWorldFootprint);
        lit *= 1.0f + (broadGround - 0.5f) * 0.16f * broadGroundFade;
        const float3 materialFamilyColor = encodedGroundTexture == 1U ?
            float3(0.22f, 0.23f, 0.22f) : encodedGroundTexture == 3U ?
            float3(0.32f, 0.33f, 0.31f) : encodedGroundTexture == 40U ?
            float3(0.43f, 0.35f, 0.24f) : encodedGroundTexture == 41U ?
            float3(0.185f, 0.245f, 0.118f) : encodedGroundTexture == 42U ?
            float3(0.43f, 0.42f, 0.37f) : encodedGroundTexture == 43U ?
            float3(0.39f, 0.40f, 0.37f) : input.color.rgb;
        const float familyRead = smoothstep(180.0f, 760.0f,
            cameraWorldHeight) * 0.18f;
        lit = lerp(lit, materialFamilyColor * (0.94f + broadGround * 0.12f),
            familyRead);
        if (encodedGroundTexture == 41U) {
            // Pull raw lime vertex colors toward a deeper natural garden turf
            lit = lerp(lit, materialFamilyColor * (0.88f + broadGround * 0.24f),
                (implicitGrassParcel ? 0.72f : 0.52f) * broadGroundFade);
        }
        // Material-scale variation sits between photographic aggregate and
        // lot-wide weathering. It is bounded value variation, not dirt spots.
        const float materialMeso=water_hash01(input.worldPosition.xz,
            groundSeed^0x4d45534fU,5.5f)*.58f+
            water_hash01(input.worldPosition.xz,groundSeed^0x50415443U,13.0f)*.42f;
        const float mesoStrength=encodedGroundTexture==41U ? .16f :
            (encodedGroundTexture==3U ? .065f :
            (encodedGroundTexture==1U ? .045f : .075f));
        lit*=1.0f+(materialMeso-.5f)*mesoStrength*broadGroundFade;
        // Authored parcel meshes normally bind the manifest texture array. A
        // few preview/detail callers use the compact road array instead, whose
        // slots are not manifest ids (notably slot 2 is a white road line).
        const bool manifestGroundHeap=roadTextureSliceCount>=54U;
        const uint roadGroundSlice=encodedGroundTexture==1U ? 0U :
            (encodedGroundTexture==3U ? 3U :
            (encodedGroundTexture==40U ? 1U :
            (encodedGroundTexture==41U ? 8U :
            ((encodedGroundTexture==42U||encodedGroundTexture==43U) ? 12U : 0U))));
        const bool roadGroundKnown=encodedGroundTexture==1U||encodedGroundTexture==3U||
            (encodedGroundTexture>=40U&&encodedGroundTexture<=43U);
        const uint sampledGroundSlice=manifestGroundHeap ?
            (encodedGroundTexture==41U ? 53U :
                (encodedGroundTexture>0U ? encodedGroundTexture-1U : 0U)) :
            roadGroundSlice;
        const bool groundTextureAvailable=encodedGroundTexture!=0U&&
            (manifestGroundHeap||roadGroundKnown)&&sampledGroundSlice<roadTextureSliceCount;
        const bool generatedGround = encodedGroundTexture >= 60U && encodedGroundTexture <= 65U;
        if (generatedGround && manifestGroundHeap) {
            const float2 uv = input.worldPosition.xz / 3.8f;
            const float footprint = max(length(ddx(uv)), length(ddy(uv)));
            const float fade = 1.0f - smoothstep(.16f, .70f, footprint);
            const float3 albedo = sampleAuthoredTextureBindingBias(input.authoredTextureBinding, uv, .62f).rgb;
            const float3 average = encodedGroundTexture == 60U ? float3(.43f,.57f,.24f) :
                encodedGroundTexture == 61U ? float3(.50f,.55f,.32f) :
                encodedGroundTexture == 62U ? float3(.64f,.61f,.53f) :
                encodedGroundTexture == 63U ? float3(.64f,.57f,.47f) :
                encodedGroundTexture == 64U ? float3(.68f,.69f,.65f) : float3(.61f,.63f,.52f);
            lit = lerp(average, albedo, fade);
        } else if (groundTextureAvailable && !generatedGround) {
            const float groundScale = encodedGroundTexture == 41U ? 2.6f :
                (encodedGroundTexture == 1U ? 4.2f :
                (encodedGroundTexture == 3U ? 3.4f :
                (encodedGroundTexture >= 42U ? 2.7f : 3.8f)));
            const float2 groundUv = input.worldPosition.xz / groundScale;
            const float groundFootprint = max(length(ddx(groundUv)), length(ddy(groundUv)));
            const float groundSampleFade =
                1.0f - smoothstep(0.16f, 0.70f, groundFootprint);
            const float3 groundTexture = sampleMaterialTextureBias(
                float3(groundUv, float(sampledGroundSlice)), .62f).rgb;
            const float textureBlend = encodedGroundTexture == 41U ? .88f :
                (encodedGroundTexture <= 3U ? .64f : .58f);
            // Calibrate photographic RGB around the material-family value;
            // this retains real aggregate/blade variation without turning a
            // whole lot into the source photo's average exposure.
            const float3 texturedGround=materialFamilyColor*(.48f+groundTexture*1.24f);
            const float3 restrainedGround=lerp(materialFamilyColor,texturedGround,
                textureBlend);
            lit=lerp(lit,restrainedGround,groundSampleFade*.94f);
        }
        // Apply boundary weathering AFTER the photographic material; otherwise
        // the texture blend overwrites it. Widths are metres, not lot fractions.
        if (!generatedGround && (input.assetMaterial & 0x20000000U) != 0U) {
            const float edge=urbanPatchEdgeMetres(input.roadCoordinates,
                input.worldPosition.xz);
            const float variation=cinemaNoise(input.worldPosition.xz/.83f+11.0f);
            const float aa=max(groundWorldFootprint,.025f);
            const float dirt=1-smoothstep(.08f,.42f+aa,edge+variation*.16f);
            const float verge=1-smoothstep(.10f,1.05f+aa,edge+variation*.36f);
            const bool hardstand=encodedGroundTexture==1U||encodedGroundTexture==3U;
            const bool grass=encodedGroundTexture==41U;
            if (hardstand) {
                lit*=1-dirt*.24f*broadGroundFade;
                const float damp=cinemaNoise(input.worldPosition.xz/3.8f+29.0f);
                lit=lerp(lit,lit*float3(.70f,.80f,.59f),
                    verge*smoothstep(.51f,.76f,damp)*.36f*broadGroundFade);
            } else {
                const float3 rim=grass ? float3(.21f,.182f,.128f) :
                    lit*float3(.86f,.92f,.68f);
                lit=lerp(lit,rim,verge*(grass?.60f:.30f)*broadGroundFade);
            }
        }
        if (encodedGroundTexture==3U) {
            // Large cast concrete panels, separate from the small sidewalk
            // pavers. Derivative filtering prevents a moire grid in overview.
            const float2 panelUv=input.worldPosition.xz/2.4f;
            const float2 edge=min(frac(panelUv),1-frac(panelUv))*2.4f;
            const float aa=max(groundWorldFootprint,.003f);
            const float seam=1-smoothstep(.009f,.009f+aa,min(edge.x,edge.y));
            const float panel=cinemaNoise(floor(panelUv)*1.91f+23.0f);
            lit*=1-seam*.20f*(1-smoothstep(.06f,.65f,groundWorldFootprint));
            lit*=1+(panel-.5f)*.065f*(1-smoothstep(.35f,2.0f,groundWorldFootprint));
        }
        if(encodedGroundTexture==41U) {
            // Sparse urban grass includes dry stalks, lush clover patches, and exposed sandy soil/gravel,
            // rather than the uniform saturated turf of a broad front lawn.
            const float weeds=cinemaNoise(input.worldPosition.xz/2.1f+17.0f);
            const float clover=cinemaNoise(input.worldPosition.xz/4.4f-7.2f);
            const float soil=cinemaNoise(input.worldPosition.xz/6.3f-11.0f);
            const float luma=dot(lit,float3(.2126f,.7152f,.0722f));
            lit=lerp(lit,luma*float3(1.10f,1.01f,.74f),.32f);
            lit=lerp(lit,lit*float3(.76f,.95f,.72f),smoothstep(.45f,.78f,clover)*.32f*broadGroundFade);
            lit=lerp(lit,float3(.225f,.190f,.138f),smoothstep(.48f,.74f,soil)*.52f*broadGroundFade);
            lit*=.88f+(weeds-.5f)*.26f*broadGroundFade;
        }
    }
    const bool waterSurface = input.traffic == 20 || input.traffic == 22 || input.traffic == 23;
    float cachedSkyContribution=0.0f;
    if (waterSurface) {
        const float2 xz = input.worldPosition.xz;
        const float3 sun = normalize(sunDirection);
        const bool perspective=dot(cameraRow3.xyz,cameraRow3.xyz)>.5f;
        const float3 view=perspective ? normalize(cameraEyeRelative-input.cameraRelativePosition) :
            -normalize(cameraRow2.xyz);
        const float2 dimensions=water_scene_dimensions();
        const float2 uv=input.position.xy/dimensions;
        const float sceneDepth=load_opaque_depth(uv);
        float3 bedPosition;
        const bool validBed=water_bed_position(uv,sceneDepth,bedPosition) &&
            sceneDepth>=input.position.z;
        const float bedDepth=validBed ? max(0.0f,input.worldPosition.y-bedPosition.y) :
            max(0.0f,input.roadCoordinates.x);
        // Sea-level fallback surface (roadCoordinates.y=1): coarse landscape
        // beds are not trusted for shallows. Resident pages keep their true
        // shallows near the camera and converge on the same floor with
        // distance, so the page/fallback boundary cannot show as a square.
        const float viewDistance=length(cameraEyeRelative-input.cameraRelativePosition);
        const float shallowFloor=input.roadCoordinates.y>.5f ? 3.0f :
            3.0f*smoothstep(400.0f,1200.0f,viewDistance);
        const float depth=max(bedDepth,shallowFloor);
        const float openWater=input.traffic==20U?1.0f:0.0f;
        const uint waterQuality=min(uint(vegetationTuning.z), gpuWorkTuning.z < .45f ? 0U : 3U);
        const float3 waveNormal=cinemaWaterNormal(xz,waterAnimationTime,waterTuning.x,
            waterQuality,openWater);
        const float2 rippleSlope=cinemaRainRippleSlope(xz,waterAnimationTime,weatherWetness());
        const float3 n=normalize(waveNormal+float3(-rippleSlope.x,0.0f,-rippleSlope.y));
        const float2 refractedUv=clamp(uv+n.xz*min(validBed?bedDepth:depth,3.0f)*.002f,
            .5f/dimensions,1-.5f/dimensions);
        float3 refractedPosition;
        const float refractedDepth=load_opaque_depth(refractedUv);
        // Reject shoreline/bridge foreground samples rather than dragging dry
        // objects under water. The undistorted bed stays valid at the edge.
        const bool validRefraction=validBed && refractedDepth>=input.position.z &&
            water_bed_position(refractedUv,refractedDepth,refractedPosition) &&
            refractedPosition.y<=input.worldPosition.y;
        const float3 bed=load_opaque_scene(validRefraction?refractedUv:uv).rgb;
        const float3 cachedReflection=reflect(-view,float3(0,1,0));
        const float cacheWeight=cinemaWaterSkyCacheProjection(
            cachedReflection,cameraRow0,cameraRow1,cameraRow3,
            disasterExplosion.w).z*cinemaWaterSkyCacheHorizonFade(cachedReflection);
        const float4 waterResult=cinemaWaterAndCache(xz,view,sun,sunColor,daylight,
            nightFactor,waterAnimationTime,depth,waterTuning.x,
            weatherWetness(),vegetationTuning.w,waterQuality,
            input.traffic==20U?1U:input.traffic==23U?3U:2U,
            input.worldPosition,bed,validBed?1.0f:0.0f,
            cinemaEnabled() ? .5f : seasonalGround.z,
            n,cacheWeight,validBed?bedDepth:-1.0f);
#if METROPLEX_WATER_DIAGNOSTIC != 0 && METROPLEX_WATER_DIAGNOSTIC != 7
        return float4(waterResult.rgb,1.0f);
#endif
        lit=waterResult.rgb;
        const float waveCrest = disasterWaveCrest(xz);
        cachedSkyContribution=waterResult.a*(1.0f-waveCrest*.20f)*
            (1.0f-saturate(waveCrest*.72f));
        lit = lerp(lit * (1.0f - waveCrest * 0.20f),
            float3(0.64f, 0.79f, 0.84f), saturate(waveCrest * 0.72f));
    }
    // Asset Builder preview meshes and asset-backed station decorators share
    // the reserved high-bit material contract. Decorators carry traffic=29
    // for authored station color, but their reflectivity/roughness/emission
    // must remain authoritative instead of being overwritten by rail shading.
    const bool authoredAssetMaterial = !waterSurface && input.roadProfile == 0U &&
        (input.traffic == 254U || input.traffic == 29U) &&
        ((input.roadFlags & 0x80000000U) != 0U || parcelGroundSurface);
    bool diagnosticWindowGraphic=false;
    bool diagnosticAnalyticPane=false;
    float diagnosticPaneMask=0.0f;
    float3 diagnosticGlazingRadiance=0.0f.xxx;
    if (authoredAssetMaterial) {
        float3 normal = surfaceNormal(input);
        const float reflectivity = float(input.roadFlags & 0xffU) / 255.0f;
        float roughness = float((input.roadFlags >> 8U) & 0xffU) / 255.0f;
        if (parcelGroundSurface) {
            const uint groundFamily=input.assetMaterial&0x7fU;
            roughness=groundFamily==1U ? .86f : groundFamily==3U ? .88f :
                groundFamily==41U ? .94f : groundFamily==40U ? .91f :
                (groundFamily==42U||groundFamily==43U) ? .84f : max(roughness,.82f);
        }
        const bool referenceHouse=input.vegetationData.x==0x484f5553U;
        const bool dailyShop=authoredRetail(input) && (input.assetMaterial&4U)!=0U;
        const bool operationalCafe=!dailyShop && authoredRetail(input) && ((input.vegetationData.y>>3U)&3U)==2U;
        const bool referenceCafe=input.vegetationData.x==0x43414645U || operationalCafe;
        const bool referenceWorkshop=input.vegetationData.x==0x53484f50U;
        const bool referenceIndustrial=input.vegetationData.x==0x494e4455U;
        const bool referenceRetail=authoredRetail(input);
        const float floorSky=referenceRetail && input.materialTint.a>=1.99f ?
            saturate(input.materialTint.a-2.0f) : 1.0f;
        // Integer bits 1/2 remain reflection/transmission flags. The fractional
        // quarter stores 0..1 sky strength, below their rounding boundary.
        const float skyAmount=saturate(frac(materialResponse.w)*4.0f)*daylight;
        // Retain bounded unresolved local bounce; attenuate daylight sky fill,
        // never the direct sun, emission, authored colour or nighttime lights.
        const float floorSkyScale=lerp(1.0f,.25f+.75f*floorSky,skyAmount);
        const uint retailState=referenceRetail?authoredRetailState(input):0U;
        const float retailLighting=referenceRetail?retail_light_factor(input.vegetationData.y&7U,retailState):0.0f;
        const bool clearAssetGlass=is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial);
#if METROPLEX_WIND_HDR_V1
        const float legacyEmission = float((input.roadFlags >> 16U) & 0xffU) / 255.0f;
        const float emission = isfinite(input.emissionHdrV1) && input.emissionHdrV1 > 1.0f && input.emissionHdrV1 <= 1000.0f ? input.emissionHdrV1 : legacyEmission;
#else
        const float emission = float((input.roadFlags >> 16U) & 0xffU) / 255.0f;
#endif
        // Named photographic room/produce atlases extend the seven-bit texture field.
        // Bit 7 is otherwise a window seed; bit 30 distinguishes clear glazing.
        const bool extendedRoomTexture=(input.assetMaterial&(1U<<23U))!=0U &&
            (input.assetMaterial&(1U<<7U))!=0U && (input.assetMaterial&(1U<<30U))==0U;
        const uint explicitId=input.authoredTextureId & 0x000fffffU;
        const bool explicitTexture=explicitId!=0U && !is_building_surface_texture(explicitId);
        const uint encodedTexture = explicitTexture ? (input.authoredTextureId & 0x000fffffU) :
            ((input.roadFlags >> 24U) & 0x7fU) | (extendedRoomTexture?128U:0U);
        // Reserved contract pages, 1442..1450 and banner 1452. 1451 is the room atlas and has
        // separate window ownership. Sign gain lives in assetMaterial[8..15].
        const bool nightSign=explicitTexture && ((encodedTexture>=1442U && encodedTexture<=1450U) || encodedTexture==1452U);
        const uint buildingClass=(input.authoredTextureId>>22U)&15U;
        const bool steadySignLight=buildingClass==12U && encodedTexture==0U &&
            is_authored_sign_light(input.assetMaterial);
        const bool masonrySurface=explicitTexture && !parcelGroundSurface &&
            (encodedTexture==1300U || encodedTexture==1320U || encodedTexture==1321U);
        const bool hedgeFoliage=explicitTexture && !parcelGroundSurface &&
            (encodedTexture==1334U || encodedTexture==1335U || encodedTexture==1336U);
        if(hedgeFoliage) normal=normalize(float3(0.0f,.7f,0.0f)+normal*.3f);
#if !METROPLEX_AUTHORED_LIGHT
        float masonryDetailHeight=0.0f;
        float cbJointMask=0.0f;
        const float3 masonryFaceNormal=normal;
#endif
        const bool storefrontGlazing=encodedTexture==0U&&
            (input.assetMaterial&(1U<<23U))!=0U;
        const uint storefrontFamily=(input.assetMaterial>>24U)&3U;
        // Grocery rev2 owns exactly two appended slices. Family3 produce is
        // opaque local imagery and MUST NOT enter the room day/night branch.
        const bool groceryProduce=!explicitTexture && encodedTexture==144U &&
            (input.assetMaterial&(1U<<23U))!=0U && storefrontFamily==3U && roadTextureSliceCount>=144U;
        const bool groceryInterior=!explicitTexture && encodedTexture==145U &&
            (input.assetMaterial&(1U<<23U))!=0U && storefrontFamily<=1U && roadTextureSliceCount>=145U;
        const bool photographicInterior=(!explicitTexture && encodedTexture>=127U && encodedTexture<=143U &&
            (input.assetMaterial&(1U<<23U))!=0U && storefrontFamily<=2U && roadTextureSliceCount>=encodedTexture) || groceryInterior;
        const bool photographicPane=photographicInterior && storefrontFamily<2U && !groceryInterior;
        const bool architecturalLighting=encodedTexture==0U && !parcelGroundSurface &&
            (input.assetMaterial&(1U<<31U))!=0U &&
            (input.assetMaterial&(1U<<22U))!=0U;
        const bool publicGlazing=architecturalLighting && (input.assetMaterial&(1U<<26U))!=0U;
        float3 assetAlbedo = parcelGroundSurface ? lit : input.color.rgb;
        float3 authoredEmissionColor = assetAlbedo;
        float authoredEmissionMask = 1.0f;
        bool assetWindowGraphic = false;
        float glazingPaneMask = 0.0f;
        float windowSourceLuma = 0.0f;
        float3 photographicRoom=0.0f.xxx;
        // The catalogue also contains untextured blue-grey window panes.
        // Only smooth, reflective, emissive pane materials qualify; concrete,
        // metal equipment and ground patches must not inherit glass radiance.
        const bool roomAtlas=explicitTexture&&encodedTexture==1451U&&buildingClass==7U;
        if(encodedTexture==0U && !parcelGroundSurface && !clearAssetGlass &&
            emission<.001f && input.color.a>=.999f &&
            ((buildingClass>=1U && buildingClass<=5U) || buildingClass==9U || buildingClass==11U)) {
            if(buildingClass==9U || buildingClass==11U)
                assetAlbedo=lerp(float3(.17f,.18f,.19f),assetAlbedo,.46f);
            assetAlbedo*=buildingPaintMultiplier(buildingClass,input.authoredTextureId>>26U);
        }
        const bool semanticPane=buildingGlassEnabled() && (buildingClass==7U || buildingClass==8U);
        const bool analyticPane = (encodedTexture == 0U || roomAtlas) && !parcelGroundSurface &&
            !clearAssetGlass && (semanticPane ||
                (roughness < 0.34f && reflectivity >= 0.23f && (emission > 0.05f || publicGlazing)));
        diagnosticAnalyticPane=analyticPane;
        // Window tint is not opaque blue paint. Keep its authored night
        // emission above, but let reflected sky dominate daytime glass.
        if (analyticPane) {
            // Retain a restrained part of the authored pane tint in the
            // absorptive base. The earlier near-neutral base made varied
            // facades equally black; the environment below still supplies
            // the dominant daylight reflection and view response.
            assetAlbedo=lerp(float3(.042f,.052f,.061f),assetAlbedo*.38f,.55f);
            glazingPaneMask=1.0f;
            if(!storefrontGlazing&&!publicGlazing) {
                // Catalogue windows without a photographic atlas still show
                // an occupied room. Reuse the stable opening identity and
                // derivative-filtered curtain layout, rather than painting a
                // uniform grey rectangle over the entire facade.
                const uint room=windowRoomHash(input,normal);
                const float roomVariation=float((room>>9U)&255U)/255.0f;
                const float curtain=1-windowCurtainTransmission(input.roadCoordinates,room);
                const float foldFade=1-smoothstep(.035f,.12f,
                    max(length(ddx(input.roadCoordinates)),length(ddy(input.roadCoordinates))));
                const float fold=.88f+.12f*sin(input.roadCoordinates.x*50.265f)*foldFade;
                const float3 fabric=lerp(float3(.13f,.145f,.14f),
                    float3(.235f,.215f,.17f),roomVariation)*fold;
                assetAlbedo=lerp(assetAlbedo*(.78f+roomVariation*.38f),fabric,curtain*.80f);
            }
        }
        // Parcel ground was already sampled above from its assetMaterial id.
        // Never multiply a second roadFlags texture over that result.
        if (!roomAtlas && !photographicInterior && !parcelGroundSurface && input.traffic == 254U && encodedTexture != 0U &&
            !groceryProduce && (explicitTexture || encodedTexture <= roadTextureSliceCount || encodedTexture == 121U)) {
            // Source materials are often photographic.  A positive LOD bias
            // keeps their micro-detail from turning into crawling pixel noise
            // on deliberately simple low-poly utility geometry.
            const bool windowGraphic = !explicitTexture && encodedTexture >= 15U && encodedTexture <= 22U;
            // 74-77 are storefront interiors, not signs. Commercial signs
            // continue at 78 after that deliberately separate range.
            const bool signGraphic = nightSign || (!explicitTexture && ((encodedTexture >= 46U && encodedTexture <= 53U) ||
                (encodedTexture >= 58U && encodedTexture <= 73U) ||
                (encodedTexture >= 78U && encodedTexture <= 87U) ||
                (encodedTexture >= 96U && encodedTexture <= 115U) || encodedTexture == 120U || (encodedTexture>=146U && encodedTexture!=150U)));
            const bool propImpostor = !explicitTexture && encodedTexture == 121U;
            const bool citySurfaceTexture = encodedTexture >= 31U && encodedTexture <= 39U;
            // Reusable architectural surfaces need visible joints/grain close
            // to the camera. Derivative-based fading preserves distant stability.
            const bool architecturalTexture = explicitTexture || encodedTexture == 3U || encodedTexture == 6U ||
                (encodedTexture >= 23U && encodedTexture <= 28U) ||
                (encodedTexture >= 40U && encodedTexture <= 45U) ||
                (encodedTexture >= 88U && encodedTexture <= 91U) || encodedTexture == 94U ||
                encodedTexture == 116U || encodedTexture == 117U ||
                encodedTexture == 125U || encodedTexture == 126U || encodedTexture==150U;
            assetWindowGraphic = windowGraphic;
            diagnosticWindowGraphic=windowGraphic;
            // Window pairs are stored dark/light.  The dark image remains the
            // physical base color in daylight; the matching light image is a
            // separate, luminance-derived emissive source after dusk.
            const uint darkWindowTexture = windowGraphic ?
                (((encodedTexture & 1U) != 0U) ? encodedTexture : encodedTexture - 1U) : encodedTexture;
            const uint lightWindowTexture = windowGraphic ?
                (((encodedTexture & 1U) != 0U) ? encodedTexture + 1U : encodedTexture) : encodedTexture;
            const float textureFootprint = max(length(ddx(input.roadCoordinates)),
                length(ddy(input.roadCoordinates)));
            const float windowStabilization = smoothstep(0.018f, 0.12f, textureFootprint);
            const float aerialWindowStabilization=max(windowStabilization,
                smoothstep(260.0f,1200.0f,cameraWorldHeight));
            const float lodBias = (signGraphic || propImpostor) ? 0.0f : (input.assetMaterial & 1U) != 0U ? 0.90f :
                (windowGraphic ? lerp(0.60f, 3.20f, aerialWindowStabilization) :
                (architecturalTexture ? lerp(0.25f, 2.50f, windowStabilization) :
                (citySurfaceTexture ? lerp(0.40f, 3.15f, windowStabilization) :
                lerp(0.50f, 3.25f, windowStabilization))));
            float4 detailedTexture, broadTexture;
#if METROPLEX_AUTHORED_LIGHT
            // Collapse only colour-only architectural/prop reads. Masks keep
            // their original detailed alpha/mip; windows, signs and calibrated
            // steel keep both original RGB mips to preserve their appearance.
            const bool singleColourSample=(input.assetMaterial&1U)==0U &&
                !windowGraphic && !signGraphic && !propImpostor && encodedTexture!=30U;
#endif
            if (nightSign) {
                // Full-resolution tight cells have no gutters. Clamp the UV
                // to the selected cell at the actual mip footprint, and stop
                // before a mip can mix neighbouring artwork. No atlas resize.
                const float2 cellSize=encodedTexture==1445U || encodedTexture==1446U || encodedTexture==1452U ?
                    float2(256,1024) : encodedTexture>=1447U && encodedTexture<=1449U ?
                    float2(1024,576) : float2(1024,256);
                const float2 uv=input.roadCoordinates;
                const float2 cellLo=floor(uv*2048.0f/cellSize)*cellSize/2048.0f;
                const float footprint=max(length(ddx(uv)),length(ddy(uv)))*2048.0f;
                // Billboard rows start at non-power-of-two texel boundaries;
                // the inset is a whole mip texel to cover trilinear support.
                const float level=clamp(log2(max(1.0f,footprint)),0.0f,6.0f);
                const float2 inset=exp2(ceil(level))/2048.0f;
                const float2 safeUv=clamp(uv,cellLo+inset,cellLo+cellSize/2048.0f-inset);
                detailedTexture=sampleAuthoredTextureBindingLevel(input.authoredTextureBinding,safeUv,level);
                broadTexture=detailedTexture;
            } else if (explicitTexture) {
                detailedTexture=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
                    input.roadCoordinates,lodBias);
#if METROPLEX_AUTHORED_LIGHT
                [branch] if(singleColourSample) broadTexture=detailedTexture;
                else
#endif
                broadTexture=sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
                    input.roadCoordinates,lodBias+1.85f);
            } else if (propImpostor) {
                detailedTexture = propImpostorAtlas.SampleBias(roadTextureSampler,
                    float3(input.roadCoordinates, 0.0f), 0.0f);
                broadTexture = detailedTexture;
            } else {
                detailedTexture = sampleMaterialTextureBias(
                    float3(input.roadCoordinates, float(darkWindowTexture - 1U)), lodBias);
#if METROPLEX_AUTHORED_LIGHT
                [branch] if(singleColourSample) broadTexture=detailedTexture;
                else
#endif
                broadTexture = sampleMaterialTextureBias(
                    float3(input.roadCoordinates, float(darkWindowTexture - 1U)),
                    lodBias + (windowGraphic ? 2.35f : 1.85f));
            }
            const bool maskedGraphic = (input.assetMaterial & 1U) != 0U;
            // Photographic grain crawls once minified, so every family fades
            // to its broad mip with the texel footprint. Near the camera the
            // real material detail is kept instead of a flat averaged colour.
            const float detailAmount = (signGraphic || propImpostor) ? 1.0f : windowGraphic ?
                lerp(0.90f, 0.08f, aerialWindowStabilization) :
                (maskedGraphic ? 0.38f :
                (architecturalTexture ? lerp(0.90f, 0.10f, windowStabilization) :
                (citySurfaceTexture ? lerp(0.85f, 0.12f, windowStabilization) :
                lerp(0.75f, 0.0f, windowStabilization))));
            const float4 assetTexture = float4(
                lerp(broadTexture.rgb, detailedTexture.rgb, detailAmount), detailedTexture.a);
#if !METROPLEX_AUTHORED_LIGHT
            // Reuse both existing mip reads; limit dark joints and stains as height.
            if(masonrySurface)
                masonryDetailHeight=clamp(dot(detailedTexture.rgb-broadTexture.rgb,
                    float3(.2126f,.7152f,.0722f)),-.035f,.035f)*detailAmount;
            if(masonrySurface && encodedTexture==1300U) {
                // Samples are linear RGB; the mortar is darker than the block face.
                const float cbLuma=dot(detailedTexture.rgb,float3(.2126f,.7152f,.0722f));
                cbJointMask=1.0f-smoothstep(.14f,.20f,cbLuma);
            }
#endif
            if (windowGraphic)
                windowSourceLuma=dot(assetTexture.rgb,float3(.2126f,.7152f,.0722f));
            if (windowGraphic && emission > 0.0f && nightFactor > 0.001f &&
                lightWindowTexture <= roadTextureSliceCount) {
                const uint roomHash=windowRoomHash(input,normal);
                const uint use=(input.assetMaterial>>16U)&3U;
                const float2 paneUv=frac(input.roadCoordinates);
                const float paneEdge=min(min(paneUv.x,1.0f-paneUv.x),min(paneUv.y,1.0f-paneUv.y));
                const float opening=smoothstep(.035f,.070f,paneEdge)*
                    smoothstep(.022f,.052f,abs(paneUv.x-.5f));
                const float detail=nightRoomDetail(input.roadCoordinates,input.worldPosition);
                // Integrate the frame/opening mask too when the whole pane is
                // smaller than a pixel, avoiding a second source of shimmer.
                authoredEmissionMask=lerp(.70f,opening,detail)*
                    nightRoomRadiance(input.roadCoordinates,input.worldPosition,roomHash,use);
                authoredEmissionColor=0.7f.xxx;
            }
            if ((input.assetMaterial & 1U) != 0U) {
                const float alphaCutoff = float((input.assetMaterial >> 8U) & 0xffU) / 255.0f;
                clip(assetTexture.a - alphaCutoff);
            }
            if (encodedTexture == 39U) {
                // The stained-concrete photograph has near-black patches.
                // Full multiplication by it turns an already tinted wall into
                // black mould. Keep its grain while setting a physical value
                // floor; the Inspector's dirt control can restore stronger
                // staining when desired.
                const float stainWeight=saturate(decalTuning.y*.55f);
                assetAlbedo*=lerp(.52f.xxx,assetTexture.rgb,stainWeight);
            } else {
                assetAlbedo *= assetTexture.rgb;
            }
            if (!windowGraphic && (architecturalTexture || citySurfaceTexture) &&
                cinemaEnabled()) {
                const float weatherBroad=cinemaNoise(input.worldPosition.xz/29.0f+
                    input.worldPosition.y*.029f);
                const float weatherMedium=cinemaNoise(input.worldPosition.xz/9.5f+
                    input.worldPosition.y*.081f+23.0f);
                assetAlbedo*=.958f+weatherBroad*.052f+(weatherMedium-.5f)*.032f;
            }
            if (encodedTexture == 30U) {
                // Legacy iron_plate is a dark photograph, not a measured base
                // colour. Calibrate this named steel family to a neutral 28%
                // reflectance while preserving the texture's relative detail.
                // Do not lift windows, asphalt, masks or arbitrary dark paint.
                const float reference=dot(broadTexture.rgb,float3(.2126f,.7152f,.0722f));
                assetAlbedo=saturate(assetAlbedo*(.28f/max(reference,.005f)));
            }
            if (!parcelGroundSurface && !clearAssetGlass &&
                !windowGraphic && !signGraphic && !propImpostor &&
                emission < 0.001f && input.color.a >= 0.999f &&
                (buildingClass == 9U || buildingClass == 11U)) {
                const float roofLuma = dot(assetAlbedo, float3(0.2126f, 0.7152f, 0.0722f));
                const float targetLuma = max(roofLuma, 0.16f);
                assetAlbedo *= targetLuma / max(roofLuma, 0.005f);
                assetAlbedo = lerp(float3(0.18f, 0.19f, 0.20f), assetAlbedo, 0.55f);
                assetAlbedo *= buildingPaintMultiplier(buildingClass, input.authoredTextureId >> 26U);
            }
        }
        if(groceryProduce) {
            // Six opaque patches, UV cropped by the authoring adapter. Keep
            // the complete photographed produce colour, not the legacy mean.
            // Array uploads are512px; a 3% cell inset safely contains mip<=2.
            const float2 grid=float2(3.0f,2.0f);
            const float2 tile=floor(clamp(input.roadCoordinates,0.0f,.99999f)*grid);
            const float2 localUv=clamp(input.roadCoordinates*grid-tile,.03f,.97f);
            const float2 uv=(tile+localUv)/grid;
            const float footprint=max(length(ddx(uv)),length(ddy(uv)));
            const float lod=clamp(log2(max(footprint*512.0f,1.0f)),0.0f,2.0f);
            assetAlbedo=sampleMaterialTextureLevel(
                float3(uv,float(encodedTexture-1U)),lod).rgb*input.color.rgb;
        }
        if(photographicInterior) {
            // One square room per aperture. Preserve its physical aspect and
            // keep all filtered taps inside one day/night atlas quadrant.
            const float aspect=groceryInterior?1.0f:storefrontUvPhysicalAspect(input);
            float2 roomUv=saturate(input.roadCoordinates);
            if(aspect>1)roomUv.y=(roomUv.y-.5f)/aspect+.5f;
            else roomUv.x=(roomUv.x-.5f)*aspect+.5f;
            const float3 tangent=normalize(float3(normal.z,0,-normal.x)+1.e-6f);
            const float3 roomEye=normalize(cameraEyeRelative-input.cameraRelativePosition);
            const float faceView=max(.4f,abs(dot(roomEye,normal)));
            float2 parallax=clamp(float2(dot(roomEye,tangent),-roomEye.y)/faceView,-1.5f,1.5f)*.025f;
            if(encodedTexture>=128U) {
                // Follow the aperture's actual UV orientation on every facade.
                // Looking down shifts towards the pictured floor, including
                // rotated side/rear windows and the physical rear-wall plate.
                const float2 uvDx=ddx(input.roadCoordinates),uvDy=ddy(input.roadCoordinates);
                const float3 worldDx=ddx(input.cameraRelativePosition),worldDy=ddy(input.cameraRelativePosition);
                const float determinant=uvDx.x*uvDy.y-uvDx.y*uvDy.x;
                if(abs(determinant)>1.e-12f) {
                    const float3 uAxis=normalize((worldDx*uvDy.y-worldDy*uvDx.y)/determinant);
                    const float3 vAxis=normalize((worldDy*uvDx.x-worldDx*uvDy.x)/determinant);
                    parallax=-clamp(float2(dot(roomEye,uAxis)/max(aspect,.25f),dot(roomEye,vAxis))/faceView,
                        -1.5f,1.5f)*.035f;
                }
            }
            // Grocery uses one real interior backing wall behind actual
            // shelves: keep its coherent crop stable, not fake pane parallax.
            if(groceryInterior)parallax=0.0f.xx;
            roomUv+=parallax;
            const float footprint=max(length(ddx(roomUv)),length(ddy(roomUv)));
            const float roomLod=clamp(log2(max(footprint*256.0f,1.0f))+.35f,0,groceryInterior?2.0f:6.0f);
            const float inset=max(groceryInterior?.03f:.008f,exp2(roomLod)/256.0f);
            roomUv=clamp(roomUv,inset,1-inset);
            const float column=storefrontFamily==0U?0.0f:.5f;
            const float3 dayRoom=sampleMaterialTextureLevel(
                float3(roomUv*.5f+float2(column,0),float(encodedTexture-1U)),roomLod).rgb;
            const float3 nightRoom=sampleMaterialTextureLevel(
                float3(roomUv*.5f+float2(column,.5f),float(encodedTexture-1U)),roomLod).rgb;
            const float roomNight=smoothstep(.08f,.70f,nightFactor);
            photographicRoom=lerp(dayRoom,nightRoom,roomNight);
            if(encodedTexture>=128U) {
                const float border=min(min(roomUv.x,1-roomUv.x),min(roomUv.y,1-roomUv.y));
                photographicRoom*=lerp(.82f,1.0f,smoothstep(.008f,.055f,border));
            }
            assetAlbedo=photographicRoom;
            authoredEmissionColor=nightRoom;
            const float luma=dot(nightRoom,float3(.2126f,.7152f,.0722f));
            authoredEmissionMask=.62f+.38f*smoothstep(.02f,.45f,luma);
            assetWindowGraphic=photographicPane;
            glazingPaneMask=photographicPane?1.0f:0.0f;
        }
        if (cinemaEnabled() && (encodedTexture == 41U ||
                (parcelGroundSurface && (input.assetMaterial & 0x7fU) == 41U))) {
            // Parcel ground above already carries the real ID 54 meadow RGB
            // and mip average. Add only broad ecological variation here;
            // replacing it with cinemaMeadow flattened every lawn into the
            // same mint rectangle and discarded the generated material.
            const float meadowMacro=cinemaNoise(input.worldPosition.xz/21.0f+17.0f);
            const float dryPatch=cinemaNoise(input.worldPosition.xz/67.0f+43.0f);
            assetAlbedo*=.91f+meadowMacro*.14f;
            assetAlbedo=lerp(assetAlbedo,assetAlbedo*float3(1.08f,.93f,.76f),
                smoothstep(.64f,.84f,dryPatch)*.22f);
        }
        const bool organicBark=encodedTexture==0U&&!parcelGroundSurface&&!referenceCafe&&
            roughness>.72f&&reflectivity<.10f&&assetAlbedo.r>assetAlbedo.g*1.08f&&
            assetAlbedo.g>assetAlbedo.b*1.12f;
        float barkHeight=0.5f;
        if(organicBark) {
            // Vertical fissures and broad value changes are stable in world
            // space. They add bark response without pretending vertex colour
            // is a photographic texture or altering the tree silhouette.
            const float broad=cinemaNoise(input.worldPosition.xz*2.1f+
                input.worldPosition.y*.17f);
            const float furrow=cinemaNoise(float2(input.worldPosition.y*1.35f,
                input.worldPosition.x*3.7f+input.worldPosition.z*3.1f));
            barkHeight=saturate(broad*.42f+furrow*.58f);
            assetAlbedo*=.78f+barkHeight*.38f;
            assetAlbedo=lerp(assetAlbedo,assetAlbedo*float3(.82f,.88f,.94f),
                smoothstep(.18f,.43f,furrow)*.24f);
            // Manifest texture id 57 is zero-based array slice 56.
            if(vegetationTexturesAvailable()) {
                const float2 barkUv=float2(
                    (input.worldPosition.x+input.worldPosition.z)*1.25f,
                    input.worldPosition.y*1.25f);
                const float footprint=max(length(ddx(barkUv)),length(ddy(barkUv)));
                const float barkFade=1.0f-smoothstep(.16f,.62f,footprint);
                const float3 barkTexture=sampleMaterialTextureBias(
                    float3(barkUv,vegetationBarkSlice()),.65f).rgb;
                const float barkLuma=dot(barkTexture,float3(.2126f,.7152f,.0722f));
                assetAlbedo*=lerp(1.0f.xxx,.50f+barkTexture*1.42f,barkFade*.88f);
                barkHeight=lerp(barkHeight,barkLuma,barkFade);
            }
        }
        if (assetWindowGraphic && !photographicInterior) {
            // Treat the photograph as a pane/frame mask, not a miniature room
            // pasted onto every opening. Bright mullions retain their authored
            // albedo; dark pane pixels receive a neutral absorptive glass base.
            // Dark source atlases decode to roughly .003-.007 linear mean.
            // Calibrate in that domain so mullions can remain opaque while
            // panes receive the shared analytic environment.
            glazingPaneMask=1.0f-smoothstep(.003f,.022f,windowSourceLuma);
            diagnosticPaneMask=glazingPaneMask;
            const float3 neutralPane=lerp(float3(.026f,.034f,.040f),
                float3(.052f,.060f,.064f),saturate(windowSourceLuma*4.0f));
            const uint paneRoom=windowRoomHash(input,normal);
            const float paneVariation=float((paneRoom>>9U)&255U)/255.0f;
            // A few drawn curtains and warmer interiors break the repeated
            // blue-grey plate without increasing the number of lit rooms.
            const float curtain=smoothstep(.57f,.81f,paneVariation);
            const float3 paneTint=lerp(neutralPane,
                float3(.061f,.052f,.043f),curtain*.65f);
            assetAlbedo=lerp(assetAlbedo,paneTint,glazingPaneMask*.90f);
            // Environment reflection is added below as radiance, independent
            // of shadowed diffuse light, so panes cannot collapse to black.
        }
        if(storefrontGlazing) {
            const float storefrontFootprint=max(length(ddx(input.roadCoordinates)),
                length(ddy(input.roadCoordinates)));
            const float panePhysicalAspect=storefrontUvPhysicalAspect(input);
            float4 interior=storefrontInterior(input.roadCoordinates,
                storefrontFamily,storefrontFootprint,panePhysicalAspect);
            if(roadTextureSliceCount>=77U) {
                const float2 interiorUv=storefrontInteriorCoverUv(
                    input.roadCoordinates,panePhysicalAspect);
                // The building array is an sRGB SRV: SampleGrad returns linear
                // RGB. Do not decode gamma again. Explicit gradients preserve
                // stable mips after the aspect-preserving cover transform.
                const float3 rasterInterior=sampleMaterialTextureGrad(float3(interiorUv,73.0f+storefrontFamily),
                    ddx(interiorUv),ddy(interiorUv)).rgb;
                const float roomLuma=dot(rasterInterior,float3(.2126f,.7152f,.0722f));
                interior=float4(rasterInterior,
                    .70f+smoothstep(.035f,.42f,roomLuma)*.18f);
            }
            // This is transmitted room colour beneath the existing analytic
            // reflection, not emissive paint on the glass.
            assetAlbedo=lerp(assetAlbedo,interior.rgb,interior.a*.82f);
            authoredEmissionColor=lerp(interior.rgb,float3(.46f,.34f,.21f),.16f);
            authoredEmissionMask=.07f+interior.a*.16f;
        }
        if(publicGlazing && abs(normal.y)<.5f) {
            // Metre-authored public halls: continuous warm interior and ceiling
            // strips. UVs remain tied to the facade rather than random room cells.
            const float floorPhase=frac(input.roadCoordinates.y/4.7f);
            const float ceiling=1.0f-smoothstep(.025f,.075f,abs(floorPhase-.12f));
            const float pier=1.0f-smoothstep(.025f,.075f,abs(frac(input.roadCoordinates.x/4.0f)-.5f));
            const float3 interior=lerp(float3(.12f,.10f,.075f),float3(.44f,.34f,.21f),ceiling);
            assetAlbedo=lerp(assetAlbedo,interior,.55f)*(1.0f-pier*.24f);
            authoredEmissionColor=float3(.92f,.71f,.44f);
            authoredEmissionMask=(.08f+ceiling*.34f)*(1.0f-pier*.32f);
        }
        // Material relief is part of the surface response in every quality
        // presentation, not a Cinematic-only filter. It comes from the stable
        // mip-filtered material value and is deliberately too shallow to bend
        // silhouettes or turn mortar joints into black grooves.
        const bool architecturalRelief=!parcelGroundSurface&&encodedTexture!=0U&&
            (encodedTexture==3U||encodedTexture==6U||
            (encodedTexture>=9U&&encodedTexture<=14U)||
            (encodedTexture>=23U&&encodedTexture<=28U)||
            (encodedTexture>=31U&&encodedTexture<=45U)||
            (encodedTexture>=88U&&encodedTexture<=91U)||masonrySurface);
#if !METROPLEX_AUTHORED_LIGHT
        if(architecturalRelief && !masonrySurface && materialTuning.w<=1.0f &&
            decalTuning.y>0.0f && !assetWindowGraphic && !analyticPane) {
            const float decalDist = min(
                length(input.worldPosition.xz - cameraOriginXZ),
                length(input.cameraRelativePosition.xz - cameraEyeRelative.xz));
            const float fade=(1.0f-smoothstep(75.0f*decalTuning.x,
                260.0f*decalTuning.x, decalDist))*decalTuning.y;
            if(fade>.001f) {
                const float rain=cinemaNoise(input.worldPosition.xz*2.1f+
                    input.worldPosition.y*.035f+11.0f);
                const float stain=pow(saturate(rain-.46f),2.0f);
                assetAlbedo*=1.0f-fade*(.045f+stain*.37f);
            }
        }
        // Building weathering: moss and soot on roofs, vertical rain streaks on walls. World-space
        // procedural masks (no extra textures); strength is the profile setting times the GPU-budgeted
        // decal strength, and the layer fades out with distance like the other decals.
        if(!parcelGroundSurface && !assetWindowGraphic && !analyticPane && captureSample.z > 0.0f &&
            decalTuning.y > 0.0f && materialTuning.w <= 1.0f) {
            const float weatherDist = min(
                length(input.worldPosition.xz - cameraOriginXZ),
                length(input.cameraRelativePosition.xz - cameraEyeRelative.xz));
            const float weatherFade=(1.0f-smoothstep(75.0f*decalTuning.x,260.0f*decalTuning.x,
                weatherDist))*decalTuning.y*captureSample.z;
            if(weatherFade>.001f) {
                const float roofFace=smoothstep(.72f,.90f,normal.y);
                const float wallFace=1.0f-smoothstep(.18f,.42f,abs(normal.y));
                // Procedural roofs use condition-aware weathering below. The
                // legacy overlay predates condition bands and otherwise paints
                // even a new roof with broad green patches.
                const uint weatherClass=(input.authoredTextureId>>22U)&15U;
                const bool proceduralRoof=weatherClass==9U || weatherClass==10U || weatherClass==11U;
                if(roofFace>.001f && !proceduralRoof) {
                    const float mossField=cinemaNoise(input.worldPosition.xz*.55f+3.7f)*.6f+
                        cinemaNoise(input.worldPosition.xz*2.9f+17.3f)*.4f;
                    const float moss=pow(saturate((mossField-.50f)*2.2f),1.4f);
                    const float soot=cinemaNoise(input.worldPosition.xz*.9f+9.1f);
                    assetAlbedo*=1.0f-roofFace*weatherFade*(.10f+.16f*soot);
                    assetAlbedo=lerp(assetAlbedo,assetAlbedo*float3(.55f,.78f,.40f),
                        saturate(roofFace*moss*weatherFade*.85f));
                }
                if(wallFace>.001f) {
                    const float2 alongWall=normalize(float2(normal.z,-normal.x)+1.0e-5f);
                    const float across=dot(input.worldPosition.xz,alongWall);
                    const float streakNoise=cinemaNoise(float2(across*3.4f,input.worldPosition.y*.07f)+5.3f);
                    const float streakBand=cinemaNoise(float2(across*.8f,input.worldPosition.y*.015f)+21.7f);
                    const float streak=smoothstep(.48f,.74f,streakNoise)*(.45f+.55f*streakBand);
                    assetAlbedo*=1.0f-wallFace*streak*weatherFade*(.30f+.30f*wetness);
                }
            }
        }
        if((parcelGroundSurface||architecturalRelief)&&
            !assetWindowGraphic&&!analyticPane) {
            const float materialHeight=masonrySurface ? masonryDetailHeight :
                dot(assetAlbedo,float3(.2126f,.7152f,.0722f));
            const float bumpStrength=masonrySurface ?
                (encodedTexture==1300U ? .022f*lerp(1.0f,.5f,cbJointMask) : encodedTexture==1321U ? .010f : .008f) :
                (parcelGroundSurface ? .016f : .022f);
            normal=cinemaBump(normal,input.cameraRelativePosition,materialHeight,bumpStrength);
        }
        if(architecturalRelief&&!masonrySurface&&!assetWindowGraphic&&!analyticPane) {
            const uint family=encodedTexture==39U ? 5U :
                (encodedTexture==6U||encodedTexture==9U||encodedTexture==12U||encodedTexture==90U) ? 3U :
                (encodedTexture==13U||encodedTexture==14U||encodedTexture==31U||encodedTexture==33U||encodedTexture==38U||encodedTexture==45U) ? 4U :
                (encodedTexture==35U||encodedTexture==36U||encodedTexture==93U) ? 1U :
                (abs(normal.y)>.15f&&abs(normal.y)<.95f ? 2U : 0U);
            const float2 construction=urbanConstructionDetail(input.worldPosition,normal,family);
            assetAlbedo*=1-construction.y*saturate(decalTuning.y);
            normal=cinemaBump(normal,input.cameraRelativePosition,construction.x,materialTuning.y);
        }
#endif
        const float materialFamilyVariation=
            float(hash_u32(encodedTexture*0x9e3779b9U)&255U)/255.0f-.5f;
        if(!assetWindowGraphic&&!analyticPane)
            roughness=clamp(roughness+materialFamilyVariation*.075f,.16f,.94f);
        // Only the three explicitly tagged rev4 floor/wall faces run wear.
        // Derivatives of retained unrotated local coordinates keep the masks
        // attached to the shop through all placement rotations and LODs.
        const uint retailWear=(input.vegetationData.y>>5U)&7U;
        if(referenceRetail && retailWear!=0U) {
            const float3 p=input.foliageNormal;
            const float3 localCross=cross(ddx(p),ddy(p));
            float3 localNormal=localCross*rsqrt(max(dot(localCross,localCross),1.e-20f));
            if(localNormal.y<-.01f)localNormal=-localNormal;
            const float footprint=max(length(ddx(p)),length(ddy(p)));
            const RetailSurfaceWear wear=retail_surface_wear(retailWear,p.x,p.y,p.z,
                localNormal.x,localNormal.y,localNormal.z,footprint);
            assetAlbedo*=wear.gain;
            roughness=clamp(roughness+wear.roughness_delta,.04f,1.0f);
            if(retailWear==6U){
                normal=cinemaBump(normal,input.cameraRelativePosition,wear.gain,.018f);
                // Rust on the rev3 tank and chipped green paint, in local
                // coordinates so they stay attached through placement rotations.
                const float mottling=retail_wear_noise((p.x+p.z+32.f)*8.1f,(p.y+4.f)*4.6f);
                const float tankMask=step(27.9f,p.y)*step(p.y,30.2f)*
                    step(abs(p.x+1.5f),1.08f)*step(abs(p.z+1.24f),1.08f);
                assetAlbedo=lerp(assetAlbedo,float3(.30f,.105f,.035f),
                    tankMask*smoothstep(.43f,.76f,mottling)*.75f);
            }
        }
        // Only authored wall classes: glass, trim, roofs and props stay untouched.
        [branch] if (input.traffic == 254U && buildingClass >= 1U && buildingClass <= 5U &&
            !parcelGroundSurface && !assetWindowGraphic && !analyticPane) {
            assetAlbedo = facadeWeather(assetAlbedo, input.worldPosition, normal,
                input.roadCoordinates, length(input.worldPosition.xz-cameraOriginXZ));
        }
        const uint conditionBand=(input.authoredTextureId>>20U)&3U;
        const uint weatherSeed=(input.authoredTextureId>>26U)&63U;
        const bool legacyWeatherWall=buildingClass==0U && (input.authoredTextureId & 0xfff00000U)!=0U && !parcelGroundSurface &&
            !clearAssetGlass && !assetWindowGraphic && !analyticPane && !organicBark &&
            ((encodedTexture>=31U && encodedTexture<=39U) || encodedTexture==44U || encodedTexture==45U ||
                encodedTexture==2U || encodedTexture==3U || encodedTexture==6U || encodedTexture==12U || encodedTexture==13U);
        [branch] if (input.traffic==254U && !parcelGroundSurface &&
            buildingWeatherSurface(buildingClass,legacyWeatherWall)) {
            assetAlbedo=buildingWeather(assetAlbedo,input.worldPosition,normal,input.roadCoordinates,
                conditionBand,weatherSeed,buildingClass,legacyWeatherWall,METROPLEX_AUTHORED_LIGHT!=0);
        }
#if !METROPLEX_AUTHORED_LIGHT
        [branch] if(masonrySurface && !assetWindowGraphic && !analyticPane) {
            const float distanceFade=1.0f-smoothstep(18.0f,60.0f,
                length(input.worldPosition.xz-cameraOriginXZ));
            [branch] if(distanceFade>.001f) {
                // The dominant wall axis follows rotated parcels. World-space
                // coordinates keep the broad field independent of box UVs.
                const float horizontal=abs(masonryFaceNormal.x)>abs(masonryFaceNormal.z) ?
                    input.worldPosition.z : input.worldPosition.x;
                const float2 wallPosition=float2(horizontal,input.worldPosition.y);
                const float broad=cinemaNoise(wallPosition/4.0f+13.0f);
                const float medium=cinemaNoise(wallPosition/2.0f+37.0f);
                const float variation=((broad-.5f)*.65f+(medium-.5f)*.35f)*2.0f;
                assetAlbedo*=1.0f+distanceFade*variation*.07f;
                assetAlbedo*=1.0f+distanceFade*(broad-medium)*float3(.012f,0.0f,-.012f);
                if(encodedTexture==1300U) {
                    // The .8 m tile contains two columns and four courses.
                    const float2 blockUv=input.roadCoordinates*float2(2.0f,4.0f);
                    const float2 cell=floor(blockUv);
                    const float2 inCell=frac(blockUv);
                    const float2 edge=min(inCell,1.0f-inCell);
                    const float center=smoothstep(.03f,.16f,min(edge.x,edge.y));
                    const uint seed6=(input.authoredTextureId>>26U)&63U;
                    const uint cellHash=hash_u32(asuint(int(cell.x)) ^
                        hash_u32(asuint(int(cell.y)) ^ seed6));
                    const float blockTone=(float(cellHash&65535U)/65535.0f*2.0f-1.0f)*.008f;
                    assetAlbedo*=1.0f+blockTone*center*distanceFade;
                }
            }
        }
#endif
        const float3 authoredSun = normalize(sunDirection);
        const float ndotl = saturate(dot(normal, authoredSun));
        // Same cascade visibility as roads and terrain: shared boundaries
        // must not change shadow density when crossing a parcel edge.
        const float rawShadow = (daylight > 0.001f && (ndotl > 0.0f || eveningLightWeight() > 0.001f)) ?
            directionalShadowFactor(input.worldPosition, normal) : 1.0f;
        const float shadow = hedgeFoliage ? max(rawShadow,.65f) : rawShadow;
        const float sunVisibility = shadow * cinemaCloudShadow(input.worldPosition,
            authoredSun,waterTuning.w,vegetationTuning.w,wetness);
        const float3 moonDirection = normalize(float3(-sunDirection.x,
            max(0.32f, sunDirection.y), -sunDirection.z));
        const float moonNdotl = saturate(dot(normal, moonDirection));
        const float3 moonColor = sceneMoonIrradiance();
        const bool cinema = cinemaEnabled();
        const float3 unweatheredAlbedo = assetAlbedo;
        const float3 farWindowLight = !parcelGroundSurface && !clearAssetGlass &&
            !assetWindowGraphic && !analyticPane && hasFarFacadeWindows(input,normal) ?
            farFacadeWindows(input,normal,assetAlbedo) : 0.0f.xxx;
        // The clip matrix's depth axis supplies the viewing direction for the
        // directional environment approximation (also orthographic).
        // Use the fragment-to-eye ray in perspective. The former camera-forward
        // constant was exact only at screen centre and misdirected reflections
        // on the tall facade edges that dominate the hero view.
        const float3 viewToEye = normalize(cameraEyeRelative-input.cameraRelativePosition);
        // Cinema evaluates its own BRDF below. Keep the original normal and
        // roughness for rain, which adds these same lobes after material edits.
        float specular = 0.0f, moonSpecular = 0.0f;
        [branch] if (!cinema || wetness > 0.0f) {
            specular = cinemaSpecularLobe(normal, viewToEye, authoredSun, roughness, .04f);
            moonSpecular = cinemaSpecularLobe(normal, viewToEye, moonDirection, roughness, .04f);
        }

        if(referenceHouse && assetWindowGraphic) {
            // Diffused room light behind broad fabric folds; no repeated bulb
            // photograph. Keep the established daylight glass and real frames.
            const float3 p=input.foliageNormal;
            const uint room=houseRoom(p);
            const float horizontal=(room>=5U ? p.z : p.x);
            const float aa=max(fwidth(horizontal),.005f);
            const float folds=.78f+.22f*sin(horizontal*24.0f+float(room)*1.7f)*
                (1-smoothstep(.025f,.12f,aa));
            const float variation=float(hash_u32(room+91U)&255U)/255.0f;
            authoredEmissionColor=lerp(float3(.70f,.60f,.45f),float3(.65f,.66f,.60f),variation);
            float3 center,facing;float2 halfSize;
            houseWindow(room,center,halfSize,facing);
            const float vertical=saturate((p.y-center.y)/(halfSize.y*2)+.5f);
            const float fabricGradient=.65f+.35f*smoothstep(0,1,vertical);
            authoredEmissionMask=folds*fabricGradient*(.095f+.065f*variation);
        }
        float emissionSchedule = 1.0f;
        float3 emissionTint = float3(1.0f, 1.0f, 1.0f);
        // Room schedules feed only emittedLight, which is scaled by
        // nightFactor (cafes keep a .16 floor), and the class 7/8 interior
        // trace. Skip the per-pane room hashes and radiance lookups in
        // daylight, where they only ever produced a zero contribution.
        const bool roomLightingVisible = nightFactor > 0.0f || referenceCafe ||
            buildingClass == 7U || buildingClass == 8U;
        [branch] if (roomLightingVisible) {
        if ((input.assetMaterial & (1U << 22U)) != 0U && !architecturalLighting &&
            (semanticPane || analyticPane || assetWindowGraphic)) {
            const uint use = (input.assetMaterial >> 16U) & 3U;
            detailedNightWindow(input,normal,use,emissionSchedule,emissionTint);
        }
        // Generated and textured panes share room identity, palette and LOD.
        if (nightWindowMode()!=0U && (semanticPane || analyticPane || assetWindowGraphic) &&
            !architecturalLighting && !photographicInterior && !storefrontGlazing &&
            !publicGlazing && abs(normal.y)<.45f) {
            const uint use=(input.assetMaterial>>16U)&3U;
            detailedNightWindow(input,normal,use,emissionSchedule,emissionTint);
            if (!assetWindowGraphic)
                authoredEmissionMask *= detailedWindowRadiance(input,normal,use);
            authoredEmissionColor=0.7f.xxx;
        }
        }
        if(referenceHouse && assetWindowGraphic) {
            emissionSchedule=houseRoomOccupancy(houseRoom(input.foliageNormal),
                (input.assetMaterial>>18U)&15U,lightPadding0*24.0f);
            emissionTint=1.0f.xxx;
        }
        if(groceryInterior)emissionTint=1.0f.xxx;
        if(referenceRetail)emissionSchedule=(input.vegetationData.y&256U)!=0U ?
            input.retailCircuits.z:retailLighting;
        if(referenceCafe) emissionSchedule=(operationalCafe?retailLighting:cafeOpening(lightPadding0*24.0f))*
            (input.foliageNormal.z>3.005f?nightFactor:1.0f);
        if(referenceWorkshop) {
            emissionSchedule=workshopOpening(lightPadding0*24.0f);
            if(photographicPane && storefrontFamily==0U && encodedTexture>=128U) {
                const float hour=lightPadding0*24.0f;
                const float closing=encodedTexture==130U?19.5f:encodedTexture==129U?21.75f:22.5f;
                emissionSchedule*=1-smoothstep(closing,closing+.5f,hour);
            }
            emissionTint=1.0f.xxx;
        }
        if(referenceIndustrial) {
            emissionSchedule=industrialOpening(input.vegetationData.y,
                photographicInterior && storefrontFamily==0U,lightPadding0*24.0f);
            emissionTint=1.0f.xxx;
        }
        const bool decayedWindow=conditionBand>=2U &&
            (buildingClass==7U || buildingClass==8U || assetWindowGraphic || analyticPane);
        if (decayedWindow) emissionSchedule=0.0f;
        if (debugMode == 0U && !clearAssetGlass && !assetWindowGraphic &&
            !analyticPane && !organicBark && emission < .01f && input.color.a >= .999f) {
            const float cover = snowOnSurface(input.worldPosition, normal);
            if (cover > .001f) {
                const float snow = snowPatchCoverage(cover, input.worldPosition,
                    parcelGroundSurface ? 2.6f : 1.15f);
                const float relief = snowMicroRelief(input.worldPosition.xz, .30f);
                assetAlbedo = snowAlbedo(assetAlbedo, snow) * (1.0f + relief * snow * .13f);
                roughness = lerp(roughness, .85f, snow);
            }
        }
        float3 reflectedLight;
        [branch] if (cinema) {
#if !METROPLEX_AUTHORED_LIGHT
            // Band-limit grain in its actual procedural coordinate space.
            // Exclude glazing, lettering/photographs and existing textures.
            [branch] if(materialResponse.x>.001f && encodedTexture==0U &&
                input.color.a>=.999f && !clearAssetGlass && !assetWindowGraphic &&
                !analyticPane && !parcelGroundSurface && !organicBark && roughness>.35f &&
                materialTuning.w<=1.0f) {
                const float2 grainUv=input.worldPosition.xz*11.0f+
                    input.worldPosition.y*float2(7.3f,9.1f);
                const float footprint=max(length(ddx(grainUv)),length(ddy(grainUv)));
                const float precisionFloor=max(abs(grainUv.x),abs(grainUv.y))*1.1920929e-7f;
                const float fade=1-smoothstep(.15f,.45f,max(footprint,precisionFloor));
                [branch] if (fade > .001f) {
                    const float grain=cinemaNoise(grainUv);
                    const float amount=saturate(materialResponse.x)*fade;
                    assetAlbedo*=1+(grain-.5f)*.06f*amount;
                    normal=cinemaBump(normal,input.cameraRelativePosition,grain,.012f*amount);
                }
            }
#endif
            const float bumpHeight=organicBark ? barkHeight :
                dot(assetAlbedo,float3(.2126f,.7152f,.0722f));
#if !METROPLEX_AUTHORED_LIGHT
            if(organicBark)
                normal=cinemaBump(normal,input.cameraRelativePosition,bumpHeight,.075f);
            // Normal-variance roughness filtering bounds subpixel specular
            // highlights without blurring the sign/letter texture itself.
            [branch] if(materialResponse.y>.001f && !clearAssetGlass &&
                !assetWindowGraphic && !analyticPane && input.color.a>=.999f) {
                const float normalVariance=dot(ddx(normal),ddx(normal))+dot(ddy(normal),ddy(normal));
                roughness=sqrt(saturate(roughness*roughness+
                    min(.25f,normalVariance*.25f*clamp(materialResponse.y,0,2))));
            }
#endif
            const float dryRoughness=(assetWindowGraphic||analyticPane) ?
                clamp(roughness,.12f,.32f) :
                clamp(roughness+(bumpHeight-.5f)*.06f,.16f,.94f);
            const float effectiveRoughness=lerp(dryRoughness,.18f,
                wetness*saturate(normal.y)*.6f);
            reflectedLight=assetAlbedo*cinemaAmbient(normal,daylight, nightFactor * nightAmbientScale(),wetness)*sceneIndirectScale()*floorSkyScale*shadowIndirectScale(shadow,wetness)+
                cinemaDirect(assetAlbedo,normal,viewToEye,normalize(sunDirection),
                    effectiveRoughness,lerp(.035f,.07f,reflectivity))*sunColor*lerp(4.05f,3.5f,wetness)*(1-wetness*.68f)*daylight*sunVisibility+
                assetAlbedo*moonColor*moonNdotl*.20f +
                assetAlbedo*sunColor*(.30f*saturate(normal.y)*eveningLightWeight()*daylight*sunVisibility);
            if (!assetWindowGraphic && !analyticPane)
                reflectedLight+=authoredSurfaceEnvironment(normal,viewToEye,normalize(sunDirection),
                    sunColor,daylight,wetness,effectiveRoughness,lerp(.035f,.07f,reflectivity));
            const bool authoredBareMetal=encodedTexture==0U && !steadySignLight &&
                (input.assetMaterial&0x01800000U)==authored_bare_metal_marker;
            if (encodedTexture==30U||encodedTexture==38U||authoredBareMetal) {
                const float metalRoughness=authoredBareMetal ? effectiveRoughness : (encodedTexture==30U ? .48f : .32f);
                const float grain=dot(assetAlbedo,float3(.2126f,.7152f,.0722f));
                const float3 metalF0=authoredBareMetal ? assetAlbedo : float3(.53f,.56f,.59f)*(.82f+saturate(grain)*.28f);
                // Explicit authored bare metal only: orthographic viewing rays are parallel.
                // Textured metal, perspective and every nonmetal path retain the old ray.
                const float metalViewLengthSquared=dot(cameraRow2.xyz,cameraRow2.xyz);
                const bool parallelMetalView=authoredBareMetal &&
                    dot(cameraRow3.xyz,cameraRow3.xyz)<1.e-10f &&
                    isfinite(cameraRow2.x) && isfinite(cameraRow2.y) &&
                    isfinite(cameraRow2.z) && isfinite(metalViewLengthSquared) &&
                    metalViewLengthSquared>1.e-20f;
                float3 metalView=viewToEye;
                [branch] if(parallelMetalView)metalView=-normalize(cameraRow2.xyz);
                reflectedLight=cinemaBareMetal(metalF0,normal,metalView,
                    normalize(sunDirection),metalRoughness,sunColor,
                    daylight,nightFactor,wetness,shadow);
            }
            if ((assetWindowGraphic || analyticPane) && input.color.a >= .999f)
                reflectionGuide=(.32f+reflectivity*.28f)*glazingPaneMask;
        } else {
            const float hemi = saturate(normal.y * 0.5f + 0.5f);
            const float3 ambient = lerp(sceneAmbientColor(), sceneAmbientColor() * 0.58f,
                daylight) * floorSkyScale * shadowIndirectScale(shadow,wetness);
            const float darkSurface = saturate(1.0f - dot(unweatheredAlbedo, float3(.30f, .59f, .11f)) * 3.2f);
            const float3 darkFill = sceneAmbientColor() * (.55f * darkSurface * daylight *
                (1.0f - saturate(ndotl * shadow)));
            const float3 lighting = ambient * (0.65f + hemi * 0.50f) + darkFill +
                moonColor * moonNdotl * 0.36f + sunColor * ((ndotl * 1.10f +
                    .30f * saturate(normal.y) * eveningLightWeight()) * daylight * sunVisibility);
            reflectedLight = saturate(assetAlbedo * lighting +
                specular * reflectivity * 1.10f * sunColor * daylight * sunVisibility +
                moonSpecular * reflectivity * 0.36f * moonColor);
            if (!assetWindowGraphic && !analyticPane)
                reflectedLight += authoredSurfaceEnvironment(normal, viewToEye, authoredSun,
                    sunColor, daylight, wetness, roughness, lerp(.035f,.07f,reflectivity));
        }
        if(!parcelGroundSurface && !hedgeFoliage && !clearAssetGlass &&
            !assetWindowGraphic && !analyticPane && !photographicInterior &&
            (input.assetMaterial & (1U<<22U)) != 0U &&
            ((buildingClass>=1U && buildingClass<=6U) || buildingClass==10U ||
                buildingClass==15U || legacyWeatherWall))
            reflectedLight+=buildingFacadeBounce(assetAlbedo,normal)*floorSkyScale;
        if(photographicInterior)
            reflectedLight=photographicRoom*lerp(.72f,
                referenceRetail?(.008f+.027f*retailLighting):.035f,nightFactor);
        if (assetWindowGraphic || analyticPane) {
            const float3 reflectedView = reflect(-viewToEye, normal);
            // Coating varies by room-sized cell, never by camera/LOD. Frames
            // and bright photographic mullions stay opaque rather than chrome.
            const float coating=.76f+.30f*water_hash01(input.worldPosition.xz,
                uint(floor(input.worldPosition.y/3.0f))+913U,3.1f);
            [branch] if(buildingGlassEnabled())
                diagnosticGlazingRadiance=buildingGlassRadiance(reflectedView,input.worldPosition,
                    dot(normal,viewToEye),analyticPane)*glazingPaneMask*coating*
                    (analyticPane ? buildingGlassMaterialScale(input.color.rgb,roughness,reflectivity) : 1.0f);
            else diagnosticGlazingRadiance=cinemaArchitecturalGlazing(reflectedView,
                normalize(sunDirection),sunColor,daylight,wetness,
                lerp(clamp(roughness,.12f,.32f),.18f,
                    wetness*saturate(normal.y)*.6f),dot(normal,viewToEye))*
                glazingPaneMask*coating;
            if (roomAtlas && buildingGlassEnabled())
                diagnosticGlazingRadiance=coatedTowerGlass(diagnosticGlazingRadiance,
                    reflectedView,dot(normal,viewToEye),input.color.rgb,reflectivity,
                    shadowQuality>.5f && materialTuning.w<=1.0f);
            if(storefrontGlazing || publicGlazing || photographicPane) {
                // A shop window transmits its shallow room at normal incidence
                // and becomes environment-dominant only toward grazing angles.
                // Split that energy here so the reflection cannot turn the
                // raster interior back into the former uniform grey plate.
                const float paneCosine=saturate(abs(dot(normal,viewToEye)));
                const float paneFresnel=.04f+.96f*pow(1.0f-paneCosine,5.0f);
                reflectedLight*=.88f*(1.0f-paneFresnel);
                diagnosticGlazingRadiance*=.16f+.62f*paneFresnel;
            }
            else if(analyticPane) {
                const uint room=windowRoomHash(input,normal);
                const float clear=windowCurtainTransmission(input.roadCoordinates,room);
                // Fabric behind a clear pane remains legible at face-on
                // angles; grazing reflection naturally conceals the room.
                const float grazing=pow(1-saturate(abs(dot(normal,viewToEye))),5);
                diagnosticGlazingRadiance*=lerp(.58f+.42f*clear,1.0f,grazing);
            }
            reflectedLight += diagnosticGlazingRadiance;
        }
        // Rain uses one state for roofs, facades and equipment. Upward-facing
        // surfaces darken and gain a broad highlight; vertical walls receive
        // only a restrained damp response so the city never becomes chrome.
        const float rainFacing = saturate(normal.y * 0.82f + 0.18f);
        reflectedLight *= 1.0f - wetness * rainFacing * 0.16f;
        reflectedLight += assetAlbedo * sunColor * daylight * shadow * eveningLightWeight() * .35f *
            pow(1.0f-saturate(dot(normal,viewToEye)),3.0f) *
            pow(saturate(dot(-viewToEye,normalize(sunDirection))),2.0f);
        reflectedLight += (specular * sunColor * daylight +
            moonSpecular * moonColor) * wetness * rainFacing * 0.10f;
        if(referenceHouse && nightFactor>.001f) {
            const float3 local=input.foliageNormal;
            const float3 crossed=cross(ddx(local),ddy(local));
            float3 localNormal=crossed*rsqrt(max(dot(crossed,crossed),1.e-20f));
            if(localNormal.y<-.01f) localNormal=-localNormal;
            // Bounded diffuse illumination on existing surfaces. The exterior
            // masks prevent light leaking through the rear or upstairs walls.
            reflectedLight+=assetAlbedo*houseNightIrradiance(local,localNormal,
                (input.assetMaterial>>18U)&15U,lightPadding0*24.0f)*nightFactor*disasterTuning.w;
        }
        if(referenceCafe && !clearAssetGlass) {
            const float3 local=input.foliageNormal;
            const float3 crossed=cross(ddx(local),ddy(local));
            const float3 localNormal=crossed*rsqrt(max(dot(crossed,crossed),1.e-20f));
            reflectedLight+=assetAlbedo*(operationalCafe?cafeOperationalIrradiance(local,localNormal,nightFactor,retailState):
                cafeIrradiance(local,localNormal,nightFactor)*cafeOpening(lightPadding0*24.0f))*disasterTuning.w;
        }
        if(referenceWorkshop && !photographicInterior && nightFactor>.001f) {
            const float3 local=input.foliageNormal;
            const float3 crossed=cross(ddx(local),ddy(local));
            const float3 localNormal=crossed*rsqrt(max(dot(crossed,crossed),1.e-20f));
            reflectedLight+=assetAlbedo*workshopIrradiance(local,localNormal)*
                workshopOpening(lightPadding0*24.0f)*nightFactor*disasterTuning.w;
        }
        if(referenceIndustrial && !photographicInterior && nightFactor>.001f) {
            const float3 local=input.foliageNormal;
            const float3 crossed=cross(ddx(local),ddy(local));
            const float3 localNormal=crossed*rsqrt(max(dot(crossed,crossed),1.e-20f));
            reflectedLight+=assetAlbedo*industrialIrradiance(input.vegetationData.y,local,localNormal)*
                industrialOpening(input.vegetationData.y,false,lightPadding0*24.0f)*nightFactor*disasterTuning.w;
        }
        if(dailyShop && !clearAssetGlass && nightFactor>.001f) {
            const float3 p=input.foliageNormal;
            const uint room=(input.assetMaterial>>3U)&15U;
            if(room==13U) {
                // Hotel lobby / amusement vestibule; leaves the facade and vehicle apron outside.
                if(p.x>-5.8f && p.x<-1.2f && p.z>.3f && p.z<5.8f && p.y>.15f && p.y<3.3f) {
                    const float3 delta=p-float3(-4.f,3.1f,4.f);
                    reflectedLight+=assetAlbedo*float3(.85f,.74f,.56f)*(1.1f/(1.f+dot(delta,delta)))*
                        retail_light_factor(5U,retailState)*nightFactor*disasterTuning.w;
                }
            } else if(room==14U) {
                // Broad commercial sites reserve this left-front sales pocket.
                if(p.x>-7.8f && p.x<-2.2f && p.z>4.f && p.z<7.8f && p.y>.15f && p.y<3.5f) {
                    const float3 delta=p-float3(-5.f,3.4f,6.f);
                    reflectedLight+=assetAlbedo*float3(.85f,.74f,.56f)*(1.1f/(1.f+dot(delta,delta)))*
                        retail_light_factor(5U,retailState)*nightFactor*disasterTuning.w;
                }
            } else if(room==15U) {
                // Shared medium tenant interior region; no per-building ordinal allocation.
                // New authored ground shops reserve this volume and fixture in metres.
                if(p.x>-2.8f && p.x<1.2f && p.z>-2.5f && p.z<3.8f && p.y>.15f && p.y<2.90f) {
                    const float3 delta=p-float3(-1.f,2.85f,0.f);
                    reflectedLight+=assetAlbedo*float3(.85f,.74f,.56f)*(1.1f/(1.f+dot(delta,delta)))*
                        retail_light_factor(5U,retailState)*nightFactor*disasterTuning.w;
                }
            } else if(room==9U || room==10U) {
                const bool clinic=room==10U;
                const float halfWidth=clinic?6.78f:4.78f, front=clinic?5.87f:4.87f;
                // Ground shop only: no light spill into the separate common lobby or upper floors.
                if(p.x>-halfWidth && p.x<(clinic?3.28f:2.68f) &&
                    p.z>-(clinic?5.87f:4.87f) && p.z<front && p.y>.15f && p.y<(clinic?3.48f:3.18f)) {
                    const float3 delta=p-float3(-.4f,clinic?3.44f:3.14f,-.5f);
                    reflectedLight+=assetAlbedo*float3(.85f,.74f,.56f)*(1.1f/(1.f+dot(delta,delta)))*
                        retail_light_factor(5U,retailState)*nightFactor*disasterTuning.w;
                }
            } else {
            const bool mart=room==0U;
            const float halfWidth=room==8U?3.32f:room==7U?2.52f:room==6U?6.82f:room==5U?2.07f:room==4U?2.22f:room==3U?2.22f:room==2U?3.82f:mart?3.82f:2.52f, back=room==8U?-3.4f:room==7U?-3.4f:room==6U?-6.9f:room==5U?-2.8f:room==4U?-3.1f:room==3U?-3.60f:room==2U?-4.0f:mart?-3.70f:-3.30f, front=room==8U?2.81f:room==7U?2.8f:room==6U?2.9f:room==5U?2.4f:room==4U?2.5f:room==3U?3.20f:room==2U?3.0f:mart?3.10f:2.70f;
            const float tenant=room==3U?clamp(round(p.x/4.8f),-1.f,1.f)*4.8f:0.f;
            if(abs(p.x-tenant)<halfWidth && p.z>back && p.z<front && p.y>(room==8U?.10f:.12f) && p.y<(room==8U?3.0f:room==7U?3.13f:room==6U?3.63f:room==5U?3.1f:room==2U?3.38f:room==3U?3.12f:2.98f)) {
                const float3 delta=p-float3(room==8U?.4f:room==7U?.65f:room==6U?clamp(round(p.x/4.2f),-1.f,1.f)*4.2f:room>=4U?.6f:room==3U?tenant+.7f:room==2U?.5f:mart?0.0f:.65f,room==8U?2.91f:room==7U?3.09f:room==6U?3.56f:room==5U?3.06f:room==4U?2.86f:room==2U?3.3f:room==3U?3.02f:2.89f,room==8U?-.5f:room==7U?-.8f:room==6U?-.6f:room==5U?-.65f:room==4U?-.4f:room==3U?-.5f:room==2U?-.8f:mart?-.4f:-1.0f);
                reflectedLight+=assetAlbedo*float3(.85f,.74f,.56f)*(1.1f/(1.0f+dot(delta,delta)))*
                    retail_light_factor(5U,retailState)*nightFactor*disasterTuning.w;
            }
            }
        }
        if(referenceRetail && !dailyShop && !referenceCafe && !photographicInterior && nightFactor>.001f) {
            const float3 p=input.foliageNormal;
            const float3 crossed=cross(ddx(p),ddy(p));
            float3 localNormal=crossed*rsqrt(max(dot(crossed,crossed),1.e-20f));
            if(localNormal.y<-.01f)localNormal=-localNormal;
            // Bounded interior bounce; the depth-tested shutter closes the
            // frontage, and bounds keep this light off exterior side/rear faces.
            const bool interior=p.x>-1.88f && p.x<1.38f && p.z>-2.02f && p.z<1.56f && p.y<2.95f;
            const float work=retail_light_factor(5U,retailState);
            if(interior) {
                // Left ceiling and rear shelf remain on the closing-work
                // circuit; the right ceiling belongs to the sales circuit.
                const float3 leftDelta=p-float3(-.92f,2.645f,-.25f);
                const float3 shelfDelta=p-float3(-1.17f,2.595f,-1.91f);
                const float3 rightDelta=p-float3(.72f,2.645f,-.25f);
                const float falloff=work*(.55f/(1.0f+dot(leftDelta,leftDelta))+
                    .45f/(1.0f+dot(shelfDelta,shelfDelta)))+
                    retail_light_factor(7U,retailState)*.55f/(1.0f+dot(rightDelta,rightDelta));
                reflectedLight+=assetAlbedo*float3(.80f,.65f,.43f)*falloff*nightFactor*disasterTuning.w;
            }
            // Actual under-awning downlights illuminate the front produce
            // and entry paving; this bounded pool does not reach neighbours.
            if(p.x>-2.05f && p.x<1.95f && p.z>1.48f && p.z<2.94f && p.y<2.42f) {
                for(uint fixture=0U;fixture<2U;++fixture) {
                    const float3 delta=float3(fixture==0U?-1.60f:1.10f,2.4175f,2.40f)-p;
                    const float distance2=max(dot(delta,delta),.01f);
                    const float3 toLight=delta*rsqrt(distance2);
                    const float cone=smoothstep(.45f,.85f,toLight.y);
                    const float diffuse=saturate(dot(localNormal,toLight));
                    const float bounded=saturate(1.0f-distance2/10.0f);
                    reflectedLight+=assetAlbedo*float3(1.0f,.82f,.57f)*
                        (3.2f*cone*diffuse*bounded/(1.0f+distance2))*
                        retail_light_factor(7U,retailState)*nightFactor*disasterTuning.w*lerp(1.0f,1.4f,eveningLightWeight());
                }
            }
            // Sign washers are attached above the board, not floating lights.
            if(p.x>-1.12f && p.x<.62f && p.z>1.60f && p.z<1.77f && p.y>2.68f && p.y<3.16f) {
                for(uint fixture=0U;fixture<2U;++fixture) {
                    const float3 delta=float3(fixture==0U?-.82f:.32f,3.0975f,1.81f)-p;
                    const float distance2=max(dot(delta,delta),.01f);
                    reflectedLight+=assetAlbedo*float3(.60f,.51f,.37f)*
                        saturate(dot(localNormal,delta*rsqrt(distance2)))*saturate(1.0f-distance2)*
                        RETAIL_SIGN_WASH_INTENSITY_SCALE*retail_light_factor(7U,retailState)*nightFactor*disasterTuning.w*lerp(1.0f,1.4f,eveningLightWeight());
                }
            }
            // Small rear service/security pool exists only while closed.
            if(p.z<-2.02f && p.z>-2.90f && p.y<2.45f) {
                const float3 delta=p-float3(.45f,2.32f,-2.19f);
                reflectedLight+=assetAlbedo*float3(.38f,.40f,.34f)*
                    saturate(1.0f-dot(delta,delta)/5.0f)*retail_light_factor(6U,retailState)*nightFactor*disasterTuning.w;
            }
        }
        // Keep emissive energy in HDR.  Clamping it here made a bright office
        // window look merely white and left the tone-map pass nothing to bloom.
        const bool aviationLamp=buildingClass==12U && emission>.7f && input.color.r>.55f && input.color.g<.04f && input.color.b<.04f;
        if (aviationLamp) {
            const float phase=dot(floor(input.worldPosition.xz/30.0f),float2(1.71f,2.31f));
            emissionSchedule=aviationLightsEnabled() ? (nightWindowMode()==2U ?
                1.0f-step(.4f,frac(waterAnimationTime/1.4f)*1.4f) :
                step(.1f,sin(waterAnimationTime*4.4f+phase))) : 0.0f;
            authoredEmissionColor=float3(2.5f,.025f,.008f);
        }
        // Every emitted term below is scaled by nightFactor (cafes keep a
        // .16 floor). Branching around it in daylight took ~0.2 ms off the
        // building colour pass at Medium on an RTX 3080 (Hachiyo, 300 m).
        float3 emittedLight=0.0f.xxx, farEmission=0.0f.xxx;
        [branch] if (nightFactor > 0.0f || referenceCafe) {
            const float semanticEmission=(nightWindowMode()!=0U && semanticPane && abs(normal.y)<.45f) ? .28f : 0.0f;
            const float windowEmissionScale=(semanticPane || analyticPane || assetWindowGraphic ||
                photographicPane || storefrontGlazing || publicGlazing) ? nightWindowEmissionScale() : 1.0f;
            emittedLight = authoredEmissionColor * emissionTint *
                authoredEmissionMask * max(emission,semanticEmission) * emissionSchedule * windowEmissionScale *
                ((referenceCafe?max(nightFactor,.16f):nightFactor) * disasterTuning.w *
                    (steadySignLight?4.2f:3.10f));
            // Authored windows become sub-pixel before their building bodies hand
            // off to the metro overview. Carry the integrated room energy on broad
            // vertical architectural surfaces during that interval. World cells
            // are deterministic, so zoom and temporal jitter cannot make them
            // blink; the low base term keeps the complete district silhouette.
            const bool farCityCarrier = assetWindowGraphic || encodedTexture == 3U ||
                encodedTexture == 6U || (encodedTexture >= 23U && encodedTexture <= 28U) ||
                (encodedTexture >= 31U && encodedTexture <= 45U) ||
                (encodedTexture >= 88U && encodedTexture <= 91U);
            const float farFacade = farCityCarrier ?
                (1.0f - smoothstep(0.48f, 0.84f, abs(normal.y))) : 0.0f;
            const float farWindowBlend = smoothstep(420.0f, 1100.0f,
                cameraWorldHeight) * farFacade;
            const float farOccupied = water_hash01(
                floor(input.worldPosition.xz / 14.0f) * 14.0f +
                    floor(input.worldPosition.y / 6.0f) * float2(3.1f, -2.7f),
                seedLo ^ seedHi ^ 0x6d2b79f5U, 14.0f);
            const float farDensity = (input.assetMaterial & (1U << 22U)) != 0U ?
                nightFarDensity((input.assetMaterial >> 16U) & 3U) : nightDensity1.z;
            const float occupancyShift = (1.0f - farDensity) * 0.24f;
            const float farRooms = smoothstep(0.55f + occupancyShift,
                0.79f + occupancyShift, farOccupied);
            farEmission = nightRoomMeanTint((input.assetMaterial>>16U)&3U) *
                (0.024f + farRooms * 0.21f) * farWindowBlend * nightFactor *
                disasterTuning.w * saturate(farDensity) * nightWindowEmissionScale();
        }
        if(referenceRetail && (input.vegetationData.y&256U)!=0U && !clearAssetGlass) {
            float3 localLight=input.retailLowIrradiance;
            [branch] if(cinemaEnabled())localLight=minamoRetailIrradiance(input.foliageNormal,input.retailCircuits,nightFactor);
            reflectedLight+=assetAlbedo*localLight*disasterTuning.w;
        }
        lit = reflectedLight + emittedLight + (decayedWindow ? 0.0f.xxx : farEmission + farWindowLight);
        if (nightSign) {
            // Printed albedo by day, steady self-emission after sunset. This
            // bypasses room occupancy, retail opening hours and aviation blink.
            // Preserve linear HDR energy for the existing bloom/tonemap pass.
            const float signGain=clamp(float((input.assetMaterial>>8U)&255U)/16.0f,2.0f,6.0f)*0.42f*((encodedTexture>=1447U && encodedTexture<=1449U)?0.62f:encodedTexture==1452U?0.25f:1.0f);
            lit=reflectedLight+assetAlbedo*signGain*nightFactor*disasterTuning.w*lerp(1.0f,1.4f,eveningLightWeight());
        }
        if (decayedWindow) lit*=.32f;
#if !METROPLEX_AUTHORED_LIGHT
        // Only individually authored glass planes carry these semantics.
        // Derivative footprint and distance gate the box trace before its work.
        [branch] if ((buildingClass==7U || buildingClass==8U) &&
            (roomAtlas || !(nightWindowMode()!=0U && nightFactor>.001f)) && input.traffic==254U &&
            cameraWorldHeight<300.0f && max(length(ddx(input.roadCoordinates)),length(ddy(input.roadCoordinates)))<.12f) {
            float interiorCoverage;
            const float3 room=buildingInterior(input.roadCoordinates,input.cameraRelativePosition,
                viewToEye,normal,(input.assetMaterial>>16U)&3U,windowRoomHash(input,normal),
                conditionBand,daylight,nightFactor,emissionSchedule,emissionTint,
                roomAtlas ? input.authoredTextureBinding : uint2(0U,0U),roomAtlas,interiorCoverage);
            const float interiorFade=(1-smoothstep(.06f,.12f,max(length(ddx(input.roadCoordinates)),length(ddy(input.roadCoordinates)))))*
                (1-smoothstep(200.0f,300.0f,cameraWorldHeight));
            // Interior mapping replaces the base radiance, but the pane still
            // reflects the sky in front of that room.
            const float3 roomWithReflection=room+(buildingGlassEnabled() && analyticPane ?
                diagnosticGlazingRadiance : 0.0f.xxx);
            lit=lerp(lit,roomWithReflection,interiorCoverage*interiorFade);
            if (interiorCoverage*interiorFade>.99f && !clearAssetGlass) input.color.a=1.0f;
        }
#endif
        // Generated building classes only; leave signs, ground and props alone.
        if (buildingFacadeContrastEnabled() && (input.assetMaterial & (1U<<22U)) != 0U &&
            !parcelGroundSurface && !clearAssetGlass &&
            ((buildingClass>=1U && buildingClass<=8U) || buildingClass==10U || buildingClass==15U)) {
            lit*=buildingFacadeContrast(assetAlbedo,normal)*
                buildingFacadeAO(buildingClass,normal,input.roadCoordinates);
        }
        if(clearAssetGlass) {
            const uint responseFlags=uint(materialResponse.w+.5f);
            const bool physicalGlass=METROPLEX_COLOURED_GLAZING && cinemaEnabled() && (responseFlags&4U)!=0U;
            const bool sceneReflection=METROPLEX_GLASS_SCENE_REFLECTION && cinemaEnabled() && (responseFlags&2U)!=0U;
            // Orthographic rays are parallel; a finite eye would invent pane
            // curvature and move reflection/Fresnel across a flat facade.
            const float3 glassView=(physicalGlass||sceneReflection) &&
                dot(cameraRow3.xyz,cameraRow3.xyz)<1.e-10f ?
                -normalize(cameraRow2.xyz) : viewToEye;
            const float cosine=saturate(abs(dot(normal,glassView)));
            const float fresnel=.04f+.96f*pow(1-cosine,5);
            const float3 reflected=reflect(-glassView,normal);
            lit=cinemaGlazingEnvironment(reflected,
                normalize(sunDirection),sunColor,daylight,wetness);
            if(buildingGlassEnabled())
                lit=buildingGlassEnvironment(reflected,input.worldPosition,true)*
                    buildingGlassMaterialScale(input.color.rgb,roughness,reflectivity);
            [branch] if(sceneReflection) {
                const float3 facingNormal=dot(normal,glassView)>=0 ? normal : -normal;
                lit=glass_scene_reflection(input.cameraRelativePosition+facingNormal*.04f,
                    reflected,lit);
            }
            [branch] if(physicalGlass) {
                const GlazingOptics optics=glazingOptics(cosine);
                const float f=clamp(optics.reflectance*clamp(lightingResponse.z,.5f,1.5f),.02f,.98f);
                // Thin authored tint is optical absorption, not a painted pane.
                const float3 transmission=saturate(pow(max(input.materialTint.rgb,.01f.xxx),
                    optics.path)*clamp(lightingResponse.w,.5f,1.25f));
                const float minimum=min(transmission.r,min(transmission.g,transmission.b));
                const float alpha=max(.001f,1-(1-f)*minimum);
                // The dedicated dual-source blend supplies coloured destination
                // transmission directly; no HDR copy is needed for absorption.
                lit=f*lit/alpha;
                input.color.a=alpha;
            } else {
                const float baseCoverage=clamp(.18f+fresnel*.72f,.18f,.86f);
                const float reflectedCoverage=clamp(baseCoverage*
                    clamp(lightingResponse.z,.5f,1.5f),.02f,.92f);
                input.color.a=clamp(1-(1-reflectedCoverage)*
                    clamp(lightingResponse.w,.5f,1.25f),.02f,.95f);
            }
        }
        // Fire is encoded on the already transformed growable body, so the
        // effect follows its real roof and window geometry across all assets.
        // Active bands are 2/4/6 in bits 27..29; 7 is the burned shell.
        const uint fireCode = (input.assetMaterial >> 27U) & 7U;
        if (!parcelGroundSurface &&
            (fireCode == 2U || fireCode == 4U || fireCode == 6U || fireCode == 7U)) {
            const bool burnedShell = fireCode == 7U;
            const float damage = burnedShell ? 1.0f : float(fireCode >> 1U) / 3.0f;
            const float roof = smoothstep(.22f,.65f,normal.y);
            const float sootNoise = water_hash01(input.worldPosition.xz * .61f +
                float2(input.worldPosition.y * .17f,-input.worldPosition.y * .11f),
                seedLo ^ seedHi ^ 0x8a531f0dU,1.5f);
            const float soot = damage * saturate(.52f + roof * .34f + (sootNoise-.5f)*.25f);
            const bool fireWindow = assetWindowGraphic || analyticPane;
            lit *= 1.0f - soot * (fireWindow ? .92f : .84f);
            if (burnedShell) {
                // The last fire phase leaves a dark, unoccupied facade.
                lit *= fireWindow ? .28f : .88f;
            } else {
                uint room = windowRoomHash(input,normal);
                // Plain authored panes reuse UV 0..1 and the same material on
                // every opening. World room cells prevent a whole facade from
                // lighting up as one identical yellow rectangle.
                if (analyticPane) {
                    const int3 cell=int3(floor(input.worldPosition/2.8f));
                    room=hash_u32(room ^ asuint(cell.x)*0x9e3779b9U ^
                        asuint(cell.y)*0x85ebca6bU ^ asuint(cell.z)*0xc2b2ae35U);
                }
                const float burningRoom = float(room & 255U) / 255.0f;
                const float flameFlicker = .82f + .18f * sin(waterAnimationTime *
                    (6.5f + float((room >> 8U) & 7U)) + float(room & 63U));
                const float paneMask=assetWindowGraphic ? glazingPaneMask :
                    analyticPane ? 1.0f : 0.0f;
                const float warmRoom=smoothstep(.59f,.75f,burningRoom);
                const float hotRoom=smoothstep(.83f,.94f,burningRoom);
                const float paneFire=paneMask*damage*flameFlicker;
                lit += (float3(.72f,.13f,.015f)*warmRoom+
                    float3(1.55f,.38f,.045f)*hotRoom)*paneFire;
                // Tiny localized roof bounce only. Broad daytime orange paint
                // reads as a material override rather than nearby firelight.
                const float roofBounce=roof*damage*
                    smoothstep(.78f,.94f,sootNoise)*(.018f+.082f*nightFactor);
                lit += float3(.95f,.22f,.018f)*roofBounce*flameFlicker;
            }
        }
    }
    const bool railSurface = input.roadProfile == 0U &&
        (input.traffic == 21U || input.traffic == 29U ||
            input.traffic == 30U || input.traffic == 31U || input.traffic == 50U);
    if (!waterSurface && !authoredAssetMaterial && railSurface) {
        float3 normal = surfaceNormal(input);
        const bool photoStationFinish = is_station_photo_material(input.traffic,
            input.roadProfile, input.roadFlags, input.assetMaterial);
        StationMaterialSample stationFinish;
        stationFinish.albedoScale = 1.0f;
        stationFinish.roughness = .88f;
        stationFinish.reliefMetres = 0.0f;
        if (photoStationFinish) {
            // Asphalt preserves the across/along UV contract used by the
            // existing station night pools. All other photo finishes use
            // along/across (or along/down-from-coping), in local metres.
            const float2 finishUv = stationSurface == station_material_asphalt ?
                input.roadCoordinates.yx : input.roadCoordinates;
            stationFinish = station_material_sample(stationSurface,
                finishUv.x, finishUv.y, fwidth(finishUv.x), fwidth(finishUv.y), normal.y);
            lit *= stationFinish.albedoScale;
            // The scalar helper already fades unresolved relief. The shared
            // bump helper caps the gradient, even for near-degenerate faces.
            normal = cinemaBump(normal, input.cameraRelativePosition,
                stationFinish.reliefMetres, saturate(materialTuning.y));
        }
        if(input.traffic==29U && (stationSurface==3U || stationSurface==4U)) {
            const float relief=station_tactile_relief(stationSurface,input.roadCoordinates.x,
                input.roadCoordinates.y,fwidth(input.roadCoordinates.x),fwidth(input.roadCoordinates.y));
            normal=cinemaBump(normal,input.cameraRelativePosition,relief,saturate(materialTuning.y));
        }
        // Civil concrete uses a world-aligned vertical projection, with alpha
        // zero in the generated missing-image slice preserving the base colour.
        if (input.traffic == 21U && (input.assetMaterial & (1U << 19U)) != 0U) {
            if (roadTextureSliceCount == 29U && abs(normal.y) < .75f) {
                const float horizontal = abs(normal.x) > abs(normal.z) ?
                    input.worldPosition.z : input.worldPosition.x;
                const float4 concrete = roadTextures.Sample(roadTextureSampler,
                    float3(float2(horizontal, -input.worldPosition.y) / 3.0f, 28.0f));
                // Increase formwork contrast around its mean, then fade detail
                // as projected texels become too small to resolve.
                const float footprint = max(length(ddx(input.worldPosition)),
                    length(ddy(input.worldPosition)));
                const float detail = 1.0f - smoothstep(.35f, 2.0f, footprint);
                const float3 contrast = clamp(1.0f.xxx +
                    (concrete.rgb / .45f - 1.0f.xxx) * 1.7f, .35f, 1.75f);
                lit *= lerp(1.0f.xxx, contrast, .80f * concrete.a * detail);
            }
            // Undersides collect less light than vertical and upper surfaces.
            lit *= lerp(.62f, 1.0f, smoothstep(-.8f, -.1f, normal.y));
        }
        const bool ballastRelief=input.traffic==21U&&(input.assetMaterial&(1U<<15U))!=0U;
        const bool concreteTie=input.traffic==21U&&(input.assetMaterial&(1U<<18U))!=0U;
        float railTextureWeight = 0.0f;
        if ((ballastRelief || concreteTie) && (roadTextureSliceCount == 28U || roadTextureSliceCount == 29U)) {
            // Both coordinates are in metres; square sampling preserves physical proportions.
            const float2 uv = ballastRelief ? input.worldPosition.xz / .9f : input.roadCoordinates / .5f;
            const float4 photo = roadTextures.Sample(roadTextureSampler,
                float3(uv, ballastRelief ? 26.0f : 27.0f));
            const float footprint = max(length(ddx(input.worldPosition.xz)), length(ddy(input.worldPosition.xz)));
            railTextureWeight = photo.a * (1.0f - (ballastRelief ?
                smoothstep(.055f, .35f, footprint) : smoothstep(.12f, .8f, footprint)));
            const float photoLuma = dot(photo.rgb, float3(.2126f, .7152f, .0722f));
            const float3 tieNeutral = lerp(photo.rgb, photoLuma.xxx, .35f);
            const float3 photoColor = ballastRelief ? max(photo.rgb * float3(1.66f, 1.75f, 1.85f), .10f) :
                max(0.0f, (tieNeutral - .22f) * .8f + .22f) * 1.15f *
                    (input.color.rgb / float3(.45f, .44f, .41f));
            lit = lerp(lit, photoColor, railTextureWeight);
            if (ballastRelief) {
                const float reliefFade = photo.a * (1.0f - smoothstep(.025f, .10f, footprint));
                normal = ballastBump(normal, input.cameraRelativePosition, photoLuma,
                    .055f * reliefFade * saturate(materialTuning.y));
                // Only the darkest crevices receive occlusion; keep a lit floor.
                const float crevice = 1.0f - smoothstep(.06f, .20f, photoLuma);
                lit *= 1.0f - .12f * crevice * reliefFade;
            }
        }
        if(ballastRelief&&materialTuning.y>0) {
            const float footprint=max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
            const float fineFade=1-smoothstep(.025f,.10f,footprint);
            const float coarseFade=1-smoothstep(.05f,.20f,footprint);
            const float stone=(cinemaNoise(input.worldPosition.xz/.065f)-.5f)*fineFade +
                (cinemaNoise(input.worldPosition.xz/.14f)-.5f)*.65f*coarseFade;
            normal=cinemaBump(normal,input.cameraRelativePosition,stone,lerp(.012f,.004f,railTextureWeight)*materialTuning.y);
        }
        const bool runningSteel = input.traffic == 21U &&
            (input.assetMaterial & (1U << 17U)) != 0U;
        const float railHeadTop = runningSteel ? smoothstep(.55f, .85f, normal.y) : 0.0f;
        if (runningSteel) {
            // The top of the head is polished; its vertical faces weather like the web.
            lit *= lerp(float3(.52f, .31f, .21f), float3(1.0f, 1.0f, 1.0f), railHeadTop);
        }
        const bool snowVehicle = input.traffic == 31U ||
            (input.traffic == 50U && (input.roadFlags & (1U << 8U)) != 0U);
        if (debugMode == 0U && snowVehicle &&
            !is_vehicle_clear_glazing(input.traffic, input.roadFlags))
            lit = snowAlbedo(lit, snowOnSurface(input.worldPosition, normal) * .78f);
        const float3 stationSurfaceAlbedo=lit;
        const float ndotl = saturate(dot(normal, normalize(sunDirection)));
        const float shadow = (daylight > 0.001f && ndotl > 0.0f) ?
            directionalShadowFactor(input.worldPosition, normal) : 1.0f;
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        const float3 moonDirection = normalize(float3(-sunDirection.x,
            max(0.32f, sunDirection.y), -sunDirection.z));
        const float moonNdotl = saturate(dot(normal, moonDirection));
        const float3 moonColor = sceneMoonIrradiance();
        // A restrained moonlit floor keeps authored silver/concrete readable
        // without making rail surfaces behave like emissive overlays.
        const float3 railAmbient = max(sceneAmbientColor(), float3(0.085f, 0.095f, 0.12f) * lerp(nightAmbientScale(), 1.0f, daylight));
        const float3 lighting = railAmbient * (0.82f + hemi * 0.28f) +
            moonColor * moonNdotl * 0.18f +
            sunColor * (ndotl * 0.64f * shadow * daylight);
        lit *= lighting;
        if (input.traffic == 29U && (input.assetMaterial & (1U << 25U)) != 0U) {
            // Local station interior fill from its ceiling fixtures; it must
            // never brighten the outdoor facade or the entire rail network.
            lit += input.color.rgb * float3(0.18f, 0.16f, 0.12f);
        }
        const bool ballast = input.traffic == 21U &&
            (input.assetMaterial & (1U << 15U)) != 0U;
        if (ballast && railTextureWeight < .999f) {
            const float footprint = max(length(ddx(input.worldPosition.xz)),
                length(ddy(input.worldPosition.xz)));
            const float fineFade = 1.0f - smoothstep(.025f, .10f, footprint);
            const float coarseFade = 1.0f - smoothstep(.05f, .20f, footprint);
            // The water helper clamps its scale to one metre. Scale the
            // coordinates explicitly for gravel-sized rather than metre blobs.
            const float grain = water_hash01(input.worldPosition.xz / .065f, 713U, 1.0f);
            const float stone = water_hash01(input.worldPosition.xz / .14f, 419U, 1.0f);
            lit *= 1.0f + ((grain-.5f)*.45f*fineFade + (stone-.5f)*.32f*coarseFade) * (1.0f-railTextureWeight);
            // Grey, brown, rust and ochre variation converges to the warm base at distance.
            const float mineral=water_hash01(input.worldPosition.xz/.14f, 823U, 1.0f);
            const float ochre=water_hash01(input.worldPosition.xz/.065f, 971U, 1.0f);
            const float3 tint=lerp(float3(.92f,.97f,1.02f), float3(1.18f,.93f,.78f), mineral);
            lit *= lerp(float3(1.0f,1.0f,1.0f), tint, coarseFade * (1.0f-railTextureWeight));
            lit *= lerp(float3(1.0f,1.0f,1.0f), float3(1.10f,1.04f,.83f), ochre*.35f*fineFade * (1.0f-railTextureWeight));
        }
        if (input.traffic == 21U && (input.assetMaterial & (1U << 12U)) != 0U) {
            // Concrete track foundations retain metre-scale pour joints and
            // restrained fine aggregate instead of a uniform grey swatch.
            const float3 n = abs(normal);
            const float2 plane = n.y >= max(n.x,n.z) ? input.worldPosition.xz :
                (n.x >= n.z ? input.worldPosition.zy : input.worldPosition.xy);
            const float aa = max(length(ddx(plane)),length(ddy(plane)));
            const float aggregate = cinemaNoise(plane/.07f) - .5f;
            const float joint = station_material_band(plane.x, 2.4f, .004f, fwidth(plane.x));
            lit *= 1.0f + aggregate * .12f * station_material_detail_fade(aa,.07f) - joint * .10f;
        }
        const float3 railView = normalize(cameraEyeRelative - input.cameraRelativePosition);
        const bool roadPerson = input.traffic == 50U && (input.roadFlags & (1U << 8U)) == 0U;
        float roughness = roadPerson ? .84f : runningSteel ? lerp(.76f, .26f, railHeadTop) : (input.traffic == 31U || input.traffic == 50U) ? 0.38f :
            (input.traffic == 21U ? 0.76f : 0.88f);
        // Surface-byte finishes never reinterpret road/train actor markers.
        if (photoStationFinish) roughness = stationFinish.roughness;
        if(input.traffic==29U && (stationSurface==3U || stationSurface==4U)) roughness=.79f;
        roughness = lerp(roughness, max(roadPerson ? .70f : .20f, roughness * 0.48f), wetness);
        const float railSpec = cinemaSpecularLobe(normal, railView,
            normalize(sunDirection), roughness, .04f);
        const float railMoonSpec = cinemaSpecularLobe(normal, railView,
            moonDirection, roughness, .04f);
        lit *= 1.0f - wetness * 0.14f;
        const float ballastHighlight = ballastRelief ? railTextureWeight * .35f : 0.0f;
        lit = saturate(lit + railSpec * (lerp(1.0f, 1.6f, wetness) + ballastHighlight) * sunColor * daylight +
            railMoonSpec * 0.36f * moonColor);
        if (runningSteel) {
            // Only the polished head is bare steel. Rusted web/foot and
            // concrete retain diffuse lighting. Reflections follow the eye.
            const float3 polished = cinemaBareMetal(float3(.53f,.56f,.59f), normal, railView,
                normalize(sunDirection), roughness, sunColor, daylight,
                nightFactor, wetness, shadow);
            lit = lerp(lit, polished, railHeadTop);
        }
        if (photoStationFinish && stationSurface == station_material_mirror) {
            // An opaque coated mirror face receives only the analytic sky
            // environment. No copied photograph, train silhouette or sampling
            // of the unfinished opaque scene is presented as a live reflection.
            const float3 reflected = reflect(-railView, normal);
            const float fresnel = pow(1.0f - saturate(abs(dot(railView, normal))), 5.0f);
            const float3 mirrorSky = cinemaGlazingEnvironment(reflected,
                normalize(sunDirection), sunColor, daylight, wetness);
            lit = lerp(lit, mirrorSky * float3(.83f, .87f, .88f), .70f + fresnel * .16f);
        }
        if (photoStationFinish && stationSurface == station_material_roof_panel) {
            // An opal insert in a real roof opening. This remains an opaque
            // diffuse transmission approximation: no alpha sorting, fake view
            // through the roof, new shadow pass, or luminous nighttime panel.
            const float skyTransmission = daylight * (.09f + .13f * saturate(sunDirection.y));
            lit += input.color.rgb * stationFinish.albedoScale *
                skyTransmission * lerp(1.0f, .74f, wetness);
        }
        if (input.traffic == 29U && stationSurface == 6U) {
            // Analytic sky environment, not screen-space scene reflection:
            // the opaque pass cannot sample its own unfinished colour buffer.
            const float3 view = normalize(input.cameraRelativePosition - cameraEyeRelative);
            const float3 reflected = reflect(view, normal);
            const float fresnel = pow(1.0f - saturate(abs(dot(-view, normal))), 5.0f);
            const float paneSeed = float((input.assetMaterial >> 8U) & 255U) / 255.0f;
            const float skyHeight = smoothstep(-0.08f, 0.55f, reflected.y);
            float3 glassSky = lerp(float3(0.27f,0.30f,0.32f),
                float3(0.19f,0.33f,0.49f),skyHeight);
            const float cloud = smoothstep(0.44f,0.71f,
                water_hash01(reflected.xz * 95.0f + reflected.y * float2(23.0f,-17.0f),419U,16.0f));
            const float3 cloudColor = float3(0.60f,0.62f,0.62f) + sunColor * 0.09f;
            glassSky = lerp(glassSky,cloudColor,cloud*0.80f);
            const float sunReflection = pow(saturate(dot(reflected,normalize(sunDirection))),96.0f);
            glassSky += sunColor * sunReflection * 0.45f;
            // Mild coating variation is constant over a pane, while reflected
            // clouds move with view direction; UV gradients no longer masquerade
            // as the entire reflection. A thin seal darkens only pane edges.
            const float2 paneUv = saturate(input.roadCoordinates);
            const float seal = smoothstep(0.0f,0.018f,min(paneUv.x,1.0f-paneUv.x));
            const float coating = lerp(0.81f,1.02f,paneSeed);
            glassSky *= coating * lerp(0.72f,1.0f,seal);
            lit = lerp(lit * lerp(0.82f,1.05f,paneSeed),glassSky,
                (0.50f + fresnel * 0.30f) * daylight);
        }
        if (input.traffic == 29U && stationSurface == 8U &&
                (input.assetMaterial & (1U << 4U)) != 0U &&
                (input.assetMaterial & (1U << 16U)) != 0U) {
            // Station service-guide LED glyphs remain luminous in daylight.
            // Metre-space glyph coordinates and derivative filtering keep the
            // small diode pattern stable instead of shimmering at distance.
            const float2 ledGrid = input.roadCoordinates / .008f;
            const float ledFootprint = max(fwidth(ledGrid.x), fwidth(ledGrid.y));
            const float2 ledCell = abs(frac(ledGrid) - .5f);
            const float ledDots = 1.0f - smoothstep(.28f, .47f, max(ledCell.x, ledCell.y));
            const float ledCoverage = lerp(ledDots, .72f, saturate(ledFootprint));
            lit += input.color.rgb * lerp(.38f, .62f, nightFactor) * ledCoverage;
        }
        if (input.traffic == 29U && stationSurface == station_material_led_matrix &&
                (input.assetMaterial & (1U << 16U)) != 0U) {
            // Cell-aligned merged glyph spans carry panel-cell UVs. Dark gaps
            // replace the solid stroke, not merely an additive dot overlay.
            const float coverage=station_led_cell_coverage(input.roadCoordinates.x,
                input.roadCoordinates.y,fwidth(input.roadCoordinates.x),fwidth(input.roadCoordinates.y));
            lit=lerp(float3(.006f,.010f,.016f),
                input.color.rgb*lerp(.85f,1.15f,nightFactor),coverage);
        }
        if (input.traffic == 29U && nightFactor > 0.01f) {
            // Station lighting is deliberately component-scoped. Platform
            // strips, occupied glazing and civic signage carry distinct
            // station-surface values; ordinary concrete, roofs and supports
            // remain moonlit instead of making the entire station glow.
            if (stationSurface == 5U) {
                lit += float3(1.00f, 0.78f, 0.46f) * nightFactor * 0.88f * lerp(1.0f,1.4f,eveningLightWeight());
            } else if (stationSurface == 6U) {
                const float paneHeight = saturate(input.roadCoordinates.y);
                const float roomLight = lerp(0.20f, 0.85f,
                    smoothstep(0.08f, 0.76f, paneHeight));
                const float ceilingLight = smoothstep(0.82f, 0.86f, paneHeight) *
                    (1.0f - smoothstep(0.89f, 0.93f, paneHeight));
                lit += float3(1.00f, 0.80f, 0.56f) * nightFactor *
                    (roomLight * 0.30f + ceilingLight * 0.12f) *
                    lerp(0.60f,1.0f,float((input.assetMaterial >> 8U) & 255U)/255.0f);
            } else if (stationSurface == 7U) {
                lit += float3(0.08f, 0.52f, 1.00f) * nightFactor * 0.72f;
            } else if (stationSurface == 8U) {
                lit += input.color.rgb * nightFactor * 0.55f;
            }
            if(is_station_fixture_bounce(input.traffic,input.roadProfile,input.roadFlags,input.assetMaterial)) {
                const float bounce=clamp(input.materialTint.a-1.0f,0.0f,.18f);
                lit+=stationSurfaceAlbedo*float3(1.0f,.88f,.70f)*bounce*nightFactor;
            }
            if ((input.assetMaterial & (1U << 29U)) != 0U) {
                // Pools are evaluated on the existing civil surface. They do
                // not need a second translucent slab and therefore leave no
                // daytime footprint or rail-adjacent material seam.
                float pool = 0.0f;
                if (stationSurface == 1U || stationSurface == station_material_asphalt) {
                    const float platformLength = float(input.roadFlags & 65535U) * .01f;
                    const uint layoutMode = (input.roadFlags >> 24U) & 3U;
                    if (platformLength > 0.0f && normal.y > .5f)
                        pool = station_platform_light_pool(input.roadCoordinates.y - platformLength * .5f,
                            input.roadCoordinates.x, platformLength, layoutMode);
                } else if (stationSurface == 2U) {
                    const float2 entranceDelta = float2(
                        (input.roadCoordinates.y - 10.5f) / 3.3f,
                        (input.roadCoordinates.x + 6.4f) / 2.45f);
                    pool = 1.0f - smoothstep(0.20f, 1.0f, length(entranceDelta));
                }
                lit += stationSurfaceAlbedo * float3(1.0f,.88f,.70f) *
                    saturate(pool) * nightFactor * .34f * lerp(1.0f,1.4f,eveningLightWeight());
            }
        }
        // Authored vehicle materials remain physical during ordinary play.
        // Paint, glass and rubber must not collapse to the same diffuse
        // treatment when a player disables the Cinematic presentation preset.
        const bool physicalTrain = input.traffic == 31U;
        if (physicalTrain || (input.traffic == 50U &&
                (input.roadFlags & (1U << 8U)) != 0U)) {
            const bool mtpx = physicalTrain && (input.assetMaterial & 0x80000000U) != 0U;
            float3 paint = input.color.rgb;
            if (mtpx && (input.authoredTextureId & 0x000fffffU) != 0U) {
                const float4 texel = sampleAuthoredTextureBindingBias(input.authoredTextureBinding,
                    input.roadCoordinates, .0f);
                clip(texel.a - float((input.assetMaterial >> 8U) & 255U) / 255.0f);
                paint *= texel.rgb;
            }
            const uint material = vehicle_material_from(input.roadFlags);
            const bool glass = material == vehicle_material_glass;
            const bool metal = material == vehicle_material_metal;
            const bool satinMetal = material == vehicle_material_satin_metal;
            const float roughness = mtpx ? max(.04f, float(input.assetMaterial & 255U) / 255.0f) :
                physicalTrain && metal ? .38f : vehicle_material_roughness(material);
            const float3 view = normalize(cameraEyeRelative-input.cameraRelativePosition);
            const float3 diffuse = metal ? float3(0,0,0) : paint * (satinMetal ? .65f : 1.0f);
            lit=diffuse*cinemaAmbient(normal,daylight, nightFactor * nightAmbientScale(),wetness)*sceneIndirectScale()+
                cinemaDirect(diffuse,normal,view,normalize(sunDirection),
                    roughness,vehicle_material_f0(material))*sunColor*3.5f*daylight*shadow;
            if (satinMetal) {
                // Coated aluminium cargo panels spread the sky response over
                // a broad lobe instead of reflecting like chrome trim.
                lit += roughVehiclePaintEnvironment(reflect(-view,normal),
                    normalize(sunDirection),sunColor,daylight,wetness,roughness) *
                    input.color.rgb * .70f;
            }
            if (physicalTrain && !metal && !glass) {
                // Diffuse sky/ground fill keeps the ivory cab surround from
                // reading darker than stainless on the shaded face. The
                // dielectric still receives directional shadows and no
                // daytime fill survives after sunset.
                const float3 indirect=lerp(float3(.075f,.080f,.080f),
                    float3(.16f,.18f,.20f),saturate(normal.y*.5f+.5f));
                lit+=diffuse*indirect*daylight;
            }
            if (material == vehicle_material_paint || metal) {
                // Broad sky highlights survive on dark paint; tyres and
                // plastic never acquire clear-coat just because they are bright.
                const float grazing=pow(1-saturate(abs(dot(normal,view))),5);
                if (is_vehicle_clearcoat(input.traffic,input.roadFlags)) {
                    const float3 reflected=reflect(-view,normal);
                    const float3 sun=normalize(sunDirection);
                    const float3 broadEnvironment=roughVehiclePaintEnvironment(reflected,
                        sun,sunColor,daylight,wetness,roughness)*2.25f;
                    const float3 coatEnvironment=lerp(cinemaGlazingEnvironment(reflected,
                        sun,sunColor,daylight,wetness)*2.25f,broadEnvironment,.55f);
                    // The neutral dielectric layer leaves the pigment visible.
                    // Its Fresnel loss also attenuates the base contribution;
                    // white paint never acquires the metal's mirror response.
                    const float coatCoverage=.86f;
                    const float coatFresnel=.04f+.96f*grazing;
                    const float baseTransmission=1.f-coatCoverage*coatFresnel;
                    // The opaque pigment scatters broad sky and ground bounce
                    // below its coat. Keep shaded white panels readable without
                    // a colour-independent floor on black paint or at night.
                    const float skyAccess=saturate(normal.y*.5f+.5f);
                    const float3 pigmentBounce=lerp(float3(.15f,.145f,.13f),
                        float3(.35f,.365f,.38f),skyAccess);
                    lit+=diffuse*pigmentBounce*daylight;
                    lit=(lit+broadEnvironment*(.04f+.50f*grazing)*.60f)*baseTransmission;
                    lit+=coatEnvironment*coatFresnel*coatCoverage;
                    lit+=cinemaDirect(float3(0,0,0),normal,view,sun,.19f,.04f)*
                        sunColor*3.5f*daylight*shadow*coatCoverage;
                } else {
                    const float reflection=metal ? (physicalTrain ? .85f : .50f) : .025f+.12f*grazing;
                    lit+=cinemaGlazingEnvironment(reflect(-view,normal),normalize(sunDirection),
                        sunColor,daylight,wetness)*reflection*(metal ? input.color.rgb : float3(1,1,1));
                }
                if (physicalTrain && metal) {
                    // Brushed stainless integrates a broad sky/ground lobe.
                    // A mirror-only environment left vertical silver panels
                    // almost black between narrow direct highlights. This is
                    // indirect reflection, not an emissive floor or diffuse
                    // metal. At night retain the same cool sky illumination
                    // that also lights dielectric paint in cinemaAmbient.
                    const float3 broadEnvironment=lerp(float3(.14f,.13f,.12f),
                        float3(.35f,.39f,.43f),saturate(normal.y*.5f+.5f));
                    const float3 nightEnvironment=float3(.045f,.055f,.072f)*
                        lerp(.35f,1.f,saturate(normal.y*.5f+.5f));
                    lit+=input.color.rgb*(broadEnvironment*daylight+
                        nightEnvironment*nightFactor)*.72f;
                    reflectionGuide=.18f;
                }
            }
            if (glass) {
                const float fresnel=.18f+.70f*pow(1-saturate(abs(dot(normal,view))),5);
                // Tinted glass absorbs diffuse body paint; the environment
                // supplies the broad highlight instead of blue plastic.
                lit*=.20f;
                lit+=cinemaGlazingEnvironment(reflect(-view,normal),normalize(sunDirection),
                    sunColor,daylight,wetness)*fresnel;
                if(input.color.a>=.999f)
                    reflectionGuide=physicalTrain && stationSurface==6U ? .62f : .35f;
                if (physicalTrain && (stationSurface==1U || stationSurface==5U ||
                    stationSurface==6U)) {
                    const bool frontCab=stationSurface==6U;
                    const bool cab=stationSurface==5U || frontCab;
                    const float2 uv=saturate(input.roadCoordinates);
                    const float3 reflected=reflect(-view,normal);
                    const float grazing=pow(1-saturate(abs(dot(normal,view))),5);
                    const float3 environment=cinemaGlazingEnvironment(reflected,
                        normalize(sunDirection),sunColor,daylight,wetness);
                    // Laminated train glass has a restrained blue-green tint,
                    // a broad sky reflection and a dark interior behind it.
                    // Pane UVs provide an inset edge, not world-space decals.
                    const float edge=min(min(uv.x,1-uv.x),min(uv.y,1-uv.y));
                    const float seal=smoothstep(.002f,.022f,edge);
                    const float transmission=lerp(.30f,1.f,smoothstep(.04f,.45f,uv.y));
                    const float3 interior= cab ? float3(.007f,.019f,.021f) : float3(.016f,.030f,.027f);
                    const float3 glassTint=lerp(float3(.13f,.20f,.23f),
                        float3(.24f,.38f,.47f),smoothstep(.08f,.94f,uv.y));
                    if(frontCab) {
                        // The cab is a deep space behind a sloped laminated
                        // windscreen. A broad sky band and a dashboard sill
                        // make the glass readable without a flat emissive fill.
                        const float upper=smoothstep(.20f,.93f,uv.y);
                        const float3 skyBand=lerp(float3(.15f,.23f,.27f),
                            float3(.27f,.39f,.48f),upper)*daylight;
                        const float3 reflection=lerp(environment,skyBand,.65f*upper);
                        const float dashboardEdge=.225f+.025f*cos((uv.x-.5f)*3.14159f);
                        const float dashboard=1.f-smoothstep(dashboardEdge-.025f,
                            dashboardEdge+.025f,uv.y);
                        const float3 cabin=lerp(float3(.021f,.038f,.045f),
                            float3(.045f,.056f,.061f),dashboard)*daylight;
                        const float sweep=exp(-pow((uv.y-(.73f-.22f*(uv.x-.5f)))/.095f,2.f))*
                            .075f*daylight;
                        const float depth=lerp(.38f,1.f,smoothstep(.12f,.82f,uv.y));
                        lit=(reflection*glassTint*.82f*(1.f+.45f*grazing)+cabin+
                            sweep*float3(.72f,.88f,1.f))*depth*lerp(.48f,1.f,seal);
                    } else {
                        lit=(environment*glassTint*(cab?.56f:.48f)*(1+.45f*grazing)+
                            interior*daylight*transmission)*lerp(.45f,1.f,seal);
                        if(cab) lit*=lerp(.26f,1.f,smoothstep(.12f,.84f,uv.y));
                    }
                }
                if (is_vehicle_clear_glazing(input.traffic,input.roadFlags)) {
                    // Single authored pane, real opaque seats/dashboard behind
                    // it. Front-on transmission dominates; grazing angles
                    // reflect the sky. Alpha in the mesh remains actor fade.
                    const float facing=saturate(abs(dot(normal,view)));
                    const float grazing=pow(1-facing,5);
                    // Dark green automotive laminate transmits the real cabin,
                    // with increasing optical path length at oblique angles.
                    // A second pane across the car compounds this absorption.
                    const float reflectance=.075f+.905f*grazing;
                    const float absorption=.62f+.16f*(1-facing)*(1-facing);
                    const float opacity=reflectance+(1-reflectance)*absorption;
                    const float3 environment=cinemaGlazingEnvironment(reflect(-view,normal),
                        normalize(sunDirection),sunColor,daylight,wetness)*float3(.68f,.84f,.66f);
                    // Absorptive tint scatters very little moonlight. Giving
                    // it the cabin's full night diffuse fill makes green panes
                    // look lit from within even when the car is unoccupied.
                    const float3 tint=input.color.rgb*cinemaAmbient(normal,daylight,
                        nightFactor*nightAmbientScale()*.08f,wetness);
                    // Straight-alpha output: the blend stage supplies the
                    // actual cabin radiance already present in the HDR target.
                    lit=(environment*reflectance+tint*(1-reflectance)*absorption)/opacity;
                    input.color.a*=opacity;
                    reflectionGuide=0;
                }
            }
            if (mtpx)
                lit += paint * (float((input.assetMaterial >> 16U) & 255U) / 64.0f) *
                    lerp(.55f, 1.0f, nightFactor);
        }
        if (input.traffic == 31U) {
            // Emission is added AFTER the material BRDF, never overwritten by
            // stainless/glass evaluation. Head and tail surfaces stay distinct.
            if (stationSurface == 1U) {
                const float paneY=saturate(input.roadCoordinates.y);
                const float cabin=lerp(.035f,.085f,smoothstep(.15f,.65f,paneY));
                lit += float3(.84f,.91f,.85f) * nightFactor * cabin;
            } else if (stationSurface == 2U) {
                lit += float3(1.00f, 0.92f, 0.72f) * lerp(.65f, 1.55f, nightFactor);
            } else if (stationSurface == 3U) {
                lit += float3(1.00f, 0.03f, 0.015f) * lerp(.45f, 1.20f, nightFactor);
            }
        }
        if (input.traffic == 31U && stationSurface == 4U &&
                (input.assetMaterial & (1U << 16U)) != 0U) {
            // Dedicated full-colour LED lettering. Metre-space coordinates
            // stay attached to the car; subpixel dots blend to their mean
            // instead of crawling or disappearing as the train recedes.
            const float2 grid=input.roadCoordinates/.010f;
            const float footprint=max(fwidth(grid.x),fwidth(grid.y));
            const float2 cell=abs(frac(grid)-.5f);
            const float dotCoverage=1-smoothstep(.28f,.46f,max(cell.x,cell.y));
            const float resolved=1-smoothstep(.35f,1.15f,footprint);
            const float led=lerp(.82f,.34f+.66f*dotCoverage,resolved);
            lit=input.color.rgb*led*lerp(1.35f,.90f,nightFactor);
        }
        if (input.traffic == 50U && nightFactor > 0.01f) {
            // Vehicle and pedestrian representatives keep their authored
            // paint, but carry the parent road's lamp field in otherwise
            // unused metadata. This lets the same inexpensive pools that
            // illuminate asphalt reach moving bodies without allocating a
            // shadow-casting light for every pole.
            const uint activityProfile = input.roadFlags & 7U;
            const float activityLamp = streetLampPool(input, activityProfile);
            const float lampDiffuse=is_vehicle_clear_glazing(input.traffic,input.roadFlags) ? .08f : 1.f;
            lit += streetLampDiffuse(input.color.rgb, normal, activityLamp, activityProfile)*lampDiffuse;
        }
    }
    if (input.traffic == 51U || input.traffic == 52U) {
        // At district distance individual cars cross-fade into a restrained
        // analytical traffic ribbon.  It is deliberately self-lit at night:
        // this represents the aggregate stream of head/tail lights, not road
        // paint, and remains legible without thousands of tiny vehicle meshes.
        const float pulse = input.traffic == 52U ? 1.0f : 0.72f + 0.28f *
            (sin(input.roadCoordinates.y * 0.22f) * 0.5f + 0.5f);
        const bool physicalLens = input.traffic == 52U && (input.roadFlags & (1U << 8U)) != 0U;
        lit = input.color.rgb * lerp(physicalLens ? .85f : .22f, 1.18f * pulse, nightFactor);
    }
    if (input.traffic == 53U) {
        // National showcase lights are kilometre-scale aggregate city glow,
        // not geometry pretending to be individual buildings. A soft alpha
        // footprint keeps the same mesh useful from 1080p through 4K.
        const float radius = length(input.roadCoordinates);
        const float glow = 1.0f - smoothstep(0.16f, 1.18f, radius);
        clip(glow - 0.004f);
        const float3 nightGlow = input.color.rgb * glow * glow *
            (0.08f + nightFactor * 1.34f);
        return float4(nightGlow, input.color.a * glow);
    }
    const bool pvStructure = input.traffic >= 60U && input.traffic <= 68U;
    const bool pvLandscape = input.traffic == 69U;
    if (pvStructure) lit = pvBuildingMaterial(input);
    if (pvLandscape) {
        const float grain = frac(sin(dot(floor(input.worldPosition.xz * .022f),
            float2(12.9898f, 78.233f))) * 43758.5453f);
        lit = input.color.rgb * lerp(.96f, 1.04f, grain);
    }
    const bool overviewStructure = input.traffic >= 42U && input.traffic <= 46U;
    const bool overviewTransport = input.traffic >= 47U && input.traffic <= 49U;
    if (overviewStructure) {
        const float roofVariation = (float(hash_u32(input.assetMaterial) & 255U) / 255.0f - 0.5f) * 0.16f;
        lit *= 1.0f + roofVariation;
        const float3 faceNormal = surfaceNormal(input);
        if (abs(faceNormal.y) < 0.45f) {
            const float facadeAxis = dot(input.worldPosition.xz,
                normalize(float2(-faceNormal.z, faceNormal.x)));
            const float2 windowTile = frac(float2(facadeAxis / 3.7f,
                input.worldPosition.y / 3.35f));
            const float horizontal = smoothstep(.13f, .19f, windowTile.x) *
                (1.0f - smoothstep(.78f, .84f, windowTile.x));
            const float vertical = smoothstep(.15f, .22f, windowTile.y) *
                (1.0f - smoothstep(.71f, .78f, windowTile.y));
            const float windowAmount = horizontal * vertical *
                (1.0f - smoothstep(320.0f, 1300.0f, cameraWorldHeight));
            const float3 glass = input.traffic == 42U ? float3(.15f, .22f, .27f) :
                float3(.11f, .18f, .23f);
            lit = lerp(lit, glass, windowAmount * .72f);
        }
    }
    if (!waterSurface && input.traffic != 254U &&
        (input.roadProfile != 0U || input.traffic == 40U || input.traffic == 41U ||
            overviewStructure || overviewTransport || pvLandscape)) {
        float3 normal = surfaceNormal(input);
        float roadSnow = 0.0f;
        float winterSlush = 0.0f;
        if (debugMode == 0U && input.traffic != 41U && input.traffic != 255U &&
            !(input.traffic >= 1U && input.traffic <= 5U)) {
            const float cover = snowOnSurface(input.worldPosition, normal);
            if (cover > .001f) {
                const uint element = (input.roadFlags >> 8U) & 255U;
                const bool junction = (input.roadFlags & 1U) != 0U;
                const bool carriageway = (input.roadProfile != 0U && element == 0U) ||
                    input.traffic == 47U;
                const float wear = input.roadSnowWear;
                const float laneWidth = input.materialTint.g;
                const bool lane = carriageway && !junction && input.materialTint.b >= 1.0f;
                const float edgeBreakup = snowMicroRelief(input.worldPosition.xz, .83f);
                const float tyreOffset = min(.76f, laneWidth * .27f);
                const float across = abs(input.materialTint.r);
                const float tyreDistance = abs(across - tyreOffset) + edgeBreakup * .14f;
                const float aa = max(.035f, fwidth(input.materialTint.r) * .65f);
                const float rut = (1.0f - smoothstep(.07f - aa, .25f + aa, tyreDistance)) *
                    (1.0f - smoothstep(.21f, .9f, aa));
                // The visual plough pass favours through routes. Local
                // streets depend on their own directional traffic instead.
                const float priority = input.roadProfile >= 4U ? .95f :
                    input.roadProfile == 3U ? .82f : input.roadProfile == 2U ? .40f : 0.0f;
                const float clearing = carriageway ? max(
                    smoothstep(.30f, .90f, wear) * lerp(.99f, .87f, snowTuning.y),
                    priority * lerp(.97f, .77f, snowTuning.y)) : 0.0f;
                const float shoulders = lane ? smoothstep(.80f, 1.0f,
                    across * 2.0f / max(.5f, laneWidth) + edgeBreakup * .15f) *
                    smoothstep(.36f, .76f, abs(input.roadCoordinates.x)) : 0.0f;
                const float cut = max(clearing * (1.0f - shoulders * .31f),
                    saturate(wear * 1.38f) * (lane ? rut : .25f));
                const float retention = carriageway ? (junction ? .79f : .95f) : 1.08f;
                const float snow = snowPatchCoverage(cover * retention,
                    input.worldPosition, carriageway ? 1.75f : 1.6f);
                roadSnow = snow * (1.0f - cut);
                winterSlush = carriageway ? snow * cut : 0.0f;
                const float grit = (carriageway ? .14f * wear : .035f) *
                    (1.0f - snowTuning.y * .46f);
                const float3 snowColor = lerp(float3(.79f, .84f, .89f),
                    float3(.46f, .43f, .39f), grit);
                lit = lerp(lit, snowColor * (1.0f + edgeBreakup * .19f), roadSnow);
                normal = cinemaBump(normal, input.cameraRelativePosition,
                    edgeBreakup + shoulders * clearing * .50f, roadSnow * .045f);
            }
        }
        const float rainRoadDistance = length(cameraEyeRelative-input.cameraRelativePosition);
        const float rainRoadFade = (1.0f-smoothstep(35.0f,RAIN_PUDDLE_DISTANCE,rainRoadDistance))*
            smoothstep(.45f,.85f,gpuWorkTuning.z);
        const float rainRippleFootprint = max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
        float rainPuddle = 0.0f;
        if (wetness > .001f && roadSnow < .5f && roadWeatheringAsphalt(input)) {
            const float patch = cinemaNoise(input.worldPosition.xz*.24f+31.0f);
            const float wheelOffset = min(.76f,max(.5f,input.materialTint.g)*.27f);
            const float wheel = input.materialTint.b >= 1.0f && (input.roadFlags & 1U) == 0U ?
                1.0f-smoothstep(.08f,.28f,abs(abs(input.materialTint.r)-wheelOffset)) : 0.0f;
            rainPuddle = wetness*(1.0f-roadSnow)*rainRoadFade*smoothstep(.86f,.97f,normal.y)*
                smoothstep(.51f,.72f,patch+wheel*.16f);
            lit *= 1.0f-wetness*(.08f+.08f*patch);
        }
        const float3 roadAlbedo = lit;
        float asphaltNormalLength=1.0f;
        float asphaltNormalStrength=0.0f;
        if (materialTuning.w <= 1.0f && materialTuning.y > 0.0f &&
            input.roadProfile != 0U && input.traffic == 0U && normal.y > .7f) {
            const float2 asphaltUv=input.worldPosition.xz/3.6f;
            const float4 detail=roadNormalMap.Sample(roadTextureSampler,asphaltUv);
            const float2 mapped=detail.xy*2.0f-1.0f;
            asphaltNormalStrength=.32f*materialTuning.y;
            if (cinemaEnabled() && materialResponse.y > .001f) {
                const float footprint=max(length(ddx(asphaltUv)),length(ddy(asphaltUv)));
                asphaltNormalStrength*=1.0f-smoothstep(.06f,.24f,footprint);
                asphaltNormalLength=detail.a;
            }
            normal=normalize(normal+float3(mapped.x,0.0f,mapped.y)*asphaltNormalStrength);
        }
        const float3 roadSun = normalize(sunDirection);
        const float shadow = directionalShadowFactor(input.worldPosition, normal);
        const float ndotl = saturate(dot(normal, roadSun));
        const float sunVisibility=shadow*cinemaCloudShadow(input.worldPosition,
            roadSun,waterTuning.w,vegetationTuning.w,wetness);
        const uint elementType = (input.roadFlags >> 8U) & 0xffU;
        float roughness = elementType == 0U ? 0.82f :
            (elementType == 1U ? 0.90f : (elementType == 2U ? 0.88f : 0.92f));
        const float roadWetness = max(wetness * (1.0f - roadSnow * .92f), winterSlush * .72f);
        const uint roadFurnitureMask = (1U << 26U) | (1U << 27U) | (1U << 28U) |
            (1U << 29U) | (1U << 30U) | (1U << 31U);
        const bool ordinaryRoadMaterial = input.roadProfile != 0U && input.traffic == 0U &&
            !overviewStructure && !overviewTransport &&
            (input.roadFlags & roadFurnitureMask) == 0U;
        // Leave a distinct opaque HDR range for wet pavement. Both a
        // junction and its sweep feed the same world-space lamp highlights.
        if (ordinaryRoadMaterial && elementType <= 2U && normal.y > .55f &&
            input.color.a >= .999f && roadWetness > .04f)
            reflectionGuide = wetRoadReflectionGuide(roadWetness);
        roughness = lerp(roughness, .83f, roadSnow);
        roughness = clamp(lerp(roughness, max(0.24f, roughness * 0.44f), roadWetness) *
            materialTuning.x, .12f, .96f);
        roughness = lerp(roughness,RAIN_PUDDLE_ROUGHNESS,rainPuddle);
        float roadF0;
        roughness = roadWeatheringRoughness(input, roughness, roadWetness, roadSnow, roadF0);
        if (asphaltNormalLength<1.0f)
            roughness=cinemaFilteredRoughness(roughness,asphaltNormalLength,
                asphaltNormalStrength*saturate(materialResponse.y));
        const float cinematicDaylightBlend = (cinemaEnabled() && ordinaryRoadMaterial) ?
            smoothstep(0.08f, 0.72f, daylight) : 0.0f;
        [branch] if (cinematicDaylightBlend < .999f) {
            const float hemi = saturate(normal.y * 0.5f + 0.5f);
            const float3 moonDirection = normalize(float3(-sunDirection.x,
                max(0.32f, sunDirection.y), -sunDirection.z));
            const float moonNdotl = saturate(dot(normal, moonDirection));
            const float3 moonColor = sceneMoonIrradiance();
            // Street lamps should read against a dim night road. The old .20/.22/.28
            // ambient floor made unlit asphalt nearly as bright as lamp pools.
            const float3 roadAmbient = lerp(
                float3(0.13f, 0.145f, 0.17f) * nightAmbientScale(),
                sceneAmbientColor(), daylight);
            const float3 lighting = roadAmbient * (0.86f + hemi * 0.34f) * shadowIndirectScale(shadow,roadWetness) +
                moonColor * moonNdotl * 0.16f +
                sunColor * ((ndotl * 0.58f + .30f * saturate(normal.y) * eveningLightWeight()) * sunVisibility * daylight);
            lit *= lighting;
            // Exact fragment-to-eye ray; the former fixed +Y view ignored the camera.
            const float3 roadView = normalize(cameraEyeRelative - input.cameraRelativePosition);
            const float roadSpec = cinemaSpecularLobe(normal, roadView, roadSun, roughness, roadF0);
            const float roadMoonSpec = cinemaSpecularLobe(normal, roadView,
                moonDirection, roughness, roadF0);
            lit *= 1.0f - roadWetness * (elementType <= 2U ? 0.18f : 0.08f);
            lit = saturate(lit + roadSpec * lerp(1.0f, 1.8f, roadWetness) * sunColor * daylight * sunVisibility +
                roadMoonSpec * 0.36f * moonColor);
        }
        [branch] if (cinematicDaylightBlend > 0.0f) {
            // Share the same daylight energy units and shadow visibility as
            // cinematic terrain/buildings.  Blend from the established night
            // baseline through twilight; local lamps are added unchanged below.
            const float3 viewToEye = normalize(cameraEyeRelative - input.cameraRelativePosition);
            const float aggregate=dot(roadAlbedo,float3(.2126f,.7152f,.0722f));
            const float3 materialNormal=normal;
            const float3 roadEnv = cinemaSurfaceEnvironment(materialNormal, viewToEye,
                normalize(sunDirection), sunColor, daylight, roadWetness,
                lerp(roughness, 0.58f, 0.35f * roadWetness), min(.038f, roadF0));
            const float3 roadDirect=maintenance_cover_element(elementType) ?
                cinemaBareMetal(roadAlbedo,materialNormal,viewToEye,
                    normalize(sunDirection),.65f,sunColor,daylight,nightFactor,roadWetness,shadow) :
                roadAlbedo * sunColor * (.30f * saturate(materialNormal.y) * eveningLightWeight() * daylight * sunVisibility) +
                roadAlbedo * cinemaAmbient(materialNormal, daylight, nightFactor * nightAmbientScale(), roadWetness)*sceneIndirectScale()*shadowIndirectScale(shadow,roadWetness)+
                cinemaDirect(roadAlbedo,materialNormal,viewToEye,normalize(sunDirection),
                    roughness,min(.038f,roadF0))*sunColor*3.5f*(1-roadWetness*.68f)*daylight * sunVisibility +
                roadEnv * (0.42f + 0.58f * shadow);
            const float3 cinematicRoad =
                roadDirect;
            lit = lerp(lit, cinematicRoad, cinematicDaylightBlend);
        }
        if (rainPuddle > .001f) {
            const float3 view = normalize(cameraEyeRelative-input.cameraRelativePosition);
            const float fresnel = .04f+.96f*pow(1.0f-saturate(dot(normal,view)),5.0f);
            const float3 reflected = cinemaGlazingEnvironment(reflect(-view,normal),roadSun,
                sunColor,daylight,wetness);
            const float2 rippleCell = input.worldPosition.xz*1.4f;
            const float phase = frac(waterAnimationTime*.8f+cinemaNoise(floor(rippleCell)+7.0f));
            const float radius = length(frac(rippleCell)-.5f);
            const float ring = (1.0f-smoothstep(.025f,.07f,abs(radius-phase*.65f)))*(1.0f-phase);
            lit = lerp(lit,reflected,rainPuddle*(.10f+.55f*fresnel));
            lit += reflected*ring*rainPuddle*RAIN_RIPPLE_STRENGTH*
                (1.0f-smoothstep(.08f,.35f,rainRippleFootprint));
        }
        const bool signalLamp = junctionSignalLamp(input) ? junctionSignalActive(input) :
            ((input.roadFlags & (1U << 30U)) != 0U &&
            (elementType == 6U || elementType == 7U || elementType == 10U));
        const bool streetLamp = (input.roadFlags & (1U << 29U)) != 0U;
        if (signalLamp) lit = max(lit, roadMaterial(input) * (0.72f + nightFactor * 0.55f));
        if (streetLamp) lit += saturate(input.materialTint.rgb) * nightFactor * 2.40f;

        const bool lampLitRoadSurface = (input.roadFlags & roadFurnitureMask) == 0U &&
            (input.roadFlags & 1U) == 0U &&
            (elementType <= 1U || maintenance_cover_element(elementType) || elementType == 17U) &&
            (input.assetMaterial & 0x80000000U) != 0U;
        if (lampLitRoadSurface && nightFactor > 0.01f) {
            const float lightPool = streetLampPool(input, input.roadProfile);
            // Main roads use neutral LED; local streets retain a warmer
            // neighbourhood character. Match visible heads and local pools.
            lit += streetLampDiffuse(roadAlbedo, normal, lightPool, input.roadProfile) * 1.15f;
            lit += streetLampColour(input.roadProfile)*lightPool*rainPuddle*nightFactor*.24f;
            // From aerial distance the diffuse pool covers less than a pixel.
            // Preserve its integrated radiance as a restrained coloured point so
            // the street network does not vanish between local and overview LODs.
            const float aerialLamp = smoothstep(360.0f, 1200.0f,
                cameraWorldHeight);
            lit += streetLampColour(input.roadProfile) * lightPool *
                aerialLamp * nightFactor * 0.22f;
        }
        if (overviewStructure && nightFactor > 0.01f) {
            // Overview boxes represent blocks, not luminous plaster. Restrict
            // the aggregate occupancy field to vertical faces and keep its
            // energy warm and below the roof albedo so zooming out preserves
            // a night skyline instead of turning the city into white cubes.
            const float facade = 1.0f - smoothstep(0.52f, 0.86f, abs(normal.y));
            const float occupied = water_hash01(input.worldPosition.xz,
                seedLo ^ seedHi ^ (input.traffic * 0x9e3779b9U), 18.0f);
            const float farDensity = nightDensity1.z;
            const float occupancyShift = (1.0f - farDensity) * 0.24f;
            const float windowField = smoothstep(0.52f + occupancyShift,
                0.80f + occupancyShift, occupied) * facade;
            const float3 cityLight = input.traffic == 44U ? float3(1.0f, 0.58f, 0.26f) :
                float3(1.0f, 0.76f, 0.44f);
            lit += cityLight * windowField * nightFactor * saturate(farDensity) * 0.28f;
        }
        if (input.traffic == 47U && nightFactor > 0.01f) {
            // Individual street lamps are deliberately absent from overview
            // geometry. A filtered world-space rhythm carries their pooled
            // light across that LOD boundary without thousands of tiny bulbs.
            const float roadLight = smoothstep(0.58f, 0.84f,
                water_hash01(input.worldPosition.xz, seedLo ^ seedHi ^ 0x51ed270bU, 54.0f));
            lit += float3(1.0f, 0.72f, 0.42f) * roadLight * nightFactor * 0.14f;
        }
    }
    // Facility basins are opaque authored geometry, not the terrain water pass:
    // their local coordinates describe the fixed boundary and an approximate bed.
    const uint facilityWaterKind = input.assetMaterial & 255U;
    const bool facilityWater = input.traffic == 254U && input.roadProfile == 0U &&
        (input.assetMaterial & 0xffffff00U) == 0x00070000U &&
        facilityWaterKind >= 1U && facilityWaterKind <= 4U;
    if (facilityWater) {
        const float2 local = input.roadCoordinates;
        const float2 p = input.worldPosition.xz;
        const float t = waterAnimationTime;
        const bool aerated = facilityWaterKind == 2U;
        const bool roundBasin = facilityWaterKind == 3U;
        const bool channel = facilityWaterKind == 4U;
        // Two crossing, animated wave trains approximate moving normal detail.
        const float phase1 = dot(p,float2(.72f,.41f)) + t*(channel ? 1.3f : .55f);
        const float phase2 = dot(p,float2(-.37f,1.05f)) - t*.39f;
        const float ripple = sin(phase1) + .55f*sin(phase2);
        float2 slope = float2(.72f,.41f)*cos(phase1) +
            .55f*float2(-.37f,1.05f)*cos(phase2);
        if (roundBasin) {
            const float radius = length(local);
            const float rings = radius*35.0f-t*.8f;
            slope += local/max(radius,.05f)*cos(rings)*.55f;
        }
        const float detailFade = 1.0f-smoothstep(.35f,2.0f,
            max(length(ddx(p)),length(ddy(p))));
        const float3 n = normalize(float3(-slope.x*(aerated?.15f:.07f)*detailFade,
            1.0f,-slope.y*(aerated?.15f:.07f)*detailFade));
        const bool perspective=dot(cameraRow3.xyz,cameraRow3.xyz)>.5f;
        const float3 view=perspective ? normalize(cameraEyeRelative-input.cameraRelativePosition) :
            -normalize(cameraRow2.xyz);
        const float fresnel=.035f+.45f*pow(1.0f-saturate(dot(n,view)),5.0f);
        const float edge = roundBasin ? length(local) : max(abs(local.x),abs(local.y));
        // Pale shallows at the walls suggest absorption and a submerged bed.
        const float shallow=smoothstep(.72f,1.0f,edge);
        float3 body=lerp(input.color.rgb*.72f,input.color.rgb*1.18f,shallow);
        body*=1.0f+ripple*.045f*detailFade;
        if (aerated) {
            const float foam=cinemaNoise(p*.75f+float2(t*.15f,-t*.10f));
            const float flecks=cinemaNoise(p*2.1f+float2(-t*.21f,t*.13f));
            body=lerp(body,float3(.66f,.67f,.53f),
                smoothstep(.53f,.74f,foam)*smoothstep(.43f,.68f,flecks)*.72f*detailFade);
        }
        if (channel) body*=1.0f+.08f*sin(local.x*22.0f-t*1.5f)*detailFade;
        const float shadow=directionalShadowFactor(input.worldPosition,n);
        const float illumination=.12f+daylight*(.36f+.46f*shadow);
        const float3 sky=lerp(float3(.045f,.055f,.075f),
            float3(.48f,.62f,.67f),daylight);
        lit=body*illumination+sky*fresnel*(.3f+.7f*shadow);
        lit+=sunColor*daylight*shadow*cinemaSpecularLobe(n,view,
            normalize(sunDirection),aerated?.35f:.20f,.04f)*.55f;
        // A restrained warm urban glow, without treating water as emissive.
        lit+=float3(.035f,.027f,.016f)*nightFactor*fresnel;
    }
    if (input.traffic == 254U && input.roadProfile == 0U &&
        !authoredAssetMaterial && !parcelGroundSurface && input.color.a >= .999f &&
        (input.assetMaterial & 0x10000000U) == 0U) {
        lit=shadeVegetationSurface(input,leafCardSample,wetness,lit);
    }

    const uint surfaceTextureId=input.authoredTextureId&0x000fffffU;
    [branch] if (is_building_surface_texture(surfaceTextureId))
        lit*=buildingSurfaceTextureMultiplier(input,surfaceTextureId);

    const bool dataOverlay =
        (input.assetMaterial & 0x10000000U) != 0U;
    const bool trafficOverlay = input.roadProfile != 0U &&
        input.traffic >= 1U && input.traffic <= 5U;
    if (dataOverlay) {
        // Use the stable camera-relative derivative path for small triangles
        // too; absolute coordinates and normalize(0) produced white speckles.
        const float3 normal = surfaceNormal(input);
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        const float ndotl = saturate(dot(normal, normalize(sunDirection)));
        // Retain the exact information-view hue while giving roofs and walls
        // enough value separation for the building silhouette to stay legible.
        lit *= 0.42f + hemi * 0.25f + ndotl * 0.40f;
        // Selection foliage retains its alpha-tested leaf mask. Its theme
        // colour is the overlay tint, not the atlas's ordinary green colour.
        if (leafSpray(input)) lit = input.color.rgb;
    }
    // Opt-in authored-material routing diagnostic. Cyan intensity carries the
    // actual linear-source pane mask; magenta is untextured analytic glazing,
    // orange is parcel ground, and neutral grey is other authored material.
    // Unclassified basic draws remain near-black to make mistaken routes clear.
    if (debugMode == 18U) {
        const float3 materialDiagnostic = parcelGroundSurface ? float3(.92f,.28f,.025f) :
            (authoredAssetMaterial && diagnosticWindowGraphic ?
                lerp(float3(.015f,.08f,.08f),float3(.02f,.86f,.92f),diagnosticPaneMask) :
            (authoredAssetMaterial && diagnosticAnalyticPane ? float3(.86f,.025f,.78f) :
            (authoredAssetMaterial ? float3(.22f,.22f,.22f) : float3(.012f,.012f,.012f))));
        return float4(materialDiagnostic,1.0f);
    }
    if (debugMode == 19U)
        return float4((diagnosticWindowGraphic || diagnosticAnalyticPane) ?
            diagnosticGlazingRadiance : float3(.008f,.008f,.008f),1.0f);
    if (debugMode == 0) {
        // Shared post-process atmosphere owns distance extinction.
    }
    const float informationViewStrength = informationViewStrengthValue();
    if (!dataOverlay && !trafficOverlay && informationViewStrength > 0.001f) {
        const float luminance = dot(lit, float3(0.299f, 0.587f, 0.114f));
        const float3 backdrop = informationViewStrength > 0.85f ?
            float3(0.20f,0.21f,0.22f) + luminance * 0.56f : luminance * float3(0.52f, 0.60f, 0.64f);
        lit = lerp(lit, backdrop, informationBackdropAmount(informationViewStrength));
    }
    if (informationRegionsEnabled != 0U &&
        ((informationDrawMode == 1U && (authoredAssetMaterial || parcelGroundSurface)) ||
         (informationDrawMode == 3U && overviewStructure))) {
        lit=applyInformationColor(lit,input.worldPosition,surfaceNormal(input),sunDirection,
            parcelGroundSurface,informationDrawMode==3U);
    }
    // Opaque HDR alpha above one is a reflection eligibility guide. Ordinary
    // alpha and all translucent draws retain their existing blend contract.
    if (debugMode == 0U) {
        const float flash = disasterExplosionLight(input.worldPosition.xz,
            input.worldPosition.y);
        lit += float3(1.0f, 0.63f, 0.28f) * flash * 2.2f;
        // The passing crest carries a short spray band across low-lying
        // streets. Its own surface remains the water pass above.
        if (!waterSurface && input.worldPosition.y < waterLevel + 2.0f) {
            const float spray = disasterWaveCrest(input.worldPosition.xz) *
                (1.0f - smoothstep(waterLevel - 0.5f,
                    waterLevel + 2.0f, input.worldPosition.y));
            lit = lerp(lit, float3(.34f, .48f, .51f), saturate(spray * .42f));
        }
    }
    return float4(lit,waterSurface && debugMode==0U ?
        (disasterExplosion.w>.5f ? 2.0f+cachedSkyContribution : 2.5f) :
        (reflectionGuide > 0.0f ? 1.0f+reflectionGuide : input.color.a));
}

// Wrap only building aerial entry points; the shared aerial shader and its
// depth/actor paths keep their existing coverage behaviour.
#define aerialAuthoredOpaquePS aerialAuthoredOpaqueBasePS
#define aerialAuthoredOpaqueLightPS aerialAuthoredOpaqueLightBasePS
#define aerialBuildingDetailPS aerialBuildingDetailBasePS
#include "aerial_authored.hlsli"
#undef aerialAuthoredOpaquePS
#undef aerialAuthoredOpaqueLightPS
#undef aerialBuildingDetailPS
float4 applyBuildingAerialWeather(PixelInput input,float4 color) {
    uint cls=(input.authoredTextureId>>22U)&15U;
    uint band=(input.authoredTextureId>>20U)&3U;
    uint tex=decode_authored_texture_id(input.roadFlags,input.assetMaterial,input.authoredTextureId);
    bool legacyExcluded=cls==0U && ((tex>=40U && tex<=43U) ||
        (tex>=46U && tex<=73U) || (tex>=78U && tex<=87U) ||
        (tex>=96U && tex<=121U));
    if (input.traffic==254U && input.roadProfile==0U && (input.roadFlags&0x80000000U)!=0U &&
        cls!=12U && cls!=13U && cls!=14U && !legacyExcluded && band>0U)
        color.rgb=buildingWeatherAerial(color.rgb,band);
    if (input.traffic==254U && band>=2U && (cls==7U || cls==8U)) color.rgb*=.32f;
    // The simplified aerial path still needs low-angle roof light and a
    // view-dependent edge; keep its original material texture and shadows.
    const float evening = eveningLightWeight();
    [branch] if (evening > 0.0f && daylight > 0.0f) {
        const float3 n = surfaceNormal(input);
        const float3 v = normalize(cameraEyeRelative-input.cameraRelativePosition);
        const float3 sun = normalize(sunDirection);
        const float rim = pow(1.0f-saturate(dot(n,v)),3.0f) * pow(saturate(dot(-v,sun)),2.0f);
        const float warm = (.30f*saturate(n.y)+.35f*rim)*evening*daylight*
            directionalShadowFactor(input.worldPosition,n);
        color.rgb += color.rgb*sunColor*warm;
    }
    return color;
}
float4 aerialAuthoredOpaquePS(PixelInput input) : SV_TARGET {
    return applyBuildingAerialWeather(input,aerialAuthoredOpaqueBasePS(input));
}
float4 aerialAuthoredOpaqueLightPS(PixelInput input) : SV_TARGET {
    return applyBuildingAerialWeather(input,aerialAuthoredOpaqueLightBasePS(input));
}
[earlydepthstencil]
float4 aerialAuthoredAfterPrepassPS(PixelInput input) : SV_TARGET {
#if METROPLEX_AUTHORED_LIGHT
    return aerialAuthoredOpaqueLightPS(input);
#else
    return aerialAuthoredOpaquePS(input);
#endif
}
float4 aerialBuildingDetailPS(PixelInput input) : SV_TARGET {
    return applyBuildingAerialWeather(input,aerialBuildingDetailBasePS(input));
}

// The generic mesh/rail path is opaque too: quality specimens and public
// parked cars use it instead of the compact road-actor pipeline.
float4 mainPS(PixelInput input) : SV_TARGET {
    prepareBakedLod(input,false);
    clip(is_vehicle_clear_glazing(input.traffic,input.roadFlags) ? -1.0f : 1.0f);
    return shadeSurface(input);
}
// Water pass entry. The generic entry can discard, which defers the depth
// test until after shading; water never clips, so test depth first.
[earlydepthstencil]
float4 waterPS(PixelInput input) : SV_TARGET {
    prepareBakedLod(input,false);
    return shadeSurface(input);
}

#include "overview_road.hlsli"

float4 foliageTransitionPS(PixelInput input) : SV_TARGET {
    // The current foliage PSO draws only prototypes with traffic 254 and
    // road profile 0. Preserve flags and material for authored bark vertices.
    input.traffic = 254U;
    input.roadProfile = 0U;
    clipFoliageLodTransition(input, cameraOriginXZ);
    return mainPS(input);
}

// The resident crown impostor has its own coverage and shares the leaf
// lighting path. This avoids the general building/road material dispatcher.
float4 foliageBillboardPS(PixelInput input) : SV_TARGET {
    input.traffic=254U;
    input.roadProfile=0U;
    input.roadFlags=0U;
    clipFoliageLodTransition(input,cameraOriginXZ);
    // prepareBakedLod(false) has this discard for its reserved ID. Resident
    // transition data never carries either of the forced-bake high bytes.
    if(input.vegetationData.x==0x42414b45U &&
        (input.vegetationData.y&0x00800000U)!=0U) discard;
    const float4 atlas = forestImpostorSample(input);
    clipForestImpostor(input,atlas.a);
    if(debugMode==18U) return float4(.012f,.012f,.012f,1.0f);
    if(debugMode==19U) return float4(.008f,.008f,.008f,1.0f);

    float3 lit=shadeVegetationSurface(input,atlas,weatherWetness(),input.color.rgb);
    const float informationViewStrength=informationViewStrengthValue();
    if(informationViewStrength>0.001f) {
        const float luminance=dot(lit,float3(.299f,.587f,.114f));
        const float3 backdrop=informationViewStrength>.85f ?
            float3(.20f,.21f,.22f)+luminance*.56f : luminance*float3(.52f,.60f,.64f);
        lit=lerp(lit,backdrop,informationBackdropAmount(informationViewStrength));
    }
    if(debugMode==0U) {
        const float flash=disasterExplosionLight(input.worldPosition.xz,input.worldPosition.y);
        lit+=float3(1.0f,.63f,.28f)*flash*2.2f;
        if(input.worldPosition.y<waterLevel+2.0f) {
            const float spray=disasterWaveCrest(input.worldPosition.xz)*
                (1.0f-smoothstep(waterLevel-.5f,waterLevel+2.0f,input.worldPosition.y));
            lit=lerp(lit,float3(.34f,.48f,.51f),saturate(spray*.42f));
        }
    }
    return float4(lit,input.color.a);
}

// Depth-only twin of foliageTransitionPS: the same cutout decisions in the same
// order, so the colour pass shades only the frontmost leaf of each pixel.
void foliagePrepassPS(PixelInput input) {
    input.traffic = 254U;
    input.roadProfile = 0U;
    clipFoliageLodTransition(input, cameraOriginXZ);
    if ((input.vegetationData.y & (1U<<15U))!=0U &&
        (input.assetMaterial & forestImpostorMaterial)!=0U) {
        clipForestImpostor(input,forestImpostorSample(input).a);
        return;
    }
    prepareBakedLod(input,false);
    clip(is_vehicle_clear_glazing(input.traffic,input.roadFlags) ? -1.0f : 1.0f);
    clipRetailOperation(input);
    clipSmallOptionalProp(input, cameraOriginXZ);
    if(leafSpray(input)) clip(leafSprayMask(input));
    if ((clipEnabled & 1U) != 0U &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
}

// Mixed overlay buffers are replayed through two explicit PSOs. Opaque
// surfaces keep HDR alpha > 1 as their reflection guide without blending it
// as opacity; genuine fades and smoke retain their physical alpha separately.
// Shared coverage evaluator for colour and depth-only authored draws. The
// prepass ignores the returned colour: DXC removes every calculation that does
// not feed clip/discard, including lighting and colour-only texture reads.
// Keep the complete material dispatch here so new cutouts cannot drift between
// passes (including baked LOD, retail, optional props and texture alpha).
float4 evaluateAuthoredOpaqueCoverage(PixelInput input) {
    clip(is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial) ? -1.0f : 1.0f);
    return mainPS(input);
}

float4 authoredOpaquePS(PixelInput input) : SV_TARGET {
    return evaluateAuthoredOpaqueCoverage(input);
}

[earlydepthstencil]
float4 authoredAfterPrepassPS(PixelInput input) : SV_TARGET {
    return evaluateAuthoredOpaqueCoverage(input);
}

float4 authoredOpaqueLightPS(PixelInput input) : SV_TARGET {
    return evaluateAuthoredOpaqueCoverage(input);
}

float4 opaqueOverlayPS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input) ? -1.0f : 1.0f);
    if (authoredPedestrian(input)) clipAuthoredPedestrianFade(input);
    float4 result=mainPS(input);
    if (authoredPedestrian(input)) result.a=1.0f;
    return result;
}

void buildingDetailPrepassPS(PixelInput input) {
    opaqueOverlayPS(input);
}

void aerialBuildingDetailPrepassPS(PixelInput input) {
    aerialBuildingDetailPS(input);
}

[earlydepthstencil]
float4 buildingDetailAfterPrepassPS(PixelInput input) : SV_TARGET {
    return opaqueOverlayPS(input);
}

[earlydepthstencil]
float4 aerialBuildingDetailAfterPrepassPS(PixelInput input) : SV_TARGET {
    return aerialBuildingDetailPS(input);
}

struct GlazingOutput {
    float4 source : SV_TARGET0;
    float4 transmission : SV_TARGET1;
};

GlazingOutput authoredGlazingPS(PixelInput input) {
    clip(trueOverlayTransparency(input) ? 1.0f : -1.0f);
    float4 result=shadeSurface(input);
    result.a=saturate(result.a);
    GlazingOutput output;
    output.source=float4(result.rgb*result.a,result.a);
    output.transmission=(1-result.a).xxxx;
    if(cinemaEnabled() && (uint(materialResponse.w+.5f)&4U)!=0U &&
        is_authored_clear_glazing(input.traffic,input.roadProfile,input.assetMaterial)) {
        const float3 normal=surfaceNormal(input);
        const float3 view=dot(cameraRow3.xyz,cameraRow3.xyz)<1.e-10f ?
            -normalize(cameraRow2.xyz) : normalize(cameraEyeRelative-input.cameraRelativePosition);
        const float cosine=saturate(abs(dot(normal,view)));
        const GlazingOptics optics=glazingOptics(cosine);
        const float f=clamp(optics.reflectance*clamp(lightingResponse.z,.5f,1.5f),.02f,.98f);
        const float3 t=saturate(pow(max(input.materialTint.rgb,.01f.xxx),
            optics.path)*clamp(lightingResponse.w,.5f,1.25f));
        output.transmission.rgb=(1-f)*t;
    }
    return output;
}

float4 transparentOverlayPS(PixelInput input) : SV_TARGET {
    clip(trueOverlayTransparency(input) ? 1.0f : -1.0f);
    float4 result=shadeSurface(input);
    result.a=saturate(result.a);
    return result;
}
