#include "engine/corridor/corridor_registry.h"
#include "engine/persistence/world_save.h"
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace metroplex;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::uint64_t get(const Bytes& bytes, std::size_t pos, unsigned size) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < size; ++i) value |= std::uint64_t{bytes.at(pos+i)} << (8U*i);
    return value;
}
void put(Bytes& bytes, std::size_t pos, std::uint64_t value, unsigned size) {
    for (unsigned i = 0; i < size; ++i) bytes.at(pos+i) = static_cast<std::uint8_t>(value >> (8U*i));
}
std::uint64_t hash(const Bytes& bytes, std::size_t begin, std::size_t end) {
    std::uint64_t value = 1469598103934665603ULL;
    for (auto i=begin; i<end; ++i) { value ^= bytes.at(i); value *= 1099511628211ULL; }
    return value;
}
void write(const std::filesystem::path& path, Bytes bytes) {
    put(bytes,32,0,8); put(bytes,32,hash(bytes,0,bytes.size()),8);
    std::ofstream file(path,std::ios::binary|std::ios::trunc);
    require(static_cast<bool>(file.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()))),"write fixture");
}
struct Fixture {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("metroplex-ownership-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".mplxsave");
    ~Fixture() { std::error_code error; std::filesystem::remove(path,error); }
};
}
int main() try {
    using namespace corridor;
    require(CorridorDefinition{}.ownership == CorridorOwnership::Public,"default ownership");
    constexpr std::array<std::uint64_t,10> old_hashes = {12567223119284356182ULL,12202602518805713401ULL,
        16625759328726128658ULL,3027125778837879785ULL,17182875487167156063ULL,
        1742639468403635295ULL,18081695370847793300ULL,17241447895002012705ULL,
        7984115243635910512ULL,5543134800036308493ULL};
    const auto& registry = built_in_corridor_registry();
    require(registry.definitions().size()==old_hashes.size()+1U,"existing built-ins and station street covered");
    for (std::size_t i=0;i<old_hashes.size();++i) {
        require(registry.definitions()[i].ownership==CorridorOwnership::Public,"built-in public");
        auto original = registry.definitions()[i];
        original.visual_style.road_appearance = RoadAppearance::Standard;
        require(compile_corridor_definition(original).runtime.content_hash==old_hashes[i],"pre-ownership built-in hash");
    }
    auto definition = registry.definitions().front();
    definition.visual_style.road_appearance = RoadAppearance::Standard;
    const auto public_hash = compile_corridor_definition(definition).runtime.content_hash;
    definition.ownership = CorridorOwnership::Private;
    require(compile_corridor_definition(definition).runtime.content_hash != public_hash,"private changes hash");
    definition.ownership = static_cast<CorridorOwnership>(2);
    require(!compile_corridor_definition(definition).success(),"invalid ownership rejected");
    definition.ownership = CorridorOwnership::Private;
    const auto private_hash = compile_corridor_definition(definition).runtime.content_hash;
    definition.visual_style.road_appearance = RoadAppearance::Station;
    require(compile_corridor_definition(definition).runtime.content_hash != private_hash,"appearance changes hash");
    auto state = std::make_unique<persistence::WorldSaveState>();
    state->corridors.embedded_definitions.push_back(definition);
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    Fixture fixture; persistence::SaveError error;
    require(persistence::save_world(fixture.path,*state,nullptr,&error),error.message.c_str());
    require(persistence::load_world(fixture.path,*loaded,nullptr,&error),error.message.c_str());
    require(loaded->corridors.embedded_definitions.at(0).ownership==CorridorOwnership::Private,"private round trip");
    require(loaded->corridors.embedded_definitions.at(0).visual_style.road_appearance==RoadAppearance::Station,
        "station appearance round trip");
    std::ifstream file(fixture.path,std::ios::binary);
    Bytes bytes{std::istreambuf_iterator<char>(file),{}}; file.close();
    const auto count = get(bytes,20,4);
    std::size_t directory=0;
    for (std::size_t i=0;i<count;++i) {
        const auto entry=40U+32U*i;
        if (get(bytes,entry,4)==static_cast<std::uint32_t>(persistence::SaveSectionId::Corridors)) directory=entry;
    }
    require(directory!=0 && get(bytes,directory+4,4)==3,"corridor section v3");
    const auto start=static_cast<std::size_t>(get(bytes,directory+8,8));
    const auto length=static_cast<std::size_t>(get(bytes,directory+16,8));
    require(get(bytes,start,8)==1 && get(bytes,start+length-8,8)==0,"single definition fixture");
    const auto ownership=start+length-10;
    require(bytes.at(ownership)==1,"private wire value");
    bytes.at(ownership)=2;
    put(bytes,directory+24,hash(bytes,start,start+length),8); write(fixture.path,bytes);
    require(!persistence::load_world(fixture.path,*loaded,nullptr,&error),"invalid wire ownership rejected");
    bytes.at(ownership)=1;
    put(bytes,directory+24,hash(bytes,start,start+length),8);
    put(bytes,directory+4,1,4); write(fixture.path,bytes);
    require(!persistence::load_world(fixture.path,*loaded,nullptr,&error) &&
        error.code==persistence::SaveErrorCode::UnsupportedVersion,"v32 cannot omit ownership");
    bytes.erase(bytes.begin()+static_cast<std::ptrdiff_t>(ownership+1));
    put(bytes,24,bytes.size(),8); put(bytes,directory+4,2,4);
    put(bytes,directory+16,length-1,8); put(bytes,directory+24,hash(bytes,start,start+length-1),8);
    for (std::size_t i=0;i<count;++i) {
        const auto entry=40U+32U*i;
        const auto offset=get(bytes,entry+8,8);
        if (offset>start) put(bytes,entry+8,offset-1,8);
    }
    write(fixture.path,bytes);
    require(persistence::load_world(fixture.path,*loaded,nullptr,&error),error.message.c_str());
    require(loaded->corridors.embedded_definitions.at(0).visual_style.road_appearance==RoadAppearance::Standard,
        "v2 defaults to the standard road appearance");
    bytes.erase(bytes.begin()+static_cast<std::ptrdiff_t>(ownership));
    put(bytes,8,31,4); put(bytes,24,bytes.size(),8); put(bytes,directory+4,1,4);
    put(bytes,directory+16,length-2,8); put(bytes,directory+24,hash(bytes,start,start+length-2),8);
    for (std::size_t i=0;i<count;++i) {
        const auto entry=40U+32U*i;
        const auto offset=get(bytes,entry+8,8);
        if (offset>start) put(bytes,entry+8,offset-1,8);
    }
    write(fixture.path,bytes);
    require(persistence::load_world(fixture.path,*loaded,nullptr,&error),error.message.c_str());
    require(loaded->corridors.embedded_definitions.at(0).ownership==CorridorOwnership::Public,"v31 defaults public");
    require(compile_corridor_definition(loaded->corridors.embedded_definitions.at(0)).runtime.content_hash==public_hash,"legacy hash preserved");
    std::cout << "Corridor ownership tests passed\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
