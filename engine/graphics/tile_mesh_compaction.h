#pragma once
#include "engine/graphics/tile_vertex_dictionary.h"
#include <bit>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
// A tile with at most 2^24 attribute records has eight unused index bits.
// Fold the full surface tag into those bits; oversized tiles use the ordinary
// vertex format instead. The old, separately stored tag stream remains a CPU
// verification aid only and is never uploaded for this representation.
inline bool pack_tile_surface_tags(TileVertexDictionary& dictionary,
    std::span<const std::uint8_t> tags) {
    if(dictionary.surface_tags_packed || tags.size()!=dictionary.vertices.size() ||
        dictionary.attributes.size()>0x01000000U) return false;
    for(const auto& vertex:dictionary.vertices)
        if(vertex.attribute>=dictionary.attributes.size()) return false;
    for(std::size_t i=0;i<tags.size();++i)
        dictionary.vertices[i].attribute|=static_cast<std::uint32_t>(tags[i])<<24U;
    dictionary.surface_tags_packed=true;
    return true;
}
struct TileStyleHash {
    std::size_t operator()(const std::array<std::uint32_t,8>& words) const noexcept {
        std::uint64_t hash=1469598103934665603ULL;
        for (auto word:words) hash=(hash^word)*1099511628211ULL;
        return static_cast<std::size_t>(hash);
    }
};
// Attribute records store exact UV bits and a word offset into a shared
// colour/material palette. The GPU reconstructs the original ten words.
inline std::vector<std::uint32_t> pack_tile_attributes(std::span<const TileDictionaryAttribute> attributes) {
    std::vector<std::uint32_t> words(attributes.size()*3U);
    std::unordered_map<std::array<std::uint32_t,8>,std::uint32_t,TileStyleHash> styles;
    styles.reserve(std::min<std::size_t>(attributes.size(),4096U));
    for (std::size_t i=0;i<attributes.size();++i) {
        const auto& a=attributes[i].words;
        const std::array style{a[0],a[1],a[2],a[3],a[6],a[7],a[8],a[9]};
        if (words.size()>UINT32_MAX/sizeof(std::uint32_t)-style.size())
            throw std::overflow_error("tile attribute palette exceeds GPU address range");
        const auto [entry,inserted]=styles.try_emplace(style,static_cast<std::uint32_t>(words.size()));
        if (inserted) words.insert(words.end(),style.begin(),style.end());
        words[i*3U]=a[4];words[i*3U+1U]=a[5];words[i*3U+2U]=entry->second;
    }
    return words;
}
inline TileDictionaryAttribute decode_packed_tile_attribute(const std::vector<std::uint32_t>& words,std::size_t index) {
    TileDictionaryAttribute result;
    const auto style=words.at(index*3U+2U);
    for (std::size_t i=0;i<4U;++i) result.words[i]=words.at(style+i);
    result.words[4]=words.at(index*3U);result.words[5]=words.at(index*3U+1U);
    for (std::size_t i=0;i<4U;++i) result.words[6U+i]=words.at(style+4U+i);
    return result;
}
// Storage-only welding. Equality includes every original float/material bit
// and the independently supplied surface tag. Index order and draw ranges do
// not change; neither vertex quantisation nor geometric simplification occurs.
struct CompactedTileMesh {
    TileVertexDictionary dictionary;
    std::vector<std::uint32_t> attribute_words;
    std::vector<std::uint8_t> surface_tags;
    std::vector<std::uint16_t> indices16;
    std::vector<std::uint32_t> indices32;
    bool narrow_indices = false;
    // A shared extruded-quad shape represents eight equal-material corners
    // using four footprint points, two heights and one attribute. Index order
    // is unchanged. Original float bits are copied, never quantised.
    std::vector<std::uint32_t> shared_shape_words, shared_shape_indices;
    std::size_t shared_shapes = 0;
    [[nodiscard]] bool shared_shape_mode() const noexcept { return !shared_shape_words.empty(); }
    [[nodiscard]] std::span<const std::byte> gpu_vertices() const noexcept {
        return shared_shape_mode() ? std::span<const std::byte>{} : std::as_bytes(std::span(dictionary.vertices));
    }
    [[nodiscard]] std::span<const std::byte> gpu_attributes() const noexcept {
        return std::as_bytes(shared_shape_mode() ? std::span(shared_shape_words) : std::span(attribute_words));
    }
    [[nodiscard]] std::span<const std::byte> index_bytes() const noexcept {
        if (shared_shape_mode()) return std::as_bytes(std::span(shared_shape_indices));
        return narrow_indices ? std::as_bytes(std::span(indices16)) : std::as_bytes(std::span(indices32));
    }
    [[nodiscard]] std::size_t vertex_bytes() const noexcept {
        return gpu_vertices().size()+gpu_attributes().size();
    }
    [[nodiscard]] std::size_t bytes() const noexcept {
        return vertex_bytes()+gpu_surface_tags().size()+index_bytes().size();
    }
    [[nodiscard]] std::span<const std::uint8_t> gpu_surface_tags() const noexcept {
        return dictionary.surface_tags_packed ? std::span<const std::uint8_t>{} : std::span(surface_tags);
    }
};
// Index high bit selects the shared shape; low three bits select its corner.
// Header offsets are in uint32 words relative to the single SRV.
inline void share_tile_shapes(CompactedTileMesh& mesh) {
    if (!mesh.dictionary.surface_tags_packed || mesh.dictionary.vertices.size()>=0x10000000U) return;
    const auto& vertices=mesh.dictionary.vertices;
    std::vector<std::uint32_t> remap(vertices.size()), ordinary, shapes;
    const auto bits=[](float value) { return std::bit_cast<std::uint32_t>(value); };
    for (std::size_t i=0; i<vertices.size();) {
        bool box=i+8U<=vertices.size();
        if (box) for (std::size_t j=0; j<8U; ++j) {
            const auto& v=vertices[i+j];
            box=box && v.attribute==vertices[i].attribute &&
                bits(v.position[1])==bits(vertices[i+(j<4U ? 0U : 4U)].position[1]) &&
                bits(v.position[0])==bits(vertices[i+j%4U].position[0]) &&
                bits(v.position[2])==bits(vertices[i+j%4U].position[2]);
        }
        if (box) {
            const auto id=static_cast<std::uint32_t>(shapes.size()/11U);
            for (std::size_t j=0; j<4U; ++j) {
                shapes.push_back(bits(vertices[i+j].position[0]));
                shapes.push_back(bits(vertices[i+j].position[2]));
            }
            shapes.push_back(bits(vertices[i].position[1]));
            shapes.push_back(bits(vertices[i+4U].position[1]));
            shapes.push_back(vertices[i].attribute);
            for (std::uint32_t j=0;j<8U;++j) remap[i+j]=0x80000000U|(id<<3U)|j;
            i+=8U;
        } else {
            remap[i]=static_cast<std::uint32_t>(ordinary.size()/4U);
            for (float v:vertices[i].position) ordinary.push_back(bits(v));
            ordinary.push_back(vertices[i].attribute);++i;
        }
    }
    if (shapes.empty()) return;
    const auto indices=mesh.narrow_indices ? mesh.indices16.size() : mesh.indices32.size();
    const auto words=3U+ordinary.size()+shapes.size()+mesh.attribute_words.size();
    if ((words+indices)*sizeof(std::uint32_t)>=mesh.bytes()) return;
    auto& out=mesh.shared_shape_words;
    out={3U,static_cast<std::uint32_t>(3U+ordinary.size()),
        static_cast<std::uint32_t>(3U+ordinary.size()+shapes.size())};
    out.insert(out.end(),ordinary.begin(),ordinary.end());
    out.insert(out.end(),shapes.begin(),shapes.end());
    out.insert(out.end(),mesh.attribute_words.begin(),mesh.attribute_words.end());
    mesh.shared_shape_indices.reserve(indices);
    if (mesh.narrow_indices) for (auto index:mesh.indices16) mesh.shared_shape_indices.push_back(remap.at(index));
    else for (auto index:mesh.indices32) mesh.shared_shape_indices.push_back(remap.at(index));
    mesh.shared_shapes=shapes.size()/11U;
}

inline TileDictionaryVertex decode_shared_tile_vertex(const CompactedTileMesh& mesh, std::uint32_t index) {
    const auto& words=mesh.shared_shape_words;
    TileDictionaryVertex result{};
    if (index&0x80000000U) {
        const auto record=words.at(1)+((index&0x7fffffffU)>>3U)*11U;
        result.position[0]=std::bit_cast<float>(words.at(record+(index&3U)*2U));
        result.position[2]=std::bit_cast<float>(words.at(record+(index&3U)*2U+1U));
        result.position[1]=std::bit_cast<float>(words.at(record+8U+((index>>2U)&1U)));
        result.attribute=words.at(record+10U);
    } else {
        const auto record=words.at(0)+index*4U;
        for (std::size_t j=0;j<3U;++j)result.position[j]=std::bit_cast<float>(words.at(record+j));
        result.attribute=words.at(record+3U);
    }
    return result;
}
inline CompactedTileMesh compact_tile_mesh(std::span<const RoadRenderVertex> source_vertices,
    std::span<const std::uint32_t> source_indices, std::span<const std::uint8_t> tags,
    bool encode_shared_shapes = true) {
    if (tags.size()!=source_vertices.size() || source_vertices.size()>=UINT32_MAX)
        throw std::invalid_argument("invalid tile compaction streams");
    CompactedTileMesh result;
    result.dictionary=build_tile_vertex_dictionary(source_vertices);
    auto& vertices=result.dictionary.vertices;
    if (vertices.empty()) {
        if (!source_indices.empty()) throw std::invalid_argument("tile index without vertices");
        return result;
    }
    // A flat table bounds temporary storage to one tile and avoids a heap
    // allocation for every source vertex. Stored indices refer to the compact
    // prefix, which can safely be written in place during the forward scan.
    const auto table_size=std::bit_ceil(vertices.size()*std::size_t{2});
    std::vector<std::uint32_t> table(table_size,UINT32_MAX);
    std::vector<std::uint32_t> remap(vertices.size());
    result.surface_tags.reserve(vertices.size());
    std::uint32_t unique=0;
    for (std::size_t i=0;i<vertices.size();++i) {
        const auto vertex=vertices[i];
        std::array<std::uint32_t,4> words{};
        std::memcpy(words.data(),&vertex,sizeof(vertex));
        std::uint64_t hash=1469598103934665603ULL;
        for (auto word:words) hash=(hash^word)*1099511628211ULL;
        hash=(hash^tags[i])*1099511628211ULL;
        hash^=hash>>33U;hash*=0xff51afd7ed558ccdULL;hash^=hash>>33U;
        auto slot=static_cast<std::size_t>(hash)&(table_size-1U);
        while (table[slot]!=UINT32_MAX &&
            (result.surface_tags[table[slot]]!=tags[i] ||
             std::memcmp(&vertices[table[slot]],&vertex,sizeof(vertex))!=0))
            slot=(slot+1U)&(table_size-1U);
        if (table[slot]==UINT32_MAX) {
            table[slot]=unique;vertices[unique++]=vertex;
            result.surface_tags.push_back(tags[i]);
        }
        remap[i]=table[slot];
    }
    vertices.resize(unique);
    result.attribute_words=pack_tile_attributes(result.dictionary.attributes);
    result.narrow_indices=unique<=65536U;
    if (result.narrow_indices) result.indices16.reserve(source_indices.size());
    else result.indices32.reserve(source_indices.size());
    for (auto index:source_indices) {
        if (index>=remap.size()) throw std::invalid_argument("tile index out of range");
        if (result.narrow_indices) result.indices16.push_back(static_cast<std::uint16_t>(remap[index]));
        else result.indices32.push_back(remap[index]);
    }
    pack_tile_surface_tags(result.dictionary,result.surface_tags);
    if (encode_shared_shapes) share_tile_shapes(result);
    return result;
}
inline CompactedTileMesh compact_tile_mesh(const RoadRenderMesh& mesh,
    std::span<const std::uint8_t> tags) {
    return compact_tile_mesh(mesh.vertices,mesh.indices,tags);
}
}
