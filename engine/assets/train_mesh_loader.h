#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace metroplex::assets {
struct TrainMeshVertex { std::array<float,3> position{}, normal{}; std::array<float,2> uv{}; };
struct TrainMeshMaterial {
    std::string name;
    std::array<float,4> color{};
    float metallic=0, roughness=0, emission=0, alpha_cutoff=0;
    std::int32_t image=-1;
};
struct TrainMeshImage {
    std::string name, mime;
    std::uint32_t texture_id=0;
    std::vector<std::uint8_t> bytes;
};
struct TrainMeshPrimitive { std::int32_t material=-1; std::vector<TrainMeshVertex> vertices; std::vector<std::uint32_t> indices; };
struct TrainMeshNode { std::string name; std::array<float,3> translation{},scale{}; std::array<float,4> rotation{}; std::vector<TrainMeshPrimitive> primitives; };
struct TrainMeshAsset { std::vector<TrainMeshMaterial> materials; std::vector<TrainMeshImage> images; std::vector<TrainMeshNode> nodes; };
namespace train_mesh_detail {
class Reader {
public:
    explicit Reader(std::vector<std::uint8_t> value): bytes_(std::move(value)) {}
    bool u16(std::uint16_t& v) { std::uint32_t t=0; if(!number(t,2)) return false; v=static_cast<std::uint16_t>(t); return true; }
    bool u32(std::uint32_t& v) { return number(v,4); }
    bool f32(float& v) { std::uint32_t raw=0; if(!u32(raw))return false; v=std::bit_cast<float>(raw); return std::isfinite(v); }
    bool string(std::string& v) { std::uint16_t n=0; if(!u16(n)||n>remaining())return false; v.assign(reinterpret_cast<const char*>(bytes_.data()+offset_),n); offset_+=n;return true; }
    bool bytes(std::vector<std::uint8_t>& v,std::uint32_t n) { if(n>remaining())return false; v.assign(bytes_.begin()+static_cast<std::ptrdiff_t>(offset_),bytes_.begin()+static_cast<std::ptrdiff_t>(offset_+n));offset_+=n;return true; }
    std::size_t remaining() const { return bytes_.size()-offset_; }
private:
    bool number(std::uint32_t& v,unsigned n) { if(n>remaining())return false; v=0;for(unsigned i=0;i<n;++i)v|=std::uint32_t(bytes_[offset_++])<<(8U*i);return true; }
    std::vector<std::uint8_t> bytes_; std::size_t offset_=0;
};
}
// Decode into a temporary so malformed files never mutate a live asset.
inline bool load_train_mesh(const std::filesystem::path& path,TrainMeshAsset& output,std::string* error=nullptr) {
    const auto fail=[&](const char* message){if(error)*error=message;return false;};
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file)return fail("cannot open train mesh");
    const auto length=file.tellg();
    if(length<16 || length>std::streamoff(256U*1024U*1024U))return fail("invalid train mesh size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length)); file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(data.data()),length))return fail("truncated train mesh");
    train_mesh_detail::Reader r(std::move(data)); std::uint32_t magic=0, materials=0,images=0,nodes=0;
    if(!r.u32(magic)||(magic!=0x314e544dU&&magic!=0x324e544dU)||!r.u32(materials)||!r.u32(images)||!r.u32(nodes)||
       materials>1024||images>1024||nodes>256)return fail("invalid train mesh header");
    const bool version_two=magic==0x324e544dU;
    TrainMeshAsset asset; asset.materials.resize(materials); asset.images.resize(images); asset.nodes.resize(nodes);
    for(auto& material:asset.materials) {
        std::uint32_t image=0;if(!r.string(material.name))return fail("invalid material name");
        for(auto& value:material.color)if(!r.f32(value))return fail("invalid material color");
        if(!r.f32(material.metallic)||!r.f32(material.roughness)||!r.u32(image))return fail("invalid material");
        if(version_two&&(!r.f32(material.emission)||!r.f32(material.alpha_cutoff)))return fail("invalid material effects");
        material.image=std::bit_cast<std::int32_t>(image);
        if(material.image < -1 || (material.image>=0 && static_cast<std::uint32_t>(material.image)>=images))return fail("invalid texture reference");
    }
    for(auto& image:asset.images) {
        std::uint32_t n=0;
        if(!r.string(image.name)||!r.string(image.mime)||
            (version_two&&!r.u32(image.texture_id))||!r.u32(n)||!r.bytes(image.bytes,n))return fail("invalid image");
    }
    std::uint64_t total_vertices=0,total_indices=0;
    for(auto& node:asset.nodes) {
        std::uint32_t count=0;if(!r.string(node.name))return fail("invalid node");
        for(auto& v:node.translation)if(!r.f32(v))return fail("invalid translation");
        for(auto& v:node.rotation)if(!r.f32(v))return fail("invalid rotation");
        for(auto& v:node.scale)if(!r.f32(v))return fail("invalid scale");
        if(!r.u32(count)||count>4096)return fail("invalid primitive count"); node.primitives.resize(count);
        for(auto& prim:node.primitives) {
            std::uint32_t mat=0,nv=0,ni=0;
            if(!r.u32(mat)||!r.u32(nv)||!r.u32(ni))return fail("invalid primitive");
            prim.material=std::bit_cast<std::int32_t>(mat);
            if(prim.material < -1 || (prim.material>=0 && static_cast<std::uint32_t>(prim.material)>=materials) || ni%3U!=0 ||
                (total_vertices+=nv)>4000000 || (total_indices+=ni)>12000000 ||
                static_cast<std::uint64_t>(nv)*32U+static_cast<std::uint64_t>(ni)*4U>r.remaining())return fail("primitive bounds");
            prim.vertices.resize(nv); prim.indices.resize(ni);
            for(auto& v:prim.vertices) {for(auto& p:v.position)if(!r.f32(p))return fail("invalid vertex");for(auto& n:v.normal)if(!r.f32(n))return fail("invalid normal");for(auto& u:v.uv)if(!r.f32(u))return fail("invalid UV");}
            for(auto& i:prim.indices)if(!r.u32(i)||i>=nv)return fail("invalid triangle index");
        }
    }
    if(r.remaining()!=0)return fail("trailing train mesh data");
    output=std::move(asset);if(error)error->clear();return true;
}
}
