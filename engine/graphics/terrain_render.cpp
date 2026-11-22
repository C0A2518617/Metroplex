#include "engine/graphics/terrain_render.h"
#include "engine/graphics/hachiyo_surface_mesh.h"
#include "engine/graphics/terrain_triangle_order.h"
#include "engine/terrain/road_elevation.h"
#include "engine/core/log.h"
#include "engine/graphics/virtual_material_ranges.h"

#include "engine/terrain/hydrology.h"
#include "engine/terrain/terrain_material.h"
#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <array>
#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {
namespace {
bool debug_flag(const char* name) {
    char* value = nullptr;
#ifdef _MSC_VER
    std::size_t length = 0U;
    if (_dupenv_s(&value, &length, name) != 0) return false;
    const bool enabled = value && std::strcmp(value, "1") == 0;
    std::free(value);
#else
    value = std::getenv(name);
    const bool enabled = value && std::strcmp(value, "1") == 0;
#endif
    return enabled;
}
}
bool debug_terrain_fullres() {
    static const bool enabled = debug_flag("METROPLEX_DEBUG_TERRAIN_FULLRES");
    return enabled;
}
bool debug_road_burial() {
    static const bool enabled = debug_flag("METROPLEX_DEBUG_ROAD_BURIAL");
    return enabled;
}

bool debug_no_landscape_overview() {
    static const bool enabled = debug_flag("METROPLEX_DEBUG_NO_LANDSCAPE_OVERVIEW");
    return enabled;
}
bool debug_landscape_overview() {
    static const bool enabled = debug_flag("METROPLEX_DEBUG_LANDSCAPE_OVERVIEW");
    return enabled;
}
void log_landscape_overview(const terrain::TerrainHeightfield& heightfield,
    const TerrainRenderMesh& mesh, std::size_t land_indices, const char* layer) {
    std::size_t points = 0U, higher = 0U, missing = 0U;
    double maximum = 0.0, max_x = 0.0, max_z = 0.0;
    double generated_minus_render = 0.0;
    const auto& config = heightfield.config();
    constexpr double pi = 3.14159265358979323846;
    const auto count = std::min(land_indices, mesh.indices.size());
    // METROPLEX_DEBUG_OVERVIEW_CENTER="x,z" aims the probe at a world position
    // (the hills centre is meaningless on Japan 1:1 terrain).
    double center_x = config.diagnostic_hills_center_x, center_z = config.diagnostic_hills_center_z;
    {
        char text[96]{};
        size_t size = 0U;
        if (!getenv_s(&size, text, "METROPLEX_DEBUG_OVERVIEW_CENTER") && size) {
            char* end = nullptr;
            const double x = std::strtod(text, &end);
            if (end != text && *end == ',') {
                char* end_z = nullptr;
                const double z = std::strtod(end + 1, &end_z);
                if (end_z != end + 1) { center_x = x; center_z = z; }
            }
        }
    }
    for (const double radius : {50.0, 100.0, 200.0, 400.0}) {
        for (int direction = 0; direction < 8; ++direction) {
            const double angle = static_cast<double>(direction) * pi / 4.0;
            const double x = center_x + radius * std::cos(angle);
            const double z = center_z + radius * std::sin(angle);
            bool found = false;
            double surface = 0.0;
            for (std::size_t i = 0U; i + 2U < count; i += 3U) {
                const auto ia = mesh.indices[i], ib = mesh.indices[i + 1U], ic = mesh.indices[i + 2U];
                if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) continue;
                const auto* a = mesh.vertices[ia].position;
                const auto* b = mesh.vertices[ib].position;
                const auto* c = mesh.vertices[ic].position;
                const double denominator = (b[2]-c[2])*(a[0]-c[0]) + (c[0]-b[0])*(a[2]-c[2]);
                if (std::abs(denominator) < 1.0e-12) continue;
                const double u = ((b[2]-c[2])*(x-c[0]) + (c[0]-b[0])*(z-c[2])) / denominator;
                const double v = ((c[2]-a[2])*(x-c[0]) + (a[0]-c[0])*(z-c[2])) / denominator;
                if (u < -1.0e-7 || v < -1.0e-7 || u+v > 1.0+1.0e-7) continue;
                const double height = u*a[1] + v*b[1] + (1.0-u-v)*c[1];
                if (!found || height > surface) surface = height;
                found = true;
            }
            if (!found) { ++missing; continue; }
            ++points;
            const double diff = surface - heightfield.sample_render_height(x, z);
            generated_minus_render = std::max(generated_minus_render, std::abs(static_cast<double>(
                heightfield.sample_generated_height(x, z)) - heightfield.sample_render_height(x, z)));
            if (diff > 0.0) ++higher;
            if (std::abs(diff) > maximum) { maximum = std::abs(diff); max_x = x; max_z = z; }
        }
    }
    core::log_format(core::LogLevel::Info,
        "Landscape overview: points={} overview_higher={} max_diff_m={:.6f} max_diff_at=({:.2f},{:.2f}) layer={} method=containing_cpu_triangle_absolute_diff missing={} max_generated_vs_render_m={:.6f}",
        points, higher, maximum, max_x, max_z, layer, missing, generated_minus_render);
}

namespace {
struct ProbeHit { bool found = false; double height = 0.0; std::array<double,3> normal{}; };
ProbeHit probe_mesh(const TerrainRenderMesh& mesh, std::size_t index_count, double x, double z) {
    ProbeHit best;
    const auto count = std::min(index_count, mesh.indices.size());
    for (std::size_t i = 0U; i + 2U < count; i += 3U) {
        const auto ia = mesh.indices[i], ib = mesh.indices[i + 1U], ic = mesh.indices[i + 2U];
        if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) continue;
        const auto& a = mesh.vertices[ia]; const auto& b = mesh.vertices[ib]; const auto& c = mesh.vertices[ic];
        const double d = (b.position[2]-c.position[2])*(a.position[0]-c.position[0]) +
            (c.position[0]-b.position[0])*(a.position[2]-c.position[2]);
        if (std::abs(d) < 1.0e-12) continue;
        const double u = ((b.position[2]-c.position[2])*(x-c.position[0]) + (c.position[0]-b.position[0])*(z-c.position[2])) / d;
        const double v = ((c.position[2]-a.position[2])*(x-c.position[0]) + (a.position[0]-c.position[0])*(z-c.position[2])) / d;
        if (u < -1.0e-7 || v < -1.0e-7 || u + v > 1.0 + 1.0e-7) continue;
        const double w = 1.0 - u - v;
        const double height = u*a.position[1] + v*b.position[1] + w*c.position[1];
        if (best.found && height <= best.height) continue;
        best.found = true; best.height = height;
        for (int k = 0; k < 3; ++k) best.normal[k] = u*a.normal[k] + v*b.normal[k] + w*c.normal[k];
    }
    return best;
}
}

void log_terrain_representation_probe(const terrain::TerrainHeightfield& heightfield,
    const TerrainRenderMesh& overview, std::span<const TerrainRenderPage* const> pages,
    double center_x, double center_z) {
    const auto normal_of = [&](double x, double z) {
        constexpr double reach = 8.0;
        const double dx = (heightfield.sample_render_height(x + reach, z) - heightfield.sample_render_height(x - reach, z)) / (2.0 * reach);
        const double dz = (heightfield.sample_render_height(x, z + reach) - heightfield.sample_render_height(x, z - reach)) / (2.0 * reach);
        const double inv = 1.0 / std::sqrt(1.0 + dx*dx + dz*dz);
        return std::array<double,3>{-dx*inv, inv, -dz*inv};
    };
    const auto fmt = [](const std::array<double,3>& n) {
        char text[96]; std::snprintf(text, sizeof text, "(%.3f,%.3f,%.3f)", n[0], n[1], n[2]); return std::string(text);
    };
    for (int axis = 0; axis < 2; ++axis) {
        for (int step = -20; step <= 20; ++step) {
            const double x = center_x + (axis == 0 ? step * 35.0 : 0.0);
            const double z = center_z + (axis == 1 ? step * 35.0 : 0.0);
            const auto truth_n = normal_of(x, z);
            const double truth_h = heightfield.sample_render_height(x, z);
            const auto over = probe_mesh(overview, overview.indices.size(), x, z);
            ProbeHit detail;
            for (const auto* page : pages) {
                if (x < page->bounds.minimum_x || x > page->bounds.maximum_x ||
                    z < page->bounds.minimum_y || z > page->bounds.maximum_y) continue;
                const auto hit = probe_mesh(page->mesh, page->mesh.indices.size(), x, z);
                if (hit.found) { detail = hit; break; }
            }
            core::log_format(core::LogLevel::Info,
                "RepProbe axis={} x={:.1f} z={:.1f} truth_h={:.3f} truth_n={} overview={} overview_h={:.3f} overview_n={} detail={} detail_h={:.3f} detail_n={}",
                axis, x, z, truth_h, fmt(truth_n), over.found, over.height, fmt(over.normal),
                detail.found, detail.height, fmt(detail.normal));
        }
    }
}

void log_road_burial(const terrain::TerrainHeightfield& heightfield,
    const transport::RoadNetworkSource& roads, std::span<const TerrainRenderPage* const> pages) {
    // Index the published CPU triangles in 32 m bins. Missing/cutout areas are
    // excluded; the GPU can still be displaying an older upload or fallback.
    struct Triangle { const TerrainRenderVertex* a; const TerrainRenderVertex* b; const TerrainRenderVertex* c; };
    const auto key = [](int x, int z) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U) |
            static_cast<std::uint32_t>(z);
    };
    std::unordered_map<std::uint64_t, std::vector<Triangle>> bins;
    for (const auto* page : pages) {
        const auto& mesh = page->mesh;
        for (std::size_t i = 0U; i + 2U < mesh.indices.size(); i += 3U) {
            const Triangle tri{&mesh.vertices[mesh.indices[i]], &mesh.vertices[mesh.indices[i + 1U]],
                &mesh.vertices[mesh.indices[i + 2U]]};
            const auto bin = [](float v) { return static_cast<int>(std::floor(static_cast<double>(v) / 32.0)); };
            const int x0 = bin(std::min({tri.a->position[0], tri.b->position[0], tri.c->position[0]}));
            const int x1 = bin(std::max({tri.a->position[0], tri.b->position[0], tri.c->position[0]}));
            const int z0 = bin(std::min({tri.a->position[2], tri.b->position[2], tri.c->position[2]}));
            const int z1 = bin(std::max({tri.a->position[2], tri.b->position[2], tri.c->position[2]}));
            for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x)
                bins[key(x, z)].push_back(tri);
        }
    }
    std::size_t samples = 0U, buried = 0U, missing = 0U;
    double max_depth = 0.0;
    for (const auto& segment : roads.segments()) {
        const auto profile = terrain::build_road_elevation_profile(heightfield, roads, segment);
        double distance = 5.0;
        for (std::size_t i = 0U; i < profile.samples.size(); ++i) {
            const auto& sample = profile.samples[i];
            if (i > 0U) distance += std::hypot(sample.position.x - profile.samples[i-1U].position.x,
                sample.position.y - profile.samples[i-1U].position.y);
            if (distance < 5.0) continue;
            distance = 0.0;
            const double x = sample.position.x, z = sample.position.y;
            const auto found = bins.find(key(static_cast<int>(std::floor(x / 32.0)),
                static_cast<int>(std::floor(z / 32.0))));
            bool hit = false;
            double surface = 0.0;
            if (found != bins.end()) for (const auto& tri : found->second) {
                const auto* a = tri.a->position; const auto* b = tri.b->position; const auto* c = tri.c->position;
                const double denominator = (b[2]-c[2])*(a[0]-c[0]) + (c[0]-b[0])*(a[2]-c[2]);
                if (std::abs(denominator) < 1.0e-12) continue;
                const double u = ((b[2]-c[2])*(x-c[0]) + (c[0]-b[0])*(z-c[2])) / denominator;
                const double v = ((c[2]-a[2])*(x-c[0]) + (a[0]-c[0])*(z-c[2])) / denominator;
                if (u < -1.0e-7 || v < -1.0e-7 || u+v > 1.0+1.0e-7) continue;
                const double height = u*a[1] + v*b[1] + (1.0-u-v)*c[1];
                if (!hit || height > surface) surface = height;
                hit = true;
            }
            if (!hit) { ++missing; continue; }
            ++samples;
            const double depth = surface - (sample.elevation + road_surface_render_offset);
            if (depth > 0.0) { ++buried; max_depth = std::max(max_depth, depth); }
        }
    }
    core::log_format(core::LogLevel::Info,
        "Road burial: samples={} buried={} max_depth_m={:.6f} lod_mode={} method=published_cpu_triangles_5m missing={} surface=profile_plus_road_offset",
        samples, buried, max_depth, debug_terrain_fullres() ? "fullres" : "lod", missing);
}
namespace {
std::size_t virtual_range_cpu_bytes(const TerrainRenderPage& page) noexcept {
    if (!page.virtual_ranges) return 0U;
    const auto& ranges = *page.virtual_ranges;
    std::size_t bytes = sizeof(ranges) + ranges.ranges.capacity() * sizeof(virtual_material_cache::TerrainRange);
    if (ranges.coverage) {
        const auto& coverage = *ranges.coverage;
        bytes += sizeof(coverage) + coverage.boundary.capacity() * sizeof(virtual_material_cache::CoverageEdge);
        for (const auto& seam : coverage.seams)
            bytes += seam.capacity() * sizeof(virtual_material_cache::SeamVertex);
    }
    return bytes;
}
std::uint64_t mix_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

// Terrain page versions cover normal edits, but a reset can replace an entire
// heightfield with freshly generated pages whose per-page versions begin at the
// same value. Include the procedural/render-relevant configuration in every
// page key so a staged LOD transition never commits geometry from the old
// heightfield after such a reset.
std::uint64_t terrain_render_config_hash(const terrain::TerrainHeightfield& heightfield) noexcept {
    const auto& config = heightfield.config();
    std::uint64_t hash = 0x54455252434F4E46ULL;
    hash = mix_u64(hash, config.resolution);
    hash = mix_u64(hash, std::bit_cast<std::uint64_t>(config.sample_spacing));
    hash = mix_u64(hash, static_cast<std::uint8_t>(config.fixture));
    hash = mix_u64(hash, config.seed);
    hash = mix_u64(hash, std::bit_cast<std::uint64_t>(config.amplitude));
    hash = mix_u64(hash, std::bit_cast<std::uint64_t>(config.frequency));
    hash = mix_u64(hash, std::bit_cast<std::uint64_t>(config.water_level));
    hash = mix_u64(hash, config.generator_version);
    hash = mix_u64(hash, static_cast<std::uint8_t>(config.blueprint_preset));
    // Settlement farmland changes land cover; other map content does not.
    if (config.map_content == terrain::TerrainMapContent::Settlements) hash = mix_u64(hash, 0x5345544CULL);
    return hash;
}

std::int32_t align_down(std::int32_t value, std::uint32_t tile) noexcept {
    const auto size = static_cast<std::int32_t>(std::max(1U, tile));
    auto quotient = value / size;
    if (value < 0 && value % size != 0) --quotient;
    return quotient * size;
}

float sample_world_height(const terrain::TerrainHeightfield& heightfield, std::int64_t global_x,
    std::int64_t global_z) noexcept {
    const double spacing = heightfield.config().sample_spacing;
    const double world_x = static_cast<double>(global_x) * spacing;
    const double world_z = static_cast<double>(global_z) * spacing;
    if (const auto sample = heightfield.sample_height(world_x, world_z);
        sample.status == terrain::TerrainSampleStatus::Resident) {
        return static_cast<float>(sample.height);
    }
    return heightfield.sample_render_height(world_x, world_z);
}

float sample_landscape_height(const terrain::TerrainHeightfield& field,
    std::int64_t x, std::int64_t z) noexcept {
    if (!terrain::terrain_generator_is_blueprint(field.config().generator_version))
        return sample_world_height(field, x, z);
    return field.sample_render_height(x * field.config().sample_spacing,
        z * field.config().sample_spacing);
}

terrain::WaterClassification query_authoritative_water(const terrain::TerrainHeightfield& heightfield,
    std::int64_t global_x, std::int64_t global_z, const terrain::HydrologySnapshot* hydrology,
    const terrain::WaterGeographySnapshot* water) noexcept {
    if (water != nullptr && water->covers(global_x, global_z)) {
        if (const auto* cell = water->find(global_x, global_z)) {
            if (!water_body_renderable(heightfield.config().fixture, cell->type)) return {};
            return {true, cell->type, cell->surface_level};
        }
        return {};
    }
    float height = sample_world_height(heightfield, global_x, global_z);
    std::uint64_t accumulation = 0;
    auto hydrology_config = terrain::HydrologyConfig{};
    if (hydrology != nullptr) {
        hydrology_config = hydrology->config();
        if (const auto* cell = hydrology->find(global_x, global_z); cell != nullptr && cell->valid) {
            accumulation = cell->accumulation;
            height = cell->height;
        }
    }
    const double spacing = heightfield.config().sample_spacing;
    auto classified = terrain::classify_water_sample(heightfield,
        static_cast<double>(global_x) * spacing,
        static_cast<double>(global_z) * spacing,
        height, accumulation, terrain::water_accumulation_threshold(
            heightfield.config().fixture, hydrology_config), global_x);
    if (classified.water && !water_body_renderable(heightfield.config().fixture, classified.type)) return {};
    return classified;
}

struct TerrainGridSample {
    std::int64_t x = 0;
    std::int64_t z = 0;
    friend bool operator==(const TerrainGridSample&, const TerrainGridSample&) = default;
};

struct TerrainGridSampleHash {
    std::size_t operator()(TerrainGridSample sample) const noexcept {
        std::uint64_t hash = 0x5445525247524944ULL;
        hash = mix_u64(hash, static_cast<std::uint64_t>(sample.x));
        hash = mix_u64(hash, static_cast<std::uint64_t>(sample.z));
        return static_cast<std::size_t>(hash);
    }
};

struct TerrainRenderSampleMemo {
    TerrainRenderSampleMemo(const terrain::TerrainHeightfield& source,
        const terrain::HydrologySnapshot* hydrology_snapshot,
        const terrain::WaterGeographySnapshot* water_snapshot, std::uint32_t render_step)
        : heightfield(source), hydrology(hydrology_snapshot), water(water_snapshot),
          enabled(render_step <= 2U || terrain::terrain_generator_is_blueprint(source.config().generator_version) ||
              source.config().generator_version==terrain::terrain_generator_new200k_version) {
        const auto preset=terrain::terrain_material_preset(source.config().fixture);
        shoreline_width=std::max({preset.ocean_shore_width,preset.lake_shore_width,22.F});
        shoreline_sample_step = source.render_shore_sample_step();
    }

    const terrain::TerrainHeightfield& heightfield;
    const terrain::HydrologySnapshot* hydrology = nullptr;
    const terrain::WaterGeographySnapshot* water = nullptr;
    bool enabled = false;
    // A bounded directional stencil spans physical beach width at every resident LOD.
    // The former four-source-sample search vanished at step 4/8 and turned
    // into a different material when a page changed mesh density.
    float shoreline_width = 22.F;
    std::int64_t shoreline_sample_step = 1;
    std::unordered_map<TerrainGridSample, float, TerrainGridSampleHash> heights;
    std::unordered_map<TerrainGridSample, terrain::WaterClassification, TerrainGridSampleHash> water_samples;

    float height(std::int64_t x, std::int64_t z) {
        if (!enabled) return sample_landscape_height(heightfield, x, z);
        const TerrainGridSample key{x, z};
        if (const auto found = heights.find(key); found != heights.end()) return found->second;
        const auto value = sample_landscape_height(heightfield, x, z);
        heights.emplace(key, value);
        return value;
    }

    terrain::WaterClassification classified_water(std::int64_t x, std::int64_t z) {
        if (!enabled) return query_authoritative_water(heightfield, x, z, hydrology, water);
        const TerrainGridSample key{x, z};
        if (const auto found = water_samples.find(key); found != water_samples.end()) return found->second;
        const auto value = query_authoritative_water(heightfield, x, z, hydrology, water);
        water_samples.emplace(key, value);
        return value;
    }
};

terrain::TerrainAuthoredSurfaceSample authored_source_sample(
    const terrain::TerrainPage& source, std::uint32_t sample_x, std::uint32_t sample_z,
    const TerrainRenderSampleMemo& memo) {
    const auto index = static_cast<std::size_t>(sample_z) * source.resolution + sample_x;
    if (!(source.edited && terrain::terrain_generator_is_japanese_coast(memo.heightfield.config().generator_version)) &&
        index < source.authored_flags.size() &&
        index < source.authored_bank_distances.size() &&
        index < source.authored_land_covers.size() &&
        index < source.authored_water_surfaces.size()) {
        terrain::TerrainAuthoredSurfaceSample result{};
        result.available = (source.authored_flags[index] & 1U) != 0U;
        result.water = (source.authored_flags[index] & 2U) != 0U;
        result.water_kind=static_cast<terrain::TerrainWaterKind>(source.authored_flags[index] >> 6U);
        result.water_surface=source.authored_water_surfaces[index];
        result.landform = static_cast<terrain::TerrainLandform>(
            (source.authored_flags[index] >> 2U) & 0x0FU);
        result.land_cover = static_cast<terrain::TerrainLandCover>(source.authored_land_covers[index]);
        result.river_bank_distance = source.authored_bank_distances[index];
        return result;
    }
    const auto stride = static_cast<std::int64_t>(source.resolution - 1U);
    const auto gx = static_cast<std::int64_t>(source.coord.x) * stride + sample_x;
    const auto gz = static_cast<std::int64_t>(source.coord.z) * stride + sample_z;
    const double spacing = memo.heightfield.config().sample_spacing;
    return memo.heightfield.sample_authored_surface(gx * spacing, gz * spacing);
}

std::uint8_t encode_terrain_sample(const terrain::TerrainPage& source,
    std::uint32_t sample_x, std::uint32_t sample_z,
    const terrain::TerrainAuthoredSurfaceSample& authored, TerrainRenderSampleMemo& memo) {
    const auto resolution = source.resolution;
    const auto stride = static_cast<std::int64_t>(resolution - 1U);
    const auto origin_x = static_cast<std::int64_t>(source.coord.x) * stride;
    const auto origin_z = static_cast<std::int64_t>(source.coord.z) * stride;
    const auto gx = origin_x + static_cast<std::int64_t>(sample_x);
    const auto gz = origin_z + static_cast<std::int64_t>(sample_z);
    const auto height = memo.height(gx, gz);
    const auto n = memo.height(gx, gz - 1);
    const auto s = memo.height(gx, gz + 1);
    const auto w = memo.height(gx - 1, gz);
    const auto e = memo.height(gx + 1, gz);
    const double spacing=memo.heightfield.config().sample_spacing;
    float curvature = std::clamp((height - (n + s + w + e) * 0.25F) / 1.5F + 0.5F, 0.0F, 1.0F);
    if (terrain::terrain_fixture_is_japan(memo.heightfield.config().fixture)) {
        // The overview mesh measures curvature against neighbours ~32 m away
        // (divided by 80 m). A 1.5 m stencil reads ~neutral on the smooth DEM,
        // so resident pages and the overview fed the material different
        // curvature and the page region showed as a plate. Use the same
        // macro-scale definition for both.
        constexpr double reach = 32.0;
        const double wx = static_cast<double>(gx) * spacing, wz = static_cast<double>(gz) * spacing;
        const auto& field = memo.heightfield;
        const float macro_mean = (field.sample_render_height(wx, wz - reach) +
            field.sample_render_height(wx, wz + reach) + field.sample_render_height(wx - reach, wz) +
            field.sample_render_height(wx + reach, wz)) * 0.25F;
        curvature = std::clamp((height - macro_mean) / 80.0F + 0.5F, 0.0F, 1.0F);
    }
    if (authored.available &&
        (memo.heightfield.config().fixture == terrain::TerrainFixture::Natural ||
        terrain::terrain_generator_is_blueprint(memo.heightfield.config().generator_version) ||
        memo.heightfield.config().generator_version==terrain::terrain_generator_new200k_version ||
        terrain::terrain_generator_is_japanese_coast(memo.heightfield.config().generator_version))) {
        const auto type=authored.water_kind==terrain::TerrainWaterKind::Lake ? terrain::WaterBodyType::Lake :
            authored.water_kind==terrain::TerrainWaterKind::Ocean ? terrain::WaterBodyType::Ocean : terrain::WaterBodyType::River;
        if(authored.water || authored.river_bank_distance<
            (type==terrain::WaterBodyType::Ocean?110.0:36.0)) {
            const float width=type==terrain::WaterBodyType::River ? 22.F :
                terrain::terrain_shore_width(memo.heightfield.config().fixture,type);
            const float proximity=std::max(static_cast<float>(std::max(0.0,authored.river_bank_distance))/width,
                terrain::terrain_shore_elevation_proximity(height,static_cast<float>(authored.water_surface),type));
            return terrain::pack_terrain_visual(true,type,proximity,curvature);
        }
        return terrain::pack_terrain_visual_land_cover(authored.land_cover,curvature);
    }
    if(!authored.available && !terrain::terrain_has_standing_water(memo.heightfield.config().fixture))
        return terrain::pack_terrain_visual(false,terrain::WaterBodyType::Lake,1.F,curvature);
    const auto here=memo.classified_water(gx,gz);
    if (here.water) return terrain::pack_terrain_visual(true,here.type,0.F,curvature);

    float nearest_proximity=1.F;
    auto water_type=terrain::WaterBodyType::Lake;
    float nearest_surface=0.F, nearest_width=1.F;
    // Authored interiors well outside their banks need no neighborhood search.
    // Legacy standing water is bounded by its configured surface elevation.
    const bool search=authored.available ? std::abs(authored.river_bank_distance)<memo.shoreline_width*1.5 :
        height<=memo.heightfield.config().water_level+4.0;
    const auto probe=[&](std::int64_t ox,std::int64_t oz) {
        const auto minimum = static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()) * stride;
        const auto maximum = (static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1) * stride;
        if (gx + ox < minimum || gx + ox >= maximum || gz + oz < minimum || gz + oz >= maximum) return;
        const auto classified=memo.classified_water(gx+ox,gz+oz);
        if(!classified.water)return;
        const float width=terrain::terrain_shore_width(memo.heightfield.config().fixture,classified.type);
        const float distance=static_cast<float>(std::hypot(static_cast<double>(ox),static_cast<double>(oz))*spacing);
        // Interpolate the dry/wet height pair to the surface rather than using
        // the wet sample centre; this avoids source-grid-sized dry gaps.
        const float wet_height=memo.height(gx+ox,gz+oz);
        const float crossing=std::clamp((height-classified.surface_level)/
            std::max(.001F,height-wet_height),0.F,1.F);
        const float proximity=std::max(distance*crossing/width,
            terrain::terrain_shore_elevation_proximity(height,classified.surface_level,classified.type));
        if(proximity<nearest_proximity) {
            nearest_proximity=proximity;water_type=classified.type;
            nearest_surface=classified.surface_level;nearest_width=width;
        }
    };
    if(search) {
        // Predict the shoreline on the local height gradient, then verify a
        // real water sample just beyond it. This is a classification probe,
        // not a height-only beach: an inland lowland never passes unchecked.
        const double dx=(e-w)/(2*spacing),dz=(s-n)/(2*spacing),slope=std::hypot(dx,dz);
        const double altitude=std::max(0.0,static_cast<double>(height)-memo.heightfield.config().water_level);
        if(slope>.001 && std::isfinite(slope)) {
            const double distance=altitude/slope;
            if(distance<memo.shoreline_width) {
                const double reach=std::min(
                    std::min(static_cast<double>(memo.shoreline_width),distance+2*spacing)/spacing,
                    static_cast<double>(4*memo.shoreline_sample_step));
                probe(static_cast<std::int64_t>(std::llround(-dx/slope*reach)),
                    static_cast<std::int64_t>(std::llround(-dz/slope*reach)));
            }
        }
        // Flat coves need a bounded fallback; four axial probes retain the
        // nearby water requirement without a full per-vertex 9x9 search.
        if(nearest_proximity>=1.F && (slope<.001 || altitude/slope<memo.shoreline_width))
            for(const auto offset:std::array<std::array<int,2>,4>{{{{-1,0}},{{1,0}},{{0,-1}},{{0,1}}}})
                probe(offset[0]*4*memo.shoreline_sample_step,offset[1]*4*memo.shoreline_sample_step);
    }
    if(nearest_proximity<1.F) {
        // The probe offsets are whole samples, so their distance advances in
        // sample-sized steps and the beach edge becomes a staircase. A real
        // water neighbour is confirmed; the height over its surface divided
        // by the local slope is the continuous distance to the waterline.
        const double slope=std::hypot((e-w)/(2*spacing),(s-n)/(2*spacing));
        if(slope>.002 && std::isfinite(slope)) {
            const float continuous=static_cast<float>(std::max(0.0,
                (static_cast<double>(height)-nearest_surface)/slope))/nearest_width;
            nearest_proximity=std::min(1.F,std::max(continuous,
                terrain::terrain_shore_elevation_proximity(height,nearest_surface,water_type)));
        }
        return terrain::pack_terrain_visual(true,water_type,nearest_proximity,curvature);
    }
    if(authored.available && !authored.water)
        return terrain::pack_terrain_visual_land_cover(authored.land_cover,curvature);
    return terrain::pack_terrain_visual(false,water_type,1.F,curvature);
}

std::uint32_t terrain_source_step(const terrain::TerrainPage& source, double extent,
    std::uint32_t render_step, const TerrainRenderSampleMemo& memo) {
    if (debug_terrain_fullres()) return 1U;
    // Edited earthworks are narrow gameplay geometry, not optional scenery.
    // Decimating a cut to a 4/8-sample grid can bridge its walls and bury a
    // physically valid rail/road alignment. Keep only those pages at source
    // precision, for every generator; unedited landscape keeps its normal LOD.
    std::uint32_t step = source.edited ? 1U : std::max(1U, render_step);
    if (memo.heightfield.config().generator_version == terrain::terrain_generator_new200k_version && !source.heights.empty()) {
        const auto [low, high] = std::minmax_element(source.heights.begin(), source.heights.end());
        // Match the water mesh's source-grid contour. Coarse bank triangles
        // rise through the water surface and leave a dark dry wedge between
        // the full-resolution river and its decimated terrain bank.
        const auto level = memo.heightfield.config().water_level;
        if (*low < level + .02 && *high >= level) step = 1U;
    }
    if(terrain::terrain_generator_is_hachiyo(memo.heightfield.config().generator_version) &&
        !source.heights.empty()) {
        const auto [low,high]=std::minmax_element(source.heights.begin(),source.heights.end());
        // Preserve the water intersection and edited earthworks at source
        // precision in every resident LOD. Authored signed-bank distance now
        // controls material shading, not this geometry refinement.
        if(source.edited || (*low<-.001F && *high>=HachiyoSurfaceMesh::water_level))step=1U;
    }
    if (terrain::terrain_generator_is_blueprint(memo.heightfield.config().generator_version) ||
        terrain::terrain_generator_is_japanese_coast(memo.heightfield.config().generator_version) ||
        memo.heightfield.config().fixture == terrain::TerrainFixture::Natural) {
        const bool center_is_grid_sample = (source.resolution - 1U) % 2U == 0U;
        const auto center = (source.resolution - 1U) / 2U;
        const auto bank = center_is_grid_sample ? authored_source_sample(source, center, center, memo) :
            memo.heightfield.sample_authored_surface(
                (source.coord.x + 0.5) * extent, (source.coord.z + 0.5) * extent);
        // Spend geometry at the water/ground intersection, not uniformly over
        // the world. Coarse triangles otherwise reintroduce a zigzag contour.
        if (std::abs(bank.river_bank_distance) < extent * 0.75 + 8.0 ||
            (terrain::terrain_generator_is_alpine_blueprint(
                memo.heightfield.config().generator_version) && bank.available &&
                bank.river_bank_distance >= -16.0 - extent * 0.707107 &&
                bank.river_bank_distance <= 56.0 + extent * 0.707107))
            step = 1U;
    }
    return step;
}

void append_terrain_source_mesh(TerrainRenderPage& dest, const terrain::TerrainPage& source,
    double extent, double spacing, std::uint32_t render_step,
    std::span<const TerrainRenderCutout> cutouts, TerrainRenderSampleMemo& memo) {
    dest.contains_edited_terrain = dest.contains_edited_terrain || source.edited;
    const auto resolution = source.resolution;
    const auto step = terrain_source_step(source, extent, render_step, memo);
    // Coastline refinement can request source-resolution vertices even when
    // the surrounding tile is coarse. Reuse neighboring height/shore probes
    // just as the other refined landscapes do.
    if (step == 1U && terrain::terrain_generator_is_japanese_coast(
            memo.heightfield.config().generator_version)) memo.enabled = true;
    // Include the last source edge even when the LOD step does not divide
    // the page stride, or exceeds it. Floor division leaves an uncovered strip.
    const std::uint32_t render_resolution = (resolution - 2U) / step + 2U;
    const auto vertex_offset = static_cast<std::uint32_t>(dest.mesh.vertices.size());
    dest.mesh.vertices.reserve(dest.mesh.vertices.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    dest.visual_values.reserve(dest.visual_values.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    dest.mesh.indices.reserve(dest.mesh.indices.size() +
        static_cast<std::size_t>(render_resolution - 1U) * (render_resolution - 1U) * 6U);
    const auto stride = static_cast<std::int64_t>(resolution - 1U);
    const auto origin_x = static_cast<std::int64_t>(source.coord.x) * stride;
    const auto origin_z = static_cast<std::int64_t>(source.coord.z) * stride;
    // Geometry may be decimated to 4-8 source samples, but normals at those
    // scales must describe the broad landform rather than one authored terrace
    // riser. Sample the authoritative (including edited) heightfield over a
    // physical macro span, using the same presentation bank grading as vertices.
    const bool hachiyo = terrain::terrain_generator_is_hachiyo(memo.heightfield.config().generator_version);
    const bool japan_surface = terrain::terrain_fixture_is_japan(memo.heightfield.config().fixture);
    const auto normal_step = memo.heightfield.render_normal_sample_step(step);
    const float inv_span = static_cast<float>(1.0 / std::max(1.0e-6,
        2.0 * spacing * static_cast<double>(normal_step)));
    for (std::uint32_t z = 0; z < render_resolution; ++z) {
        for (std::uint32_t x = 0; x < render_resolution; ++x) {
            const auto sample_x = std::min(x * step, resolution - 1U);
            const auto sample_z = std::min(z * step, resolution - 1U);
            const auto gx = origin_x + static_cast<std::int64_t>(sample_x);
            const auto gz = origin_z + static_cast<std::int64_t>(sample_z);
            const auto sampled_height = memo.height(gx, gz);
            // The shore distance and packed surface material use the same
            // authored sample, which can be procedural for an edited page.
            const auto authored = authored_source_sample(source, sample_x, sample_z, memo);
            const bool japan_water = japan_surface && authored.available && authored.water;
            // Japan's overview presents the sea at its authored surface. The
            // resident page must occupy that same plane; otherwise its seabed
            // takes the depth/stencil pixel and leaves a dark tile-shaped hole.
            const auto height = japan_water ?
                static_cast<float>(memo.heightfield.config().water_level) : sampled_height;
            const float world_x = static_cast<float>(static_cast<double>(source.coord.x) * extent + sample_x * spacing);
            const float world_z = static_cast<float>(static_cast<double>(source.coord.z) * extent + sample_z * spacing);
            const float west = memo.height(gx - normal_step, gz);
            const float east = memo.height(gx + normal_step, gz);
            const float north = memo.height(gx, gz - normal_step);
            const float south = memo.height(gx, gz + normal_step);
            const float dx = (east - west) * inv_span;
            const float dz = (south - north) * inv_span;
            const float inv = 1.0F / std::max(1.0e-5F, std::sqrt(dx * dx + 1.0F + dz * dz));
            dest.mesh.vertices.push_back({{world_x, height, world_z}, {-dx * inv, inv, -dz * inv}});
            if (japan_water) {
                dest.mesh.vertices.back().normal[0] = 0.0F;
                dest.mesh.vertices.back().normal[1] = 1.0F;
                dest.mesh.vertices.back().normal[2] = 0.0F;
            }
            if (memo.heightfield.config().fixture == terrain::TerrainFixture::Natural ||
                terrain::terrain_generator_is_blueprint(memo.heightfield.config().generator_version) ||
                memo.heightfield.config().generator_version == terrain::terrain_generator_new200k_version ||
                terrain::terrain_generator_is_japanese_coast(memo.heightfield.config().generator_version)) {
                // Riverbed is ground, even where its wet material uses the
                // same packed class as water. Only the separate surface reflects.
                dest.mesh.vertices.back().water_depth = -2.0F;
                if (authored.available)
                    dest.mesh.vertices.back().shore_distance = static_cast<float>(std::max(0.0, authored.river_bank_distance));
            }
            dest.visual_values.push_back(encode_terrain_sample(
                source, sample_x, sample_z, authored, memo));
        }
    }
    HachiyoSurfaceMesh shoreline(dest.mesh,dest.visual_values,memo.heightfield);
    if(hachiyo) {
        const auto original_end=static_cast<std::uint32_t>(dest.mesh.vertices.size());
        for(auto index=vertex_offset;index<original_end;++index)
            shoreline.set_height(index,dest.mesh.vertices[index].position[1]);
    }
    const auto emit_triangle=[&](const std::array<std::uint32_t,3>& triangle) {
        if(hachiyo)shoreline.append_triangle(triangle);
        else dest.mesh.indices.insert(dest.mesh.indices.end(),triangle.begin(),triangle.end());
    };
    std::vector<const TerrainRenderCutout*> local_cutouts;
    local_cutouts.reserve(cutouts.size());
    const auto page_minimum_x = static_cast<double>(source.coord.x) * extent;
    const auto page_minimum_z = static_cast<double>(source.coord.z) * extent;
    const auto page_maximum_x = page_minimum_x + extent;
    const auto page_maximum_z = page_minimum_z + extent;
    std::unordered_set<std::uint64_t> local_cutout_keys;
    local_cutout_keys.reserve(cutouts.size());
    const auto cutout_key = [](const TerrainRenderCutout& cutout) noexcept {
        const auto quantized = [](double value) {
            return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::llround(value * 1000.0)));
        };
        std::uint64_t key = 0x4355544F55544D53ULL;
        for (const auto value : {cutout.center_x, cutout.center_z, cutout.tangent_x,
                cutout.tangent_z, cutout.half_length, cutout.half_width, cutout.maximum_height})
            key = mix_u64(key, quantized(value));
        return key;
    };
    for (const auto& cutout : cutouts) {
        const auto radius = std::hypot(cutout.half_length, cutout.half_width);
        if (cutout.center_x + radius < page_minimum_x ||
            cutout.center_x - radius > page_maximum_x ||
            cutout.center_z + radius < page_minimum_z ||
            cutout.center_z - radius > page_maximum_z) continue;
        const auto key = cutout_key(cutout);
        const auto duplicate = std::any_of(local_cutouts.begin(), local_cutouts.end(),
            [&cutout, key, &local_cutout_keys](const auto* existing) {
                if (!local_cutout_keys.contains(key)) return false;
                return existing->center_x == cutout.center_x && existing->center_z == cutout.center_z &&
                    existing->tangent_x == cutout.tangent_x && existing->tangent_z == cutout.tangent_z &&
                    existing->half_length == cutout.half_length && existing->half_width == cutout.half_width &&
                    existing->maximum_height == cutout.maximum_height;
            });
        local_cutout_keys.insert(key);
        if (!duplicate)
            local_cutouts.push_back(&cutout);
    }
    // Canonical ordering makes overlapping portal unions independent of caller order.
    std::sort(local_cutouts.begin(), local_cutouts.end(), [](const auto* a, const auto* b) {
        return std::array{a->center_x,a->center_z,a->tangent_x,a->tangent_z,
            a->half_length,a->half_width,a->maximum_height} <
            std::array{b->center_x,b->center_z,b->tangent_x,b->tangent_z,
            b->half_length,b->half_width,b->maximum_height};
    });
    const auto append_clipped_triangle = [&](std::array<std::uint32_t, 3U> triangle) {
        using Polygon = std::vector<std::uint32_t>;
        std::vector<Polygon> pieces{Polygon(triangle.begin(),triangle.end())};
        for (const auto* cutout : local_cutouts) {
            const auto length = std::hypot(cutout->tangent_x,cutout->tangent_z);
            if (length <= 1.0e-9 || cutout->half_length <= 0 || cutout->half_width <= 0) continue;
            const auto tx=cutout->tangent_x/length, tz=cutout->tangent_z/length;
            // Inside every plane is the removable, height-limited portal prism.
            const std::array<std::array<double,4>,5> planes{{
                {tx,0,tz,-tx*cutout->center_x-tz*cutout->center_z-cutout->half_length},
                {-tx,0,-tz,tx*cutout->center_x+tz*cutout->center_z-cutout->half_length},
                {-tz,0,tx,tz*cutout->center_x-tx*cutout->center_z-cutout->half_width},
                {tz,0,-tx,-tz*cutout->center_x+tx*cutout->center_z-cutout->half_width},
                {0,1,0,-cutout->maximum_height}}};
            std::vector<Polygon> survivors;
            for (const auto& piece : pieces) {
                const bool separated=std::any_of(planes.begin(),planes.end(),[&](const auto& plane) {
                    return std::all_of(piece.begin(),piece.end(),[&](auto index) {
                        const auto& v=dest.mesh.vertices[index];
                        return plane[0]*v.position[0]+plane[1]*v.position[1]+plane[2]*v.position[2]+plane[3]>=0;
                    });
                });
                if(separated) { survivors.push_back(piece);continue; }
                auto remainder=piece;
                for (const auto& plane : planes) {
                    if(remainder.size()<3)break;
                    Polygon inside,outside;
                    const auto distance=[&](std::uint32_t index) {
                        const auto& v=dest.mesh.vertices[index];
                        return plane[0]*v.position[0]+plane[1]*v.position[1]+plane[2]*v.position[2]+plane[3];
                    };
                    for(std::size_t edge=0;edge<remainder.size();++edge) {
                        const auto from=remainder[edge],to=remainder[(edge+1)%remainder.size()];
                        const double da=distance(from),db=distance(to);
                        (da<=0 ? inside : outside).push_back(from);
                        if((da<0 && db>0)||(da>0 && db<0)) {
                            const auto t=static_cast<float>(da/(da-db));
                            const auto va=dest.mesh.vertices[from],vb=dest.mesh.vertices[to];
                            TerrainRenderVertex v;
                            for(std::size_t axis=0;axis<3;++axis) {
                                v.position[axis]=va.position[axis]+t*(vb.position[axis]-va.position[axis]);
                                v.normal[axis]=va.normal[axis]+t*(vb.normal[axis]-va.normal[axis]);
                            }
                            v.water_depth=va.water_depth+t*(vb.water_depth-va.water_depth);
                            v.shore_distance=va.shore_distance+t*(vb.shore_distance-va.shore_distance);
                            const auto index=static_cast<std::uint32_t>(dest.mesh.vertices.size());
                            dest.mesh.vertices.push_back(v);
                            dest.visual_values.push_back(dest.visual_values[t<.5F?from:to]);
                            if(hachiyo)shoreline.set_height(index,v.position[1]);
                            inside.push_back(index);outside.push_back(index);
                        } else if(da==0) {
                            outside.push_back(from);
                        }
                    }
                    if(outside.size()>=3)survivors.push_back(std::move(outside));
                    remainder=std::move(inside);
                }
            }
            pieces=std::move(survivors);
            if(pieces.empty())break;
        }
        for(const auto& piece:pieces)for(std::size_t i=1;i+1<piece.size();++i) {
            const auto& a=dest.mesh.vertices[piece[0]].position;
            const auto& b=dest.mesh.vertices[piece[i]].position;
            const auto& c=dest.mesh.vertices[piece[i+1]].position;
            if(std::abs((b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]))>1.0e-8F)
                emit_triangle({piece[0],piece[i],piece[i+1]});
        }
    };
    for (std::uint32_t z = 0; z + 1U < render_resolution; ++z) {
        for (std::uint32_t x = 0; x + 1U < render_resolution; ++x) {
            const auto a = vertex_offset + z * render_resolution + x;
            const auto b = a + 1U;
            const auto c = a + render_resolution;
            const auto d = c + 1U;
            if (local_cutouts.empty()) {
                emit_triangle({a,c,b});emit_triangle({b,c,d});
                continue;
            }
            append_clipped_triangle({a, c, b});
            append_clipped_triangle({b, c, d});
        }
    }
    sort_triangles_spatially(dest.mesh.vertices,dest.mesh.indices);
}

std::uint64_t terrain_cutout_hash(std::span<const TerrainRenderCutout> cutouts,
    const RoadRenderBounds& bounds) noexcept {
    std::uint64_t hash = 0x4355544F55544D53ULL;
    for (const auto& cutout : cutouts) {
        const auto extent = std::hypot(cutout.half_length, cutout.half_width);
        if (cutout.center_x + extent < bounds.minimum_x || cutout.center_x - extent > bounds.maximum_x ||
            cutout.center_z + extent < bounds.minimum_y || cutout.center_z - extent > bounds.maximum_y) continue;
        const auto quantized = [](double value) {
            return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::llround(value * 1000.0)));
        };
        hash = mix_u64(hash, quantized(cutout.center_x));
        hash = mix_u64(hash, quantized(cutout.center_z));
        hash = mix_u64(hash, quantized(cutout.tangent_x));
        hash = mix_u64(hash, quantized(cutout.tangent_z));
        hash = mix_u64(hash, quantized(cutout.half_length));
        hash = mix_u64(hash, quantized(cutout.half_width));
        hash = mix_u64(hash, quantized(cutout.maximum_height));
    }
    return hash;
}

std::uint64_t local_water_content(const terrain::TerrainHeightfield&, terrain::TerrainPageCoord tile,
    std::uint32_t tile_size, const terrain::HydrologySnapshot* hydrology, const terrain::WaterGeographySnapshot* water) {
    std::uint64_t hash = 0x4C4F43414C574154ULL;
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(tile.x)));
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(tile.z)));
    hash = mix_u64(hash, tile_size);
    if (hydrology != nullptr) hash = mix_u64(hash, hydrology->state_hash());
    if (water != nullptr) hash = mix_u64(hash, water->state_hash());
    return hash;
}

void append_terrain_source_visual(std::vector<std::uint8_t>& dest,
    const terrain::TerrainPage& source, std::uint32_t render_step, TerrainRenderSampleMemo& memo) {
    const auto resolution = source.resolution;
    const auto step = terrain_source_step(source,
        (resolution - 1U) * source.sample_spacing, render_step, memo);
    // Include the last source edge even when the LOD step does not divide
    // the page stride, or exceeds it. Floor division leaves an uncovered strip.
    const std::uint32_t render_resolution = (resolution - 2U) / step + 2U;
    dest.reserve(dest.size() + static_cast<std::size_t>(render_resolution) * render_resolution);
    for (std::uint32_t z = 0; z < render_resolution; ++z) {
        for (std::uint32_t x = 0; x < render_resolution; ++x) {
            const auto sample_x = std::min(x * step, resolution - 1U);
            const auto sample_z = std::min(z * step, resolution - 1U);
            const auto authored = authored_source_sample(source, sample_x, sample_z, memo);
            dest.push_back(encode_terrain_sample(source, sample_x, sample_z, authored, memo));
        }
    }
}

std::uint64_t water_page_content(const terrain::TerrainHeightfield& heightfield, terrain::TerrainPageCoord coord,
    const terrain::HydrologySnapshot& hydrology, const terrain::WaterGeographySnapshot* water) {
    const auto* source = heightfield.find_page(coord);
    if (source == nullptr) return 0;
    std::uint64_t hash = 0x5750474552454E44ULL;
    hash = mix_u64(hash, source->version);
    // Shoreline vertices sample neighboring heights even when hydrology is
    // unnecessary. Editing a halo page must invalidate this page as well.
    for (std::int32_t dz = -1; dz <= 1; ++dz) for (std::int32_t dx = -1; dx <= 1; ++dx) {
        const auto* neighbor = heightfield.find_page({coord.x + dx, coord.z + dz});
        hash = mix_u64(hash, neighbor != nullptr);
        if (neighbor) hash = mix_u64(hash, neighbor->version);
    }
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.x)));
    hash = mix_u64(hash, static_cast<std::uint64_t>(static_cast<std::uint32_t>(coord.z)));
    if (water != nullptr) hash = mix_u64(hash, water->state_hash());
    else hash = mix_u64(hash, hydrology.state_hash());
    return hash;
}

std::uint8_t water_traffic_for_type(terrain::WaterBodyType type,
    terrain::TerrainFixture fixture = terrain::TerrainFixture::Flat) noexcept {
    if (type == terrain::WaterBodyType::Ocean) return water_traffic_ocean;
    // Coastal's lake/ocean split at x=0 is a classification convention, not
    // a shoreline. Rendering both halves as one sea removes a straight seam.
    if (type == terrain::WaterBodyType::Lake && fixture == terrain::TerrainFixture::Coastal)
        return water_traffic_ocean;
    if (type == terrain::WaterBodyType::River) return water_traffic_river;
    return water_traffic_lake;
}
} // namespace

bool water_body_renderable(terrain::TerrainFixture fixture, terrain::WaterBodyType type) noexcept {
    if (type != terrain::WaterBodyType::River) return true;
    return fixture == terrain::TerrainFixture::Coastal || fixture == terrain::TerrainFixture::RiverValley ||
        terrain::terrain_fixture_is_japan(fixture) || fixture == terrain::TerrainFixture::Natural;
}

std::uint32_t terrain_zoom_visual_step(std::uint32_t quality_step, double world_height) noexcept {
    const auto base = std::max(1U, quality_step == 0U ? 2U : quality_step);
    if (!std::isfinite(world_height)) return base;
    // An eight-sample mesh at ordinary district height turns an oblique river
    // scarp into visible 8-16 metre triangles. Keep a 4-sample intermediate
    // mesh until those edges are genuinely sub-pixel; only regional views use
    // the coarsest resident mesh. This changes derived render geometry only.
    if (world_height >= 240.0) return std::max(base, 8U);
    if (world_height >= 48.0) return std::max(base, 4U);
    return base;
}

std::uint32_t terrain_zoom_tile_size(double world_height) noexcept {
    if (!std::isfinite(world_height)) return 1U;
    if (world_height >= 96.0) return 4U;
    if (world_height >= 48.0) return 2U;
    return 1U;
}

std::uint32_t camera_residency_radius(double world_height, double page_extent, double aspect,
    std::uint32_t minimum_radius, std::uint32_t maximum_radius, double pitch,
    double vertical_fov) noexcept {
    if (minimum_radius == 0U) minimum_radius = 1U;
    if (maximum_radius < minimum_radius) maximum_radius = minimum_radius;
    if (!std::isfinite(world_height) || !std::isfinite(page_extent) || page_extent <= 0.0 ||
        !std::isfinite(aspect) || aspect <= 0.0) return minimum_radius;
    const auto safe_pitch = std::clamp(std::isfinite(pitch) ? pitch : 0.0,
        road_camera_minimum_pitch, road_camera_horizon_maximum_pitch);
    const auto safe_fov = std::clamp(std::isfinite(vertical_fov) ? vertical_fov :
        road_camera_default_vertical_fov, 0.17453292519943295, 0.9599310885968813);
    const auto tan_half_fov = std::tan(safe_fov * 0.5);
    const auto distance = world_height / (2.0 * tan_half_fov);
    const auto sin_pitch = std::sin(safe_pitch);
    const auto cos_pitch = std::cos(safe_pitch);
    const auto eye_y = cos_pitch * distance;
    const auto eye_z = -sin_pitch * distance;
    double view_radius = 0.0;
    for (const double normalized_x : {-1.0, 1.0}) {
        for (const double normalized_y : {-1.0, 1.0}) {
            const auto direction_y = -cos_pitch +
                sin_pitch * normalized_y * tan_half_fov;
            if (direction_y >= -1.0e-6) return maximum_radius;
            const auto ray_distance = -eye_y / direction_y;
            const auto ground_x = ray_distance * normalized_x * tan_half_fov * aspect;
            const auto ground_z = eye_z + ray_distance *
                (sin_pitch + cos_pitch * normalized_y * tan_half_fov);
            view_radius = std::max(view_radius, std::hypot(ground_x, ground_z));
        }
    }
    const auto required = static_cast<std::uint32_t>(std::ceil(view_radius / page_extent)) + 1U;
    return std::clamp(required, minimum_radius, maximum_radius);
}

std::vector<TerrainRenderPageCache::LayoutTarget> TerrainRenderPageCache::collect_targets(
    const terrain::TerrainHeightfield& heightfield, const terrain::HydrologySnapshot* hydrology,
    std::uint32_t render_step, std::uint32_t tile_size,
    const terrain::WaterGeographySnapshot* water,
    std::span<const TerrainRenderCutout> cutouts) const {
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> candidates;
    candidates.reserve(heightfield.resident_pages().size());
    for (const auto* source : heightfield.resident_pages())
        candidates.insert({align_down(source->coord.x, tile_size), align_down(source->coord.z, tile_size)});
    std::vector<terrain::TerrainPageCoord> ordered;
    ordered.reserve(candidates.size());
    for (const auto tile : candidates) {
        bool complete = true;
        for (std::uint32_t dz = 0U; dz < tile_size && complete; ++dz)
            for (std::uint32_t dx = 0U; dx < tile_size; ++dx) {
                const auto x = static_cast<std::int64_t>(tile.x) + dx;
                const auto z = static_cast<std::int64_t>(tile.z) + dz;
                if (x > std::numeric_limits<std::int32_t>::max() ||
                    z > std::numeric_limits<std::int32_t>::max() ||
                    heightfield.find_page({static_cast<std::int32_t>(x),
                        static_cast<std::int32_t>(z)}) == nullptr) { complete = false; break; }
            }
        if (complete) ordered.push_back(tile);
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto left, const auto right) {
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    const auto extent = heightfield.page_extent();
    const auto source_config_hash = terrain_render_config_hash(heightfield);
    std::vector<LayoutTarget> result;
    result.reserve(ordered.size());
    for (const auto tile : ordered) {
        std::uint64_t geometry = 0x54494C4547454F4DULL;
        geometry = mix_u64(geometry, render_step);
        geometry = mix_u64(geometry, tile_size);
        geometry = mix_u64(geometry, source_config_hash);
        const auto visual = local_water_content(heightfield, tile, tile_size, hydrology, water);
        RoadRenderBounds bounds{static_cast<double>(tile.x) * extent,
            static_cast<double>(tile.z) * extent,
            (static_cast<double>(tile.x) + tile_size) * extent,
            (static_cast<double>(tile.z) + tile_size) * extent};
        geometry = mix_u64(geometry, terrain_cutout_hash(cutouts, bounds));
        for (std::uint32_t dz = 0U; dz < tile_size; ++dz) {
            for (std::uint32_t dx = 0U; dx < tile_size; ++dx) {
                const terrain::TerrainPageCoord coord{
                    static_cast<std::int32_t>(static_cast<std::int64_t>(tile.x) + dx),
                    static_cast<std::int32_t>(static_cast<std::int64_t>(tile.z) + dz)};
                const auto* source = heightfield.find_page(coord);
                geometry = mix_u64(geometry, source == nullptr ? 0U : source->version);
            }
        }
        for (const auto* edited : heightfield.render_edited_dependencies(tile, tile_size, render_step)) {
            geometry = mix_u64(geometry, static_cast<std::uint32_t>(edited->coord.x));
            geometry = mix_u64(geometry, static_cast<std::uint32_t>(edited->coord.z));
            geometry = mix_u64(geometry, edited->version);
        }
        result.push_back({tile, bounds, mix_u64(geometry, visual), geometry, visual});
    }
    return result;
}

const TerrainRenderMetrics& TerrainRenderPageCache::synchronize(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot* hydrology, std::uint32_t requested_step, std::uint32_t tile_size,
    std::uint32_t max_rebuilds, const terrain::WaterGeographySnapshot* water,
    std::span<const TerrainRenderCutout> cutouts) {
    return synchronize(heightfield, hydrology, requested_step, tile_size, max_rebuilds, water, cutouts, nullptr);
}

const TerrainRenderMetrics& TerrainRenderPageCache::synchronize(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot* hydrology, std::uint32_t requested_step, std::uint32_t tile_size,
    std::uint32_t max_rebuilds, const terrain::WaterGeographySnapshot* water,
    std::span<const TerrainRenderCutout> cutouts, TerrainRenderSyncDiagnostics* diagnostics) {
    if (diagnostics != nullptr) *diagnostics = {};
    // One cache has one staging owner. Switching back to the synchronous API
    // invalidates async tickets, but never discards the published pages.
    abandon_async_staging();
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    const auto resolution = heightfield.config().resolution;
    const std::uint32_t default_step = resolution >= 33U ? 2U : 1U;
    const std::uint32_t render_step = requested_step == 0U ? default_step : std::max(1U, requested_step);
    tile_size = std::max(1U, tile_size);
    const auto spacing = heightfield.config().sample_spacing;
    const auto extent = heightfield.page_extent();
    const bool active_layout_changed = !pages_.empty() && std::any_of(pages_.begin(), pages_.end(),
        [render_step, tile_size](const auto& entry) {
            return entry.second.visual_step != render_step || entry.second.tile_size != tile_size;
        });
    // The dense Close mesh reuses most samples dozens of times. Coarser LODs
    // touch too few vertices per source page to amortize hash-table insertion.
    TerrainRenderSampleMemo sample_memo(heightfield, hydrology, water, render_step);
    const auto collect_started = diagnostics ? std::chrono::steady_clock::now() :
        std::chrono::steady_clock::time_point{};
    const auto collected_targets = collect_targets(
        heightfield, hydrology, render_step, tile_size, water, cutouts);
    if (diagnostics != nullptr) {
        diagnostics->target_collection_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - collect_started).count();
        diagnostics->targets = collected_targets.size();
    }
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> tiles;
    tiles.reserve(collected_targets.size());
    for (const auto& target : collected_targets) tiles.insert(target.id);

    const auto summarize_published_pages = [&] {
        publish_pages();
        metrics_.pages = pages_.size();
        for (const auto* page : page_views_) {
            metrics_.vertices += page->mesh.vertices.size();
            metrics_.indices += page->mesh.indices.size();
            metrics_.cpu_bytes += page->mesh.vertices.capacity() * sizeof(TerrainRenderVertex) +
                page->mesh.indices.capacity() * sizeof(std::uint32_t) + page->visual_values.capacity() + virtual_range_cpu_bytes(*page);
            metrics_.gpu_bytes += page->mesh.vertices.size() * sizeof(TerrainRenderVertex) +
                page->mesh.indices.size() * sizeof(std::uint32_t) + page->visual_values.size();
        }
    };

    // A tile-size/mesh-step change used to override the page budget and rebuild
    // every page in this call.  On a 4x4 resident ring that can make a single
    // terrain-cache frame cost tens of milliseconds.  Build the replacement
    // privately, retain the last coherent layout for rendering, then publish
    // exactly one atomic swap when every target is ready.
    if (layout_staging_active_ && !active_layout_changed) {
        // The player returned to the original LOD before the staged layout was
        // ready. The active cache is once again the requested layout, so throw
        // away only derived staging data and let the normal path process edits.
        layout_staging_pages_.clear();
        layout_staging_targets_.clear();
        layout_staging_next_target_ = 0U;
        layout_staging_active_ = false;
    }
    if (layout_staging_active_ || (active_layout_changed && max_rebuilds == 0U)) {
        auto targets = collected_targets;
        const auto target_matches_staging = [&] {
            if (!layout_staging_active_ || layout_staging_render_step_ != render_step ||
                layout_staging_tile_size_ != tile_size || layout_staging_targets_.size() != targets.size()) return false;
            for (std::size_t index = 0U; index < targets.size(); ++index) {
                const auto& staged = layout_staging_targets_[index];
                const auto& target = targets[index];
                if (staged.id != target.id || staged.source_version != target.source_version ||
                    staged.geometry_version != target.geometry_version ||
                    staged.visual_version != target.visual_version) return false;
            }
            return true;
        };
        if (!target_matches_staging()) {
            // A terrain edit/reset, streamed-page eviction, hydrology result,
            // cutout edit, or another zoom change makes every staged page a
            // different generation. Never mix those generations at commit.
            layout_staging_pages_.clear();
            layout_staging_targets_ = std::move(targets);
            layout_staging_next_target_ = 0U;
            layout_staging_render_step_ = render_step;
            layout_staging_tile_size_ = tile_size;
            layout_staging_active_ = true;
        }

        constexpr std::uint32_t default_layout_staging_budget = 4U;
        // Existing callers use larger values for ordinary dirty-page work.
        // Once a coherent-layout transition is active, however, its CPU work
        // must stay bounded even if an edit path supplied that larger budget.
        const auto staging_budget = std::clamp(
            max_rebuilds == 0U ? default_layout_staging_budget : max_rebuilds,
            1U, default_layout_staging_budget);
        std::uint32_t staged = 0U;
        bool staging_valid = true;
        while (layout_staging_next_target_ < layout_staging_targets_.size() && staged < staging_budget) {
            const auto& target = layout_staging_targets_[layout_staging_next_target_];
            TerrainRenderPage page{};
            page.id = target.id;
            page.source_version = target.source_version;
            page.geometry_version = target.geometry_version;
            page.visual_version = target.visual_version;
            page.visual_step = render_step;
            page.tile_size = tile_size;
            page.bounds = target.bounds;
            for (std::uint32_t dz = 0; dz < tile_size && staging_valid; ++dz) {
                for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                    const terrain::TerrainPageCoord coord{target.id.x + static_cast<std::int32_t>(dx),
                        target.id.z + static_cast<std::int32_t>(dz)};
                    const auto* source = heightfield.find_page(coord);
                    // The target set above contains only complete resident
                    // tiles. This guard makes an asynchronous reset fail
                    // closed instead of creating a hole/NaN page.
                    if (source == nullptr || source->resolution < 2U) {
                        staging_valid = false;
                        break;
                    }
                    append_terrain_source_mesh(page, *source, extent, spacing, render_step,
                        cutouts, sample_memo);
                }
            }
            if (!staging_valid || page.visual_values.size() != page.mesh.vertices.size()) break;
            layout_staging_pages_[target.id] = std::move(page);
            ++layout_staging_next_target_;
            ++staged;
        }
        if (!staging_valid) {
            layout_staging_pages_.clear();
            layout_staging_targets_.clear();
            layout_staging_next_target_ = 0U;
            layout_staging_active_ = false;
        } else if (layout_staging_next_target_ == layout_staging_targets_.size()) {
            std::size_t created = 0U;
            std::size_t updated = 0U;
            std::size_t destroyed = 0U;
            std::size_t uploaded = 0U;
            for (const auto& [id, page] : layout_staging_pages_) {
                const auto old = pages_.find(id);
                if (old == pages_.end()) {
                    ++created;
                    uploaded += page.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
                        page.mesh.indices.size() * sizeof(std::uint32_t) + page.visual_values.size();
                } else if (old->second.geometry_version != page.geometry_version) {
                    ++updated;
                    uploaded += page.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
                        page.mesh.indices.size() * sizeof(std::uint32_t) + page.visual_values.size();
                } else if (old->second.visual_version != page.visual_version) {
                    ++updated;
                    uploaded += page.visual_values.size();
                }
            }
            for (const auto& [id, page] : pages_) {
                (void)page;
                if (!layout_staging_pages_.contains(id)) ++destroyed;
            }
            pages_.swap(layout_staging_pages_);
            layout_staging_pages_.clear();
            layout_staging_targets_.clear();
            layout_staging_next_target_ = 0U;
            layout_staging_active_ = false;
            metrics_.pages_created = created;
            metrics_.pages_updated = updated;
            metrics_.pages_destroyed = destroyed;
            metrics_.gpu_upload_bytes = uploaded;
        }
        summarize_published_pages();
        metrics_.mesh_generation_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }

    // Preserve the legacy synchronous behavior for direct callers that pass
    // an explicit rebuild budget during a layout transition. The interactive
    // application path uses zero and therefore takes the staged branch above.
    if (active_layout_changed) max_rebuilds = 0U;
    std::uint32_t rebuilt = 0;
    for (const auto& target : collected_targets) {
        const auto tile = target.id;
        const auto geometry = target.geometry_version;
        const auto visual = target.visual_version;
        const auto content = target.source_version;
        const auto bounds = target.bounds;
        const auto found = pages_.find(tile);
        if (found != pages_.end() && found->second.source_version == content &&
            found->second.visual_step == render_step && found->second.tile_size == tile_size) continue;
        if (max_rebuilds != 0U && rebuilt >= max_rebuilds) continue;
        if (found != pages_.end() && found->second.geometry_version == geometry &&
            found->second.visual_step == render_step && found->second.tile_size == tile_size &&
            !terrain::terrain_generator_is_hachiyo(heightfield.config().generator_version) &&
            !found->second.mesh.vertices.empty()) {
            auto& page = found->second;
            page.virtual_ranges.reset();
            page.visual_values.clear();
            for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
                for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                    const terrain::TerrainPageCoord coord{tile.x + static_cast<std::int32_t>(dx), tile.z + static_cast<std::int32_t>(dz)};
                    const auto* source = heightfield.find_page(coord);
                    if (source == nullptr) continue;
                    append_terrain_source_visual(
                        page.visual_values, *source, render_step, sample_memo);
                }
            }
            if (page.visual_values.size() == page.mesh.vertices.size()) {
                page.source_version = content;
                page.visual_version = visual;
                metrics_.gpu_upload_bytes += page.visual_values.size();
                ++metrics_.pages_updated;
                ++rebuilt;
                continue;
            }
        }
        TerrainRenderPage page{};
        page.id = tile;
        page.source_version = content;
        page.geometry_version = geometry;
        page.visual_version = visual;
        page.visual_step = render_step;
        page.tile_size = tile_size;
        page.bounds = bounds;
        for (std::uint32_t dz = 0; dz < tile_size; ++dz) {
            for (std::uint32_t dx = 0; dx < tile_size; ++dx) {
                const terrain::TerrainPageCoord coord{tile.x + static_cast<std::int32_t>(dx), tile.z + static_cast<std::int32_t>(dz)};
                const auto* source = heightfield.find_page(coord);
                if (source == nullptr) continue;
                append_terrain_source_mesh(page, *source, extent, spacing, render_step,
                    cutouts, sample_memo);
            }
        }
        pages_[tile] = std::move(page);
        const auto& created = pages_.at(tile);
        metrics_.gpu_upload_bytes += created.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            created.mesh.indices.size() * sizeof(std::uint32_t) + created.visual_values.size();
        ++metrics_.pages_created;
        ++rebuilt;
    }
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!tiles.contains(iterator->first) || iterator->second.tile_size != tile_size) {
            iterator = pages_.erase(iterator);
            ++metrics_.pages_destroyed;
        } else ++iterator;
    }
    publish_pages();
    metrics_.pages = pages_.size();
    for (const auto* page : page_views_) {
        metrics_.vertices += page->mesh.vertices.size(); metrics_.indices += page->mesh.indices.size();
        metrics_.cpu_bytes += page->mesh.vertices.capacity() * sizeof(TerrainRenderVertex) +
            page->mesh.indices.capacity() * sizeof(std::uint32_t) + page->visual_values.capacity() + virtual_range_cpu_bytes(*page);
        metrics_.gpu_bytes += page->mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            page->mesh.indices.size() * sizeof(std::uint32_t) + page->visual_values.size();
    }
    metrics_.mesh_generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

std::size_t TerrainRenderPageCache::pending_layout_pages() const noexcept {
    if (!layout_staging_active_ || layout_staging_next_target_ >= layout_staging_targets_.size()) return 0U;
    return layout_staging_targets_.size() - layout_staging_next_target_;
}

std::vector<TerrainRenderPageCache::AsyncTicket> TerrainRenderPageCache::plan_async(
    const terrain::TerrainHeightfield& heightfield, const terrain::HydrologySnapshot* hydrology,
    std::uint32_t requested_step, std::uint32_t tile_size, std::uint64_t epoch,
    const terrain::WaterGeographySnapshot* water, std::span<const TerrainRenderCutout> cutouts,
    std::size_t maximum_tickets) {
    // Do not allow a synchronous coherent-layout replacement and an async
    // replacement to race toward the same published cache.
    abandon_synchronous_staging();
    metrics_ = {};
    if (epoch < async_epoch_) return {};
    if (epoch > async_epoch_) cancel_async_before_epoch(epoch);
    const auto resolution = heightfield.config().resolution;
    const auto render_step = requested_step == 0U ? (resolution >= 33U ? 2U : 1U) :
        std::max(1U, requested_step);
    tile_size = std::max(1U, tile_size);
    std::uint64_t identity = terrain_render_config_hash(heightfield);
    identity = mix_u64(identity, render_step);
    identity = mix_u64(identity, tile_size);
    if (identity != async_layout_identity_) {
        async_layout_identity_ = identity;
        ++async_layout_generation_;
        async_targets_.clear();
        async_layout_pages_.clear();
        // Base the transition on the actual published layout, not the last
        // async identity. This makes sync->async adoption a no-op when the
        // existing pages already use the requested layout, including after a
        // cancel followed by synchronous work.
        async_atomic_layout_ = std::any_of(pages_.begin(), pages_.end(),
            [render_step, tile_size](const auto& entry) {
                return entry.second.visual_step != render_step ||
                    entry.second.tile_size != tile_size;
            });
        async_plan_valid_ = false;
    }
    const auto hydrology_hash = hydrology == nullptr ? 0U : hydrology->state_hash();
    const auto water_hash = water == nullptr ? 0U : water->state_hash();
    std::uint64_t cutout_hash = 0x4153594E43435554ULL;
    for (const auto& cutout : cutouts) {
        for (const auto value : {cutout.center_x, cutout.center_z, cutout.tangent_x,
                cutout.tangent_z, cutout.half_length, cutout.half_width, cutout.maximum_height})
            cutout_hash = mix_u64(cutout_hash, std::bit_cast<std::uint64_t>(value));
    }
    const bool replan = !async_plan_valid_ ||
        async_last_heightfield_revision_ != heightfield.render_revision() ||
        async_last_hydrology_hash_ != hydrology_hash || async_last_water_hash_ != water_hash ||
        async_last_cutout_hash_ != cutout_hash;
    if (replan) {
        async_last_heightfield_revision_ = heightfield.render_revision();
        async_last_hydrology_hash_ = hydrology_hash;
        async_last_water_hash_ = water_hash;
        async_last_cutout_hash_ = cutout_hash;
        async_plan_valid_ = true;
        const auto desired = collect_targets(
            heightfield, hydrology, render_step, tile_size, water, cutouts);
        std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> desired_ids;
        desired_ids.reserve(desired.size());
        for (const auto& target : desired) desired_ids.insert(target.id);
        for (auto iterator = async_targets_.begin(); iterator != async_targets_.end();) {
            if (desired_ids.contains(iterator->first)) { ++iterator; continue; }
            async_layout_pages_.erase(iterator->first);
            if (!async_atomic_layout_ && pages_.erase(iterator->first) != 0U)
                ++metrics_.pages_destroyed;
            iterator = async_targets_.erase(iterator);
        }
        for (const auto& target : desired) {
            const auto found = async_targets_.find(target.id);
            const bool changed = found == async_targets_.end() ||
                found->second.target.source_version != target.source_version ||
                found->second.target.geometry_version != target.geometry_version ||
                found->second.target.visual_version != target.visual_version ||
                found->second.target.bounds.minimum_x != target.bounds.minimum_x ||
                found->second.target.bounds.minimum_y != target.bounds.minimum_y ||
                found->second.target.bounds.maximum_x != target.bounds.maximum_x ||
                found->second.target.bounds.maximum_y != target.bounds.maximum_y;
            if (!changed) continue;
            async_layout_pages_.erase(target.id);
            async_targets_[target.id] = {target, async_next_target_revision_++, false};
        }
        if (desired.empty()) {
            metrics_.pages_destroyed += pages_.size();
            pages_.clear();
            async_layout_pages_.clear();
            async_atomic_layout_ = false;
        }
        if (metrics_.pages_destroyed != 0U) publish_pages();
    }

    std::vector<AsyncTicket> tickets;
    tickets.reserve(std::min(maximum_tickets, async_targets_.size()));
    for (auto& [id, entry] : async_targets_) {
        const auto ready = [&](const TerrainRenderPage& page) {
            return page.source_version == entry.target.source_version &&
                page.geometry_version == entry.target.geometry_version &&
                page.visual_version == entry.target.visual_version &&
                page.visual_step == render_step && page.tile_size == tile_size;
        };
        const auto staged = async_layout_pages_.find(id);
        if (staged != async_layout_pages_.end() && ready(staged->second)) continue;
        if (!async_atomic_layout_) {
            const auto active = pages_.find(id);
            if (active != pages_.end() && ready(active->second)) continue;
        }
        if (entry.queued || tickets.size() >= maximum_tickets) continue;
        entry.queued = true;
        tickets.push_back({async_epoch_, async_layout_generation_, entry.revision, id,
            entry.target.bounds, entry.target.source_version, entry.target.geometry_version,
            entry.target.visual_version, render_step, tile_size});
    }
    return tickets;
}

bool TerrainRenderPageCache::accept_async(const AsyncTicket& ticket, TerrainRenderPage page) {
    if (ticket.epoch != async_epoch_ || ticket.layout_generation != async_layout_generation_) return false;
    const auto found = async_targets_.find(ticket.id);
    if (found == async_targets_.end() || found->second.revision != ticket.target_revision) return false;
    found->second.queued = false;
    const auto& target = found->second.target;
    if (page.id != ticket.id || page.source_version != target.source_version ||
        page.geometry_version != target.geometry_version || page.visual_version != target.visual_version ||
        page.visual_step != ticket.render_step || page.tile_size != ticket.tile_size ||
        page.bounds.minimum_x != target.bounds.minimum_x || page.bounds.minimum_y != target.bounds.minimum_y ||
        page.bounds.maximum_x != target.bounds.maximum_x || page.bounds.maximum_y != target.bounds.maximum_y)
        return false;
    metrics_ = {};
    if (async_atomic_layout_) {
        async_layout_pages_[page.id] = std::move(page);
        if (async_layout_pages_.size() != async_targets_.size()) return true;
        for (const auto& [id, entry] : async_targets_) {
            const auto staged = async_layout_pages_.find(id);
            if (staged == async_layout_pages_.end() ||
                staged->second.source_version != entry.target.source_version ||
                staged->second.geometry_version != entry.target.geometry_version ||
                staged->second.visual_version != entry.target.visual_version) return true;
        }
        metrics_.pages_created = async_layout_pages_.size();
        metrics_.pages_destroyed = pages_.size();
        for (const auto& [id, staged] : async_layout_pages_) {
            (void)id;
            metrics_.gpu_upload_bytes += staged.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
                staged.mesh.indices.size() * sizeof(std::uint32_t) + staged.visual_values.size();
        }
        pages_.swap(async_layout_pages_);
        async_layout_pages_.clear();
        async_atomic_layout_ = false;
    } else {
        const bool created = !pages_.contains(page.id);
        metrics_.gpu_upload_bytes = page.mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            page.mesh.indices.size() * sizeof(std::uint32_t) + page.visual_values.size();
        pages_[page.id] = std::move(page);
        if (created) ++metrics_.pages_created; else ++metrics_.pages_updated;
    }
    publish_pages();
    metrics_.pages = pages_.size();
    for (const auto* active : page_views_) {
        metrics_.vertices += active->mesh.vertices.size();
        metrics_.indices += active->mesh.indices.size();
        metrics_.cpu_bytes += active->mesh.vertices.capacity() * sizeof(TerrainRenderVertex) +
            active->mesh.indices.capacity() * sizeof(std::uint32_t) + active->visual_values.capacity() + virtual_range_cpu_bytes(*active);
        metrics_.gpu_bytes += active->mesh.vertices.size() * sizeof(TerrainRenderVertex) +
            active->mesh.indices.size() * sizeof(std::uint32_t) + active->visual_values.size();
    }
    return true;
}

void TerrainRenderPageCache::release_async_ticket(const AsyncTicket& ticket) noexcept {
    if (ticket.epoch != async_epoch_ || ticket.layout_generation != async_layout_generation_) return;
    const auto found = async_targets_.find(ticket.id);
    if (found != async_targets_.end() && found->second.revision == ticket.target_revision)
        found->second.queued = false;
}

void TerrainRenderPageCache::cancel_async_before_epoch(std::uint64_t epoch) noexcept {
    if (epoch <= async_epoch_) return;
    async_epoch_ = epoch;
    ++async_layout_generation_;
    async_targets_.clear();
    async_layout_pages_.clear();
    async_atomic_layout_ = false;
    async_plan_valid_ = false;
}

void TerrainRenderPageCache::abandon_synchronous_staging() noexcept {
    layout_staging_pages_.clear();
    layout_staging_targets_.clear();
    layout_staging_next_target_ = 0U;
    layout_staging_active_ = false;
}

void TerrainRenderPageCache::abandon_async_staging() noexcept {
    if (async_targets_.empty() && async_layout_pages_.empty() && !async_plan_valid_) return;
    ++async_layout_generation_;
    async_targets_.clear();
    async_layout_pages_.clear();
    async_atomic_layout_ = false;
    async_plan_valid_ = false;
    async_layout_identity_ = 0U;
}

TerrainRenderAsyncWorker::TerrainRenderAsyncWorker(std::size_t maximum_queued)
    : maximum_queued_(std::max<std::size_t>(1U, maximum_queued)),
      thread_([this](std::stop_token stop) { run(stop); }) {}

TerrainRenderAsyncWorker::~TerrainRenderAsyncWorker() {
    thread_.request_stop();
    condition_.notify_all();
}

bool TerrainRenderAsyncWorker::submit(TerrainRenderAsyncRequest request) {
    if (!request.terrain || request.tile_size == 0U || request.tile_size > 4U ||
        request.render_step == 0U) return false;
    std::scoped_lock lock(mutex_);
    if (request.epoch < minimum_epoch_) return false;
    const auto same_target = [&](const TerrainRenderAsyncRequest& queued) {
        return queued.tile == request.tile && queued.tile_size == request.tile_size &&
            queued.render_step == request.render_step;
    };
    if (active_ && active_tile_ == request.tile && active_tile_size_ == request.tile_size &&
        active_render_step_ == request.render_step) return false;
    if (const auto existing = std::find_if(queued_.begin(), queued_.end(), same_target);
        existing != queued_.end()) {
        // The caller owns request-id -> cache-ticket completion. Replacing a
        // queued request would silently strand the old id forever. Target
        // deduplication belongs in TerrainRenderPageCache::plan_async; reject
        // duplicates so the caller can release the new ticket explicitly.
        return false;
    }
    if (queued_.size() >= maximum_queued_) return false;
    queued_.push_back(std::move(request));
    condition_.notify_one();
    return true;
}

std::optional<TerrainRenderAsyncResult> TerrainRenderAsyncWorker::poll() {
    std::scoped_lock lock(mutex_);
    if (completed_.empty()) return std::nullopt;
    auto result = std::move(completed_.front());
    completed_.pop_front();
    condition_.notify_all();
    return result;
}

std::optional<TerrainRenderAsyncResult> TerrainRenderAsyncWorker::wait_for_result(
    std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    condition_.wait_for(lock, timeout, [&] { return !completed_.empty(); });
    if (completed_.empty()) return std::nullopt;
    auto result = std::move(completed_.front());
    completed_.pop_front();
    condition_.notify_all();
    return result;
}

void TerrainRenderAsyncWorker::cancel_before_epoch(std::uint64_t epoch) {
    std::scoped_lock lock(mutex_);
    minimum_epoch_ = std::max(minimum_epoch_, epoch);
    std::erase_if(queued_, [epoch](const auto& request) { return request.epoch < epoch; });
    std::erase_if(completed_, [epoch](const auto& result) { return result.epoch < epoch; });
    condition_.notify_all();
}

std::size_t TerrainRenderAsyncWorker::queued() const {
    std::scoped_lock lock(mutex_);
    return queued_.size();
}

void TerrainRenderAsyncWorker::run(std::stop_token stop) {
    while (!stop.stop_requested()) {
        TerrainRenderAsyncRequest request;
        {
            std::unique_lock lock(mutex_);
            condition_.wait(lock, stop, [&] { return !queued_.empty(); });
            if (stop.stop_requested()) return;
            request = std::move(queued_.front());
            queued_.pop_front();
            active_tile_ = request.tile;
            active_render_step_ = request.render_step;
            active_tile_size_ = request.tile_size;
            active_ = true;
        }
        TerrainRenderAsyncResult result{request.request_id, request.epoch, request.tile};
        try {
            TerrainRenderPageCache cache;
            (void)cache.synchronize(*request.terrain, request.hydrology.get(), request.render_step,
                request.tile_size, 0U, request.water.get(), request.cutouts);
            for (const auto* page : cache.pages()) {
                if (page != nullptr && page->id == request.tile) {
                    result.page = *page;
                    if (request.prepare_virtual_ranges) {
                        auto& selected = *result.page;
                        try {
                            selected.virtual_ranges = std::make_shared<const virtual_material_cache::TerrainRanges>(
                                virtual_material_cache::build_ranges(selected.mesh.vertices, selected.mesh.indices,
                                    selected.visual_values, static_cast<std::uint32_t>(selected.mesh.indices.size())));
                            selected.virtual_ranges_owner = selected.id;
                            selected.virtual_ranges_source_version = selected.source_version;
                            selected.virtual_ranges_geometry_version = selected.geometry_version;
                            selected.virtual_ranges_visual_version = selected.visual_version;
                        } catch (const std::exception&) {
                            // The mesh remains usable; the renderer retries the
                            // original synchronous path when no proof is ready.
                            selected.virtual_ranges.reset();
                        }
                    }
                    break;
                }
            }
            if (!result.page) result.error = "terrain render worker produced no requested tile";
        } catch (const std::exception& error) {
            result.error = error.what();
        } catch (...) {
            result.error = "terrain render worker failed with an unknown exception";
        }
        {
            std::unique_lock lock(mutex_);
            condition_.wait(lock, stop, [&] {
                return request.epoch < minimum_epoch_ || completed_.size() < maximum_queued_;
            });
            if (stop.stop_requested()) return;
            if (request.epoch >= minimum_epoch_) completed_.push_back(std::move(result));
            active_ = false;
        }
        condition_.notify_all();
    }
}

namespace {
RoadRenderMesh make_water_page_mesh(const terrain::TerrainHeightfield& heightfield,
    terrain::TerrainPageCoord coord, const terrain::HydrologySnapshot& hydrology,
    const terrain::WaterGeographySnapshot* water) {
    RoadRenderMesh mesh;
    const auto* page = heightfield.find_page(coord);
    if (page == nullptr || page->resolution < 2U) return mesh;
    const auto spacing = heightfield.config().sample_spacing;
    const auto stride = static_cast<std::int64_t>(page->resolution - 1U);
    const auto min_x = static_cast<std::int64_t>(coord.x) * stride;
    const auto min_z = static_cast<std::int64_t>(coord.z) * stride;
    const auto max_x = min_x + stride;
    const auto max_z = min_z + stride;
    const auto& config = heightfield.config();
    const auto hydrology_config = hydrology.cells().empty() ? terrain::HydrologyConfig{} : hydrology.config();
    const auto stream = terrain::water_accumulation_threshold(config.fixture, hydrology_config);
    struct WaterSample {
        std::int64_t x = 0;
        std::int64_t z = 0;
        float level = 0.0F;
        std::uint8_t traffic = water_traffic_lake;
    };
    const auto water_sample_at = [&](std::int64_t x, std::int64_t z) -> WaterSample {
        if (water != nullptr && water->covers(x, z)) {
            if (const auto* cell = water->find(x, z)) {
                if (!water_body_renderable(config.fixture, cell->type)) {
                    return {x, z, std::numeric_limits<float>::quiet_NaN(), water_traffic_lake};
                }
                return {x, z, cell->surface_level, water_traffic_for_type(cell->type, config.fixture)};
            }
            return {x, z, std::numeric_limits<float>::quiet_NaN(), water_traffic_lake};
        }
        float height = sample_world_height(heightfield, x, z);
        std::uint64_t accumulation = 0;
        if (const auto* cell = hydrology.find(x, z); cell != nullptr && cell->valid) {
            accumulation = cell->accumulation;
            height = cell->height;
        }
        const auto classified = terrain::classify_water_sample(heightfield,
            static_cast<double>(x) * config.sample_spacing,
            static_cast<double>(z) * config.sample_spacing,
            height, accumulation, stream, x);
        if (!classified.water || !water_body_renderable(config.fixture, classified.type)) {
            return {x, z, std::numeric_limits<float>::quiet_NaN(), water_traffic_lake};
        }
        return {x, z, classified.surface_level, water_traffic_for_type(classified.type, config.fixture)};
    };
    struct ShoreSample {
        float x = 0.0F, y = 0.0F, z = 0.0F;
        float field = 1.0F;
        bool wet = false;
        std::uint8_t traffic = water_traffic_lake;
    };
    std::unordered_map<TerrainGridSample, ShoreSample, TerrainGridSampleHash> shore_samples;
    shore_samples.reserve(static_cast<std::size_t>(page->resolution) * page->resolution);
    const auto shore_sample_at = [&](std::int64_t x, std::int64_t z) {
        const TerrainGridSample key{x, z};
        if (const auto found = shore_samples.find(key); found != shore_samples.end())
            return found->second;
        const double world_x = static_cast<double>(x) * spacing;
        const double world_z = static_cast<double>(z) * spacing;
        const auto classified = water_sample_at(x, z);
        ShoreSample result{static_cast<float>(world_x), classified.level,
            static_cast<float>(world_z), 1.0F, std::isfinite(classified.level), classified.traffic};
        const auto authored = heightfield.sample_authored_surface(world_x, world_z);
        if (authored.available && std::isfinite(authored.water_surface)) {
            const float height = heightfield.sample_render_height(world_x, world_z);
            // Zero is the actual edited-terrain/water-surface intersection.
            result.field = height - static_cast<float>(authored.water_surface + 0.02);
            // A low point is not necessarily connected to a river or the sea.
            // In particular, earthworks for an underground railway can cut an
            // inland trench below the local water datum. Honour the same water
            // classification as hydrology instead of turning every such cut
            // into a new lake just because the generator supplies a datum.
            result.wet = result.field <= 0.0F && std::isfinite(classified.level);
            // The scalar sign must agree with the final classification. In
            // particular, terrain edits can raise an authored river sample
            // above the water surface and must cut a real dry opening.
            if (result.wet) result.field = std::min(result.field, -0.001F);
            else result.field = std::max(result.field, 0.001F);
            result.y = static_cast<float>(authored.water_surface + 0.02);
            result.traffic = authored.water_kind == terrain::TerrainWaterKind::Ocean ?
                water_traffic_ocean : authored.water_kind == terrain::TerrainWaterKind::Lake ?
                    water_traffic_lake : water_traffic_river;
        } else {
            if (!result.wet) result.y = static_cast<float>(config.water_level + 0.02);
            const float height = heightfield.sample_render_height(world_x, world_z);
            const float difference = height - result.y;
            result.field = result.wet ? std::min(difference, -0.001F) :
                std::max(difference, 0.001F);
        }
        shore_samples.emplace(key, result);
        return result;
    };
    const auto crossing = [&](const ShoreSample& a, const ShoreSample& b) {
        const auto& wet_sample = a.wet ? a : b;
        const auto wet_authored = heightfield.sample_authored_surface(wet_sample.x, wet_sample.z);
        if (config.fixture == terrain::TerrainFixture::Natural && wet_authored.available) {
            // A watershed has different local datums; a dry node's sea datum
            // cannot be linearly mixed with a mountain river. Find the actual
            // semantic/edited intersection and retain the wet-side datum.
            ShoreSample wet = a.wet ? a : b, dry = a.wet ? b : a;
            for (int iteration=0; iteration<16; ++iteration) {
                const float x=(wet.x+dry.x)*.5F, z=(wet.z+dry.z)*.5F;
                const auto authored=heightfield.sample_authored_surface(x,z);
                const float level=static_cast<float>(authored.water_surface+.02);
                if (authored.available && authored.water &&
                    heightfield.sample_render_height(x,z)<=level) {
                    wet.x=x; wet.z=z; wet.y=level;
                    wet.traffic=water_traffic_for_type(authored.water_kind==terrain::TerrainWaterKind::Ocean ?
                        terrain::WaterBodyType::Ocean : authored.water_kind==terrain::TerrainWaterKind::Lake ?
                        terrain::WaterBodyType::Lake : terrain::WaterBodyType::River);
                } else { dry.x=x; dry.z=z; }
            }
            return wet;
        }
        // Dry samples have no classified local datum. Evaluate both ends at
        // the wet endpoint's level (an elevated lake/river need not be sea level).
        const auto local_field = [&](const ShoreSample& sample) {
            if (wet_authored.available) return sample.field;
            const float difference = heightfield.sample_render_height(sample.x, sample.z) - wet_sample.y;
            return sample.wet ? std::min(difference, -0.001F) : std::max(difference, 0.001F);
        };
        const float a_field = local_field(a), b_field = local_field(b);
        const float denominator = a_field - b_field;
        const float t = std::abs(denominator) > 1.0e-6F ?
            std::clamp(a_field / denominator, 0.0F, 1.0F) : 0.5F;
        ShoreSample result{};
        result.x = std::lerp(a.x, b.x, t);
        result.y = a.wet ? a.y : b.y;
        result.z = std::lerp(a.z, b.z, t);
        result.field = 0.0F;
        result.wet = true;
        result.traffic = a.wet ? a.traffic : b.traffic;
        return result;
    };
    const auto emit_clipped_triangle = [&](const std::array<ShoreSample, 3U>& triangle) {
        std::array<ShoreSample, 6U> polygon{};
        std::size_t count = 0U;
        for (std::size_t edge = 0U; edge < 3U; ++edge) {
            const auto& a = triangle[edge];
            const auto& b = triangle[(edge + 1U) % 3U];
            if (a.wet) polygon[count++] = a;
            if (a.wet != b.wet) polygon[count++] = crossing(a, b);
        }
        if (count < 3U) return;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto traffic = polygon[0].traffic;
        for (std::size_t index = 0U; index < count; ++index) {
            const auto& vertex = polygon[index];
            mesh.vertices.push_back({{vertex.x, vertex.y, vertex.z},
                {0.07F, 0.22F, 0.40F, 0.94F}});
            // Water owns otherwise unused road coordinates: X is physical
            // optical depth. The common shader uses it at every viewing scale.
            mesh.vertices.back().road_coordinates[0] = std::max(0.0F,
                vertex.y - heightfield.sample_render_height(vertex.x, vertex.z));
            mesh.structural_values.push_back(traffic);
        }
        for (std::uint32_t index = 1U; index + 1U < count; ++index)
            mesh.indices.insert(mesh.indices.end(), {base, base + index, base + index + 1U});
    };
    // March two consistently-oriented triangles per source cell. Intersections
    // are derived from the authoritative height-minus-water field, so the bank
    // follows a continuous contour instead of the square wet-cell boundary.
    for (std::int64_t z = min_z; z < max_z; ++z) {
        for (std::int64_t x = min_x; x < max_x; ++x) {
            const auto nw = shore_sample_at(x, z);
            const auto ne = shore_sample_at(x + 1, z);
            const auto sw = shore_sample_at(x, z + 1);
            const auto se = shore_sample_at(x + 1, z + 1);
            // Terrain uses the NE--SW diagonal. Using NW--SE for the water
            // changes the interpolated surface in a saddle cell: a water
            // triangle then crosses terrain that is actually above sea level.
            // Keep water's existing winding while sharing the ground diagonal.
            emit_clipped_triangle({nw, ne, sw});
            emit_clipped_triangle({ne, se, sw});
        }
    }
    return mesh;
}
} // namespace

void WaterRenderPageCache::accept_streamed(WaterRenderPage page, bool publish) {
    pages_.insert_or_assign(page.id,std::move(page));
    if (publish) publish_pages();
    metrics_.pages=pages_.size();
}

void WaterRenderPageCache::publish_streamed() {
    publish_pages();
    metrics_.pages=pages_.size();
}

std::vector<WaterRenderPage> WaterRenderPageCache::release_pages() {
    std::vector<WaterRenderPage> result;
    result.reserve(pages_.size());
    for (auto& [id,page]:pages_) result.push_back(std::move(page));
    pages_.clear();
    page_views_.clear();
    return result;
}

const WaterRenderMetrics& WaterRenderPageCache::upsert_streamed(
    const terrain::TerrainHeightfield& heightfield, terrain::TerrainPageCoord coord,
    std::span<const terrain::TerrainPageCoord> halo) {
    // V5 defines water/dry land at every finite world coordinate. Its water
    // classifier ignores accumulation, but still checks the current edited
    // height against the authored surface. Do not extend this shortcut to V4:
    // outside a blueprint's bounds it falls back to drainage classification.
    if (terrain::terrain_generator_is_hachiyo(heightfield.config().generator_version) ||
        terrain::terrain_fixture_is_japan(heightfield.config().fixture) ||
        heightfield.config().fixture == terrain::TerrainFixture::Natural)
        return upsert(heightfield, coord, {});
    if (terrain::terrain_generator_is_blueprint(heightfield.config().generator_version) && !halo.empty()) {
        // Inside the rectangular authored envelope, classification uses only
        // authored water + edited terrain height, never drainage accumulation.
        // Check the entire halo (including shoreline probes); edge/outside
        // pages must keep the procedural hydrology fallback.
        const double extent = heightfield.page_extent();
        bool authored = true;
        for (const auto page : halo) for (int z=0;z<2;++z) for (int x=0;x<2;++x)
            authored &= heightfield.sample_authored_surface((page.x+x)*extent,
                (page.z+z)*extent).available;
        if (authored) return upsert(heightfield, coord, {});
    }
    return upsert(heightfield, coord, terrain::HydrologySnapshot::build(heightfield, halo));
}

const WaterRenderMetrics& WaterRenderPageCache::upsert(const terrain::TerrainHeightfield& heightfield,
    terrain::TerrainPageCoord coord, const terrain::HydrologySnapshot& hydrology,
    const terrain::WaterGeographySnapshot* water) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    const auto* source = heightfield.find_page(coord);
    if (source == nullptr) return retain(heightfield);
    const auto extent = heightfield.page_extent();
    const auto content = water_page_content(heightfield, coord, hydrology, water);
    const auto existing = pages_.find(coord);
    if (existing != pages_.end() && existing->second.source_version == content) {
        publish_pages();
        metrics_.pages = pages_.size();
        metrics_.vertices = existing->second.mesh.vertices.size();
        metrics_.indices = existing->second.mesh.indices.size();
        metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }
    const bool created = existing == pages_.end();
    auto& page = pages_[coord];
    page.id = coord;
    page.source_resolution = source->resolution;
    page.source_version = content;
    page.bounds = {static_cast<double>(coord.x) * extent, static_cast<double>(coord.z) * extent,
        static_cast<double>(coord.x + 1) * extent, static_cast<double>(coord.z + 1) * extent};
    page.mesh = make_water_page_mesh(heightfield, coord, hydrology, water);
    page.traffic_values = page.mesh.structural_values;
    if (page.traffic_values.size() != page.mesh.vertices.size()) {
        page.traffic_values.assign(page.mesh.vertices.size(), water_traffic_lake);
    }
    if (created) ++metrics_.pages_created;
    else ++metrics_.pages_updated;
    publish_pages();
    metrics_.pages = pages_.size();
    metrics_.vertices = page.mesh.vertices.size();
    metrics_.indices = page.mesh.indices.size();
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

const WaterRenderMetrics& WaterRenderPageCache::retain(const terrain::TerrainHeightfield& heightfield) {
    metrics_ = {};
    std::unordered_set<terrain::TerrainPageCoord, terrain::TerrainPageCoordHash> active;
    active.reserve(heightfield.resident_pages().size());
    for (const auto* page : heightfield.resident_pages()) active.insert(page->coord);
    for (auto iterator = pages_.begin(); iterator != pages_.end();) {
        if (!active.contains(iterator->first)) {
            iterator = pages_.erase(iterator);
            ++metrics_.pages_destroyed;
        } else ++iterator;
    }
    publish_pages();
    metrics_.pages = pages_.size();
    for (const auto* page : page_views_) {
        metrics_.vertices += page->mesh.vertices.size();
        metrics_.indices += page->mesh.indices.size();
    }
    return metrics_;
}

const WaterRenderMetrics& WaterRenderPageCache::rebuild_resident(const terrain::TerrainHeightfield& heightfield,
    const terrain::HydrologySnapshot& hydrology, const terrain::WaterGeographySnapshot* water) {
    const auto start = std::chrono::steady_clock::now();
    std::size_t created = 0;
    std::size_t updated = 0;
    const auto resident = heightfield.resident_pages();
    std::vector<terrain::TerrainPageCoord> coords;
    coords.reserve(resident.size());
    for (const auto* source : resident) coords.push_back(source->coord);
    for (const auto coord : coords) {
        const auto metrics = upsert(heightfield, coord, hydrology, water);
        created += metrics.pages_created;
        updated += metrics.pages_updated;
    }
    retain(heightfield);
    metrics_.pages_created = created;
    metrics_.pages_updated = updated;
    metrics_.generation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

void WaterRenderPageCache::publish_pages() {
    page_views_.clear();
    page_views_.reserve(pages_.size());
    std::vector<terrain::TerrainPageCoord> ids;
    ids.reserve(pages_.size());
    for (const auto& [id, page] : pages_) { (void)page; ids.push_back(id); }
    std::sort(ids.begin(), ids.end(), [](auto left, auto right) {
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    for (const auto id : ids) page_views_.push_back(&pages_.at(id));
}

void TerrainRenderPageCache::publish_pages() {
    page_views_.clear(); page_views_.reserve(pages_.size());
    std::vector<terrain::TerrainPageCoord> ids; ids.reserve(pages_.size());
    for (const auto& [id, page] : pages_) { (void)page; ids.push_back(id); }
    std::sort(ids.begin(), ids.end(), [](auto a, auto b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    for (const auto id : ids) page_views_.push_back(&pages_.at(id));
}

CameraTerrainConstraintResult constrain_camera_to_terrain(
    RoadCamera& camera,
    const terrain::TerrainHeightfield& heightfield,
    double delta_seconds,
    double smoothing_rate,
    double minimum_eye_clearance,
    double maximum_world_height,
    const CameraTerrainConstraintOptions* options) noexcept {
    CameraTerrainConstraintResult result{};
    const double safe_maximum_world_height = std::isfinite(maximum_world_height) && maximum_world_height >= 2.0 ?
        maximum_world_height : 250000.0;
    sanitize_camera(camera, 2.0, safe_maximum_world_height);
    const auto target = heightfield.sample_height(camera.center_x, camera.center_y);
    if (target.status != terrain::TerrainSampleStatus::InvalidCoordinate) {
        const double render_target_height = static_cast<double>(
            heightfield.sample_render_height(camera.center_x, camera.center_y));
        if (std::isfinite(render_target_height)) {
            result.target_sampled = true;
            const double safe_delta = std::clamp(std::isfinite(delta_seconds) ? delta_seconds : 0.0, 0.0, 1.0);
            const double safe_rate = std::clamp(std::isfinite(smoothing_rate) ? smoothing_rate : 10.0, 0.1, 1000.0);
            const double response = safe_delta <= 0.0 ? 1.0 : 1.0 - std::exp(-safe_rate * safe_delta);
            camera.target_height += (render_target_height - camera.target_height) * response;
            // Finish the ease once the remainder is sub-pixel. Otherwise the
            // exponential tail changed the pose for seconds after a pan and
            // kept re-jittering TAA, which made foliage shimmer.
            if (std::abs(render_target_height - camera.target_height) <
                    std::max(1.0e-3, camera.world_height * 1.0e-4))
                camera.target_height = render_target_height;
        }
    }
    result.target_height = camera.target_height;

    const double clearance = std::clamp(std::isfinite(minimum_eye_clearance) ? minimum_eye_clearance : 2.0,
        0.25, 1000.0);
    const auto sample_collision_surface = [&](double x, double z, double& surface_height) noexcept {
        const auto ground = heightfield.sample_height(x, z);
        surface_height = ground.status == terrain::TerrainSampleStatus::Resident ? ground.height :
            static_cast<double>(heightfield.sample_render_height(x, z));
        const auto authored = heightfield.sample_authored_surface(x, z);
        if (authored.available && authored.water && std::isfinite(authored.water_surface)) {
            surface_height = std::max(surface_height, authored.water_surface + 0.02);
        }
        if (options != nullptr && options->displayed_surface != nullptr) {
            const double displayed = options->displayed_surface(
                options->displayed_surface_context, x, z);
            if (std::isfinite(displayed)) surface_height = std::max(surface_height, displayed);
        }
        return std::isfinite(surface_height);
    };
    struct FootprintClearance {
        bool sampled = false;
        double deficit = 0.0;
        double eye_surface = 0.0;
        double eye_clearance = 0.0;
        std::uint32_t samples = 0U;
    };
    const auto sample_footprint = [&](const RoadCamera& sampled_camera) noexcept {
        FootprintClearance footprint{};
        const auto eye = sampled_camera.eye_position();
        const double yaw = sampled_camera.yaw;
        const double pitch = sampled_camera.pitch;
        const double sin_yaw = std::sin(yaw), cos_yaw = std::cos(yaw);
        const double sin_pitch = std::sin(pitch), cos_pitch = std::cos(pitch);
        const std::array<double, 3> forward{sin_yaw * sin_pitch, -cos_pitch,
            cos_yaw * sin_pitch};
        const std::array<double, 3> right{cos_yaw, 0.0, -sin_yaw};
        const std::array<double, 3> up{sin_yaw * cos_pitch, sin_pitch,
            cos_yaw * cos_pitch};
        const double distance = sampled_camera.projection == CameraProjection::Perspective ?
            sampled_camera.world_height /
                (2.0 * std::tan(sampled_camera.vertical_fov * 0.5)) :
            sampled_camera.distance;
        const double near_distance = std::max(0.1, distance * 0.001);
        const double half_height = sampled_camera.projection == CameraProjection::Perspective ?
            near_distance * std::tan(sampled_camera.vertical_fov * 0.5) :
            sampled_camera.world_height * 0.5;
        const double aspect = std::clamp(options != nullptr && std::isfinite(options->aspect) ?
            options->aspect : 16.0 / 9.0, 0.25, 8.0);
        const double half_width = half_height * aspect;
        const auto sample_point = [&](double x, double y, double z, bool is_eye) noexcept {
            double surface = 0.0;
            if (!sample_collision_surface(x, z, surface)) return;
            footprint.sampled = true;
            ++footprint.samples;
            footprint.deficit = std::max(footprint.deficit, clearance - (y - surface));
            if (is_eye) {
                footprint.eye_surface = surface;
                footprint.eye_clearance = y - surface;
            }
        };
        sample_point(eye[0], eye[1], eye[2], true);
        const auto plane_point = [&](double horizontal, double vertical) noexcept {
            sample_point(eye[0] + forward[0] * near_distance + right[0] * horizontal + up[0] * vertical,
                eye[1] + forward[1] * near_distance + right[1] * horizontal + up[1] * vertical,
                eye[2] + forward[2] * near_distance + right[2] * horizontal + up[2] * vertical, false);
        };
        // Center, four corners, and four edge midpoints bound the near-plane
        // footprint while keeping collision work deterministic and small.
        plane_point(0.0, 0.0);
        for (const double horizontal : {-half_width, half_width}) {
            plane_point(horizontal, -half_height);
            plane_point(horizontal, 0.0);
            plane_point(horizontal, half_height);
        }
        plane_point(0.0, -half_height);
        plane_point(0.0, half_height);
        return footprint;
    };
    constexpr std::uint32_t maximum_collision_iterations = 8U;
    std::optional<FootprintClearance> settled_footprint;
    for (std::uint32_t iteration = 0U; iteration < maximum_collision_iterations; ++iteration) {
        const auto footprint = sample_footprint(camera);
        if (!footprint.sampled) break;
        const double deficit = footprint.deficit;
        if (deficit <= 1.0e-6) {
            // The final camera is unchanged. Reuse these ten collision samples
            // instead of querying the Blueprint a second time below.
            settled_footprint = footprint;
            break;
        }

        // At the horizon, increasing orbit distance cannot raise the eye.
        // Lift vertically instead of expanding the zoom every frame.
        if (camera.allow_horizon && std::cos(camera.pitch) < 0.05) {
            camera.target_height += deficit;
            break;
        }

        const double cosine = std::max(0.05, std::cos(camera.pitch));
        const double required_distance = camera.distance + deficit / cosine;
        if (camera.projection == CameraProjection::Perspective) {
            camera.world_height = 2.0 * required_distance * std::tan(camera.vertical_fov * 0.5);
        } else {
            camera.distance = required_distance;
        }
        sanitize_camera(camera, 2.0, safe_maximum_world_height);
        result.distance_adjusted = true;

        // At the configured zoom ceiling, distance cannot provide any more
        // clearance. Lift the target by the remaining amount so the final
        // camera position is still outside the surface rather than oscillating
        // against the clamp on subsequent frames.
        if (camera.projection == CameraProjection::Perspective &&
            camera.world_height >= safe_maximum_world_height - 1.0e-9 &&
            camera.distance + 1.0e-6 < required_distance) {
            camera.target_height += deficit;
        }
    }

    // Distance adjustment moves the eye in XZ, so the ground used by the last
    // adjustment is not necessarily the ground under the resulting eye. Always
    // sample that final position. If the bounded iteration ended on a still
    // higher ridge, a vertical target lift provides a deterministic final
    // clearance without changing the now-sampled XZ position.
    result.eye_sampled = false;
    auto final_footprint = settled_footprint ? *settled_footprint : sample_footprint(camera);
    if (final_footprint.sampled) {
        result.eye_sampled = true;
        result.eye_ground_height = final_footprint.eye_surface;
        result.eye_clearance = final_footprint.eye_clearance;
        result.footprint_samples = final_footprint.samples;
        const double final_deficit = final_footprint.deficit;
        if (final_deficit > 1.0e-6) {
            camera.target_height += final_deficit;
            final_footprint = sample_footprint(camera);
            if (final_footprint.sampled) {
                result.eye_ground_height = final_footprint.eye_surface;
                result.eye_clearance = final_footprint.eye_clearance;
                result.footprint_samples = final_footprint.samples;
            } else {
                result.eye_sampled = false;
            }
        }
    }
    result.target_height = camera.target_height;
    return result;
}

TerrainPickResult pick_projected_terrain(const terrain::TerrainHeightfield& heightfield, double projected_x,
    double projected_z, double camera_world_height, std::uint32_t max_iterations) noexcept {
    TerrainPickResult result{terrain::TerrainSampleStatus::InvalidCoordinate, projected_x, projected_z, 0.0, 0U};
    if (!std::isfinite(projected_x) || !std::isfinite(projected_z) || !std::isfinite(camera_world_height) ||
        camera_world_height <= 0.0 || max_iterations == 0U) return result;
    double world_z = projected_z;
    double last_resident_z = projected_z;
    double last_resident_height = 0.0;
    bool had_resident = false;
    const double step_limit = std::max(1.0, heightfield.page_extent() * 0.5);
    for (std::uint32_t iteration = 0; iteration < max_iterations; ++iteration) {
        const auto sample = heightfield.sample_height(projected_x, world_z);
        result.iterations = iteration + 1U;
        if (!sample) {
            if (!had_resident) {
                result.status = sample.status;
                return result;
            }
            break;
        }
        had_resident = true;
        last_resident_z = world_z;
        last_resident_height = sample.height;
        result.status = sample.status;
        result.height = sample.height;
        const double delta = std::clamp(sample.height * 0.03 * camera_world_height * 0.5, -step_limit, step_limit);
        const double next = projected_z - delta;
        if (std::abs(next - world_z) < 1.0e-6) { world_z = next; break; }
        world_z = next;
    }
    result.world_z = had_resident ? last_resident_z : world_z;
    const auto final_sample = heightfield.sample_height(projected_x, result.world_z);
    if (final_sample) {
        result.status = final_sample.status;
        result.height = final_sample.height;
    } else if (had_resident) {
        result.status = terrain::TerrainSampleStatus::Resident;
        result.world_z = last_resident_z;
        result.height = last_resident_height;
    } else {
        result.status = final_sample.status;
    }
    return result;
}

TerrainPickResult pick_terrain_ray(const terrain::TerrainHeightfield& heightfield,
    const double origin[3], const double direction[3], std::uint32_t max_iterations) noexcept {
    TerrainPickResult result{};
    result.status = terrain::TerrainSampleStatus::InvalidCoordinate;
    if (origin == nullptr || direction == nullptr || max_iterations == 0U) return result;
    result.world_x = origin[0]; result.world_z = origin[2];
    if (!std::isfinite(origin[0]) ||
        !std::isfinite(origin[1]) || !std::isfinite(origin[2]) || !std::isfinite(direction[0]) ||
        !std::isfinite(direction[1]) || !std::isfinite(direction[2]) || std::abs(direction[1]) <= 1.0e-9) return result;
    double distance = std::max(0.0, -origin[1] / direction[1]);
    for (std::uint32_t iteration = 0; iteration < max_iterations; ++iteration) {
        const double x = origin[0] + direction[0] * distance;
        const double z = origin[2] + direction[2] * distance;
        const auto sample = heightfield.sample_height(x, z);
        result.status = sample.status; result.iterations = iteration + 1U;
        if (!sample) return result;
        const double next = (sample.height - origin[1]) / direction[1];
        if (!std::isfinite(next) || next < 0.0) return result;
        result.world_x = origin[0] + direction[0] * next;
        result.world_z = origin[2] + direction[2] * next;
        result.height = sample.height;
        if (std::abs(next - distance) < 1.0e-6) { distance = next; break; }
        distance = next;
    }
    const auto final_sample = heightfield.sample_height(result.world_x, result.world_z);
    result.status = final_sample.status;
    if (final_sample) result.height = final_sample.height;
    return result;
}

} // namespace metroplex::graphics
