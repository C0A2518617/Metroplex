#include "engine/graphics/utility_facility_render.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/water/water_quality.h"
#include "engine/water/water_facility.h"
#include "engine/water/water_utility.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
void near(double a,double b) {require(std::abs(a-b)<1e-9,"unexpected numerical result");}

void check_shore_meshes(double rotation) {
    using namespace metroplex;
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Coastal;
    config.sample_spacing = .5;
    terrain::TerrainHeightfield coast(config);
    // Land west of x=0, with a flat, shallow bed to the east.
    for (int z=-1; z<=0; ++z) for (int x=-3; x<=0; ++x) {
        auto& page = coast.ensure_resident({x,z});
        for (unsigned row=0; row<page.resolution; ++row) {
            for (unsigned col=0; col<page.resolution; ++col) {
                const auto grid_x = x*static_cast<int>(page.resolution-1)+static_cast<int>(col);
                page.heights[row*page.resolution+col] = grid_x<0 ? .8F : -1.0F;
            }
        }
    }
    const auto mesh = [&](ui::UtilityFacilityKind kind, double yaw, bool preview, bool discharging) {
        return graphics::build_utility_facility_mesh(kind,-18,0,yaw,&coast,preview,true,nullptr,{nullptr,discharging});
    };
    const auto intake = mesh(ui::UtilityFacilityKind::WaterIntakePump,rotation,false,false);
    const auto preview = mesh(ui::UtilityFacilityKind::WaterIntakePump,rotation,true,false);
    const auto legacy = mesh(ui::UtilityFacilityKind::WaterIntakePump,-rotation,false,false);
    const auto same_geometry = [&](const graphics::RoadRenderMesh& other) {
        return intake.indices==other.indices &&
            std::equal(intake.vertices.begin(),intake.vertices.end(),other.vertices.begin(),other.vertices.end(),
                [](const auto& a,const auto& b) {
                    return std::equal(std::begin(a.position),std::end(a.position),std::begin(b.position));
                });
    };
    require(same_geometry(preview),"intake preview and committed geometry disagree");
    require(same_geometry(legacy),"legacy shoreline yaw sent intake inland");
    require(std::any_of(intake.vertices.begin(),intake.vertices.end(),[](const auto& v) {
        return v.position[0]>2 && v.position[1]<-1;
    }),"intake shaft did not reach the bed east of the bank");

    const auto idle = mesh(ui::UtilityFacilityKind::SewageOutfall,rotation,false,false);
    const auto flowing = mesh(ui::UtilityFacilityKind::SewageOutfall,rotation,false,true);
    require(flowing.indices.size()>idle.indices.size(),"operating outfall has no flow geometry");
    require(std::any_of(idle.vertices.begin(),idle.vertices.end(),[](const auto& v) {
        return v.position[0]>.5 && v.position[1]>.25;
    }),"outfall mouth did not reach the water east of the bank");
}

void check_utility_sites() {
    using namespace metroplex;
    using Kind = ui::UtilityFacilityKind;
    constexpr double x = 163.0, z = -77.0, rotation = .48;
    const double c = std::cos(rotation), sn = std::sin(rotation);
    for (const auto kind : {Kind::WaterPlant, Kind::SewagePlant, Kind::WellPump,
            Kind::SewageLiftStation, Kind::WasteIncinerator, Kind::RecyclingCenter}) {
        const auto [width, depth] = graphics::utility_facility_render_dimensions(kind);
        const auto mesh = graphics::build_utility_facility_mesh(kind,x,z,rotation);
        const auto preview = graphics::build_utility_facility_preview_mesh(kind,x,z,rotation);
        const bool stack = kind == Kind::WasteIncinerator;
        const auto smoke_vertices = stack ? 16U : 0U;
        const auto smoke_indices = stack ? 24U : 0U;
        if (mesh.vertices.size()<=1000 || mesh.vertices.size()>=60000) {
            std::cerr<<"facility kind "<<static_cast<int>(kind)<<" has "<<mesh.vertices.size()<<" vertices\n";
            throw std::runtime_error("utility site mesh budget changed");
        }
        require(mesh.vertices.size()==preview.vertices.size()+smoke_vertices &&
            mesh.indices.size()==preview.indices.size()+smoke_indices &&
            std::equal(preview.indices.begin(),preview.indices.end(),mesh.indices.begin()),
            "utility committed and preview topology disagree");
        std::array<unsigned, 5> waters{};
        for (std::size_t i=0; i<preview.vertices.size(); ++i) {
            const auto& v=mesh.vertices[i];
            const auto& p=preview.vertices[i];
            require(std::equal(std::begin(v.position),std::end(v.position),std::begin(p.position)),
                "utility placement preview changed the mesh pose");
            const double dx=v.position[0]-x, dz=v.position[2]-z;
            const double local_x=dx*c+dz*sn, local_z=-dx*sn+dz*c;
            if (std::abs(local_x)>width*.5+.03 || std::abs(local_z)>depth*.5+.03) {
                std::cerr<<"facility kind "<<static_cast<int>(kind)<<" at "<<local_x<<','<<local_z<<'\n';
                throw std::runtime_error("utility detail exceeds the rotated lot");
            }
            const auto basin=v.asset_material&255U;
            if ((v.asset_material&0xffffff00U)==0x00070000U && basin<waters.size()) ++waters[basin];
        }
        if (kind==Kind::WaterPlant)
            require(waters[1]==12U*24U && waters[4]==7U*24U,
                "water treatment mesh lost sedimentation, filtration or collector surfaces");
        if (kind==Kind::SewagePlant)
            require(waters[2]==4U*24U && waters[3]>190U && waters[4]==3U*24U,
                "sewage treatment mesh lost the aeration, settling or channel stages");
        if (stack) {
            const auto& emitter=mesh.vertices[preview.vertices.size()];
            require(emitter.asset_material==graphics::industrial_smoke_marker &&
                std::abs(emitter.position[0]-(x+40*c+28*sn))<.001 &&
                std::abs(emitter.position[1]-90.2)<.001 &&
                std::abs(emitter.position[2]-(z+40*sn-28*c))<.001,
                "incinerator smoke emitter moved off the rotated chimney");
        }
    }
}
}
int main() { try {
    using namespace metroplex;
    using namespace water;
    // Two tributaries merge; half the mass survives each 2000*ln(2) edge.
    WaterQuality quality;
    const double half_distance=2000*std::log(2.0);
    quality.reset({{2,half_distance,10,1},{2,half_distance,20,1},{3,half_distance,40,1},{-1,0,40,5},{-1,0,10,1}});
    const std::vector<QualityLoad> loads{{0,100,10},{1,200,20},{4,50,30}};
    quality.update(loads);
    near(quality.concentration[0],10);near(quality.concentration[1],10);
    near(quality.concentration[2],3.75);near(quality.concentration[3],.375);
    near(quality.concentration[4],5);require(quality.origin[3]==20,"upstream origin lost");
    const auto expected=quality.concentration;
    for(int i=0;i<20;++i) {quality.update(loads);require(quality.concentration==expected,"nondeterministic transport");}
    quality.update({});for(double c:quality.concentration)near(c,0);
    quality.reset({{-1,0,10,1},{0,half_distance,10,1},{1,half_distance,10,1}});
    const std::vector<QualityLoad> reversed{{2,100,42}};
    quality.update(reversed);near(quality.concentration[0],2.5);
    // Shore placement includes orientation and complete dry footprint.
    const auto wet=[](double,double z){return z>=0;};
    const auto site=facility_site(ui::UtilityFacilityKind::WaterIntakePump,0,-18,30,25,1.0,true,wet);
    require(site.valid,"shore rejected");near(site.rotation,0);
    const auto east=facility_site(ui::UtilityFacilityKind::SewageOutfall,-18,0,30,25,0,true,
        [](double x,double){return x>=0;});
    require(east.valid,"east shore rejected");
    near(east.rotation,-1.5707963267948966);
    check_shore_meshes(east.rotation);
    check_utility_sites();
    require(!facility_site(ui::UtilityFacilityKind::WaterIntakePump,0,-40,30,25,0,true,wet).valid,"inland intake accepted");
    require(!facility_site(ui::UtilityFacilityKind::WaterIntakePump,0,1,30,25,0,true,wet).valid,"submerged intake accepted");
    require(!facility_site(ui::UtilityFacilityKind::WaterIntakePump,0,-5,30,25,0,true,wet).valid,"wet footprint accepted");
    require(facility_site(ui::UtilityFacilityKind::WellPump,0,-50,12,12,0,true,wet).valid,"inland well rejected");
    require(!facility_site(ui::UtilityFacilityKind::WellPump,0,-50,12,12,0,false,wet).valid,"dry aquifer accepted");
    require(!facility_site(ui::UtilityFacilityKind::SewageLiftStation,0,-20,14,12,0,true,wet).valid,"shore lift accepted");
    near(intake_capacity(10,terrain::RiverClass::Stream,terrain::WaterBodyType::River),200);
    near(intake_capacity(1000,terrain::RiverClass::MajorRiver,terrain::WaterBodyType::River),2500);
    // A disconnected treatment cannot purify an intake, even if downstream
    // consumers have a direct connection to the source.
    WaterNetwork supply;
    require(supply.add_node({1,0,0})&&supply.add_node({2,0,10})&&supply.add_node({3,0,20}),"nodes");
    require(supply.add_source({1,1,WaterSourceType::RiverIntake,100,1,true}),"source");
    require(supply.add_treatment({1,2,100,true})&&supply.add_demand({1,3,100,100}),"records");
    require(supply.add_pipe({1,1,3,100,true,true}),"direct pipe");near(supply.solve().delivered,0);
    require(supply.add_pipe({2,1,2,200,true,true})&&supply.add_pipe({3,2,3,200,true,true}),"treatment route");
    const auto clean=supply.solve();near(clean.delivered,100);near(clean.demand_services[0].quality,1);
    supply.set_source_quality(1,.1);const auto polluted=supply.solve();
    near(polluted.delivered,100.0/2.8);near(polluted.demand_services[0].quality,.75);near(polluted.treatment_cost_multiplier,3.7);
    require(polluted.delivered<clean.delivered && polluted.demand_services[0].quality<1,"pollution treatment load ignored");
    require(polluted.treatment_cost_multiplier>1,"treatment cost unchanged");
    // Real sewage routing produces effluent at the Outfall node. Its residual
    // mass raises a downstream intake but never an upstream branch.
    SewageNetwork sewer;
    require(sewer.add_node({1,0,0})&&sewer.add_node({2,0,10,UtilityNodeType::Treatment})&&
        sewer.add_node({3,0,20,UtilityNodeType::Outfall}),"sewer nodes");
    require(sewer.add_pipe({1,1,2,100,false,true})&&sewer.add_pipe({2,2,3,100,false,true}),"sewer pipes");
    require(sewer.add_treatment({1,2,100})&&sewer.add_generation(1,1,100),"sewer records");
    const auto sewage=sewer.solve();near(sewage.treated,100);
    require(sewage.discharges.size()==1 && sewage.discharges[0].node==3,"outfall route lost");
    quality.reset({{1,half_distance,10,1},{2,half_distance,10,1},{-1,0,10,1}});
    const std::vector<QualityLoad> effluent{{1,sewage.discharges[0].treated*.1,3}};
    quality.update(effluent);near(quality.concentration[0],0);near(quality.concentration[1],1);near(quality.concentration[2],.5);
    supply.set_source_quality(1,1.0/(1.0+quality.concentration[2]));
    near(supply.sources()[0].quality,2.0/3.0);
    sewer.remove_pipe(2);const auto fallback=sewer.solve();
    require(fallback.discharges.size()==1 && fallback.discharges[0].node==2,"legacy local discharge lost");
    SewageNetwork restored;require(restored.restore_persistent_state(sewer.capture_persistent_state()),"restore");
    require(restored.nodes()[2].type==UtilityNodeType::Outfall,"outfall type not persisted");
    std::cout<<"Water transport, dilution, placement, treatment and outfalls passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
