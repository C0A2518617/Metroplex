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

cbuffer BuildingTextureConstants : register(b1) { uint textureSliceCount; };
Texture2DArray buildingTextures : register(t0);
Texture2D<float> directionalShadow : register(t1);
SamplerState buildingSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);

static const uint SurfaceWall = 0U;
static const uint SurfaceRoof = 1U;
static const uint SurfaceWindow = 2U;
static const uint SurfaceEntrance = 3U;
static const uint SurfaceAttachment = 4U;
static const uint SurfaceFoundation = 5U;
static const uint SurfaceTileRoof = 6U;
static const uint SurfaceMetalRoof = 7U;
static const uint SurfaceSolarPanel = 8U;
static const uint SurfaceSignage = 9U;

cbuffer SceneLightConstants : register(b3) {
    float4 lightRow0; float4 lightRow1; float4 lightRow2; float4 lightRow3;
    float2 lightOriginXZ; float shadowEnabled; float shadowStrength;
    float3 sunDirection; float shadowTexelSize;
    float shadowQuality; float daylight; float nightFactor; float lightPadding0;
    float3 sunColor; float informationWeatherPacked;
};

float informationViewStrengthValue() { return fmod(informationWeatherPacked,2.0f); }
float weatherWetness() { return fmod(floor(informationWeatherPacked*.5f+.0001f),2.0f); }
bool cinemaEnabled() { return informationWeatherPacked >= 4.0f; }
#include "cinematic.hlsli"

float3 sceneAmbientColor() {
    return lerp(float3(0.120f, 0.140f, 0.200f),
        float3(0.38f, 0.42f, 0.48f), daylight);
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
        } else if (assetId < 20U) {
            const uint commercialWalls[4] = {1U, 36U, 43U, 34U};
            slice = commercialWalls[(materialVariant + assetId) % 4U];
        } else if (assetId < 30U) {
            const uint industrialWalls[4] = {37U, 38U, 44U, 2U};
            slice = industrialWalls[(materialVariant + assetId) % 4U];
        } else if (assetId < 40U) {
            const uint mixedWalls[4] = {36U, 43U, 1U, 34U};
            slice = mixedWalls[(materialVariant + assetId) % 4U];
        } else {
            const uint officeWalls[4] = {38U, 43U, 6U, 36U};
            slice = officeWalls[(materialVariant + assetId) % 4U];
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
    } else if (surface == SurfaceMetalRoof) {
        const uint metalRoofs[4] = {12U, 13U, 30U, 32U};
        slice = metalRoofs[roofVariant % 4U];
    } else if (surface == SurfaceSolarPanel) {
        slice = 14U + (windowVariant % 4U) * 2U;
    } else if (surface == SurfaceSignage) {
        slice = 22U + (materialVariant % 4U);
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
    if (shadowEnabled < 0.5f) return 1.0f;
    float3 relative = worldPosition; relative.xz -= lightOriginXZ;
    const float4 world = float4(relative, 1.0f);
    const float4 clip = float4(dot(lightRow0, world), dot(lightRow1, world),
        dot(lightRow2, world), dot(lightRow3, world));
    const float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
    if (clip.z <= 0.0f || clip.z >= 1.0f || any(uv < 0.0f) || any(uv > 1.0f)) return 1.0f;
    float visibility = 0.0f;
    // Fixed quality kernels preserve tap positions, count and summation order.
    if (shadowQuality > 1.5f) {
        [unroll] for (int y = -2; y <= 2; y += 1) {
            [unroll] for (int x = -2; x <= 2; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - 0.0008f);
            }
        }
        visibility /= 25.0f;
    }
    else if (shadowQuality < 0.5f) {
        [unroll] for (int y = -1; y <= 1; y += 2) {
            [unroll] for (int x = -1; x <= 1; x += 2) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - 0.0008f);
            }
        }
        visibility /= 4.0f;
    }
    else {
        [unroll] for (int y = -1; y <= 1; y += 1) {
            [unroll] for (int x = -1; x <= 1; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - 0.0008f);
            }
        }
        visibility /= 9.0f;
    }

    return lerp(1.0f, visibility, shadowStrength);
}

float3 applyCityLighting(float3 color, uint surface, uint flags, float3 worldPosition,float3 geometricNormal) {
    // A cheap directional/hemisphere baseline keeps low-poly silhouettes readable
    // without a per-building shadow caster or an expensive global illumination pass.
    const float3 lightDirection = normalize(sunDirection);
    const bool roofLike = surface == SurfaceRoof || surface == SurfaceTileRoof ||
        surface == SurfaceMetalRoof || surface == SurfaceSolarPanel;
    const float3 pseudoNormal = roofLike ? float3(0.0f, 1.0f, 0.0f) :
        surface == SurfaceWindow ? float3(0.0f, 0.35f, 0.94f) :
        float3(-0.62f, 0.32f, 0.72f);
    const float diffuse = saturate(dot(normalize(pseudoNormal), lightDirection));
    const float ageLift = 1.0f + 0.04f * ((flags >> 4) & 3);
    const float shadow = shadowFactor(worldPosition, normalize(pseudoNormal));
    const float3 lighting = sceneAmbientColor() * (0.92f * ageLift) +
        sunColor * (diffuse * shadow * daylight * 0.72f);
    const float3 moonDirection = normalize(float3(-lightDirection.x, max(0.32f, lightDirection.y), -lightDirection.z));
    const float moonDiffuse = saturate(dot(normalize(pseudoNormal), moonDirection));
    const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
    const float roughness = surface == SurfaceSolarPanel ? 0.24f :
        (roofLike ? 0.82f : (surface == SurfaceWindow ? 0.42f : 0.68f));
    const float broadSpec = pow(saturate(dot(reflect(-lightDirection, normalize(pseudoNormal)), float3(0.0f, 1.0f, 0.0f))), 10.0f + roughness * 26.0f);
    const float moonSpec = pow(saturate(dot(reflect(-moonDirection, normalize(pseudoNormal)),
        float3(0.0f, 1.0f, 0.0f))), 10.0f + roughness * 26.0f);
    if (cinemaEnabled()) {
        float wet=weatherWetness();
        float3 n=geometricNormal, v=-normalize(cameraRow2.xyz);
        float sunShadow=shadowFactor(worldPosition,n);
        float3 result=color*cinemaAmbient(n,daylight,nightFactor,wet)+
            cinemaDirect(color,n,v,lightDirection,roughness,.04f)*sunColor*3.5f*
                (1-wet*.68f)*daylight*sunShadow;
        if (surface==SurfaceWindow) {
            float3 reflected=reflect(-v,n);
            float fresnel=.13f+.60f*pow(1-saturate(dot(n,v)),5);
            float glassMask=1-smoothstep(.13f,.38f,dot(color,float3(.2126f,.7152f,.0722f)));
            result+=cinemaGlazingEnvironment(reflected,lightDirection,sunColor,daylight,wet)*fresnel*glassMask;
        }
        return result;
    }
    return saturate(color * (lighting + moonColor * moonDiffuse * 0.34f) +
        broadSpec * (1.0f - roughness) * 0.075f * sunColor * daylight +
        moonSpec * (1.0f - roughness) * 0.055f * moonColor);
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
    float3 relative = output.worldPosition;
    relative.xz -= cameraOriginXZ;
    output.cameraRelativePosition = relative;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    output.uv = input.uv * max(1.0f, input.instanceSize.x * 0.16f);
    output.surface = input.surface; output.assetId = input.assetId; output.visualFlags = input.visualFlags;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    const uint slice = textureSlice(input.surface, input.assetId, input.visualFlags);
    const float textureFootprint = max(length(ddx(input.uv)), length(ddy(input.uv)));
    const float stabilization = smoothstep(0.025f, 0.18f, textureFootprint);
    const float lodBias = lerp(0.80f, 2.10f,
        stabilization);
    const float4 detailedColor = buildingTextures.SampleBias(buildingSampler,
        float3(input.uv, (float)slice), lodBias);
    const float4 broadColor = buildingTextures.SampleLevel(buildingSampler,
        float3(input.uv, (float)slice), input.surface == SurfaceWindow ? 4.0f : 6.0f);
    // Wall photography contains excellent large forms but too much sub-pixel
    // detail for low-poly city scale. Roofs/foundations retain their original
    // sampling; facade and window surfaces blend toward a stable mip average.
    const float wallDetail = input.surface == SurfaceWindow ? lerp(0.66f, 0.30f, stabilization) :
        (input.surface == SurfaceWall ? lerp(0.24f, 0.08f, stabilization) : 1.0f);
    float4 color = float4(lerp(broadColor.rgb, detailedColor.rgb, wallDetail),
        detailedColor.a);
    color.rgb = applyVisualState(color.rgb, input.visualFlags);
    float3 normal=cross(ddx(input.cameraRelativePosition),ddy(input.cameraRelativePosition));
    normal*=rsqrt(max(dot(normal,normal),1.e-20f));
    if(dot(normal,-cameraRow2.xyz)<0.0f) normal=-normal;
    color.rgb = applyCityLighting(color.rgb, input.surface, input.visualFlags, input.worldPosition,normal);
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
        const float roomRandom = float(roomHash & 0xffffU) / 65535.0f;
        const float roomVariation = float((roomHash >> 16U) & 0xffU) / 255.0f;
        const float normalizedDay = lightPadding0;
        const uint use = input.assetId < 10U ? 0U : input.assetId < 20U ? 1U :
            input.assetId < 30U ? 2U : input.assetId < 40U ? 4U : 3U;
        float occupancy = 0.0f;
        float3 emissionTint = float3(1.0f, 0.82f, 0.58f);
        if (use == 0U) {
            occupancy = normalizedDay < 0.22f ? 0.32f :
                (normalizedDay > 0.72f ? 0.62f : 0.05f);
            emissionTint = lerp(float3(1.00f, 0.72f, 0.46f),
                float3(1.00f, 0.91f, 0.74f), roomVariation);
        } else if (use == 1U || use == 4U) {
            occupancy = normalizedDay < 0.20f ? 0.08f :
                (normalizedDay > 0.62f ? (use == 4U ? 0.56f : 0.48f) : 0.12f);
            emissionTint = lerp(float3(1.00f, 0.70f, 0.40f),
                float3(0.84f, 0.91f, 1.00f), roomVariation * 0.48f);
        } else if (use == 2U) {
            occupancy = normalizedDay < 0.24f || normalizedDay > 0.72f ? 0.16f : 0.08f;
            emissionTint = lerp(float3(1.00f, 0.65f, 0.36f),
                float3(0.76f, 0.88f, 1.00f), roomVariation);
        } else {
            occupancy = normalizedDay < 0.22f ? 0.08f :
                (normalizedDay < 0.34f ? 0.22f :
                (normalizedDay < 0.75f ? 0.55f :
                (normalizedDay < 0.88f ? 0.22f : 0.06f)));
            emissionTint = lerp(float3(0.80f, 0.90f, 1.00f),
                float3(1.00f, 0.82f, 0.56f), roomVariation);
        }
        if (roomRandom < occupancy) {
            // Keep energy above one in the HDR target so bloom receives only
            // actually occupied rooms instead of an entire luminous facade.
            color.rgb += emissionTint * lerp(0.78f, 1.24f, roomVariation) *
                nightFactor;
        }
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
        const float activeFloor = smoothstep(0.56f, 0.78f, occupied);
        const float warmth = float((farHash >> 16U) & 0xffU) / 255.0f;
        const float3 farTint = lerp(float3(1.00f, 0.66f, 0.38f),
            float3(1.00f, 0.88f, 0.67f), warmth);
        color.rgb += farTint * (0.028f + activeFloor * 0.22f) *
            farWindowBlend * nightFactor;
    }
    color.rgb = lerp(color.rgb, metroFogColor(), metroDistanceFog(input.worldPosition));
    const float informationViewStrength=informationViewStrengthValue();
    if (informationViewStrength > 0.001f) {
        const float luminance = dot(color.rgb, float3(0.299f, 0.587f, 0.114f));
        const float3 backdrop = luminance * float3(0.52f, 0.60f, 0.64f);
        color.rgb = lerp(color.rgb, backdrop, informationViewStrength);
    }
    if(cinemaEnabled() && input.surface==SurfaceWindow && color.a>=.999f) color.a=1.4f;
    return color;
}
