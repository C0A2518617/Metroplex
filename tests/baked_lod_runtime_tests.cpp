#include "engine/graphics/baked_lod_runtime.h"
#include "engine/graphics/residential_props.h"
#include "engine/graphics/occluded_mesh_faces.h"
#include <chrono>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

using namespace metroplex;
namespace fs=std::filesystem;
namespace {
void require(bool condition){if(!condition)throw std::runtime_error("baked LOD validation regression");}
std::uint64_t hash(const std::vector<char>& bytes,std::uint64_t value=1469598103934665603ULL){
    for(unsigned char c:bytes)value=(value^c)*1099511628211ULL;return value;
}
template<class T> std::vector<char> bytes(const std::vector<T>& values){
    const auto* p=reinterpret_cast<const char*>(values.data());return {p,p+values.size()*sizeof(T)};
}
void write(const fs::path& p,const std::vector<char>& data){
    fs::create_directories(p.parent_path());std::ofstream f(p,std::ios::binary);f.write(data.data(),data.size());require(bool(f));
}
}
int main(){
    const auto root=fs::temp_directory_path()/("metroplex-lod-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try {
        graphics::RoadRenderMesh source;building::ParcelFootprint footprint{};
        graphics::residential_props::Builder builder{source,footprint};graphics::residential_props::bicycle(builder);
        const auto original=source;
        graphics::RoadRenderMesh nested;
        graphics::residential_props::Builder boxes{nested,footprint};
        boxes.box({0,0,0},{4,4,4},{.5F,.5F,.5F,1});
        boxes.box({0,0,0},{1,1,1},{.1F,.1F,.1F,1});
        require(graphics::exterior_bicycle_indices(nested).size()==36);
        auto inward=nested;
        for(unsigned i=0;i<36;i+=3)std::swap(inward.indices[i+1],inward.indices[i+2]);
        require(graphics::exterior_bicycle_indices(inward).size()==inward.indices.size());
        auto transparent=nested;transparent.vertices[0].asset_material=1;
        require(graphics::exterior_bicycle_indices(transparent).size()==transparent.indices.size());
        // An open shell is not an occluding solid.
        nested.indices.erase(nested.indices.begin(),nested.indices.begin()+6);
        require(graphics::exterior_bicycle_indices(nested).size()==nested.indices.size());
        require(!graphics::initialize_baked_residential_lods(root/"assets"));
        graphics::append_certified_bicycle_lod(source,0,0,{0,0,0},0);
        require(source.indices==original.indices && source.vertices.size()==original.vertices.size());
        require(source.vertices.front().road_profile==0);
        graphics::RoadRenderMesh candidate;candidate.vertices.assign(original.vertices.begin(),original.vertices.begin()+3);
        candidate.indices={0,1,2};
        for(auto& v:candidate.vertices){v.road_profile=0;v.road_flags=0x8000df05U|(52U<<24U);v.asset_material=0x00800080U|1U|(89U<<8U);}
        const auto vb=bytes(candidate.vertices),ib=bytes(candidate.indices);
        std::vector<std::uint32_t> header{0x31444f4cU,3,3,48};auto file=bytes(header);
        file.insert(file.end(),vb.begin(),vb.end());file.insert(file.end(),ib.begin(),ib.end());
        write(root/"assets/lod/bicycle.mesh",file);
        const std::vector<fs::path> dependencies{"shaders/basic_vs.cso","shaders/aerial_authored_ps.cso","shaders/authored_opaque_ps.cso",
            "assets/textures/bc7/buildings/179.dds","assets/textures/bc7/buildings/180.dds","assets/textures/bc7/buildings/181.dds",
            "assets/textures/buildings/textures.manifest","metroplex.exe"};
        for(const auto& p:dependencies)write(root/p,{'t','e','s','t'});
        {
            std::ofstream proof(root/"assets/lod/bicycle.proof");
            proof<<"METROPLEX_LOD 2 64 "<<hash(bytes(original.indices),hash(bytes(original.vertices)))<<' '<<hash(ib,hash(vb));
            for(std::size_t i=0;i<dependencies.size();++i)proof<<' '<<hash({'t','e','s','t'});
        }
        require(graphics::initialize_baked_residential_lods(root/"assets"));
        source=original;graphics::append_certified_bicycle_lod(source,0,0,{10,20,30},.7);
        require(source.vertices.size()==original.vertices.size()+3);
        require((source.vertices.back().road_profile&0xff800000U)==0xe7800000U);
        write(root/dependencies[0],{'n','e','w'});
        require(!graphics::initialize_baked_residential_lods(root/"assets"));
        source=original;graphics::append_certified_bicycle_lod(source,0,0,{0,0,0},0);
        require(source.vertices.size()==original.vertices.size());
        write(root/dependencies[0],{'t','e','s','t'});
        file.pop_back();write(root/"assets/lod/bicycle.mesh",file);
        require(!graphics::initialize_baked_residential_lods(root/"assets"));
        const auto exterior=graphics::exterior_bicycle_indices(original);
        require(!exterior.empty() && exterior.size()<original.indices.size());
        const auto exact=graphics::compact_exterior_bicycle(original,exterior);
        const auto exact_vertices=bytes(exact.vertices),exact_indices=bytes(exact.indices);
        header={0x31444f4cU,static_cast<std::uint32_t>(exact.vertices.size()),static_cast<std::uint32_t>(exact.indices.size()),48};
        file=bytes(header);file.insert(file.end(),exact_vertices.begin(),exact_vertices.end());file.insert(file.end(),exact_indices.begin(),exact_indices.end());
        write(root/"assets/lod/bicycle.mesh",file);
        {
            std::ofstream proof(root/"assets/lod/bicycle.proof");
            proof<<"METROPLEX_LOD 3 0 "<<hash(bytes(original.indices),hash(bytes(original.vertices)))<<' '<<hash(exact_indices,hash(exact_vertices));
            for(const auto& dependency:dependencies)if(dependency.extension()!=".dds")proof<<' '<<hash({'t','e','s','t'});
        }
        require(graphics::initialize_baked_residential_lods(root/"assets"));
        source=original;
        for(auto& v:source.vertices){v.position[0]+=123456.F;v.position[2]-=345678.F;}
        const auto transformed=source;
        graphics::append_certified_bicycle_lod(source,0,0,{0,0,0},.37);
        require(source.indices.size()==exterior.size());
        for(std::size_t i=0;i<exterior.size();++i)
            require(std::memcmp(&source.vertices[source.indices[i]],&transformed.vertices[exterior[i]],sizeof(graphics::RoadRenderVertex))==0);
        fs::remove_all(root);return 0;
    } catch(...) { fs::remove_all(root);return 1; }
}
