#include "engine/graphics/building_debris.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool condition,const char* message) { if(!condition)throw std::runtime_error(message); }
graphics::RoadRenderMesh make_body() {
    graphics::RoadRenderMesh body;
    constexpr float p[8][3]={{-2,2,-2},{2,2,-2},{2,8,-2},{-2,8,-2},
        {-2,2,2},{2,2,2},{2,8,2},{-2,8,2}};
    constexpr unsigned faces[6][4]={{0,1,2,3},{5,4,7,6},{4,0,3,7},{1,5,6,2},{3,2,6,7},{4,5,1,0}};
    // Deliberately duplicate vertices between material faces: fragmentation
    // must weld actual positions to find neighbours, not trust source indices.
    for(unsigned face=0;face<6;++face) {
        const auto first=static_cast<std::uint32_t>(body.vertices.size());
        for(const auto index:faces[face]) {
            graphics::RoadRenderVertex v{{p[index][0],p[index][1],p[index][2]},
                {.3F+.05F*face,.4F,.5F,1.F}};
            v.road_flags=0x80000000U;v.asset_material=face;
            body.vertices.push_back(v);
        }
        body.indices.insert(body.indices.end(),{first,first+1,first+2,first,first+2,first+3});
    }
    return body;
}
void equal(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b) {
    require(a.indices==b.indices && a.vertices.size()==b.vertices.size(),"deterministic debris topology mismatch");
    require(a.vertices.empty() || std::memcmp(a.vertices.data(),b.vertices.data(),
        a.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"deterministic debris vertices mismatch");
}
}
int main() {
    try {
        auto body=make_body();const auto original=body;
        auto debris=graphics::build_building_debris_template(body,17);
        require(debris.source_triangles==12 && debris.clustered_triangles==12,"source coverage lost without budget pressure");
        require(debris.fragments.size()>=3 && debris.fragments.size()<=5,"connected face clustering missing");
        bool multi_face=false;
        for(const auto& fragment:debris.fragments) {
            require(fragment.vertices.size()<=12 && fragment.vertices.size()%3==0,"cluster exceeds four triangles");
            if(fragment.vertices.size()>=9)multi_face=true;
        }
        require(multi_face,"all fragments became isolated triangles despite welded neighbouring faces");
        equal(body,original);
        auto beginning=graphics::build_building_debris_mesh(debris,0);
        require(beginning.vertices.size()==36,"progress zero drops source triangles");
        for(const auto& vertex:beginning.vertices) {
            const auto source=std::find_if(body.vertices.begin(),body.vertices.end(),[&](const auto& candidate) {
                return std::abs(vertex.position[0]-candidate.position[0])<1e-5F &&
                    std::abs(vertex.position[1]-candidate.position[1])<1e-5F &&
                    std::abs(vertex.position[2]-candidate.position[2])<1e-5F &&
                    vertex.asset_material==candidate.asset_material;
            });
            require(source!=body.vertices.end(),"progress zero moved or recolored source geometry");
        }
        equal(graphics::build_building_debris_mesh(debris,.5F),
            graphics::build_building_debris_mesh(graphics::build_building_debris_template(body,17),.5F));
        terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield field(config);
        auto& page=field.ensure_resident({0,0});
        std::fill(page.heights.begin(),page.heights.end(),3.F);page.edited=true;++page.version;
        field.notify_render_content_changed();
        const auto settled=graphics::build_building_debris_mesh(debris,1,&field);
        require(settled.structural_values.size()==settled.vertices.size(),"rubble structural stream missing");
        bool moved=false;
        for(const auto& vertex:settled.vertices) {
            for(const auto coordinate:vertex.position)require(std::isfinite(coordinate),"non-finite collapse vertex");
            require(vertex.position[1]+1e-5>=field.sample_render_height(vertex.position[0],vertex.position[2]),
                "settled fragment penetrates terrain");
            moved=moved || std::abs(vertex.position[0])>2.001F || std::abs(vertex.position[2])>2.001F;
        }
        require(moved,"collapse has no horizontal rubble spread");
        graphics::BuildingDebrisLimits limited;limited.maximum_clusters=1;limited.triangles_per_cluster=3;
        const auto small=graphics::build_building_debris_template(body,7,limited);
        require(small.fragments.size()==1 && small.clustered_triangles<=3,"cluster budget not enforced");
        require(graphics::build_building_debris_mesh(debris,1,nullptr,0,2).vertices.empty(),
            "vertex budget emits partial fragment");
        limited.maximum_clusters=0;
        require(graphics::build_building_debris_template(body,7,limited).fragments.empty(),"zero budget ignored");
        body.indices={999,998,997};
        require(graphics::build_building_debris_template(body,7).fragments.empty(),"invalid source indices accepted");
        std::cout<<"Connected debris clusters, rigid deterministic collapse, grounded rubble and budgets PASS\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
