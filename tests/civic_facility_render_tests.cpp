#include "engine/graphics/civic_facility_render.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/terrain/terrain_heightfield.h"
#include "shaders/vehicle_material.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <set>
#include <string_view>

namespace {

bool require(bool condition, std::string_view message) {
    if (!condition) std::cerr << "civic facility render test failed: " << message << '\n';
    return condition;
}

// Hold the facility body to its original reviewed budget; reserve only the
// exact replacement cost of the fixed, separately validated planted trees.

std::size_t masked_leaf_vertices(const metroplex::graphics::RoadRenderMesh& mesh) {
    std::size_t count=0;
    for(const auto& vertex:mesh.vertices) {
        if((vertex.asset_material&0x0c000000U)!=0x0c000000U) continue;
        if(vertex.road_profile!=0U || vertex.road_flags!=0U ||
            std::abs(vertex.road_coordinates[0])!=1.0F ||
            std::abs(vertex.road_coordinates[1])!=1.0F) return 0;
        ++count;
    }
    return count;
}

bool grass_ground_uses_meadow(const metroplex::graphics::RoadRenderMesh& mesh,
    const std::array<float,3U>& grass, std::size_t minimum_vertices) {
    std::size_t matches=0U;
    constexpr std::uint32_t ground_and_texture=0x40000000U|0x7fU;
    constexpr std::uint32_t meadow=0x40000000U|41U;
    for(const auto& vertex:mesh.vertices) {
        if(std::abs(vertex.color[0]-grass[0])>1.0e-6F ||
            std::abs(vertex.color[1]-grass[1])>1.0e-6F ||
            std::abs(vertex.color[2]-grass[2])>1.0e-6F) continue;
        ++matches;
        if((vertex.asset_material&ground_and_texture)!=meadow) return false;
    }
    return matches>=minimum_vertices;
}

bool equal_mesh(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t index = 0U; index < left.vertices.size(); ++index) {
        const auto& a = left.vertices[index];
        const auto& b = right.vertices[index];
        for (std::size_t component = 0U; component < 3U; ++component)
            if (a.position[component] != b.position[component]) return false;
        for (std::size_t component = 0U; component < 4U; ++component)
            if (a.color[component] != b.color[component]) return false;
        for (std::size_t component = 0U; component < 2U; ++component)
            if (a.road_coordinates[component] != b.road_coordinates[component]) return false;
        if (a.road_profile != b.road_profile || a.road_flags != b.road_flags ||
            a.asset_material != b.asset_material) return false;
    }
    return true;
}

void install_planar_slope(metroplex::terrain::TerrainHeightfield& terrain,
    double slope_x, double slope_z, double offset) {
    auto& page = terrain.ensure_resident({0, 0});
    for (std::uint32_t zi = 0U; zi < page.resolution; ++zi) {
        for (std::uint32_t xi = 0U; xi < page.resolution; ++xi) {
            const double world_x = static_cast<double>(xi) * page.sample_spacing;
            const double world_z = static_cast<double>(zi) * page.sample_spacing;
            page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] =
                static_cast<float>(offset + slope_x * world_x + slope_z * world_z);
        }
    }
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

void set_lattice_height(metroplex::terrain::TerrainHeightfield& terrain,
    double world_x, double world_z, float height) {
    const auto coord = terrain.page_coord(world_x, world_z);
    auto& page = terrain.ensure_resident(coord);
    const double extent = static_cast<double>(page.resolution - 1U) *
        page.sample_spacing;
    const double origin_x = static_cast<double>(coord.x) * extent;
    const double origin_z = static_cast<double>(coord.z) * extent;
    const auto xi = static_cast<std::uint32_t>(std::llround(
        (world_x - origin_x) / page.sample_spacing));
    const auto zi = static_cast<std::uint32_t>(std::llround(
        (world_z - origin_z) / page.sample_spacing));
    if (xi >= page.resolution || zi >= page.resolution) return;
    page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] = height;
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

std::pair<double, double> terrain_extrema(
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    const auto x_steps = static_cast<std::uint32_t>(std::ceil(width * 4.0));
    const auto z_steps = static_cast<std::uint32_t>(std::ceil(depth * 4.0));
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();
    for (std::uint32_t zi = 0U; zi <= z_steps; ++zi) {
        const double local_z = -depth * 0.5 + depth *
            static_cast<double>(zi) / static_cast<double>(z_steps);
        for (std::uint32_t xi = 0U; xi <= x_steps; ++xi) {
            const double local_x = -width * 0.5 + width *
                static_cast<double>(xi) / static_cast<double>(x_steps);
            const double world_x = x + local_x * c - local_z * s;
            const double world_z = z + local_x * s + local_z * c;
            const double height = terrain.sample_render_height(world_x, world_z);
            minimum = std::min(minimum, height);
            maximum = std::max(maximum, height);
        }
    }
    return {minimum, maximum};
}

bool slope_grounding_ok(const metroplex::graphics::RoadRenderMesh& mesh,
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    // append_authored_box emits six independent quads (24 vertices); the
    // foundation is intentionally first so this checks the actual delivered
    // mesh rather than a duplicated grounding calculation.
    if (mesh.vertices.size() < 24U) return false;
    const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
        terrain, x, z, rotation, width, depth);
    double foundation_minimum = std::numeric_limits<double>::infinity();
    double foundation_maximum = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0U; index < 24U; ++index) {
        foundation_minimum = std::min(foundation_minimum,
            static_cast<double>(mesh.vertices[index].position[1]));
        foundation_maximum = std::max(foundation_maximum,
            static_cast<double>(mesh.vertices[index].position[1]));
    }
    if (foundation_minimum > terrain_minimum + 1.0e-4 ||
        foundation_maximum + 1.0e-4 < terrain_maximum) return false;

    // Every authored site/building vertex after the buried skirt must remain
    // on or above the terrain at its own world-space position.
    for (std::size_t index = 24U; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        const double terrain_y = terrain.sample_render_height(
            vertex.position[0], vertex.position[2]);
        if (static_cast<double>(vertex.position[1]) + 1.0e-4 < terrain_y)
            return false;
    }
    return true;
}

bool same_positions(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t index = 0U; index < left.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component) {
            if (left.vertices[index].position[component] !=
                right.vertices[index].position[component]) return false;
        }
    }
    return true;
}

bool patrol_vehicle_ok(const metroplex::graphics::RoadRenderMesh& mesh,
    const metroplex::civic::CivicFacility& facility,std::size_t& vertices,std::size_t& indices) {
    using namespace metroplex::graphics;
    vertices=0;indices=0;
    if(mesh.structural_values.empty())return true;
    if(!require(mesh.structural_values.size()==mesh.vertices.size(),"civic actor tags do not align with vertices"))return false;
    if(!require(mesh.indices.size()%3U==0U,"civic actor has incomplete triangle indices"))return false;
    for(const auto index:mesh.indices)
        if(!require(index<mesh.vertices.size(),"civic actor index outside its vertex buffer"))return false;
    unsigned white=0,black=0,panes=0,mirrors=0,roof_lights=0;
    double low_x=100,high_x=-100,low_z=100,high_z=-100,low_y=100,high_y=-100;
    const double c=std::cos(facility.rotation),s=std::sin(facility.rotation);
    for(std::size_t i=0;i<mesh.vertices.size();++i){
        const auto tag=mesh.structural_values[i];if(tag!=50U&&tag!=52U)continue;
        const auto& v=mesh.vertices[i];++vertices;
        if(!require(facility.service==metroplex::civic::CivicServiceType::Police,
                "patrol appeared at a non-police facility") ||
            !require((v.road_flags&(1U<<8U))!=0U&&(v.road_flags&(1U<<15U))!=0U,
                "patrol lost actor material or authored normal flags"))return false;
        const auto material=vehicle_material_from(v.road_flags);
        if(!require(material>=vehicle_material_paint&&material<=vehicle_material_metal,
                "patrol lost its explicit material"))return false;
        const double dx=v.position[0]-facility.x,dz=v.position[2]-facility.z;
        const double x=dx*c+dz*s,z=-dx*s+dz*c,y=v.position[1];
        low_x=std::min(low_x,x);high_x=std::max(high_x,x);low_z=std::min(low_z,z);high_z=std::max(high_z,z);
        low_y=std::min(low_y,y);high_y=std::max(high_y,y);
        if(material==vehicle_material_paint){
            white+=v.color[0]>.7F&&v.color[1]>.7F&&v.color[2]>.7F;
            black+=v.color[0]<.04F&&v.color[1]<.04F&&v.color[2]<.04F;
            if(!require(is_vehicle_clearcoat(tag,v.road_flags),"patrol paint lost its clearcoat"))return false;
        }
        panes+=is_vehicle_clear_glazing(tag,v.road_flags);
        if(material==vehicle_material_glass&&std::abs(z+5.0)>.84&&y>1.3){
            if(!require(!is_vehicle_clear_glazing(tag,v.road_flags),"patrol mirror became transparent"))return false;
            ++mirrors;
        }
        if(tag==52U&&y>2.02){
            ++roof_lights;
            if(!require(v.color[0]>v.color[1]*4&&v.color[0]>v.color[2]*4,
                    "Japanese patrol roof bar contains a blue or white emergency lamp"))return false;
        }
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3U){
        const auto tag=mesh.structural_values[mesh.indices[i]];
        if(tag==50U||tag==52U){
            indices+=3U;
            if(!require(mesh.structural_values[mesh.indices[i+1]]==tag&&mesh.structural_values[mesh.indices[i+2]]==tag,
                    "patrol triangle mixed building and vehicle semantics"))return false;
        }
    }
    if(vertices==0)return true;
    return require(vertices>=6000U&&vertices<=9000U&&indices<=27000U,
            "parked patrol exceeded its independent medium-LOD budget") &&
        require(white>24&&black>24&&panes>24&&mirrors>0&&roof_lights>0,
            "patrol lost white/black paint, clear windows, mirrors or red lightbar") &&
        require(low_x>-5.5&&high_x<-1.5&&low_z>-6.05&&high_z<-3.95,
            "patrol no longer fits the reserved bay beside the public walk") &&
        require(high_x-low_x>3.65&&high_x-low_x<3.80&&high_z-low_z>1.80&&high_z-low_z<2.05&&
            std::abs(low_y-.225)<.002&&high_y>2.25&&high_y<2.40,
            "patrol lost full-size proportions or tyre contact with the paved apron");
}

} // namespace

int main() {
    using metroplex::civic::CivicFacility;
    using metroplex::civic::CivicServiceType;
    using metroplex::graphics::build_civic_facility_mesh;
    using metroplex::graphics::build_civic_facility_preview_mesh;

    CivicFacility fire{};
    fire.id=17U; fire.service=CivicServiceType::Fire;
    fire.x=-42.0; fire.z=68.0; fire.rotation=.23;
    const auto fire_mesh=build_civic_facility_mesh(fire,nullptr);
    constexpr std::array services{CivicServiceType::Fire,CivicServiceType::Police,
        CivicServiceType::Healthcare,CivicServiceType::Education};
    constexpr std::array<std::pair<double,double>,4> footprints{{
        {18,14},{16,14},{22,20},{24,18}}};
    constexpr std::array<std::size_t,4> tree_counts{{2,2,3,3}};
    constexpr std::array<double,4> minimum_heights{{11,6,7,8}};
    // Separate finite budgets reflect the actual building compositions. The
    // major hospital includes an outpatient podium, ward and seven-floor core.
    constexpr std::array<std::array<std::size_t,2>,4> vertex_budgets{{
        {{9000,13000}},{{7000,17500}},{{12000,27000}},{{15000,21500}}}};
    constexpr std::array<std::array<std::size_t,2>,4> index_budgets{{
        {{16500,23000}},{{13500,30000}},{{23000,46000}},{{27000,37000}}}};
    for(std::size_t service=0;service<services.size();++service) {
        double standard_height=0;
        metroplex::graphics::RoadRenderMesh standard_mesh;
        for(int variant=0;variant<2;++variant) {
            CivicFacility facility{};
            facility.service=services[service];
            facility.archetype=variant==0?
                metroplex::civic::CivicFacilityArchetype::Standard:
                metroplex::civic::CivicFacilityArchetype::Major;
            facility.x=31.5; facility.z=-19.2; facility.rotation=.47;
            const auto model=build_civic_facility_mesh(facility,nullptr);
            std::size_t patrol_vertices=0,patrol_indices=0;
            if(!patrol_vehicle_ok(model,facility,patrol_vertices,patrol_indices) ||
                !require((patrol_vertices>0)==(facility.service==CivicServiceType::Police),
                    "both police archetypes require their detailed patrol vehicle"))return 1;
            if(!require(model.vertices.size()>=2500 &&
                    model.vertices.size()-patrol_vertices<=vertex_budgets[service][variant],
                    "civic assembly outside its bounded detailed geometry budget") ||
               !require(model.indices.size()%3==0 &&
                    model.indices.size()-patrol_indices<=index_budgets[service][variant],
                    "civic triangle budget exceeded")) return 1;
            std::set<std::uint32_t> textures;
            std::size_t authored=0,scheduled=0;
            double height=0;
            const double c=std::cos(facility.rotation),sn=std::sin(facility.rotation);
            for(const auto& v:model.vertices) {
                for(float p:v.position)
                    if(!require(std::isfinite(p),"non-finite civic geometry")) return 1;
                const double dx=v.position[0]-facility.x,dz=v.position[2]-facility.z;
                const double lx=dx*c+dz*sn,lz=-dx*sn+dz*c;
                if(!require(std::abs(lx)<=footprints[service].first*.5+.01 &&
                        std::abs(lz)<=footprints[service].second*.5+.01,
                        "civic model escaped the unchanged simulation footprint")) return 1;
                height=std::max(height,static_cast<double>(v.position[1]));
                if((v.road_flags&0x80000000U)!=0) {
                    ++authored; textures.insert((v.road_flags>>24)&127U);
                }
                if((v.asset_material&(1U<<22))!=0) ++scheduled;
            }
            for(auto index:model.indices)
                if(!require(index<model.vertices.size(),"invalid civic triangle index")) return 1;
            const auto leaves=masked_leaf_vertices(model);
            if(!require(leaves==tree_counts[service]*528U,
                    "civic planted crowns lost the shared masked geometry") ||
               !require(authored*100/(model.vertices.size()-leaves-patrol_vertices)>=95,
                    "civic building lost authored materials") ||
               // Reference successors retain authored roof surfaces with a
               // painted police/clinic roof. The school and other facilities
               // retain the membrane contract; geometry/night/preview budgets
               // and the remaining material checks below stay mandatory.
               !require(textures.contains(15) && (textures.contains(32) ||
                    (((facility.service==CivicServiceType::Police && variant==1) ||
                      (facility.service==CivicServiceType::Healthcare && variant==0)) && textures.contains(0))) &&
                    textures.contains(34) && (textures.contains(44) ||
                        (facility.service==CivicServiceType::Fire && variant==0)),
                    "civic glass, roof, concrete or ceramic tile material missing") ||
               // The reference standard station uses stone/concrete rather
               // than ceramic tile, and each surface window has four vertices.
               !require(scheduled>=((facility.service==CivicServiceType::Fire && variant==0)?80U:200U),
                    "civic glazing lost time-of-day scheduling") ||
               !require(height>minimum_heights[service],
                    "civic building functional silhouette collapsed")) return 1;
            if(service==3 && !require(grass_ground_uses_meadow(model,
                    {.23F,.38F,.20F},24),"school planting lost meadow material")) return 1;
            if(variant==0) { standard_height=height; standard_mesh=model; }
            else if(!require(height>standard_height+3 &&
                    !same_positions(model,standard_mesh),
                    "major facility still duplicates its standard model")) return 1;
            if(!require(equal_mesh(model,build_civic_facility_mesh(facility,nullptr)),
                    "civic geometry is not deterministic")) return 1;
            const auto preview=build_civic_facility_preview_mesh(facility.service,
                facility.archetype,facility.x,facility.z,facility.rotation,nullptr,true);
            if(!require(same_positions(model,preview) && model.structural_values==preview.structural_values,
                    "civic preview changed committed geometry or vehicle tags")) return 1;
            for(std::size_t i=0;i<model.vertices.size();++i)
                if(!require(std::abs(preview.vertices[i].color[3]-.48F)<1e-6F &&
                        preview.vertices[i].road_flags==model.vertices[i].road_flags &&
                        preview.vertices[i].asset_material==model.vertices[i].asset_material,
                        "civic preview lost transparency or material metadata")) return 1;
            const auto invalid=build_civic_facility_preview_mesh(facility.service,
                facility.archetype,facility.x,facility.z,facility.rotation,nullptr,false);
            if(!require(same_positions(model,invalid) &&
                    std::abs(invalid.vertices.front().color[3]-.58F)<1e-6F,
                    "invalid civic preview lost geometry or warning transparency")) return 1;
            std::cout<<"civic service="<<service<<" major="<<variant
                <<" vertices="<<model.vertices.size()<<" height="<<height<<'\n';
        }
    }

    // Regression: all four rigid public facilities must use the complete
    // rotated footprint when grounding.  The centre of this planar fixture is
    // deliberately lower than one corner, reproducing the former floating /
    // terrain-clipping placement without depending on procedural noise.
    metroplex::terrain::TerrainConfig slope_config{};
    slope_config.resolution = 129U;
    slope_config.sample_spacing = 1.0;
    slope_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    slope_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield slope_terrain(slope_config);
    install_planar_slope(slope_terrain, 0.025, 0.018, -1.0);
    constexpr double slope_x = 64.0;
    constexpr double slope_z = 64.0;
    constexpr double slope_rotation = 0.61;
    constexpr std::array slope_services{
        CivicServiceType::Fire, CivicServiceType::Police,
        CivicServiceType::Healthcare, CivicServiceType::Education};
    constexpr std::array<std::pair<double, double>, 4U> slope_dimensions{{
        {18.0,14.0}, {16.0,14.0}, {22.0,20.0}, {24.0,18.0}}};
    for (std::size_t index = 0U; index < slope_services.size(); ++index) {
        CivicFacility facility{};
        facility.id = 100U + index;
        facility.service = slope_services[index];
        facility.archetype = metroplex::civic::CivicFacilityArchetype::Standard;
        facility.x = slope_x;
        facility.z = slope_z;
        facility.rotation = slope_rotation;
        const auto [width, depth] = slope_dimensions[index];
        const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
            slope_terrain, slope_x, slope_z, slope_rotation, width, depth);
        const double centre_height = slope_terrain.sample_render_height(
            slope_x, slope_z);
        const auto grounded = build_civic_facility_mesh(
            facility, &slope_terrain);
        if (!require(terrain_maximum - centre_height > 0.20,
                "slope fixture no longer exercises the centre-sample failure") ||
            !require(terrain_maximum - terrain_minimum < 2.5,
                "slope fixture exceeds the legal facility placement relief") ||
            !require(slope_grounding_ok(grounded, slope_terrain, slope_x,
                slope_z, slope_rotation, width, depth),
                "public facility foundation does not safely cover rotated slope"))
            return 1;
        const auto slope_preview = build_civic_facility_preview_mesh(
            facility.service, facility.archetype, facility.x, facility.z,
            facility.rotation, &slope_terrain, true);
        if (!require(same_positions(grounded, slope_preview),
                "public facility preview and committed grounding diverged")) return 1;
    }

    // A lattice-aligned spike lies between the old rotated 0.5 m sample
    // points: that implementation observed only about 29% of its height.  A
    // matching pit verifies the other half of the foundation envelope.
    metroplex::terrain::TerrainConfig isolated_config{};
    isolated_config.resolution = 257U;
    isolated_config.sample_spacing = 0.5;
    isolated_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    isolated_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield isolated_terrain(isolated_config);
    constexpr double peak_x = 68.5;
    constexpr double peak_z = 65.0;
    constexpr double pit_x = 59.5;
    constexpr double pit_z = 63.0;
    constexpr float peak_height = 2.4F;
    constexpr float pit_height = -2.3F;
    set_lattice_height(isolated_terrain, peak_x, peak_z, peak_height);
    set_lattice_height(isolated_terrain, pit_x, pit_z, pit_height);
    for (std::size_t index = 0U; index < slope_services.size(); ++index) {
        CivicFacility facility{};
        facility.id = 200U + index;
        facility.service = slope_services[index];
        facility.archetype = metroplex::civic::CivicFacilityArchetype::Standard;
        facility.x = slope_x;
        facility.z = slope_z;
        facility.rotation = slope_rotation;
        const auto isolated = build_civic_facility_mesh(
            facility, &isolated_terrain);
        if (!require(isolated.vertices.size() >= 24U,
                "isolated-extrema facility lost its foundation")) return 1;
        double foundation_minimum = std::numeric_limits<double>::infinity();
        double foundation_maximum = -std::numeric_limits<double>::infinity();
        for (std::size_t vertex = 0U; vertex < 24U; ++vertex) {
            foundation_minimum = std::min(foundation_minimum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
            foundation_maximum = std::max(foundation_maximum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
        }
        if (!require(foundation_maximum >=
                static_cast<double>(peak_height) + 0.06 - 1.0e-4,
                "public facility missed an interior terrain spike") ||
            !require(foundation_minimum <=
                static_cast<double>(pit_height) - 0.08 + 1.0e-4,
                "public facility missed an interior terrain pit")) return 1;
    }

    metroplex::terrain::TerrainConfig flat_config{};
    flat_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    flat_config.amplitude = 0.0;
    flat_config.sample_spacing = 0.5;
    metroplex::terrain::TerrainHeightfield flat_terrain(flat_config);
    if (!require(equal_mesh(fire_mesh,
            build_civic_facility_mesh(fire, &flat_terrain)),
            "flat terrain changed the established public facility mesh")) return 1;

    return 0;
}
