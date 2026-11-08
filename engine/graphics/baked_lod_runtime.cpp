#include "engine/graphics/baked_lod_runtime.h"
#include "engine/graphics/residential_props.h"
#include "engine/graphics/occluded_mesh_faces.h"
#include <atomic>
#include <bit>
#include <fstream>
#include <memory>
#include <cstring>
#include <cmath>

namespace metroplex::graphics {
namespace {
struct Baked {RoadRenderMesh mesh;unsigned limit=0;std::vector<std::uint32_t> exterior,kept_vertices;std::size_t source_vertices=0;};
std::atomic<std::shared_ptr<const Baked>> installed;
std::uint64_t hash_bytes(const void* bytes,std::size_t count,std::uint64_t hash=1469598103934665603ULL){
    const auto* p=static_cast<const unsigned char*>(bytes);
    for(std::size_t i=0;i<count;++i)hash=(hash^p[i])*1099511628211ULL;
    return hash;
}
std::uint64_t mesh_hash(const RoadRenderMesh& m){
    return hash_bytes(m.indices.data(),m.indices.size()*4,
        hash_bytes(m.vertices.data(),m.vertices.size()*sizeof(RoadRenderVertex)));
}
std::uint64_t file_hash(const std::filesystem::path& file){
    std::ifstream f(file,std::ios::binary);if(!f)return 0;
    std::array<char,16384> bytes;std::uint64_t hash=1469598103934665603ULL;
    while(f){f.read(bytes.data(),bytes.size());hash=hash_bytes(bytes.data(),static_cast<std::size_t>(f.gcount()),hash);}
    return f.eof()?hash:0;
}
bool read_mesh(const std::filesystem::path& file,RoadRenderMesh& mesh,bool exact){
    std::ifstream f(file,std::ios::binary);std::uint32_t h[4]{};f.read(reinterpret_cast<char*>(h),sizeof(h));
    if(!f||h[0]!=0x31444f4cU||h[3]!=sizeof(RoadRenderVertex)||!h[1]||h[1]>50000||!h[2]||h[2]>150000||h[2]%3)return false;
    mesh.vertices.resize(h[1]);mesh.indices.resize(h[2]);mesh.structural_values.assign(h[1],254);
    f.read(reinterpret_cast<char*>(mesh.vertices.data()),h[1]*sizeof(RoadRenderVertex));
    f.read(reinterpret_cast<char*>(mesh.indices.data()),h[2]*4);
    if(!f||f.peek()!=std::char_traits<char>::eof())return false;
    for(auto i:mesh.indices)if(i>=h[1])return false;
    for(const auto& v:mesh.vertices){
        for(float x:v.position)if(!std::isfinite(x)||std::abs(x)>4)return false;
        for(float x:v.road_coordinates)if(!std::isfinite(x)||x<0||x>1)return false;
        for(float x:v.color)if(!std::isfinite(x))return false;
        if(v.road_profile!=0 || (v.authored_texture_id & authored_texture_id_mask)!=0U || v.road_flags!=(exact?0x8000df05U:0x8000df05U|(52U<<24U)) || v.asset_material!=(exact?0U:0x00800080U|1U|(89U<<8U)))return false;
    }
    return true;
}
}
bool initialize_baked_residential_lods(const std::filesystem::path& root){
    installed.store({});
    std::ifstream proof(root/"lod/bicycle.proof");
    std::string magic;unsigned version=0,limit=0;std::uint64_t source=0,candidate=0;
    if(!(proof>>magic>>version>>limit>>source>>candidate)||magic!="METROPLEX_LOD")return false;
    if(!((version==2 && limit>=64 && limit<=127)||(version==3 && limit==0)))return false;
    // Shader and compressed texture dependencies are part of acceptance. An
    // ordinary shader rebuild invalidates the old proof before it is used.
    for(const auto& file:std::array<std::filesystem::path,8>{
        root.parent_path()/"shaders/basic_vs.cso",root.parent_path()/"shaders/aerial_authored_ps.cso",
        root.parent_path()/"shaders/authored_opaque_ps.cso",root/"textures/bc7/buildings/179.dds",
        root/"textures/bc7/buildings/180.dds",root/"textures/bc7/buildings/181.dds",
        root/"textures/buildings/textures.manifest",root.parent_path()/"metroplex.exe"}){
        if(version==3 && file.extension()==".dds")continue;
        std::uint64_t expected=0;if(!(proof>>expected)||!expected||file_hash(file)!=expected)return false;
    }
    std::string trailing;if(proof>>trailing)return false;
    RoadRenderMesh canonical;building::ParcelFootprint footprint{};
    residential_props::Builder builder{canonical,footprint};
    residential_props::bicycle(builder); // no recursive LOD append
    if(mesh_hash(canonical)!=source)return false;
    auto data=std::make_shared<Baked>();data->limit=limit;
    if(!read_mesh(root/"lod/bicycle.mesh",data->mesh,version==3)||mesh_hash(data->mesh)!=candidate)return false;
    if(version==3){
        // Recheck the geometric proof, not only a stored quality score.
        data->exterior=exterior_bicycle_indices(canonical);
        if(data->exterior.empty() || data->exterior.size()>=canonical.indices.size() ||
            mesh_hash(compact_exterior_bicycle(canonical,data->exterior))!=candidate)return false;
        std::vector<bool> used(canonical.vertices.size());for(auto i:data->exterior)used[i]=true;
        for(std::uint32_t i=0;i<used.size();++i)if(used[i])data->kept_vertices.push_back(i);
        data->source_vertices=canonical.vertices.size();
    }
    installed.store(std::move(data));return true;
}
void append_certified_bicycle_lod(RoadRenderMesh& mesh,std::size_t first_vertex,
    std::size_t first_index,std::array<double,3> origin,double yaw){
    const auto data=installed.load();if(!std::isfinite(yaw)||first_index>=mesh.indices.size()||first_vertex>=mesh.vertices.size())return;
    for(double x:origin)if(!std::isfinite(x))return;
    if(!data)return;
    // Both projected and exact-exterior certificates cover only the original
    // opaque, untextured bicycle. Material edits can expose previously hidden
    // faces and must retain the complete source geometry.
    for(std::size_t i=first_vertex;i<mesh.vertices.size();++i){const auto& v=mesh.vertices[i];
        if(v.road_profile||v.asset_material||(v.authored_texture_id & authored_texture_id_mask)||
            v.road_flags!=0x8000df05U||v.color[3]!=1.F)return;
    }
    if(!data->exterior.empty()) {
        // Copy the already transformed ORIGINAL vertices. Rotating a cached
        // float mesh again would introduce a second rounding and break exact
        // equality for placed houses, especially far from the world origin.
        if(mesh.vertices.size()-first_vertex!=data->source_vertices || mesh.structural_values.size()!=mesh.vertices.size())return;
        std::size_t write=first_vertex;
        // Ascending source order makes in-place compaction safe.
        for(auto i:data->kept_vertices){mesh.vertices[write]=mesh.vertices[first_vertex+i];
            mesh.structural_values[write]=mesh.structural_values[first_vertex+i];++write;}
        mesh.vertices.resize(write);mesh.structural_values.resize(write);
        mesh.indices.resize(first_index);
        for(auto i:data->mesh.indices)mesh.indices.push_back(static_cast<std::uint32_t>(first_vertex)+i);
        return;
    }
    const auto angle=std::fmod(std::fmod(yaw,6.283185307179586)+6.283185307179586,6.283185307179586);
    const auto packed_yaw=static_cast<unsigned>(std::lround(angle*(65535./6.283185307179586)))&65535U;
    // A source-only tag also protects this exact bicycle from the legacy
    // generic plant/box card replacement. No proof means no low mesh.
    const auto profile=0xe7000000U|(data->limit<<16U)|packed_yaw;
    for(std::size_t i=first_vertex;i<mesh.vertices.size();++i)mesh.vertices[i].road_profile=profile;
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    for(auto v:data->mesh.vertices){
        const auto x=v.position[0],z=v.position[2];
        v.position[0]=static_cast<float>(origin[0]+x*std::cos(yaw)-z*std::sin(yaw));
        v.position[1]+=static_cast<float>(origin[1]);
        v.position[2]=static_cast<float>(origin[2]+x*std::sin(yaw)+z*std::cos(yaw));
        v.road_profile=profile|0x00800000U;mesh.vertices.push_back(v);mesh.structural_values.push_back(254);
    }
    for(auto i:data->mesh.indices)mesh.indices.push_back(first+i);
}
}
