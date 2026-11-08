#include "engine/persistence/world_save.h"
#include "engine/persistence/building_save.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>

namespace {
void require(bool condition,const char* message) { if(!condition) throw std::runtime_error(message); }
std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream stream(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(stream),{}};
}
std::uint64_t integer(const std::vector<std::uint8_t>& bytes,std::size_t offset,unsigned count) {
    std::uint64_t result=0;
    for(unsigned index=0;index<count;++index) result|=static_cast<std::uint64_t>(bytes.at(offset+index))<<(8U*index);
    return result;
}
struct Fixture {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("metroplex-save-bytes-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mplxsave");
    ~Fixture() { std::error_code ec; std::filesystem::remove(path,ec); }
};
}
int main(int argc,char** argv) {
    using namespace metroplex;
    try {
        Fixture fixture;
        auto state=std::make_unique<persistence::WorldSaveState>();
        building::ParcelBuildingSystem parcels(1U);
        building::ParcelFormationInput formation{};
        formation.road_access=1.0; formation.road_id=1U;
        require(parcels.rebuild_dirty(std::span{&formation,1U})==1U,"form fixture parcels");
        state->has_parcel_buildings=true;
        state->parcel_buildings=parcels.capture_persistent_state();
        std::vector<std::uint8_t> expected;
        require(persistence::encode_building_state(state->parcel_buildings,expected),"standalone encoding");
        persistence::SaveError error;
        require(persistence::save_world(fixture.path,*state,nullptr,&error),error.message.c_str());
        const auto bytes=read(fixture.path);
        const auto fingerprints=persistence::authoritative_section_fingerprints(*state);
        const auto section_count=integer(bytes,20,4);
        require(section_count==fingerprints.size()+1U,"section count includes presentation weather");
        bool found=false;
        std::size_t authoritative_index=0;
        for(std::size_t index=0;index<section_count;++index) {
            const auto directory=40U+32U*index;
            const auto id=integer(bytes,directory,4);
            if(id==static_cast<std::uint32_t>(persistence::SaveSectionId::Weather)) continue;
            const auto& fingerprint=fingerprints.at(authoritative_index++);
            const auto offset=static_cast<std::size_t>(integer(bytes,directory+8U,8));
            const auto length=integer(bytes,directory+16U,8);
            require(id==static_cast<std::uint32_t>(fingerprint.id),"section order stable");
            require(length==fingerprint.bytes && integer(bytes,directory+24U,8)==fingerprint.hash,"saved sections equal independently encoded fingerprints");
            if(fingerprint.id!=persistence::SaveSectionId::ParcelBuildings) continue;
            found=true;
            require(bytes.at(offset)==1U && integer(bytes,offset+1U,8)==expected.size(),"building envelope unchanged");
            require(std::vector<std::uint8_t>(bytes.begin()+static_cast<std::ptrdiff_t>(offset+9U),bytes.begin()+static_cast<std::ptrdiff_t>(offset+length))==expected,"building payload is byte-identical");
        }
        require(authoritative_index==fingerprints.size(),"all authoritative sections checked");
        require(found,"building section present");
        require(persistence::save_world(fixture.path,*state,nullptr,&error),"repeat save");
        require(read(fixture.path)==bytes,"repeat save deterministic");
        if(argc==2) { std::ofstream dump(argv[1],std::ios::binary); dump.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())); }
        state->parcel_buildings.parcels.front().id=0U;
        require(!persistence::save_world(fixture.path,*state,nullptr,&error),"invalid buildings still rejected");
        require(error.code==persistence::SaveErrorCode::InvalidRecord,"validation error retained");
        require(read(fixture.path)==bytes,"invalid save preserves existing file");
        require(!std::filesystem::exists(fixture.path.string()+".tmp"),"rejection occurs before temporary write");
        // Regression: ordinary zoning edits can exceed the old decoder's
        // one-million record ceiling. The real decoder budget remains active.
        auto large=std::make_unique<persistence::WorldSaveState>();
        constexpr std::size_t count=1'000'001U;
        large->zoning.designations.resize(count);
        for (std::size_t i=0;i<count;++i) {
            auto& d=large->zoning.designations[i]; d.id=i+1U;
            d.area.minimum_x=static_cast<double>(i); d.area.maximum_x=d.area.minimum_x+1.0;
            d.area.minimum_z=0; d.area.maximum_z=1;
            d.type=land_use::ZoningDesignationType::Residential;
        }
        large->zoning.next_serial=count+1U;
        require(persistence::save_world(fixture.path,*large,nullptr,&error),"save large zoning state");
        auto restored=std::make_unique<persistence::WorldSaveState>();
        require(persistence::load_world(fixture.path,*restored,nullptr,&error),"load zoning beyond old limit");
        require(restored->zoning.designations.size()==count && restored->zoning.designations.back().id==count,
            "large zoning round trip retained every record");
        std::cout<<"World save building byte contracts passed\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
