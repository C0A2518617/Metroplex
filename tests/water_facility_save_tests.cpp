#include "engine/persistence/world_save.h"
#include "engine/ui/player_ui.h"
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>

int main() {
    using namespace metroplex;
    const auto check=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    try {
        auto state=std::make_unique<persistence::WorldSaveState>();
        state->has_utility_facilities=true;
        state->utility_facilities.next_node_id=11;
        state->utility_facilities.next_record_id=4;
        state->utility_facilities.next_connection_id=1;
        constexpr std::array kinds{persistence::UtilityFacilitySaveKind::WaterIntakePump,
            persistence::UtilityFacilitySaveKind::WellPump,persistence::UtilityFacilitySaveKind::SewageOutfall,
            persistence::UtilityFacilitySaveKind::SewageLiftStation,
            persistence::UtilityFacilitySaveKind::WaterTowerSmall,persistence::UtilityFacilitySaveKind::WaterTowerMedium,
            persistence::UtilityFacilitySaveKind::WaterTowerLarge,persistence::UtilityFacilitySaveKind::SewagePlantCompact,
            persistence::UtilityFacilitySaveKind::DistrictPark,persistence::UtilityFacilitySaveKind::DisasterPark};
        constexpr std::array ui_kinds{ui::UtilityFacilityKind::WaterIntakePump,ui::UtilityFacilityKind::WellPump,
            ui::UtilityFacilityKind::SewageOutfall,ui::UtilityFacilityKind::SewageLiftStation,
            ui::UtilityFacilityKind::WaterTowerSmall,ui::UtilityFacilityKind::WaterTowerMedium,
            ui::UtilityFacilityKind::WaterTowerLarge,ui::UtilityFacilityKind::SewagePlantCompact,
            ui::UtilityFacilityKind::DistrictPark,ui::UtilityFacilityKind::DisasterPark};
        for(std::size_t i=0;i<kinds.size();++i) {
            check(static_cast<unsigned>(kinds[i])==static_cast<unsigned>(ui_kinds[i]),"UI and save enum ordering");
            const auto id=static_cast<std::uint64_t>(i+1);
            state->water.nodes.push_back({id,double(i)*100,0,
                ui::is_water_tower(ui_kinds[i]) ? water::UtilityNodeType::Storage : water::UtilityNodeType::Junction});
            state->sewage.nodes.push_back({id,double(i)*100,0,i==2?water::UtilityNodeType::Outfall:water::UtilityNodeType::Junction});
            state->power.nodes.push_back({id,double(i)*100,0});
            state->utility_facilities.placements.push_back({id,kinds[i],double(i)*100,0,30,25,.25});
        }
        state->water.sources.push_back({1,1,water::WaterSourceType::RiverIntake,1500,.75,false});
        state->water.sources.push_back({2,2,water::WaterSourceType::Groundwater,250,.95,true});
        state->sewage.treatments.push_back({3,8,1000,true});
        std::ostringstream out(std::ios::binary);
        persistence::SaveError error;
        check(persistence::write_world(out,*state,nullptr,&error),error.message.c_str());
        const auto bytes=out.str();std::istringstream in(bytes,std::ios::binary);
        auto restored=std::make_unique<persistence::WorldSaveState>();
        check(persistence::load_world(in,bytes.size(),*restored,nullptr,&error),error.message.c_str());
        check(restored->utility_facilities.placements.size()==kinds.size(),"facility count");
        for(std::size_t i=0;i<kinds.size();++i)check(restored->utility_facilities.placements[i].kind==kinds[i],"kind order");
        check(restored->sewage.nodes[2].type==water::UtilityNodeType::Outfall,"outfall persistence");
        check(restored->water.nodes[6].type==water::UtilityNodeType::Storage,"tower storage node persistence");
        check(restored->sewage.treatments[0].capacity==1000,"compact plant capacity persistence");
        check(restored->water.sources[0].type==water::WaterSourceType::RiverIntake && !restored->water.sources[0].active,"intake state");
        check(restored->water.sources[1].capacity==250,"groundwater budget");
        check(persistence::authoritative_state_hash(*state)==persistence::authoritative_state_hash(*restored),"roundtrip hash");
        std::cout<<"Water and park facility kinds roundtrip passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
