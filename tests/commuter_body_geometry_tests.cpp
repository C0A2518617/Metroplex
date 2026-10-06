#include "engine/graphics/rail_render.h"
#include "engine/graphics/product_geometry.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace metroplex;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
// Intersect actual triangles, not just their bounds: an intact body behind
// a painted pane would otherwise pass a vertex-only recess assertion.
double visible_side(const graphics::RoadRenderMesh& m,double x,double y) {
    double depth=-100;
    for(std::size_t t=0;t<m.indices.size();t+=3) {
        const auto& a=m.vertices[m.indices[t]].position;
        const auto& b=m.vertices[m.indices[t+1]].position;
        const auto& c=m.vertices[m.indices[t+2]].position;
        const double determinant=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1]);
        if(std::abs(determinant)<1e-10)continue;
        const double u=((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/determinant;
        const double v=((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/determinant;
        if(u>=-1e-6&&v>=-1e-6&&u+v<=1.000001)
            depth=std::max(depth,u*a[2]+v*b[2]+(1-u-v)*c[2]);
    }
    return depth;
}
}
int main(){
    rail::TrainDocument train{"Geometry",{}};
    rail::TrainCar car;car.asset={assets::make_test_asset_uuid(42),1};car.motor=true;car.length=19.35;train.cars.push_back(car);
    std::array<graphics::RailPresetPlacement,1> placements{};
    const auto closed=graphics::build_commuter_train_visual(train,placements);
    placements[0].door_open=1;placements[0].door_side=1;
    const auto open=graphics::build_commuter_train_visual(train,placements);
    constexpr double datum=graphics::rail_train_contact_height;
    for(const auto* mesh:{&closed,&open}){
        check(mesh->vertices.size()==mesh->structural_values.size(),"semantic stream");
        check(mesh->indices.size()%3==0,"complete triangles");
        for(auto index:mesh->indices)check(index<mesh->vertices.size(),"index bounds");
        for(const auto& v:mesh->vertices){
            for(float p:v.position)check(std::isfinite(p),"finite positions");
            check(std::abs(v.position[2])<1.499,"boarding clearance preserved");
        }
        check(visible_side(*mesh,.30,datum+2.40)<1.410,"window glass recessed in an actual opening");
        check(visible_side(*mesh,1.20,datum+2.40)>1.425,"steel pillar remains outside glazing");
        check(visible_side(*mesh,.30,datum+1.06)<1.355,"lower body tucks under waist");
    }
    for(double door:rail::commuter_door_offsets_metres){
        check(visible_side(closed,door+.30,datum+2.40)>1.415,"closed door glazing present");
        check(visible_side(open,door,datum+2.40)<1.335,"open doorway not covered by shell or floating trim");
        check(visible_side(open,door,datum+1.70)<1.335,"route stripe stops at doorway");
    }
    // Preserve the existing per-car equipment rules in a real three-car
    // formation: only the middle motor car carries the raised collector.
    train.cars.resize(3,car);train.cars[0].motor=false;train.cars[2].motor=false;
    std::array<graphics::RailPresetPlacement,3> formation{};
    formation[0].x=-30;formation[2].x=30;
    const auto three=graphics::build_commuter_train_visual(train,formation);
    std::array<double,3> tops{};
    for(const auto& v:three.vertices) {
        const std::size_t index=v.position[0]<-15?0U:v.position[0]>15?2U:1U;
        tops[index]=std::max(tops[index],double(v.position[1]));
    }
    check(tops[1]>tops[0]+.5&&tops[1]>tops[2]+.5,"collector belongs only to assigned motor car");
    check(three.indices.size()/3<22000,"ordinary formation triangle budget");
    graphics::RoadRenderMesh body;
    graphics::product::Builder builder{body,0,0,0,0,51};
    graphics::product::commuter_body(builder,19.35,{}, {.5F,.5F,.5F,1},{.5F,.5F,.5F,1});
    for(std::size_t t=0;t<body.indices.size();t+=3){
        const auto& a=body.vertices[body.indices[t]].position;
        const auto& b=body.vertices[body.indices[t+1]].position;
        const auto& c=body.vertices[body.indices[t+2]].position;
        const double nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]);
        const double ny=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        const double nz=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
        check(nx*nx+ny*ny+nz*nz>1e-12,"body triangles nondegenerate");
        check(nx*(a[0]+b[0]+c[0])+ny*(a[1]+b[1]+c[1]-7.2)+nz*(a[2]+b[2]+c[2])>0,"body winding faces outside");
    }
    std::cout<<"Recesses, open doors, tucked section, winding and clearance pass\n";
}
