#pragma once
#include "engine/graphics/road_render.h"
#include <cstring>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace metroplex::graphics {
// Lossless GPU storage: positions remain float32, and every other vertex
// attribute is shared only when all its original bits match.
struct TileDictionaryVertex { float position[3]; std::uint32_t attribute; };
struct TileDictionaryAttribute {
    std::array<std::uint32_t,10> words{};
    bool operator==(const TileDictionaryAttribute&) const = default;
};
static_assert(sizeof(RoadRenderVertex)==52 && sizeof(TileDictionaryVertex)==16 &&
    sizeof(TileDictionaryAttribute)==40);
struct TileDictionaryAttributeHash {
    std::size_t operator()(const TileDictionaryAttribute& value) const noexcept {
        std::uint64_t hash=1469598103934665603ULL;
        for(auto word:value.words)hash=(hash^word)*1099511628211ULL;
        return static_cast<std::size_t>(hash);
    }
};
struct TileVertexDictionary {
    std::vector<TileDictionaryVertex> vertices;
    std::vector<TileDictionaryAttribute> attributes;
    bool surface_tags_packed = false;
    [[nodiscard]] std::size_t bytes() const noexcept {
        return vertices.size()*sizeof(TileDictionaryVertex)+attributes.size()*sizeof(TileDictionaryAttribute);
    }
};
inline TileVertexDictionary build_tile_vertex_dictionary(std::span<const RoadRenderVertex> source) {
    TileVertexDictionary result;result.vertices.reserve(source.size());
    // Slots refer to the insertion-ordered attributes, avoiding a separately
    // allocated hash node (and a duplicate 40-byte key) for every attribute.
    // Grow with unique attributes rather than the source vertex count.
    std::vector<std::uint32_t> entries(16U,UINT32_MAX);
    const auto hash_attribute=[](const TileDictionaryAttribute& attribute) {
        auto hash=static_cast<std::uint64_t>(TileDictionaryAttributeHash{}(attribute));
        hash^=hash>>33U;hash*=0xff51afd7ed558ccdULL;hash^=hash>>33U;
        return static_cast<std::size_t>(hash);
    };
    TileDictionaryAttribute previous{};std::uint32_t previous_index=0;bool have_previous=false;
    for(const auto& vertex:source) {
        TileDictionaryAttribute attribute;
        std::memcpy(attribute.words.data(),reinterpret_cast<const std::byte*>(&vertex)+
            offsetof(RoadRenderVertex,color),sizeof(attribute));
        std::uint32_t index;
        if(have_previous && attribute==previous)index=previous_index;
        else {
            if(result.attributes.size()>=std::numeric_limits<std::uint32_t>::max())
                throw std::overflow_error("Tile attribute dictionary exceeds index range");
            if(result.attributes.size()+1U>entries.size()/2U) {
                entries.assign(entries.size()*2U,UINT32_MAX);
                for(std::size_t i=0;i<result.attributes.size();++i) {
                    auto slot=hash_attribute(result.attributes[i])&(entries.size()-1U);
                    while(entries[slot]!=UINT32_MAX)slot=(slot+1U)&(entries.size()-1U);
                    entries[slot]=static_cast<std::uint32_t>(i);
                }
            }
            auto slot=hash_attribute(attribute)&(entries.size()-1U);
            while(entries[slot]!=UINT32_MAX && !(result.attributes[entries[slot]]==attribute))
                slot=(slot+1U)&(entries.size()-1U);
            if(entries[slot]==UINT32_MAX) {
                entries[slot]=static_cast<std::uint32_t>(result.attributes.size());
                result.attributes.push_back(attribute);
            }
            index=entries[slot];
            previous=attribute;previous_index=index;have_previous=true;
        }
        TileDictionaryVertex packed{};
        std::memcpy(packed.position,vertex.position,sizeof(packed.position));packed.attribute=index;
        result.vertices.push_back(packed);
    }
    return result;
}
inline RoadRenderVertex decode_tile_dictionary_vertex(const TileVertexDictionary& dictionary,std::size_t index) {
    const auto& packed=dictionary.vertices.at(index);
    const auto attribute_index=dictionary.surface_tags_packed ? packed.attribute&0x00ffffffU : packed.attribute;
    const auto& attribute=dictionary.attributes.at(attribute_index);
    RoadRenderVertex result{};
    std::memcpy(result.position,packed.position,sizeof(packed.position));
    std::memcpy(reinterpret_cast<std::byte*>(&result)+offsetof(RoadRenderVertex,color),
        attribute.words.data(),sizeof(attribute));return result;
}
}
