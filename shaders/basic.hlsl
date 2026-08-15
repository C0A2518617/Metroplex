struct VertexInput {
    float3 position : POSITION;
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
    if (value >= 10 && value <= 16) {
        float t = (value - 10) / 6.0f;
        return float4(0.10f + 0.18f * t, 0.22f + 0.30f * t, 0.12f + 0.12f * t, 1.0f);
    }
    if (value == 255) return float4(0.15f, 0.85f, 1.0f, 1.0f);
    // Normal roads are asphalt; only the congestion bands add restrained
    // color so the network remains legible without a data overlay.
    if (value == 0) return float4(0.13f, 0.15f, 0.18f, 1.0f);
    if (value == 1) return float4(0.28f, 0.34f, 0.24f, 1.0f);
    if (value == 2) return float4(0.78f, 0.55f, 0.18f, 1.0f);
    if (value == 3) return float4(0.78f, 0.24f, 0.16f, 1.0f);
    return float4(0.72f, 0.08f, 0.16f, 1.0f);
}

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float3 worldPosition : TEXCOORD0;
    nointerpolation uint traffic : TEXCOORD1;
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

static const float3 metroFogColor = float3(0.16f, 0.22f, 0.28f);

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

PixelInput main(VertexInput input) {
    PixelInput output;
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    output.color = trafficColor(input.traffic);
    output.worldPosition = input.position;
    output.traffic = input.traffic;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    if (clipEnabled != 0 &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
    float3 lit = input.color.rgb;
    if (input.traffic == 20 || input.traffic == 22 || input.traffic == 23) {
        float3 dpdx = ddx(input.worldPosition);
        float3 dpdy = ddy(input.worldPosition);
        float3 base_n = normalize(cross(dpdx, dpdy));
        if (base_n.y < 0.0f) base_n = -base_n;
        const float lod = saturate((cameraWorldHeight - 24.0f) / 160.0f);
        const uint seed = seedLo ^ seedHi;
        const float2 xz = input.worldPosition.xz;
        const float scale = input.traffic == 23 ? 3.5f : (input.traffic == 22 ? 8.0f : 14.0f);
        const float2 ripple_uv = input.traffic == 23 ? float2(xz.x * 0.45f, xz.y) : xz;
        const float hx = water_hash01(ripple_uv, seed, scale);
        const float hz = water_hash01(ripple_uv + float2(17.0f, -9.0f), seed ^ 0x9e3779b9U, scale * 1.7f);
        const float ripple = (1.0f - lod) * (input.traffic == 23 ? 0.18f : 0.10f);
        float3 normal = normalize(base_n + float3((hx - 0.5f) * ripple, 0.0f, (hz - 0.5f) * ripple));
        const float3 sun = normalize(float3(-0.35f, 0.82f, -0.42f));
        const float ndotl = saturate(dot(normal, sun));
        const float hemi = saturate(normal.y * 0.5f + 0.5f);
        // Match the water-class branch in terrain.hlsl. Detailed water may
        // replace only part of an Overview-classified river while pages stream;
        // a different albedo or light model exposes that page footprint as a
        // dark rectangle even when both meshes have complete coverage.
        const float spec = pow(saturate(dot(normal, normalize(sun + float3(0.0f, 1.0f, 0.0f)))), 48.0f);
        const float fresnel = pow(1.0f - saturate(normal.y), 5.0f);
        float3 albedo = input.traffic == 20 ? float3(0.07f, 0.22f, 0.42f) :
            (input.traffic == 22 ? float3(0.10f, 0.28f, 0.36f) : float3(0.08f, 0.20f, 0.28f));
        albedo *= lerp(0.92f + (hx - 0.5f) * 0.08f, 1.0f, lod);
        const float lighting = 0.48f + hemi * 0.20f + ndotl * 0.38f;
        const float highlight = spec * 0.16f + fresnel * 0.10f;
        lit = saturate(albedo * lighting + highlight);
    }
    if (debugMode == 0) {
        lit = lerp(lit, metroFogColor, metroDistanceFog(input.worldPosition));
    }
    return float4(lit, input.color.a);
}
