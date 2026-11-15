#include "engine/graphics/utility_facility_render.h"
#include "engine/placement/placement_solver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;

namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check_frontage() {
    transport::RoadNetworkSource road;
    require(road.add_node({1U,{-50,0},{}}) && road.add_node({2U,{50,0},{}}) &&
        road.add_segment({1U,1U,2U,transport::RoadProfile::Local}), "road fixture");
    placement::PlacementRequest request;
    request.width=12;
    request.depth=8;
    request.snap_to_road=true;
    request.face_road=true;
    for (double z : {-20.,20.}) {
        request.z=z;
        const auto result=placement::solve(request,road);
        require(result.valid && result.snapped_to_road &&
            std::cos(result.footprint.rotation)*z<0, "facility frontage does not face road");
    }
    request.rotation=std::numbers::pi/2;
    const auto turned=placement::solve(request,road);
    require(turned.valid && std::abs(std::cos(turned.footprint.rotation))<1.e-8,
        "relative manual rotation lost during frontage alignment");
}

void check_landfill() {
    using Kind=ui::UtilityFacilityKind;
    const auto model=[](unsigned stage) {
        return graphics::build_utility_facility_mesh(Kind::Landfill,0,0,0,nullptr,false,true,nullptr,
            {nullptr,false,stage});
    };
    const auto idle=model(0), filling=model(5), covered=model(10);
    const auto is_refuse=[](const auto& vertex) {return vertex.authored_texture_id==1391U;};
    std::array<bool,4> corners{};
    for (const auto& v : idle.vertices) if (is_refuse(v) && std::abs(v.position[0])>97 &&
        std::abs(v.position[2])>77) {
        corners[(v.position[0]>0 ? 1 : 0) + (v.position[2]>0 ? 2 : 0)]=true;
    }
    const auto peak=[](const auto& mesh) {
        float result=0;
        for (const auto& v : mesh.vertices) if (v.authored_texture_id==1391U)
            result=std::max(result,v.position[1]);
        return result;
    };
    require(std::ranges::all_of(corners,[](bool corner) {return corner;}), "refuse missing at site edges");
    require(peak(filling)>peak(idle)+1.0F, "fill milestone does not increase landfill height");
    require(std::ranges::none_of(covered.vertices,is_refuse), "closed landfill exposes refuse");
}

void check_parks() {
    using Kind=ui::UtilityFacilityKind;
    for (auto kind : {Kind::PocketPark,Kind::StationPlaza,Kind::DistrictPark,Kind::DisasterPark}) {
        const auto [width,depth]=graphics::utility_facility_render_dimensions(kind);
        const auto mesh=graphics::build_utility_facility_mesh(kind,0,0,0);
        const auto preview=graphics::build_utility_facility_preview_mesh(kind,0,0,0);
        require(mesh.vertices.size()>400 && mesh.structural_values.size()==mesh.vertices.size() &&
            mesh.indices==preview.indices && mesh.vertices.size()==preview.vertices.size(), "incomplete park preview");
        for (const auto& v : mesh.vertices)
            require(std::abs(v.position[0])<=width*.5+.02 && std::abs(v.position[2])<=depth*.5+.02,
                "park geometry crosses its footprint");
    }
}
}

int main() try {
    check_frontage();
    check_landfill();
    check_parks();
    std::cout << "Public spaces and road frontage passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
