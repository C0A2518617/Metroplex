#pragma once

#include "engine/graphics/vegetation_visibility.h"
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>

namespace metroplex::graphics {

// Immutable worker-produced payloads. A tile/LOD owns its four prototype
// variants, exact readiness metadata and conservative spatial draw ranges.
// Shared identity survives camera publications, allowing resident GPU buffers
// to survive as well. No live terrain or renderer state is referenced here.
struct PreparedVegetationTile {
    TerrainVegetationTileId id{};
    std::uint32_t lod=0U;
    std::vector<TerrainVegetationInstance> packed_instances;
    std::array<std::span<const TerrainVegetationInstance>,4U> instances;
    std::array<std::vector<VegetationVisibilityChunk>,4U> chunks;
    // Worker reuse validation maps canonical source order to spatial GPU
    // order without sorting/copying unchanged records again. Never uploaded.
    std::array<std::vector<std::uint32_t>,4U> canonical_to_spatial;
    std::uint64_t content_hash=0U;

    PreparedVegetationTile()=default;
    PreparedVegetationTile(const PreparedVegetationTile& source)
        : id(source.id),lod(source.lod),packed_instances(source.packed_instances),
          chunks(source.chunks),canonical_to_spatial(source.canonical_to_spatial),
          content_hash(source.content_hash) {
        std::size_t offset=0U;
        for(std::size_t variant=0U;variant<4U;++variant) {
            instances[variant]=std::span<const TerrainVegetationInstance>(packed_instances).subspan(
                offset,source.instances[variant].size());
            offset+=source.instances[variant].size();
        }
    }
    PreparedVegetationTile& operator=(const PreparedVegetationTile&)=delete;
    PreparedVegetationTile(PreparedVegetationTile&&)=delete;
    PreparedVegetationTile& operator=(PreparedVegetationTile&&)=delete;
};

struct PreparedVegetationScene {
    std::vector<std::shared_ptr<const PreparedVegetationTile>> tiles;
    std::size_t instance_count=0U;
};

inline constexpr std::size_t prepared_vegetation_visibility_chunk_size=64U;

namespace vegetation_render_detail {
inline std::uint32_t morton_cell(const TerrainVegetationInstance& tree,
    TerrainVegetationTileId tile) noexcept {
    const auto cell=[](float position,std::int32_t coordinate) {
        const double local=(static_cast<double>(position)-static_cast<double>(coordinate)*512.0)/16.0;
        // Production trees are finite and belong to this canonical tile; the
        // clamp also gives boundary/diagnostic records a deterministic order.
        return static_cast<std::uint32_t>(std::isfinite(local)?std::clamp(std::floor(local),0.0,31.0):0.0);
    };
    const auto x=cell(tree.position[0],tile.x),z=cell(tree.position[2],tile.z);
    std::uint32_t key=0U;
    for(std::uint32_t bit=0U;bit<5U;++bit) {
        key|=((x>>bit)&1U)<<(2U*bit);
        key|=((z>>bit)&1U)<<(2U*bit+1U);
    }
    return key;
}

inline void spatially_order(std::vector<TerrainVegetationInstance>& instances,
    std::vector<std::uint32_t>& mapping,TerrainVegetationTileId tile_id) {
    mapping.resize(instances.size());
    std::vector<std::pair<std::uint32_t,std::uint32_t>> order;
    order.reserve(instances.size());
    for(std::size_t i=0U;i<instances.size();++i)
        order.emplace_back(morton_cell(instances[i],tile_id),static_cast<std::uint32_t>(i));
    std::sort(order.begin(),order.end(),[&](const auto& left,const auto& right) {
        if(left.first!=right.first) return left.first<right.first;
        const auto left_id=instances[left.second].stable_id,right_id=instances[right.second].stable_id;
        return left_id!=right_id?left_id<right_id:left.second<right.second;
    });
    std::vector<TerrainVegetationInstance> sorted;
    sorted.reserve(instances.size());
    for(const auto& entry:order) {
        mapping[entry.second]=static_cast<std::uint32_t>(sorted.size());
        sorted.push_back(instances[entry.second]);
    }
    instances=std::move(sorted);
}
} // namespace vegetation_render_detail

// Canonical tree identity belongs to one spatial tile. Resolve all resident
// LODs together per tile, keeping readiness scratch storage proportional to a
// single tile instead of the multi-million-instance scene. Publications have
// already resolved overlapping camera regions newest-first.
[[nodiscard]] inline std::shared_ptr<const PreparedVegetationScene>
prepare_vegetation_render_scene(std::span<const TerrainVegetationTile> tiles,
    const std::shared_ptr<const PreparedVegetationScene>& previous={}) {
    using Coordinate=std::array<std::int32_t,2U>;
    using Layers=std::array<const TerrainVegetationTile*,3U>;
    std::map<Coordinate,Layers> groups;
    for(const auto& tile:tiles) {
        if(tile.instances.empty()) continue;
        const auto lod=(tile.instances.front().land_cover>>8U)&3U;
        if(lod<3U) {
            auto& layer=groups[{tile.id.x,tile.id.z}][lod];
            if(!layer) layer=&tile; // Deterministic first-owner duplicate guard.
        }
    }
    using TileKey=std::array<std::int32_t,3U>;
    std::map<TileKey,std::shared_ptr<const PreparedVegetationTile>> reusable;
    if(previous) for(const auto& tile:previous->tiles)
        reusable.emplace(TileKey{tile->id.x,tile->id.z,static_cast<std::int32_t>(tile->lod)},tile);

    auto result=std::make_shared<PreparedVegetationScene>();
    result->tiles.reserve(tiles.size());
    std::unordered_map<std::uint64_t,std::uint8_t> readiness;
    for(const auto& [coordinate,layers]:groups) {
        readiness.clear();
        std::size_t maximum_instances=0U;
        std::uint8_t layer_mask=0U;
        for(std::size_t lod=0U;lod<layers.size();++lod) if(layers[lod]) {
            maximum_instances=std::max(maximum_instances,layers[lod]->instances.size());
            layer_mask|=static_cast<std::uint8_t>(1U<<lod);
        }
        const bool single_lod=std::has_single_bit(layer_mask);
        if(!single_lod) {
            readiness.reserve(maximum_instances);
            for(std::size_t lod=0U;lod<layers.size();++lod) if(layers[lod])
                for(const auto& instance:layers[lod]->instances)
                    readiness[instance.stable_id]|=static_cast<std::uint8_t>(1U<<lod);
        }

        for(std::uint32_t lod=0U;lod<layers.size();++lod) {
            const auto* source=layers[lod];
            if(!source) continue;
            const TileKey key{coordinate[0],coordinate[1],static_cast<std::int32_t>(lod)};
            const auto old=reusable.find(key);
            const PreparedVegetationTile* candidate=old==reusable.end()?nullptr:old->second.get();
            bool identical=candidate!=nullptr;
            std::array<std::size_t,4U> counts{};
            std::uint64_t hash=14695981039346656037ULL;
            const auto encoded=[&](TerrainVegetationInstance instance) {
                instance.land_cover=(instance.land_cover&~terrain_vegetation_ready_mask_bits)|
                    (static_cast<std::uint32_t>(single_lod?layer_mask:readiness.at(instance.stable_id))<<
                        terrain_vegetation_ready_mask_shift);
                return instance;
            };
            for(const auto& instance:source->instances) {
                const auto ready=encoded(instance);
                // All instance fields occupy the 32-byte shader record; using
                // bit representations also distinguishes signed zero/NaNs.
                const auto words=std::bit_cast<std::array<std::uint32_t,8U>>(ready);
                for(const auto word:words) { hash^=word;hash*=1099511628211ULL; }
                const auto variant=static_cast<std::size_t>(instance.stable_id&3U);
                const auto index=counts[variant]++;
                if(identical) {
                    const auto& mapping=candidate->canonical_to_spatial[variant];
                    if(index>=mapping.size()||mapping[index]>=candidate->instances[variant].size()||
                        std::memcmp(&ready,&candidate->instances[variant][mapping[index]],sizeof(ready))!=0)
                        identical=false;
                }
            }
            if(identical) {
                identical=hash==candidate->content_hash;
                for(std::size_t variant=0U;variant<4U;++variant)
                    identical=identical&&counts[variant]==candidate->instances[variant].size();
            }
            result->instance_count+=source->instances.size();
            if(identical) {
                result->tiles.push_back(old->second);
                continue;
            }
            auto prepared=std::make_shared<PreparedVegetationTile>();
            prepared->id=source->id;prepared->lod=lod;prepared->content_hash=hash;
            std::array<std::vector<TerrainVegetationInstance>,4U> variants;
            for(std::size_t variant=0U;variant<4U;++variant)
                variants[variant].reserve(counts[variant]);
            for(const auto& instance:source->instances)
                variants[static_cast<std::size_t>(instance.stable_id&3U)].push_back(encoded(instance));
            // All canonical Near/Mid/Far prototypes share these conservative
            // rooted-tree bounds (forest_tree_lod_bounds). Canonical source
            // order is hashed identity order; spatial ordering makes smaller
            // resident ranges useful without changing the tree population.
            prepared->packed_instances.reserve(source->instances.size());
            for(std::size_t variant=0U;variant<4U;++variant) {
                vegetation_render_detail::spatially_order(variants[variant],
                    prepared->canonical_to_spatial[variant],prepared->id);
                prepared->packed_instances.insert(prepared->packed_instances.end(),
                    variants[variant].begin(),variants[variant].end());
            }
            // Initialize views only after the contiguous upload payload is
            // complete. Its allocation and immutable owning tile then remain
            // stable for the entire scene/GPU-cache lifetime.
            std::size_t offset=0U;
            for(std::size_t variant=0U;variant<4U;++variant) {
                prepared->instances[variant]=std::span<const TerrainVegetationInstance>(
                    prepared->packed_instances).subspan(offset,counts[variant]);
                offset+=counts[variant];
                prepared->chunks[variant]=vegetation_visibility_chunks(
                    prepared->instances[variant],3.85,10.5,
                    prepared_vegetation_visibility_chunk_size);
            }
            result->tiles.push_back(std::move(prepared));
        }
    }
    // Preserve the scene handle too when nothing changed. This lets the main
    // thread skip an otherwise redundant staging pass and visibility rebuild.
    if(previous&&previous->instance_count==result->instance_count&&previous->tiles==result->tiles)
        return previous;
    return result;
}

} // namespace metroplex::graphics
