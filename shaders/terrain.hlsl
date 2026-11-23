#if defined(METROPLEX_VIRTUAL_COMPACT)
#include "virtual_material_encoding.hlsli"
#endif
#include "information_view.hlsli"
#include "terrain_material_cache_layout.h"
#include "woodland_ecology.h"
#include "woodland_palette.hlsli"
#include "paddy_fields.h"
#include "../engine/graphics/terrain_visualization.h"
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
    // Interpolated membership, not an interpolated ordinal category.
    // x/y/z are riparian/dense/sparse woodland respectively.
    float3 woodlandWeights : TEXCOORD5;
    // x/y/z/w = dry/ocean/lake/river membership. VirtualBakeVS also calls
    // main(), so native and cached paths carry the same semantics.
    float4 waterKindWeights : TEXCOORD6;
};

#include "terrain_material_field.hlsli"

// Only the resident CPU route may assert this contract: every range either
// has all vertex waterDepth <= -1.5, or dry mesh semantics plus a matching
// global/local field proof. Thus on_water is false even with water tags on
// deep vertices. Unproven ranges/water suffixes use native PS; debug/cinema/
// information/visualization modes cannot select the resident PS. Baking still
// evaluates the complete field. Keep this guard coupled to that routing proof.
#if defined(METROPLEX_VIRTUAL_MATERIAL_RESIDENT) && defined(METROPLEX_SPECIALIZED_NORMAL_TERRAIN)
#define METROPLEX_RESIDENT_PROVEN_DRY 1
#endif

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
    float overviewDepthSeparation;
    uint overviewMesh;
    float clipMinX;
    float clipMinZ;
    float clipMaxX;
    float clipMaxZ;
    uint terrainVisualizationMode;
};

// Keep the b2 declaration and offsets unchanged. Only subsequent references
// specialize; the generic compile has no added runtime condition.
#if defined(METROPLEX_SPECIALIZED_NORMAL_TERRAIN)
#define debugMode 0U
#endif

cbuffer RoadTextureConstants : register(b1) { uint roadTextureSliceCount; };
Texture2DArray roadTextures : register(t0);
ByteAddressBuffer terrainShadowCoverage : register(t5);
SamplerState roadTextureSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);
#include "sun_shadow.hlsli"
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
#include "terrain_small_noise_prefix.hlsli"
#endif

float informationViewStrengthValue() { return fmod(informationWeatherPacked, 2.0f); }
float weatherWetness() { return fmod(floor(informationWeatherPacked * 0.5f + 0.0001f),2.0f); }
bool cinemaEnabled() {
#if defined(METROPLEX_SPECIALIZED_NORMAL_TERRAIN)
    return false;
#else
    return informationWeatherPacked >= 4.0f;
#endif
}
#include "cinematic.hlsli"
// Virtual material baking keeps the bound native cameraWorldHeight and
// gpuWorkTuning material parameters. CPU publication keys include their exact
// values; zoom/detail changes use original shading until the new tiles fill.


float3 sceneAmbientColor() {
    return lerp(float3(0.120f, 0.135f, 0.170f) * nightAmbientScale(),
        float3(0.255f, 0.305f, 0.375f), daylight) * sceneIndirectScale();
}

float3 metroFogColor() {
    return lerp(float3(0.025f, 0.040f, 0.085f),
        float3(0.16f, 0.22f, 0.28f), daylight);
}

float shadowFactor(float3 worldPosition, float3 normal) {
    return directionalShadowFactor(worldPosition, normal);
}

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

#include "terrain_mountain_relief.hlsli"

// Live terrain detail tiers. Low quality (.5) and a constrained GPU do no
// additional noise work; the second layer is reserved for the highest budget.
static const float TERRAIN_DETAIL_BUDGET_OFF = .50f;
static const float TERRAIN_DETAIL_BUDGET_FULL = .85f;
static const float TERRAIN_DETAIL_SECOND_LAYER = .90f;
static const float TERRAIN_DETAIL_HEIGHT_START = 300.0f;
static const float TERRAIN_DETAIL_HEIGHT_END = 1000.0f;
static const float TERRAIN_DETAIL_DISTANCE_START = 350.0f;
static const float TERRAIN_DETAIL_DISTANCE_END = 1000.0f;
static const float TERRAIN_DETAIL_NORMAL_STRENGTH = .16f;
static const float TERRAIN_DETAIL_CAVITY_STRENGTH = .09f;
static const float TERRAIN_DETAIL_MID_STRENGTH = .12f;

// Live mid/far presentation. The lowest terrain budget adds no noise work.
static const float FAR_TERRAIN_BUDGET_OFF = .50f;
static const float FAR_TERRAIN_BUDGET_FULL = .85f;
static const float FAR_TERRAIN_SECOND_LAYER = .75f;
static const float FAR_TERRAIN_DISTANCE_START = 14000.0f;
static const float FAR_TERRAIN_DISTANCE_END = 20000.0f;
static const float FAR_TERRAIN_MACRO_SCALE = 300.0f;
static const float FAR_TERRAIN_GULLY_SCALE = 65.0f;
static const float FAR_TERRAIN_NORMAL_STRENGTH = .24f;
static const float FAR_TERRAIN_GULLY_STRENGTH = .13f;
static const float FAR_TERRAIN_MATERIAL_STRENGTH = .34f;
static const float FAR_TERRAIN_CANOPY_STRENGTH = .38f;
static const float FAR_TERRAIN_FOREST_EDGE_STRENGTH = .20f;

float2 terrainPatchRotate(float2 value, uint quarterTurns) {
    if (quarterTurns == 1U) return float2(-value.y, value.x);
    if (quarterTurns == 2U) return -value;
    if (quarterTurns == 3U) return float2(value.y, -value.x);
    return value;
}

float2 terrainPatchRandom(int2 vertex, uint salt) {
    const uint h0 = hash_u32(asuint(vertex.x) ^
        hash_u32(asuint(vertex.y) ^ salt));
    const uint h1 = hash_u32(h0 ^ 0x9e3779b9U);
    return float2(float(h0 & 0xffffU), float(h1 & 0xffffU)) /
        65535.0f;
}

// Three overlapping samples on a triangular split avoid ever crossing the
// non-seamless source edges. Each patch has a stable rotation/offset, explicit
// gradients and smooth normalized weights, so camera motion cannot select a
// different mip or expose a square WRAP seam.
float4 sampleTerrainInteriorPatches(float2 worldXZ, float2 worldDx,
    float2 worldDy, float patchMetres, float slice, uint salt) {
    const float2 patchPosition = worldXZ / patchMetres;
    const int2 cell = int2(floor(patchPosition));
    const float2 f = frac(patchPosition);
    int2 vertices[3];
    float3 weights;
    if (f.x + f.y <= 1.0f) {
        vertices[0] = cell;
        vertices[1] = cell + int2(1, 0);
        vertices[2] = cell + int2(0, 1);
        weights = float3(1.0f - f.x - f.y, f.x, f.y);
    } else {
        vertices[0] = cell + int2(1, 1);
        vertices[1] = cell + int2(0, 1);
        vertices[2] = cell + int2(1, 0);
        weights = float3(f.x + f.y - 1.0f, 1.0f - f.x, 1.0f - f.y);
    }
    weights = weights * weights * (3.0f - 2.0f * weights);
    weights /= max(dot(weights, 1.0f.xxx), 1.0e-4f);
    const float2 patchDx = worldDx / patchMetres;
    const float2 patchDy = worldDy / patchMetres;
    float4 result = 0.0f;
    // Most pixels sit near one patch. Anisotropic reads are the costly part of
    // the terrain, so leave out corners that cannot visibly change the blend.
    weights = max(weights - .04f, 0.0f);
    weights /= max(dot(weights, 1.0f.xxx), 1.0e-4f);
    [unroll] for (uint index = 0U; index < 3U; ++index) {
        [branch] if (weights[index] <= 0.0f) continue;
        const float2 random = terrainPatchRandom(vertices[index], salt);
        const uint rotation = uint(floor(random.x * 4.0f)) & 3U;
        const float2 local = patchPosition - float2(vertices[index]);
        const float2 jitter = (random.yx - 0.5f) * 0.055f;
        const float2 uv = clamp(0.5f +
            terrainPatchRotate(local, rotation) * 0.30f + jitter,
            0.055f.xx, 0.945f.xx);
        const float2 uvDx = terrainPatchRotate(patchDx, rotation) * 0.30f;
        const float2 uvDy = terrainPatchRotate(patchDy, rotation) * 0.30f;
        result += roadTextures.SampleGrad(roadTextureSampler,
            float3(uv, slice), uvDx, uvDy) * weights[index];
    }
    return result;
}

// Ocean beaches use fine quartz sand; lake and river banks keep their own
// alluvium. Normalize in linear space because the array is sampled as sRGB.
float3 sampleTerrainShoreRelative(float2 xz, float2 dx, float2 dy,
    uint waterKind, uint seed) {
    const bool beach=waterKind==1U && roadTextureSliceCount>=25U;
    const float3 photo=sampleTerrainInteriorPatches(xz,dx,dy,
        terrain_surface_shore_patch_metres*(beach?1.0f:2.6f),
        beach?24.0f:12.0f,seed^0x414c4c55U).rgb;
    return photo/(beach?float3(.6770f,.5608f,.4205f):float3(.1782f,.1544f,.1264f));
}

// Rock and scree are projected on all three axes. Every projection uses
// interior patches because the generated source edges are not pixel-seamless.
float3 sampleTerrainTriplanar(float3 world, float3 worldDx,
    float3 worldDy, float3 baseNormal, float patchMetres,
    float slice, uint salt) {
    float3 weights = pow(abs(baseNormal), 4.0f);
    weights /= max(dot(weights, 1.0f.xxx), 1.0e-5f);
    // Smoothly remove weak axes and renormalize: no hard dominant-axis seam.
    const float cutoff = lerp(.0f,.045f,1-saturate(gpuWorkTuning.z));
    weights = max(0,weights-cutoff);
    weights /= max(dot(weights,1.0f.xxx),1.e-5f);
    float3 result=0;
    [branch] if(weights.x>0) result += weights.x*sampleTerrainInteriorPatches(world.zy,
        worldDx.zy,worldDy.zy,patchMetres,slice,salt^0x41U).rgb;
    [branch] if(weights.y>0) result += weights.y*sampleTerrainInteriorPatches(world.xz,
        worldDx.xz,worldDy.xz,patchMetres,slice,salt^0x53U).rgb;
    [branch] if(weights.z>0) result += weights.z*sampleTerrainInteriorPatches(world.xy,
        worldDx.xy,worldDy.xy,patchMetres,slice,salt^0x67U).rgb;
    return result;
}

float terrainReliefCorner(int3 cell) {
    uint value = hash_u32(asuint(cell.x) ^ 0x6e624eb7U);
    value = hash_u32(value ^ asuint(cell.y) * 0x9e3779b9U);
    value = hash_u32(value ^ asuint(cell.z) * 0x85ebca6bU);
    return float(value) * (1.0f / 4294967295.0f);
}

// A rotated 3D geological value field has irregular, joining level curves
// on a terrain surface. Its analytic gradient gives the same cracks to colour,
// normal and roughness. The old intersecting sine planes exposed a repeating
// square lattice on steep mountains, particularly when the detail fade grew.
float4 terrainStructuralRelief(float3 world, float metres) {
    const float3 p = float3(
        dot(world, float3(.82f, .31f, -.48f)),
        dot(world, float3(-.23f, .93f, .29f)),
        dot(world, float3(.53f, -.13f, .84f))) / metres;
    const int3 cell = int3(floor(p));
    const float3 f = frac(p);
    const float3 t = f * f * (3.0f - 2.0f * f);
    const float3 dt = 6.0f * f * (1.0f - f);
    const float a = terrainReliefCorner(cell);
    const float b = terrainReliefCorner(cell + int3(1, 0, 0));
    const float c = terrainReliefCorner(cell + int3(0, 1, 0));
    const float d = terrainReliefCorner(cell + int3(1, 1, 0));
    const float e = terrainReliefCorner(cell + int3(0, 0, 1));
    const float g = terrainReliefCorner(cell + int3(1, 0, 1));
    const float h = terrainReliefCorner(cell + int3(0, 1, 1));
    const float j = terrainReliefCorner(cell + int3(1, 1, 1));
    const float v00 = lerp(a, b, t.x);
    const float v10 = lerp(c, d, t.x);
    const float v01 = lerp(e, g, t.x);
    const float v11 = lerp(h, j, t.x);
    const float v0 = lerp(v00, v10, t.y);
    const float v1 = lerp(v01, v11, t.y);
    const float value = lerp(v0, v1, t.z);
    const float3 dv = float3(
        lerp(lerp(b - a, d - c, t.y),
            lerp(g - e, j - h, t.y), t.z) * dt.x,
        lerp(v10 - v00, v11 - v01, t.z) * dt.y,
        (v1 - v0) * dt.z);
    const float3 worldGradient = float3(
        dot(dv, float3(.82f, -.23f, .53f)),
        dot(dv, float3(.31f, .93f, -.13f)),
        dot(dv, float3(-.48f, .29f, .84f))) / metres;
    const float distance = abs(value - .5f);
    const float tCrack = saturate((distance - .045f) / .16f);
    const float plate = tCrack * tCrack * (3.0f - 2.0f * tCrack);
    const float derivative = 6.0f * tCrack * (1.0f - tCrack) /
        .16f * sign(value - .5f);
    return float4(worldGradient * derivative, plate);
}

float material_lod(float camera_height) {
    const float medium = smoothstep(18.0f, 48.0f, camera_height);
    const float far_d = smoothstep(48.0f, 140.0f, camera_height);
    const float extreme = smoothstep(140.0f, 420.0f, camera_height);
    return saturate(medium * 0.35f + far_d * 0.40f + extreme * 0.25f);
}

float3 land_cover_grass(float cover) {
    const float3 wetland = float3(0.16f, 0.30f, 0.17f);
    const float3 openLand = float3(0.225f, 0.30f, 0.165f);
    const float3 field = float3(0.255f, 0.33f, 0.178f);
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

// Metric ecological patches remain visible after photographic grass averages
// into its mip mean. Warp both axes before the smaller fields so a flat plain
// has irregular wet hollows, straw-coloured swards and occasional bare turf,
// rather than a second rectangular land-cover grid. Shared by both presets.
float3 landscapeMeadowTint(float2 worldXZ, float2 warp, float dryness,
    float bankMoisture, uint seed, float3 existingFields, float budgetMaterialBlend) {
    // The entire mosaic is already filtered away at this footprint.
    const float metricPixel = max(length(ddx(worldXZ)), length(ddy(worldXZ)));
    const float macroBlend = 1.0f - smoothstep(4.0f, 24.0f, metricPixel);
    [branch] if (macroBlend <= 0.0f) return 1.0f.xxx;
    // The caller's broad fields bend the domain. One read of the same fields at
    // the bent position replaces five value noises; a grid never shows through.
    // At a low material budget, reuse the existing coherent fields instead.
    // Both paths remain world-anchored and the uniform blend also makes the
    // virtual bake use the same tier as the native fallback.
    float3 fields = existingFields;
    [branch] if (budgetMaterialBlend < 1.0f) {
        const float2 domain = worldXZ + (warp - .5f) * 120.0f;
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
        float4 bentA,bentB;sampleTerrainNoisePrefix(domain,seed,bentA,bentB);
        const float3 bentFields = float3(bentA.x, bentA.w, bentB.y);
#else
        const float3 bentFields = float3(terrain_hash01(domain, seed, 160.0f),
            terrain_hash01(domain + float2(31.0f, -47.0f), seed ^ 0x47454f31U, 36.0f),
            terrain_hash01(domain + float2(7.0f, 19.0f), seed ^ 0x47454f33U, 12.0f));
#endif
        fields = lerp(bentFields, existingFields, budgetMaterialBlend);
    }
    const float region = fields.x, sward = fields.y, turf = fields.z;
    const float damp = smoothstep(.36f, .64f, region * .72f + sward * .28f + bankMoisture * .12f);
    const float straw = smoothstep(.44f, .65f, (1.0f - region) * .65f + sward * .35f + dryness * .10f);
    // Restrained hues: strong straw/damp contrast read as algae or blight
    // stains from the city camera rather than as a living meadow.
    float3 tint = lerp(float3(.95f, .98f, .92f), float3(.66f, .83f, .66f), damp * .80f);
    tint = lerp(tint, float3(1.15f, 1.08f, .82f), straw * .60f);
    const float worn = smoothstep(.64f, .85f, turf * .65f + sward * .35f) *
        (.08f + dryness * .24f) * (1.0f - damp);
    tint = lerp(tint, float3(1.06f, .93f, .79f), worn);
    // A shallow view compresses even broad meadow patches into thin horizon
    // stripes. Use the larger metric derivative to filter that anisotropic
    // footprint while retaining the full patch contrast on nearby ground.
    // Lightness carries most of the mosaic (mown and long sward), so the
    // plain has broad structure without returning to yellow/green stains.
    return lerp(1.0f.xxx, tint * (.82f + sward * .34f), macroBlend);
}

// Box-filtered coverage of a line of the given half width at `distance`
// metres from its centre, for a pixel `footprint` metres wide. Thin levees
// converge to their true area share instead of aliasing or vanishing.
float paddyLineCover(float distance, float halfWidth, float footprint) {
    const float w = max(footprint, 1.0e-3f);
    return saturate((min(distance + w * .5f, halfWidth) -
        max(distance - w * .5f, -halfWidth)) / w);
}

// Photo detail relative to the image's own mean (its smallest mip), so the
// texture adds structure without shifting the field's authored colour.
float3 paddyPhotoRelative(float2 xz, float2 dx, float2 dy, float patchMetres,
    float slice, uint salt) {
    const float3 photo = sampleTerrainInteriorPatches(xz, dx, dy, patchMetres, slice, salt).rgb;
    const float3 mean = roadTextures.SampleLevel(roadTextureSampler, float3(.5f, .5f, slice), 16.0f).rgb;
    return clamp(photo / max(mean, .01f.xxx), .45f.xxx, 1.65f.xxx);
}

// Settlement farmland areas follow the sample grid in the material field
// buffer (see append_terrain_farmland_areas). Out-of-range raw loads read 0.
uint paddyAreaSection() {
    const uint columns = terrainMaterialField.Load(16U);
    const uint rows = terrainMaterialField.Load(20U);
    const uint grid = (columns >= 2U && rows >= 2U) ? columns * rows * 3U : 0U;
    return (8U + grid) * 4U;
}
// Signed distance to an area's boundary in metres, positive inside.
float paddyAreaDistance(uint area, float2 p) {
    const uint count = min(terrainMaterialField.Load(area + 36U), 8U);
    bool inside = false;
    float nearest = 1.0e9f;
    float2 b = asfloat(terrainMaterialField.Load2(area + 40U + (count - 1U) * 8U));
    for (uint i = 0U; i < count; ++i) {
        const float2 a = asfloat(terrainMaterialField.Load2(area + 40U + i * 8U));
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
        const float2 e = b - a;
        const float t = saturate(dot(p - a, e) / max(dot(e, e), 1.0e-4f));
        nearest = min(nearest, length(p - (a + e * t)));
        b = a;
    }
    return inside ? nearest : -nearest;
}
// Byte address of the farmland area containing p, or 0xffffffff.
uint paddyFindArea(float2 p, out float edgeDistance) {
    edgeDistance = -1.0e9f;
    const uint section = paddyAreaSection();
    if (terrainMaterialField.Load(section) != 0x50414459U) return 0xffffffffU;
    const uint count = min(terrainMaterialField.Load(section + 4U), 48U);
    for (uint i = 0U; i < count; ++i) {
        const uint area = section + 8U + i * 104U;
        const float4 bounds = asfloat(terrainMaterialField.Load4(area));
        if (p.x < bounds.x || p.y < bounds.y || p.x > bounds.z || p.y > bounds.w) continue;
        const float d = paddyAreaDistance(area, p);
        if (d >= 0.0f) { edgeDistance = d; return area; }
    }
    return 0xffffffffU;
}

// Rice paddy albedo through the Japanese year (t = 0 on 1 January).
float3 paddyFieldAlbedo(float t, float draw, out float flood) {
    const float3 stubble = float3(.165f, .132f, .088f);
    const float3 tilled = float3(.105f, .082f, .058f);
    const float3 water = float3(.046f, .050f, .036f);
    const float3 seedling = float3(.062f, .120f, .040f);
    const float3 green = float3(.078f, .178f, .040f);
    const float3 golden = float3(.265f, .195f, .058f);
    const float3 straw = float3(.245f, .195f, .112f);
    // Each field is planted and harvested a few days apart.
    t = frac(t + (draw - .5f) * .03f);
    float3 c = stubble;
    c = lerp(c, tilled, smoothstep(.29f, .32f, t));
    c = lerp(c, water, smoothstep(.32f, .35f, t));
    c = lerp(c, seedling, smoothstep(.38f, .44f, t));
    c = lerp(c, green, smoothstep(.44f, .52f, t));
    c = lerp(c, golden, smoothstep(.62f, .70f, t));
    c = lerp(c, straw, smoothstep(.73f, .77f, t));
    c = lerp(c, stubble, smoothstep(.80f, .92f, t));
    // Some fields are ploughed over winter: dark turned soil among stubble.
    const float fallow = 1.0f - smoothstep(.29f, .32f, t) * (1.0f - smoothstep(.84f, .92f, t));
    c = lerp(c, tilled * 1.15f, fallow * step(frac(draw * 5.17f), .32f));
    flood = smoothstep(.32f, .35f, t) * (1.0f - smoothstep(.40f, .50f, t));
    // Variety, soil and water management: no two fields share a shade, and
    // growing fields lean yellow-green or blue-green by cultivar and age.
    const float growing = smoothstep(.40f, .48f, t) * (1.0f - smoothstep(.64f, .70f, t));
    c *= lerp(1.0f.xxx, lerp(float3(1.10f, 1.02f, .80f), float3(.86f, .98f, 1.12f), frac(draw * 7.31f)), growing);
    return c * (.80f + draw * .38f);
}

// Ecological colour is a world-space property, independent of camera/mesh
// LOD and quality. Only one-hot woodland endpoints may contribute here;
// interpolating ordinal land-cover codes would invent forest on field/rock
// boundaries. These broad variations remain stable after leaf detail fades.
float3 woodlandFloorAlbedo(float3 normalizedWoodland, float2 worldXZ) {
    // Litter and low undergrowth retain their material identity even when
    // individual crowns become subpixel. Bright meadow between tiny crowns
    // previously made the entire forest look like a stippled bare hillside.
    const float3 riparianFloor = float3(.090f, .125f, .065f);
    const float3 denseForestFloor = float3(.085f, .110f, .060f);
    const float3 sparseForestFloor = float3(.125f, .160f, .080f);
    float3 woodlandFloor = riparianFloor * normalizedWoodland.x +
        denseForestFloor * normalizedWoodland.y +
        sparseForestFloor * normalizedWoodland.z;
    const float2 floorDomain = worldXZ + float2(
        cinemaNoise(worldXZ / 181.0f + 19.0f),
        cinemaNoise(worldXZ / 157.0f - 37.0f)) * 44.0f;
    const float woodlandBroad = cinemaNoise(floorDomain / 74.0f +
        float2(29.0f, -17.0f));
    const float woodlandRegion = cinemaNoise(floorDomain / 230.0f +
        float2(-11.0f, 37.0f));
    const float woodlandGap = cinemaNoise(floorDomain / 24.0f +
        float2(13.0f, -29.0f));
    // Mossy hollows and warm litter beds make connected material masses;
    // finer litter comes from the source texture only while it is resolved.
    woodlandFloor *= .68f + woodlandBroad * .30f +
        woodlandRegion * .16f + woodlandGap * .18f;
    woodlandFloor *= lerp(float3(.66f, .90f, .78f), float3(1.38f, 1.08f, .72f),
        smoothstep(.27f, .71f, woodlandRegion * .58f + woodlandBroad * .42f));
    const float litterBed = smoothstep(.47f, .77f, woodlandGap * .65f + woodlandBroad * .35f);
    woodlandFloor = lerp(woodlandFloor, float3(.091f, .071f, .039f) *
        (.72f + woodlandBroad * .38f), litterBed * .38f);
    // Pale needles, sand and coastal undergrowth keep a pine forest floor
    // legible through its canopy without lifting inland forests globally.
    if(fixture==3U) woodlandFloor*=float3(1.38f,1.38f,1.30f);
    return woodlandFloor;
}

float woodlandSurfaceCover(float3 worldPosition, uint seed) {
    const float canopy = woodland_canopy(worldPosition.x, worldPosition.z, seed);
    const float footprint = max(length(ddx(worldPosition)), length(ddy(worldPosition)));
    // Small sunlit gaps converge to their ecological area mean as their
    // rims become only a few pixels wide. Otherwise a distant continuous
    // woodland becomes a repeating field of bright meadow polka dots.
    // Keep this identical for material fill/read and live ambient lighting.
    const float gapFade = smoothstep(1.5f, 6.0f, footprint);
    return .18f + .82f * lerp(canopy, .89f, gapFade);
}

PixelInput main(VertexInput input) {
    PixelInput output;
    output.waterDepth = input.waterDepth;
    output.shoreDistance = input.shoreDistance;
    const uint type_bits = (input.visual >> 6) & 3;
    output.waterKindWeights = terrainSurfaceWaterWeights(type_bits);
    const float proximity = float((input.visual >> 3) & 7) / 7.0f;
    const float curvature = float(input.visual & 7) / 7.0f;
    const bool near_water = type_bits != 0;
    const uint dry_cover = (input.visual >> 3) & 7;
    // A negative third component distinguishes authored dry cover from water
    // without expanding the vertex format. Code 7 remains legacy-neutral.
    output.materialAux = float3(near_water ? (1.0f - proximity) : 0.0f,
        curvature, near_water ? float(type_bits) : -float(dry_cover + 1));
    output.woodlandWeights = near_water ? 0.0f.xxx : float3(
        dry_cover == 3U ? 1.0f : 0.0f,
        dry_cover == 4U ? 1.0f : 0.0f,
        dry_cover == 5U ? 1.0f : 0.0f);
    // Legacy overview meshes may be lowered; V6 uses stencil ownership at the
    // exact terrain height. Only undo the offset actually present in this mesh.
    output.worldPosition = input.position;
    if (overviewMesh == 1) output.worldPosition.y += overviewDepthSeparation;
    output.worldNormal = normalize(input.normal);
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    // Every terrain representation has geographic height and real depth.
    // Stencil ownership, not a forced far-plane Z, gives detail priority.
    return output;
}

// Ground representation ownership is geographic in the light pass. Screen
// stencil ownership cannot be reused from the view camera's projection.
void terrainShadowPS(PixelInput input) {
    const uint columns = terrainShadowCoverage.Load(16U);
    const uint rows = terrainShadowCoverage.Load(20U);
    if (columns == 0U || rows == 0U) return;
    const float2 origin = asfloat(terrainShadowCoverage.Load2(0U));
    const float2 spacing = asfloat(terrainShadowCoverage.Load2(8U));
    const int2 cell = int2(floor((input.worldPosition.xz-origin)/spacing));
    if (any(cell < 0) || cell.x >= int(columns) || cell.y >= int(rows)) return;
    const uint stride = terrainShadowCoverage.Load(24U);
    const uint mask = terrainShadowCoverage.Load(
        (8U + uint(cell.y)*stride + uint(cell.x)/32U)*4U);
    if ((mask & (1U << (uint(cell.x)&31U))) != 0U) discard;
}

#if defined(METROPLEX_TERRAIN_MATERIAL_READ)
Texture2D<float4> terrainCachedColor : register(t12);
Texture2D<float4> terrainCachedNormal : register(t13);
Texture2D<uint2> terrainCachedAux : register(t14);
#endif
#if defined(METROPLEX_TERRAIN_MATERIAL_WRITE)
static float4 terrainMaterialColor;
static float4 terrainMaterialNormal;
static uint2 terrainMaterialAux;
#endif

#if defined(METROPLEX_VIRTUAL_MATERIAL_READ)
Texture2DArray<float4> virtualColors:register(t12);
Texture2DArray<float4> virtualNormals:register(t13);
ByteAddressBuffer virtualPages:register(t14);
cbuffer VirtualMaterialConstants:register(b5) {float4 virtualTile;float4 virtualHeight;uint4 virtualAddress;};
#endif

// These are the terrain versions of the shared snow filters. At an overview
// footprint the fine fields have exactly zero weight; avoid evaluating their
// noise in that case while retaining the same continuous coverage and bump.
float terrainSnowPatchCoverage(float cover, float3 worldPosition, float scale) {
    if (cover <= .001f) return 0.0f;
    const float2 uv = worldPosition.xz / scale;
    const float footprint = max(length(ddx(uv)), length(ddy(uv)));
    const float detailWeight = 1.0f - smoothstep(.28f, .92f, footprint);
    float detail = .5f;
    [branch] if (detailWeight > 0.0f) {
        const float broad = cinemaNoise(uv + 113.0f);
        const float fine = cinemaNoise(uv * 3.7f - 19.0f);
        detail = lerp(.5f, broad * .73f + fine * .27f, detailWeight);
    }
    const float threshold = lerp(.19f, .68f, detail);
    return smoothstep(threshold - .21f, threshold + .21f, cover) *
        smoothstep(0.0f, .18f, cover);
}

float terrainSnowMicroRelief(float2 worldXZ, float scale) {
    const float2 uv = worldXZ / scale;
    const float footprint = max(length(ddx(uv)), length(ddy(uv)));
    const float detailWeight = 1.0f - smoothstep(.22f, .70f, footprint);
    [branch] if (detailWeight <= 0.0f) return 0.0f;
    return (cinemaNoise(uv - 21.0f) - .5f) * detailWeight;
}

static const float VIRTUAL_PHOTO_BIAS = .22f;

float4 mainPS(PixelInput input) : SV_TARGET {

#if defined(METROPLEX_TERRAIN_MATERIAL_READ) || defined(METROPLEX_VIRTUAL_MATERIAL_READ)
    // Only selected with the exact fill camera/geometry/material dependencies,
    // normal debug mode, no information overlay and no terrain visualization.
    // R32G32B32A32_FLOAT preserves every cached FP32 bit; no reprojection/filter.
#if defined(METROPLEX_VIRTUAL_MATERIAL_READ)
    // CPU certifies every tile touched by this index range against this
    // frame's immutable page-table snapshot. No old-camera/Jacobian checks.
    const float2 relative=(input.worldPosition.xz-virtualTile.xy)/virtualTile.z;
    const uint maxCell=max(1U,virtualAddress.y)-1U;
    const uint2 cell=min(uint2(max(0.0f.xx,floor(relative))),uint2(maxCell,maxCell));
    const uint slot=virtualPages.Load(4U*(virtualAddress.x+cell.y*virtualAddress.y+cell.x))-1U;
    const float2 uv=(frac(relative)*256.0f+32.0f)/320.0f;
    const float2 dx=ddx(input.worldPosition.xz)*(256.0f/(320.0f*virtualTile.z));
    const float2 dy=ddy(input.worldPosition.xz)*(256.0f/(320.0f*virtualTile.z));
    float4 materialColor=virtualColors.SampleGrad(roadTextureSampler,float3(uv,slot),dx,dy);
    float4 materialNormal=virtualNormals.SampleGrad(roadTextureSampler,float3(uv,slot),dx,dy);
#if defined(METROPLEX_VIRTUAL_COMPACT)
    materialColor.a=materialNormal.w;
    materialNormal=float4(virtualDecodeNormal(materialNormal.xy),materialNormal.z);
#elif defined(METROPLEX_VIRTUAL_PACKED_NORMAL)
    materialNormal.xyz=materialNormal.xyz*2.0f-1.0f;
#endif
#else
    const int3 pixel = int3(int2(input.position.xy), 0);
    const float4 materialColor = terrainCachedColor.Load(pixel);
    const float4 materialNormal = terrainCachedNormal.Load(pixel);
    const uint2 materialAux = terrainCachedAux.Load(pixel);
#endif
    // Cached material colour/normal do not include the field-adjusted
    // curvature and woodland membership used by live ambient lighting.
    // Reconstruct those semantics on every read route, including certified
    // dry virtual tiles, using the exact same field blend as the fill pass.
    // The field-normal result is unused here; lighting keeps the cached normal.
    applyTerrainMaterialField(input,waterLevel,fixture==5U||fixture==6U);
    input.woodlandWeights *= woodlandSurfaceCover(input.worldPosition, seedLo ^ seedHi);
    float3 color = materialColor.rgb;
    float surface_roughness = materialColor.a;
    float3 normal = materialNormal.xyz;
#if defined(METROPLEX_VIRTUAL_MATERIAL_READ)
    normal=normalize(normal);
#endif
    const float grass_f = materialNormal.w;
    // Both scalars are nonnegative [0,1]. Preserve their complete magnitude
    // bits and use their otherwise-zero sign bits for the 2-bit water type.
#if defined(METROPLEX_VIRTUAL_MATERIAL_READ)
    const float highland=smoothstep(70.0f,650.0f,input.worldPosition.y-waterLevel);
#if defined(METROPLEX_RESIDENT_PROVEN_DRY)
    const float shore_packed=0.0f;
    const uint water_type=0U;
#else
    const float shore_packed=saturate(input.materialAux.x);
    const uint water_type=terrainSurfaceWaterKind(input.waterKindWeights);
#endif
#else
    const float highland = asfloat(terrain_aux_magnitude(materialAux.x));
    const float shore_packed = asfloat(terrain_aux_magnitude(materialAux.y));
    const uint water_type = terrain_aux_type(materialAux.x,materialAux.y);
#endif
    const uint seed = seedLo ^ seedHi;
    const float altitude = input.worldPosition.y - waterLevel;
    const float diagnostic_altitude = altitude;
    const float3 diagnostic_normal = normal;
    const float lod = material_lod(cameraWorldHeight);
    // References remain syntactically valid in constant-dead debug branches.
    const float soil_f=0, rock_f=0, shore_f=0, slope_deg=0, macro_noise=0, curvature=0;
#else
    const float fieldBlend=applyTerrainMaterialField(input,waterLevel,fixture==5U||fixture==6U);
    input.woodlandWeights *= woodlandSurfaceCover(input.worldPosition, seedLo ^ seedHi);
    // Smooth macro vertex normals only. The former screen-derivative facet
    // blend exposed every mesh triangle as a flat low-poly face up close.
    float3 normal = normalize(input.worldNormal);
    if (normal.y < 0.0f) normal = -normal;
    const float3 dpdx = ddx(input.worldPosition);
    const float3 dpdy = ddy(input.worldPosition);
    const float lod = material_lod(cameraWorldHeight);
    const float metresPerPixel = max(length(dpdx), length(dpdy));
    // Keep nearby slopes detailed past 420 m camera height while letting
    // distant coarse pixels blend smoothly based on screen footprint.
    const float surfaceLod = saturate(max(
        smoothstep(0.35f, 4.5f, metresPerPixel),
        min(lod, 0.35f) + 0.65f * smoothstep(1200.0f, 5500.0f, cameraWorldHeight)));
    const float3 diagnostic_normal = normal;
    // The budget is uniform and included in the virtual material cache key.
    // Do not use camera height or pixel footprint to select this tier: the
    // screen-density cache may retain a bake across a zoom, and its texel
    // footprint differs from the native draw. Diagnostic/cinematic views and
    // high budgets retain the original fields. Near-field photos still use
    // their existing distance and texture-footprint filters at every budget.
    const float budgetMaterialBlend = debugMode == 0U && !cinemaEnabled() ?
        1.0f - smoothstep(.75f, .90f, gpuWorkTuning.z) : 0.0f;
    // Both representations now carry geographic macro normals. Keep their
    // physical slope: fading normals toward +Y with zoom erased mountain
    // relief and simultaneously changed the rock/soil classification.
    const float slope_deg = degrees(atan2(length(float2(normal.x, normal.z)), max(normal.y, 0.0f)));
    // Widen material transitions by the screen-space slope footprint. This
    // keeps the low-poly silhouette while preventing one-pixel rock/soil
    // teeth on steep terrain and at resident/overview LOD boundaries.
    const float slope_filter = max(1.5f, fwidth(slope_deg) * (1.15f - surfaceLod * 0.35f));
    const uint seed = seedLo ^ seedHi;
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    float4 prefixA,prefixB;sampleTerrainNoisePrefix(input.worldPosition.xz,seed,prefixA,prefixB);
    const float macro_noise=prefixA.x;
#else
    const float macro_noise = terrain_hash01(input.worldPosition.xz, seed, 160.0f);
#endif
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float medium_noise=prefixA.y;
#else
    const float medium_noise = terrain_hash01(input.worldPosition.xz + float2(19.0f, -7.0f), seed ^ 0xa5a5a5a5U, 12.0f);
#endif
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float far_macro=prefixA.z;
#else
    const float far_macro = terrain_hash01(input.worldPosition.xz + float2(-11.0f, 23.0f), seed ^ 0xc3c3c3c3U, 320.0f);
#endif
    // Midscale geology survives texture mip fade: roughly 12, 36 and 78 m
    // coherent patches on real world coordinates, never mesh triangle IDs.
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float terrainPatch36=prefixA.w;
#else
    const float terrainPatch36 = terrain_hash01(input.worldPosition.xz +
        float2(31.0f, -47.0f), seed ^ 0x47454f31U, 36.0f);
#endif
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float terrainPatch78=prefixB.x;
#else
    const float terrainPatch78 = terrain_hash01(input.worldPosition.xz +
        float2(-93.0f, 57.0f), seed ^ 0x47454f32U, 78.0f);
#endif
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float terrainPatch12=prefixB.y;
#else
    const float terrainPatch12 = terrain_hash01(input.worldPosition.xz +
        float2(7.0f, 19.0f), seed ^ 0x47454f33U, 12.0f);
#endif
    const float diagnostic_altitude = input.worldPosition.y - waterLevel;
    const float altitude = diagnostic_altitude;
    const float shore_packed = saturate(input.materialAux.x);
    const float curvature = saturate(input.materialAux.y);
    const float material_curvature = lerp(curvature, 0.5f, surfaceLod * 0.5f);
    const uint water_type = terrainSurfaceWaterKind(input.waterKindWeights);
    // Do not round this value: interpolation across the coarse overview mesh
    // is the land-cover transition filter. Integer classification here made
    // city-scale terraces look like nested low-resolution polygons.
    const float land_cover = terrain_surface_dry_cover(input.materialAux.z,
        input.waterKindWeights.x, input.waterKindWeights.y,
        input.waterKindWeights.z, input.waterKindWeights.w);
    const float authored_cover_weight = terrain_surface_authored_cover_weight(
        input.waterKindWeights.x, land_cover);

    float3 grass = float3(0.235f, 0.30f, 0.16f);
    float3 soil = float3(0.36f, 0.27f, 0.16f);
    float3 rock = float3(0.38f, 0.37f, 0.36f);
    float3 shore_col = float3(0.32f, 0.26f, 0.16f);
    float3 wet = float3(0.18f, 0.24f, 0.14f);
    float rock_start = 22.0f;
    float rock_full = 44.0f;
    float soil_start = 12.0f;
    float soil_full = 28.0f;
    float ocean_width = 14.0f;
    float lake_width = 16.0f;
    float river_width = 4.5f;
    float lowland_darken = 0.08f;
    float highland_desat = 0.10f;
    float highland_rock = 0.18f;
    float macro_strength = 0.08f;
    float medium_strength = 0.05f;
    if (fixture == 3 || fixture == 5 || fixture == 6 || fixture == 7) {
        grass = float3(0.235f, 0.33f, 0.19f);
        ocean_width = 100.0f;
        lake_width = 20.0f;
        lowland_darken = 0.14f;
        rock_start = 26.0f;
        rock_full = 48.0f;
    } else if (fixture == 4) {
        grass = float3(0.205f, 0.285f, 0.155f);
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
        highland_desat = 0.16f;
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
    if (authored_cover_weight > 0.0f) {
        // Land-cover codes are vertex metadata, so coarse overview triangles
        // otherwise reveal each interpolated class as a huge polygon stripe.
        // Fade them into the continuous macro material at map scale while
        // retaining full wetland/forest/rock identity near the ground.
        const float cover_detail = (1.0f - surfaceLod * 0.92f) * authored_cover_weight;
        grass = lerp(grass, land_cover_grass(land_cover), cover_detail);
        soil = lerp(soil, land_cover_soil(land_cover), cover_detail);
        const float authored_macro = lerp(0.055f, 0.085f,
            smoothstep(1.5f, 4.0f, land_cover) * (1.0f - surfaceLod * 0.92f));
        macro_strength = lerp(macro_strength, authored_macro, authored_cover_weight);
    }

    // Height, slope, drainage and the sampled bank own the broad grass hue.
    // A small world-anchored residual avoids a uniform contour, without
    // painting unrelated dark-green islands over flat ground.
    const float bankMoisture = input.shoreDistance >= 0.0f ?
        1.0f - smoothstep(4.0f, 90.0f, input.shoreDistance) : 0.0f;
    const float regionalDryness = saturate(.28f +
        smoothstep(20.0f, 440.0f, altitude) * .43f +
        smoothstep(8.0f, 36.0f, slope_deg) * .16f +
        (material_curvature - .5f) * .16f - bankMoisture * .24f +
        (far_macro - .5f) * .13f);
    const float uplandMeadow = smoothstep(45.0f,460.0f,altitude) *
        (1.0f-smoothstep(30.0f,48.0f,slope_deg));
    grass *= lerp(float3(.83f,.98f,.92f),float3(1.16f,1.07f,.84f),regionalDryness);
    soil *= lerp(float3(.88f,.92f,.94f),float3(1.10f,1.04f,.90f),regionalDryness);
    rock *= lerp(float3(.85f,.91f,.95f),float3(1.07f,1.03f,.93f),macro_noise);
    // Patch thresholds respond to slope and concavity, so exposed rock
    // follows shoulders while soil/scree collects in interrupted gullies.
    // The masks stay continuous across residency and quality changes.
    const float geologyPatch = terrainPatch36 * .45f +
        terrainPatch78 * .25f + terrainPatch12 * .30f;
    // The packed curvature is height minus the four-neighbour mean:
    // values above 0.5 are convex shoulders, below 0.5 are drainage hollows.
    // Keeping that sign consistent with the terrain builder makes exposed
    // rock follow ridges while soil/scree collects in connected gullies.
    const float shoulder = saturate((material_curvature - .47f) * 1.4f);
    const float hollow = saturate((.55f - material_curvature) * 1.3f);
    const float rockExposure = (far_macro - .5f) * 5.0f -
        (geologyPatch - .5f) * 19.0f -
        (terrainPatch12 - .5f) * 8.0f - shoulder * 4.0f +
        hollow * 6.0f;
    float rock_f = smoothstep(rock_start + rockExposure - slope_filter,
        rock_full + rockExposure + slope_filter, slope_deg);
    const float soilExposure = (geologyPatch - .5f) * 10.0f -
        (terrainPatch12 - .5f) * 12.0f - hollow * 4.0f;
    float soil_f = smoothstep(soil_start + soilExposure - slope_filter,
        soil_full + soilExposure + slope_filter, slope_deg) *
        (1.0f - rock_f);
    // A normal 20 m terrace is still lowland. The former 6--18 m ramp
    // desaturated every hill identically before its actual relief was visible.
    const float highland = smoothstep(70.0f, 650.0f, altitude);
    rock_f = saturate(rock_f + highland * highland_rock *
        smoothstep(.42f, .77f, geologyPatch) *
        smoothstep(9.0f, 30.0f, slope_deg) * .62f);
    // Shape-driven exposure belongs to upland slopes only. Convex spurs shed
    // thin cover; concave, moderate slopes retain colluvium. The steepest
    // faces remain rock regardless of curvature, and the buildable basin
    // stays governed by its existing smooth terrain/material rules.
    const float uplandFace = highland * smoothstep(12.0f, 32.0f, slope_deg);
    const float ridgeExposure = uplandFace * shoulder;
    const float drainageDeposit = uplandFace * hollow *
        (1.0f - smoothstep(42.0f, 58.0f, slope_deg));
    rock_f = saturate(rock_f + ridgeExposure * .22f * (1.0f - rock_f) -
        drainageDeposit * .20f * rock_f);
    soil_f = saturate(soil_f * (1.0f - ridgeExposure * .18f) +
        drainageDeposit * .20f * (1.0f - rock_f));
    // Class interpolation differs between resident and kilometre-scale
    // meshes. Even the residual 8% rock weight outlines whole page islands.
    // Cinematic rock exposure follows physical slope, not that vertex code.
    if (authored_cover_weight > 0.0f) rock_f = max(rock_f,
        smoothstep(5.30f, 6.0f, land_cover) *
        smoothstep(.48f, .78f, geologyPatch) *
        smoothstep(12.0f, 33.0f, slope_deg) * .48f * authored_cover_weight);
    soil_f = min(soil_f, 1.0f - rock_f);
    // Treeline: above a wandering ~760 m band, upland turf thins to alpine
    // sward and moderate slopes open into bare rock, so summits read as
    // mountains from city distance rather than as tall green hills.
    const float treeline = 760.0f + (far_macro - .5f) * 220.0f;
    const float alpine = smoothstep(treeline - 90.0f, treeline + 140.0f, altitude);
    rock_f = saturate(rock_f + alpine * smoothstep(14.0f, 30.0f, slope_deg) *
        .55f * (1.0f - rock_f));
    soil_f = min(soil_f, 1.0f - rock_f);
    grass = lerp(grass, float3(.29f, .28f, .17f) * (.90f + terrainPatch36 * .20f),
        alpine * .70f);
    // Lowland soil is normally covered by turf, moss and litter even on a
    // moderately sloping bank. The slope-only mineral masks above exposed a
    // continuous grey hillside beneath an otherwise living forest. Preserve
    // geology on true cliffs, high mountains and explicitly authored rock;
    // a canopy opening changes the vegetation above, not the soil substrate.
    const float ecologicalFloor = saturate(dot(input.woodlandWeights, 1.0f.xxx));
    const float authoredRock = authored_cover_weight * smoothstep(5.45f, 6.0f, land_cover);
    const float livingSlope = (1.0f - smoothstep(30.0f, 48.0f, slope_deg)) *
        (1.0f - smoothstep(320.0f, 760.0f, altitude)) * (1.0f - authoredRock);
    const float groundRetention = livingSlope *
        (.80f + .15f * max(ecologicalFloor, bankMoisture));
    rock_f *= 1.0f - groundRetention * .96f;
    soil_f *= 1.0f - groundRetention * .89f;
    const float shore_width = water_type == 1 ? ocean_width : (water_type == 3 ? river_width : lake_width);
    // Proximity includes height above the actual local water surface, including
    // elevated lakes. Low global altitude alone must never create sand. Keep
    // the same world-space deposit field at every terrain LOD and edit.
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float shore_patch=prefixB.z;
#else
    const float shore_patch=terrain_hash01(input.worldPosition.xz,seed^0x53484f52U,36.0f);
#endif
#if defined(METROPLEX_SMALL_NOISE_PREFIX)
    const float shore_grain=prefixB.w;
#else
    const float shore_grain=terrain_hash01(input.worldPosition.xz,seed^0x42454143U,9.0f);
#endif
    // Deposits follow a broad geographic field as well as local grain; this
    // avoids a perfectly uniform band at a fixed height along an entire lake.
    const float shore_fraction=.36f+.38f*far_macro+.18f*shore_patch+.08f*shore_grain;
    // Actual authored lake distance owns the width. The packed 3-bit proximity
    // saturates after a few metres and otherwise clips every gravel patch to
    // the same hard line, even when the ecological bank varies continuously.
    const float effectiveShoreWidth = shore_width *
        (water_type == 2U ? .80f + shore_patch * 1.25f : 1.0f);
    const float lakeEdgeVariation = water_type == 2U ?
        (terrainPatch12-.5f)*3.0f + (shore_grain-.5f)*1.5f : 0.0f;
    const float shore_distance=input.shoreDistance>=0 ?
        (water_type==1U ? input.shoreDistance/max(1.0f,effectiveShoreWidth) :
        max((input.shoreDistance+lakeEdgeVariation)/max(1.0f,water_type==3U?22.0f:effectiveShoreWidth),
            water_type!=0U && water_type!=2U?1.0f-shore_packed:0.0f)) :
        1.0f-shore_packed;
    const float shore_slope=1.0f-smoothstep(water_type==3U?10.0f:15.0f,
        water_type==3U?25.0f:33.0f,slope_deg);
    float shore_f=(input.shoreDistance>=0 || water_type!=0U) ?
        (1.0f-smoothstep(water_type==1U?.32f+.24f*shore_patch:water_type==2U?.25f:.03f,
            water_type==1U?.90f+.10f*shore_grain:shore_fraction,shore_distance))*shore_slope : 0.0f;
    const float shore_apron=(input.shoreDistance>=0 || water_type!=0U) ? .30f*
        (1.0f-smoothstep(.10f,1.0f,shore_distance))*shore_slope*
        (1.0f-shore_f)*(1.0f-rock_f) : 0.0f;
    soil_f=min(1.0f-rock_f,soil_f+shore_apron);
    // Steep outer bends and scarps expose soil/rock; low, concave banks can
    // keep the deposited silt. The water edge stays damp in both cases.
    if (water_type == 3U) {
        const float deposit = (1.0f - smoothstep(7.0f, 28.0f, slope_deg)) *
            (.68f + (0.5f - material_curvature) * .36f);
        shore_f *= saturate(.38f + deposit * .62f);
        shore_col = float3(.39f, .36f, .25f);
    }
    soil_f *= (1.0f - shore_f);
    rock_f *= (1.0f - shore_f);
    const float grass_f = saturate(1.0f - soil_f - rock_f - shore_f);
    // Five-to-hundred-metre material colour remains visible after albedo
    // pixels average away. Preserve local geology rather than adding screen
    // noise or broad hard-edged land-cover polygons.
    const float mineralPatch = geologyPatch - .5f;
    const float slopeWeather = saturate(slope_deg / 55.0f);
    rock *= lerp(float3(.77f, .83f, .87f),
        float3(1.08f, 1.04f, .97f),
        saturate(geologyPatch * .82f + slopeWeather * .18f));
    soil *= lerp(float3(.81f, .86f, .88f),
        float3(1.12f, 1.07f, .96f),
        saturate(terrainPatch36 * .68f + hollow * .32f));
    grass *= 0.94f + terrainPatch78 * .07f +
        terrainPatch12 * .03f;
    // Meadow mosaic from the existing world-anchored fields (no new samples):
    // lush dark swards, paler dry/mown stretches and darker tussocks give
    // open lowland 10-160 m structure that survives once albedo texels
    // average away. Wet banks favour lush cover; uplands keep the regional hue.
    const float meadowWeight = 1.0f - highland * .5f;
    const float lushSward = smoothstep(.40f, .78f, terrainPatch36 * .55f +
        macro_noise * .30f + bankMoisture * .30f);
    const float dryStretch = smoothstep(.52f, .82f, terrainPatch78 * .55f +
        far_macro * .45f) * (1.0f - lushSward);
    const float tussock = smoothstep(.50f, 1.0f, terrainPatch12);
    grass *= lerp(1.0f.xxx, float3(.84f, .94f, .82f), lushSward * .65f * meadowWeight);
    grass *= lerp(1.0f.xxx, float3(1.10f, 1.06f, .90f), dryStretch * .50f * meadowWeight);
    grass *= 1.0f - tussock * .05f * meadowWeight;
    const float3 meadowTint = landscapeMeadowTint(input.worldPosition.xz,
        float2(far_macro, macro_noise), regionalDryness, bankMoisture, seed,
        float3(macro_noise, terrainPatch36, terrainPatch12), budgetMaterialBlend);
    grass *= meadowTint;
    const float screeMidWeight = soil_f * slopeWeather *
        (0.32f + hollow * .38f + (1.0f - geologyPatch) * .24f);

    float3 color = lerp(grass, soil, soil_f / max(1.0e-4f, grass_f + soil_f));
    color = lerp(color, rock, rock_f);
    color = lerp(color, float3(.235f, .220f, .196f) *
        (.83f + terrainPatch36 * .36f), screeMidWeight * .55f);
    color = lerp(color, shore_col, shore_f);
    color = lerp(color, wet, shore_f * (water_type == 3 ? 0.65f : 0.45f));
    color *= 1.0f - (1.0f - smoothstep(0.5f, 4.0f, altitude)) * lowland_darken;
    // Urban hill cut-slopes (steep low-altitude embankments without forest cover):
    // hint terraced concrete/riprap rather than muddy clay.
    {
        const float cutSlope = (1.0f - smoothstep(25.0f, 55.0f, altitude)) *
            smoothstep(24.0f, 38.0f, slope_deg) * (1.0f - shore_f) *
            (1.0f - saturate(dot(input.woodlandWeights, 1.0f.xxx)));
        if (cutSlope > .001f) {
            const float berm = cinemaNoise(input.worldPosition.xz / 6.0f + input.worldPosition.y * .45f);
            const float3 embankment = lerp(float3(.265f, .268f, .258f), float3(.335f, .332f, .314f), berm);
            color = lerp(color, embankment, cutSlope * .46f);
        }
    }
    // Sedimentary strata on steep rock faces: world-height bands, warped by
    // the existing macro fields, alternate ochre / blue-grey / dark / cream
    // layers so cliffs read as geology from city distance. Bands fade before
    // they become sub-pixel to avoid moire.
    {
        const float strataCoord = input.worldPosition.y / 11.0f +
            (terrainPatch78 - .5f) * 2.2f + (macro_noise - .5f) * 3.5f +
            (far_macro - .5f) * 4.0f;
        const float strataFade = 1.0f - smoothstep(.25f, .60f, fwidth(strataCoord));
        const float strataFace = rock_f * smoothstep(40.0f, 58.0f, slope_deg) * strataFade;
        [branch] if (strataFace > .001f) {
            const float layer = floor(strataCoord);
            const float band = strataCoord - layer;
            const float pickA = hash_corner(int(layer), 17, seed ^ 0x53545241U);
            const float pickB = hash_corner(int(layer) + 1, 17, seed ^ 0x53545241U);
            const float3 tints[4] = {float3(1.12f, 1.02f, .86f), float3(.93f, .96f, 1.01f),
                float3(.82f, .80f, .78f), float3(1.07f, 1.05f, .99f)};
            const float3 tintA = tints[min(3U, uint(pickA * 4.0f))];
            const float3 tintB = tints[min(3U, uint(pickB * 4.0f))];
            float3 strata = lerp(tintA, tintB, smoothstep(.80f, 1.0f, band));
            strata *= 1.0f - .12f * smoothstep(.92f, .99f, band);
            color = lerp(color, color * strata, strataFace * .55f);
        }
    }
    const float luma = dot(color, float3(0.30f, 0.59f, 0.11f));
    color = lerp(color, luma.xxx, highland * highland_desat);
    const float detail = 1.0f - surfaceLod;
    float surface_roughness = 0.90f;
    // Provisional, weak albedo-correlated relief, not an authored height map.
    // Evaluate derivatives after both branches to avoid divergent gradients.
    float shoreRelief = 0.0f;
    if (!cinemaEnabled() && roadTextureSliceCount >= 13U) {
        // Past a metre per pixel the photos are mip averages at a low blend
        // weight, yet they are the largest single cost of a ground pixel.
        const float textureFade = 1.0f - smoothstep(.18f, .95f*max(.25f,gpuWorkTuning.z),
            metresPerPixel);
        // All texture gradients were captured before this divergent guard.
        [branch] if (textureFade > .001f) {
        // Only drier ground reads the second meadow photo; lowland noise alone
        // stays below the threshold on roughly half of all grass pixels.
        const float dryAmount = saturate((highland * .48f +
            medium_noise * .28f - .16f) * 1.4f);
        const float screeAmount = saturate(soil_f *
            smoothstep(20.0f, 42.0f, slope_deg) *
            (1.0f - shore_f) * (0.42f + material_curvature * .30f));
        float3 materialRelative = 0.0f;
        [branch] if (grass_f > 0.0f) {
            const float3 meadowTex = sampleTerrainInteriorPatches(
                input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 8.0f,
                seed ^ 0x4d454144U).rgb;
            float3 grassRelative = meadowTex /
                float3(.151850f, .152097f, .060331f);
            [branch] if (dryAmount > 0.0f) {
                const float3 dryTex = sampleTerrainInteriorPatches(
                    input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 9.0f,
                    seed ^ 0x44525947U).rgb;
                grassRelative = lerp(grassRelative, dryTex /
                    float3(.2353f, .1805f, .1045f), dryAmount);
            }
            materialRelative += grass_f * grassRelative;
        }
        // Below 2% a class only adds cost: count it at its mean colour instead.
        // Shore has its own wet-to-dry material pass below.
        const float neutralWeight = (soil_f <= .02f ? soil_f : 0.0f) +
            (rock_f <= .02f ? rock_f : 0.0f) + shore_f;
        materialRelative += neutralWeight;
        [branch] if (soil_f > .02f) {
            const float3 soilTex = sampleTerrainInteriorPatches(
                input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 10.0f,
                seed ^ 0x534f494cU).rgb;
            float3 soilRelative = soilTex /
                float3(.1881f, .1495f, .1141f);
            [branch] if (roadTextureSliceCount >= 17U &&
                screeAmount > .01f) {
                const float3 screeTex = sampleTerrainTriplanar(
                    input.worldPosition, dpdx, dpdy, normal, .90f, 16.0f,
                    seed ^ 0x53435245U);
                soilRelative = lerp(soilRelative, screeTex /
                    float3(.2016f, .1751f, .1509f), screeAmount);
            }
            materialRelative += soil_f * soilRelative;
        }
        [branch] if (rock_f > .02f) {
            const float3 rockTex = sampleTerrainTriplanar(
                input.worldPosition, dpdx, dpdy, normal, 1.8f, 11.0f,
                seed ^ 0x524f434bU);
            materialRelative += rock_f * rockTex /
                float3(.2166f, .1816f, .1447f);
        }
        const float materialSum = max(1.0e-4f,
            grass_f + soil_f + rock_f + shore_f);
        materialRelative = clamp(materialRelative / materialSum,
            .52f.xxx, 1.58f.xxx);
        // Photos supply blade and grain detail nearby. From an aerial camera
        // their larger soil flecks read as unrelated brown land-cover islands,
        // so hand ownership back to the slope/moisture material as pixels grow.
        const float aerialPhotoWeight = lerp(.72f, .18f,
            max(smoothstep(.18f, .85f, metresPerPixel),
                smoothstep(280.0f, 1000.0f, cameraWorldHeight)));
        color *= lerp(1.0f.xxx, materialRelative,
            textureFade * aerialPhotoWeight);
        const float classRoughness = (grass_f * .88f + soil_f * .83f +
            rock_f * .73f + shore_f * .65f) / materialSum;
        surface_roughness = lerp(surface_roughness, classRoughness,
            textureFade);
        }
    }
    color *= 0.92f + macro_noise * (macro_strength * 2.0f) * (1.0f - surfaceLod * 0.55f);
    color *= 0.94f + far_macro * (macro_strength * 1.6f);
    color *= 1.0f + (medium_noise - 0.5f) * medium_strength * 2.0f * detail;
    color *= (0.78f + material_curvature * 0.22f) * (1.0f - surfaceLod * 0.45f) + surfaceLod * 0.45f;
    // Lowland relief is only a few metres, so slope materials alone cannot
    // communicate it from district height. A restrained, continuous
    // elevation value ramp makes terraces and shallow drainage visible
    // without contour bands or changing the saved heightfield.
    const float lowland_relief = smoothstep(-0.5f, 13.0f, altitude);
    const float relief_strength = 0.10f * (1.0f - surfaceLod);
    color *= lerp(1.0f - relief_strength, 1.0f + relief_strength,
        lowland_relief);
    color = saturate(color);

    if (cinemaEnabled()) {
        // Continuous material variation survives mesh LOD changes. It never
        // modifies height, shore classification or simulation land cover.
        float medium=cinemaNoise(input.worldPosition.xz/19.0f+17.0f);
        float fine=cinemaNoise(input.worldPosition.xz/2.7f);
        float footprint=max(length(ddx(input.worldPosition.xz)),length(ddy(input.worldPosition.xz)));
        float fineFade=1.0f-smoothstep(.55f,3.2f*lerp(.45f,1.0f,gpuWorkTuning.z),footprint);
        // A 50% dominant-class switch abruptly changed visible detail.
        // Only smoothly vanishing contributions may skip texture samples.
        const float meadowPhotoWeight=terrain_surface_photo_weight(grass_f);
        const float mineralPhotoWeight=terrain_surface_photo_weight(soil_f+rock_f);
        const bool sampleMeadowPhoto = fineFade > 0.0f &&
            roadTextureSliceCount >= 13U && meadowPhotoWeight > 0.0f;
        const float3 macroMeadow=cinemaMeadow(input.worldPosition.xz,
            regionalDryness);
        float3 meadow=macroMeadow;
        if (sampleMeadowPhoto) {
            // Preserve photographic blade/soil chroma around its measured
            // linear-light mean. The generated image is not seamless, so a
            // three-patch interior blend replaces direct WRAP repetition.
            // At aerial mips the relative colour tends to one and the 95-360 m
            // ecological distribution remains instead of becoming one mean.
            // sampleTerrainInteriorPatches maps local*.30 into each source
            // image. A .90 m patch therefore preserves the authored 3 m
            // square instead of enlarging its short grass to a 15 m swatch.
            const float meadowPatchMetres = .90f;
            const float3 meadowPhoto = sampleTerrainInteriorPatches(
                input.worldPosition.xz, dpdx.xz, dpdy.xz, meadowPatchMetres, 8.0f,
                seed ^ 0x4d454144U).rgb;
            const float3 meadowRelative = clamp(meadowPhoto /
                float3(.151850f, .152097f, .060331f), 0.48f.xxx, 1.62f.xxx);
            meadow = macroMeadow * lerp(1.0f.xxx, meadowRelative,
                0.58f * fineFade * meadowPhotoWeight);
        }
        if (fineFade > .001f && roadTextureSliceCount >= 17U &&
            grass_f > .05f && regionalDryness > .12f) {
            const float3 dryPhoto = sampleTerrainInteriorPatches(
                input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 9.0f,
                seed ^ 0x44525947U).rgb;
            const float3 dryRelative = clamp(dryPhoto /
                float3(.2353f, .1805f, .1045f), .55f.xxx, 1.55f.xxx);
            meadow *= lerp(1.0f.xxx, dryRelative,
                regionalDryness * .42f * fineFade);
        }
        meadow*=1.0f+(fine-.5f)*.10f*fineFade;
        // Cooler moist slopes and warmer, sparse upland grass retain broad
        // material structure after individual blades become sub-pixel.
        meadow*=lerp(float3(.86f,1.03f,.98f),float3(1.19f,1.09f,.87f),regionalDryness);
        meadow=lerp(meadow,float3(.178f,.194f,.112f)*
            (.80f+macro_noise*.35f),uplandMeadow*(.18f+regionalDryness*.32f));
        meadow *= .82f + terrainPatch78 * .22f +
            terrainPatch12 * .10f;
        meadow *= meadowTint;
        // Fully replace the grass component. Retaining 8% of the legacy
        // vertex land-cover palette exposed each residency rectangle.
        color=lerp(color,meadow,grass_f);
        // Woodland is a world-space material, including when crowns become
        // subpixel. Keep its continuous membership instead of fading it to
        // bright meadow according to camera height.
        // Categories are ordinal only in storage. Interpolating their numeric
        // codes made grass-to-rock triangles pass through imaginary woodland.
        // The VS instead emits one-hot ecological membership: only a genuine
        // woodland endpoint can contribute woodland inside this triangle.
        const float woodlandMembership = saturate(input.woodlandWeights.x +
            input.woodlandWeights.y + input.woodlandWeights.z);
        const float woodlandWeight = woodlandMembership * grass_f;
        const float3 normalizedWoodland = input.woodlandWeights /
            max(woodlandMembership, 1.0e-5f);
        float3 woodlandFloor = woodlandFloorAlbedo(normalizedWoodland,
            input.worldPosition.xz);
        [branch] if (fineFade > .001f && roadTextureSliceCount >= 17U &&
            woodlandWeight > .01f) {
            const float3 litter = sampleTerrainInteriorPatches(
                input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 15.0f,
                seed ^ 0x464f5245U).rgb;
            const float3 relativeLitter = clamp(litter /
                float3(.1060f, .0671f, .0431f), .55f.xxx, 1.50f.xxx);
            woodlandFloor *= lerp(1.0f.xxx, relativeLitter,
                .50f * fineFade);
        }
        color = lerp(color, woodlandFloor, woodlandWeight * .90f);
        const float woodlandRoughness = dot(normalizedWoodland,
            float3(.91f, .91f, .86f));
        surface_roughness = lerp(surface_roughness, woodlandRoughness,
            woodlandWeight * .82f);
        const float mineralWeight=saturate(soil_f+rock_f);
        const float mineralRock=rock_f/max(mineralWeight,1.0e-5f);
        float3 mineral=lerp(float3(.195f,.148f,.098f),
            lerp(float3(.212f,.232f,.226f),float3(.315f,.295f,.246f),regionalDryness),
            mineralRock)*(.72f+macro_noise*.23f+far_macro*.09f+
            geologyPatch*.30f);
        mineral *= lerp(float3(.82f,.87f,.91f),
            float3(1.10f,1.06f,.98f),
            saturate(geologyPatch*.78f+slopeWeather*.22f));
        mineral = lerp(mineral, float3(.235f,.220f,.196f)*
            (.83f+terrainPatch36*.36f),
            screeMidWeight*.55f);
        [branch] if (fineFade > 0.0f && mineralPhotoWeight > 0.0f &&
            roadTextureSliceCount>=13U) {
            const float rockPhotoWeight=terrain_surface_photo_weight(mineralRock);
            const float soilPhotoWeight=terrain_surface_photo_weight(1.0f-mineralRock);
            float3 rockRelative=1.0f.xxx, soilRelative=1.0f.xxx;
            [branch] if (rockPhotoWeight > 0.0f) {
                const float3 photo=sampleTerrainTriplanar(input.worldPosition,
                    dpdx,dpdy,normal,1.8f,11.0f,seed^0x524f434bU);
                rockRelative=lerp(1.0f.xxx,clamp(photo/
                    float3(.2166f,.1816f,.1447f),.65f.xxx,1.35f.xxx),rockPhotoWeight);
            }
            [branch] if (soilPhotoWeight > 0.0f) {
                const float3 photo=sampleTerrainInteriorPatches(input.worldPosition.xz,
                    dpdx.xz,dpdy.xz,.90f,10.0f,seed^0x534f494cU).rgb;
                soilRelative=lerp(1.0f.xxx,clamp(photo/
                    float3(.1881f,.1495f,.1141f),.65f.xxx,1.35f.xxx),soilPhotoWeight);
            }
            mineral *= lerp(1.0f.xxx,lerp(soilRelative,rockRelative,mineralRock),
                .64f*fineFade*mineralPhotoWeight);
            const float screeAmount = saturate((1.0f - mineralRock) *
                smoothstep(20.0f, 42.0f, slope_deg) *
                (0.42f + material_curvature * .30f));
            [branch] if (roadTextureSliceCount >= 17U &&
                screeAmount > .01f) {
                const float3 screePhoto = sampleTerrainTriplanar(
                    input.worldPosition, dpdx, dpdy, normal, .90f, 16.0f,
                    seed ^ 0x53435245U);
                mineral *= lerp(1.0f.xxx, clamp(screePhoto /
                    float3(.2016f, .1751f, .1509f),
                    .65f.xxx, 1.35f.xxx), screeAmount * .58f * fineFade);
            }
        }
        color=lerp(color,mineral,mineralWeight);
        surface_roughness=lerp(surface_roughness,lerp(.87f,.78f,mineralRock),mineralWeight);
        color*=.97f+medium*.06f;
        normal=cinemaBump(normal,input.worldPosition,fine,.10f*fineFade);
    }
    // Both views use the same alluvium. Shore distance limits the damp edge,
    // while the deposited gravel keeps its detail farther up the bank.
    [branch] if (shore_f > .001f) {
        const float bankDistance = input.shoreDistance >= 0.0f ?
            input.shoreDistance : (1.0f - shore_packed) * shore_width;
        const float bankPatch = terrain_hash01(input.worldPosition.xz,
            seed ^ 0x42414e4bU, 9.0f);
        const float dryBank = smoothstep(.35f, 4.0f, bankDistance + (bankPatch-.5f)*.8f);
        const bool beach = water_type == 1U;
        float3 bank = beach ?
            lerp(float3(.30f,.255f,.197f),float3(.51f,.425f,.300f),dryBank) :
            lerp(float3(.115f,.101f,.080f),float3(.275f,.221f,.153f),dryBank);
        bank *= lerp(.86f, 1.13f, bankPatch);
        const float metresPerPixel = max(length(dpdx), length(dpdy));
        const float detail = (1.0f-smoothstep(.22f,1.55f,metresPerPixel)) *
            terrain_surface_photo_weight(shore_f);
        [branch] if (roadTextureSliceCount >= 13U && detail > .001f) {
            const float3 aggregate = clamp(sampleTerrainShoreRelative(
                input.worldPosition.xz,dpdx.xz,dpdy.xz,water_type,seed),.36f.xxx,2.0f.xxx);
            bank *= lerp(1.0f.xxx,aggregate,lerp(.72f,.96f,dryBank)*detail);
            shoreRelief = dot(aggregate-1.0f.xxx,float3(.2126f,.7152f,.0722f))*detail;
        }
        const float dampShore = 1.0f-smoothstep(.22f,1.8f,bankDistance);
        bank *= terrain_surface_shore_darkening(dampShore*(beach?.55f:1.0f));
        // A slowly retreating damp margin and sparse foam traces on sand.
        if (beach && input.shoreDistance >= 0.0f) {
            const float swash=1.1f+.65f*sin(clipMaxZ*WATER_BREAKER_SPEED);
            const float damp=1.0f-smoothstep(swash,swash+1.4f,bankDistance);
            const float swashLine=1.0f-smoothstep(.08f,.28f,abs(bankDistance-swash));
            const float shoreResolution=1.0f-smoothstep(.25f,1.5f,metresPerPixel);
            bank*=1.0f-.22f*damp;
            bank=lerp(bank,float3(.53f,.55f,.49f),swashLine*shoreResolution*.23f);
        }
        color=lerp(color,bank,shore_f);
        surface_roughness=lerp(surface_roughness,lerp(.43f,.82f,dryBank),shore_f);
    }
    if (!cinemaEnabled()) {
        // The same ecological floor is retained at every camera height and
        // quality. Rock and the sampled bank remain exposed; woodland cannot
        // spread into a clearing that has no one-hot forest membership.
        const float woodlandMembership = saturate(input.woodlandWeights.x +
            input.woodlandWeights.y + input.woodlandWeights.z);
        const float woodlandWeight = woodlandMembership *
            saturate(1.0f - rock_f - shore_f);
        [branch] if (woodlandWeight > 0.0f) {
            const float3 normalizedWoodland = input.woodlandWeights /
                max(woodlandMembership, 1.0e-5f);
            float3 woodlandFloor = woodlandFloorAlbedo(normalizedWoodland,
                input.worldPosition.xz);
            const float metresPerPixel = max(length(dpdx),
                length(dpdy));
            const float litterFade = 1.0f - smoothstep(.25f, 1.1f,
                metresPerPixel);
            [branch] if (roadTextureSliceCount >= 17U &&
                litterFade > .001f && woodlandWeight > .04f) {
                const float3 litter = sampleTerrainInteriorPatches(
                    input.worldPosition.xz, dpdx.xz, dpdy.xz, .90f, 15.0f,
                    seed ^ 0x464f5245U).rgb;
                const float3 relativeLitter = clamp(litter /
                    float3(.1060f, .0671f, .0431f), .55f.xxx, 1.50f.xxx);
                woodlandFloor *= lerp(1.0f.xxx, relativeLitter,
                    .52f * litterFade);
            }
            color = lerp(color, woodlandFloor, woodlandWeight);
            const float woodlandRoughness = dot(normalizedWoodland,
                float3(.91f, .91f, .86f));
            surface_roughness = lerp(surface_roughness, woodlandRoughness,
                woodlandWeight);
        }
    }
    const float midFootprint = max(length(dpdx), length(dpdy));
    if (gpuWorkTuning.z >= .65f || midFootprint < .85f)
        normal=cinemaBump(normal,input.worldPosition,shoreRelief,
            terrain_surface_shore_relief_metres*shore_f*(water_type==1U?1.0f:2.1f));
    const float photoRetain = 1.0f - smoothstep(.30f, 2.0f,
        midFootprint);
    const float rockReveal = rock_f * (1.0f - shore_f) *
        lerp(.86f, .27f, photoRetain);
    const float soilReveal = soil_f * (1.0f - shore_f) *
        lerp(.74f, .19f, photoRetain);
    // Bare earth belongs to dry slopes and shoulders. On level grassland the
    // same noise mask read as disconnected brown stains in aerial views.
    const float woodlandSurface = saturate(dot(input.woodlandWeights,
        1.0f.xxx));
    const float sparseSoilField = terrainPatch12 * .55f +
        terrainPatch36 * .35f + terrainPatch78 * .10f;
    const float sparseSoilPatch = smoothstep(.49f, .63f,
        sparseSoilField);
    const float drySlope = smoothstep(7.0f, 27.0f, slope_deg);
    const float dryTurf = grass_f * (1.0f - woodlandSurface) *
        sparseSoilPatch * drySlope * (.05f + regionalDryness * .20f);
    // All three coherent weather fields have exactly zero contribution on
    // level meadow without exposed minerals. Derivatives were captured above;
    // retain every positive blend weight, however small.
    [branch] if (rockReveal > 0.0f || soilReveal > 0.0f || dryTurf > 0.0f) {
        // Mid-distance mineral weathering is an anisotropic, height-aware value
        // field. Domain warp breaks any regular contour; bedding is a small cue.
        // Reuse the already evaluated geological fields for the low-budget
        // material. This retains continuous mineral variation
        // without three additional four-corner procedural noise evaluations.
        float3 weatherFields = float3(terrainPatch12, terrainPatch36, terrainPatch78);
        [branch] if (budgetMaterialBlend < 1.0f) {
            const float2 weatherDomain = input.worldPosition.xz +
                float2(input.worldPosition.y * .31f,
                    -input.worldPosition.y * .17f) +
                (terrainPatch36 - .5f) * float2(16.0f, -11.0f) +
                (terrainPatch78 - .5f) * float2(-13.0f, 9.0f);
            const float3 fullWeather = float3(
                terrain_hash01(weatherDomain, seed ^ 0x57544831U, 18.0f),
                terrain_hash01(weatherDomain + float2(23.0f, -31.0f),
                    seed ^ 0x57544832U, 42.0f),
                terrain_hash01(weatherDomain + float2(-17.0f, 11.0f),
                    seed ^ 0x57544833U, 7.0f));
            weatherFields = lerp(fullWeather, weatherFields, budgetMaterialBlend);
        }
        const float weather18 = weatherFields.x;
        const float weather42 = weatherFields.y;
        const float weather7 = weatherFields.z;
        // Broad weathering values retain mineral variation without tracing a
        // constant-value line across exposed slopes. Such lines read as synthetic
        // contour swirls once the 7 m field approaches screen resolution.
        const float rockValue = saturate(weather18 * .30f +
            weather42 * .24f + weather7 * .23f +
            geologyPatch * .23f);
        const float3 exposedRockColor = lerp(
            float3(.095f, .091f, .078f),
            lerp(float3(.208f, .202f, .181f),
                float3(.294f, .267f, .216f), regionalDryness), rockValue);
        const float3 exposedSoilColor = lerp(
            float3(.113f, .088f, .060f),
            float3(.306f, .225f, .141f),
            saturate(weather18 * .27f + weather42 * .21f +
                weather7 * .29f + hollow * .23f));
        color = lerp(color, exposedSoilColor,
            soilReveal * (.75f + slopeWeather * .20f));
        color = lerp(color, exposedRockColor, rockReveal);
        const float3 drySoilColor = lerp(float3(.145f, .108f, .071f),
            float3(.310f, .232f, .147f),
            saturate(weather7 * .63f + terrainPatch12 * .37f));
        color = lerp(color, drySoilColor, dryTurf);
    }
    // Angular grit concentrates in dry deposits and scree, rather than
    // covering the meadow. Its world-space 2.8 m clusters fade before a
    // cluster becomes subpixel and can shimmer during camera movement.
    const float depositFootprint = max(length(dpdx), length(dpdy));
    const float depositDetail = 1.0f - smoothstep(.75f, 2.6f,
        depositFootprint);
    if (depositDetail > 0.0f && soil_f + dryTurf > .01f) {
        const float grains = terrain_hash01(input.worldPosition.xz +
            float2(37.0f, -23.0f), seed ^ 0x47524149U, 2.8f);
        const float exposedGrains = smoothstep(.54f, .78f, grains) *
            depositDetail * saturate(soil_f * .25f + dryTurf * .38f);
        color = lerp(color, float3(.255f, .212f, .152f),
            exposedGrains * .70f);
        surface_roughness = lerp(surface_roughness, .89f,
            exposedGrains * .45f);
    }
    // Procedural structural relief is shared by colour, normal and roughness.
    // It never affects mesh height or geological classification.
    const float mineralSurfaceWeight = smoothstep(.12f, .78f,
        rock_f + soil_f * .55f + dryTurf * .25f);
    const float surfaceFootprint = max(length(ddx(input.worldPosition)),
        length(ddy(input.worldPosition)));
    // Fade the small-scale structural field before its level curves occupy
    // only a few pixels. Larger rock/soil distribution and mesh normals stay.
    const float reliefFade = 1.0f - smoothstep(.50f, 3.0f*max(.25f,gpuWorkTuning.z),
        surfaceFootprint);
    if (mineralSurfaceWeight > .001f && reliefFade > 0.0f) {
        const float reliefMetres = lerp(3.0f, 7.0f,
            saturate(rock_f / max(rock_f + soil_f, 1.0e-4f)));
        const float4 structure = terrainStructuralRelief(
            input.worldPosition, reliefMetres);
        const float influence = mineralSurfaceWeight * reliefFade;
        const float3 tangentGradient = structure.xyz - normal *
            dot(structure.xyz, normal);
        normal = normalize(normal - tangentGradient *
            (influence * .065f / max(1.0f, length(tangentGradient))));
        color *= 1.0f + (structure.w - .72f) * influence * .035f;
        surface_roughness = saturate(surface_roughness +
            (1.0f - structure.w) * influence * .012f);
    }
#endif
#if defined(METROPLEX_TERRAIN_MATERIAL_WRITE)
    terrainMaterialColor=float4(color,surface_roughness);
    terrainMaterialNormal=float4(normal,grass_f);
    terrainMaterialAux=uint2(terrain_aux_pack(asuint(highland),water_type,0U),
        terrain_aux_pack(asuint(shore_packed),water_type,1U));
#endif
    if (debugMode == 0U) color = applySeasonalTurf(color, grass_f);
    // Distant woodland: once tree crowns shrink to a few pixels the litter
    // floor between them dominated, so wooded hills read as bald ground at
    // the horizon. Converge the woodland floor toward the canopy's area mean
    // as the ground footprint grows. Presentation only, after the cache.
    float canopyMerge = 0.0f;
    if (debugMode == 0U) {
        const float woodlandCover = saturate(input.woodlandWeights.x +
            input.woodlandWeights.y + input.woodlandWeights.z);
        const float canopyFootprint = max(length(ddx(input.worldPosition)),
            length(ddy(input.worldPosition)));
        const bool perspectiveCanopy = dot(cameraRow3.xyz, cameraRow3.xyz) > 0.5f;
        const float canopyEyeDist = perspectiveCanopy ? length(
            float3(clipMinX, clipMinZ, clipMaxX) -
            float3(input.worldPosition.x - cameraOriginXZ.x,
                input.worldPosition.y, input.worldPosition.z - cameraOriginXZ.y)) :
            cameraWorldHeight;
        // Keep canopy shading active on forested uplands where grass_f thins
        // with altitude, excluding shorelines and steep exposed cliffs.
        const float canopyGroundMask = (1.0f - saturate(shore_packed)) *
            smoothstep(.38f, .64f, normal.y) * (1.0f - smoothstep(.68f, .94f, rock_f));
        canopyMerge = max(
            smoothstep(.58f, 3.4f, canopyFootprint),
            smoothstep(420.0f, 2400.0f, canopyEyeDist)) *
            woodlandCover * canopyGroundMask;
        [branch] if (canopyMerge > .001f) {
            const float crownTone = cinemaNoise(input.worldPosition.xz / 140.0f +
                float2(41.0f, -23.0f));
            const float crownHueRaw = cinemaNoise(input.worldPosition.xz / 420.0f +
                float2(-7.0f, 13.0f));
            const float crownHue = saturate(crownHueRaw * .68f +
                (saturate(input.materialAux.y) - .5f) * .65f + .16f);
            const float standDetailFade = 1.0f - smoothstep(5.5f, 16.0f, canopyFootprint);
            const float clumpDetailFade = 1.0f - smoothstep(14.0f, 44.0f, canopyFootprint);
            const float groveDetailFade = 1.0f - smoothstep(38.0f, 100.0f, canopyFootprint);
            const float crownGrove = cinemaNoise(input.worldPosition.xz / 95.0f +
                float2(13.0f, 37.0f));
            const float crownClump = cinemaNoise(input.worldPosition.xz / 42.0f +
                float2(-29.0f, 17.0f));
            const float crownStand = cinemaNoise(input.worldPosition.xz / 20.0f +
                float2(19.0f, -31.0f));
            const float crownCluster = cinemaNoise(input.worldPosition.xz / 7.5f +
                float2(-11.0f, 29.0f));
            const float standDome = pow(saturate((crownStand - .16f) / .84f), .75f);
            const float clumpDome = pow(saturate((crownClump - .16f) / .84f), .75f);
            const float groveDome = saturate((crownGrove - .15f) / .85f);
            const float standWeight = standDetailFade * .48f;
            const float clumpWeight = clumpDetailFade * .42f;
            const float groveWeight = groveDetailFade * .26f;
            const float crownRelief = (standDome * standWeight +
                clumpDome * clumpWeight + groveDome * groveWeight) /
                max(.001f, standWeight + clumpWeight + groveWeight);
            if (standDetailFade + clumpDetailFade > .01f &&
                canopyFootprint < 4.5f * max(.45f, gpuWorkTuning.z)) {
                const float stepStand = 5.5f;
                const float stepClump = 12.0f;
                const float standX = standDetailFade > .01f ?
                    pow(saturate((cinemaNoise((input.worldPosition.xz + float2(stepStand, 0.0f)) / 20.0f +
                        float2(19.0f, -31.0f)) - .16f) / .84f), .75f) : standDome;
                const float standZ = standDetailFade > .01f ?
                    pow(saturate((cinemaNoise((input.worldPosition.xz + float2(0.0f, stepStand)) / 20.0f +
                        float2(19.0f, -31.0f)) - .16f) / .84f), .75f) : standDome;
                const float clumpX = clumpDetailFade > .01f ?
                    pow(saturate((cinemaNoise((input.worldPosition.xz + float2(stepClump, 0.0f)) / 42.0f +
                        float2(-29.0f, 17.0f)) - .16f) / .84f), .75f) : clumpDome;
                const float clumpZ = clumpDetailFade > .01f ?
                    pow(saturate((cinemaNoise((input.worldPosition.xz + float2(0.0f, stepClump)) / 42.0f +
                        float2(-29.0f, 17.0f)) - .16f) / .84f), .75f) : clumpDome;
                const float dhdx = ((standX - standDome) * (standWeight / stepStand) +
                    (clumpX - clumpDome) * (clumpWeight / stepClump)) * 30.0f;
                const float dhdz = ((standZ - standDome) * (standWeight / stepStand) +
                    (clumpZ - clumpDome) * (clumpWeight / stepClump)) * 30.0f;
                const float3 crownGrad = float3(dhdx, 0.0f, dhdz);
                const float3 crownTangent = crownGrad - normal * dot(crownGrad, normal);
                const float crownNormalStrength = saturate(.52f * standDetailFade +
                    .74f * clumpDetailFade) * canopyMerge * smoothstep(.32f, .68f, normal.y);
                normal = normalize(normal - crownTangent * (1.38f * crownNormalStrength));
            }
            const float sparseMosaic = input.woodlandWeights.z /
                max(.001f, input.woodlandWeights.x + input.woodlandWeights.y + input.woodlandWeights.z);
            const float distantMosaicFade = smoothstep(2.0f, 7.5f, canopyFootprint);
            const float groveCover = lerp(1.0f,
                smoothstep(.30f, .68f, crownClump * .62f + crownGrove * .38f),
                sparseMosaic * .78f * distantMosaicFade);
            const float crownAO = lerp(.62f, 1.08f, smoothstep(.08f, .86f, crownRelief));
            const float paletteRelief = saturate(crownRelief * (.62f + .38f * groveCover));
            const float surfaceVariation = (.82f + crownTone * .32f) *
                lerp(1.0f, .86f + crownCluster * .28f, standDetailFade);
            float3 canopyAlbedo = woodlandCanopyAlbedo(paletteRelief, crownHue) *
                lerp(1.0f, surfaceVariation, paletteRelief) * crownAO;
            // The existing 7.5 m field supplies crown-sized variation without
            // another sample. Filter before individual crowns reach a pixel.
            const float farForestBudget = (water_type == 0U ? 1.0f : 0.0f) *
                smoothstep(FAR_TERRAIN_BUDGET_OFF, FAR_TERRAIN_BUDGET_FULL, gpuWorkTuning.z) *
                (1.0f - smoothstep(FAR_TERRAIN_DISTANCE_START,
                    FAR_TERRAIN_DISTANCE_END, canopyEyeDist));
            const float farCrown = farForestBudget *
                (1.0f - smoothstep(.9f, 2.5f, canopyFootprint));
            const float crownVariation = (crownCluster - .5f) * farCrown *
                FAR_TERRAIN_CANOPY_STRENGTH;
            canopyAlbedo *= (1.0f + crownVariation) *
                (1.0f.xxx + crownVariation * float3(.30f, .12f, -.30f));
            if (fixture == 3U) canopyAlbedo *= float3(.94f, 1.04f, .98f);
            const float canopyBlend = canopyMerge *
                lerp(.90f, .22f, sparseMosaic * (1.0f - groveCover) * distantMosaicFade);
            color = lerp(color, canopyAlbedo, canopyBlend);
            // Interpolated membership confines the shaded fringe to the
            // forest side of a woodland/grass boundary.
            const float forestEdge = 4.0f * woodlandCover * (1.0f - woodlandCover);
            color *= 1.0f - forestEdge * canopyGroundMask * farForestBudget *
                FAR_TERRAIN_FOREST_EDGE_STRENGTH;
            surface_roughness = lerp(surface_roughness, .90f, canopyBlend * .55f);
        }
    }
    // Rice paddies inside settlement farmland areas: fields laid out on each
    // area's own grid, grass levees, field paths, block farm roads and a
    // perimeter path. Corner fields are clipped by the area boundary.
    float paddyFlood = 0.0f;
    if (debugMode == 0U && fixture == 3U) {
        float edgeDistance;
        const uint paddyArea = paddyFindArea(input.worldPosition.xz, edgeDistance);
        // The smooth landform normal: bump detail would fray the boundary.
        const float paddySlope = degrees(acos(saturate(normalize(input.worldNormal).y)));
        const float paddyBank = input.shoreDistance >= 0.0f ? input.shoreDistance : 1000.0f;
        const float site = paddyArea == 0xffffffffU ? 0.0f :
            smoothstep(.45f, .75f, paddy_site(1.0f, paddySlope,
                input.worldPosition.y - waterLevel, paddyBank));
        const uint paddySeed = paddyArea == 0xffffffffU ? 0U : terrainMaterialField.Load(paddyArea + 32U);
        float leveeDistance = 0.0f, pathDistance = 0.0f, roadDistance = 0.0f, fieldDraw = 0.0f, across = 0.0f;
        float fieldInside = 0.0f;
        if (site > .001f) {
            const float2 origin = asfloat(terrainMaterialField.Load2(paddyArea + 16U));
            const float2 frame = asfloat(terrainMaterialField.Load2(paddyArea + 24U));
            float centerX, centerZ;
            paddy_area_layout(input.worldPosition.x, input.worldPosition.z, origin.x, origin.y,
                frame.x, frame.y, paddySeed, leveeDistance, pathDistance, roadDistance,
                fieldDraw, across, centerX, centerZ);
            // A sliver whose centre lies outside the area stays rough grass.
            fieldInside = paddyAreaDistance(paddyArea, float2(centerX, centerZ)) > 0.0f ? 1.0f : 0.0f;
            // The perimeter path frames the whole farmland.
            pathDistance = min(pathDistance, edgeDistance);
        }
        [branch] if (site > .001f) {
            const float footprint = max(length(ddx(input.worldPosition)),
                length(ddy(input.worldPosition)));
            // Past ~10 m per pixel individual 30 m fields begin to alias.
            fieldDraw = lerp(fieldDraw, .5f, smoothstep(8.0f, 20.0f, footprint));
            float flood;
            float3 field = paddyFieldAlbedo(paddyYearPhase(), fieldDraw, flood);
            // Uneven growth and soil inside a field (5-20 m), faded with distance.
            const float growth = cinemaNoise(input.worldPosition.xz / 11.0f + fieldDraw * 37.0f) * .6f +
                cinemaNoise(input.worldPosition.xz / 4.3f - fieldDraw * 19.0f) * .4f;
            field *= 1.0f + (growth - .5f) * .22f * (1.0f - smoothstep(1.5f, 6.0f, footprint));
            const float yearT = frac(paddyYearPhase() + (fieldDraw - .5f) * .03f);
            const float growingSeason = smoothstep(.38f, .44f, yearT) * (1.0f - smoothstep(.73f, .77f, yearT));
            // Close up, the canopy, stubble or mud carries real photo detail.
            const float photoFade = 1.0f - smoothstep(.35f, 1.4f, footprint);
            [branch] if (photoFade > .001f && roadTextureSliceCount >= 11U) {
                const float2 pdx = ddx(input.worldPosition.xz), pdy = ddy(input.worldPosition.xz);
                const float ripe = smoothstep(.62f, .70f, yearT) * (1.0f - smoothstep(.92f, 1.0f, yearT)) +
                    (1.0f - smoothstep(.28f, .32f, yearT));
                const float3 canopyDetail = paddyPhotoRelative(input.worldPosition.xz, pdx, pdy, 1.6f, 8.0f, paddySeed ^ 0x52494345U);
                const float3 strawDetail = paddyPhotoRelative(input.worldPosition.xz, pdx, pdy, 1.2f, 9.0f, paddySeed ^ 0x53545257U);
                const float3 soilDetail = paddyPhotoRelative(input.worldPosition.xz, pdx, pdy, 2.2f, 10.0f, paddySeed ^ 0x4d554444U);
                float3 detail = lerp(soilDetail, canopyDetail, growingSeason);
                detail = lerp(detail, strawDetail, saturate(ripe) * (1.0f - growingSeason * .5f));
                field *= lerp(1.0f.xxx, detail, .55f * photoFade);
            }
            // Transplanter passes (six rows, 1.8 m) and the 30 cm rows: water
            // and mud show between young plants, fading as the canopy closes.
            const float rowsOpen = growingSeason * (1.0f - smoothstep(.50f, .62f, yearT) * .7f);
            const float band = paddy_hash(int(floor(across / 1.8f)), int(fieldDraw * 4096.0f), paddySeed ^ 0x42414e44U);
            field *= 1.0f + (band - .5f) * .10f * growingSeason * (1.0f - smoothstep(.6f, 2.5f, footprint));
            const float row = .5f + .5f * cos(across * 20.94395f);
            field *= 1.0f - rowsOpen * .30f * row * (1.0f - smoothstep(.05f, .16f, footprint));
            const float levee = paddyLineCover(leveeDistance, PADDY_LEVEE_HALF_WIDTH, footprint);
            const float path = paddyLineCover(pathDistance, PADDY_PATH_HALF_WIDTH, footprint);
            const float road = paddyLineCover(roadDistance, PADDY_ROAD_HALF_WIDTH, footprint);
            float3 ground = field;
            // Levees keep the meadow turf (and its seasonal straw).
            // Raised levees: a wet, dark margin at the water line, a shaded rim
            // and the turf crown, so they read as low banks, not paint lines.
            const float wetMargin = paddyLineCover(leveeDistance, PADDY_LEVEE_HALF_WIDTH + .22f, footprint) - levee;
            ground *= 1.0f - wetMargin * .35f;
            const float crown = paddyLineCover(leveeDistance, PADDY_LEVEE_HALF_WIDTH * .55f, footprint);
            ground = lerp(ground, color * .70f, levee - crown);
            ground = lerp(ground, color * .92f, crown);
            // Field paths are mostly turf over two worn wheel tracks; block
            // roads are compacted gravel. Neither should outshine the fields.
            ground = lerp(ground, lerp(color * .90f, float3(.205f, .182f, .140f), .45f), path);
            ground = lerp(ground, float3(.235f, .215f, .178f), road);
            const float open = (1.0f - max(levee, max(path, road))) * fieldInside;
            // Outside a whole field only the paths and roads are drawn.
            ground = lerp(lerp(color, ground, max(path, road)), ground, fieldInside);
            color = lerp(color, ground, site);
            // Wind ruffles patches of the water; calm patches mirror more.
            const float ripple = cinemaNoise(input.worldPosition.xz / 9.0f + fieldDraw * 53.0f) * .7f +
                cinemaNoise(input.worldPosition.xz / 2.7f) * .3f;
            paddyFlood = flood * open * site * (.55f + .75f * ripple);
            surface_roughness = lerp(surface_roughness, .12f, paddyFlood);
        }
    }
    // Wetland identity is live presentation too: the authored class only tinted
    // the grass a shade greener. Dark mud hollows, straw-gold reed beds and
    // shallow standing pools (low roughness, so they mirror the sky) make marsh
    // read as marsh. The class code is interpolated, so weights fall off
    // smoothly at the patch edge; pools are bounded by the same weight and never
    // touch ground height, shadows, depth or placement.
    {
        const float wetlandCover = terrain_surface_dry_cover(input.materialAux.z,
            input.waterKindWeights.x, input.waterKindWeights.y,
            input.waterKindWeights.z, input.waterKindWeights.w);
        const float wetlandWeight = terrain_surface_authored_cover_weight(
            input.waterKindWeights.x, wetlandCover) *
            (1.0f - smoothstep(0.0f, 0.85f, wetlandCover));
        [branch] if (wetlandWeight > .01f && water_type == 0U && debugMode == 0U) {
            const float2 wetXZ = input.worldPosition.xz;
            const float wetFootprint = max(length(ddx(wetXZ)), length(ddy(wetXZ)));
            const float wetFine = 1.0f - smoothstep(.5f, 3.5f, wetFootprint);
            const float wetBroad = cinemaNoise(wetXZ / 38.0f + 7.0f);
            const float wetMid = cinemaNoise(wetXZ / 11.0f - 3.0f);
            const float wetGrain = cinemaNoise(wetXZ / 3.1f + 19.0f);
            const float pool = smoothstep(.62f, .74f, wetBroad * .75f + wetMid * .25f) * wetlandWeight;
            const float mud = smoothstep(.45f, .70f, wetMid) * wetlandWeight;
            const float reed = smoothstep(.40f, .70f, wetBroad * .6f + wetGrain * .4f) *
                wetlandWeight * (1.0f - pool);
            color = lerp(color, color * float3(.62f, .58f, .50f), mud * .55f);
            color = lerp(color, float3(.34f, .33f, .16f) * (.88f + wetGrain * .24f * wetFine), reed * .42f);
            color = lerp(color, float3(.045f, .075f, .085f), pool * .85f);
            surface_roughness = lerp(surface_roughness, .55f, mud * (1.0f - pool) * .5f);
            surface_roughness = lerp(surface_roughness, .10f, pool);
        }
    }
    // Mountain relief is live presentation, after every material-cache route.
    // Macro normals still own altitude/slope selection; added detail cannot
    // spread onto plains or alter ground height, depth, shadows or placement.
    const float3 mountainMacroNormal = normalize(input.worldNormal);
    const float mountainWeight = debugMode == 0U && water_type == 0U ?
        mountainSurfaceWeight(altitude, mountainMacroNormal) *
        (1.0f - smoothstep(180000.0f, 500000.0f, cameraWorldHeight)) : 0.0f;
    float mountainRidge = .48f;
    [branch] if (mountainWeight > .001f) {
        const float mountainFootprint = max(length(ddx(input.worldPosition)), length(ddy(input.worldPosition)));
        applyMountainMaterial(input.worldPosition, mountainMacroNormal, mountainFootprint,
            seed, mountainWeight, normal, color, surface_roughness, mountainRidge);
    }
    const float3 sun = normalize(sunDirection);
    const float shadow = shadowFactor(input.worldPosition, normal);
    // Apply after the material cache. Preserve the dark wet margin at the
    // waterline, and let exposed rock and sunnier slopes emerge on a thaw.
    float liveSnow = 0.0f;
    if (debugMode == 0U && cameraWorldHeight < 900000.0f) {
        float cover = snowOnSurface(input.worldPosition, normal);
        if (cover > .001f) {
            const float exposed = saturate(dot(normal, sun)) * daylight * shadow *
                (1.0f - snowTuning.y);
            // Cached dry pages omit the shore classification. Use the
            // continuous sea-level distance on coastal maps so the snow
            // margin matches the native terrain across page boundaries.
            const bool coast = fixture == 3U || fixture == 5U || fixture == 6U;
            const float bank = coast ? smoothstep(.06f, 1.35f, altitude) :
                (water_type != 0 ? smoothstep(-.12f, .9f, -input.waterDepth) : 1.0f);
            cover *= bank * (1.0f - exposed * .17f);
            const float snow = terrainSnowPatchCoverage(cover, input.worldPosition, 8.0f);
            liveSnow = snow;
            const float relief = terrainSnowMicroRelief(input.worldPosition.xz, .65f);
            color = snowAlbedo(color, snow) * (1.0f + relief * snow * .10f);
            const float3 position = float3(input.worldPosition.x - cameraOriginXZ.x,
                input.worldPosition.y, input.worldPosition.z - cameraOriginXZ.y);
            normal = cinemaBump(normal, position, relief, .035f * snow);
            surface_roughness = lerp(surface_roughness, .72f, snow);
        }
    }
    // View-dependent presentation only, after all cache writes and after the
    // shadow lookup. Analytic noise gradients avoid derivatives in divergent
    // branches and keep cast shadows and geographic material selection intact.
    const float3 detailDx = ddx(input.worldPosition);
    const float3 detailDy = ddy(input.worldPosition);
    const float detailFootprint = max(length(detailDx), length(detailDy));
    const bool detailPerspective = dot(cameraRow3.xyz, cameraRow3.xyz) > .5f;
    const float3 detailEye = float3(clipMinX, clipMinZ, clipMaxX);
    const float3 detailPosition = float3(input.worldPosition.x - cameraOriginXZ.x,
        input.worldPosition.y, input.worldPosition.z - cameraOriginXZ.y);
    const float detailDistance = detailPerspective ? length(detailEye - detailPosition) : cameraWorldHeight;
    const float detailBudget = smoothstep(TERRAIN_DETAIL_BUDGET_OFF,
        TERRAIN_DETAIL_BUDGET_FULL, gpuWorkTuning.z);
    const float detailVisibility = detailBudget *
        (1.0f - smoothstep(TERRAIN_DETAIL_HEIGHT_START, TERRAIN_DETAIL_HEIGHT_END, cameraWorldHeight)) *
        (1.0f - smoothstep(TERRAIN_DETAIL_DISTANCE_START, TERRAIN_DETAIL_DISTANCE_END, detailDistance)) *
        (1.0f - saturate(paddyFlood));
    [branch] if (debugMode == 0U && water_type == 0U && detailVisibility > .001f) {
        const float3 macroNormal = normalize(input.worldNormal);
        const float slope = smoothstep(.16f, .65f, length(macroNormal.xz));
        const float rockWeight = saturate(slope * (1.0f - grass_f * .65f) + mountainWeight * .6f);
        const float sandWeight = input.shoreDistance >= 0.0f ?
            (1.0f - smoothstep(3.0f, 35.0f, input.shoreDistance)) * (1.0f - rockWeight) : 0.0f;
        const float wetCover = terrain_surface_dry_cover(input.materialAux.z,
            input.waterKindWeights.x, input.waterKindWeights.y,
            input.waterKindWeights.z, input.waterKindWeights.w);
        const float marsh = terrain_surface_authored_cover_weight(input.waterKindWeights.x, wetCover) *
            (1.0f - smoothstep(0.0f, .85f, wetCover));
        // Frequencies in metres: soft turf, granular soil/sand, ridged rock,
        // and stretched wind-sculpted snow. Gradients remain in world axes.
        const float scale = lerp(2.0f, 1.15f, saturate((1.0f - grass_f) * .7f + sandWeight * .3f));
        const float2 stretch = lerp(1.0f.xx, float2(.42f, 1.0f), liveSnow);
        const float fineFilter = 1.0f - smoothstep(scale * .12f, scale * .42f, detailFootprint);
        [branch] if (fineFilter > .001f) {
            const float3 field = mountainValueGradient(input.worldPosition.xz * stretch / scale,
                seed ^ 0x44455431U);
            const float ridge = 1.0f - abs(field.x * 2.0f - 1.0f);
            const float ridgeDerivative = -2.0f * sign(field.x - .5f);
            const float ridgeMix = rockWeight * (1.0f - liveSnow);
            float2 gradient = field.yz * stretch * lerp(1.0f, ridgeDerivative, ridgeMix);
            float relief = lerp(field.x - .5f, ridge - .5f, ridgeMix);
            [branch] if (gpuWorkTuning.z > TERRAIN_DETAIL_SECOND_LAYER) {
                const float secondScale = scale * .48f;
                const float secondFilter = 1.0f - smoothstep(secondScale * .12f,
                    secondScale * .42f, detailFootprint);
                [branch] if (secondFilter > .001f) {
                    const float3 second = mountainValueGradient(input.worldPosition.xz / secondScale + 31.0f,
                        seed ^ 0x44455432U);
                    const float secondWeight = smoothstep(TERRAIN_DETAIL_SECOND_LAYER, 1.0f,
                        gpuWorkTuning.z) * secondFilter * .35f * (1.0f - liveSnow * .65f);
                    gradient += second.yz * secondWeight;
                    relief += (second.x - .5f) * secondWeight;
                }
            }
            const float strength = TERRAIN_DETAIL_NORMAL_STRENGTH * detailVisibility * fineFilter *
                lerp(.55f, 1.0f, rockWeight) * lerp(1.0f, .48f, liveSnow) * (1.0f - marsh * .35f);
            const float3 worldGradient = float3(gradient.x, 0.0f, gradient.y);
            const float3 tangent = worldGradient - macroNormal * dot(worldGradient, macroNormal);
            normal = normalize(normal - tangent * strength);
            color *= 1.0f + relief * TERRAIN_DETAIL_CAVITY_STRENGTH * detailVisibility * fineFilter *
                saturate(rockWeight + (1.0f - grass_f) * .6f) * (1.0f - liveSnow);
            surface_roughness = saturate(surface_roughness + length(gradient) * strength * .12f *
                (1.0f - liveSnow) * (1.0f - weatherWetness() * .75f));
        }
        // 12-78 m material variation is also evaluated on cache reads, using
        // the same world fields rather than cached-path-only material weights.
        const float midFilter = 1.0f - smoothstep(2.0f, 8.0f, detailFootprint);
        [branch] if (midFilter > .001f) {
            const float mid = terrain_hash01(input.worldPosition.xz + float2(7.0f, 19.0f),
                seed ^ 0x47454f33U, 12.0f);
            const float broad = terrain_hash01(input.worldPosition.xz + float2(-93.0f, 57.0f),
                seed ^ 0x47454f32U, 78.0f);
            const float variation = (mid - .5f) * .55f + (broad - .5f) * .45f;
            const float amount = detailVisibility * midFilter * TERRAIN_DETAIL_MID_STRENGTH;
            color *= 1.0f + variation * amount * lerp(1.0f, .65f, rockWeight);
            color *= 1.0f.xxx + variation * amount * lerp(float3(.18f, .05f, -.14f),
                float3(.25f, .03f, -.20f), rockWeight);
            surface_roughness = saturate(surface_roughness + variation * amount * .24f *
                (1.0f - liveSnow) * (1.0f - weatherWetness() * .75f));
        }
        // Rain and wet hollows soften the added mineral response without
        // replacing the existing snow, marsh and flooded-field materials.
        surface_roughness = lerp(surface_roughness, min(surface_roughness, .58f),
            detailVisibility * (1.0f - liveSnow) *
            saturate(weatherWetness() * .25f + marsh * .18f));
    }
    // Apply after shadow and snow evaluation: only the visible lighting normal
    // changes, and winter cover and shadow bias keep their physical inputs.
    const float farBudget = smoothstep(FAR_TERRAIN_BUDGET_OFF,
        FAR_TERRAIN_BUDGET_FULL, gpuWorkTuning.z);
    const float farVisibility = farBudget *
        smoothstep(.30f, 1.5f, detailFootprint) *
        (1.0f - smoothstep(FAR_TERRAIN_DISTANCE_START,
            FAR_TERRAIN_DISTANCE_END, detailDistance)) *
        (1.0f - saturate(paddyFlood));
    [branch] if (debugMode == 0U && water_type == 0U && farVisibility > .001f) {
        const float3 macroNormal = normalize(input.worldNormal);
        const float slope = smoothstep(.10f, .48f, length(macroNormal.xz));
        const float wetCover = terrain_surface_dry_cover(input.materialAux.z,
            input.waterKindWeights.x, input.waterKindWeights.y,
            input.waterKindWeights.z, input.waterKindWeights.w);
        const float marsh = terrain_surface_authored_cover_weight(input.waterKindWeights.x, wetCover) *
            (1.0f - smoothstep(0.0f, .85f, wetCover));
        const float landWeight = farVisibility * slope * (1.0f - marsh) *
            (1.0f - saturate(shore_packed));
        [branch] if (landWeight > .001f) {
            const float broadFilter = 1.0f - smoothstep(30.0f, 75.0f, detailFootprint);
            const float3 broad = mountainValueGradient(input.worldPosition.xz /
                FAR_TERRAIN_MACRO_SCALE, seed ^ 0x46415231U);
            float3 gradient = float3(broad.y, 0.0f, broad.z) *
                (FAR_TERRAIN_NORMAL_STRENGTH * broadFilter);
            float mineral = broad.x;
            [branch] if (gpuWorkTuning.z > FAR_TERRAIN_SECOND_LAYER) {
                const float filter = 1.0f - smoothstep(5.0f, 16.0f, detailFootprint);
                [branch] if (filter > .001f) {
                    // Elevation is the long axis: the creases follow the
                    // fall line without rotating world coordinates per pixel.
                    const float axis = smoothstep(.20f, .80f, abs(macroNormal.x) /
                        max(.001f, abs(macroNormal.x) + abs(macroNormal.z)));
                    const float3 a = mountainValueGradient(float2(input.worldPosition.x,
                        input.worldPosition.y * .25f) / FAR_TERRAIN_GULLY_SCALE,
                        seed ^ 0x46415232U);
                    const float3 b = mountainValueGradient(float2(input.worldPosition.z,
                        input.worldPosition.y * .25f) / FAR_TERRAIN_GULLY_SCALE,
                        seed ^ 0x46415233U);
                    const float3 gully = lerp(float3(a.y, a.z * .25f, 0.0f),
                        float3(0.0f, b.z * .25f, b.y), axis);
                    const float tier = smoothstep(FAR_TERRAIN_SECOND_LAYER, 1.0f, gpuWorkTuning.z);
                    gradient += gully * (FAR_TERRAIN_GULLY_STRENGTH * filter * tier * slope);
                    mineral = lerp(mineral, lerp(a.x, b.x, axis), .35f * filter * tier);
                }
            }
            const float3 tangent = gradient - macroNormal * dot(gradient, macroNormal);
            normal = normalize(normal - tangent * landWeight * lerp(1.0f, .45f, liveSnow));
            // Work with the existing classified material instead of replacing
            // it; this preserves rock, soil, meadow and seasonal snow shares.
            const float variation = (mineral - .5f) * FAR_TERRAIN_MATERIAL_STRENGTH *
                landWeight * broadFilter * (1.0f - liveSnow) * (1.0f - canopyMerge);
            color *= (1.0f + variation) * (1.0f.xxx + variation *
                lerp(float3(.18f, .08f, -.16f), float3(.40f, .04f, -.30f), mountainWeight));
        }
    }
    const float ndotl = saturate(dot(normal, sun));
    const float hemi = saturate(normal.y * 0.5f + 0.5f);
    const float cloudSun=cinemaCloudShadow(input.worldPosition,sun,
        waterTuning.w,vegetationTuning.w,weatherWetness());
    const float3 moonDirection = normalize(float3(-sun.x, max(0.32f, sun.y), -sun.z));
    const float moonNdotl = saturate(dot(normal, moonDirection));
    const float3 moonColor = sceneMoonIrradiance();
    const float forestMembership=saturate(input.woodlandWeights.x+
        input.woodlandWeights.y+input.woodlandWeights.z);
    const float grassWrap = pow(saturate(dot(normal, sun) * 0.55f + 0.45f), 1.8f);
    const float3 grassSubsurface = color * float3(1.16f, 0.98f, 0.44f) *
        grassWrap * grass_f * (0.22f + 0.48f * shadow) * daylight * 0.34f * cloudSun *
        (1.0f - forestMembership * .88f);
    // Terrain-facing ambient response preserves geographic slope relief even
    // when indirect skylight dominates. It follows the actual sun and normal,
    // stays neutral on level ground and does not change the terrain geometry.
    const float slopeRelief=smoothstep(.06f,.48f,length(normal.xz));
    const float sheltered=1.0f-saturate(ndotl*1.35f);
    // Geographic curvature comes from the authored heightfield (below .5 is
    // a hollow). Combine it with the physical slope to retain connected valley
    // shade in both bare terrain and forest floor, without darkening flat land.
    const float valleyHollow=saturate((.50f-saturate(input.materialAux.y))*2.4f);
    // Woodland membership is interpolated from actual authored forest
    // classes, not a height or distance stripe. Only the grass/floor share is
    // sheltered; exposed rock and the sampled shore keep their own lighting.
    const float forestFloorShelter=forestMembership*
        max(smoothstep(.15f,.70f,grass_f),canopyMerge*.88f)*
        (1.0f-saturate(shore_packed));
    const float canopyDirectShade = 1.0f - canopyMerge * .22f;
    const float forestVisibility = METROPLEX_FOREST_SHELTER != 0 ?
        terrain_surface_forest_visibility(forestFloorShelter) : 1.0f;
    const float coastalCanopyFill=fixture==3U ?
        forestMembership*(1.0f-shadow)*daylight*.25f : 0.0f;
    const float terrainAmbientVisibility=(1.0f-.18f*slopeRelief*sheltered*daylight)*
        (1.0f-.24f*valleyHollow*slopeRelief)*forestVisibility;
    // Open sky still lights ground the sun cannot reach. Without this fill a
    // hill's cast shadow and shaded flank crushed to an unreadable black band.
    const float skyShadowFill = (1.0f - shadow * cloudSun) * daylight *
        (1.0f - weatherWetness() * .6f) * (terrainAmbientVisibility + coastalCanopyFill);
    // Cloud shade retains skylight. A nearby object fully blocking the sun
    // has visibly deeper contact shade, especially across open short grass.
    const float castShade = daylight * (1.0f-shadow) * (1.0f-weatherWetness()*.65f);
    const float contactSkylight = 1.0f - .27f * castShade;
    const float3 shadowSkyScale = shadowIndirectScale(shadow, weatherWetness());
    const float3 lighting = sceneAmbientColor() * (0.86f + hemi * 0.42f + skyShadowFill * .19f) *
        contactSkylight * shadowSkyScale *
        (terrainAmbientVisibility+coastalCanopyFill) +
        moonColor * moonNdotl * 0.24f +
        sunColor * ((ndotl * 0.86f + .30f * saturate(normal.y) * eveningLightWeight()) * shadow * daylight * cloudSun * canopyDirectShade);
    // A restrained broad highlight gives rock and wet soil a readable value
    // response without another texture sample or a new render pass. b2
    // clipMinX/clipMinZ/clipMaxX carry the exact camera-relative eye (see the
    // water path below); the former fixed +Y view ignored the camera.
    const bool perspectiveView = dot(cameraRow3.xyz, cameraRow3.xyz) > 0.5f;
    const float3 eyeRelative = float3(clipMinX, clipMinZ, clipMaxX);
    const float3 fragmentRelative = float3(input.worldPosition.x - cameraOriginXZ.x,
        input.worldPosition.y, input.worldPosition.z - cameraOriginXZ.y);
    const float3 viewToEye = perspectiveView ?
        normalize(eyeRelative - fragmentRelative) : -normalize(cameraRow2.xyz);
    const float terrainSpec = cinemaSpecularLobe(normal, viewToEye, sun,
        saturate(surface_roughness), .04f);
    const float moonSpec = cinemaSpecularLobe(normal, viewToEye, moonDirection,
        saturate(surface_roughness), .04f);
    const float wetness = weatherWetness();
    float3 lit = saturate(color * lighting + grassSubsurface * sunColor +
        terrainSpec * 0.86f * (1.0f + highland * 0.35f) * shadow * sunColor * daylight * cloudSun * canopyDirectShade +
        moonSpec * 0.24f * (1.0f + highland * 0.35f) * moonColor);
    if (cinemaEnabled()) {
        lit=color*sunColor*(.30f*saturate(normal.y)*eveningLightWeight()*shadow*daylight*cloudSun*canopyDirectShade)+
            color*cinemaAmbient(normal,daylight, nightFactor * nightAmbientScale(),wetness)*sceneIndirectScale()*(terrainAmbientVisibility+coastalCanopyFill)*contactSkylight*shadowSkyScale+
            color*float3(.125f,.145f,.190f)*sceneIndirectScale()*skyShadowFill*.65f*shadowSkyScale+
            cinemaDirect(color,normal,viewToEye,sun,
                lerp(surface_roughness,.76f,wetness),.035f)*sunColor*3.65f*(1-wetness*.68f)*shadow*daylight*cloudSun*canopyDirectShade+
            grassSubsurface*sunColor*1.35f+
            color*moonColor*moonNdotl*.22f;
    }
    // Meadow chroma: the compounded display grade pushed sunlit grass to zero
    // blue, so the whole plain read as one flat yellow-green. Keep turf a
    // little softer than foliage, and softer still with distance, which also
    // separates foreground from background without another haze layer.
    if (debugMode == 0U) {
        const float viewDistance = perspectiveView ?
            length(eyeRelative - fragmentRelative) : cameraWorldHeight;
        const float turfWeight = grass_f * (1.0f - forestMembership * .6f);
        const float chromaSoftening = turfWeight *
            (.14f + .16f * smoothstep(350.0f, 3200.0f, viewDistance));
        const float litLuma = dot(lit, float3(.2126f, .7152f, .0722f));
        lit = lerp(lit, litLuma.xxx * float3(.97f, 1.0f, 1.04f), chromaSoftening);
    }
    // Flooded paddies before transplanting mirror the sky, brighter at
    // grazing angles. Rice cover removes the effect as it grows.
    if (paddyFlood > .001f) {
        const float3 up = float3(0.0f, 1.0f, 0.0f);
        const float3 reflected = reflect(-viewToEye, up);
        const float3 skyMirror = cinemaGlazingEnvironment(reflected, sun, sunColor,
            daylight, wetness) * (shadow * .25f + .45f);
        const float fresnel = .02f + .98f * pow(1.0f - saturate(dot(viewToEye, up)), 5.0f);
        lit = lerp(lit, skyMirror, paddyFlood * (.06f + .62f * fresnel));
    }
    const float national_lod = smoothstep(500000.0f, 900000.0f, cameraWorldHeight);
    const bool japan_ocean = (fixture == 5U || fixture == 6U) &&
        altitude <= 0.05f;
#if defined(METROPLEX_RESIDENT_PROVEN_DRY)
    const bool on_water = false;
#else
    const bool on_water = input.waterDepth > -1.5f && water_type != 0 &&
        (japan_ocean || shore_packed >= 0.78f || national_lod > 0.0f);
#endif
    // Snow crystals are resolved only while their world-space cells span pixels.
    // Reuse the terrain footprint, so distant slopes never shimmer.
    static const float SNOW_SPARKLE_SCALE = .16f;
    static const float SNOW_SPARKLE_STRENGTH = .12f;
    const float snowSparkleFade = (1.0f-smoothstep(.025f,.16f,detailFootprint))*
        (1.0f-smoothstep(40.0f,180.0f,length(eyeRelative-fragmentRelative)))*
        smoothstep(.45f,.85f,gpuWorkTuning.z);
    if (liveSnow > .001f && snowSparkleFade > .001f && !on_water) {
        const float crystal = cinemaNoise(floor(input.worldPosition.xz/SNOW_SPARKLE_SCALE)+71.0f);
        const float glint = smoothstep(.78f,.95f,crystal)*pow(saturate(dot(reflect(-sun,normal),viewToEye)),8.0f);
        lit += sunColor*daylight*shadow*liveSnow*glint*snowSparkleFade*SNOW_SPARKLE_STRENGTH;
    }
    if (!on_water)
        lit *= lerp(1.0f.xxx,float3(.90f,.95f,1.06f),liveSnow*(1.0f-shadow)*.35f);
    float cachedSkyContribution=0.0f;
    if (!on_water && national_lod < 1.0f) {
        // Damp soil and rock respond most on upward faces. Keep the highlight
        // broad and bounded so wet terrain reads as wet rather than metallic.
        const float rainFacing = saturate(normal.y * 0.86f + 0.14f);
        lit *= 1.0f - wetness * rainFacing * 0.13f;
        lit += (terrainSpec * sunColor * daylight + moonSpec * moonColor) *
            wetness * rainFacing * 0.085f;
    }
    // The same interpolated material signals are present on resident and
    // overview meshes. Wet vertices commonly carry no underwater distance,
    // so this is only a proxy in the mixed shoreline cells; uniform ocean
    // falls back to the deep end of the scale. Evaluate derivatives before
    // the per-pixel water branch.
    const float oceanMembership=min(saturate(shore_packed),saturate(input.waterKindWeights.y));
    const float oceanProxyDepth=WATER_TERRAIN_DEPTH_MAX *
        smoothstep(WATER_TERRAIN_DEPTH_EDGE,WATER_TERRAIN_DEPTH_FULL,oceanMembership);
    float oceanDepthFootprint=0.0f;
    // This condition is uniform for the draw; derivatives are never taken
    // inside the divergent water/land branch. Low quality has no breakers.
    [branch] if ((fixture==5U || fixture==6U) &&
        gpuWorkTuning.z>=.45f && vegetationTuning.z>=1.0f)
        oceanDepthFootprint=fwidth(oceanProxyDepth);
    if (on_water) {
        float3 water_col = water_type == 1 ? float3(0.07f, 0.22f, 0.42f) :
            (water_type == 3 ? float3(0.08f, 0.20f, 0.28f) : float3(0.10f, 0.28f, 0.36f));
        if (fixture == 5U || fixture == 6U)
            water_col = float3(0.10f, 0.18f, 0.21f);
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
            const float3 cachedReflection=reflect(-overviewView,float3(0,1,0));
            const float cacheWeight=cinemaWaterSkyCacheProjection(
                cachedReflection,cameraRow0,cameraRow1,cameraRow3,
                disasterExplosion.w).z*cinemaWaterSkyCacheHorizonFade(cachedReflection);
            const bool proxyOcean=japan_ocean && water_type==1U;
            const float shoreSlope=smoothstep(.20f,.65f,
                length(input.worldNormal.xz)/max(.05f,abs(input.worldNormal.y)));
            const float4 waterResult=cinemaWaterAndCache(input.worldPosition.xz,overviewView,
                sun,sunColor,daylight,nightFactor,clipMaxZ,proxyOcean ? oceanProxyDepth : input.waterDepth,
                waterTuning.x,weatherWetness(),vegetationTuning.w,
                min(uint(vegetationTuning.z), gpuWorkTuning.z < .45f ? 0U : 3U),water_type,input.worldPosition,0.0f.xxx,0.0f,
                cinemaEnabled() ? .5f : seasonalGround.z,0.0f.xxx,cacheWeight,-1.0f,
                proxyOcean ? shoreSlope : 0.0f,proxyOcean ? oceanDepthFootprint : 0.0f);
#if METROPLEX_WATER_DIAGNOSTIC != 0 && METROPLEX_WATER_DIAGNOSTIC != 7
        return float4(waterResult.rgb,1.0f);
#endif
            lit=waterResult.rgb;
            cachedSkyContribution=waterResult.a;
        }
    }
    const float national_land_lod = national_lod;
    [branch] if (mountainWeight > .001f && !on_water) {
        const float shelter = lerp(.42f, 1.0f, mountainRidge);
        lit *= lerp(1.0f, shelter, mountainWeight * .66f);
        // A thin cool sky/moon edge follows crest-facing rock, with no glow
        // in the gullies. It works in ordinary gameplay and cinema alike.
        const float grazing = pow(1.0f - saturate(dot(normal, viewToEye)), 4.0f);
        const float crest = smoothstep(.34f, .80f, mountainRidge);
        const float skyFacing = saturate(normal.y * .65f + moonNdotl * .35f);
        lit += float3(.055f, .085f, .15f) * grazing * crest * skyFacing *
            mountainWeight * lerp(.16f, .65f, nightFactor);
        // Subtle mineral-scale aerial perspective supplements the shared
        // post-process atmosphere; night haze is capped to keep a dark ridge.
        const float mountainDistance = perspectiveView ? length(eyeRelative - fragmentRelative) : cameraWorldHeight;
        const float haze = smoothstep(1800.0f, 18000.0f, mountainDistance) *
            mountainWeight * lerp(.08f, .24f, daylight);
        lit = lerp(lit, lerp(float3(.008f, .014f, .028f),
            float3(.16f, .205f, .26f), daylight), haze);
    }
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
        if (debugMode == 0U) {
            // The playable 1:1 overview retains actual metres. Only the
            // legacy orbital presentation uses exaggerated height.
            const float snowHeight = snowTuning.w > .5f ?
                max(0.0f, input.worldPosition.y - overviewDepthSeparation) : nationalHeightM;
            const float3 location = float3(input.worldPosition.x, snowHeight, input.worldPosition.z);
            const float snow = snowRegionalCover(location) *
                (1.0f - nationalSlope * .27f);
            aerialAlbedo = lerp(aerialAlbedo, float3(.36f, .41f, .48f), snow);
        }
        const float aerialLuma = dot(aerialAlbedo,
            float3(.2126f, .7152f, .0722f));
        aerialAlbedo = saturate(lerp(aerialLuma.xxx, aerialAlbedo,
            decalTuning.w));

        // A camera-side moon key and a weak opposing fill preserve both sides
        // of mountain ranges. This is DEM hillshade, not texture-baked relief,
        // so Honshu's spine and the Kyushu/Hokkaido ranges remain coherent.
        const float3 aerialKey = normalize(float3(-0.58f, 0.73f, -0.36f));
        const float3 aerialFill = normalize(float3(0.42f, 0.82f, 0.39f));
        const float keyLight = saturate(dot(normal, aerialKey));
        const float fillLight = saturate(dot(normal, aerialFill));
        const float reliefShade = lerp(1.0f,
            0.43f + keyLight * 0.74f + fillLight * 0.16f,
            disasterTuning.z);
        const float landVariation = 0.88f + regionalCover * 0.16f +
            (fieldCover - 0.5f) * 0.08f;
        const float3 aerialExposure = aerialAlbedo * reliefShade * landVariation;
        lit = lerp(lit, aerialExposure, national_land_lod);
    } else if (!on_water && debugMode == 0U && cameraWorldHeight > 2500.0f) {
        // Preserve landform relief and biome contrast at zoomed-out Metropolitan
        // views (3-72 km), where fine surface detail has faded out and coarse
        // mesh normals flatten slopes into uniform hills.
        const float macroLod = smoothstep(2500.0f, 16000.0f, cameraWorldHeight) *
            (1.0f - national_land_lod);
        const float ridgeLo = terrain_hash01(input.worldPosition.xz,
            seed ^ 0x6d616331U, 4200.0f);
        const float ridgeMid = terrain_hash01(input.worldPosition.xz +
            float2(1900.0f, -1100.0f), seed ^ 0x6d616332U, 1350.0f);
        const float ridgeFine = terrain_hash01(input.worldPosition.xz +
            float2(-650.0f, 920.0f), seed ^ 0x6d616333U, 460.0f);
        const float macroBias = terrain_hash01(input.worldPosition.xz +
            float2(820.0f, 410.0f), seed ^ 0x6d616334U, 460.0f);
        const float macroDiffX = terrain_hash01(input.worldPosition.xz +
            float2(180.0f, 0.0f), seed ^ 0x6d616332U, 1350.0f) - ridgeMid;
        const float macroDiffZ = terrain_hash01(input.worldPosition.xz +
            float2(0.0f, 180.0f), seed ^ 0x6d616332U, 1350.0f) - ridgeMid;
        const float3 sunDir = normalize(float3(sunDirection.x, max(0.25f, sunDirection.y), sunDirection.z));
        const float3 microN = normalize(normal + float3(-macroDiffX * 2.6f, 0.0f, -macroDiffZ * 2.6f));
        const float slope = saturate(length(normal.xz) * 1.6f);
        const float microHillshade = saturate(dot(microN, sunDir)) - saturate(dot(normal, sunDir));
        const float biomePattern = (ridgeLo - 0.5f) * 0.24f + (ridgeMid - 0.5f) * 0.16f +
            (ridgeFine - 0.5f) * 0.10f + (macroBias - 0.5f) * 0.04f;
        const float ridgeContrast = 1.0f + macroLod * (biomePattern + microHillshade * (0.45f + slope * 0.45f));
        const float3 highlandSlate = float3(dot(lit, float3(0.35f, 0.48f, 0.17f)),
            dot(lit, float3(0.30f, 0.49f, 0.21f)), dot(lit, float3(0.26f, 0.42f, 0.32f)));
        lit = max(0.0f, lit * ridgeContrast);
        lit = lerp(lit, highlandSlate * (0.92f + ridgeFine * 0.18f),
            macroLod * saturate(slope * 0.55f) * 0.42f);
    }

    if (debugMode == 0U) {
        const float waveCrest = disasterWaveCrest(input.worldPosition.xz);
        if (on_water) {
            const float foam = saturate(waveCrest * 0.82f);
            lit = lerp(lit * (1.0f - waveCrest * 0.24f),
                float3(.68f, .82f, .86f), foam);
        } else if (input.worldPosition.y < waterLevel + 2.0f) {
            const float spray = waveCrest * (1.0f - smoothstep(
                waterLevel - 0.5f, waterLevel + 2.0f,
                input.worldPosition.y));
            lit = lerp(lit, float3(.32f, .45f, .48f),
                saturate(spray * .48f));
        }
        lit += float3(1.0f, .63f, .28f) *
            disasterExplosionLight(input.worldPosition.xz,
                input.worldPosition.y) * 2.2f;
    }
#if defined(METROPLEX_VIRTUAL_MATERIAL_READ)
    // Baked virtual-material tiles carry the ground photos at full weight, while the
    // screen fades them by its pixel footprint (see the model below). Measured on the
    // real Tokyo lowland, the resident page read 3-8% darker than the overview beside
    // it at far range; near range is exact because the two weights agree.
    {
        // Model of the mismatch: the bake multiplies the ground photos in at the tile
        // texel size (full weight), while the screen fades them with its own pixel
        // footprint. The photos average slightly darker than 1, so the bake carries
        // that bias into every mip. Remove the difference between the two weights.
        const float atlasFootprint = max(length(ddx(input.worldPosition)), length(ddy(input.worldPosition)));
        const float heightFade = smoothstep(280.0f, 1000.0f, cameraWorldHeight);
        const float bakedPhoto = lerp(.72f, .18f, heightFade);
        const float livePhoto = (1.0f - smoothstep(.18f, .95f * max(.25f, gpuWorkTuning.z), atlasFootprint)) *
            lerp(.72f, .18f, max(smoothstep(.18f, .85f, atlasFootprint), heightFade));
        lit *= (1.0f - VIRTUAL_PHOTO_BIAS * livePhoto) / (1.0f - VIRTUAL_PHOTO_BIAS * bakedPhoto);
    }
#endif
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
    } else if (debugMode == 10) {
        debug = color;
    } else if (debugMode == 11) {
        debug = shadow.xxx;
    } else if (debugMode == 12) {
        debug = lit;
    } else if (debugMode == 13) {
        debug = overviewMesh == 0 ? float3(.05f,.65f,.10f) :
            overviewMesh == 1 ? float3(.65f,.08f,.10f) : float3(.08f,.15f,.65f);
    } else if (debugMode == 20) {
        // RGB = riparian / dense / sparse woodland membership. The total
        // alone concealed discontinuities between different woodland classes.
        debug = input.woodlandWeights;
    }
    if (debugMode == 0 || (debugMode >= 14 && debugMode != 20)) {
        // The post-process owns one height/distance atmosphere for all surfaces.
        const float informationViewStrength = informationViewStrengthValue();
        if (informationViewStrength > 0.001f) {
            const float luminance = dot(debug, float3(0.299f, 0.587f, 0.114f));
            const float3 backdrop = informationViewStrength > 0.85f ?
                float3(0.48f,0.47f,0.45f) + luminance * 0.24f : luminance * float3(0.52f, 0.60f, 0.64f);
            debug = lerp(debug, backdrop, informationBackdropAmount(informationViewStrength));
        }
    }
    // Resident terrain owns colour and depth. Stencil masks the coarse mesh
    // behind it, so shores must not blend with the low safety plane anymore.
    if(informationRegionsEnabled!=0U && informationDrawMode==2U && input.waterDepth<=.01f && debugMode==0U)
        debug=applyInformationColor(debug,input.worldPosition,diagnostic_normal,sunDirection,true,false);
    // Only terrain's colour pass sees this state. Roads, buildings, construction
    // previews, shadow/depth passes and the saved heightfield remain physical.
    // Uniform None branch avoids derivatives, palette and contour work in the
    // normal path. Use geographic Y (the VS already restores overview offsets),
    // never SV_POSITION.z, camera distance or a shared sea-level depth proxy.
    [branch] if (terrainVisualizationMode != 0U && debugMode == 0U && !on_water) {
        if (terrainVisualizationMode == 1U) {
            const float coverage = terrain_contour_coverage(input.worldPosition.y,
                fwidth(input.worldPosition.y));
            const float luminance = dot(debug, float3(.299f, .587f, .114f));
            // Pale lines remain legible over shaded forest and rock; dark
            // lines remain legible over light soil, sand and sunlit grass.
            const float3 ink = luminance < .22f ? float3(.93f, .84f, .65f) :
                float3(.025f, .018f, .010f);
            debug = lerp(debug, ink, coverage);
        } else if (terrainVisualizationMode == 2U) {
            const TerrainElevationColor ramp = terrain_elevation_color(input.worldPosition.y);
            // A restrained fixed hillshade keeps slopes readable at night and
            // limits map brightness below construction-preview highlights.
            const float hillshade = .60f + .27f * saturate(dot(diagnostic_normal,
                normalize(float3(-.45f, .82f, -.35f))));
            debug = float3(ramp.r, ramp.g, ramp.b) * hillshade;
        }
    }
    // Japan's terrain-owned ocean already has its own water lighting. The
    // screen-space reflection pass turns this broad surface into solid blue.
    return float4(debug,debugMode==0U && on_water && national_lod<.001f &&
        fixture != 5U && fixture != 6U ?
        (disasterExplosion.w>.5f ? 2.0f+cachedSkyContribution : 2.5f) : 1.0f);
}

#if defined(METROPLEX_TERRAIN_MATERIAL_WRITE)
struct TerrainMaterialOutput {
    float4 scene : SV_Target0;
    float4 color : SV_Target1;
    float4 normal : SV_Target2;
    uint2 aux : SV_Target3;
};
TerrainMaterialOutput terrainMaterialWritePS(PixelInput input) {
    TerrainMaterialOutput output;
    output.scene=mainPS(input);
    output.color=terrainMaterialColor;
    output.normal=terrainMaterialNormal;
    output.aux=terrainMaterialAux;
    return output;
}
#endif
