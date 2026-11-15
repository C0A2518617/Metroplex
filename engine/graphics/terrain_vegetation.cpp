#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/forest_lod.h"
#include "engine/terrain/japanese_coast.h"
#include "shaders/woodland_ecology.h"

#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t value) noexcept {
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double unit(std::uint64_t value) noexcept {
    return static_cast<double>((mix(value) >> 11U) & 0x1FFFFFULL) / 2097151.0;
}

double smooth_unit(double value) noexcept {
    const double t = std::clamp(value, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double vegetation_noise(std::uint64_t seed, double x, double z, double scale) noexcept {
    const double gx = x / scale, gz = z / scale;
    const auto ix = static_cast<std::int64_t>(std::floor(gx));
    const auto iz = static_cast<std::int64_t>(std::floor(gz));
    const double tx = smooth_unit(gx - static_cast<double>(ix));
    const double tz = smooth_unit(gz - static_cast<double>(iz));
    const auto value = [&](std::int64_t cx, std::int64_t cz) {
        return unit(seed ^ mix(static_cast<std::uint64_t>(cx)) ^
            mix(static_cast<std::uint64_t>(cz)) * 0xD1B54A32D192ED03ULL);
    };
    const double a = std::lerp(value(ix, iz), value(ix + 1, iz), tx);
    const double b = std::lerp(value(ix, iz + 1), value(ix + 1, iz + 1), tx);
    return std::lerp(a, b, tz);
}

double projected_lod_density(terrain::TerrainLandCover cover,
    TerrainVegetationLod lod, double moisture, double patch,
    terrain::TerrainLandform landform) noexcept {
    // LOD is geometry only. Every level represents the same canonical 8 m
    // world-cell tree, so ecology acceptance must not change with distance.
    // Keeping the parameter makes that contract explicit at the call site.
    (void)lod;
    return forest_site_density(cover, moisture, patch, landform);
}

void tree(RoadRenderMesh& mesh, double x, double y, double z,
    double scale, std::uint64_t random, terrain::TerrainLandCover cover) {
    const float shade = static_cast<float>((unit(random >> 9U) - 0.5) * 0.08);
    std::array<float, 4> lower{0.075F + shade, 0.245F + shade,
        0.075F + shade * 0.5F, 1.0F};
    std::array<float, 4> upper{0.105F + shade, 0.325F + shade,
        0.095F + shade * 0.5F, 1.0F};
    if (cover == terrain::TerrainLandCover::RiparianForest ||
        cover == terrain::TerrainLandCover::Wetland) {
        lower = {0.08F + shade, 0.29F + shade, 0.12F + shade * 0.5F, 1.0F};
        upper = {0.13F + shade, 0.38F + shade, 0.15F + shade * 0.5F, 1.0F};
    } else if (cover == terrain::TerrainLandCover::Forest) {
        lower = {0.045F + shade, 0.18F + shade, 0.055F + shade * 0.5F, 1.0F};
        upper = {0.075F + shade, 0.255F + shade, 0.07F + shade * 0.5F, 1.0F};
    } else if (cover == terrain::TerrainLandCover::SparseForest) {
        lower = {0.10F + shade, 0.235F + shade, 0.07F + shade * 0.5F, 1.0F};
        upper = {0.15F + shade, 0.31F + shade, 0.09F + shade * 0.5F, 1.0F};
    }
    append_broadleaf_tree(mesh, x, y, z, scale * 3.0, scale * 1.10,
        random, static_cast<unsigned>((random >> 31U) & 3U), lower, upper);
}

double authored_cluster_density(const terrain::TerrainAuthoredSurfaceSample& sample) noexcept {
    if (!sample.available) return 0.22;
    switch (sample.land_cover) {
    case terrain::TerrainLandCover::Water: return 0.0;
    case terrain::TerrainLandCover::Wetland: return 0.16 + sample.moisture * 0.08;
    case terrain::TerrainLandCover::OpenLand: return 0.055 + sample.moisture * 0.035;
    case terrain::TerrainLandCover::Grassland: return 0.10 + sample.moisture * 0.04;
    case terrain::TerrainLandCover::RiparianForest: return 0.42 + sample.moisture * 0.12;
    case terrain::TerrainLandCover::Forest: return 0.56;
    case terrain::TerrainLandCover::SparseForest: return 0.31;
    case terrain::TerrainLandCover::Rock: return 0.025;
    }
    return 0.22;
}

double point_segment_distance(transport::RoadWorldPosition point,
    transport::RoadWorldPosition a, transport::RoadWorldPosition b) noexcept {
    const double dx = b.x - a.x, dz = b.y - a.y;
    const double length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-9) return std::hypot(point.x - a.x, point.y - a.y);
    const double t = std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dz) /
        length_squared, 0.0, 1.0);
    return std::hypot(point.x - (a.x + dx * t), point.y - (a.y + dz * t));
}

bool close_to_road(const transport::RoadNetworkSource& roads,
    transport::RoadWorldPosition point, double clearance) {
    const transport::RoadWorldPosition minimum{point.x - clearance, point.y - clearance};
    const transport::RoadWorldPosition maximum{point.x + clearance, point.y + clearance};
    for (const auto segment_id : roads.segments_in_bounds(minimum, maximum)) {
        const auto* segment = roads.find_segment(segment_id);
        if (!segment) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (!from || !to) continue;
        const auto line = transport::segment_centerline(*segment, from->position, to->position);
        for (std::size_t index = 1; index < line.size(); ++index) {
            if (point_segment_distance(point, {line[index - 1].x, line[index - 1].y},
                    {line[index].x, line[index].y}) < clearance) return true;
        }
    }
    return false;
}

} // namespace

RoadRenderMesh build_terrain_tree_specimen(std::uint64_t seed) {
    RoadRenderMesh mesh;
    tree(mesh,0,0,0,3.5,seed,terrain::TerrainLandCover::SparseForest);
    return mesh;
}

RoadRenderMesh build_terrain_tree_prototype(unsigned variant) {
    RoadRenderMesh mesh;
    variant %= static_cast<unsigned>(forest_species.size());
    const auto& species = forest_species[variant];
    append_broadleaf_tree(mesh, 0.0, 0.0, 0.0, 10.5 * species.height,
        3.85 * species.width, 0x7A31D5E9ULL ^ variant,
        species.architecture, species.lower, species.upper);
    // Conifers narrow toward their leader, while retaining the shared wood and
    // leaf-card topology needed to derive the same tree at lower detail.
    if (species.taper > 0.0F) {
        // Leaf quads must stay planar parallelograms: varying taper at each
        // corner distorts the alpha card and its area-weighted LOD colour.
        for (std::size_t i = 0; i < mesh.vertices.size();) {
            const bool leaf = (mesh.vertices[i].asset_material & (1U << 26U)) != 0U;
            const std::size_t count = leaf ? 4U : 1U;
            float height = 0.0F, outer_radius = 0.0F;
            for (std::size_t j = 0; j < count; ++j) {
                const auto& v = mesh.vertices[i + j];
                height += v.position[1];
                outer_radius = std::max(outer_radius, std::hypot(v.position[0], v.position[2]));
            }
            const float t = std::clamp(height / (static_cast<float>(count) * 10.5F * species.height), 0.0F, 1.0F);
            float factor = 1.0F + species.taper * (0.60F - t);
            if (outer_radius * factor > 3.85F) factor = 3.85F / outer_radius;
            const float center_y = height / static_cast<float>(count);
            if (leaf) for (std::size_t j = 0; j < count; ++j) {
                const float dy = mesh.vertices[i + j].position[1] - center_y;
                if (dy > 0.0F) factor = std::min(factor, (10.5F * species.height - center_y) / dy);
                else if (dy < 0.0F) factor = std::min(factor, -center_y / dy);
            }
            for (std::size_t j = 0; j < count; ++j) {
                auto& v = mesh.vertices[i + j];
                v.position[0] *= factor;
                v.position[2] *= factor;
                if (leaf) v.position[1] = center_y + (v.position[1] - center_y) * factor;
            }
            i += count;
        }
    }
    return mesh;
}

RoadRenderMesh build_terrain_forest_lod_prototype(TerrainVegetationLod lod, unsigned variant) {
    RoadRenderMesh mesh;
    if (lod == TerrainVegetationLod::MidCluster)
        append_forest_mid_cluster(mesh, 0.0, 0.0, 0.0, 0x4D4944464F524553ULL ^ variant, variant);
    else if (lod == TerrainVegetationLod::FarCanopy)
        append_forest_far_mass(mesh, 0.0, 0.0, 0.0, 0x464152464F524553ULL ^ variant, variant);
    return mesh;
}

std::vector<TerrainVegetationTile> build_terrain_vegetation_tiles(
    const terrain::TerrainHeightfield& terrain, const transport::RoadNetworkSource& roads,
    std::uint64_t seed, const TerrainVegetationTileRequest& request,
    TerrainVegetationMetrics* output_metrics) {
    TerrainVegetationMetrics local{};
    std::vector<TerrainVegetationTile> result;
    if (!std::isfinite(request.tile_size) || !(request.tile_size > 0.0) ||
        !std::isfinite(request.bounds.minimum_x) || !std::isfinite(request.bounds.minimum_y) ||
        !std::isfinite(request.bounds.maximum_x) || !std::isfinite(request.bounds.maximum_y) ||
        !std::isfinite(request.minimum_distance) || !std::isfinite(request.maximum_distance) ||
        request.minimum_distance < 0.0 || request.maximum_distance <= request.minimum_distance ||
        request.maximum_resident_tiles == 0U || request.maximum_instances == 0U ||
        request.base_instances_per_tile == 0U ||
        request.bounds.maximum_x <= request.bounds.minimum_x ||
        request.bounds.maximum_y <= request.bounds.minimum_y) {
        if (output_metrics) *output_metrics = local;
        return result;
    }
    const bool authored_blueprint = terrain::terrain_generator_is_blueprint(terrain.config().generator_version);
    const double first_x_value = std::floor(request.bounds.minimum_x / request.tile_size);
    const double last_x_value = std::ceil(request.bounds.maximum_x / request.tile_size) - 1.0;
    const double first_z_value = std::floor(request.bounds.minimum_y / request.tile_size);
    const double last_z_value = std::ceil(request.bounds.maximum_y / request.tile_size) - 1.0;
    constexpr double tile_index_min = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    constexpr double tile_index_max = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    if (first_x_value < tile_index_min || last_x_value > tile_index_max ||
        first_z_value < tile_index_min || last_z_value > tile_index_max) {
        ++local.budget_rejected;
        if (output_metrics) *output_metrics = local;
        return result;
    }
    const auto first_x = static_cast<std::int32_t>(first_x_value);
    const auto last_x = static_cast<std::int32_t>(last_x_value);
    const auto first_z = static_cast<std::int32_t>(first_z_value);
    const auto last_z = static_cast<std::int32_t>(last_z_value);
    // Every LOD starts from the same world-cell population. Different cell
    // sizes made the overlap bands unrelated plantations and exposed three
    // regular grids during a transition.
    constexpr double cell = 8.0;
    std::vector<TerrainVegetationTileId> tile_ids;
    const std::size_t tile_limit = std::min(request.maximum_resident_tiles,
        request.maximum_instances);
    tile_ids.reserve(tile_limit);
    const double bounds_center_x = request.bounds.minimum_x * 0.5 + request.bounds.maximum_x * 0.5;
    const double bounds_center_z = request.bounds.minimum_y * 0.5 + request.bounds.maximum_y * 0.5;
    const bool finite_priority = request.has_priority_center &&
        std::isfinite(request.priority_center.x) && std::isfinite(request.priority_center.y);
    const double request_center_x = finite_priority ?
        std::clamp(request.priority_center.x, request.bounds.minimum_x, request.bounds.maximum_x) :
        bounds_center_x;
    const double request_center_z = finite_priority ?
        std::clamp(request.priority_center.y, request.bounds.minimum_y, request.bounds.maximum_y) :
        bounds_center_z;
    const auto center_x = std::clamp(static_cast<std::int32_t>(
        std::floor(request_center_x / request.tile_size)), first_x, last_x);
    const auto center_z = std::clamp(static_cast<std::int32_t>(
        std::floor(request_center_z / request.tile_size)), first_z, last_z);
    bool resident_tile_overflow = false;
    const auto add_tile = [&](std::int64_t x, std::int64_t z) {
        if (x < first_x || x > last_x || z < first_z || z > last_z) return;
        const double tile_min_x = static_cast<double>(x) * request.tile_size;
        const double tile_min_z = static_cast<double>(z) * request.tile_size;
        const double tile_max_x = tile_min_x + request.tile_size;
        const double tile_max_z = tile_min_z + request.tile_size;
        const double nearest_x = std::clamp(request_center_x, tile_min_x, tile_max_x);
        const double nearest_z = std::clamp(request_center_z, tile_min_z, tile_max_z);
        const double nearest = std::hypot(nearest_x - request_center_x,
            nearest_z - request_center_z);
        const double farthest = std::max({
            std::hypot(tile_min_x-request_center_x,tile_min_z-request_center_z),
            std::hypot(tile_max_x-request_center_x,tile_min_z-request_center_z),
            std::hypot(tile_min_x-request_center_x,tile_max_z-request_center_z),
            std::hypot(tile_max_x-request_center_x,tile_max_z-request_center_z)});
        if (nearest >= request.maximum_distance || farthest < request.minimum_distance) return;
        if (tile_ids.size() >= tile_limit) {
            ++local.resident_tiles_omitted;
            resident_tile_overflow = true;
            return;
        }
        tile_ids.push_back({static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)});
    };
    const std::uint64_t maximum_radius = static_cast<std::uint64_t>(std::max({
        static_cast<std::int64_t>(center_x) - first_x,
        static_cast<std::int64_t>(last_x) - center_x,
        static_cast<std::int64_t>(center_z) - first_z,
        static_cast<std::int64_t>(last_z) - center_z}));
    for (std::uint64_t radius = 0U; radius <= maximum_radius && !resident_tile_overflow; ++radius) {
        const auto r = static_cast<std::int64_t>(radius);
        if (r == 0) { add_tile(center_x, center_z); continue; }
        for (std::int64_t x = static_cast<std::int64_t>(center_x) - r;
             x <= static_cast<std::int64_t>(center_x) + r && !resident_tile_overflow; ++x) {
            add_tile(x, static_cast<std::int64_t>(center_z) - r);
            add_tile(x, static_cast<std::int64_t>(center_z) + r);
        }
        for (std::int64_t z = static_cast<std::int64_t>(center_z) - r + 1;
             z < static_cast<std::int64_t>(center_z) + r && !resident_tile_overflow; ++z) {
            add_tile(static_cast<std::int64_t>(center_x) - r, z);
            add_tile(static_cast<std::int64_t>(center_x) + r, z);
        }
    }
    std::stable_sort(tile_ids.begin(), tile_ids.end(), [&](const auto& a, const auto& b) {
        const auto distance = [&](const auto& id) {
            const double dx = (id.x + 0.5) * request.tile_size - request_center_x;
            const double dz = (id.z + 0.5) * request.tile_size - request_center_z;
            return dx * dx + dz * dz;
        };
        const double da = distance(a), db = distance(b);
        return da != db ? da < db : (a.z != b.z ? a.z < b.z : a.x < b.x);
    });
    std::size_t remaining_instances = request.maximum_instances;
    for (const auto tile_id : tile_ids) {
            const auto tx = tile_id.x, tz = tile_id.z;
            const double tile_min_x = tx * request.tile_size, tile_max_x = tile_min_x + request.tile_size;
            const double tile_min_z = tz * request.tile_size, tile_max_z = tile_min_z + request.tile_size;
            TerrainVegetationTile tile;
            tile.id = {tx, tz};
            tile.bounds = {tile_min_x, tile_min_z, tile_max_x, tile_max_z};
            // Candidate points use a continuous, seeded woodland warp. Visit
            // a bounded halo because a candidate may migrate across its source
            // tile; half-open final ownership still emits it exactly once.
            constexpr double maximum_warp = (86.0 + 34.0 + 24.0) * 0.5;
            const std::int64_t candidate_halo =
                static_cast<std::int64_t>(std::ceil(maximum_warp / cell)) + 1;
            const auto ix0 = static_cast<std::int64_t>(std::floor(tile_min_x / cell)) - candidate_halo;
            const auto ix1 = static_cast<std::int64_t>(std::ceil(tile_max_x / cell)) + candidate_halo;
            const auto iz0 = static_cast<std::int64_t>(std::floor(tile_min_z / cell)) - candidate_halo;
            const auto iz1 = static_cast<std::int64_t>(std::ceil(tile_max_z / cell)) + candidate_halo;
            for (auto iz = iz0; iz < iz1; ++iz) {
                for (auto ix = ix0; ix < ix1; ++ix) {
                    const auto random = mix(seed ^ static_cast<std::uint64_t>(ix) * 0x9E3779B97F4A7C15ULL ^
                        static_cast<std::uint64_t>(iz) * 0xD1B54A32D192ED03ULL);
                    // All LODs use the same ecological acceptance. The 0.98
                    // ceiling is the only safe precheck before querying the
                    // authored surface; it rejects exactly the same world IDs
                    // in every ring and never converts a cluster into a tree.
                    if (unit(random) > 0.98) {
                        ++local.biome_rejected;
                        continue;
                    }
                    const double source_x = (static_cast<double>(ix) + 0.04 + unit(random >> 7U) * 0.92) * cell;
                    const double source_z = (static_cast<double>(iz) + 0.04 + unit(random >> 19U) * 0.92) * cell;
                    // Smooth coordinate compression/expansion creates groves
                    // and clearings without square cluster borders. Two scales
                    // break the source lattice while remaining world-stable.
                    const double x = source_x +
                        (vegetation_noise(seed ^ 0x47524F5631000000ULL,
                            source_x, source_z, 224.0) - 0.5) * 86.0 +
                        (vegetation_noise(seed ^ 0x47524F5632000000ULL,
                            source_x, source_z, 510.0) - 0.5) * 34.0 +
                        (vegetation_noise(seed ^ 0x47524F5645580000ULL,
                            source_x, source_z, 48.0) - 0.5) * 24.0;
                    const double z = source_z +
                        (vegetation_noise(seed ^ 0x47524F5633000000ULL,
                            source_x, source_z, 224.0) - 0.5) * 86.0 +
                        (vegetation_noise(seed ^ 0x47524F5634000000ULL,
                            source_x, source_z, 510.0) - 0.5) * 34.0 +
                        (vegetation_noise(seed ^ 0x47524F56455A0000ULL,
                            source_x, source_z, 48.0) - 0.5) * 24.0;
                    // Half-open ownership is the seam contract.
                    if (x < tile_min_x || x >= tile_max_x || z < tile_min_z || z >= tile_max_z) continue;
                    if (x < request.bounds.minimum_x || x >= request.bounds.maximum_x ||
                        z < request.bounds.minimum_y || z >= request.bounds.maximum_y) continue;
                    const double camera_distance = std::hypot(x-request_center_x,z-request_center_z);
                    if (camera_distance < request.minimum_distance ||
                        camera_distance >= request.maximum_distance) continue;
                    const auto authored = terrain.sample_authored_surface(x, z);
                    if (authored_blueprint && !authored.available) { ++local.biome_rejected; continue; }
                    const auto cover = authored.available ? authored.land_cover :
                        terrain::TerrainLandCover::SparseForest;
                    const double broad_patch = vegetation_noise(seed ^ 0x574F4F4431000000ULL,
                        x, z, 760.0);
                    const double local_patch = vegetation_noise(seed ^ 0x574F4F4432000000ULL,
                        x + 113.0, z - 71.0, 270.0);
                    const double patch = broad_patch * 0.64 + local_patch * 0.36;
                    const bool woodland = forest_woodland_cover(cover);
                    // Sample the real ecological edge, including small gaps.
                    // A band of young trees outside and shorter crowns inside
                    // prevents the categorical cover boundary becoming a wall.
                    double neighboring_woodland = woodland ? 1.0 : 0.0;
                    if (authored.available && !authored.water &&
                        (woodland || cover == terrain::TerrainLandCover::OpenLand ||
                            cover == terrain::TerrainLandCover::Grassland)) {
                        unsigned wooded = 0U;
                        constexpr std::array<std::array<double,2>,4> offsets{{
                            {{-32.0,0.0}},{{32.0,0.0}},{{0.0,-32.0}},{{0.0,32.0}}}};
                        for (const auto& offset : offsets) {
                            const auto neighbor = terrain.sample_authored_surface(x+offset[0],z+offset[1]);
                            wooded += neighbor.available && !neighbor.water &&
                                forest_woodland_cover(neighbor.land_cover);
                        }
                        neighboring_woodland = wooded * .25;
                    }
                    const bool woodland_fringe = !woodland && neighboring_woodland > 0.0;
                    // A sheltered bank does not form an identical-width
                    // clearing around an entire lake. Modulate the fade in
                    // world space while keeping its first eight metres empty.
                    double shoreline = 1.0;
                    const bool coastal=authored.available && !authored.water &&
                        authored.water_kind==terrain::TerrainWaterKind::Ocean &&
                        authored.river_bank_distance<600.0;
                    if(coastal) {
                        const double beach=terrain::terrain_generator_is_japanese_coast(terrain.config().generator_version) ?
                            terrain::japanese_coast_beach_width(terrain.config().seed,z) : 70.0;
                        const double edge_width=42.0+76.0*vegetation_noise(
                            seed ^ 0x434f415354454447ULL,x,z,180.0);
                        shoreline=smooth_unit((authored.river_bank_distance-beach)/edge_width);
                    }
                    if (authored.available && !authored.water &&
                        authored.water_kind == terrain::TerrainWaterKind::Lake) {
                        const double shore_width = 0.70 + 0.60 *
                            vegetation_noise(seed ^ 0x53484F52454C494EULL,x,z,340.0);
                        const double shore_distance = 8.0 +
                            (authored.river_bank_distance - 8.0) * shore_width;
                        shoreline = forest_lake_shore_factor(authored.water_kind, shore_distance);
                    }
                    // Dense forest retains closed cores but has broad natural
                    // openings with an empty centre and a short transition.
                    // Broad probabilistic thinning would turn closed crowns
                    // back into isolated dots. All canonical LODs share this.
                    const auto ecology_seed = static_cast<std::uint32_t>(terrain.config().seed) ^
                        static_cast<std::uint32_t>(terrain.config().seed >> 32U);
                    const double clearing = woodland ?
                        woodland_canopy(static_cast<float>(x), static_cast<float>(z), ecology_seed) : 1.0;
                    auto scrub_sample = authored;
                    if (authored.available && authored.water_kind == terrain::TerrainWaterKind::Lake) {
                        const double bank_width = .58 + 1.10 * vegetation_noise(
                            seed ^ 0x5343525542574944ULL,x,z,145.0);
                        scrub_sample.river_bank_distance = 8.0 +
                            (authored.river_bank_distance - 8.0) * bank_width;
                    }
                    const double edge_fit = terrain_vegetation_lake_scrub(scrub_sample);
                    const bool lake_edge = edge_fit > 0.0;
                    const double base_density = projected_lod_density(cover, request.lod,
                        authored.available ? authored.moisture : 0.5, patch,
                        authored.available ? authored.landform : terrain::TerrainLandform::Foothill);
                    // Shoreline scrub uses the same candidate lattice, rather
                    // than introducing a second unbounded prop population.
                    // Coherent patches form connected low shrub groups while
                    // the shore-distance envelope keeps the water margin open.
                    const double scrub_patch = vegetation_noise(
                        seed ^ 0x5343525542504154ULL, x, z, 48.0);
                    const double scrub_grove = smooth_unit((scrub_patch-.34)/.27);
                    const double fringe_density = woodland_fringe ?
                        .26 * neighboring_woodland * scrub_grove : 0.0;
                    // The coastal pine belt has 12-14 m tree spacing rather
                    // than overlapping mature crowns on every 8 m candidate.
                    // This is world ecology, shared by all LODs and cameras.
                    const double coastal_spacing=terrain::terrain_generator_is_japanese_coast(terrain.config().generator_version) ? .42 : 1.0;
                    const double density = coastal_spacing * shoreline * clearing *
                        std::max({base_density * (woodland ? .52+.48*neighboring_woodland : 1.0),
                            .88 * scrub_grove * edge_fit, fringe_density});
                    if (density <= 0.0 || unit(random) > density) { ++local.biome_rejected; continue; }
                    const auto gradient = terrain.sample_gradient(x, z);
                    double dx = 0.0, dz = 0.0;
                    if (gradient) {
                        dx = gradient.dx; dz = gradient.dz;
                    } else {
                        // Streaming can temporarily make the detailed gradient
                        // unavailable. Never reinterpret that as flat land:
                        // the authored overview remains authoritative here.
                        constexpr double authored_step = 8.0;
                        const auto left = terrain.sample_authored_surface(x-authored_step,z);
                        const auto right = terrain.sample_authored_surface(x+authored_step,z);
                        const auto back = terrain.sample_authored_surface(x,z-authored_step);
                        const auto front = terrain.sample_authored_surface(x,z+authored_step);
                        if (!left.available || !right.available || !back.available || !front.available) {
                            ++local.slope_rejected; continue;
                        }
                        dx=(right.terrain_height-left.terrain_height)/(2.0*authored_step);
                        dz=(front.terrain_height-back.terrain_height)/(2.0*authored_step);
                    }
                    if (!std::isfinite(dx) || !std::isfinite(dz)) { ++local.slope_rejected; continue; }
                    const double slope=std::hypot(dx,dz);
                    const double y = terrain.sample_render_height(x, z);
                    const bool water_margin = authored.available ?
                        y <= authored.water_surface + 1.1 &&
                            (authored.water || std::abs(authored.terrain_height - y) < 4.0) :
                        y <= terrain.config().water_level + 1.1;
                    if (slope > 0.75 || water_margin) { ++local.slope_rejected; continue; }
                    // Settlement farmland (painted as paddies by the ground
                    // shader) is kept clear of trees, levees and roads included.
                    if (terrain::japanese_coast_farmland_contains(terrain.config(), x, z)) {
                        ++local.biome_rejected; continue;
                    }
                    const double road_clearance = 30.0;
                    if (close_to_road(roads, {x, z}, road_clearance)) {
                        ++local.road_rejected; continue;
                    }
                    TerrainVegetationInstance instance{};
                    instance.position[0] = static_cast<float>(x);
                    instance.position[1] = static_cast<float>(y);
                    instance.position[2] = static_cast<float>(z);
                    const double forest_scale = cover == terrain::TerrainLandCover::Forest ? 1.08 :
                        cover == terrain::TerrainLandCover::RiparianForest ? 1.04 : 1.0;
                    const double age = forest_age_scale(unit(random ^ 0x414745434F484F52ULL));
                    const double stand_vigour = .83 + .32 * vegetation_noise(
                        seed ^ 0x5354414E44414745ULL,x,z,180.0);
                    const double edge_maturity = woodland ?
                        (.53+.47*neighboring_woodland)*(.62+.38*clearing) : 1.0;
                    const double size = lake_edge ? .48 + .72 * unit(random ^ 0x534852554253495AULL) :
                        woodland_fringe ? .28 + .42 * unit(random ^ 0x4652494E47454147ULL) :
                        age * stand_vigour * forest_scale * edge_maturity *
                        (0.65 + 0.35 * shoreline) * forest_interior_growth(cover,shoreline);
                    instance.scale = static_cast<float>(size);
                    instance.yaw = static_cast<float>(unit(random >> 43U) * 6.283185307179586);
                    // Broad smooth fields produce recognizable mixed stands,
                    // with per-tree associates rather than uniform monoculture.
                    const double primary = vegetation_noise(seed ^ 0x5354414E44310000ULL, x, z, 1400.0) * 0.65 +
                        vegetation_noise(seed ^ 0x5354414E44320000ULL, x, z, 430.0) * 0.35;
                    const double secondary = vegetation_noise(seed ^ 0x5354414E44330000ULL, x, z, 700.0);
                    const bool lake_bank = authored.available && !authored.water &&
                        authored.water_kind == terrain::TerrainWaterKind::Lake && authored.river_bank_distance < 90.0;
                    const auto coastal_species_draw=unit(random ^ 0x434F41535450494EULL);
                    const auto species = coastal ? (coastal_species_draw<.86?0U:
                        coastal_species_draw<.96?7U:10U) : lake_edge ?
                        16U + static_cast<unsigned>(unit(random ^ 0x5348525542535043ULL) >= .5) :
                        forest_species_for_stand(unit(random ^ 0x4D454D424552ULL),
                        primary, secondary, unit(random ^ 0x53504543494553ULL),
                        lake_bank ? std::max(0.75, authored.moisture) : (authored.available ? authored.moisture : 0.5),
                        authored.available ? authored.landform : terrain::TerrainLandform::Foothill,
                        lake_bank ? terrain::TerrainLandCover::RiparianForest : cover);
                    instance.land_cover = static_cast<std::uint32_t>(cover) |
                        (static_cast<std::uint32_t>(request.lod) << 8U) |
                        (species << terrain_vegetation_species_shift) |
                        (lake_edge ? terrain_vegetation_lake_scrub_bit : 0U) |
                        (forest_interior_growth(cover,shoreline)>=1.5 && size>=1.25 &&
                            neighboring_woodland>=.99 && clearing>=.99 ? terrain_vegetation_full_growth_bit : 0U) |
                        (vegetation_terrain_normal_pack(static_cast<float>(-dx/std::sqrt(1.0+slope*slope)),
                            static_cast<float>(-dz/std::sqrt(1.0+slope*slope))) <<
                            vegetation_terrain_normal_source_shift);
                    // XORing signed cell products made (x,z) and (-x,-z)
                    // aliases. Hash each signed coordinate independently and
                    // retain all 64 bits for identity, LOD and variant choice.
                    instance.stable_id = mix(seed ^ mix(static_cast<std::uint64_t>(ix)) ^
                        mix(static_cast<std::uint64_t>(iz)) * 0x9E3779B97F4A7C15ULL);
                    tile.instances.push_back(instance);
                }
            }
            std::stable_sort(tile.instances.begin(), tile.instances.end(), [](const auto& a, const auto& b) {
                const auto cover_rank=[](std::uint32_t packed) {
                    const auto cover=static_cast<terrain::TerrainLandCover>(packed&255U);
                    return cover==terrain::TerrainLandCover::Forest ? 0U :
                        cover==terrain::TerrainLandCover::RiparianForest ? 1U : 2U;
                };
                const auto ar=cover_rank(a.land_cover),br=cover_rank(b.land_cover);
                return ar!=br ? ar<br : a.stable_id < b.stable_id;
            });
            if (tile.instances.size() > request.base_instances_per_tile) {
                local.budget_rejected += tile.instances.size() - request.base_instances_per_tile;
                tile.instances.resize(request.base_instances_per_tile);
            }
            if (request.mid_lod) std::erase_if(tile.instances, [](const auto& instance) {
                return (mix(static_cast<std::uint64_t>(instance.stable_id) ^
                    0xA24BAED4963EE407ULL) & 3U) != 0U;
            });
            if (tile.instances.size() > remaining_instances) {
                local.budget_rejected += tile.instances.size() - remaining_instances;
                tile.instances.resize(remaining_instances);
            }
            remaining_instances -= tile.instances.size();
            local.trees += tile.instances.size();
            if (!tile.instances.empty()) result.push_back(std::move(tile));
            if (remaining_instances == 0U) break;
    }
    local.clusters = local.trees;
    if (output_metrics) *output_metrics = local;
    return result;
}

void TerrainVegetationCanonicalCache::invalidate(std::uint64_t seed,
    std::uint64_t terrain_revision, std::uint64_t road_revision) {
    if (configured_ && seed_ == seed && terrain_revision_ == terrain_revision &&
        road_revision_ == road_revision) return;
    seed_ = seed;
    terrain_revision_ = terrain_revision;
    road_revision_ = road_revision;
    configured_ = true;
    tile_size_ = 0.0;
    tiles_.clear();
}

std::vector<TerrainVegetationTile> TerrainVegetationCanonicalCache::select_lod(
    const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::uint64_t seed,
    const TerrainVegetationTileRequest& request,
    TerrainVegetationMetrics* output_metrics) {
    TerrainVegetationMetrics local{};
    std::vector<TerrainVegetationTile> result;
    const bool finite_bounds = std::isfinite(request.bounds.minimum_x) &&
        std::isfinite(request.bounds.minimum_y) && std::isfinite(request.bounds.maximum_x) &&
        std::isfinite(request.bounds.maximum_y);
    const bool finite_ring = std::isfinite(request.minimum_distance) &&
        std::isfinite(request.maximum_distance) && request.minimum_distance >= 0.0 &&
        request.maximum_distance > request.minimum_distance;
    if (!configured_ || seed != seed_ || !(request.tile_size > 0.0) ||
        !std::isfinite(request.tile_size) || !finite_bounds || !finite_ring ||
        request.bounds.maximum_x <= request.bounds.minimum_x ||
        request.bounds.maximum_y <= request.bounds.minimum_y ||
        request.maximum_instances == 0U || request.maximum_resident_tiles == 0U ||
        request.base_instances_per_tile == 0U) {
        if (output_metrics) *output_metrics = local;
        return result;
    }
    if (tile_size_ != 0.0 && tile_size_ != request.tile_size) tiles_.clear();
    tile_size_ = request.tile_size;
    const auto pack = [](std::int32_t x, std::int32_t z) {
        return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U |
            static_cast<std::uint32_t>(z);
    };
    const bool finite_priority=request.has_priority_center &&
        std::isfinite(request.priority_center.x) && std::isfinite(request.priority_center.y);
    const double cx = finite_priority ? request.priority_center.x :
        (request.bounds.minimum_x + request.bounds.maximum_x) * 0.5;
    const double cz = finite_priority ? request.priority_center.y :
        (request.bounds.minimum_y + request.bounds.maximum_y) * 0.5;
    const double first_x_value=std::floor(request.bounds.minimum_x/request.tile_size);
    const double last_x_value=std::floor(std::nextafter(request.bounds.maximum_x,
        request.bounds.minimum_x)/request.tile_size);
    const double first_z_value=std::floor(request.bounds.minimum_y/request.tile_size);
    const double last_z_value=std::floor(std::nextafter(request.bounds.maximum_y,
        request.bounds.minimum_y)/request.tile_size);
    constexpr double index_min=static_cast<double>(std::numeric_limits<std::int32_t>::min());
    constexpr double index_max=static_cast<double>(std::numeric_limits<std::int32_t>::max());
    if(first_x_value<index_min || last_x_value>index_max || first_z_value<index_min ||
        last_z_value>index_max) {
        ++local.budget_rejected;
        if(output_metrics) *output_metrics=local;
        return result;
    }
    const auto first_x=static_cast<std::int32_t>(first_x_value);
    const auto last_x=static_cast<std::int32_t>(last_x_value);
    const auto first_z=static_cast<std::int32_t>(first_z_value);
    const auto last_z=static_cast<std::int32_t>(last_z_value);
    const auto tile_width=static_cast<std::uint64_t>(
        static_cast<std::int64_t>(last_x)-static_cast<std::int64_t>(first_x)+1);
    const auto tile_depth=static_cast<std::uint64_t>(
        static_cast<std::int64_t>(last_z)-static_cast<std::int64_t>(first_z)+1);
    // Production's 24 km Far footprint is below 2,500 intersecting tiles.
    // Reject pathological finite rectangles before their Cartesian product
    // can monopolize memory or CPU.
    if(tile_width>100'000U || tile_depth>100'000U ||
        tile_width*tile_depth>100'000U) {
        ++local.budget_rejected;
        if(output_metrics) *output_metrics=local;
        return result;
    }
    std::vector<TerrainVegetationTileId> selected;
    for (std::int64_t z = first_z; z <= static_cast<std::int64_t>(last_z); ++z)
    for (std::int64_t x = first_x; x <= static_cast<std::int64_t>(last_x); ++x) {
        const double x0 = static_cast<double>(x) * request.tile_size;
        const double z0 = static_cast<double>(z) * request.tile_size;
        const double x1 = x0 + request.tile_size, z1 = z0 + request.tile_size;
        const double nearest = std::hypot(std::clamp(cx, x0, x1) - cx,
            std::clamp(cz, z0, z1) - cz);
        const double farthest = std::max({std::hypot(x0-cx,z0-cz), std::hypot(x1-cx,z0-cz),
            std::hypot(x0-cx,z1-cz), std::hypot(x1-cx,z1-cz)});
        if (nearest < request.maximum_distance && farthest >= request.minimum_distance)
            selected.push_back({static_cast<std::int32_t>(x),static_cast<std::int32_t>(z)});
    }
    std::stable_sort(selected.begin(), selected.end(), [&](const auto& a, const auto& b) {
        const double ax=(a.x+.5)*request.tile_size-cx,az=(a.z+.5)*request.tile_size-cz;
        const double bx=(b.x+.5)*request.tile_size-cx,bz=(b.z+.5)*request.tile_size-cz;
        const double da=ax*ax+az*az,db=bx*bx+bz*bz;
        return da!=db ? da<db : (a.z!=b.z ? a.z<b.z : a.x<b.x);
    });
    constexpr std::size_t maximum_cached_tiles = 3'000U;
    const auto selected_limit=std::min(request.maximum_resident_tiles,maximum_cached_tiles);
    if (selected.size() > selected_limit) {
        local.resident_tiles_omitted = selected.size() - selected_limit;
        selected.resize(selected_limit);
    }
    // Bound exploration memory without omitting the current request. Count
    // only cache misses; repeated Near/Mid/Far selection of one footprint is
    // entirely reuse. When space is needed, retain every currently selected
    // tile and evict stale footprint entries only.
    // The three current residency envelopes total at most 2,774 tiles. Keep
    // one complete camera footprint so Near/Mid queries do not evict Far.
    std::unordered_set<std::uint64_t> selected_keys;
    selected_keys.reserve(selected.size());
    std::size_t missing=0U;
    for(const auto id:selected) {
        const auto key=pack(id.x,id.z);
        selected_keys.insert(key);
        missing+=tiles_.contains(key)?0U:1U;
    }
    if(tiles_.size()+missing>maximum_cached_tiles) {
        for(auto it=tiles_.begin();it!=tiles_.end() && tiles_.size()+missing>maximum_cached_tiles;) {
            if(!selected_keys.contains(it->first)) it=tiles_.erase(it); else ++it;
        }
    }
    std::size_t remaining = request.maximum_instances;
    for (const auto id : selected) {
        const auto key = pack(id.x,id.z);
        auto found = tiles_.find(key);
        if (found == tiles_.end()) {
            TerrainVegetationTileRequest canonical = request;
            const double tile_x=static_cast<double>(id.x),tile_z=static_cast<double>(id.z);
            canonical.bounds = {tile_x*request.tile_size,tile_z*request.tile_size,
                (tile_x+1.0)*request.tile_size,(tile_z+1.0)*request.tile_size};
            canonical.priority_center = {(id.x+.5)*request.tile_size,(id.z+.5)*request.tile_size};
            canonical.maximum_resident_tiles = 1U;
            canonical.maximum_instances = 4'096U;
            canonical.base_instances_per_tile = 4'096U;
            canonical.lod = TerrainVegetationLod::Near;
            canonical.minimum_distance = 0.0;
            canonical.maximum_distance = std::numeric_limits<double>::max();
            canonical.mid_lod = false;
            auto generated = build_terrain_vegetation_tiles(terrain,roads,seed,canonical,nullptr);
            TerrainVegetationTile tile{};
            tile.id=id; tile.bounds=canonical.bounds;
            if (!generated.empty()) tile.instances=std::move(generated.front().instances);
            found=tiles_.emplace(key,std::move(tile)).first;
            ++generated_tiles_;
        }
        TerrainVegetationTile view{};
        view.id=id; view.bounds=found->second.bounds;
        view.instances.reserve(std::min(remaining,found->second.instances.size()));
        for (auto instance : found->second.instances) {
            if (!request.include_complete_tiles) {
                const double distance=std::hypot(instance.position[0]-cx,instance.position[2]-cz);
                if (distance < request.minimum_distance || distance >= request.maximum_distance) continue;
            }
            instance.land_cover=(instance.land_cover & ~(3U << 8U))|
                (static_cast<std::uint32_t>(request.lod)<<8U);
            view.instances.push_back(instance);
            if (--remaining==0U) break;
        }
        local.trees += view.instances.size();
        if (!view.instances.empty()) result.push_back(std::move(view));
        if (remaining==0U) break;
    }
    if (remaining==0U) ++local.budget_rejected;
    local.clusters=local.trees;
    if (output_metrics) *output_metrics=local;
    return result;
}

RoadRenderMesh build_terrain_vegetation_mesh(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, std::uint64_t seed,
    TerrainVegetationMetrics* output_metrics) {
    TerrainVegetationMetrics local{};
    RoadRenderMesh mesh;
    const bool authored_blueprint = terrain::terrain_generator_is_blueprint(terrain.config().generator_version);
    double min_x = -700.0, max_x = 700.0, min_z = -700.0, max_z = 700.0;
    if (!roads.nodes().empty()) {
        min_x = min_z = std::numeric_limits<double>::max();
        max_x = max_z = std::numeric_limits<double>::lowest();
        for (const auto& node : roads.nodes()) {
            min_x = std::min(min_x, node.position.x); max_x = std::max(max_x, node.position.x);
            min_z = std::min(min_z, node.position.y); max_z = std::max(max_z, node.position.y);
        }
        min_x -= 600.0; max_x += 600.0; min_z -= 600.0; max_z += 600.0;
        const double center_x = (min_x + max_x) * 0.5;
        const double center_z = (min_z + max_z) * 0.5;
        min_x = std::max(min_x, center_x - 1500.0); max_x = std::min(max_x, center_x + 1500.0);
        min_z = std::max(min_z, center_z - 1500.0); max_z = std::min(max_z, center_z + 1500.0);
    }
    struct TreeCandidate {
        double x = 0.0, y = 0.0, z = 0.0, height = 0.0;
        std::uint64_t random = 0U;
        terrain::TerrainLandCover cover = terrain::TerrainLandCover::SparseForest;
    };
    struct ClusterCandidate {
        std::array<TreeCandidate,7U> trees{};
        std::size_t count = 0;
        std::uint64_t priority = 0;
        bool forest = false;
    };
    std::vector<ClusterCandidate> clusters;
    constexpr double cell = 34.0;
    for (std::int64_t iz = static_cast<std::int64_t>(std::floor(min_z / cell));
         iz <= static_cast<std::int64_t>(std::ceil(max_z / cell)); ++iz) {
        for (std::int64_t ix = static_cast<std::int64_t>(std::floor(min_x / cell));
             ix <= static_cast<std::int64_t>(std::ceil(max_x / cell)); ++ix) {
            const auto random = mix(seed ^ static_cast<std::uint64_t>(ix) * 0x9E3779B97F4A7C15ULL ^
                static_cast<std::uint64_t>(iz) * 0xD1B54A32D192ED03ULL);
            const double x = (static_cast<double>(ix) + 0.16 + unit(random >> 7U) * 0.68) * cell;
            const double z = (static_cast<double>(iz) + 0.16 + unit(random >> 19U) * 0.68) * cell;
            const auto gradient = terrain.sample_gradient(x, z);
            const double slope = gradient ? std::hypot(gradient.dx, gradient.dz) : 0.0;
            const double ground = terrain.sample_render_height(x, z);
            const auto authored = terrain.sample_authored_surface(x, z);
            // Blueprint land cover has a finite, authoritative envelope.  The
            // procedural fallback beyond it describes terrain continuity, not
            // permission to scatter props into the overview ocean/sky fringe.
            if (authored_blueprint && !authored.available) {
                ++local.biome_rejected; continue;
            }
            if (unit(random) > authored_cluster_density(authored)) {
                ++local.biome_rejected; continue;
            }
            const bool water_margin = authored.available ?
                ground <= authored.water_surface + 1.1 &&
                    (authored.water || std::abs(authored.terrain_height - ground) < 4.0) :
                ground <= terrain.config().water_level + 1.1;
            if (slope > 0.75 || water_margin) {
                ++local.slope_rejected; continue;
            }
            if (close_to_road(roads, {x, z}, 18.0)) { ++local.road_rejected; continue; }
            const bool forest = authored.available &&
                (authored.land_cover == terrain::TerrainLandCover::Forest ||
                 authored.land_cover == terrain::TerrainLandCover::RiparianForest);
            const std::size_t count = (forest ? 4U : 2U) +
                static_cast<std::size_t>(random % (forest ? 4U : 3U));

            std::array<TreeCandidate, 7U> candidates{};
            std::size_t candidate_count = 0U;
            for (std::size_t item = 0; item < count; ++item) {
                const auto item_random = mix(random ^ (item + 1U) * 0x94D049BB133111EBULL);
                const double px = x + (unit(item_random) - 0.5) * 17.0;
                const double pz = z + (unit(item_random >> 15U) - 0.5) * 17.0;
                const double py = terrain.sample_render_height(px, pz);
                const auto item_authored = terrain.sample_authored_surface(px, pz);
                const bool item_water_margin = item_authored.available ?
                    py <= item_authored.water_surface + 1.1 &&
                        (item_authored.water ||
                            std::abs(item_authored.terrain_height - py) < 4.0) :
                    py <= terrain.config().water_level + 1.1;
                if ((authored_blueprint && !item_authored.available) ||
                    item_water_margin) {
                    ++local.biome_rejected;
                    continue;
                }
                if (close_to_road(roads, {px, pz}, 30.0)) {
                    ++local.road_rejected;
                    continue;
                }
                candidates[candidate_count++] = TreeCandidate{
                    px, py, pz, 2.5 + unit(item_random >> 31U) * 2.0, item_random,
                    item_authored.available ? item_authored.land_cover :
                        (authored.available ? authored.land_cover :
                            terrain::TerrainLandCover::SparseForest)};
            }
            // A lone survivor at a shoreline reads as an accidental floating
            // prop rather than a vegetation cluster.  Reject the whole group.
            if (candidate_count < 2U) {
                ++local.biome_rejected;
                continue;
            }
            clusters.push_back({candidates,candidate_count,random,forest});
        }
    }
    // A deterministic spatial lottery avoids a hard treeline where a row-major
    // traversal exhausts the geometry budget. Retain whole ecological clusters.
    std::stable_sort(clusters.begin(),clusters.end(),[](const auto& a,const auto& b) {
        return a.priority<b.priority;
    });
    for(const auto& cluster:clusters) {
        if(local.trees+cluster.count>2500U) { ++local.budget_rejected;continue; }
        ++local.clusters;
        if(cluster.forest) ++local.forest_clusters;else ++local.open_clusters;
        for (std::size_t item = 0U; item < cluster.count; ++item) {
                const auto& candidate = cluster.trees[item];
                tree(mesh, candidate.x, candidate.y, candidate.z, candidate.height,
                    candidate.random, candidate.cover);
                ++local.trees;
        }
    }
    if (output_metrics) *output_metrics = local;
    return mesh;
}

} // namespace metroplex::graphics
