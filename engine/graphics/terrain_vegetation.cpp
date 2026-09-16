#include "engine/graphics/terrain_vegetation.h"

#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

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

void vertex(RoadRenderMesh& mesh, double x, double y, double z,
    std::array<float, 4> color) {
    RoadRenderVertex result{};
    result.position[0] = static_cast<float>(x);
    result.position[1] = static_cast<float>(y);
    result.position[2] = static_cast<float>(z);
    std::copy(color.begin(), color.end(), result.color);
    mesh.vertices.push_back(result);
    mesh.structural_values.push_back(254U);
}

void tree(RoadRenderMesh& mesh, double x, double y, double z,
    double scale, std::uint64_t random, terrain::TerrainLandCover cover) {
    constexpr double tau = 6.28318530717958647692;
    const auto trunk_base = static_cast<std::uint32_t>(mesh.vertices.size());
    const std::array<float, 4> trunk{0.20F, 0.13F, 0.075F, 1.0F};
    constexpr std::uint32_t sides = 6U;
    for (std::uint32_t level = 0; level < 2U; ++level) {
        for (std::uint32_t side = 0; side < sides; ++side) {
            const double angle = tau * side / sides;
            const double thickness=scale*(level ? .042 : .10);
            auto bark=trunk;
            const float variation=.76F+static_cast<float>(unit(random^side))* .30F;
            for(unsigned c=0;c<3;++c) bark[c]*=variation;
            vertex(mesh, x + std::cos(angle) * thickness,
                y + level * scale * 1.95, z + std::sin(angle) * thickness, bark);
        }
    }
    for (std::uint32_t side = 0; side < sides; ++side) {
        const auto next = (side + 1U) % sides;
        mesh.indices.insert(mesh.indices.end(), {trunk_base + side,
            trunk_base + sides + side, trunk_base + sides + next,
            trunk_base + side, trunk_base + sides + next, trunk_base + next});
    }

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
    // Several overlapping rounded lobes form an asymmetric broadleaf crown;
    // a single six-sided pointed hull made every tree read as a green crystal.
    const auto species = static_cast<unsigned>((random >> 31U) & 3U);
    // Open branching silhouette: smaller independent leaf clusters leave sky
    // gaps between branches instead of five overlapping balloon-sized masses.
    constexpr unsigned lobes=12U;
    for (unsigned lobe = 0; lobe < lobes; ++lobe) {
        const auto lobe_seed = mix(random ^ (lobe + 1U) * 0x9E3779B97F4A7C15ULL);
        const double tier=static_cast<double>(lobe)/static_cast<double>(lobes-1U);
        const double angle = lobe * 2.39996323 + unit(random) * tau;
        const double spread = scale*(species==2U ? .55*(1-tier) :
            (species==1U ? .31 : .68)*(lobe>=9U ? .46 : 1.0));
        const double cx = x + std::cos(angle) * spread;
        const double cz = z + std::sin(angle) * spread;
        const double cy = y + scale * (species == 2U ? 1.05 + tier * 1.55 :
            (species == 1U ? 1.20 + tier * 1.40 :
            1.42 + tier*.74 + unit(lobe_seed)*.20));
        const double radius = scale * (species == 2U ? .46-tier*.22 :
            (.29 + unit(lobe_seed >> 12U) * .13) * (species == 1U ? .86 : 1.0));
        const double vertical_ratio = species == 3U ? .65 : species == 1U ? 1.25 : .95;
        const auto branch=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned level=0;level<2;++level) for(unsigned side=0;side<4;++side) {
            const double a=tau*side/4,thickness=scale*(level ? .025 : .045);
            vertex(mesh,(level?cx:x)+std::cos(a)*thickness,
                level?cy:y+scale*(1.05+tier*.55),(level?cz:z)+std::sin(a)*thickness,trunk);
        }
        for(unsigned side=0;side<4;++side) {
            const auto next=(side+1)%4;
            mesh.indices.insert(mesh.indices.end(),{branch+side,branch+side+4,branch+next+4,
                branch+side,branch+next+4,branch+next});
        }
        // Open, folded sprays cast matching silhouettes in the depth-only
        // shadow pass, without alpha textures or a larger vertex budget.
        for(unsigned spray=0;spray<8;++spray) {
            const auto seed=mix(lobe_seed^((spray+1U)*0x85ebca6bULL));
            const double azimuth=spray*2.39996323+unit(seed)*.8;
            const double extent=radius*(.60+unit(seed>>22)*.42);
            const double px=cx+std::cos(azimuth)*radius*.54;
            const double pz=cz+std::sin(azimuth)*radius*.54;
            const double py=cy+(unit(seed>>13)-.5)*1.5*radius*vertical_ratio;
            const double ux=std::cos(azimuth),uz=std::sin(azimuth);
            const double vx=-uz,vz=ux,slope=(unit(seed>>35)-.5)*1.2;
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            const std::array<std::array<double,3>,5> shape{{
                {{0,.07,0}},{{-.95,0,0}},{{-.12,0,-.42}},{{1.0,0,0}},{{-.12,0,.42}}}};
            for(const auto& q:shape) {
                auto color=lower;
                const float leaf_tone=static_cast<float>(unit(seed>>8));
                for(unsigned c=0;c<3;++c) color[c]=std::lerp(lower[c],upper[c],leaf_tone);
                vertex(mesh,px+(ux*q[0]+vx*q[2])*extent,
                    py+(q[0]*slope+q[1])*extent,pz+(uz*q[0]+vz*q[2])*extent,color);
                auto& leaf=mesh.vertices.back();
                const double denom=1+std::abs(slope*ux)+std::abs(slope*uz);
                leaf.road_coordinates[0]=static_cast<float>(q[0]);
                leaf.road_coordinates[1]=static_cast<float>(q[2]/.42);
                const auto nu=static_cast<std::uint32_t>(std::clamp(-slope*ux/denom*.5+.5,0.0,1.0)*31+.5);
                const auto nv=static_cast<std::uint32_t>(std::clamp(-slope*uz/denom*.5+.5,0.0,1.0)*31+.5);
                const auto flex=static_cast<std::uint32_t>(std::clamp(
                    (leaf.position[1]-y)/(scale*3.4),0.0,1.0)*255);
                leaf.asset_material=foliage_normal_material_marker | (1U<<26U) |
                    static_cast<std::uint32_t>(random&255U)|(flex<<8U)|(nu<<16U)|(nv<<21U);
            }
            for(unsigned edge=1;edge<=4;++edge) {
                const auto next=edge==4?1:edge+1;
                mesh.indices.insert(mesh.indices.end(),{base,base+edge,base+next,
                    base,base+next,base+edge});
            }
        }
    }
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

RoadRenderMesh build_terrain_vegetation_mesh(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, std::uint64_t seed,
    TerrainVegetationMetrics* output_metrics) {
    TerrainVegetationMetrics local{};
    RoadRenderMesh mesh;
    const bool authored_blueprint = terrain.config().generator_version ==
        terrain::terrain_generator_blueprint_version;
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
