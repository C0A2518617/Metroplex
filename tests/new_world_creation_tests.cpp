#include "engine/app/new_world_setup.h"
#include <iostream>
#include <stdexcept>
using namespace metroplex::app::new_world;
namespace {
unsigned checks=0;
void check(bool yes,const char* why){++checks;if(!yes)throw std::runtime_error(why);}
Request request(){return {"create-1","川瀬市","RiverTerrace","Normal","Empty",true};}
void tests(){
    check(presets.size()==11&&presets[10].id=="JapaneseCoast","Japanese coast appends to ten existing maps");
    check(presets.front().id=="Japan"&&presets[8].id=="LakesideBasin"&&presets[9].id=="NaturalTerrainV1","stable append-only order");
    metroplex::terrain::TerrainConfig config;
    for(const auto& preset:presets) {
        check(select_terrain_preset(config,preset.id,42),"native selection accepts stable ID");
        check(terrain_preset_index(config)==*preset_index(preset.id),"native config maps back to GUI ID");
    }
    check(select_terrain_preset(config,"NaturalTerrainV1",42),"select natural explicitly");
    check(config.fixture==metroplex::terrain::TerrainFixture::Natural&&config.generator_version==17U&&config.seed==42&&config.water_level==0.0&&config.blueprint_preset==metroplex::terrain::TerrainBlueprintPreset::RiverTerrace,"natural native selection uses own generator and neutral blueprint");
    const auto before=config;check(!select_terrain_preset(config,"naturalterrainv1",99)&&config==before,"invalid native ID leaves configuration unchanged");
    auto natural=request();natural.preset_id="NaturalTerrainV1";Creation natural_creation;
    check(natural_creation.begin(natural,true)==Admission::Start,"natural creation admitted");
    check(natural_creation.begin(natural,true)==Admission::Replay,"natural duplicate guarded");
    natural_creation.succeed("natural-city");check(natural_creation.begin(natural,false)==Admission::Replay,"natural completed request cannot reset city");
    for(std::size_t i=0;i<presets.size();++i)check(preset_index(presets[i].id)==i,"all stable preset IDs select their map");
    check(!preset_index("unknown") && !preset_index("riverterrace"),"invalid IDs do not guess another map");
    check(valid_name("川瀬市")&&valid_name("A city"),"named cities accepted");
    for(auto name:{"","   ","bad\nname","bad\tname","bad\x7f"})check(!valid_name(name),"empty/control names rejected");
    check(valid_name(std::string(96,'x'))&&!valid_name(std::string(97,'x')),"96byte name limit");
    std::string jp;for(int i=0;i<32;++i)jp+="川";check(valid_name(jp)&&!valid_name(jp+"川"),"UTF8 byte limit,not JS character count");
    check(valid_request_id("create-1._:A")&&valid_request_id(std::string(64,'x')),"bounded request IDs");
    for(auto id:{"","has spaces","bad/name","\n"})check(!valid_request_id(id),"invalid IDs rejected");
    check(!valid_request_id(std::string(65,'x')),"request ID bound");
    for(unsigned kind=0;kind<8;++kind){
        auto r=request();Creation creation;unsigned resets=0;
        if(kind==0)r.city_name="";if(kind==1)r.city_name=std::string(97,'x');
        if(kind==2)r.preset_id="none";if(kind==3)r.difficulty="Impossible";
        if(kind==4)r.start_preset="FreeMoney";if(kind==5)r.tutorial_enabled.reset();
        if(kind==6)r.request_id="";
        if(creation.begin(r,kind!=7)==Admission::Start)++resets;
        check(resets==0&&!creation.creating()&&creation.status().state=="error","invalid request cannot invoke reset callback");
    }
    Creation creation;auto r=request();unsigned resets=0;
    check(creation.begin(r,true)==Admission::Start&&creation.creating(),"first valid request admitted");++resets;
    check(creation.begin(r,true)==Admission::Replay,"in-flight duplicate is not another reset");
    auto other=r;other.request_id="create-2";
    check(creation.begin(other,true)==Admission::Rejected&&creation.creating(),"native guard blocks second in-flight request");
    check(creation.begin(r,true)==Admission::Replay&&creation.status().state=="creating"&&creation.status().request_id==r.request_id,"in-flight replay restores matching status");
    creation.succeed("city-1");
    check(!creation.creating()&&creation.status().state=="success"&&creation.status().city_id=="city-1","success reports persisted city identity");
    check(creation.begin(r,false)==Admission::Replay&&resets==1,"late duplicate after entering city does not reset it");
    auto conflict=r;conflict.city_name="別の都市";
    check(creation.begin(conflict,true)==Admission::Rejected&&creation.status().error==Error::Conflict,"changed payload cannot reuse a request ID");
    check(creation.begin(r,false)==Admission::Replay&&creation.status().city_id=="city-1","conflict does not destroy previous success receipt");
    creation.reset_status();check(creation.status().state=="idle","navigation can clear visible status");
    check(creation.begin(r,true)==Admission::Replay&&resets==1,"return navigation cannot replay a prior world reset");
    check(creation.begin(other,false)==Admission::Rejected&&creation.status().error==Error::NotInSetup,"city view rejects fresh creation");
    other.difficulty="Hard";other.start_preset="RailReady";other.tutorial_enabled=false;
    check(creation.begin(other,true)==Admission::Start,"existing settings values preserved");++resets;creation.fail();
    check(!creation.creating()&&creation.status().error==Error::CreateFailed,"creation failure releases pending state");
    check(creation.begin(other,true)==Admission::Replay&&resets==2,"failed request is not silently run again");
    other.request_id="create-3";check(creation.begin(other,true)==Admission::Start,"explicit new request may retry");
    Creation options;auto cheat=request();cheat.infinite_funds=true;cheat.unlock_all=true;
    check(options.begin(cheat,true)==Admission::Start&&cheat!=request(),"world options are part of the request");
    auto changed=cheat;changed.unlock_all=false;
    check(options.begin(changed,true)==Admission::Rejected&&options.status().error==Error::Conflict,"changed option cannot reuse an in-flight request ID");
}
}
int main(){try{tests();std::cout<<"New world request tests PASS: "<<checks<<" checks\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
