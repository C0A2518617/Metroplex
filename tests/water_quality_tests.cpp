#include "engine/water/water_quality.h"
#include "engine/water/water_facility.h"
#include "engine/water/water_utility.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
void near(double a,double b) {require(std::abs(a-b)<1e-9,"unexpected numerical result");}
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
