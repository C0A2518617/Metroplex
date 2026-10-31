#include "engine/graphics/near_grass.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/japanese_coast.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t value) noexcept {
    value ^= value >> 30U; value *= 0xBF58476D1CE4E5B9ULL;
    value ^= value >> 27U; value *= 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}
double unit(std::uint64_t value) noexcept {
    return static_cast<double>(mix(value) >> 11U) * (1.0 / 9007199254740992.0);
}
double smooth(double value) noexcept {
    value = std::clamp(value, 0.0, 1.0);
    return value * value * (3.0 - 2.0 * value);
}
struct RoadPiece {
    double ax, az, dx, dz, length2, clearance, half_width;
    double min_x, max_x, min_z, max_z;
    bool first, last;
};
struct Parcel {
    double x, z, half_width, half_depth, cosine, sine;
};
struct Candidate { std::int64_t x, z; double distance2; };

bool valid(const NearGrassRequest& r) noexcept {
    return std::isfinite(r.focus.x) && std::isfinite(r.focus.y) &&
        std::abs(r.focus.x) <= 1.0e9 && std::abs(r.focus.y) <= 1.0e9 &&
        std::isfinite(r.radius) && r.radius > 0.0 && r.radius <= 256.0 &&
        std::isfinite(r.full_density_radius) && r.full_density_radius >= 0.0 &&
        r.full_density_radius < r.radius && std::isfinite(r.cell_size) &&
        r.cell_size >= 0.25 && r.cell_size <= 8.0 &&
        std::isfinite(r.density) && r.density > 0.0 && r.density <= 1.0 &&
        std::isfinite(r.maximum_slope) && r.maximum_slope >= 0.0 &&
        r.maximum_slope <= 1.0 && std::isfinite(r.water_clearance) &&
        r.water_clearance >= 0.0 && std::isfinite(r.road_clearance) &&
        r.road_clearance >= 0.0 && r.road_clearance <= 20.0 &&
        std::isfinite(r.parcel_clearance) && r.parcel_clearance >= 0.0 &&
        r.parcel_clearance <= 20.0;
}

bool wet(const terrain::TerrainHeightfield& terrain, double x, double z,
    double y, double clearance) {
    const auto authored = terrain.sample_authored_surface(x, z);
    if (authored.available) {
        if (authored.water || authored.land_cover == terrain::TerrainLandCover::Water ||
            authored.land_cover == terrain::TerrainLandCover::Wetland) return true;
        // Authored river/lake datums are local; the legacy global sea level
        // must not flood dry terrain far from the actual waterway.
        return authored.water_kind != terrain::TerrainWaterKind::None &&
            y <= authored.water_surface + clearance;
    }
    return terrain::terrain_has_standing_water(terrain.config().fixture) &&
        y <= terrain.config().water_level + clearance;
}

void blade(RoadRenderMesh& mesh, terrain::TerrainHeightfield::RenderSampler& sampler,
    const NearGrassTuft& tuft, unsigned index, double slope_x, double slope_z) {
    constexpr double tau = 6.28318530717958647692;
    const auto random = mix(tuft.stable_id + static_cast<std::uint64_t>(index) * 101U);
    const double angle = tuft.yaw + static_cast<double>(index) * 1.11 + unit(random) * 0.7;
    const double cosine = std::cos(angle), sine = std::sin(angle);
    const double root_angle = unit(random + 11U) * tau;
    const double root_distance = unit(random + 12U) * 0.11;
    const double root_x = tuft.x + std::cos(root_angle) * root_distance;
    const double root_z = tuft.z + std::sin(root_angle) * root_distance;
    const double half_width = tuft.width * (0.70 + unit(random + 13U) * .35) * .5;
    const double height = tuft.height * (.64 + unit(random + 14U) * .36) * tuft.fade;
    const double lean = height * (.18 + unit(random + 15U) * .22);
    const double root_y = sampler.sample(root_x, root_z);
    const std::array<std::array<double,3U>,3U> points{{
        {{root_x - cosine * half_width,
            sampler.sample(root_x - cosine * half_width, root_z - sine * half_width) - .012,
            root_z - sine * half_width}},
        {{root_x + cosine * half_width,
            sampler.sample(root_x + cosine * half_width, root_z + sine * half_width) - .012,
            root_z + sine * half_width}},
        {{root_x + sine * lean - slope_x * height * .25,
            root_y + height, root_z - cosine * lean - slope_z * height * .25}}}};
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    // An upward-biased normal provides soft foliage light on either winding.
    // The existing foliage material also supplies a restrained tip-only sway.
    const double nx = -slope_x + sine * .25, nz = -slope_z - cosine * .25;
    const double denominator = std::abs(nx) + 1.0 + std::abs(nz);
    const float shade = static_cast<float>(unit(random + 18U));
    for (unsigned p = 0U; p < points.size(); ++p) {
        RoadRenderVertex vertex{};
        for (unsigned axis = 0U; axis < 3U; ++axis)
            vertex.position[axis] = static_cast<float>(points[p][axis]);
        const float light = p == 2U ? 1.13F : .78F;
        vertex.color[0] = (.19F + shade * .055F) * light;
        vertex.color[1] = (.29F + shade * .085F) * light;
        vertex.color[2] = (.075F + shade * .030F) * light;
        vertex.color[3] = 1.0F;
        vertex.road_coordinates[0] = static_cast<float>(nx / denominator);
        vertex.road_coordinates[1] = static_cast<float>(nz / denominator);
        vertex.asset_material = near_grass_material_marker |
            static_cast<std::uint32_t>(random & 255U) | (p == 2U ? 255U << 8U : 0U);
        vertex.road_flags = std::bit_cast<std::uint32_t>(static_cast<float>(
            p == 2U ? root_y : points[p][1]+.012));
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(254U);
    }
    mesh.indices.insert(mesh.indices.end(), {first, first+1U, first+2U,
        first+2U, first+1U, first});
}

} // namespace

NearGrassResult build_near_grass(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::span<const building::ParcelFootprint> occupied_parcels,
    std::uint64_t seed, const NearGrassRequest& request, NearGrassMetrics* metrics) {
    NearGrassResult result;
    NearGrassMetrics local{};
    const auto finish = [&] {
        local.tufts = result.tufts.size();
        if (metrics) *metrics = local;
    };
    const auto tuft_budget = std::min({request.maximum_tufts, near_grass_hard_tuft_budget,
        std::min(request.maximum_vertices, near_grass_hard_vertex_budget) /
            near_grass_vertices_per_tuft});
    const auto candidate_budget = std::min(request.maximum_candidates, near_grass_hard_candidate_budget);
    if (!valid(request) || tuft_budget == 0U || candidate_budget == 0U) {
        finish(); return result;
    }
    constexpr double tuft_radius = .20;
    std::vector<RoadPiece> road_pieces;
    const double road_query = request.radius + 128.0 + request.road_clearance;
    for (const auto id : roads.segments_in_bounds(
            {request.focus.x-road_query,request.focus.y-road_query},
            {request.focus.x+road_query,request.focus.y+road_query})) {
        const auto* road = roads.find_segment(id);
        if (!road) continue;
        const auto* from = roads.find_node(road->from_node);
        const auto* to = roads.find_node(road->to_node);
        if (!from || !to) continue;
        double half_width = transport::road_corridor_type(road->profile).total_width * .5;
        if (request.road_half_width) {
            const double custom = request.road_half_width(id);
            if (std::isfinite(custom) && custom > 0.0 && custom <= 128.0) half_width = custom;
        }
        const double clearance = half_width + request.road_clearance + tuft_radius;
        const auto line = transport::segment_centerline(*road, from->position, to->position);
        for (std::size_t i = 1U; i < line.size(); ++i) {
            const auto& a = line[i-1U]; const auto& b = line[i];
            road_pieces.push_back({a.x,a.y,b.x-a.x,b.y-a.y,
                (b.x-a.x)*(b.x-a.x)+(b.y-a.y)*(b.y-a.y),clearance,half_width,
                std::min(a.x,b.x)-clearance,std::max(a.x,b.x)+clearance,
                std::min(a.y,b.y)-clearance,std::max(a.y,b.y)+clearance,
                i==1U,i+1U==line.size()});
        }
    }
    std::vector<Parcel> parcels;
    for (const auto& p : occupied_parcels) {
        if (!std::isfinite(p.center_x) || !std::isfinite(p.center_z) ||
            !std::isfinite(p.width) || !std::isfinite(p.depth) ||
            !std::isfinite(p.rotation) || p.width <= 0.0 || p.depth <= 0.0) continue;
        const double margin = request.parcel_clearance + tuft_radius;
        if (std::hypot(p.center_x-request.focus.x,p.center_z-request.focus.y) >
                request.radius + std::hypot(p.width*.5,p.depth*.5) + margin) continue;
        parcels.push_back({p.center_x,p.center_z,p.width*.5+margin,p.depth*.5+margin,
            std::cos(p.rotation),std::sin(p.rotation)});
    }
    const auto center_x = static_cast<std::int64_t>(std::floor(request.focus.x/request.cell_size));
    const auto center_z = static_cast<std::int64_t>(std::floor(request.focus.y/request.cell_size));
    const auto ring_count = static_cast<std::int64_t>(std::ceil(request.radius/request.cell_size))+1;
    std::vector<Candidate> candidates;
    candidates.reserve(candidate_budget);
    std::size_t scanned = 0U;
    const auto candidate = [&](std::int64_t ix,std::int64_t iz) {
        if (scanned >= candidate_budget) { local.budget_limited = true; return; }
        ++scanned;
        const double x = (static_cast<double>(ix)+.5)*request.cell_size-request.focus.x;
        const double z = (static_cast<double>(iz)+.5)*request.cell_size-request.focus.y;
        if (x*x+z*z <= (request.radius+request.cell_size)*(request.radius+request.cell_size))
            candidates.push_back({ix,iz,x*x+z*z});
    };
    // Traverse nearby square rings first, so an excessive caller radius/density
    // still spends its fixed work budget near the camera rather than one edge.
    candidate(center_x,center_z);
    for (std::int64_t ring = 1; ring <= ring_count && scanned < candidate_budget; ++ring) {
        for (std::int64_t d = -ring; d <= ring && scanned < candidate_budget; ++d) {
            candidate(center_x+d,center_z-ring); candidate(center_x+d,center_z+ring);
        }
        for (std::int64_t d = -ring+1; d < ring && scanned < candidate_budget; ++d) {
            candidate(center_x-ring,center_z+d); candidate(center_x+ring,center_z+d);
        }
    }
    if (scanned >= candidate_budget &&
        (2*ring_count+1)*(2*ring_count+1) > static_cast<std::int64_t>(candidate_budget))
        local.budget_limited = true;
    std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b) {
        if (a.distance2 != b.distance2) return a.distance2 < b.distance2;
        return std::pair{a.z,a.x} < std::pair{b.z,b.x};
    });
    result.tufts.reserve(tuft_budget);
    result.mesh.vertices.reserve(tuft_budget*near_grass_vertices_per_tuft);
    result.mesh.structural_values.reserve(tuft_budget*near_grass_vertices_per_tuft);
    result.mesh.indices.reserve(tuft_budget*24U);
    terrain::TerrainHeightfield::RenderSampler sampler(terrain);
    for (const auto& c : candidates) {
        ++local.candidates;
        if (result.tufts.size() >= tuft_budget) { local.budget_limited = true; break; }
        const auto stable = mix(seed ^ mix(static_cast<std::uint64_t>(c.x)) ^
            (mix(static_cast<std::uint64_t>(c.z)) * 0xD1B54A32D192ED03ULL));
        if (unit(stable) > request.density) continue;
        const double x = (static_cast<double>(c.x)+.12+unit(stable+1U)*.76)*request.cell_size;
        const double z = (static_cast<double>(c.z)+.12+unit(stable+2U)*.76)*request.cell_size;
        const double distance = std::hypot(x-request.focus.x,z-request.focus.y);
        if (distance >= request.radius) continue;
        const double fade = 1.0-smooth((distance-request.full_density_radius)/
            (request.radius-request.full_density_radius));
        if (fade < .008) continue;
        if (request.additional_exclusion && request.additional_exclusion(x,z)) {
            ++local.additional_rejected; continue;
        }
        bool blocked = false;
        for (const auto& p : parcels) {
            const double dx = x-p.x, dz = z-p.z;
            if (std::abs(dx*p.cosine+dz*p.sine) <= p.half_width &&
                std::abs(-dx*p.sine+dz*p.cosine) <= p.half_depth) { blocked = true; break; }
        }
        if (blocked) { ++local.parcel_rejected; continue; }
        bool edge = false;
        for (const auto& r : road_pieces) {
            if (x<r.min_x || x>r.max_x || z<r.min_z || z>r.max_z) continue;
            const double t = r.length2 > 1.0e-12 ? std::clamp(
                ((x-r.ax)*r.dx+(z-r.az)*r.dz)/r.length2,0.0,1.0) : 0.0;
            const double distance_to_road=std::hypot(x-r.ax-r.dx*t,z-r.az-r.dz*t);
            if (distance_to_road <= r.clearance) {
                // Keep every blade outside the full corridor and leave junction
                // mouths clear. Independent road checks also reject crossings.
                const double piece_length=std::sqrt(r.length2);
                const bool junction=(r.first && t*piece_length<=r.half_width+2.0) ||
                    (r.last && (1.0-t)*piece_length<=r.half_width+2.0);
                if(request.edge_weeds && distance_to_road>r.half_width+.21 &&
                    distance_to_road<r.half_width+.48 && !junction &&
                    unit(stable+71U)<.32) edge=true;
                else { blocked = true; break; }
            }
        }
        if (blocked) { ++local.road_rejected; continue; }
        const double y = sampler.sample(x,z);
        if (!std::isfinite(y)) { ++local.terrain_rejected; continue; }
        if (wet(terrain,x,z,y,request.water_clearance)) { ++local.water_rejected; continue; }
        const auto authored = terrain.sample_authored_surface(x,z);
        if(authored.available && authored.water_kind==terrain::TerrainWaterKind::Ocean) {
            const double beach=terrain.config().generator_version==terrain::terrain_generator_japanese_coast_version ?
                terrain::japanese_coast_beach_width(terrain.config().seed,z) : 70.0;
            if(authored.river_bank_distance<beach+35.0) {++local.terrain_rejected;continue;}
        }
        if (authored.available && authored.land_cover == terrain::TerrainLandCover::Rock) {
            ++local.terrain_rejected; continue;
        }
        constexpr double gradient_step = .35;
        const double dx = (sampler.sample(x+gradient_step,z)-sampler.sample(x-gradient_step,z))/(2*gradient_step);
        const double dz = (sampler.sample(x,z+gradient_step)-sampler.sample(x,z-gradient_step))/(2*gradient_step);
        if (!std::isfinite(dx) || !std::isfinite(dz) || std::hypot(dx,dz)>request.maximum_slope) {
            ++local.slope_rejected; continue;
        }
        // A tuft has finite width. Keep its roots clear of a wet shoreline,
        // including legacy flat/coastal terrain whose semantic data is absent.
        for (const auto& offset : std::array<std::array<double,2U>,4U>{{
                {{tuft_radius,0.0}},{{-tuft_radius,0.0}},{{0.0,tuft_radius}},{{0.0,-tuft_radius}}}}) {
            const double px=x+offset[0],pz=z+offset[1];
            if (wet(terrain,px,pz,sampler.sample(px,pz),request.water_clearance)) {
                blocked=true; break;
            }
        }
        if (blocked) { ++local.water_rejected; continue; }
        NearGrassTuft tuft{x,y,z,.16+unit(stable+3U)*.18,.065+unit(stable+4U)*.045,
            unit(stable+5U)*6.28318530717958647692,fade,stable};
        if(edge) {tuft.height*=.58;tuft.width*=.65;++local.edge_tufts;}
        result.tufts.push_back(tuft);
        for (unsigned b = 0U; b < 4U; ++b) blade(result.mesh,sampler,tuft,b,dx,dz);
    }
    finish();
    return result;
}

} // namespace metroplex::graphics
