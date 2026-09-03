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

cbuffer SceneLightConstants : register(b3) {
    float4 lightRow0; float4 lightRow1; float4 lightRow2; float4 lightRow3;
    float2 lightOriginXZ; float shadowEnabled; float shadowStrength;
    float3 sunDirection; float shadowTexelSize;
    float shadowQuality; float daylight; float nightFactor; float lightPadding0;
    float3 sunColor; float informationViewStrength;
};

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
    if (surface == 0) {
        if (assetId <= 3) slice = 1 + (materialVariant % 4);
        else if (assetId >= 20 && assetId <= 22) slice = 2;
        else if (assetId >= 30 && assetId <= 31) slice = 4;
        else slice = (materialVariant % 2 == 0) ? 1 : 2;
    } else if (surface == 1) {
        const uint roofs[4] = {5, 8, 11, 12}; slice = roofs[roofVariant % 4];
    } else if (surface == 2) {
        slice = 14 + (windowVariant % 8);
    } else if (surface == 3) {
        slice = 22 + (materialVariant % 4);
    } else {
        slice = 12 + (materialVariant % 2);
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
    float samples = 0.0f;
    const int radius = shadowQuality > 1.5f ? 2 : 1;
    [loop] for (int y = -radius; y <= radius; ++y) [loop] for (int x = -radius; x <= radius; ++x) {
        if (shadowQuality < 0.5f && (x == 0 || y == 0)) continue;
        visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
            uv + float2(x, y) * shadowTexelSize, clip.z - 0.0008f);
        samples += 1.0f;
    }
    return lerp(1.0f, visibility / max(samples, 1.0f), shadowStrength);
}

float3 applyCityLighting(float3 color, uint surface, uint flags, float3 worldPosition) {
    // A cheap directional/hemisphere baseline keeps low-poly silhouettes readable
    // without a per-building shadow caster or an expensive global illumination pass.
    const float3 lightDirection = normalize(sunDirection);
    const float3 pseudoNormal = surface == 1 ? float3(0.0f, 1.0f, 0.0f) :
        surface == 2 ? float3(0.0f, 0.35f, -0.94f) : float3(-0.62f, 0.32f, -0.72f);
    const float diffuse = saturate(dot(normalize(pseudoNormal), lightDirection));
    const float ageLift = 1.0f + 0.04f * ((flags >> 4) & 3);
    const float shadow = shadowFactor(worldPosition, normalize(pseudoNormal));
    const float3 lighting = sceneAmbientColor() * (0.92f * ageLift) +
        sunColor * (diffuse * shadow * daylight * 0.72f);
    const float3 moonDirection = normalize(float3(-lightDirection.x, max(0.32f, lightDirection.y), -lightDirection.z));
    const float moonDiffuse = saturate(dot(normalize(pseudoNormal), moonDirection));
    const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
    const float roughness = surface == 1U ? 0.82f : (surface == 2U ? 0.42f : 0.68f);
    const float broadSpec = pow(saturate(dot(reflect(-lightDirection, normalize(pseudoNormal)), float3(0.0f, 1.0f, 0.0f))), 10.0f + roughness * 26.0f);
    const float moonSpec = pow(saturate(dot(reflect(-moonDirection, normalize(pseudoNormal)),
        float3(0.0f, 1.0f, 0.0f))), 10.0f + roughness * 26.0f);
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
    if (input.surface == 5U) {
        local.xz = input.position.xz * input.instanceSize.xz * scale;
        local.y = input.position.y * max(0.18f, input.foundationDepth);
    }
    const float3 rotated = float3(local.x * c - local.z * s, local.y, local.x * s + local.z * c);
    output.worldPosition = input.instancePosition + rotated;
    float3 relative = output.worldPosition;
    relative.xz -= cameraOriginXZ;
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
        float3(input.uv, (float)slice), input.surface == 2U ? 4.0f : 6.0f);
    // Wall photography contains excellent large forms but too much sub-pixel
    // detail for low-poly city scale. Roofs/foundations retain their original
    // sampling; facade and window surfaces blend toward a stable mip average.
    const float wallDetail = input.surface == 2U ? lerp(0.66f, 0.30f, stabilization) :
        (input.surface == 0U ? lerp(0.24f, 0.08f, stabilization) : 1.0f);
    float4 color = float4(lerp(broadColor.rgb, detailedColor.rgb, wallDetail),
        detailedColor.a);
    color.rgb = applyVisualState(color.rgb, input.visualFlags);
    color.rgb = applyCityLighting(color.rgb, input.surface, input.visualFlags, input.worldPosition);
    if (input.surface == 2U && nightFactor > 0.001f) {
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
    color.rgb = lerp(color.rgb, metroFogColor(), metroDistanceFog(input.worldPosition));
    if (informationViewStrength > 0.001f) {
        const float luminance = dot(color.rgb, float3(0.299f, 0.587f, 0.114f));
        const float3 backdrop = luminance * float3(0.52f, 0.60f, 0.64f);
        color.rgb = lerp(color.rgb, backdrop, informationViewStrength);
    }
    return color;
}
