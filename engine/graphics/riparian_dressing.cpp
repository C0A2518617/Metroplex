#include "engine/graphics/riparian_dressing.h"

#include "engine/graphics/riparian_props.h"
#include "engine/graphics/coastal_props.h"
#include "engine/terrain/japanese_coast.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t value) noexcept {
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double unit(std::uint64_t value) noexcept {
    return static_cast<double>(mix(value) >> 11U) / 9007199254740992.0;
}

bool suitable_cover(terrain::TerrainLandCover cover) noexcept {
    return cover == terrain::TerrainLandCover::Wetland ||
        cover == terrain::TerrainLandCover::OpenLand ||
        cover == terrain::TerrainLandCover::Grassland ||
        cover == terrain::TerrainLandCover::RiparianForest;
}

struct Candidate {
    double x = 0.0, y = 0.0, z = 0.0;
    double height = 1.0, radius = 0.45;
    std::uint64_t random = 0U;
    bool reed = true;
    bool driftwood = false, dune_grass = false, coastal_wrack = false;
    unsigned variant = 0U;
    std::uint64_t priority = 0U;
};

double authored_slope(const terrain::TerrainHeightfield& terrain,
    double x, double z, const terrain::TerrainAuthoredSurfaceSample& center) noexcept {
    constexpr double spacing = 1.0;
    const auto west = terrain.sample_authored_surface(x - spacing, z);
    const auto east = terrain.sample_authored_surface(x + spacing, z);
    const auto north = terrain.sample_authored_surface(x, z - spacing);
    const auto south = terrain.sample_authored_surface(x, z + spacing);
    if (!west.available || !east.available || !north.available || !south.available)
        return std::numeric_limits<double>::infinity();
    const double dx = (east.terrain_height - west.terrain_height) / (2.0 * spacing);
    const double dz = (south.terrain_height - north.terrain_height) / (2.0 * spacing);
    const double slope = std::hypot(dx, dz);
    return std::isfinite(slope) && std::isfinite(center.terrain_height) ?
        slope : std::numeric_limits<double>::infinity();
}

} // namespace

RoadRenderMesh build_riparian_dressing_mesh(const terrain::TerrainHeightfield& terrain,
    std::uint64_t seed, const RiparianDressingRequest& request,
    const RiparianDressingExclusions& exclusions, RiparianDressingMetrics* output_metrics) {
    RoadRenderMesh mesh;
    RiparianDressingMetrics local{};
    const auto finish = [&]() {
        if (output_metrics) *output_metrics = local;
        return mesh;
    };
    if (!exclusions.road || !exclusions.building) {
        local.missing_exclusion_queries = 1U;
        return finish();
    }
    if (!std::isfinite(request.bounds.minimum_x) || !std::isfinite(request.bounds.minimum_y) ||
        !std::isfinite(request.bounds.maximum_x) || !std::isfinite(request.bounds.maximum_y) ||
        !std::isfinite(request.maximum_camera_distance) ||
        !(request.bounds.maximum_x > request.bounds.minimum_x) ||
        !(request.bounds.maximum_y > request.bounds.minimum_y) ||
        !(request.maximum_camera_distance > 0.0) || request.maximum_vertices == 0U) return finish();

    const std::size_t vertex_budget = request.maximum_vertices;
    constexpr double cell = 18.0;
    const double center_x = request.bounds.minimum_x * 0.5 + request.bounds.maximum_x * 0.5;
    const double center_z = request.bounds.minimum_y * 0.5 + request.bounds.maximum_y * 0.5;
    if (!std::isfinite(center_x) || !std::isfinite(center_z)) return finish();
    const double camera_radius = std::min(request.maximum_camera_distance, 500.0);
    const double radius_squared = camera_radius * camera_radius;
    const double clipped_min_x = std::max(request.bounds.minimum_x, center_x - camera_radius);
    const double clipped_max_x = std::min(request.bounds.maximum_x, center_x + camera_radius);
    const double clipped_min_z = std::max(request.bounds.minimum_y, center_z - camera_radius);
    const double clipped_max_z = std::min(request.bounds.maximum_y, center_z + camera_radius);
    constexpr double cell_index_limit =
        static_cast<double>(std::numeric_limits<std::int64_t>::max() - 2) * cell;
    if (!std::isfinite(clipped_min_x) || !std::isfinite(clipped_max_x) ||
        !std::isfinite(clipped_min_z) || !std::isfinite(clipped_max_z) ||
        std::abs(clipped_min_x) > cell_index_limit || std::abs(clipped_max_x) > cell_index_limit ||
        std::abs(clipped_min_z) > cell_index_limit || std::abs(clipped_max_z) > cell_index_limit)
        return finish();
    const auto first_x = static_cast<std::int64_t>(std::floor(clipped_min_x / cell));
    const auto last_x = static_cast<std::int64_t>(std::ceil(clipped_max_x / cell));
    const auto first_z = static_cast<std::int64_t>(std::floor(clipped_min_z / cell));
    const auto last_z = static_cast<std::int64_t>(std::ceil(clipped_max_z / cell));
    std::vector<Candidate> candidates;

    for (auto iz = first_z; iz < last_z; ++iz) for (auto ix = first_x; ix < last_x; ++ix) {
        const auto cluster_random = mix(seed ^ static_cast<std::uint64_t>(ix) * 0x9E3779B97F4A7C15ULL ^
            static_cast<std::uint64_t>(iz) * 0xD1B54A32D192ED03ULL);
        // Coarse global patches leave long stretches of bare gravel between
        // colonies instead of tracing the entire shore at a fixed interval.
        const auto patch_x = ix >= 0 ? ix / 3 : (ix - 2) / 3;
        const auto patch_z = iz >= 0 ? iz / 3 : (iz - 2) / 3;
        const auto patch_random = mix(seed ^ static_cast<std::uint64_t>(patch_x) * 0xA24BAED4963EE407ULL ^
            static_cast<std::uint64_t>(patch_z) * 0x9FB21C651E98DF25ULL);
        if (unit(patch_random) > 0.42) continue;
        const double cluster_x = (static_cast<double>(ix) + 0.18 +
            unit(cluster_random >> 7U) * 0.64) * cell;
        const double cluster_z = (static_cast<double>(iz) + 0.18 +
            unit(cluster_random >> 19U) * 0.64) * cell;
        if (cluster_x < request.bounds.minimum_x || cluster_x >= request.bounds.maximum_x ||
            cluster_z < request.bounds.minimum_y || cluster_z >= request.bounds.maximum_y ||
            (cluster_x - center_x) * (cluster_x - center_x) +
                (cluster_z - center_z) * (cluster_z - center_z) > radius_squared) continue;
        const auto cluster_surface = terrain.sample_authored_surface(cluster_x, cluster_z);
        if(cluster_surface.available && !cluster_surface.water &&
            cluster_surface.water_kind==terrain::TerrainWaterKind::Ocean) {
            const double beach=terrain::terrain_generator_is_japanese_coast(terrain.config().generator_version) ?
                terrain::japanese_coast_beach_width(terrain.config().seed,cluster_z) : 70.0;
            const double bank=cluster_surface.river_bank_distance;
            if(bank<15.0 || bank>beach+48.0) continue;
            const bool wood=bank<beach-12.0;
            if(wood && unit(cluster_random ^ 0x574F4F44ULL)>.38) continue;
            const unsigned count=wood?3U:7U+static_cast<unsigned>(cluster_random%7U);
            bool used=false;
            for(unsigned item=0;item<count;++item) {
                const auto random=mix(cluster_random ^ (item+1U)*0x94D049BB133111EBULL);
                const double angle=unit(random)*6.283185307179586;
                const double reach=wood && item==0U ? 0.0 : 3.5*std::sqrt(unit(random>>13U));
                const double x=cluster_x+std::cos(angle)*reach,z=cluster_z+std::sin(angle)*reach;
                const double radius=wood && item==0U?3.2:wood?1.2:.7;
                // Retain the complete prop footprint in this request.
                if(x-radius<clipped_min_x || x+radius>=clipped_max_x ||
                    z-radius<clipped_min_z || z+radius>=clipped_max_z ||
                    std::hypot(x-center_x,z-center_z)+radius>camera_radius) continue;
                const auto surface=terrain.sample_authored_surface(x,z);
                const double y=terrain.sample_render_height(x,z);
                if(surface.water || y<=surface.water_surface+.12 ||
                    std::abs(y-surface.terrain_height)>.6) {++local.water_rejected;continue;}
                const double dx=(terrain.sample_render_height(x+1,z)-terrain.sample_render_height(x-1,z))*.5;
                const double dz=(terrain.sample_render_height(x,z+1)-terrain.sample_render_height(x,z-1))*.5;
                if(std::hypot(dx,dz)>.24) {++local.slope_rejected;continue;}
                if(exclusions.road(x,z,radius)) {++local.road_rejected;continue;}
                if(exclusions.building(x,z,radius)) {++local.building_rejected;continue;}
                Candidate candidate{};
                candidate.x=x;candidate.y=y;candidate.z=z;candidate.random=random;
                candidate.reed=false;candidate.driftwood=wood && item==0U;
                candidate.coastal_wrack=wood && item>0U;candidate.dune_grass=!wood;
                candidate.height=.38+.36*unit(random>>17U);candidate.radius=.45+.20*unit(random>>39U);
                candidate.priority=mix(cluster_random ^ 0xDB4F0B9175AE2165ULL);
                candidates.push_back(candidate);used=true;
            }
            if(used)++local.clusters;
            continue;
        }
        if (!cluster_surface.available || cluster_surface.water ||
            cluster_surface.river_bank_distance < 0.35 ||
            cluster_surface.river_bank_distance > 16.0 ||
            !suitable_cover(cluster_surface.land_cover)) continue;
        constexpr double curvature_probe = 6.0;
        const auto west_bank = terrain.sample_authored_surface(
            cluster_x - curvature_probe, cluster_z);
        const auto east_bank = terrain.sample_authored_surface(
            cluster_x + curvature_probe, cluster_z);
        const auto north_bank = terrain.sample_authored_surface(
            cluster_x, cluster_z - curvature_probe);
        const auto south_bank = terrain.sample_authored_surface(
            cluster_x, cluster_z + curvature_probe);
        double bank_curvature = 0.0;
        if (west_bank.available && east_bank.available && north_bank.available &&
            south_bank.available) {
            bank_curvature = std::abs(west_bank.river_bank_distance +
                east_bank.river_bank_distance + north_bank.river_bank_distance +
                south_bank.river_bank_distance -
                cluster_surface.river_bank_distance * 4.0) / curvature_probe;
        }
        const double colony_chance = std::clamp(0.18 +
            cluster_surface.moisture * 0.34 + bank_curvature * 0.12, 0.24, 0.72);
        if (unit(cluster_random) > colony_chance) continue;
        const bool large_colony = unit(cluster_random >> 31U) <
            std::clamp(0.24 + cluster_surface.moisture * 0.30 +
                bank_curvature * 0.08, 0.30, 0.68);
        const std::size_t count = large_colony ?
            13U + static_cast<std::size_t>((cluster_random >> 37U) % 9U) :
            6U + static_cast<std::size_t>((cluster_random >> 37U) % 6U);
        const double colony_radius = large_colony ?
            4.2 + unit(cluster_random >> 43U) * 3.2 :
            2.1 + unit(cluster_random >> 43U) * 2.0;
        bool cluster_used = false;
        for (std::size_t item = 0; item < count; ++item) {
            const auto random = mix(cluster_random ^ (item + 1U) * 0x94D049BB133111EBULL);
            constexpr double tau = 6.28318530717958647692;
            const double angle = unit(random) * tau;
            // sqrt produces an area-uniform patch. A smaller secondary radius
            // for most items gives each colony a dense heart and loose edge.
            double radial = std::sqrt(unit(random >> 11U)) * colony_radius;
            if (unit(random >> 23U) < 0.68) radial *= 0.58;
            const double x = cluster_x + std::cos(angle) * radial;
            const double z = cluster_z + std::sin(angle) * radial;
            if (x < request.bounds.minimum_x || x >= request.bounds.maximum_x ||
                z < request.bounds.minimum_y || z >= request.bounds.maximum_y ||
                (x - center_x) * (x - center_x) + (z - center_z) * (z - center_z) > radius_squared) continue;
            const auto authored = terrain.sample_authored_surface(x, z);
            const auto gradient = terrain.sample_gradient(x, z);
            // Resident pages may contain player edits and therefore own both
            // render height and slope. Before residency, the immutable authored
            // surface is still authoritative; do not reject every valid bank
            // merely because sample_gradient reports NotResident.
            const double y = gradient ? terrain.sample_render_height(x, z) : authored.terrain_height;
            if (!authored.available || authored.water || y <= authored.water_surface + 0.04) {
                ++local.water_rejected; continue;
            }
            if (authored.river_bank_distance < 0.18 || authored.river_bank_distance > 18.0 ||
                !suitable_cover(authored.land_cover)) { ++local.shore_rejected; continue; }
            const double slope = gradient ? std::hypot(gradient.dx, gradient.dz) :
                authored_slope(terrain, x, z, authored);
            if (slope > 0.42) { ++local.slope_rejected; continue; }
            // Reeds occupy the damp inner shelf; stones become progressively
            // more likely on the dry outer apron. This prevents either prop
            // from floating across the full 18 m eligibility band.
            const bool damp_shelf = authored.river_bank_distance < 9.2 &&
                authored.moisture > 0.60;
            const double reed_chance = std::clamp(
                (9.8 - authored.river_bank_distance) / 5.8, 0.0, 1.0) *
                std::clamp(authored.moisture, 0.0, 1.0);
            const bool reed = damp_shelf && unit(random >> 25U) < reed_chance;
            const double clearance = reed ? 0.8 : 0.65;
            if (exclusions.road(x, z, clearance)) {
                ++local.road_rejected; continue;
            }
            if (exclusions.building(x, z, clearance)) {
                ++local.building_rejected; continue;
            }
            Candidate candidate{};
            candidate.x = x; candidate.y = y; candidate.z = z;
            candidate.random = random; candidate.reed = reed;
            candidate.variant = static_cast<unsigned>((random >> 33U) % (reed ? 2U : 3U));
            candidate.height = 0.68 + unit(random >> 17U) * 0.62;
            candidate.radius = 0.32 + unit(random >> 41U) * 0.28;
            // Whole colonies win or lose the deterministic budget lottery
            // together; per-item random priorities recreated isolated dots.
            candidate.priority = mix(cluster_random ^ 0xDB4F0B9175AE2165ULL);
            candidates.push_back(candidate);
            cluster_used = true;
        }
        if (cluster_used) ++local.clusters;
    }

    // The spatial lottery makes truncation independent of row traversal and
    // keeps the same world candidates when request bounds overlap.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.priority < b.priority;
    });
    for (const auto& candidate : candidates) {
        if(candidate.driftwood || candidate.dune_grass || candidate.coastal_wrack) {
            RoadRenderMesh prop;
            if(candidate.driftwood) append_coastal_driftwood(prop,candidate.x,candidate.y,candidate.z,candidate.random);
            else if(candidate.coastal_wrack) append_coastal_wrack(prop,candidate.x,candidate.y,candidate.z,candidate.random);
            else append_coastal_grass(prop,candidate.x,candidate.y,candidate.z,
                candidate.height,candidate.radius,candidate.random);
            if(prop.vertices.size()>vertex_budget-std::min(mesh.vertices.size(),vertex_budget)) {
                ++local.budget_rejected;continue;
            }
            // Conform the whole object to edited ground, including branch tips.
            bool supported=true;
            for(auto& v:prop.vertices) {
                const auto surface=terrain.sample_authored_surface(v.position[0],v.position[2]);
                const double ground=terrain.sample_render_height(v.position[0],v.position[2]);
                if(surface.water || ground<=surface.water_surface+.08 ||
                    std::abs(ground-surface.terrain_height)>.6) {supported=false;break;}
                v.position[1]+=static_cast<float>(ground-candidate.y);
            }
            if(!supported) {++local.water_rejected;continue;}
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            mesh.vertices.insert(mesh.vertices.end(),prop.vertices.begin(),prop.vertices.end());
            mesh.structural_values.insert(mesh.structural_values.end(),prop.structural_values.begin(),prop.structural_values.end());
            for(const auto index:prop.indices)mesh.indices.push_back(base+index);
            if(candidate.driftwood)++local.driftwood;
            else if(candidate.coastal_wrack)++local.coastal_wrack;
            else ++local.dune_grass;
            continue;
        }
        const std::size_t vertices = candidate.reed ? riparian_reed_vertices : riparian_stone_vertices;
        if (vertices > vertex_budget - std::min(mesh.vertices.size(), vertex_budget)) {
            ++local.budget_rejected;
            continue;
        }
        if (candidate.reed) {
            append_riparian_reeds(mesh, candidate.x, candidate.y, candidate.z,
                candidate.height, candidate.radius, candidate.random, candidate.variant);
            ++local.reeds;
        } else {
            append_riparian_stone(mesh, candidate.x, candidate.y, candidate.z,
                candidate.random, candidate.variant);
            ++local.stones;
        }
    }
    return finish();
}

} // namespace metroplex::graphics
