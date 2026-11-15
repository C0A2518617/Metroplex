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
struct SeamPiece {
    double ax, az, dx, dz, offset, elevation;
    std::uint64_t id;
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
    const double root_distance = unit(random + 12U) * (tuft.crevice ? .025 : .11);
    const double root_x = tuft.x + std::cos(root_angle) * root_distance;
    const double root_z = tuft.z + std::sin(root_angle) * root_distance;
    const double half_width = tuft.width * (0.70 + unit(random + 13U) * .35) * .5;
    const double height = tuft.height * (.64 + unit(random + 14U) * .36) * tuft.fade;
    const double lean = height * (.18 + unit(random + 15U) * .22);
    const double lift = tuft.y - sampler.sample(tuft.x, tuft.z);
    const double root_y = sampler.sample(root_x, root_z) + lift;
    const std::array<std::array<double,3U>,3U> points{{
        {{root_x - cosine * half_width,
            sampler.sample(root_x - cosine * half_width, root_z - sine * half_width) + lift - .012,
            root_z - sine * half_width}},
        {{root_x + cosine * half_width,
            sampler.sample(root_x + cosine * half_width, root_z + sine * half_width) + lift - .012,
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
        if (tuft.crevice) {
            const float dry = static_cast<float>(tuft.dryness);
            vertex.color[0] = (.23F + shade * .07F + dry * .16F) * light;
            vertex.color[1] = (.34F + shade * .08F - dry * .04F) * light;
            vertex.color[2] = (.075F + shade * .025F + dry * .075F) * light;
        }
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

std::vector<NearGrassSeam> near_grass_road_seams(const corridor::RuntimeCorridorType& runtime) {
    std::vector<NearGrassSeam> result;
    for (const auto& band : runtime.bands) {
        if (band.type != corridor::CorridorElementType::Sidewalk) continue;
        const bool left=std::abs(band.minimum_offset+runtime.left_extent)<.001;
        const bool right=std::abs(band.maximum_offset-runtime.right_extent)<.001;
        if (!left && !right) continue;
        const double curb=left ? band.maximum_offset : band.minimum_offset;
        const double sign=left ? -1. : 1.;
        // Short tufts at the foot of the raised curb and the covered drain's
        // inner joint, leaving the sidewalk and vehicle lanes clear.
        result.push_back({curb-sign*.07,road_surface_render_offset+.006});
        result.push_back({curb-sign*.30,road_surface_render_offset+road_covered_gutter_render_offset});
    }
    return result;
}

void append_near_grass_roadside_roots(NearGrassRequest& request, const RoadRenderMesh& mesh) {
    const auto shaft=[](const RoadRenderVertex& v) {
        return (v.road_flags & RoadRenderRoadsideProp)!=0U &&
            ((v.road_flags>>road_render_element_shift)&255U)==
                static_cast<std::uint32_t>(corridor::CorridorElementType::Separator);
    };
    const auto guardrail_post=[](const RoadRenderVertex& v) {
        return (v.road_flags & RoadRenderGuardrail)!=0U &&
            ((v.road_flags>>road_render_element_shift)&255U)==road_render_guardrail_root_element;
    };
    constexpr std::size_t post_vertices=8U;
    for (std::size_t i=0;i<mesh.vertices.size();) {
        if (guardrail_post(mesh.vertices[i]) && mesh.vertices.size()-i>=post_vertices &&
            std::all_of(mesh.vertices.data()+i,mesh.vertices.data()+i+post_vertices,guardrail_post)) {
            const auto& a=mesh.vertices[i];
            const auto& b=mesh.vertices[i+2U];
            const double x=(double(a.position[0])+double(b.position[0]))*.5;
            const double z=(double(a.position[2])+double(b.position[2]))*.5;
            if (std::hypot(x-request.focus.x,z-request.focus.y)<=request.crevice_radius+.5)
                request.guardrail_roots.push_back({x,z,a.road_coordinates[0],a.road_coordinates[1]});
            i+=post_vertices;
            continue;
        }
        if (!shaft(mesh.vertices[i])) { ++i; continue; }
        auto minimum=std::array{double(mesh.vertices[i].position[0]),double(mesh.vertices[i].position[1]),double(mesh.vertices[i].position[2])};
        auto maximum=minimum;
        do {
            for (unsigned a=0;a<3;++a) {
                minimum[a]=std::min(minimum[a],double(mesh.vertices[i].position[a]));
                maximum[a]=std::max(maximum[a],double(mesh.vertices[i].position[a]));
            }
            ++i;
        } while (i<mesh.vertices.size() && shaft(mesh.vertices[i]));
        if (maximum[1]-minimum[1]<5. || maximum[0]-minimum[0]>.6 || maximum[2]-minimum[2]>.6) continue;
        const double x=(minimum[0]+maximum[0])*.5,z=(minimum[2]+maximum[2])*.5;
        if (std::hypot(x-request.focus.x,z-request.focus.y)>request.crevice_radius+.5) continue;
        if (std::any_of(request.pole_roots.begin(),request.pole_roots.end(),[&](const auto& p) {
            return std::hypot(p.x-x,p.z-z)<.05;
        })) continue;
        request.pole_roots.push_back({x,z,minimum[1],std::max(maximum[0]-minimum[0],maximum[2]-minimum[2])*.5});
    }
}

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
    const auto grid_budget = request.crevice_weeds ? candidate_budget-candidate_budget/4U : candidate_budget;
    if (!valid(request) || tuft_budget == 0U || candidate_budget == 0U) {
        finish(); return result;
    }
    constexpr double tuft_radius = .20;
    std::vector<RoadPiece> road_pieces;
    std::vector<SeamPiece> seam_pieces;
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
        // Fixed/grade-separated alignments can be bridges or tunnels. Keep
        // their normal exclusion but never invent terrain-rooted curb weeds.
        const bool ground_road=road->grade==transport::RoadGrade::AtGrade &&
            road->elevation_mode==transport::RoadElevationMode::FollowTerrain;
        const auto seams = request.crevice_weeds && ground_road ?
            (request.road_seams ? request.road_seams(id) :
                near_grass_road_seams(transport::road_corridor_type(road->profile))) :
            std::vector<NearGrassSeam>{};
        for (std::size_t i = 1U; i < line.size(); ++i) {
            const auto& a = line[i-1U]; const auto& b = line[i];
            road_pieces.push_back({a.x,a.y,b.x-a.x,b.y-a.y,
                (b.x-a.x)*(b.x-a.x)+(b.y-a.y)*(b.y-a.y),clearance,half_width,
                std::min(a.x,b.x)-clearance,std::max(a.x,b.x)+clearance,
                std::min(a.y,b.y)-clearance,std::max(a.y,b.y)+clearance,
                i==1U,i+1U==line.size()});
            for (std::size_t s = 0; s < seams.size(); ++s) {
                if (!std::isfinite(seams[s].offset) || std::abs(seams[s].offset) > half_width + .25 ||
                    !std::isfinite(seams[s].elevation_offset)) continue;
                seam_pieces.push_back({a.x,a.y,b.x-a.x,b.y-a.y,seams[s].offset,
                    seams[s].elevation_offset,mix(id ^ (i*131U+s)*0x9e3779b97f4a7c15ULL)});
            }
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
        if (scanned >= grid_budget) { local.budget_limited = true; return; }
        ++scanned;
        const double x = (static_cast<double>(ix)+.5)*request.cell_size-request.focus.x;
        const double z = (static_cast<double>(iz)+.5)*request.cell_size-request.focus.y;
        if (x*x+z*z <= (request.radius+request.cell_size)*(request.radius+request.cell_size))
            candidates.push_back({ix,iz,x*x+z*z});
    };
    // Traverse nearby square rings first, so an excessive caller radius/density
    // still spends its fixed work budget near the camera rather than one edge.
    candidate(center_x,center_z);
    for (std::int64_t ring = 1; ring <= ring_count && scanned < grid_budget; ++ring) {
        for (std::int64_t d = -ring; d <= ring && scanned < grid_budget; ++d) {
            candidate(center_x+d,center_z-ring); candidate(center_x+d,center_z+ring);
        }
        for (std::int64_t d = -ring+1; d < ring && scanned < grid_budget; ++d) {
            candidate(center_x-ring,center_z+d); candidate(center_x+ring,center_z+d);
        }
    }
    if (scanned >= grid_budget &&
        (2*ring_count+1)*(2*ring_count+1) > static_cast<std::int64_t>(grid_budget))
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
    // Generate narrow structural seams separately from the metre field grid.
    // A 25 cm band would otherwise be undersampled and move with density.
    const std::size_t crevice_budget = request.crevice_weeds ? tuft_budget / 4U : 0U;
    const std::size_t crevice_work = request.crevice_weeds ? candidate_budget / 4U : 0U;
    const auto crevice_available=[&] {
        return local.candidates<crevice_work && result.tufts.size()<crevice_budget;
    };
    const double crevice_radius = std::isfinite(request.crevice_radius) ?
        std::clamp(request.crevice_radius, 0.0, 60.0) : 0.0;
    const auto in_footprint = [](const building::ParcelFootprint& p, double x, double z, double margin) {
        const double dx=x-p.center_x, dz=z-p.center_z;
        return std::abs(dx*std::cos(p.rotation)+dz*std::sin(p.rotation)) <= p.width*.5+margin &&
            std::abs(-dx*std::sin(p.rotation)+dz*std::cos(p.rotation)) <= p.depth*.5+margin;
    };
    const auto propose = [&](double x, double z, double elevation, std::uint64_t id,
        double density, std::uint8_t band, const NearGrassSite* owner, bool lot, bool curb) {
        if (!crevice_available()) return;
        if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(elevation) ||
            std::abs(x)>1.0e9 || std::abs(z)>1.0e9) return;
        const double distance=std::hypot(x-request.focus.x,z-request.focus.y);
        if (distance >= crevice_radius || distance >= request.radius) return;
        ++local.candidates;
        const auto stable=mix(seed ^ id ^ 0x43524556494345ULL);
        if (unit(stable) > density) return;
        if (request.crevice_exclusion && request.crevice_exclusion(x,z)) {
            ++local.additional_rejected; return;
        }
        // Public reservations always win; private paving is bypassed only by
        // a named wall/curb seam or the abandoned lot's explicit open ground.
        if (!owner && !curb && request.additional_exclusion && request.additional_exclusion(x,z)) return;
        for (const auto& p : occupied_parcels) {
            if (!in_footprint(p,x,z,request.parcel_clearance+.07)) continue;
            const bool own_lot=owner && std::abs(p.center_x-owner->lot.center_x)<.001 &&
                std::abs(p.center_z-owner->lot.center_z)<.001 &&
                std::abs(p.width-owner->lot.width)<.001 && std::abs(p.depth-owner->lot.depth)<.001 &&
                std::abs(p.rotation-owner->lot.rotation)<.001;
            if (!own_lot && !curb) { ++local.parcel_rejected; return; }
            // A curb seam may touch a lot, but never its actual building body.
            if (curb && !in_footprint(p,x,z,-.12)) continue;
            if (curb) { ++local.parcel_rejected; return; }
        }
        for (const auto& site : request.sites)
            if (in_footprint(site.body,x,z,.065)) { ++local.parcel_rejected; return; }
        for (const auto& r : road_pieces) {
            const double t=r.length2>1e-12 ? std::clamp(((x-r.ax)*r.dx+(z-r.az)*r.dz)/r.length2,0.,1.) : 0.;
            const double d=std::hypot(x-r.ax-r.dx*t,z-r.az-r.dz*t);
            if (d < r.half_width+.07 && !curb) { ++local.road_rejected; return; }
            if (curb && d < r.half_width+.07 &&
                ((r.first && t*std::sqrt(r.length2)<r.half_width+2.) ||
                 (r.last && (1-t)*std::sqrt(r.length2)<r.half_width+2.))) return;
        }
        const double y=sampler.sample(x,z);
        if (!std::isfinite(y) || !std::isfinite(elevation)) { ++local.terrain_rejected; return; }
        if (!owner && elevation>y+.5) { ++local.terrain_rejected; return; }
        if (wet(terrain,x,z,y,request.water_clearance)) { ++local.water_rejected; return; }
        for (const auto& offset : std::array<std::array<double,2>,4>{{
                {{.07,0}},{{-.07,0}},{{0,.07}},{{0,-.07}}}}) {
            const double px=x+offset[0],pz=z+offset[1];
            if (wet(terrain,px,pz,sampler.sample(px,pz),request.water_clearance)) {
                ++local.water_rejected; return;
            }
        }
        constexpr double step=.20;
        const double dx=(sampler.sample(x+step,z)-sampler.sample(x-step,z))/(2*step);
        const double dz=(sampler.sample(x,z+step)-sampler.sample(x,z-step))/(2*step);
        if (!std::isfinite(dx+dz) || std::hypot(dx,dz)>request.maximum_slope) {
            ++local.slope_rejected; return;
        }
        const double fade=1-smooth((distance-std::min(40.,crevice_radius*.65))/
            std::max(1.,crevice_radius-std::min(40.,crevice_radius*.65)));
        if (fade<.008) return;
        const bool tall=band>=3U && unit(stable+41U)<.27;
        // A foundation's bottom is not the exterior ground plane. Private
        // paving sits just above render terrain; do not lift wall weeds onto
        // a hillside building's elevated foundation with its physical bounds.
        const double root=owner ? y+(request.additional_exclusion &&
            request.additional_exclusion(x,z) ? .10 : 0.) : std::max(y,elevation);
        NearGrassTuft tuft{x,root,z,tall ? .35+unit(stable+3U)*.25 :
            .05+unit(stable+3U)*.20,.025+unit(stable+4U)*.030,
            unit(stable+5U)*6.28318530717958647692,fade,stable,unit(stable+6U),true};
        result.tufts.push_back(tuft);
        ++local.crevice_tufts;
        if (lot) ++local.lot_tufts;
        for (unsigned b=0;b<4U;++b) blade(result.mesh,sampler,tuft,b,dx,dz);
    };
    if (request.crevice_weeds) {
        std::vector<const NearGrassSite*> nearest_sites;
        for (const auto& site : request.sites) {
            const auto& p=site.body;
            if (!std::isfinite(p.center_x+p.center_z+p.width+p.depth+p.rotation) ||
                p.width<=0 || p.depth<=0 || !std::isfinite(site.elevation)) continue;
            nearest_sites.push_back(&site);
        }
        std::sort(nearest_sites.begin(),nearest_sites.end(),[&](const auto* a,const auto* b) {
            const double da=std::hypot(a->body.center_x-request.focus.x,a->body.center_z-request.focus.y);
            const double db=std::hypot(b->body.center_x-request.focus.x,b->body.center_z-request.focus.y);
            return da==db ? a->stable_id<b->stable_id : da<db;
        });
        for (const auto* pointer : nearest_sites) {
            if (!crevice_available()) break;
            const auto& site=*pointer;
            const auto& body=site.body;
            if (!std::isfinite(body.width+body.depth+body.rotation+body.center_x+body.center_z) ||
                body.width<=0 || body.depth<=0) continue;
            const auto band=std::min<std::uint8_t>(site.condition_band,3U);
            const double density=std::array{.16,.29,.58,.76}[band];
            const auto point = [&](const building::ParcelFootprint& p,double u,double v,std::uint64_t id,
                double chance,bool lot) {
                propose(p.center_x+std::cos(p.rotation)*u-std::sin(p.rotation)*v,
                    p.center_z+std::sin(p.rotation)*u+std::cos(p.rotation)*v,
                    site.elevation,id,chance,band,&site,lot,false);
            };
            for (unsigned perimeter=0;perimeter<2;++perimeter) {
                const auto& p=perimeter==0 ? body : site.lot;
                if (!std::isfinite(p.width+p.depth+p.rotation+p.center_x+p.center_z) || p.width<=0 || p.depth<=0) continue;
                for (unsigned side=0;side<4;++side) {
                    const double length=side<2 ? p.width : p.depth;
                    const auto count=static_cast<unsigned>(std::clamp(std::ceil(length/.42),1.,512.));
                    for (unsigned i=0;i<count && crevice_available();++i) {
                        const auto id=mix(site.stable_id ^ (perimeter*4099U+side*521U+i));
                        const double along=((i+.2+unit(id)*.6)/count-.5)*length;
                        // Exterior wall band .10..20 m; boundary just inside
                        // the private lot. Keep the central front doorway clear.
                        const double offset=perimeter==0 ? .11+unit(id+1)*.08 : -.14;
                        if (side==0 && std::abs(along)<1.4) continue;
                        const double chance=density*(side==0 ? .25 : 1.)*(perimeter==1 ? .70 : 1.);
                        const double u=side<2 ? along : (side==2 ? -1. : 1.)*(p.width*.5+offset);
                        const double v=side>=2 ? along : (side==0 ? 1. : -1.)*(p.depth*.5+offset);
                        point(p,u,v,id,chance,false);
                    }
                }
            }
            if (band>=2U && std::isfinite(site.lot.width+site.lot.depth) &&
                site.lot.width>0 && site.lot.depth>0) {
                const auto nx=static_cast<unsigned>(std::clamp(std::ceil(site.lot.width/.85),1.,256.));
                const auto nz=static_cast<unsigned>(std::clamp(std::ceil(site.lot.depth/.85),1.,256.));
                for (unsigned iz=0;iz<nz && crevice_available();++iz)
                    for (unsigned ix=0;ix<nx && crevice_available();++ix) {
                        const auto id=mix(site.stable_id ^ (0x4C4F54ULL+iz*257U+ix));
                        const double u=((ix+.15+unit(id)*.7)/nx-.5)*site.lot.width;
                        const double v=((iz+.15+unit(id+1)*.7)/nz-.5)*site.lot.depth;
                        if (v>site.lot.depth*.5-1.8 && std::abs(u)<1.4) continue;
                        point(site.lot,u,v,id,band==2U ? .22 : .43,true);
                    }
            }
        }
        for (const auto& seam : seam_pieces) {
            if (!crevice_available()) break;
            const double length=std::hypot(seam.dx,seam.dz);
            if (length<.1) continue;
            const auto count=static_cast<unsigned>(std::clamp(std::ceil(length/.55),1.,4096.));
            for (unsigned i=0;i<count && crevice_available();++i) {
                const auto id=mix(seam.id ^ i);
                const double t=(i+.15+unit(id)*.7)/count;
                const double offset=seam.offset+(unit(id+1)-.5)*.06;
                const double x=seam.ax+seam.dx*t-seam.dz/length*offset;
                const double z=seam.az+seam.dz*t+seam.dx/length*offset;
                propose(x,z,sampler.sample(x,z)+seam.elevation,id,.19,0U,nullptr,false,true);
            }
        }
        for (const auto& pole : request.pole_roots) for (unsigned i=0;i<7U;++i) {
            if (!crevice_available()) break;
            const auto id=mix(std::bit_cast<std::uint64_t>(pole.x) ^ mix(std::bit_cast<std::uint64_t>(pole.z)) ^ i);
            const double angle=(i+unit(id))*(6.28318530717958647692/7.);
            propose(pole.x+std::cos(angle)*(pole.radius+.08),pole.z+std::sin(angle)*(pole.radius+.08),
                pole.elevation,id,.37,0U,nullptr,false,true);
        }
        for (const auto& post : request.guardrail_roots) {
            if (!crevice_available()) break;
            const auto stable=mix(std::bit_cast<std::uint64_t>(post.x) ^
                mix(std::bit_cast<std::uint64_t>(post.z)) ^ 0x4755415244524149ULL);
            for (unsigned i=0;i<3U && crevice_available();++i) {
                const auto id=mix(stable ^ i);
                const double outward=.32+unit(id)*.13;
                const double along=(i+unit(id+1U)-1.5)*.19;
                const double x=post.x+outward*post.outward_x-along*post.outward_z;
                const double z=post.z+outward*post.outward_z+along*post.outward_x;
                propose(x,z,sampler.sample(x,z),id,.40,0U,nullptr,false,false);
            }
        }
    }
    const auto field_work=candidate_budget-local.candidates;
    std::size_t field_candidates=0U;
    for (const auto& c : candidates) {
        if (field_candidates++ >= field_work) { local.budget_limited=true; break; }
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
            const double beach=terrain::terrain_generator_is_japanese_coast(terrain.config().generator_version) ?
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
