#pragma once

#include "engine/graphics/vegetation_visibility.h"
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>

namespace metroplex::graphics {

inline constexpr std::size_t vegetation_stand_variant=forest_species.size();
inline constexpr std::size_t vegetation_prototype_count=forest_species.size()+1U;
inline constexpr std::uint32_t vegetation_stand_member_bit=1U<<19U;
inline constexpr std::uint32_t vegetation_stand_proxy_bit=1U<<20U;
// A bridge is permitted only when a dense supported stand is nearly level.
inline constexpr std::uint32_t vegetation_stand_bridge_bit=1U<<21U;
inline constexpr unsigned vegetation_stand_crown_mask_shift=23U;

// Immutable worker-produced payloads. A tile/LOD owns its twenty prototype
// variants, exact readiness metadata and conservative spatial draw ranges.
// Shared identity survives camera publications, allowing resident GPU buffers
// to survive as well. No live terrain or renderer state is referenced here.
struct PreparedVegetationTile {
    TerrainVegetationTileId id{};
    std::uint32_t lod=0U;
    std::vector<TerrainVegetationInstance> packed_instances;
    MeshVisibilityRange draw_bounds{};
    double maximum_feature_size=0.0;
    std::array<std::span<const TerrainVegetationInstance>,vegetation_prototype_count> instances;
    std::array<std::vector<VegetationVisibilityChunk>,vegetation_prototype_count> chunks;
    // Worker reuse validation maps canonical source order to spatial GPU
    // order without sorting/copying unchanged records again. Never uploaded.
    std::array<std::vector<std::uint32_t>,vegetation_prototype_count> canonical_to_spatial;
    std::uint64_t content_hash=0U;
    std::size_t stand_member_count=0U;

    PreparedVegetationTile()=default;
    PreparedVegetationTile(const PreparedVegetationTile& source)
        : id(source.id),lod(source.lod),packed_instances(source.packed_instances),
          draw_bounds(source.draw_bounds),maximum_feature_size(source.maximum_feature_size),
          chunks(source.chunks),canonical_to_spatial(source.canonical_to_spatial),
          content_hash(source.content_hash),stand_member_count(source.stand_member_count) {
        std::size_t offset=0U;
        for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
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
        const bool left_member=(instances[left.second].land_cover & vegetation_stand_member_bit)!=0U;
        const bool right_member=(instances[right.second].land_cover & vegetation_stand_member_bit)!=0U;
        if(left_member!=right_member) return left_member>right_member;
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
            std::array<std::size_t,vegetation_prototype_count> counts{};
            std::uint64_t hash=14695981039346656037ULL;
            struct Stand {
                std::size_t count=0; bool full_growth=true,full_stand=false; std::array<unsigned,4> quadrants{};
                std::array<float,9> nearest2{},root_height{};
                std::array<std::uint64_t,9> root_id{}; std::array<unsigned,8> covers{};
                std::vector<const TerrainVegetationInstance*> trees;
                std::vector<std::uint64_t> partial_members;
                std::uint32_t crown_mask=0U;
                float low=1e30F,high=-1e30F;
                float minimum_scale=1e30F,maximum_scale=0.0F;
                Stand() { nearest2.fill(1e30F);root_id.fill(std::numeric_limits<std::uint64_t>::max()); }
            };
            std::map<std::uint32_t,Stand> stands;
            const auto stand_key=[&](const TerrainVegetationInstance& tree) {
                return vegetation_render_detail::morton_cell(tree,source->id) & ~3U;
            };
            if(lod==2U) for(const auto& tree:source->instances) {
                // Saplings and low shore shrubs must retain their real height
                // instead of being replaced by mature tree-height lobes.
                if((tree.land_cover & terrain_vegetation_lake_scrub_bit)!=0U || tree.scale<1.0F) continue;
                auto& stand=stands[stand_key(tree)]; ++stand.count;
                stand.trees.push_back(&tree);
                stand.minimum_scale=std::min(stand.minimum_scale,tree.scale);
                stand.maximum_scale=std::max(stand.maximum_scale,tree.scale);
                stand.full_growth=stand.full_growth &&
                    (tree.land_cover & terrain_vegetation_full_growth_bit)!=0U;
                const float local_x=tree.position[0]-(static_cast<float>(source->id.x)*512.0F);
                const float local_z=tree.position[2]-(static_cast<float>(source->id.z)*512.0F);
                const float cell_x=std::floor(local_x/32.0F)*32.0F;
                const float cell_z=std::floor(local_z/32.0F)*32.0F;
                const unsigned quadrant_x=local_x-cell_x>=16.0F ? 1U : 0U;
                const unsigned quadrant_z=local_z-cell_z>=16.0F ? 1U : 0U;
                ++stand.quadrants[quadrant_z*2U+quadrant_x];
                ++stand.covers[std::min(tree.land_cover & 255U,7U)];
                for(unsigned i=0;i<9U;++i) {
                    const float dx=local_x-(cell_x+16.0F+static_cast<float>(static_cast<int>(i%3U)-1)*10.0F);
                    const float dz=local_z-(cell_z+16.0F+static_cast<float>(static_cast<int>(i/3U)-1)*10.0F);
                    const float distance2=dx*dx+dz*dz;
                    if(distance2<stand.nearest2[i] ||
                        (distance2==stand.nearest2[i] && tree.stable_id<stand.root_id[i])) {
                        stand.nearest2[i]=distance2;stand.root_height[i]=tree.position[1];
                        stand.root_id[i]=tree.stable_id;
                    }
                }
                stand.low=std::min(stand.low,tree.position[1]);stand.high=std::max(stand.high,tree.position[1]);
            }
            const auto dense=[](const Stand& stand) {
                // Below a few pixels per crown, a shared stand approximates
                // dense coverage. Reject broad gaps and unsupported crown
                // centers; extreme relief and sparse cells keep source trees.
                return stand.count>=12U && stand.high-stand.low<=28.0F &&
                    std::all_of(stand.quadrants.begin(),stand.quadrants.end(),[](unsigned n){return n>=2U;}) &&
                    std::all_of(stand.nearest2.begin(),stand.nearest2.end(),[](float d){return d<=25.0F;});
            };
            // A fully populated stand keeps the existing path. Otherwise form
            // a supported partial stand only from overlapping interior crowns;
            // unassigned source trees stay in the ordinary Far/Tiny stream.
            for(auto& [cell_key,stand]:stands) {
                // Fixed-height stands represent only a narrow band around
                // their actual 1x/1.5x shader transform. A uniform grove of
                // tall trees is no more replaceable than a layered age mix.
                const float proxy_scale=stand.full_growth?1.5F:1.0F;
                if(stand.maximum_scale>stand.minimum_scale*1.35F ||
                    stand.minimum_scale<proxy_scale*.80F ||
                    stand.maximum_scale>proxy_scale*1.20F) continue;
                stand.full_stand=dense(stand);
                if(stand.full_stand) { stand.crown_mask=0x1ffU;continue; }
                // Cap the quadratic adjacency search on pathological compressed
                // populations; those cells retain the source fallback.
                if(!stand.full_growth || stand.trees.size()<8U || stand.trees.size()>64U ||
                    stand.high-stand.low>28.0F) continue;
                const auto radius=[](const TerrainVegetationInstance& tree) {
                    constexpr std::array<double,4> profile{1.0,.48,1.04,.88};
                    const auto species_index=((tree.land_cover & terrain_vegetation_species_mask)>>
                        terrain_vegetation_species_shift)%forest_species.size();
                    const auto& species=forest_species[species_index];
                    // A conservative source-profile footprint avoids joining
                    // separate stands through bare ground or narrow conifers.
                    return 3.85*.65*species.width*profile[species.architecture%4U]*
                        (1.0-.35*species.taper)*std::abs(static_cast<double>(tree.scale))*1.25;
                };
                const auto count=stand.trees.size();
                std::vector<std::size_t> parent(count);
                for(std::size_t i=0;i<count;++i) parent[i]=i;
                const auto find=[&](std::size_t i) {
                    while(parent[i]!=i) i=parent[i];return i;
                };
                for(std::size_t a=0;a<count;++a) for(std::size_t b=a+1;b<count;++b) {
                    const auto& left=*stand.trees[a];const auto& right=*stand.trees[b];
                    if(std::abs(left.position[1]-right.position[1])>6.0F) continue;
                    const double dx=static_cast<double>(left.position[0])-right.position[0];
                    const double dz=static_cast<double>(left.position[2])-right.position[2];
                    const double reach=radius(left)+radius(right);
                    if(dx*dx+dz*dz<=reach*reach) {
                        const auto ar=find(a),br=find(b);if(ar!=br) parent[br]=ar;
                    }
                }
                std::vector<std::size_t> sizes(count,0U);
                std::vector<std::uint64_t> minima(count,std::numeric_limits<std::uint64_t>::max());
                for(std::size_t i=0;i<count;++i) {
                    const auto root=find(i);++sizes[root];minima[root]=std::min(minima[root],stand.trees[i]->stable_id);
                }
                std::size_t chosen=0U;
                for(std::size_t i=1;i<count;++i)
                    if(sizes[i]>sizes[chosen] || (sizes[i]==sizes[chosen] && minima[i]<minima[chosen])) chosen=i;
                if(sizes[chosen]<8U) continue;
                // Decode the cell origin; anchors must each have a nearby
                // source root in the connected component before they can draw.
                std::uint32_t cx=0U,cz=0U;
                for(unsigned bit=1U;bit<5U;++bit) {
                    cx|=((cell_key>>(2U*bit))&1U)<<bit;cz|=((cell_key>>(2U*bit+1U))&1U)<<bit;
                }
                const double origin_x=static_cast<double>(source->id.x)*512.0+cx*16.0+16.0;
                const double origin_z=static_cast<double>(source->id.z)*512.0+cz*16.0+16.0;
                stand.nearest2.fill(1e30F);stand.root_id.fill(std::numeric_limits<std::uint64_t>::max());
                stand.low=1e30F;stand.high=-1e30F;stand.covers.fill(0U);
                for(std::size_t j=0;j<count;++j) if(find(j)==chosen) {
                    const auto& tree=*stand.trees[j];
                    stand.low=std::min(stand.low,tree.position[1]);stand.high=std::max(stand.high,tree.position[1]);
                    ++stand.covers[std::min(tree.land_cover & 255U,7U)];
                    for(unsigned crown=0;crown<9U;++crown) {
                        const double x=origin_x+(static_cast<int>(crown%3U)-1)*10.0;
                        const double z=origin_z+(static_cast<int>(crown/3U)-1)*10.0;
                        const double dx=tree.position[0]-x,dz=tree.position[2]-z;
                        const float distance=static_cast<float>(dx*dx+dz*dz);
                        if(distance<stand.nearest2[crown] ||
                            (distance==stand.nearest2[crown] && tree.stable_id<stand.root_id[crown])) {
                            stand.nearest2[crown]=distance;stand.root_id[crown]=tree.stable_id;
                            stand.root_height[crown]=tree.position[1];
                        }
                    }
                }
                for(unsigned crown=0;crown<9U;++crown)
                    if(stand.nearest2[crown]<=25.0F) stand.crown_mask|=1U<<crown;
                if(std::popcount(stand.crown_mask)<2) {stand.crown_mask=0U;continue;}
                for(std::size_t j=0;j<count;++j) if(find(j)==chosen) {
                    const auto& tree=*stand.trees[j];
                    for(unsigned crown=0;crown<9U;++crown) if((stand.crown_mask&(1U<<crown))!=0U) {
                        const double x=origin_x+(static_cast<int>(crown%3U)-1)*10.0;
                        const double z=origin_z+(static_cast<int>(crown/3U)-1)*10.0;
                        const double dx=tree.position[0]-x,dz=tree.position[2]-z;
                        if(dx*dx+dz*dz<=25.0) {stand.partial_members.push_back(tree.stable_id);break;}
                    }
                }
                if(stand.partial_members.size()<8U) {stand.partial_members.clear();stand.crown_mask=0U;}
                else std::sort(stand.partial_members.begin(),stand.partial_members.end());
            }
            const auto eligible=[&](const TerrainVegetationInstance& tree) {
                if((tree.land_cover & terrain_vegetation_lake_scrub_bit)!=0U || tree.scale<1.0F) return false;
                const auto found=stands.find(stand_key(tree));
                if(found==stands.end()) return false;
                const auto& stand=found->second;
                return stand.full_stand || std::binary_search(stand.partial_members.begin(),
                    stand.partial_members.end(),tree.stable_id);
            };
            const auto encoded=[&](TerrainVegetationInstance instance) {
                if(lod==2U && eligible(instance)) instance.land_cover|=vegetation_stand_member_bit;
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
                const auto variant=static_cast<std::size_t>(((instance.land_cover & terrain_vegetation_species_mask)>>terrain_vegetation_species_shift)%forest_species.size());
                const auto index=counts[variant]++;
                if(identical) {
                    const auto& mapping=candidate->canonical_to_spatial[variant];
                    if(index>=mapping.size()||mapping[index]>=candidate->instances[variant].size()||
                        std::memcmp(&ready,&candidate->instances[variant][mapping[index]],sizeof(ready))!=0)
                        identical=false;
                }
            }
            std::vector<TerrainVegetationInstance> proxies;
            for(const auto& [stand_key_value,stand]:stands) if(stand.crown_mask!=0U) {
                // Decode the Morton key to the lower corner of a 32 m cell.
                std::uint32_t cx=0U,cz=0U;
                for(unsigned bit=1U;bit<5U;++bit) {
                    cx|=((stand_key_value>>(2U*bit))&1U)<<bit;cz|=((stand_key_value>>(2U*bit+1U))&1U)<<bit;
                }
                TerrainVegetationInstance proxy{};
                proxy.position[0]=static_cast<float>(source->id.x)*512.0F+static_cast<float>(cx)*16.0F+16.0F;
                proxy.position[1]=stand.low;
                proxy.position[2]=static_cast<float>(source->id.z)*512.0F+static_cast<float>(cz)*16.0F+16.0F;
                proxy.scale=1.0F;
                const auto dominant=static_cast<std::uint32_t>(std::max_element(stand.covers.begin(),stand.covers.end())-stand.covers.begin());
                const bool bridge=stand.full_stand && stand.count>=14U && stand.high-stand.low<=4.0F;
                proxy.land_cover=dominant|(2U<<8U)|(4U<<terrain_vegetation_ready_mask_shift)|
                    vegetation_stand_proxy_bit|(bridge?vegetation_stand_bridge_bit:0U)|
                    (stand.full_growth?terrain_vegetation_full_growth_bit:0U)|
                    (stand.crown_mask<<vegetation_stand_crown_mask_shift);
                // Nine six-bit offsets, in half metres, fit within the 64-bit
                // instance record; each is derived from an actual nearby root.
                for(unsigned i=0U;i<9U;++i) {
                    const auto quantized=(stand.crown_mask&(1U<<i))!=0U ?
                        static_cast<std::uint64_t>(std::lround(
                            std::clamp((stand.root_height[i]-stand.low)*2.0F,0.0F,63.0F))) : 0U;
                    proxy.stable_id|=quantized<<(i*6U);
                }
                // Average only real members represented by this proxy. The
                // reserved high ID bits do not overlap the nine root offsets.
                double nx=0.0,ny=0.0,nz=0.0;
                unsigned normal_count=0U;
                for(const auto* member:stand.trees) {
                    if(!stand.full_stand && !std::binary_search(stand.partial_members.begin(),
                        stand.partial_members.end(),member->stable_id)) continue;
                    const auto word=(member->land_cover >> vegetation_terrain_normal_source_shift) &
                        vegetation_terrain_normal_mask;
                    if(!vegetation_terrain_normal_valid(word)) continue;
                    const double x=vegetation_terrain_normal_x(word),z=vegetation_terrain_normal_z(word);
                    nx+=x;nz+=z;ny+=std::sqrt(std::max(0.0,1.0-x*x-z*z));
                    ++normal_count;
                }
                const double normal_length=std::hypot(nx,ny,nz);
                if(normal_count!=0U && normal_length>1.0e-9) {
                    const auto word=vegetation_terrain_normal_pack(static_cast<float>(nx/normal_length),
                        static_cast<float>(nz/normal_length));
                    proxy.stable_id |= static_cast<std::uint64_t>(word) << 54U;
                }
                proxies.push_back(proxy);
            }
            counts[vegetation_stand_variant]=proxies.size();
            if(identical) for(std::size_t i=0;i<proxies.size();++i) {
                const auto& mapping=candidate->canonical_to_spatial[vegetation_stand_variant];
                if(i>=mapping.size() || mapping[i]>=candidate->instances[vegetation_stand_variant].size() ||
                    std::memcmp(&proxies[i],&candidate->instances[vegetation_stand_variant][mapping[i]],sizeof(proxies[i]))!=0)
                    { identical=false;break; }
            }
            if(identical) {
                identical=hash==candidate->content_hash;
                for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant)
                    identical=identical&&counts[variant]==candidate->instances[variant].size();
            }
            result->instance_count+=source->instances.size();
            if(identical) {
                result->tiles.push_back(old->second);
                continue;
            }
            auto prepared=std::make_shared<PreparedVegetationTile>();
            prepared->id=source->id;prepared->lod=lod;prepared->content_hash=hash;
            for(const auto& entry:stands)
                if(entry.second.crown_mask!=0U) prepared->stand_member_count+=entry.second.full_stand ?
                    entry.second.count : entry.second.partial_members.size();
            std::array<std::vector<TerrainVegetationInstance>,vegetation_prototype_count> variants;
            for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant)
                variants[variant].reserve(counts[variant]);
            for(const auto& instance:source->instances)
                variants[static_cast<std::size_t>(((instance.land_cover & terrain_vegetation_species_mask)>>terrain_vegetation_species_shift)%forest_species.size())].push_back(encoded(instance));
            variants[vegetation_stand_variant]=std::move(proxies);
            counts[vegetation_stand_variant]=variants[vegetation_stand_variant].size();
            // All canonical Near/Mid/Far prototypes share these conservative
            // rooted-tree bounds (forest_tree_lod_bounds). Canonical source
            // order is hashed identity order; spatial ordering makes smaller
            // resident ranges useful without changing the tree population.
            prepared->packed_instances.reserve(source->instances.size());
            for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
                vegetation_render_detail::spatially_order(variants[variant],
                    prepared->canonical_to_spatial[variant],prepared->id);
                prepared->packed_instances.insert(prepared->packed_instances.end(),
                    variants[variant].begin(),variants[variant].end());
            }
            // Initialize views only after the contiguous upload payload is
            // complete. Its allocation and immutable owning tile then remain
            // stable for the entire scene/GPU-cache lifetime.
            std::size_t offset=0U;
            prepared->draw_bounds.minimum.fill(std::numeric_limits<float>::infinity());
            prepared->draw_bounds.maximum.fill(-std::numeric_limits<float>::infinity());
            for(std::size_t variant=0U;variant<vegetation_prototype_count;++variant) {
                prepared->instances[variant]=std::span<const TerrainVegetationInstance>(
                    prepared->packed_instances).subspan(offset,counts[variant]);
                offset+=counts[variant];
                prepared->chunks[variant]=vegetation_visibility_chunks(
                    prepared->instances[variant],variant==vegetation_stand_variant?24.0:terrain_vegetation_culling_radius,
                    variant==vegetation_stand_variant?48.0:10.5,
                    prepared_vegetation_visibility_chunk_size);
                for(const auto& chunk:prepared->chunks[variant]) {
                    prepared->maximum_feature_size=std::max(prepared->maximum_feature_size,
                        (variant==vegetation_stand_variant?48.0:10.5)*chunk.maximum_scale);
                    for(unsigned axis=0U;axis<3U;++axis) {
                        auto& bounds=prepared->draw_bounds;
                        bounds.minimum[axis]=std::min(bounds.minimum[axis],chunk.bounds.minimum[axis]);
                        bounds.maximum[axis]=std::max(bounds.maximum[axis],chunk.bounds.maximum[axis]);
                    }
                }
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
