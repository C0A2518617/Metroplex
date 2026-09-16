#include "vehicle_material.h"

struct VertexInput {
    float3 position : POSITION;
    float4 vertexColor : COLOR0;
    float2 roadCoordinates : TEXCOORD0;
    uint roadProfile : ROAD_PROFILE;
    uint roadFlags : ROAD_FLAGS;
    uint assetMaterial : ASSET_MATERIAL;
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

cbuffer RoadTextureConstants : register(b1) { uint roadTextureSliceCount; };
Texture2DArray roadTextures : register(t0);
Texture2D<float> directionalShadow : register(t1);
Texture2D<float4> opaqueScene : register(t2);
Texture2D<float> opaqueDepth : register(t3);
SamplerState roadTextureSampler : register(s0);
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

cbuffer SceneLightConstants : register(b3) {
    float4 lightRow0;
    float4 lightRow1;
    float4 lightRow2;
    float4 lightRow3;
    float2 lightOriginXZ;
    float shadowEnabled;
    float shadowStrength;
    float3 sunDirection;
    float shadowTexelSize;
    float shadowQuality;
    float daylight;
    float nightFactor;
    float lightPadding0;
    float3 sunColor;
    float informationWeatherPacked;
};

float informationViewStrengthValue() { return fmod(informationWeatherPacked, 2.0f); }
float weatherWetness() { return fmod(floor(informationWeatherPacked * 0.5f + 0.0001f),2.0f); }
bool cinemaEnabled() { return informationWeatherPacked >= 4.0f; }
#include "cinematic.hlsli"

float3 sceneAmbientColor() {
    return lerp(float3(0.120f, 0.135f, 0.170f),
        float3(0.30f, 0.36f, 0.44f), daylight);
}

float3 metroFogColor() {
    return lerp(float3(0.025f, 0.040f, 0.085f),
        float3(0.16f, 0.22f, 0.28f), daylight);
}

float metroDistanceFog(float3 world_position) {
    const float far_view = smoothstep(2200.0f, 8500.0f, cameraWorldHeight);
    const float distance_xz = length(world_position.xz - cameraOriginXZ);
    const float fog_start = max(1.0f, cameraWorldHeight * 0.72f);
    const float fog_end = max(fog_start + 1.0f, cameraWorldHeight * 2.35f);
    return far_view * smoothstep(fog_start, fog_end, distance_xz);
}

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

PixelInput main(VertexInput input) {
    PixelInput output;
    const bool smoke=input.assetMaterial==0x534d4b45U;
    float smokeOpacity=0;
    if(smoke) {
        const float age=frac(waterAnimationTime/5.0f+float(input.roadProfile&65535U)/65536.0f);
        const float radius=.16f+age*.95f;
        // Keep newborn particles at the outlet until they become visible.
        // A linear rise plus a long birth fade left a detached plume above it.
        const float rise=age*age;
        input.position+=float3(rise*2.0f+sin(age*8.0f+input.roadProfile)*rise*.18f,
            rise*5.0f,rise*.7f);
        input.position+=normalize(cameraRow0.xyz)*input.roadCoordinates.x*radius+
            normalize(cameraRow1.xyz)*input.roadCoordinates.y*radius;
        smokeOpacity=smoothstep(0,.035f,age)*(1-smoothstep(.45f,1,age))*.32f;
    }
    if (input.traffic == 254U && input.roadProfile == 0U &&
        (input.assetMaterial & (1U << 27U)) != 0U) {
        const float phase = float(input.assetMaterial & 255U) * .02464f;
        const float flex = float((input.assetMaterial >> 8U) & 255U) / 255.0f;
        const float sway = sin(waterAnimationTime * 1.1f + phase) * .055f +
            sin(waterAnimationTime * 2.3f + phase * 1.7f) * .012f;
        input.position.xz += float2(1.0f,.38f) * sway * flex * flex;
    }
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    // 254 is the authored-overlay sentinel. Preview and data-view meshes carry
    // their semantic RGBA in the vertex stream; treating every preview as the
    // road-selection value (255) used to turn all zoning cells cyan.
    const bool authoredRailColor = input.traffic == 21U || input.traffic == 29U ||
        input.traffic == 30U || input.traffic == 31U || input.traffic == 50U ||
        input.traffic == 51U || input.traffic == 52U || input.traffic == 53U;
    output.color = input.traffic == 254U || authoredRailColor ?
        input.vertexColor : trafficColor(input.traffic);
    output.worldPosition = input.position;
    output.traffic = input.traffic;
    output.roadCoordinates = input.roadCoordinates;
    const bool smoothActor = (input.traffic == 30U || input.traffic == 31U || input.traffic == 50U) &&
        (input.roadFlags & (1U << 15U)) != 0U;
    output.roadProfile = smoothActor ? 0U : input.roadProfile;
    output.roadFlags = input.roadFlags;
    output.materialTint = input.vertexColor;
    output.assetMaterial = input.assetMaterial;
    float2 oct=input.roadCoordinates;
    if(input.traffic==254U && input.roadProfile==0U && (input.assetMaterial&0x0c000000U)==0x0c000000U)
        oct=float2((input.assetMaterial>>16U)&31U,(input.assetMaterial>>21U)&31U)*(2.0f/31.0f)-1;
    float3 foliageN=float3(oct.x,1-abs(oct.x)-abs(oct.y),oct.y);
    if(foliageN.y<0) foliageN.xz=(1-abs(foliageN.zx))*float2(oct.x<0?-1:1,oct.y<0?-1:1);
    output.foliageNormal=normalize(foliageN);
    if(smoothActor) output.foliageNormal=normalize(float3(
        input.roadProfile & 1023U,(input.roadProfile >> 10U) & 1023U,
        (input.roadProfile >> 20U) & 1023U) * (2.0f/1023.0f)-1.0f);
    // Interpolate the small camera-relative coordinates independently. Taking
    // derivatives after interpolation of absolute map coordinates loses the
    // sub-pixel differences on distant lots, turning flat walls into speckles.
    output.cameraRelativePosition = relative;
    if(smoke) {
        output.color.a=smokeOpacity;
        // No smoke in opaque/depth/shadow passes. The renderer replays only
        // these exact triangle spans after solids using no depth writes.
        if(clipPad!=0x534d4bU) output.position=float4(0,0,-1,1);
    }
    return output;
}

float3 surfaceNormal(PixelInput input) {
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

float directionalShadowFactor(float3 worldPosition, float3 normal) {
    if (shadowEnabled < 0.5f) return 1.0f;
    float3 relative = worldPosition;
    relative.xz -= lightOriginXZ;
    const float4 world = float4(relative, 1.0f);
    const float4 clip = float4(dot(lightRow0, world), dot(lightRow1, world),
        dot(lightRow2, world), dot(lightRow3, world));
    const float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
    if (clip.z <= 0.0f || clip.z >= 1.0f || any(uv < 0.0f) || any(uv > 1.0f)) return 1.0f;
    const float normalBias = 0.00045f + (1.0f - saturate(dot(normal, sunDirection))) * 0.0012f;
    float visibility = 0.0f;
    // Fixed quality kernels preserve tap positions, count and summation order.
    if (shadowQuality > 1.5f) {
        float filterRadius=cinemaEnabled()?cinemaShadowRadius(directionalShadow,uv,clip.z,shadowTexelSize):1.0f;
        [unroll] for (int y = -2; y <= 2; y += 1) {
            [unroll] for (int x = -2; x <= 2; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize * filterRadius, clip.z - normalBias);
            }
        }
        visibility /= 25.0f;
    }
    else if (shadowQuality < 0.5f) {
        [unroll] for (int y = -1; y <= 1; y += 2) {
            [unroll] for (int x = -1; x <= 1; x += 2) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - normalBias);
            }
        }
        visibility /= 4.0f;
    }
    else {
        [unroll] for (int y = -1; y <= 1; y += 1) {
            [unroll] for (int x = -1; x <= 1; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - normalBias);
            }
        }
        visibility /= 9.0f;
    }

    return lerp(1.0f, visibility, shadowStrength);
}

float3 roadMaterial(PixelInput input) {
    const uint profile = input.roadProfile;
    float3 asphalt = profile == 1 ? float3(0.18f, 0.19f, 0.20f) :
        (profile == 2 ? float3(0.16f, 0.17f, 0.18f) :
        (profile == 3 ? float3(0.20f, 0.20f, 0.19f) : float3(0.12f, 0.13f, 0.15f)));
    const float lateral = input.roadCoordinates.x;
    const float longitudinal = input.roadCoordinates.y;
    const bool junction = (input.roadFlags & 1U) != 0U;
    if (junction) asphalt = lerp(float3(0.205f, 0.210f, 0.210f),
        input.materialTint.rgb, saturate(input.materialTint.a));
    const float detailFade = 1.0f - smoothstep(80.0f, 280.0f, cameraWorldHeight);
    const uint roadSeed = seedLo ^ (seedHi * 0x9e3779b9U) ^ 0x51f15e5dU;
    float asphaltPatch = 0.0f;
    [branch] if (detailFade > 0.0f) {
        const float asphaltGrain = water_hash01(input.worldPosition.xz, roadSeed, 0.28f) - 0.5f;
        asphaltPatch = water_hash01(input.worldPosition.xz + float2(13.7f, -9.1f),
            roadSeed ^ 0x85ebca6bU, 3.2f) - 0.5f;
        asphalt *= 1.0f + detailFade * (asphaltGrain * 0.075f + asphaltPatch * 0.10f);
    }
    if (roadTextureSliceCount >= 3U && detailFade > 0.0f) {
        const float3 asphaltTexture = roadTextures.Sample(roadTextureSampler,
            float3(input.worldPosition.xz / 3.6f, 0.0f)).rgb;
        const float textureLuma = dot(asphaltTexture, float3(0.299f, 0.587f, 0.114f));
        // Preserve the authored road-class value while borrowing aggregate,
        // small cracks and repairs from the supplied photograph.
        asphalt *= lerp(1.0f, 0.72f + textureLuma * 0.85f, detailFade * 0.42f);
    }

    const bool corridorBand = (input.roadFlags & 2U) != 0U;
    if (!junction && detailFade > .001f) {
        const float tracks = exp2(-180.0f*pow(abs(lateral)-.28f,2.0f)) +
            exp2(-180.0f*pow(abs(lateral)-.59f,2.0f));
        const float wear = water_hash01(input.worldPosition.xz,roadSeed ^ 0x57454152U,7.0f);
        asphalt *= 1.0f - tracks * (.035f+.035f*wear) * detailFade;
        asphalt *= 1.0f - smoothstep(.78f,.98f,abs(lateral))*.10f*detailFade;
    }
    if (corridorBand) {
        const uint elementType = (input.roadFlags >> 8U) & 0xffU;
        const uint surfaceType = (input.roadFlags >> 16U) & 0xffU;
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

        float3 bandColor = surfaceType == 1U ? float3(0.29f, 0.30f, 0.30f) :
            (surfaceType == 2U ? float3(0.43f, 0.44f, 0.42f) :
            (surfaceType == 3U ? float3(0.30f, 0.27f, 0.24f) : asphalt));
        if (elementType == 1U) { // Sidewalk
            const float2 pavingUv = input.worldPosition.xz / float2(.30f,.60f);
            const float2 pavingCell = abs(frac(pavingUv) - 0.5f);
            const float pavingAA = max(fwidth(pavingUv.x), fwidth(pavingUv.y));
            const float pavingJoint = lerp(1.0f - smoothstep(.46f-pavingAA,.49f+pavingAA,
                max(pavingCell.x,pavingCell.y)),.90f,smoothstep(.15f,.55f,pavingAA));
            bandColor = lerp(float3(0.39f, 0.40f, 0.39f), float3(0.46f, 0.47f, 0.45f),
                (0.35f + pavingJoint * 0.65f) * detailFade);
        }
        else if (elementType == 2U) { // Median
            const float concreteVariation = water_hash01(input.worldPosition.xz, roadSeed ^ 0xc2b2ae35U, 0.8f) - 0.5f;
            bandColor = float3(0.30f, 0.305f, 0.295f) + concreteVariation * 0.045f * detailFade;
        }
        else if (elementType == 3U) bandColor = float3(0.16f, 0.17f, 0.17f); // Separator
        else if (elementType == 4U) {
            bandColor = asphalt * (0.76f + asphaltPatch * 0.08f * detailFade); // Shoulder
            if (roadTextureSliceCount >= 3U && detailFade > 0.0f) {
                const float3 dirtTexture = roadTextures.Sample(roadTextureSampler,
                    float3(input.worldPosition.xz / 2.8f, 1.0f)).rgb;
                bandColor = lerp(bandColor, dirtTexture * 0.43f, detailFade * 0.22f);
            }
        }
        else if (elementType == 5U) bandColor = float3(0.15f, 0.16f, 0.17f); // Parking
        else if (elementType == 6U) bandColor = float3(0.24f, 0.31f, 0.20f); // Decoration
        else if (elementType == 7U) bandColor = float3(0.34f, 0.18f, 0.14f); // Bike lane
        else if (elementType == 8U || elementType == 9U) bandColor = float3(0.20f, 0.19f, 0.19f);
        else if (elementType == 10U) bandColor = float3(0.38f, 0.39f, 0.37f); // Platform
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
                const float3 dirtTexture = roadTextures.Sample(roadTextureSampler,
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
            const float edge = 1.0f - smoothstep(.04f, .04f + acrossAA,
                min(lateral, 1.0f - lateral));
            const float coverCell = fmod(floor(longitudinal / .60f), 10.0f);
            const float grating = coverCell == 5.0f ? 1.0f : 0.0f;
            const float barPhase = abs(frac(longitudinal / .075f) - .5f);
            const float bars = 1.0f - smoothstep(.11f, .11f + alongAA / .075f, barPhase);
            const float3 metalGrid = lerp(float3(.065f, .075f, .075f),
                float3(.43f, .47f, .46f), max(bars, edge));
            const float grain = water_hash01(input.worldPosition.xz, roadSeed, .20f) - .5f;
            const float3 cover = float3(.43f, .44f, .41f) + grain * .035f;
            const float3 detailed = lerp(cover, metalGrid, grating) *
                (1.0f - max(seam, edge) * .48f);
            bandColor = lerp(float3(.34f, .35f, .33f), detailed, detailFade);
        }
        if (elementType == 16U) { // Cast-iron manhole, local metre coordinates
            const float radius = length(float2(lateral, longitudinal));
            const float aa = max(fwidth(radius), .002f);
            const float rim = smoothstep(.267f - aa, .267f + aa, radius);
            const float2 cells = abs(frac(float2(lateral, longitudinal) / .065f) - .5f);
            const float gridAA = max(fwidth(lateral), fwidth(longitudinal)) / .065f;
            const float lattice = 1.0f - smoothstep(.10f, .10f + max(gridAA,.03f), min(cells.x,cells.y));
            bandColor = lerp(float3(.115f,.13f,.13f), float3(.20f,.22f,.21f),
                lattice * detailFade);
            bandColor = lerp(bandColor, float3(.28f,.29f,.27f), rim);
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
        if (curbFace) bandColor = float3(0.31f, 0.32f, 0.31f);
        if (guardrail) bandColor = float3(0.55f, 0.57f, 0.58f);
        if (pedestrianFence) bandColor = float3(0.82f, 0.84f, 0.82f);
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
                (crosswalk ? float3(0.70f, 0.71f, 0.68f) :
                (stopLine ? float3(0.76f, 0.77f, 0.74f) : float3(0.82f, 0.83f, 0.80f)));
            if (!yellowMarking && roadTextureSliceCount >= 3U && detailFade > 0.0f) {
                const float3 paintTexture = roadTextures.Sample(roadTextureSampler,
                    float3(input.worldPosition.xz / 0.75f, 2.0f)).rgb;
                const float paintLuma = dot(paintTexture, float3(0.299f, 0.587f, 0.114f));
                markingColor *= lerp(1.0f, 0.72f + paintLuma * 0.34f, detailFade * 0.55f);
            }
            // Paint smaller than a pixel must fade before the mesh LOD drops
            // it, otherwise camera motion turns it into temporal glitter.
            float markingVisibility = 1.0f - smoothstep(240.0f, 700.0f,
                cameraWorldHeight);
            if (dashedMarking) {
                markingVisibility *= 1.0f - smoothstep(120.0f, 210.0f,
                    cameraWorldHeight);
            }
            bandColor = lerp(asphalt, markingColor, mask * markingVisibility);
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
    const bool maintenance = input.roadProfile != 0U && (element == 16U || element == 17U);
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
    const float aggregate=perspective?smoothstep(160.0f,220.0f,depth):1.0f;
    return validLamp ? longitudinalFalloff * lateralFalloff * aggregate : 0.0f;
}

float3 streetLampDiffuse(float3 albedo, float3 normal, float pool) {
    // Bounded overhead diffuse fill, not emissive paint. Local-light
    // occlusion is not represented by this analytical lamp field.
    const float incidence = .22f + .78f * saturate(normal.y);
    return saturate(albedo) * float3(1.0f, .82f, .62f) *
        (pool * nightFactor * incidence * .32f);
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

// A sprig is a twig with six small leaves, not a solid polygon. Shared by
// colour and shadow passes; no camera-dependent random dithering or texture.
bool leafSpray(PixelInput input) {
    return input.traffic==254U && input.roadProfile==0U &&
        (input.assetMaterial&0x0c000000U)==0x0c000000U;
}
float leafSprayMask(float2 p) {
    float shape=min(.87f-abs(p.x),.026f-abs(p.y));
    [unroll] for(uint row=0;row<3;++row) {
        float x=-.52f+float(row)*.43f;
        float2 q=float2(p.x-x,abs(p.y)-(.23f-float(row)*.04f));
        float2 axis=float2(.72f,.69f);
        float2 leaf=float2(dot(q,axis),dot(q,float2(-axis.y,axis.x)))/float2(.34f,.125f);
        shape=max(shape,(1-dot(leaf,leaf))*.10f);
    }
    float2 tip=(p-float2(.64f,0))/float2(.27f,.15f);
    return max(shape,(1-dot(tip,tip))*.10f);
}
void foliageDepthPS(PixelInput input) {
    if(leafSpray(input)) clip(leafSprayMask(input.roadCoordinates));
}
float4 mainPS(PixelInput input) : SV_TARGET {
    if(leafSpray(input)) clip(leafSprayMask(input.roadCoordinates));
    if(input.assetMaterial==0x534d4b45U) {
        const float2 uv=input.roadCoordinates;
        const float grain=water_hash01(uv*7.0f+float(input.roadProfile&255U),37U,1.0f);
        const float edge=1-smoothstep(.30f,.97f,length(uv)+grain*.18f);
        const float alpha=input.color.a*edge*(.55f+.45f*grain);
        clip(alpha-.002f);
        // Neutral scattering lit by the same daylight, never emissive puffs.
        const float3 color=lerp(float3(.025f,.031f,.045f),float3(.42f,.45f,.46f),daylight);
        return float4(color,alpha);
    }
    if (clipEnabled != 0 &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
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
        const float2 materialUv = input.worldPosition.xz / textureScale;
        // Without mipmaps, suppress sampling once the projected footprint is
        // too large. This preserves world-space stability without shimmer.
        const float footprint = max(length(ddx(materialUv)), length(ddy(materialUv)));
        const float sampleFade = detailFade * (1.0f - smoothstep(0.18f, 0.55f, footprint));
        const float slice = stationSurface == 4U ? 7.0f :
            (stationSurface == 3U ? 6.0f : (stationSurface == 2U ? 4.0f : 3.0f));
        const float3 stationTexture = roadTextures.Sample(roadTextureSampler,
            float3(materialUv, slice)).rgb;
        const float3 materialValue = tactileSurface ?
            (0.82f + stationTexture * 0.38f) : (0.72f + stationTexture * 0.55f);
        lit *= lerp(1.0f.xxx, materialValue, sampleFade * (tactileSurface ? 0.82f : 0.68f));
    }
    const bool parcelGroundSurface = input.roadProfile == 0U &&
        (input.assetMaterial & 0x40000000U) != 0U;
    if (parcelGroundSurface) {
        const uint encodedGroundTexture = input.assetMaterial & 0x7fU;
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
        const float broadGroundFade = 1.0f -
            smoothstep(380.0f, 1400.0f, cameraWorldHeight);
        lit *= 1.0f + (broadGround - 0.5f) * 0.16f * broadGroundFade;
        const float3 materialFamilyColor = encodedGroundTexture == 1U ?
            float3(0.22f, 0.23f, 0.22f) : encodedGroundTexture == 3U ?
            float3(0.47f, 0.48f, 0.46f) : encodedGroundTexture == 40U ?
            float3(0.43f, 0.35f, 0.24f) : encodedGroundTexture == 41U ?
            float3(0.34f, 0.38f, 0.22f) : encodedGroundTexture == 42U ?
            float3(0.43f, 0.42f, 0.37f) : encodedGroundTexture == 43U ?
            float3(0.39f, 0.40f, 0.37f) : input.color.rgb;
        const float familyRead = smoothstep(180.0f, 760.0f,
            cameraWorldHeight) * 0.18f;
        lit = lerp(lit, materialFamilyColor * (0.94f + broadGround * 0.12f),
            familyRead);
        if ((input.assetMaterial & 0x20000000U) != 0U) {
            const float2 patchUv = saturate(input.roadCoordinates);
            const float edgeDistance = min(min(patchUv.x, 1.0f - patchUv.x),
                min(patchUv.y, 1.0f - patchUv.y));
            const float edgeWear = 1.0f - smoothstep(0.025f, 0.14f,
                edgeDistance);
            if (encodedGroundTexture <= 3U)
                lit *= 1.0f - edgeWear * 0.055f * broadGroundFade;
            else
                lit = lerp(lit, lit * float3(0.90f, 1.02f, 0.82f),
                    edgeWear * 0.12f * broadGroundFade);
        }
        if (encodedGroundTexture != 0U && encodedGroundTexture <= roadTextureSliceCount) {
            const float groundScale = encodedGroundTexture == 41U ? 4.8f :
                (encodedGroundTexture >= 42U ? 2.7f :
                (encodedGroundTexture <= 3U ? 6.2f : 3.8f));
            const float2 groundUv = input.worldPosition.xz / groundScale;
            const float groundFootprint = max(length(ddx(groundUv)), length(ddy(groundUv)));
            const float groundDistanceFade = 1.0f - smoothstep(90.0f, 900.0f, cameraWorldHeight);
            const float groundSampleFade = groundDistanceFade *
                (1.0f - smoothstep(0.16f, 0.52f, groundFootprint));
            const float3 groundTexture = roadTextures.SampleBias(roadTextureSampler,
                float3(groundUv, float(encodedGroundTexture - 1U)), 1.15f).rgb;
            const float textureBlend = encodedGroundTexture == 41U ? 0.58f :
                (encodedGroundTexture <= 3U ? 0.34f : 0.46f);
            const float3 restrainedGround = lerp(input.color.rgb,
                groundTexture * 0.72f, textureBlend);
            lit = lerp(lit, restrainedGround, groundSampleFade * 0.78f);
        }
    }
    const bool waterSurface = input.traffic == 20 || input.traffic == 22 || input.traffic == 23;
    if (waterSurface) {
        const float3 base_n = surfaceNormal(input);
        const float lod = saturate((cameraWorldHeight - 24.0f) / 160.0f);
        const uint seed = seedLo ^ seedHi;
        const float2 xz = input.worldPosition.xz;
        const float scale = input.traffic == 23 ? 3.5f : (input.traffic == 22 ? 8.0f : 14.0f);
        const float flowSpeed = input.traffic == 23 ? 1.15f : 0.32f;
        const float2 flow = input.traffic == 23 ? float2(0.18f, 1.0f) : float2(0.82f, 0.34f);
        const float2 ripple_uv = (input.traffic == 23 ? float2(xz.x * 0.45f, xz.y) : xz) +
            flow * waterAnimationTime * flowSpeed;
        const float epsilon = max(0.20f, scale * 0.035f);
        const float hxp = water_hash01(ripple_uv + float2(epsilon, 0.0f), seed, scale);
        const float hxn = water_hash01(ripple_uv - float2(epsilon, 0.0f), seed, scale);
        const float hzp = water_hash01(ripple_uv + float2(0.0f, epsilon), seed, scale);
        const float hzn = water_hash01(ripple_uv - float2(0.0f, epsilon), seed, scale);
        const float2 secondaryUv = ripple_uv * 1.71f + float2(-0.41f, 0.73f) *
            waterAnimationTime * flowSpeed;
        const float secondaryX = water_hash01(secondaryUv + float2(epsilon, 0.0f),
            seed ^ 0x9e3779b9U, scale * 0.46f) -
            water_hash01(secondaryUv - float2(epsilon, 0.0f),
            seed ^ 0x9e3779b9U, scale * 0.46f);
        const float secondaryZ = water_hash01(secondaryUv + float2(0.0f, epsilon),
            seed ^ 0x85ebca6bU, scale * 0.46f) -
            water_hash01(secondaryUv - float2(0.0f, epsilon),
            seed ^ 0x85ebca6bU, scale * 0.46f);
        const float ripple = (1.0f - lod * 0.78f) * (input.traffic == 23 ? 1.15f : 0.76f);
        float3 normal = normalize(base_n + float3(
            ((hxn - hxp) + secondaryX * 0.36f) * ripple,
            0.0f, ((hzn - hzp) + secondaryZ * 0.36f) * ripple));
        const float3 sun = normalize(sunDirection);
        const float ndotl = saturate(dot(normal, sun));
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        // Match the water-class branch in terrain.hlsl. Detailed water may
        // replace only part of an Overview-classified river while pages stream;
        // a different albedo or light model exposes that page footprint as a
        // dark rectangle even when both meshes have complete coverage.
        const float3 viewDirection = normalize(input.cameraRelativePosition - cameraEyeRelative);
        const float3 reflectionDirection = normalize(reflect(viewDirection, normal));
        const float sunAlignment = saturate(dot(reflectionDirection, sun));
        const float spec = pow(sunAlignment, 260.0f);
        const float sunGlitter = pow(sunAlignment, 38.0f) *
            (0.12f + 0.16f * water_hash01(ripple_uv + waterAnimationTime * 0.07f,
                seed ^ 0x51ed270bU, scale * 0.58f));
        const float fresnel = 0.025f + 0.975f * pow(1.0f -
            saturate(dot(-viewDirection, normal)), 5.0f);
        float3 albedo = input.traffic == 20 ? float3(0.07f, 0.22f, 0.42f) :
            (input.traffic == 22 ? float3(0.10f, 0.28f, 0.36f) : float3(0.08f, 0.20f, 0.28f));
        const float broadWave = water_hash01(ripple_uv, seed, scale * 2.4f);
        albedo *= lerp(0.94f + (broadWave - 0.5f) * 0.07f, 1.0f, lod);
        const float3 lighting = sceneAmbientColor() * (0.90f + hemi * 0.34f) +
            sunColor * (ndotl * 0.52f * daylight);
        float3 screenReflection;
        const bool reflectionHit = trace_water_reflection(
            input.cameraRelativePosition + normal * 0.12f,
            reflectionDirection, screenReflection);
        const float horizon = saturate(reflectionDirection.y * 0.5f + 0.5f);
        float3 skyReflection = lerp(float3(0.075f, 0.11f, 0.16f),
            lerp(float3(0.13f, 0.23f, 0.36f), float3(0.38f, 0.52f, 0.68f), daylight),
            smoothstep(0.06f, 0.88f, horizon));
        skyReflection += sunColor * (spec * 4.2f + sunGlitter) * daylight;
        // A low-frequency mirrored color fallback fills rays that leave the
        // screen before SSR can hit. It is intentionally weak; the analytic
        // sky remains the stable planar component while SSR supplies nearby
        // buildings, bridges and shoreline objects.
        const float2 sceneDimensions = water_scene_dimensions();
        const float2 screenUv = input.position.xy / sceneDimensions;
        const float2 planarUv = float2(screenUv.x,
            saturate(1.0f - screenUv.y + normal.z * 0.025f));
        const float3 planarFallback = load_opaque_scene(planarUv).rgb;
        const float3 reflectedScene = reflectionHit ? screenReflection :
            lerp(skyReflection, planarFallback, 0.16f * (1.0f - lod));
        const float turbidity = input.traffic == 23 ? 0.62f :
            (input.traffic == 22 ? 0.48f : 0.34f);
        const float3 transmitted = albedo * lighting * (0.82f + turbidity * 0.22f);
        lit = saturate(lerp(transmitted, reflectedScene,
            saturate(fresnel * (0.72f + (1.0f - turbidity) * 0.22f))) +
            sunColor * (spec * 0.70f + sunGlitter * 0.32f) * daylight);
        if (cinemaEnabled()) {
            // Perspective reflections must use the ray from this fragment to
            // the eye. A single camera-forward vector made the solar path
            // stick to the screen while the camera moved laterally.
            float3 sharedWater=cinemaWater(xz,-viewDirection,sun,
                sunColor,daylight,nightFactor,waterAnimationTime);
            // Nearby objects retain SSR; block-scale water uses exactly the
            // same world-space material as its non-resident continuation.
            float nearReflection=(1-smoothstep(30,90,cameraWorldHeight))*.25f;
            lit=lerp(sharedWater,reflectionHit ? reflectedScene : sharedWater,nearReflection*fresnel);
        }
    }
    // Asset Builder preview meshes and asset-backed station decorators share
    // the reserved high-bit material contract. Decorators carry traffic=29
    // for authored station color, but their reflectivity/roughness/emission
    // must remain authoritative instead of being overwritten by rail shading.
    const bool authoredAssetMaterial = !waterSurface && input.roadProfile == 0U &&
        (input.traffic == 254U || input.traffic == 29U) &&
        (input.roadFlags & 0x80000000U) != 0U;
    if (authoredAssetMaterial) {
        float3 normal = surfaceNormal(input);
        const float reflectivity = float(input.roadFlags & 0xffU) / 255.0f;
        const float roughness = float((input.roadFlags >> 8U) & 0xffU) / 255.0f;
        const float emission = float((input.roadFlags >> 16U) & 0xffU) / 255.0f;
        const uint encodedTexture = (input.roadFlags >> 24U) & 0x7fU;
        float3 assetAlbedo = parcelGroundSurface ? lit : input.color.rgb;
        float3 authoredEmissionColor = assetAlbedo;
        float authoredEmissionMask = 1.0f;
        bool assetWindowGraphic = false;
        // The catalogue also contains untextured blue-grey window panes.
        // Only smooth, reflective, emissive pane materials qualify; concrete,
        // metal equipment and ground patches must not inherit glass radiance.
        const bool analyticPane = encodedTexture == 0U && !parcelGroundSurface &&
            roughness < 0.34f && reflectivity >= 0.23f && emission > 0.05f;
        // Window tint is not opaque blue paint. Keep its authored night
        // emission above, but let reflected sky dominate daytime glass.
        if (analyticPane) assetAlbedo *= 0.28f;
        if (input.traffic == 254U && encodedTexture != 0U && encodedTexture <= roadTextureSliceCount) {
            // Source materials are often photographic.  A positive LOD bias
            // keeps their micro-detail from turning into crawling pixel noise
            // on deliberately simple low-poly utility geometry.
            const bool windowGraphic = encodedTexture >= 15U && encodedTexture <= 22U;
            const bool signGraphic = encodedTexture >= 46U && encodedTexture <= 53U;
            const bool citySurfaceTexture = encodedTexture >= 31U && encodedTexture <= 39U;
            // Reusable architectural surfaces need visible joints/grain close
            // to the camera. Derivative-based fading preserves distant stability.
            const bool architecturalTexture = encodedTexture == 3U || encodedTexture == 6U ||
                (encodedTexture >= 23U && encodedTexture <= 28U) ||
                (encodedTexture >= 40U && encodedTexture <= 45U);
            assetWindowGraphic = windowGraphic;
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
            const float lodBias = signGraphic ? 0.0f : (input.assetMaterial & 1U) != 0U ? 0.90f :
                (windowGraphic ? lerp(1.35f, 2.85f, windowStabilization) :
                (architecturalTexture ? lerp(0.25f, 2.50f, windowStabilization) :
                (citySurfaceTexture ? lerp(0.75f, 3.15f, windowStabilization) : 3.25f)));
            const float4 detailedTexture = roadTextures.SampleBias(roadTextureSampler,
                float3(input.roadCoordinates, float(darkWindowTexture - 1U)), lodBias);
            const float4 broadTexture = roadTextures.SampleLevel(roadTextureSampler,
                float3(input.roadCoordinates, float(darkWindowTexture - 1U)), 8.0f);
            const bool maskedGraphic = (input.assetMaterial & 1U) != 0U;
            // Most legacy photographic surfaces remain averaged because their
            // high-frequency grain crawls on simple utility geometry.  The
            // curated city-surface range is deliberately authored for broad
            // roof/facade recognition, so retain restrained detail near the
            // camera and let mip bias collapse it smoothly in the distance.
            const float detailAmount = signGraphic ? 1.0f : windowGraphic ?
                lerp(0.68f, 0.26f, windowStabilization) :
                (maskedGraphic ? 0.38f :
                (architecturalTexture ? lerp(0.90f, 0.10f, windowStabilization) :
                (citySurfaceTexture ? lerp(0.65f, 0.12f, windowStabilization) : 0.0f)));
            const float4 assetTexture = float4(
                lerp(broadTexture.rgb, detailedTexture.rgb, detailAmount), detailedTexture.a);
            if (windowGraphic && emission > 0.0f && nightFactor > 0.001f &&
                lightWindowTexture <= roadTextureSliceCount) {
                const float3 eye = -normalize(cameraRow2.xyz);
                const float3 tangent = normalize(float3(normal.z,0,-normal.x)+1.e-6f);
                const float faceView = max(.35f,abs(dot(eye,normal)));
                const float2 roomParallax = clamp(float2(dot(eye,tangent),-eye.y)/faceView,-2.0f,2.0f)*.025f;
                // Shallow interior motion stays inside the opening; window
                // frames and curtains remain fixed to the facade.
                const float2 interiorUv=floor(input.roadCoordinates)+
                    clamp(frac(input.roadCoordinates)+roomParallax,.002f,.998f);
                const float3 emissiveTexture = roadTextures.SampleBias(roadTextureSampler,
                    float3(interiorUv, float(lightWindowTexture - 1U)), lodBias).rgb;
                const float emissiveLuminance = dot(emissiveTexture,
                    float3(0.2126f, 0.7152f, 0.0722f));
                const float interiorBounce = smoothstep(0.16f, 0.76f, emissiveLuminance) * 0.52f;
                const float directLight = smoothstep(0.62f, 0.90f, emissiveLuminance);
                const uint roomHash = windowRoomHash(input, normal);
                authoredEmissionMask = max(interiorBounce, directLight) *
                    windowCurtainTransmission(input.roadCoordinates, roomHash);
                // Interior photos already contain strong yellow lamps. Keep
                // their detail, but let the room's light temperature lead.
                authoredEmissionColor = input.color.rgb * lerp(emissiveTexture,
                    emissiveLuminance.xxx, .60f) * .78f;
            }
            if ((input.assetMaterial & 1U) != 0U) {
                const float alphaCutoff = float((input.assetMaterial >> 8U) & 0xffU) / 255.0f;
                clip(assetTexture.a - alphaCutoff);
            }
            assetAlbedo *= assetTexture.rgb;
            if (encodedTexture == 30U) {
                // Legacy iron_plate is a dark photograph, not a measured base
                // colour. Calibrate this named steel family to a neutral 28%
                // reflectance while preserving the texture's relative detail.
                // Do not lift windows, asphalt, masks or arbitrary dark paint.
                const float reference=dot(broadTexture.rgb,float3(.2126f,.7152f,.0722f));
                assetAlbedo=saturate(assetAlbedo*(.28f/max(reference,.005f)));
            }
        }
        if (cinemaEnabled() && (encodedTexture == 41U ||
                (parcelGroundSurface && (input.assetMaterial & 0x7fU) == 41U))) {
            // Lawn and countryside use the same linear material family; the
            // parcel may be maintained, but must not become fluorescent paint.
            assetAlbedo=lerp(assetAlbedo,cinemaMeadow(input.worldPosition.xz),.88f);
        }
        if (assetWindowGraphic) {
            // The supplied daytime window photographs average only 4-8% luminance.
            // Preserve their frames and room detail while adding the restrained
            // sky reflection that real glazing would show instead of crushing the
            // complete wall to black.  Fade it out at night so emissive rooms keep
            // their contrast and the facade does not become self-lit.
            const float3 liftedGlass = sqrt(saturate(assetAlbedo));
            assetAlbedo = lerp(assetAlbedo, liftedGlass, daylight * 0.28f);
            // Environment reflection is added below as radiance, not diffuse
            // albedo: shadows must not turn reflected sky into black holes.
        }
        const float ndotl = saturate(dot(normal, normalize(sunDirection)));
        // Authored city meshes share one broad shadow-map draw.  Preserve the
        // height cue without letting its low-frequency silhouettes read as
        // black rectangular stains across roads and large parcel surfaces.
        const float shadow = lerp(1.0f,
            directionalShadowFactor(input.worldPosition, normal), 0.72f + daylight * 0.12f);
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        const float3 moonDirection = normalize(float3(-sunDirection.x,
            max(0.32f, sunDirection.y), -sunDirection.z));
        const float moonNdotl = saturate(dot(normal, moonDirection));
        const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
        // The former daylight ambient plus direct sun exceeded one on most
        // pale concrete faces, flattening an entire block into nearly the
        // same white value.  Preserve the night floor but lower daylight
        // ambient enough for facade orientation and contact shadow to read.
        // Display encoding now preserves dark values without a large diffuse
        // pedestal. Retain night fill, but let direct sun define daytime faces.
        const float3 authoredAmbient = lerp(sceneAmbientColor(),
            sceneAmbientColor() * 0.58f, daylight);
        const float3 lighting = authoredAmbient * (0.65f + hemi * 0.50f) +
            moonColor * moonNdotl * 0.36f +
            sunColor * (ndotl * 1.10f * daylight * shadow);
        // The clip matrix's depth axis supplies the viewing direction for the
        // low-poly directional environment approximation (also orthographic).
        const float3 viewToEye = -normalize(cameraRow2.xyz);
        const float specular = pow(saturate(dot(reflect(-normalize(sunDirection), normal), viewToEye)),
            lerp(8.0f, 48.0f, 1.0f - roughness));
        const float moonSpecular = pow(saturate(dot(reflect(-moonDirection, normal),
            viewToEye)), lerp(8.0f, 48.0f, 1.0f - roughness));

        float emissionSchedule = 1.0f;
        float3 emissionTint = float3(1.0f, 1.0f, 1.0f);
        if ((input.assetMaterial & (1U << 22U)) != 0U) {
            const uint use = (input.assetMaterial >> 16U) & 3U;
            const float normalizedDay = lightPadding0;
            // A repeated facade texture covers roughly one room per UV tile.
            // Hash that tile with the building pattern and face direction so
            // floors and sides do not illuminate as one photographic sheet.
            const uint roomHash = windowRoomHash(input, normal);
            const float roomRandom = float(roomHash & 0xffffU) * (1.0f / 65535.0f);
            const float roomVariation = float((roomHash >> 16U) & 0xffU) * (1.0f / 255.0f);

            // Schedules express the chance that an individual room is lit.
            // Deep-night offices and shops become sparse, while residences
            // retain a scattered pattern instead of switching off by block.
            float occupancy = 0.0f;
            if (use == 0U) {
                const float hour = normalizedDay * 24.0f;
                const float eveningHome = smoothstep(16.0f,19.0f,hour) *
                    (1.0f - smoothstep(21.5f,24.0f,hour));
                const float morningHome = smoothstep(5.0f,6.0f,hour) *
                    (1.0f - smoothstep(7.0f,8.0f,hour));
                const float daytimeAway = smoothstep(7.0f,9.0f,hour) *
                    (1.0f - smoothstep(16.0f,18.0f,hour));
                occupancy = 0.20f + eveningHome * 0.42f +
                    morningHome * 0.16f - daytimeAway * 0.15f;
                emissionTint = lerp(float3(1.00f, 0.74f, 0.50f),
                    float3(1.00f, 0.90f, 0.72f), roomVariation);
            } else if (use == 1U) {
                const float hour = normalizedDay * 24.0f;
                const float opening = smoothstep(7.0f,9.0f,hour) *
                    (1.0f-smoothstep(20.0f,22.5f,hour));
                occupancy = 0.06f + opening * 0.51f;
                emissionTint = lerp(float3(1.00f, 0.72f, 0.42f),
                    float3(1.00f, 0.88f, 0.64f), roomVariation);
            } else if (use == 2U) {
                occupancy = normalizedDay < 0.24f || normalizedDay > 0.72f ? 0.16f : 0.08f;
                emissionTint = lerp(float3(1.00f, 0.66f, 0.38f),
                    float3(0.78f, 0.88f, 1.00f), roomVariation);
            } else {
                const float hour = normalizedDay * 24.0f;
                const float working = smoothstep(6.5f,9.0f,hour) *
                    (1.0f-smoothstep(17.5f,21.0f,hour));
                occupancy = 0.06f + working * 0.49f;
                emissionTint = lerp(float3(0.82f, 0.90f, 1.00f),
                    float3(1.00f, 0.82f, 0.58f), roomVariation);
            }
            emissionSchedule = smoothstep(roomRandom - 0.035f,
                roomRandom + 0.035f, occupancy) * lerp(0.52f, 0.92f, roomVariation);
        }
        float3 reflectedLight = saturate(assetAlbedo * lighting +
            specular * reflectivity * 0.12f * sunColor * daylight +
            moonSpecular * reflectivity * 0.10f * moonColor);
        if (cinemaEnabled()) {
            const float bumpHeight=dot(assetAlbedo,float3(.2126f,.7152f,.0722f));
            normal=cinemaBump(normal,input.cameraRelativePosition,bumpHeight,
                (assetWindowGraphic || analyticPane) ? 0.0f : .035f);
            const float effectiveRoughness=lerp(max(.12f,roughness),.18f,wetness*saturate(normal.y)*.6f);
            reflectedLight=assetAlbedo*cinemaAmbient(normal,daylight,nightFactor,wetness)+
                cinemaDirect(assetAlbedo,normal,viewToEye,normalize(sunDirection),
                    effectiveRoughness,lerp(.035f,.07f,reflectivity))*sunColor*3.5f*(1-wetness*.68f)*daylight*shadow+
                assetAlbedo*moonColor*moonNdotl*.20f;
            if ((assetWindowGraphic || analyticPane) && input.color.a >= .999f)
                reflectionGuide=(.32f+reflectivity*.28f)*(analyticPane?1.0f:
                    1.0f-smoothstep(.12f,.40f,dot(assetAlbedo,float3(.2126f,.7152f,.0722f))));
        }
        if (assetWindowGraphic || analyticPane) {
            const float3 reflectedView = reflect(-viewToEye, normal);
            const float fresnel = 0.10f + 0.62f * pow(
                1.0f - saturate(abs(dot(normal, viewToEye))), 5.0f);
            const float glassMask=analyticPane ? 1.0f :
                1-smoothstep(.13f,.38f,dot(assetAlbedo,float3(.2126f,.7152f,.0722f)));
            // Coating varies by room-sized cell, never by camera/LOD. Frames
            // and bright photographic mullions stay opaque rather than chrome.
            const float coating=.88f+.16f*water_hash01(input.worldPosition.xz,
                uint(floor(input.worldPosition.y/3.0f))+913U,3.1f);
            reflectedLight += cinemaGlazingEnvironment(reflectedView,normalize(sunDirection),
                sunColor,daylight,wetness)*(fresnel+.03f)*glassMask*coating;
        }
        // Rain uses one state for roofs, facades and equipment. Upward-facing
        // surfaces darken and gain a broad highlight; vertical walls receive
        // only a restrained damp response so the city never becomes chrome.
        const float rainFacing = saturate(normal.y * 0.82f + 0.18f);
        reflectedLight *= 1.0f - wetness * rainFacing * 0.16f;
        reflectedLight += (specular * sunColor * daylight +
            moonSpecular * moonColor) * wetness * rainFacing * 0.10f;
        // Keep emissive energy in HDR.  Clamping it here made a bright office
        // window look merely white and left the tone-map pass nothing to bloom.
        const float3 emittedLight = authoredEmissionColor * emissionTint *
            authoredEmissionMask * emission * emissionSchedule * (nightFactor * 3.10f);
        // Authored windows become sub-pixel before their building bodies hand
        // off to the metro overview. Carry the integrated room energy on broad
        // vertical architectural surfaces during that interval. World cells
        // are deterministic, so zoom and temporal jitter cannot make them
        // blink; the low base term keeps the complete district silhouette.
        const bool farCityCarrier = assetWindowGraphic || encodedTexture == 3U ||
            encodedTexture == 6U || (encodedTexture >= 23U && encodedTexture <= 28U) ||
            (encodedTexture >= 31U && encodedTexture <= 45U);
        const float farFacade = farCityCarrier ?
            (1.0f - smoothstep(0.48f, 0.84f, abs(normal.y))) : 0.0f;
        const float farWindowBlend = smoothstep(420.0f, 1100.0f,
            cameraWorldHeight) * farFacade;
        const float farOccupied = water_hash01(
            floor(input.worldPosition.xz / 14.0f) * 14.0f +
                floor(input.worldPosition.y / 6.0f) * float2(3.1f, -2.7f),
            seedLo ^ seedHi ^ 0x6d2b79f5U, 14.0f);
        const float farRooms = smoothstep(0.55f, 0.79f, farOccupied);
        const float3 farEmission = float3(1.0f, 0.73f, 0.45f) *
            (0.024f + farRooms * 0.21f) * farWindowBlend * nightFactor;
        lit = reflectedLight + emittedLight + farEmission;
    }
    const bool railSurface = input.roadProfile == 0U &&
        (input.traffic == 21U || input.traffic == 29U ||
            input.traffic == 30U || input.traffic == 31U || input.traffic == 50U);
    if (!waterSurface && !authoredAssetMaterial && railSurface) {
        const float3 normal = surfaceNormal(input);
        const float shadow = directionalShadowFactor(input.worldPosition, normal);
        const float ndotl = saturate(dot(normal, normalize(sunDirection)));
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        const float3 moonDirection = normalize(float3(-sunDirection.x,
            max(0.32f, sunDirection.y), -sunDirection.z));
        const float moonNdotl = saturate(dot(normal, moonDirection));
        const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
        // A restrained moonlit floor keeps authored silver/concrete readable
        // without making rail surfaces behave like emissive overlays.
        const float3 railAmbient = max(sceneAmbientColor(), float3(0.085f, 0.095f, 0.12f));
        const float3 lighting = railAmbient * (0.82f + hemi * 0.28f) +
            moonColor * moonNdotl * 0.18f +
            sunColor * (ndotl * 0.64f * shadow * daylight);
        lit *= lighting;
        if (input.traffic == 29U && (input.assetMaterial & (1U << 25U)) != 0U) {
            // Local station interior fill from its ceiling fixtures; it must
            // never brighten the outdoor facade or the entire rail network.
            lit += input.color.rgb * float3(0.18f, 0.16f, 0.12f);
        }
        const bool runningSteel = input.traffic == 21U &&
            min(input.color.r, min(input.color.g, input.color.b)) > 0.48f;
        if (input.traffic == 21U && !runningSteel) {
            const float detailFade = 1.0f - smoothstep(0.15f, 0.8f,
                max(length(ddx(input.worldPosition.xz)), length(ddy(input.worldPosition.xz))));
            lit *= 1.0f + (water_hash01(input.worldPosition.xz, 713U, 0.12f) - 0.5f) * 0.20f * detailFade;
        }
        const bool roadPerson = input.traffic == 50U && (input.roadFlags & (1U << 8U)) == 0U;
        float roughness = roadPerson ? .84f : runningSteel ? 0.26f : (input.traffic == 31U || input.traffic == 50U) ? 0.38f :
            (input.traffic == 21U ? 0.76f : 0.88f);
        roughness = lerp(roughness, max(roadPerson ? .70f : .20f, roughness * 0.48f), wetness);
        const float railSpec = pow(saturate(dot(reflect(-normalize(sunDirection), normal),
            float3(0.0f, 1.0f, 0.0f))), lerp(10.0f, 36.0f, 1.0f - roughness));
        const float railMoonSpec = pow(saturate(dot(reflect(-moonDirection, normal),
            float3(0.0f, 1.0f, 0.0f))), lerp(10.0f, 36.0f, 1.0f - roughness));
        lit *= 1.0f - wetness * 0.14f;
        lit = saturate(lit + railSpec * (1.0f - roughness) *
            lerp(0.07f, 0.18f, wetness) * sunColor * daylight +
            railMoonSpec * (1.0f - roughness) * 0.035f * moonColor);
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
        if (input.traffic == 29U && nightFactor > 0.01f) {
            // Station lighting is deliberately component-scoped. Platform
            // strips, occupied glazing and civic signage carry distinct
            // station-surface values; ordinary concrete, roofs and supports
            // remain moonlit instead of making the entire station glow.
            if (stationSurface == 5U) {
                lit += float3(1.00f, 0.78f, 0.46f) * nightFactor * 0.88f;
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
            if ((input.assetMaterial & (1U << 29U)) != 0U) {
                // Pools are evaluated on the existing civil surface. They do
                // not need a second translucent slab and therefore leave no
                // daytime footprint or rail-adjacent material seam.
                float pool = 0.0f;
                if (stationSurface == 1U) {
                    const float fixtureIndex = round((input.roadCoordinates.y - 3.06f) / 3.96f);
                    const float fixturePosition = 3.06f + fixtureIndex * 3.96f;
                    const bool validFixture = fixtureIndex >= 0.0f && fixtureIndex <= 3.0f;
                    const float along = 1.0f - smoothstep(0.20f, 1.72f,
                        abs(input.roadCoordinates.y - fixturePosition));
                    const float across = 1.0f - smoothstep(0.12f, 1.18f,
                        abs(input.roadCoordinates.x));
                    pool = validFixture ? along * across : 0.0f;
                } else if (stationSurface == 2U) {
                    const float2 entranceDelta = float2(
                        (input.roadCoordinates.y - 10.5f) / 3.3f,
                        (input.roadCoordinates.x + 6.4f) / 2.45f);
                    pool = 1.0f - smoothstep(0.20f, 1.0f, length(entranceDelta));
                }
                lit += float3(1.0f, 0.77f, 0.46f) * pool * nightFactor * 0.42f;
            }
        }
        if (input.traffic == 31U && nightFactor > 0.01f) {
            // A train is directionally legible at night: occupied side panes
            // are warm-neutral, the leading pair is white and the trailing
            // pair is red. Body paint and roof remain moonlit.
            if (stationSurface == 1U) {
                lit += float3(1.00f, 0.68f, 0.34f) * nightFactor * 0.22f;
            } else if (stationSurface == 2U) {
                lit += float3(1.00f, 0.92f, 0.72f) * nightFactor * 1.55f;
            } else if (stationSurface == 3U) {
                lit += float3(1.00f, 0.03f, 0.015f) * nightFactor * 1.20f;
            }
        }
        if (input.traffic == 50U && (input.roadFlags & (1U << 8U)) != 0U && cinemaEnabled()) {
            const uint material = vehicle_material_from(input.roadFlags);
            const bool glass = material == vehicle_material_glass;
            const bool metal = material == vehicle_material_metal;
            const float roughness = vehicle_material_roughness(material);
            const float3 view = normalize(cameraEyeRelative-input.cameraRelativePosition);
            const float3 diffuse = metal ? float3(0,0,0) : input.color.rgb;
            lit=diffuse*cinemaAmbient(normal,daylight,nightFactor,wetness)+
                cinemaDirect(diffuse,normal,view,normalize(sunDirection),
                    roughness,vehicle_material_f0(material))*sunColor*3.5f*daylight*shadow;
            if (material == vehicle_material_paint || metal) {
                // Broad sky highlights survive on dark paint; tyres and
                // plastic never acquire clear-coat just because they are bright.
                const float grazing=pow(1-saturate(abs(dot(normal,view))),5);
                const float reflection=metal ? .50f : .025f+.12f*grazing;
                lit+=cinemaGlazingEnvironment(reflect(-view,normal),normalize(sunDirection),
                    sunColor,daylight,wetness)*reflection*(metal ? input.color.rgb : float3(1,1,1));
            }
            if (glass) {
                const float fresnel=.18f+.70f*pow(1-saturate(abs(dot(normal,view))),5);
                // Tinted glass absorbs diffuse body paint; the environment
                // supplies the broad highlight instead of blue plastic.
                lit*=.20f;
                lit+=cinemaGlazingEnvironment(reflect(-view,normal),normalize(sunDirection),
                    sunColor,daylight,wetness)*fresnel;
                if(input.color.a>=.999f) reflectionGuide=.35f;
            }
        }
        if (input.traffic == 50U && nightFactor > 0.01f) {
            // Vehicle and pedestrian representatives keep their authored
            // paint, but carry the parent road's lamp field in otherwise
            // unused metadata. This lets the same inexpensive pools that
            // illuminate asphalt reach moving bodies without allocating a
            // shadow-casting light for every pole.
            const uint activityProfile = input.roadFlags & 7U;
            const float activityLamp = streetLampPool(input, activityProfile);
            lit += streetLampDiffuse(input.color.rgb, normal, activityLamp);
        }
    }
    if (input.traffic == 51U || input.traffic == 52U) {
        // At district distance individual cars cross-fade into a restrained
        // analytical traffic ribbon.  It is deliberately self-lit at night:
        // this represents the aggregate stream of head/tail lights, not road
        // paint, and remains legible without thousands of tiny vehicle meshes.
        const float pulse = input.traffic == 52U ? 1.0f : 0.72f + 0.28f *
            (sin(input.roadCoordinates.y * 0.22f) * 0.5f + 0.5f);
        lit = input.color.rgb * lerp(0.22f, 1.18f * pulse, nightFactor);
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
    const bool overviewStructure = input.traffic >= 42U && input.traffic <= 46U;
    const bool overviewTransport = input.traffic >= 47U && input.traffic <= 49U;
    if (overviewStructure) {
        const float roofVariation = (float(hash_u32(input.assetMaterial) & 255U) / 255.0f - 0.5f) * 0.16f;
        lit *= 1.0f + roofVariation;
    }
    if (!waterSurface && input.traffic != 254U &&
        (input.roadProfile != 0U || input.traffic == 40U || input.traffic == 41U ||
            overviewStructure || overviewTransport)) {
        const float3 roadAlbedo = lit;
        const float3 normal = surfaceNormal(input);
        const float shadow = directionalShadowFactor(input.worldPosition, normal);
        const float ndotl = saturate(dot(normal, normalize(sunDirection)));
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        const float3 moonDirection = normalize(float3(-sunDirection.x,
            max(0.32f, sunDirection.y), -sunDirection.z));
        const float moonNdotl = saturate(dot(normal, moonDirection));
        const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
        const float3 roadAmbient = max(sceneAmbientColor(),
            lerp(float3(0.20f, 0.22f, 0.28f), sceneAmbientColor(), daylight));
        const float3 lighting = roadAmbient * (0.86f + hemi * 0.34f) +
            moonColor * moonNdotl * 0.16f +
            sunColor * (ndotl * 0.58f * shadow * daylight);
        lit *= lighting;
        // Asphalt/concrete use one broad, cheap reflection term. Keep it
        // subdued so lane markings and traffic colors remain authoritative.
        const uint elementType = (input.roadFlags >> 8U) & 0xffU;
        if (cinemaEnabled() && elementType <= 2U && input.color.a >= .999f && input.roadProfile != 0U)
            reflectionGuide=wetness*(elementType == 1U ? .30f : .10f);
        float roughness = elementType == 1U ? 0.78f : (elementType == 2U ? 0.86f : 0.92f);
        roughness = lerp(roughness, max(0.24f, roughness * 0.44f), wetness);
        const float roadSpec = pow(saturate(dot(reflect(-normalize(sunDirection), normal), float3(0.0f, 1.0f, 0.0f))), 8.0f + roughness * 20.0f);
        const float roadMoonSpec = pow(saturate(dot(reflect(-moonDirection, normal),
            float3(0.0f, 1.0f, 0.0f))), 8.0f + roughness * 20.0f);
        lit *= 1.0f - wetness * (elementType <= 2U ? 0.18f : 0.08f);
        lit = saturate(lit + roadSpec * (1.0f - roughness) *
            lerp(0.055f, 0.20f, wetness) * sunColor * daylight +
            roadMoonSpec * (1.0f - roughness) * 0.028f * moonColor);
        const bool signalLamp = (input.roadFlags & (1U << 30U)) != 0U &&
            (elementType == 6U || elementType == 7U || elementType == 10U);
        const bool streetLamp = (input.roadFlags & (1U << 29U)) != 0U;
        if (signalLamp) lit = max(lit, roadMaterial(input) * (0.72f + nightFactor * 0.55f));
        if (streetLamp) lit += float3(1.0f, 0.72f, 0.32f) * nightFactor * 2.40f;

        const uint furnitureMask = (1U << 26U) | (1U << 27U) | (1U << 28U) |
            (1U << 29U) | (1U << 30U) | (1U << 31U);
        const bool lampLitRoadSurface = (input.roadFlags & furnitureMask) == 0U &&
            (input.roadFlags & 1U) == 0U &&
            (elementType <= 1U || elementType == 16U || elementType == 17U) &&
            (input.assetMaterial & 0x80000000U) != 0U;
        if (lampLitRoadSurface && nightFactor > 0.01f) {
            const float lightPool = streetLampPool(input, input.roadProfile);
            // Modern Japanese streets are predominantly neutral LED rather
            // than continuous orange sodium bands. Keep pools readable but
            // subordinate to occupied windows and vehicle lamps.
            lit += streetLampDiffuse(roadAlbedo, normal, lightPool);
            // From aerial distance the diffuse pool covers less than a pixel.
            // Preserve its integrated radiance as a restrained warm point so
            // the street network does not vanish between local and overview LODs.
            const float aerialLamp = smoothstep(360.0f, 1200.0f,
                cameraWorldHeight);
            lit += float3(1.0f, 0.72f, 0.42f) * lightPool *
                aerialLamp * nightFactor * 0.13f;
        }
        if (overviewStructure && nightFactor > 0.01f) {
            // Overview boxes represent blocks, not luminous plaster. Restrict
            // the aggregate occupancy field to vertical faces and keep its
            // energy warm and below the roof albedo so zooming out preserves
            // a night skyline instead of turning the city into white cubes.
            const float facade = 1.0f - smoothstep(0.52f, 0.86f, abs(normal.y));
            const float occupied = water_hash01(input.worldPosition.xz,
                seedLo ^ seedHi ^ (input.traffic * 0x9e3779b9U), 18.0f);
            const float windowField = smoothstep(0.52f, 0.80f, occupied) * facade;
            const float3 cityLight = input.traffic == 44U ? float3(1.0f, 0.58f, 0.26f) :
                float3(1.0f, 0.76f, 0.44f);
            lit += cityLight * windowField * nightFactor * 0.28f;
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
    if (input.traffic == 254U && input.roadProfile == 0U &&
        !authoredAssetMaterial && !parcelGroundSurface && input.color.a >= .999f &&
        (input.assetMaterial & 0x10000000U) == 0U) {
        // Legacy vegetation/props were flat vertex colour with no sun response.
        // Give these meshes the same light as the buildings around them.
        float3 n=surfaceNormal(input);
        if ((input.assetMaterial & 0x08000000U) != 0U)
            n=normalize(input.foliageNormal);
        float3 albedo=input.color.rgb;
        bool foliage=albedo.g>albedo.r*1.35f && albedo.g>albedo.b*1.4f;
        if(foliage) albedo=lerp(albedo,albedo*float3(1.1f,.72f,.82f),.8f);
        float shadow=directionalShadowFactor(input.worldPosition,n);
        lit=albedo*cinemaAmbient(n,daylight,nightFactor,wetness);
        if (cinemaEnabled()) {
            lit+=cinemaDirect(albedo,n,-normalize(cameraRow2.xyz),normalize(sunDirection),.85f,.025f)*
                sunColor*3.5f*(1-wetness*.68f)*daylight*shadow;
        } else {
            // Day/night response is correctness, not a Cinematic-only effect.
            lit+=albedo*sunColor*saturate(dot(n,normalize(sunDirection)))*daylight*shadow;
        }
        if(foliage) lit+=albedo*sunColor*daylight*saturate(dot(-n,normalize(sunDirection)))*.18f*shadow;
    }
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
    }
    if (debugMode == 0) {
        lit = lerp(lit, metroFogColor(), metroDistanceFog(input.worldPosition));
    }
    const float informationViewStrength = informationViewStrengthValue();
    if (!dataOverlay && !trafficOverlay && informationViewStrength > 0.001f) {
        const float luminance = dot(lit, float3(0.299f, 0.587f, 0.114f));
        const float3 backdrop = informationViewStrength > 0.85f ?
            float3(0.20f,0.21f,0.22f) + luminance * 0.56f : luminance * float3(0.52f, 0.60f, 0.64f);
        lit = lerp(lit, backdrop, informationViewStrength);
    }
    // Opaque HDR alpha above one is a reflection eligibility guide. Ordinary
    // alpha and all translucent draws retain their existing blend contract.
    return float4(lit, reflectionGuide > 0.0f ? 1.0f+reflectionGuide : input.color.a);
}
