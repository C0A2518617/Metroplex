struct VertexInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    uint visual : TRAFFIC0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 materialAux : TEXCOORD2;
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

float terrain_hash01(float2 world, uint seed, float scale) {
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

float material_lod(float camera_height) {
    const float medium = smoothstep(18.0f, 48.0f, camera_height);
    const float far_d = smoothstep(48.0f, 140.0f, camera_height);
    const float extreme = smoothstep(140.0f, 420.0f, camera_height);
    return saturate(medium * 0.35f + far_d * 0.40f + extreme * 0.25f);
}

PixelInput main(VertexInput input) {
    PixelInput output;
    const uint type_bits = (input.visual >> 6) & 3;
    const float proximity = float((input.visual >> 3) & 7) / 7.0f;
    const float curvature = float(input.visual & 7) / 7.0f;
    const bool near_water = type_bits != 0;
    output.materialAux = float3(near_water ? (1.0f - proximity) : 0.0f, curvature, float(type_bits));
    output.worldPosition = input.position;
    output.worldNormal = normalize(input.normal);
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    if (clipEnabled != 0 &&
        input.worldPosition.x >= clipMinX && input.worldPosition.x <= clipMaxX &&
        input.worldPosition.z >= clipMinZ && input.worldPosition.z <= clipMaxZ) discard;
    float3 vertex_n = normalize(input.worldNormal);
    if (vertex_n.y < 0.0f) vertex_n = -vertex_n;
    float3 dpdx = ddx(input.worldPosition);
    float3 dpdy = ddy(input.worldPosition);
    float3 deriv_n = normalize(cross(dpdx, dpdy));
    if (deriv_n.y < 0.0f) deriv_n = -deriv_n;
    const float lod = material_lod(cameraWorldHeight);
    float3 normal = normalize(lerp(vertex_n, deriv_n, 0.35f * (1.0f - lod)));
    const float slope_deg = degrees(atan2(length(float2(normal.x, normal.z)), max(normal.y, 0.0f)));
    const uint seed = seedLo ^ seedHi;
    const float macro_noise = terrain_hash01(input.worldPosition.xz, seed, 160.0f);
    const float medium_noise = terrain_hash01(input.worldPosition.xz + float2(19.0f, -7.0f), seed ^ 0xa5a5a5a5U, 12.0f);
    const float far_macro = terrain_hash01(input.worldPosition.xz + float2(-11.0f, 23.0f), seed ^ 0xc3c3c3c3U, 320.0f);
    const float altitude = input.worldPosition.y - waterLevel;
    const float shore_packed = saturate(input.materialAux.x);
    const float curvature = saturate(input.materialAux.y);
    const uint water_type = uint(input.materialAux.z + 0.5f);

    float3 grass = float3(0.27f, 0.38f, 0.18f);
    float3 soil = float3(0.36f, 0.27f, 0.16f);
    float3 rock = float3(0.38f, 0.37f, 0.36f);
    float3 shore_col = float3(0.62f, 0.54f, 0.34f);
    float3 wet = float3(0.18f, 0.24f, 0.14f);
    float rock_start = 22.0f;
    float rock_full = 44.0f;
    float soil_start = 12.0f;
    float soil_full = 28.0f;
    float ocean_width = 14.0f;
    float lake_width = 8.0f;
    float river_width = 4.5f;
    float lowland_darken = 0.08f;
    float highland_desat = 0.22f;
    float highland_rock = 0.18f;
    float macro_strength = 0.08f;
    float medium_strength = 0.05f;
    if (fixture == 3) {
        grass = float3(0.32f, 0.46f, 0.22f);
        ocean_width = 22.0f;
        lake_width = 10.0f;
        lowland_darken = 0.14f;
        rock_start = 26.0f;
        rock_full = 48.0f;
    } else if (fixture == 4) {
        grass = float3(0.22f, 0.34f, 0.16f);
        wet = float3(0.14f, 0.22f, 0.12f);
        river_width = 7.0f;
        lowland_darken = 0.16f;
        macro_strength = 0.06f;
    } else if (fixture == 2) {
        grass = float3(0.24f, 0.32f, 0.16f);
        rock_start = 16.0f;
        rock_full = 36.0f;
        soil_start = 8.0f;
        soil_full = 22.0f;
        highland_desat = 0.34f;
        highland_rock = 0.32f;
        macro_strength = 0.10f;
    } else if (fixture == 1) {
        rock_start = 18.0f;
        rock_full = 40.0f;
        soil_start = 8.0f;
        soil_full = 24.0f;
        highland_rock = 0.22f;
    } else if (fixture == 0) {
        rock_start = 40.0f;
        rock_full = 60.0f;
        macro_strength = 0.05f;
        medium_strength = 0.03f;
    }

    float rock_f = smoothstep(rock_start, rock_full, slope_deg);
    float soil_f = smoothstep(soil_start, soil_full, slope_deg) * (1.0f - rock_f);
    const float highland = smoothstep(6.0f, 18.0f, altitude);
    rock_f = saturate(rock_f + highland * highland_rock * (0.75f + lod * 0.35f));
    const float shore_width = water_type == 1 ? ocean_width : (water_type == 3 ? river_width : lake_width);
    const bool height_shore_allowed = fixture == 3 || fixture == 4;
    const float height_shore = height_shore_allowed ?
        (1.0f - smoothstep(0.05f, max(0.5f, shore_width), max(0.0f, altitude))) : 0.0f;
    float shore_f = saturate(max(height_shore, shore_packed) * (1.0f - rock_f * 0.65f));
    soil_f *= (1.0f - shore_f);
    rock_f *= (1.0f - shore_f);
    const float grass_f = saturate(1.0f - soil_f - rock_f - shore_f);

    float3 color = lerp(grass, soil, soil_f / max(1.0e-4f, grass_f + soil_f));
    color = lerp(color, rock, rock_f);
    color = lerp(color, shore_col, shore_f);
    color = lerp(color, wet, shore_f * (water_type == 3 ? 0.65f : 0.45f));
    color *= 1.0f - (1.0f - smoothstep(0.5f, 4.0f, altitude)) * lowland_darken;
    const float luma = dot(color, float3(0.30f, 0.59f, 0.11f));
    color = lerp(color, luma.xxx, highland * highland_desat);
    const float detail = 1.0f - lod;
    color *= 0.92f + macro_noise * (macro_strength * 2.0f) * (1.0f - lod * 0.55f);
    color *= 0.94f + far_macro * (macro_strength * 1.6f);
    color *= 1.0f + (medium_noise - 0.5f) * medium_strength * 2.0f * detail;
    color *= (0.78f + curvature * 0.22f) * (1.0f - lod * 0.45f) + lod * 0.45f;
    color = saturate(color);

    const float3 sun = normalize(float3(-0.35f, 0.82f, -0.42f));
    const float ndotl = saturate(dot(normal, sun));
    const float hemi = saturate(normal.y * 0.5f + 0.5f);
    const float lighting = 0.30f + hemi * 0.20f + ndotl * 0.68f;
    float3 lit = saturate(color * lighting);
    const bool on_water = water_type != 0 && shore_packed >= 0.78f;
    if (on_water) {
        float3 water_col = water_type == 1 ? float3(0.07f, 0.22f, 0.42f) :
            (water_type == 3 ? float3(0.08f, 0.20f, 0.28f) : float3(0.10f, 0.28f, 0.36f));
        const float spec = pow(saturate(dot(normal, normalize(sun + float3(0.0f, 1.0f, 0.0f)))), 48.0f);
        const float fresnel = pow(1.0f - saturate(normal.y), 5.0f);
        lit = saturate(water_col * (0.42f + hemi * 0.20f + ndotl * 0.38f) + spec * 0.16f + fresnel * 0.10f);
    }

    float3 debug = lit;
    if (debugMode == 1) {
        debug = float3(soil_f * 0.55f + rock_f * 0.55f + shore_f * 0.85f,
            grass_f * 0.75f + soil_f * 0.35f + shore_f * 0.70f, rock_f * 0.55f);
    } else if (debugMode == 2) {
        const float t = saturate((altitude + 8.0f) / 24.0f);
        debug = float3(t, 0.20f + t * 0.55f, 1.0f - t);
    } else if (debugMode == 3) {
        const float t = saturate(slope_deg / 45.0f);
        debug = float3(t, 1.0f - t * 0.65f, 0.08f);
    } else if (debugMode == 4) {
        debug = normal * 0.5f + 0.5f;
    } else if (debugMode == 5) {
        debug = rock_f.xxx;
    } else if (debugMode == 6) {
        const float t = max(shore_packed, shore_f);
        debug = float3(0.10f + t * 0.20f, 0.25f + t * 0.45f, 0.35f + t * 0.55f);
    } else if (debugMode == 7) {
        debug = float3(lod, 1.0f - lod, 0.15f);
    } else if (debugMode == 8) {
        debug = macro_noise.xxx;
    } else if (debugMode == 9) {
        debug = float3(curvature, curvature * 0.85f, 0.20f);
    }
    return float4(debug, 1.0f);
}
