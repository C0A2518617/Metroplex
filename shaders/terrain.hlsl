struct VertexInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float waterDepth : TEXCOORD0;
    float shoreDistance : TEXCOORD1;
    uint visual : TRAFFIC0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 materialAux : TEXCOORD2;
    float waterDepth : TEXCOORD3;
    float shoreDistance : TEXCOORD4;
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
    uint overviewMesh;
    float clipMinX;
    float clipMinZ;
    float clipMaxX;
    float clipMaxZ;
};

cbuffer RoadTextureConstants : register(b1) { uint roadTextureSliceCount; };
Texture2DArray roadTextures : register(t0);
SamplerState roadTextureSampler : register(s0);
Texture2D<float> directionalShadow : register(t1);
SamplerComparisonState shadowSampler : register(s1);
cbuffer SceneLightConstants : register(b3) {
    float4 lightRow0; float4 lightRow1; float4 lightRow2; float4 lightRow3;
    float2 lightOriginXZ; float shadowEnabled; float shadowStrength;
    float3 sunDirection; float shadowTexelSize;
    float shadowQuality; float daylight; float nightFactor; float lightPadding0;
    float3 sunColor; float informationWeatherPacked;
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

float shadowFactor(float3 worldPosition, float3 normal) {
    if (shadowEnabled < 0.5f) return 1.0f;
    float3 relative = worldPosition; relative.xz -= lightOriginXZ;
    const float4 world = float4(relative, 1.0f);
    const float4 clip = float4(dot(lightRow0, world), dot(lightRow1, world),
        dot(lightRow2, world), dot(lightRow3, world));
    const float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
    if (clip.z <= 0.0f || clip.z >= 1.0f || any(uv < 0.0f) || any(uv > 1.0f)) return 1.0f;
    const float bias = 0.0005f + (1.0f - saturate(dot(normal, sunDirection))) * 0.001f;
    float visibility = 0.0f;
    // Fixed quality kernels preserve tap positions, count and summation order.
    if (shadowQuality > 1.5f) {
        float filterRadius=cinemaEnabled()?cinemaShadowRadius(directionalShadow,uv,clip.z,shadowTexelSize):1.0f;
        [unroll] for (int y = -2; y <= 2; y += 1) {
            [unroll] for (int x = -2; x <= 2; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize * filterRadius, clip.z - bias);
            }
        }
        visibility /= 25.0f;
    }
    else if (shadowQuality < 0.5f) {
        [unroll] for (int y = -1; y <= 1; y += 2) {
            [unroll] for (int x = -1; x <= 1; x += 2) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - bias);
            }
        }
        visibility /= 4.0f;
    }
    else {
        [unroll] for (int y = -1; y <= 1; y += 1) {
            [unroll] for (int x = -1; x <= 1; x += 1) {
                visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                    uv + float2(x, y) * shadowTexelSize, clip.z - bias);
            }
        }
        visibility /= 9.0f;
    }

    // Fade the finite shadow atlas footprint instead of exposing its straight
    // border across distant terrain in a low-angle view.
    const float edge = min(min(uv.x,uv.y),min(1.0f-uv.x,1.0f-uv.y));
    return lerp(1.0f, visibility, shadowStrength*smoothstep(0.0f,0.10f,edge));
}

static const float overviewDepthSeparation = 0.75f;

float metroDistanceFog(float3 world_position) {
    // Keep street-level and block views crisp.  The activation ramp starts in
    // District and is complete at City, avoiding a visible zoom-band switch.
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

float3 land_cover_grass(float cover) {
    const float3 wetland = float3(0.16f, 0.30f, 0.17f);
    const float3 openLand = float3(0.29f, 0.40f, 0.18f);
    const float3 field = float3(0.34f, 0.43f, 0.17f);
    const float3 riparian = float3(0.105f, 0.265f, 0.115f);
    const float3 forest = float3(0.075f, 0.205f, 0.085f);
    const float3 sparse = float3(0.18f, 0.29f, 0.115f);
    const float3 rockGround = float3(0.20f, 0.25f, 0.14f);
    if (cover < 1.0f) return lerp(wetland, openLand, cover);
    if (cover < 2.0f) return lerp(openLand, field, cover - 1.0f);
    if (cover < 3.0f) return lerp(field, riparian, cover - 2.0f);
    if (cover < 4.0f) return lerp(riparian, forest, cover - 3.0f);
    if (cover < 5.0f) return lerp(forest, sparse, cover - 4.0f);
    return lerp(sparse, rockGround, saturate(cover - 5.0f));
}

float3 land_cover_soil(float cover) {
    const float3 wetland = float3(0.25f, 0.25f, 0.17f);
    const float3 openLand = float3(0.38f, 0.30f, 0.17f);
    const float3 field = float3(0.42f, 0.32f, 0.16f);
    const float3 riparian = float3(0.25f, 0.235f, 0.145f);
    const float3 forest = float3(0.22f, 0.205f, 0.13f);
    const float3 sparse = float3(0.31f, 0.255f, 0.145f);
    const float3 rockGround = float3(0.35f, 0.33f, 0.29f);
    if (cover < 1.0f) return lerp(wetland, openLand, cover);
    if (cover < 2.0f) return lerp(openLand, field, cover - 1.0f);
    if (cover < 3.0f) return lerp(field, riparian, cover - 2.0f);
    if (cover < 4.0f) return lerp(riparian, forest, cover - 3.0f);
    if (cover < 5.0f) return lerp(forest, sparse, cover - 4.0f);
    return lerp(sparse, rockGround, saturate(cover - 5.0f));
}

PixelInput main(VertexInput input) {
    PixelInput output;
    output.waterDepth = input.waterDepth;
    output.shoreDistance = input.shoreDistance;
    const uint type_bits = (input.visual >> 6) & 3;
    const float proximity = float((input.visual >> 3) & 7) / 7.0f;
    const float curvature = float(input.visual & 7) / 7.0f;
    const bool near_water = type_bits != 0;
    const uint dry_cover = (input.visual >> 3) & 7;
    // A negative third component distinguishes authored dry cover from water
    // without expanding the vertex format. Code 7 remains legacy-neutral.
    output.materialAux = float3(near_water ? (1.0f - proximity) : 0.0f,
        curvature, near_water ? float(type_bits) : -float(dry_cover + 1));
    // Overview vertices are deliberately stored below the detailed surface to
    // provide a stable depth layer. Reconstruct the logical surface height for
    // material evaluation so representation changes cannot reveal tile bounds.
    output.worldPosition = input.position;
    if (overviewMesh != 0) output.worldPosition.y += overviewDepthSeparation;
    output.worldNormal = normalize(input.normal);
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    // This plane is a loading backdrop, not geography. A plane placed relative
    // to the camera target can lie ABOVE a valley and hide its real river and
    // terrain indefinitely. Keep its projected footprint but put its depth
    // behind every real surface, including overview terrain.
    if (overviewMesh == 2) output.position.z = output.position.w * 0.999998f;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    float3 vertex_n = normalize(input.worldNormal);
    if (vertex_n.y < 0.0f) vertex_n = -vertex_n;
    float3 dpdx = ddx(input.worldPosition);
    float3 dpdy = ddy(input.worldPosition);
    float3 deriv_n = normalize(cross(dpdx, dpdy));
    if (deriv_n.y < 0.0f) deriv_n = -deriv_n;
    const float lod = material_lod(cameraWorldHeight);
    float3 normal = normalize(lerp(vertex_n, deriv_n, 0.35f * (1.0f - lod)));
    const float3 diagnostic_normal = normal;
    // At district scale the fine resident normals and the coarse overview
    // normals represent different sampling frequencies. Fade both to the same
    // map-scale lighting basis so a resident tile cannot read as a rectangle;
    // geometry and altitude coloration continue to carry large relief.
    // Block already exposes both the resident detail island and the Overview
    // backdrop. Unify their map-scale normal/altitude basis before that island
    // becomes visible; the former 500 m start left the H400 benchmark on two
    // distinct material models and outlined the resident footprint. Close
    // remains fully detailed, while the ramp completes before Block.
    const float representation_unification = (cinemaEnabled() ? 0.0f : 1.0f) * smoothstep(96.0f, 320.0f, cameraWorldHeight) *
        (1.0f - smoothstep(8500.0f, 10000.0f, cameraWorldHeight));
    // Preserve enough of the large-scale slope for hills and river terraces
    // to read at district scale. Full flattening hid virtually all relief
    // until only the distant mountain silhouette remained.
    // Coarse meshes carry macro normals sampled over 32-96 metres. Retain
    // those broad slopes while damping any residual representation mismatch;
    // flattening all the way to +Y removed the bands but also erased hills.
    normal = normalize(lerp(normal, float3(0.0f, 1.0f, 0.0f),
        representation_unification * 0.62f));
    const float slope_deg = degrees(atan2(length(float2(normal.x, normal.z)), max(normal.y, 0.0f)));
    // Widen material transitions by the screen-space slope footprint. This
    // keeps the low-poly silhouette while preventing one-pixel rock/soil
    // teeth on steep terrain and at resident/overview LOD boundaries.
    const float slope_filter = max(1.5f, fwidth(slope_deg) * (1.15f - lod * 0.35f));
    const uint seed = seedLo ^ seedHi;
    const float macro_noise = terrain_hash01(input.worldPosition.xz, seed, 160.0f);
    const float medium_noise = terrain_hash01(input.worldPosition.xz + float2(19.0f, -7.0f), seed ^ 0xa5a5a5a5U, 12.0f);
    const float far_macro = terrain_hash01(input.worldPosition.xz + float2(-11.0f, 23.0f), seed ^ 0xc3c3c3c3U, 320.0f);
    const float diagnostic_altitude = input.worldPosition.y - waterLevel;
    // Fine and overview interpolation can differ by a fraction of a metre at
    // their boundary. While both representations overlap, use the same neutral
    // lowland material altitude; once City disables detail, smoothly restore
    // the overview's real elevation coloration for map-scale relief.
    const float map_altitude = 4.0f;
    const float altitude = lerp(diagnostic_altitude, map_altitude,
        representation_unification * 0.55f);
    const float shore_packed = saturate(input.materialAux.x);
    const float curvature = saturate(input.materialAux.y);
    const float material_curvature = lerp(curvature, 0.5f,
        representation_unification);
    const uint water_type = input.materialAux.z > 0.0f ?
        uint(input.materialAux.z + 0.5f) : 0U;
    // Do not round this value: interpolation across the coarse overview mesh
    // is the land-cover transition filter. Integer classification here made
    // city-scale terraces look like nested low-resolution polygons.
    const float land_cover = input.materialAux.z < -0.5f ?
        clamp(-input.materialAux.z - 1.0f, 0.0f, 7.0f) : 7.0f;
    const bool authored_cover = water_type == 0U && land_cover < 6.75f;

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

    // V4 land cover is authored from hydrology and landform rather than a
    // second random texture mask. Keep the changes restrained enough for
    // zoning to read clearly, but make floodplain, wooded scarps and rocky
    // summits legible from both street and city scale.
    if (authored_cover) {
        // Land-cover codes are vertex metadata, so coarse overview triangles
        // otherwise reveal each interpolated class as a huge polygon stripe.
        // Fade them into the continuous macro material at map scale while
        // retaining full wetland/forest/rock identity near the ground.
        const float cover_detail = 1.0f - lod * 0.92f;
        grass = lerp(grass, land_cover_grass(land_cover), cover_detail);
        soil = lerp(soil, land_cover_soil(land_cover), cover_detail);
        macro_strength = lerp(0.055f, 0.085f,
            smoothstep(1.5f, 4.0f, land_cover) * cover_detail);
    }

    float rock_f = smoothstep(rock_start - slope_filter, rock_full + slope_filter, slope_deg);
    float soil_f = smoothstep(soil_start - slope_filter, soil_full + slope_filter, slope_deg) * (1.0f - rock_f);
    const float highland = smoothstep(6.0f, 18.0f, altitude);
    rock_f = saturate(rock_f + (cinemaEnabled() ? 0.0f : highland * highland_rock * (0.75f + lod * 0.35f)));
    // Class interpolation differs between resident and kilometre-scale
    // meshes. Even the residual 8% rock weight outlines whole page islands.
    // Cinematic rock exposure follows physical slope, not that vertex code.
    if (authored_cover && !cinemaEnabled()) rock_f = max(rock_f,
        smoothstep(5.15f, 6.0f, land_cover) * 0.72f * (1.0f - lod * 0.92f));
    const float shore_width = water_type == 1 ? ocean_width : (water_type == 3 ? river_width : lake_width);
    const bool height_shore_allowed = input.shoreDistance < 0 && (fixture == 3 || fixture == 4);
    const float height_shore = height_shore_allowed ?
        (1.0f - smoothstep(0.05f, max(0.5f, shore_width), max(0.0f, altitude))) : 0.0f;
    // Coarse overview vertices interpolate the packed 3-bit proximity over a
    // large footprint. Narrow only the material response at distance; water
    // classification below keeps using the unmodified packed value.
    // Keep the same material boundary at every zoom. World-space deposits
    // break up parallel shoreline stripes, never the actual water geometry.
    const float shore_patch = cinemaNoise(input.worldPosition.xz / 27.0f + 31.0f);
    const float shore_grain = cinemaNoise(input.worldPosition.xz / 5.3f - 9.0f);
    const float material_shore = input.shoreDistance >= 0 ?
        1.0f-smoothstep(2.0f, 9.0f+shore_patch*23.0f+shore_grain*3.0f,input.shoreDistance) :
        smoothstep(0.10f + shore_patch * 0.22f,0.60f + shore_grain * 0.08f, shore_packed);
    const float material_height_shore = height_shore * (1.0f - lod);
    float shore_f = saturate(max(material_height_shore, material_shore) * (1.0f - rock_f * 0.65f));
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
    float surface_roughness = 0.90f;
    if (roadTextureSliceCount >= 13U && detail > 0.0f) {
        const float2 groundUv = input.worldPosition.xz / 8.0f;
        const float footprint = max(length(ddx(groundUv)), length(ddy(groundUv)));
        const float textureFade = detail * (1.0f - representation_unification) *
            (1.0f - smoothstep(0.14f, 0.58f, footprint));
        // Compute gradients before material-dependent branches so mip selection
        // remains defined at material boundaries. Zero-weight layers contribute
        // nothing and do not need a texture fetch.

        const float2 groundDx = ddx(groundUv);
        const float2 groundDy = ddy(groundUv);
        const float2 dryUv = groundUv * 0.72f + 0.31f, soilUv = groundUv * 0.88f, sandUv = groundUv * 0.64f;
        const float2 dryDx = ddx(dryUv), dryDy = ddy(dryUv), soilDx = ddx(soilUv), soilDy = ddy(soilUv);
        const float2 sandDx = ddx(sandUv), sandDy = ddy(sandUv);
        const float2 rockUvX = input.worldPosition.zy / 6.5f, rockUvY = input.worldPosition.xz / 6.5f, rockUvZ = input.worldPosition.xy / 6.5f;
        const float2 rockDxX = ddx(rockUvX), rockDyX = ddy(rockUvX), rockDxY = ddx(rockUvY), rockDyY = ddy(rockUvY);
        const float2 rockDxZ = ddx(rockUvZ), rockDyZ = ddy(rockUvZ);
        const float dryAmount = saturate(highland * 0.48f + medium_noise * 0.28f);
        float4 meadowTex = 0.0f, dryTex = 0.0f, soilTex = 0.0f, sandTex = 0.0f, rockTex = 0.0f;
        [branch] if (grass_f > 0.0f) {
            meadowTex = roadTextures.SampleGrad(roadTextureSampler, float3(groundUv, 8.0f), groundDx, groundDy);
            dryTex = roadTextures.SampleGrad(roadTextureSampler,
                float3(dryUv, 9.0f), dryDx, dryDy);
        }
        [branch] if (soil_f > 0.0f) soilTex = roadTextures.SampleGrad(roadTextureSampler,
            float3(soilUv, 10.0f), soilDx, soilDy);
        [branch] if (shore_f > 0.0f) sandTex = roadTextures.SampleGrad(roadTextureSampler,
            float3(sandUv, 12.0f), sandDx, sandDy);
        [branch] if (rock_f > 0.0f) {
            float3 weights = pow(abs(normal), 4.0f);
            weights /= max(0.001f, weights.x + weights.y + weights.z);
            float4 rockX = 0.0f, rockY = 0.0f, rockZ = 0.0f;
            [branch] if (weights.x > 0.0f) rockX = roadTextures.SampleGrad(roadTextureSampler,
                float3(rockUvX, 11.0f), rockDxX, rockDyX);
            [branch] if (weights.y > 0.0f) rockY = roadTextures.SampleGrad(roadTextureSampler,
                float3(rockUvY, 11.0f), rockDxY, rockDyY);
            [branch] if (weights.z > 0.0f) rockZ = roadTextures.SampleGrad(roadTextureSampler,
                float3(rockUvZ, 11.0f), rockDxZ, rockDyZ);
            rockTex = rockX * weights.x + rockY * weights.y + rockZ * weights.z;
        }
        const float4 grassTex = lerp(meadowTex, dryTex, dryAmount);
        float4 materialTex = grassTex * grass_f + soilTex * soil_f +
            rockTex * rock_f + sandTex * shore_f;
        const float materialSum = max(0.001f, grass_f + soil_f + rock_f + shore_f);
        materialTex /= materialSum;
        const float texLuma = dot(materialTex.rgb, float3(0.30f, 0.59f, 0.11f));
        color *= lerp(1.0f.xxx, 0.68f + materialTex.rgb * 0.62f +
            (texLuma - 0.5f) * 0.10f, textureFade * 0.62f);
        surface_roughness = lerp(surface_roughness, materialTex.a, textureFade);
    }
    if (roadTextureSliceCount >= 6U && detail > 0.0f && grass_f > 0.05f) {
        const float2 grassUv = input.worldPosition.xz / 7.5f;
        const float footprint = max(length(ddx(grassUv)), length(ddy(grassUv)));
        const float grassSampleFade = grass_f * detail *
            (1.0f - representation_unification) *
            (1.0f - smoothstep(0.10f, 0.46f, footprint));
        const float3 grassTexture = roadTextures.Sample(roadTextureSampler,
            float3(grassUv, 5.0f)).rgb;
        const float textureLuma = dot(grassTexture, float3(0.30f, 0.59f, 0.11f));
        color *= lerp(1.0f.xxx, 0.74f + grassTexture * 0.52f +
            (textureLuma - 0.5f) * 0.12f, grassSampleFade * 0.42f);
    }
    color *= 0.92f + macro_noise * (macro_strength * 2.0f) * (1.0f - lod * 0.55f);
    color *= 0.94f + far_macro * (macro_strength * 1.6f);
    color *= 1.0f + (medium_noise - 0.5f) * medium_strength * 2.0f * detail;
    color *= (0.78f + material_curvature * 0.22f) * (1.0f - lod * 0.45f) + lod * 0.45f;
    // Lowland relief is only a few metres, so slope materials alone cannot
    // communicate it from district height. A restrained, continuous
    // elevation value ramp makes terraces and shallow drainage visible
    // without contour bands or changing the saved heightfield.
    const float lowland_relief = smoothstep(-0.5f, 13.0f, altitude);
    const float relief_strength = 0.10f * (1.0f - lod);
    color *= lerp(1.0f - relief_strength, 1.0f + relief_strength,
        lowland_relief);
    color = saturate(color);

    if (cinemaEnabled()) {
        // Continuous material variation survives mesh LOD changes. It never
        // modifies height, shore classification or simulation land cover.
        float medium=cinemaNoise(input.worldPosition.xz/19.0f+17.0f);
        float fine=cinemaNoise(input.worldPosition.xz/2.7f);
        float footprint=max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
        float fineFade=1.0f-smoothstep(.8f,5.0f,footprint);
        float3 meadow=cinemaMeadow(input.worldPosition.xz);
        meadow*=1.0f+(fine-.5f)*.10f*fineFade;
        // Fully replace the grass component. Retaining 8% of the legacy
        // vertex land-cover palette exposed each residency rectangle.
        color=lerp(color,meadow,grass_f);
        // Physical-scale alluvium, with a damp inner bank and a dry gravel
        // margin. Uses the authoritative shore classification, not altitude
        // alone, so a low inland field does not become an imaginary beach.
        const float gravel=cinemaNoise(input.worldPosition.xz/.24f);
        const float gravelFade=1-smoothstep(.12f,.65f,footprint);
        float3 bank=lerp(float3(.20f,.18f,.14f),float3(.32f,.30f,.24f),fine)*
            (1+(gravel-.5f)*.22f*gravelFade);
        if (roadTextureSliceCount >= 13U) {
            // Preserve real alluvium detail instead of painting it over with
            // a low-frequency grey procedural colour in Cinematic mode.
            const float2 uv = input.worldPosition.xz / 3.2f;
            const float3 stones = roadTextures.Sample(roadTextureSampler, float3(uv,12.0f)).rgb;
            const float3 rotated = roadTextures.Sample(roadTextureSampler,
                float3(float2(-uv.y,uv.x)*.73f+11.7f,12.0f)).rgb;
            const float3 alluvium = lerp(stones,rotated,smoothstep(.25f,.75f,medium));
            bank *= .48f + alluvium * 1.35f;
            normal = cinemaBump(normal,input.worldPosition,
                dot(alluvium,float3(.3f,.59f,.11f)),shore_f*.12f*fineFade);
        }
        color=lerp(color,bank,shore_f*.80f);
        color*=1.0f-shore_f*smoothstep(.35f,.75f,shore_packed)*.25f;
        surface_roughness=lerp(surface_roughness,.38f,shore_f*shore_packed);
        color*=.97f+medium*.06f;
        normal=cinemaBump(normal,input.worldPosition,fine,.10f*fineFade);
    }
    const float3 sun = normalize(sunDirection);
    const float ndotl = saturate(dot(normal, sun));
    const float hemi = saturate(normal.y * 0.5f + 0.5f);
    const float shadow = shadowFactor(input.worldPosition, normal);
    const float3 moonDirection = normalize(float3(-sun.x, max(0.32f, sun.y), -sun.z));
    const float moonNdotl = saturate(dot(normal, moonDirection));
    const float3 moonColor = float3(0.15f, 0.20f, 0.34f) * nightFactor;
    const float3 lighting = sceneAmbientColor() * (0.82f + hemi * 0.38f) +
        moonColor * moonNdotl * 0.22f +
        sunColor * (ndotl * 0.82f * shadow * daylight);
    // A restrained broad highlight gives rock and wet soil a readable value
    // response without another texture sample or a new render pass.
    const float specular_power = lerp(54.0f, 9.0f, saturate(surface_roughness));
    const float terrainSpec = pow(saturate(dot(reflect(-sun, normal), normalize(float3(0.0f, 1.0f, 0.0f)))), specular_power);
    const float moonSpec = pow(saturate(dot(reflect(-moonDirection, normal),
        normalize(float3(0.0f, 1.0f, 0.0f)))), 20.0f);
    const float wetness = weatherWetness();
    float3 lit = saturate(color * lighting +
        terrainSpec * (0.010f + (1.0f - surface_roughness) * 0.075f + highland * 0.012f) * sunColor * daylight +
        moonSpec * (0.012f + highland * 0.016f) * moonColor);
    if (cinemaEnabled()) {
        lit=color*cinemaAmbient(normal,daylight,nightFactor,wetness)+
            cinemaDirect(color,normal,-normalize(cameraRow2.xyz),sun,
                lerp(surface_roughness,.76f,wetness),.035f)*sunColor*3.5f*(1-wetness*.68f)*shadow*daylight+
            color*moonColor*moonNdotl*.20f;
    }
    const float national_lod = smoothstep(500000.0f, 900000.0f, cameraWorldHeight);
    const bool on_water = water_type != 0 &&
        (shore_packed >= 0.78f || national_lod > 0.0f);
    if (!on_water && national_lod < 1.0f) {
        // Damp soil and rock respond most on upward faces. Keep the highlight
        // broad and bounded so wet terrain reads as wet rather than metallic.
        const float rainFacing = saturate(normal.y * 0.86f + 0.14f);
        lit *= 1.0f - wetness * rainFacing * 0.13f;
        lit += (terrainSpec * sunColor * daylight + moonSpec * moonColor) *
            wetness * rainFacing * 0.085f;
    }
    if (on_water) {
        float3 water_col = water_type == 1 ? float3(0.07f, 0.22f, 0.42f) :
            (water_type == 3 ? float3(0.08f, 0.20f, 0.28f) : float3(0.10f, 0.28f, 0.36f));
        // The national presentation is effectively an orbital exposure. Deep
        // ocean should merge into the night background instead of reading as
        // the edge of a bright blue rectangular terrain tile.
        water_col = lerp(water_col, float3(0.004f, 0.012f, 0.045f), national_lod);
        const float spec = pow(saturate(dot(normal, normalize(sun + float3(0.0f, 1.0f, 0.0f)))), 48.0f);
        const float fresnel = pow(1.0f - saturate(normal.y), 5.0f);
        const float3 water_light = sceneAmbientColor() * (0.92f + hemi * 0.30f) +
            moonColor * moonNdotl * 0.30f +
            sunColor * (ndotl * 0.50f * daylight);
        lit = saturate(water_col * water_light +
            (spec * 0.16f + fresnel * 0.10f) * sunColor * daylight +
            (moonSpec * 0.12f + fresnel * 0.055f) * moonColor);
        // Match the orbital ocean to the night-sky clear color before tone
        // mapping.  This removes the rectangular DEM boundary without a
        // screenshot-only matte or post-process trick.
        const float coastalShelf = pow(saturate(shore_packed), 1.55f);
        const float oceanVariation = terrain_hash01(input.worldPosition.xz,
            seed ^ 0x4a504e34U, 76000.0f) - 0.5f;
        const float3 orbitalOcean = float3(0.025f, 0.040f, 0.085f) +
            coastalShelf * float3(0.004f, 0.014f, 0.016f) +
            coastalShelf * oceanVariation * float3(0.003f, 0.006f, 0.007f);
        lit = lerp(lit, orbitalOcean, national_lod);
        if (national_lod < .001f) {
            // Overview is normally orthographic and must retain a constant
            // view vector. Perspective uses the exact eye passed by the
            // renderer, in the same camera-relative coordinates as geometry.
            const bool perspective = dot(cameraRow3.xyz, cameraRow3.xyz) > 0.5f;
            const float3 terrainEyeRelative = float3(clipMinX, clipMinZ, clipMaxX);
            const float3 terrainPositionRelative = float3(
                input.worldPosition.x - cameraOriginXZ.x,
                input.worldPosition.y,
                input.worldPosition.z - cameraOriginXZ.y);
            const float3 overviewView = perspective ? normalize(
                terrainEyeRelative - terrainPositionRelative) :
                -normalize(cameraRow2.xyz);
            lit=cinemaWater(input.worldPosition.xz,overviewView,
                sun,sunColor,daylight,nightFactor,clipMaxZ,input.waterDepth);
        }
    }
    const float national_land_lod = national_lod;
    if (!on_water && national_land_lod > 0.0f) {
        // The source DEM is vertically exaggerated 4x for orbital readability.
        // Recover metres here instead of reusing the ordinary 6-18 m gameplay
        // highland ramp, which classified almost the entire country identically
        // and reduced the national view to one flat fill color.
        const float nationalHeightM = max(0.0f,
            (input.worldPosition.y - overviewDepthSeparation) * 0.25f);
        const float foothill = smoothstep(90.0f, 720.0f, nationalHeightM);
        const float mountain = smoothstep(550.0f, 1850.0f, nationalHeightM);
        const float alpine = smoothstep(1650.0f, 3100.0f, nationalHeightM);
        const float nationalSlope = saturate(length(normal.xz) * 1.45f);

        // Multi-kilometre variation reads as forest, agricultural plain and
        // bare upland at 1080p instead of screen-space grain. All terms are
        // stable in world coordinates, so captures remain deterministic.
        const float regionalCover = terrain_hash01(input.worldPosition.xz,
            seed ^ 0x4a504e31U, 42000.0f);
        const float forestCover = terrain_hash01(input.worldPosition.xz +
            float2(17000.0f, -9000.0f), seed ^ 0x4a504e32U, 13500.0f);
        const float fieldCover = terrain_hash01(input.worldPosition.xz +
            float2(-3100.0f, 7300.0f), seed ^ 0x4a504e33U, 5200.0f);

        const float3 agricultural = lerp(float3(0.070f, 0.118f, 0.046f),
            float3(0.105f, 0.112f, 0.055f), fieldCover);
        const float3 forest = lerp(float3(0.026f, 0.076f, 0.038f),
            float3(0.042f, 0.094f, 0.046f), regionalCover);
        const float3 upland = float3(0.068f, 0.082f, 0.058f);
        const float3 exposedRock = float3(0.105f, 0.108f, 0.102f);
        const float3 summit = float3(0.155f, 0.170f, 0.186f);
        const float wooded = saturate((0.35f + forestCover * 0.75f) *
            smoothstep(35.0f, 360.0f, nationalHeightM) * (1.0f - alpine));
        float3 aerialAlbedo = lerp(agricultural, forest, wooded);
        aerialAlbedo = lerp(aerialAlbedo, upland,
            foothill * (0.28f + nationalSlope * 0.42f));
        aerialAlbedo = lerp(aerialAlbedo, exposedRock,
            mountain * (0.24f + nationalSlope * 0.58f));
        aerialAlbedo = lerp(aerialAlbedo, summit, alpine * 0.72f);

        // A camera-side moon key and a weak opposing fill preserve both sides
        // of mountain ranges. This is DEM hillshade, not texture-baked relief,
        // so Honshu's spine and the Kyushu/Hokkaido ranges remain coherent.
        const float3 aerialKey = normalize(float3(-0.58f, 0.73f, -0.36f));
        const float3 aerialFill = normalize(float3(0.42f, 0.82f, 0.39f));
        const float keyLight = saturate(dot(normal, aerialKey));
        const float fillLight = saturate(dot(normal, aerialFill));
        const float reliefShade = 0.43f + keyLight * 0.74f + fillLight * 0.16f;
        const float landVariation = 0.88f + regionalCover * 0.16f +
            (fieldCover - 0.5f) * 0.08f;
        const float3 aerialExposure = aerialAlbedo * reliefShade * landVariation;
        lit = lerp(lit, aerialExposure, national_land_lod);
    }

    float3 debug = lit;
    if (debugMode == 1) {
        debug = float3(soil_f * 0.55f + rock_f * 0.55f + shore_f * 0.85f,
            grass_f * 0.75f + soil_f * 0.35f + shore_f * 0.70f, rock_f * 0.55f);
    } else if (debugMode == 2) {
        const float t = saturate((diagnostic_altitude + 8.0f) / 24.0f);
        debug = float3(t, 0.20f + t * 0.55f, 1.0f - t);
    } else if (debugMode == 3) {
        const float t = saturate(slope_deg / 45.0f);
        debug = float3(t, 1.0f - t * 0.65f, 0.08f);
    } else if (debugMode == 4) {
        debug = diagnostic_normal * 0.5f + 0.5f;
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
    if (debugMode == 0 && overviewMesh == 2) {
        // Loading ground participates in the same solar lighting as resident
        // terrain in every quality mode. An unlit green fill made the horizon
        // look like daylight at midnight and popped as terrain streamed in.
        // Keep its real material here; the post pass supplies distant haze.
        debug = lit;
        const float informationViewStrength = informationViewStrengthValue();
        if (informationViewStrength > 0.001f) {
            const float luminance = dot(debug, float3(0.299f, 0.587f, 0.114f));
            const float3 backdrop = informationViewStrength > 0.85f ?
                float3(0.48f,0.47f,0.45f) + luminance * 0.24f : luminance * float3(0.52f, 0.60f, 0.64f);
            debug = lerp(debug, backdrop,
                informationViewStrength);
        }
    } else if (debugMode == 0) {
        debug = lerp(debug, metroFogColor(), metroDistanceFog(input.worldPosition));
        const float informationViewStrength = informationViewStrengthValue();
        if (informationViewStrength > 0.001f) {
            const float luminance = dot(debug, float3(0.299f, 0.587f, 0.114f));
            const float3 backdrop = informationViewStrength > 0.85f ?
                float3(0.48f,0.47f,0.45f) + luminance * 0.24f : luminance * float3(0.52f, 0.60f, 0.64f);
            debug = lerp(debug, backdrop, informationViewStrength);
        }
    }
    // Resident terrain owns colour and depth. Stencil masks the coarse mesh
    // behind it, so shores must not blend with the low safety plane anymore.
    return float4(debug, 1.0f);
}
