#include "engine/graphics/async_terrain_vegetation.h"
#include "engine/terrain/hachiyo_region.h"
#include "shaders/woodland_ecology.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <set>
#include <map>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::optional<graphics::TerrainVegetationResult> drain(graphics::AsyncTerrainVegetation& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
    std::optional<graphics::TerrainVegetationResult> result;
    while (worker.metrics().running || worker.metrics().queued) {
        if (auto ready = worker.poll()) result = std::move(ready);
        require(worker.metrics().running <= 1 && worker.metrics().queued <= 1, "unbounded worker queue");
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return result;
}
std::vector<graphics::TerrainVegetationResult> drain_all(graphics::AsyncTerrainVegetation& worker) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{20};
    std::vector<graphics::TerrainVegetationResult> results;
    while(worker.metrics().running||worker.metrics().queued) {
        if(auto ready=worker.poll()) results.push_back(std::move(*ready));
        require(std::chrono::steady_clock::now()<deadline,"progressive worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return results;
}
graphics::TerrainVegetationResult next_publication(graphics::AsyncTerrainVegetation& worker) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{20};
    for(;;) {
        if(auto ready=worker.poll()) return std::move(*ready);
        require(std::chrono::steady_clock::now()<deadline,"publication timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
}
void equal(const graphics::TerrainVegetationResult& a, const graphics::TerrainVegetationResult& b) {
    require(a.render_scene&&a.tiles.empty(),"async transferred raw population to main thread");
    const auto& scene=*a.render_scene;
    require(scene.instance_count==a.instances,"prepared scene count mismatch");
    const auto expected=graphics::prepare_vegetation_render_scene(b.tiles);
    // The worker retains two camera regions. Every newest-view tile must be
    // exact, and earlier ready coverage may legitimately remain alongside it.
    for(const auto& y:expected->tiles) {
        const auto found=std::find_if(scene.tiles.begin(),scene.tiles.end(),[&](const auto& tile) {
            return tile->id==y->id&&tile->lod==y->lod;
        });
        require(found!=scene.tiles.end(),"tile identity missing");
        const auto& x=**found;
        for(std::size_t variant=0U;variant<graphics::forest_species.size();++variant) {
            require(x.instances[variant].size()==y->instances[variant].size(),"tile population changed");
            std::unordered_map<std::uint64_t,graphics::TerrainVegetationInstance> by_id;
            for(const auto& instance:x.instances[variant])
                require(by_id.emplace(instance.stable_id,instance).second,"duplicate prepared tree ID");
            for(const auto& expected_instance:y->instances[variant]) {
                const auto matching=by_id.find(expected_instance.stable_id);
                require(matching!=by_id.end(),"prepared tree ID missing");
                auto actual=matching->second;auto reference=expected_instance;
                actual.land_cover&=~graphics::terrain_vegetation_ready_mask_bits;
                reference.land_cover&=~graphics::terrain_vegetation_ready_mask_bits;
                require(std::memcmp(&actual,&reference,sizeof(actual))==0,
                    "tree ID, position, scale, rotation or LOD changed");
            }
        }
    }
    std::unordered_map<std::uint64_t,std::uint32_t> readiness;
    std::set<std::array<std::int32_t,3U>> keys;
    std::size_t actual_count=0U;
    for(const auto& tile:scene.tiles) {
        require(keys.insert({tile->id.x,tile->id.z,static_cast<std::int32_t>(tile->lod)}).second,
            "duplicate tile/LOD in prepared scene");
        for(std::size_t variant=0U;variant<graphics::forest_species.size();++variant) for(const auto& instance:tile->instances[variant]) {
            readiness[instance.stable_id]|=1U<<tile->lod;
            ++actual_count;
        }
    }
    require(actual_count==scene.instance_count,"prepared instance accounting changed");
    for(const auto& tile:scene.tiles) for(std::size_t variant=0U;variant<graphics::forest_species.size();++variant)
        for(const auto& instance:tile->instances[variant])
            require(((instance.land_cover&graphics::terrain_vegetation_ready_mask_bits)>>
                graphics::terrain_vegetation_ready_mask_shift)==readiness.at(instance.stable_id),
                "prepared readiness metadata is not exact");
}
}

int main() {
    try {
        terrain::TerrainConfig config;
        config.fixture = terrain::TerrainFixture::Flat;
        config.water_level = -20;
        config.sample_spacing = 16;
        terrain::TerrainHeightfield terrain(config);
        terrain.update_residency(0, 0, 2);
        transport::RoadNetworkSource roads;
        graphics::TerrainVegetationView view{{-512,-512,1024,1024},{128,128},{}};
        const auto reference = [&](const auto& input) {
            graphics::TerrainVegetationCanonicalCache cache;
            cache.invalidate(config.seed, terrain.render_content_hash(), 1);
            return graphics::build_terrain_vegetation_view(cache, terrain, roads, input);
        };
        {
            using terrain::TerrainLandCover;
            using terrain::TerrainLandform;
            using terrain::TerrainWaterKind;
            const auto dominant=graphics::forest_species_for_site(.35,.55,
                TerrainLandform::Foothill,TerrainLandCover::Forest);
            unsigned dominant_count=0U;
            for(unsigned i=0U;i<100U;++i) {
                const double member=(i+.5)/100.0;
                const auto species=graphics::forest_species_for_stand(member,.35,.75,
                    (i+.5)/100.0,.55,TerrainLandform::Foothill,TerrainLandCover::Forest);
                require(species==graphics::forest_species_for_stand(member,.35,.75,
                    (i+.5)/100.0,.55,TerrainLandform::Foothill,TerrainLandCover::Forest),
                    "stand composition changed on repeat");
                dominant_count+=species==dominant;
            }
            require(dominant_count>=67U && dominant_count<100U,
                "stand lost its dominant species or mixed associates");
            require(graphics::forest_lake_shore_factor(TerrainWaterKind::Lake,8.0)==0.0 &&
                graphics::forest_lake_shore_factor(TerrainWaterKind::Lake,32.0)>.0 &&
                graphics::forest_lake_shore_factor(TerrainWaterKind::Lake,32.0)<1.0 &&
                graphics::forest_lake_shore_factor(TerrainWaterKind::Lake,56.0)==1.0 &&
                graphics::forest_lake_shore_factor(TerrainWaterKind::None,0.0)==1.0,
                "lake transition changed open-water edge or unrelated terrain");
            terrain::TerrainAuthoredSurfaceSample bank{};
            bank.available=true;bank.water_kind=TerrainWaterKind::Lake;
            bank.land_cover=TerrainLandCover::OpenLand;bank.river_bank_distance=8.0;
            require(graphics::terrain_vegetation_lake_scrub(bank)==0.0,
                "scrub entered the lake's bare margin");
            bank.river_bank_distance=35.0;
            require(graphics::terrain_vegetation_lake_scrub(bank)>.9,
                "dry lake bank lost its understory transition");
            bank.water=true;
            require(graphics::terrain_vegetation_lake_scrub(bank)==0.0,"scrub entered water");
            bank.water=false;bank.water_kind=TerrainWaterKind::River;
            require(graphics::terrain_vegetation_lake_scrub(bank)==0.0,"scrub leaked to other water");
            bank.water_kind=TerrainWaterKind::Lake;bank.land_cover=TerrainLandCover::Forest;
            require(graphics::terrain_vegetation_lake_scrub(bank)==0.0,"shore scrub replaced forest");
            bank.land_cover=TerrainLandCover::Wetland;bank.river_bank_distance=90.0;
            require(graphics::terrain_vegetation_lake_scrub(bank)==0.0,"scrub escaped the transition");
            require(graphics::forest_interior_growth(TerrainLandCover::Forest,0.0)==1.0 &&
                graphics::forest_interior_growth(TerrainLandCover::Forest,.5)==1.25 &&
                graphics::forest_interior_growth(TerrainLandCover::SparseForest,1.0)==1.5 &&
                graphics::forest_interior_growth(TerrainLandCover::RiparianForest,1.0)==1.0 &&
                graphics::forest_interior_growth(TerrainLandCover::Grassland,1.0)==1.0,
                "interior growth changed shore, riparian, or open-land policy");
        }
        const auto expected = reference(view);
        require(expected.instances > 100, "vacuous empty reference");
        {
            // Validate the emitted world, including ecological acceptance and
            // species height; a helper's lottery alone cannot establish this.
            std::size_t short_trees=0U,canopy_trees=0U,total_trees=0U;
            double shortest=1000.0,tallest=0.0;
            for(const auto& tile:expected.tiles) for(const auto& tree:tile.instances) {
                const auto species=(tree.land_cover & graphics::terrain_vegetation_species_mask)>>
                    graphics::terrain_vegetation_species_shift;
                const double height=10.5*graphics::forest_species[species].height*tree.scale;
                require(std::isfinite(height) && height>0.0,"placement emitted invalid tree height");
                const auto cover=static_cast<terrain::TerrainLandCover>(tree.land_cover & 255U);
                if(graphics::forest_woodland_cover(cover))
                    require(graphics::woodland_canopy(tree.position[0],tree.position[2],
                        static_cast<std::uint32_t>(config.seed)^static_cast<std::uint32_t>(config.seed>>32U))>0.0F,
                        "tree occupies a sunlit clearing in the shared ground material");
                shortest=std::min(shortest,height);tallest=std::max(tallest,height);
                short_trees+=height<7.0;canopy_trees+=height>12.0;++total_trees;
            }
            require(short_trees>total_trees/100U && canopy_trees>total_trees/10U &&
                shortest<6.0 && tallest>17.0 && tallest>shortest*3.0,
                "actual woodland placement lost young trees or the varied upper canopy");
        }
        {
            graphics::TerrainVegetationTile dense; dense.id={0,0};
            for(unsigned z=0;z<4;++z) for(unsigned x=0;x<4;++x) {
                graphics::TerrainVegetationInstance tree;
                tree.position[0]=4.0F+8.0F*static_cast<float>(x);tree.position[2]=4.0F+8.0F*static_cast<float>(z);
                tree.position[1]=static_cast<float>((x+z)%2);tree.stable_id=1+x+4*z;
                tree.land_cover=(2U<<8U)|((x+4*z)<<graphics::terrain_vegetation_species_shift);
                dense.instances.push_back(tree);
            }
            dense.instances[5].position[0]=15.0F;dense.instances[5].position[2]=15.0F;
            auto scene=graphics::prepare_vegetation_render_scene(std::span(&dense,1));
            const auto& tile=*scene->tiles.front();
            require(tile.instances[graphics::vegetation_stand_variant].size()==1U,
                "dense complete cell did not create one stand");
            require((tile.instances[graphics::vegetation_stand_variant].front().land_cover &
                graphics::vegetation_stand_bridge_bit)!=0U,
                "dense level stand lost its supported canopy bridge");
            std::size_t members=0;
            for(std::size_t species=0;species<graphics::forest_species.size();++species)
                for(const auto& tree:tile.instances[species]) {
                    require((tree.land_cover & graphics::vegetation_stand_member_bit)!=0U,
                        "stand lost source member");++members;
                }
            require(members==16U && scene->instance_count==16U,"stand removed canonical trees");
            require(graphics::prepare_vegetation_render_scene(std::span(&dense,1),scene)==scene,
                "unchanged stand tile did not reuse its resident payload");
            auto sapling_cell=dense;
            for(auto& tree:sapling_cell.instances) tree.scale=.55F;
            const auto sapling_scene=graphics::prepare_vegetation_render_scene(std::span(&sapling_cell,1));
            require(sapling_scene->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "rooted saplings turned into mature distant canopy");
            std::size_t sapling_count=0U;
            for(std::size_t species=0U;species<graphics::forest_species.size();++species)
                for(const auto& tree:sapling_scene->tiles.front()->instances[species]) {
                    require(tree.scale==.55F && (tree.land_cover & graphics::vegetation_stand_member_bit)==0U,
                        "sapling height or individual fallback changed");
                    ++sapling_count;
                }
            require(sapling_count==dense.instances.size(),"sapling fallback lost canonical trees");
            auto layered=dense;
            for(std::size_t i=0U;i<layered.instances.size();++i)
                layered.instances[i].scale=i%2U==0U?1.0F:1.8F;
            const auto layered_scene=graphics::prepare_vegetation_render_scene(std::span(&layered,1));
            require(layered_scene->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "mixed-height woodland flattened into a fixed-height stand");
            for(const bool growth:{false,true}) {
                auto tall=dense;
                for(std::size_t i=0U;i<tall.instances.size();++i) {
                    tall.instances[i].scale=2.0F+.3F*static_cast<float>(i)/15.0F;
                    if(growth) tall.instances[i].land_cover|=graphics::terrain_vegetation_full_growth_bit;
                }
                const auto tall_scene=graphics::prepare_vegetation_render_scene(std::span(&tall,1));
                require(tall_scene->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                    "uniform tall grove shrank into a shorter distant stand");
                std::size_t preserved=0U;
                for(std::size_t species=0U;species<graphics::forest_species.size();++species)
                    for(const auto& tree:tall_scene->tiles.front()->instances[species]) {
                        const auto original=std::find_if(tall.instances.begin(),tall.instances.end(),
                            [&](const auto& source){return source.stable_id==tree.stable_id;});
                        require(original!=tall.instances.end() && tree.scale==original->scale &&
                            (tree.land_cover & graphics::vegetation_stand_member_bit)==0U,
                            "tall individual fallback changed its source height or identity");
                        ++preserved;
                    }
                require(preserved==tall.instances.size(),"tall grove fallback lost trees");
            }
            // Ground-normal metadata does not touch either source identity or
            // the nine existing six-bit root heights in a stand ID.
            const auto normal=graphics::vegetation_terrain_normal_pack(.30F,-.20F);
            require(graphics::vegetation_terrain_normal_valid(normal) &&
                std::abs(graphics::vegetation_terrain_normal_x(normal)-.30F)<.08F &&
                std::abs(graphics::vegetation_terrain_normal_z(normal)+.20F)<.08F &&
                !graphics::vegetation_terrain_normal_valid(0U),"ground-normal packing");
            auto normals=dense;
            for(auto& tree:normals.instances)
                tree.land_cover|=normal<<graphics::vegetation_terrain_normal_source_shift;
            const auto normal_scene=graphics::prepare_vegetation_render_scene(std::span(&normals,1));
            const auto& normal_proxy=normal_scene->tiles.front()->instances[graphics::vegetation_stand_variant].front();
            const auto& plain_proxy=tile.instances[graphics::vegetation_stand_variant].front();
            constexpr std::uint64_t root_mask=(1ULL<<54U)-1ULL;
            require((normal_proxy.stable_id&root_mask)==(plain_proxy.stable_id&root_mask),
                "stand ground normal overwrote root heights");
            const auto stand_normal=static_cast<std::uint32_t>(normal_proxy.stable_id>>54U)&
                graphics::vegetation_terrain_normal_mask;
            require(stand_normal==normal && !graphics::vegetation_terrain_normal_valid(
                static_cast<std::uint32_t>(plain_proxy.stable_id>>54U)),"stand normal lost or invented");
            for(std::size_t variant=0;variant<graphics::forest_species.size();++variant)
                for(const auto& tree:normal_scene->tiles.front()->instances[variant]) {
                    require(tree.stable_id>=1U && tree.stable_id<=16U &&
                        ((tree.land_cover>>graphics::vegetation_terrain_normal_source_shift)&
                            graphics::vegetation_terrain_normal_mask)==normal,
                        "source ground normal changed identity or packing");
                }
            // A shoreline shrub stays a short individual at every LOD even
            // when it shares a spatial cell with an otherwise dense stand.
            static_assert((graphics::terrain_vegetation_lake_scrub_bit &
                (graphics::terrain_vegetation_species_mask | graphics::terrain_vegetation_ready_mask_bits |
                 graphics::terrain_vegetation_full_growth_bit |
                 (graphics::vegetation_terrain_normal_mask << graphics::vegetation_terrain_normal_source_shift)))==0U);
            std::array<graphics::TerrainVegetationTile,3> shrub_layers{dense,dense,dense};
            for(unsigned lod=0;lod<3U;++lod) {
                for(auto& tree:shrub_layers[lod].instances)
                    tree.land_cover=(tree.land_cover & ~(3U<<8U)) | (lod<<8U);
                shrub_layers[lod].instances.front().land_cover|=graphics::terrain_vegetation_lake_scrub_bit;
                shrub_layers[lod].instances.front().scale=.9F;
            }
            const auto shrub_scene=graphics::prepare_vegetation_render_scene(shrub_layers);
            unsigned shrub_records=0U;
            for(const auto& layer:shrub_scene->tiles)
                for(std::size_t variant=0;variant<graphics::forest_species.size();++variant)
                    for(const auto& tree:layer->instances[variant]) if(tree.stable_id==1U) {
                        ++shrub_records;
                        require((tree.land_cover & graphics::terrain_vegetation_lake_scrub_bit)!=0U &&
                            (tree.land_cover & (graphics::vegetation_stand_member_bit |
                                graphics::terrain_vegetation_full_growth_bit))==0U && tree.scale==.9F,
                            "shore shrub lost its size, identity, or LOD ownership");
                    }
            require(shrub_records==3U,"shore shrub disappeared across LODs");
            auto full_growth=dense;
            for(auto& tree:full_growth.instances) {
                tree.scale=1.5F;tree.land_cover|=graphics::terrain_vegetation_full_growth_bit;
            }
            auto full_scene=graphics::prepare_vegetation_render_scene(std::span(&full_growth,1));
            const auto& grown_proxy=full_scene->tiles.front()->instances[graphics::vegetation_stand_variant].front();
            require((grown_proxy.land_cover & graphics::terrain_vegetation_full_growth_bit)!=0U,
                "fully grown interior cell lost its proxy growth flag");
            auto mixed=full_growth;mixed.instances.front().land_cover&=~graphics::terrain_vegetation_full_growth_bit;
            auto mixed_scene=graphics::prepare_vegetation_render_scene(std::span(&mixed,1));
            require(mixed_scene->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "mixed growth flags shrank 1.5x trees into a 1x proxy");
            // A supported grove that occupies only one part of a 32 m cell
            // should aggregate without painting the empty half. An isolated
            // tree in the same cell must remain a full source record.
            graphics::TerrainVegetationTile partial;partial.id={0,0};
            for(unsigned z=0;z<3U;++z) for(unsigned x=0;x<4U;++x) {
                graphics::TerrainVegetationInstance tree;
                tree.position[0]=4.0F+3.0F*static_cast<float>(x);
                tree.position[2]=4.0F+3.0F*static_cast<float>(z);
                tree.scale=1.5F;tree.stable_id=1000U+x+4U*z;
                tree.land_cover=5U|(2U<<8U)|(8U<<graphics::terrain_vegetation_species_shift)|
                    graphics::terrain_vegetation_full_growth_bit;
                partial.instances.push_back(tree);
            }
            auto isolated=partial.instances.front();isolated.position[0]=28.0F;
            isolated.position[2]=28.0F;isolated.stable_id=2000U;partial.instances.push_back(isolated);
            const auto partial_scene=graphics::prepare_vegetation_render_scene(std::span(&partial,1));
            const auto& partial_tile=*partial_scene->tiles.front();
            const auto& partial_stands=partial_tile.instances[graphics::vegetation_stand_variant];
            require(partial_stands.size()==1U,"connected partial grove failed to aggregate");
            const auto active=partial_stands.front().land_cover>>graphics::vegetation_stand_crown_mask_shift;
            require(active!=0U && active!=0x1ffU && (active&(1U<<8U))==0U,
                "partial grove painted an unsupported empty corner");
            require((partial_stands.front().land_cover & graphics::vegetation_stand_bridge_bit)==0U,
                "partial grove gained an unsupported central blanket");
            for(unsigned crown=0U;crown<9U;++crown) if((active&(1U<<crown))!=0U) {
                const float x=partial_stands.front().position[0]+
                    static_cast<float>(static_cast<int>(crown%3U)-1)*10.0F;
                const float z=partial_stands.front().position[2]+
                    static_cast<float>(static_cast<int>(crown/3U)-1)*10.0F;
                bool supported=false;
                for(const auto& tree:partial.instances) {
                    if(tree.stable_id==isolated.stable_id) continue;
                    const float dx=tree.position[0]-x,dz=tree.position[2]-z;
                    supported=supported || dx*dx+dz*dz<=25.0F;
                }
                require(supported,"partial stand activated a crown without a source root");
            }
            std::size_t grouped=0U;bool isolated_fallback=false;
            for(std::size_t species=0;species<graphics::forest_species.size();++species)
                for(const auto& tree:partial_tile.instances[species]) {
                    const bool member=(tree.land_cover & graphics::vegetation_stand_member_bit)!=0U;
                    grouped+=member?1U:0U;
                    if(member) {
                        bool represented=false;
                        for(unsigned crown=0U;crown<9U;++crown) if((active&(1U<<crown))!=0U) {
                            const float x=partial_stands.front().position[0]+
                                static_cast<float>(static_cast<int>(crown%3U)-1)*10.0F;
                            const float z=partial_stands.front().position[2]+
                                static_cast<float>(static_cast<int>(crown/3U)-1)*10.0F;
                            const float dx=tree.position[0]-x,dz=tree.position[2]-z;
                            represented=represented || dx*dx+dz*dz<=25.0F;
                        }
                        require(represented,"partial stand removed a tree without a supporting crown");
                    }
                    if(tree.stable_id==isolated.stable_id) isolated_fallback=!member;
                }
            require(grouped>=8U && isolated_fallback &&
                partial_scene->instance_count==partial.instances.size(),
                "partial stand thinned sources or absorbed an isolated tree");
            auto shore_partial=partial;
            shore_partial.instances.front().land_cover&=~graphics::terrain_vegetation_full_growth_bit;
            const auto shore_scene=graphics::prepare_vegetation_render_scene(std::span(&shore_partial,1));
            require(shore_scene->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "partial stand crossed a mixed shoreline or smaller-tree cell");
            auto slope=dense;
            for(std::size_t i=0;i<slope.instances.size();++i)
                slope.instances[i].position[1]=static_cast<float>((i%4U)*3U+(i/4U)*2U)+.13F+
                    static_cast<float>(i%3U)*.12F;
            const auto sloped_scene=graphics::prepare_vegetation_render_scene(std::span(&slope,1));
            const auto& stands=sloped_scene->tiles.front()->instances[graphics::vegetation_stand_variant];
            require(stands.size()==1U,"supported sloped forest did not aggregate");
            const auto& proxy=stands.front();
            require((proxy.land_cover & graphics::vegetation_stand_bridge_bit)==0U,
                "steep stand gained an unsupported flat canopy bridge");
            for(unsigned crown=0U;crown<9U;++crown) {
                const float x=proxy.position[0]+static_cast<float>(static_cast<int>(crown%3U)-1)*10.0F;
                const float z=proxy.position[2]+static_cast<float>(static_cast<int>(crown/3U)-1)*10.0F;
                const graphics::TerrainVegetationInstance* nearest=nullptr;
                float nearest_distance=1e30F;
                for(const auto& tree:slope.instances) {
                    const float dx=tree.position[0]-x,dz=tree.position[2]-z;
                    const float distance=dx*dx+dz*dz;
                    if(distance<nearest_distance || (distance==nearest_distance &&
                        (!nearest || tree.stable_id<nearest->stable_id))) {
                        nearest=&tree;nearest_distance=distance;
                    }
                }
                const auto low=static_cast<std::uint32_t>(proxy.stable_id);
                const auto high=static_cast<std::uint32_t>(proxy.stable_id>>32U);
                const auto bits=graphics::vegetation_stand_height_units(low,high,crown);
                require(bits==((proxy.stable_id>>(crown*6U))&63U),
                    "shared crown-height decoder lost packed bits");
                require(nearest && std::abs(proxy.position[1]+static_cast<float>(bits)*.5F-nearest->position[1])<=.251F,
                    "stand crown height failed nearest-root quantization");
            }
            for(std::size_t species=0;species<graphics::forest_species.size();++species)
                for(const auto& tree:sloped_scene->tiles.front()->instances[species]) {
                    const auto source=std::find_if(slope.instances.begin(),slope.instances.end(),
                        [&](const auto& original){return original.stable_id==tree.stable_id;});
                    require(source!=slope.instances.end() &&
                        (tree.land_cover & graphics::terrain_vegetation_ready_mask_bits)==
                            (4U<<graphics::terrain_vegetation_ready_mask_shift),
                        "stand preparation changed source identity or readiness");
                }
            auto boundary=dense;boundary.instances.back().position[1]=28.0F;
            const auto at_limit=graphics::prepare_vegetation_render_scene(std::span(&boundary,1));
            require(at_limit->tiles.front()->instances[graphics::vegetation_stand_variant].size()==1U,
                "supported 28 m stand rejected");
            boundary.instances.back().position[1]=28.1F;
            const auto over_limit=graphics::prepare_vegetation_render_scene(std::span(&boundary,1));
            require(over_limit->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "stand exceeded packed relief bound");
            auto hole=dense;
            std::erase_if(hole.instances,[](const auto& tree) {
                return tree.position[0]>10.0F && tree.position[0]<22.0F;
            });
            // Retain enough trees in each quadrant so rejection depends on
            // the unsupported 12 m corridor, not just a low total count.
            for(unsigned i=0;i<4;++i) {
                auto extra=hole.instances[i];extra.stable_id+=100U;
                hole.instances.push_back(extra);
            }
            auto open=graphics::prepare_vegetation_render_scene(std::span(&hole,1));
            require(open->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "stand filled a road or water corridor");
            dense.instances.back().position[1]=40.0F;
            auto steep=graphics::prepare_vegetation_render_scene(std::span(&dense,1));
            require(steep->tiles.front()->instances[graphics::vegetation_stand_variant].empty(),
                "steep cell replaced source silhouettes");
        }
        {
            // Partial LOD populations must encode per-tree availability, not
            // simply the set of LOD layers present in the surrounding tile.
            std::vector<graphics::TerrainVegetationTile> raw(3U);
            raw[0].id={0,0};raw[1].id={0,0};raw[2].id={1,0};
            for(std::uint64_t id=1U;id<=12U;++id) {
                graphics::TerrainVegetationInstance tree;
                tree.stable_id=id;tree.position[0]=static_cast<float>(id)*4.0F;
                tree.land_cover=(2U<<8U)|(static_cast<std::uint32_t>(id%graphics::forest_species.size())<<graphics::terrain_vegetation_species_shift);raw[0].instances.push_back(tree);
                if(id<=5U) { tree.land_cover&=~(3U<<8U);raw[1].instances.push_back(tree); }
            }
            graphics::TerrainVegetationInstance distant;
            distant.stable_id=101U;distant.position[0]=700.0F;distant.land_cover=2U<<8U;
            raw[2].instances.push_back(distant);
            const auto initial=graphics::prepare_vegetation_render_scene(raw);
            require(initial->instance_count==18U&&initial->tiles.size()==3U,
                "prepared population was thinned");
            const auto repeated=graphics::prepare_vegetation_render_scene(raw,initial);
            require(repeated==initial,"identical scene handle not retained");
            for(std::size_t i=0U;i<initial->tiles.size();++i)
                require(initial->tiles[i]==repeated->tiles[i],"unchanged tile payload not shared");
            for(const auto& tile:initial->tiles) for(std::size_t variant=0U;variant<graphics::forest_species.size();++variant) {
                std::size_t covered=0U;
                for(const auto& chunk:tile->chunks[variant]) {
                    require(chunk.first==covered&&chunk.count>0U,"invalid prepared spatial chunks");
                    covered+=chunk.count;
                }
                require(covered==tile->instances[variant].size(),"chunk indexing lost trees");
                for(const auto& tree:tile->instances[variant]) {
                    require(((tree.land_cover & graphics::terrain_vegetation_species_mask) >>
                        graphics::terrain_vegetation_species_shift)==variant,
                        "tree was grouped under the wrong shared species prototype");
                    const auto mask=(tree.land_cover&graphics::terrain_vegetation_ready_mask_bits)>>
                        graphics::terrain_vegetation_ready_mask_shift;
                    require(mask==(tree.stable_id<=5U?5U:4U),"partial LOD readiness misencoded");
                }
            }
            raw.erase(raw.begin()+1); // Withdraw Near while retaining the exact Far population.
            const auto withdrawn=graphics::prepare_vegetation_render_scene(raw,initial);
            require(withdrawn->tiles.size()==2U&&withdrawn->tiles[0]!=initial->tiles[1],
                "changed readiness reused stale GPU payload");
            require(withdrawn->tiles[1]==initial->tiles[2],"unrelated Far tile recreated");
            for(const auto& variant:withdrawn->tiles[0]->instances) for(const auto& tree:variant)
                require(((tree.land_cover>>graphics::terrain_vegetation_ready_mask_shift)&7U)==4U,
                    "withdrawn Near remained ready");
            raw[0].instances[0].position[1]+=9.0F;
            const auto edited=graphics::prepare_vegetation_render_scene(raw,withdrawn);
            require(edited->tiles[0]!=withdrawn->tiles[0]&&edited->tiles[1]==withdrawn->tiles[1],
                "edited tile did not selectively replace immutable payload");
            require(withdrawn->tiles[0]->instances[1U][0U].position[1]==0.0F,
                "retained scene mutated after replacement");
            auto collision=std::make_shared<graphics::PreparedVegetationScene>(*edited);
            auto bad=std::make_shared<graphics::PreparedVegetationTile>(*edited->tiles[0]);
            const auto changed_offset=static_cast<std::size_t>(
                bad->instances[1U].data()-bad->packed_instances.data());
            bad->packed_instances[changed_offset].position[1]+=1.0F; // Preserve hash deliberately.
            collision->tiles[0]=bad;
            const auto validated=graphics::prepare_vegetation_render_scene(raw,collision);
            require(validated->tiles[0]!=bad,"content hash collision bypassed exact validation");
            raw.push_back(raw.front());
            const auto duplicate=graphics::prepare_vegetation_render_scene(raw,validated);
            require(duplicate->instance_count==13U&&duplicate->tiles.size()==2U,
                "overlapping tile records duplicated instances");
            const auto empty=graphics::prepare_vegetation_render_scene({});
            require(empty->tiles.empty()&&empty->instance_count==0U,"empty scene retained trees");
        }
        {
            // Identity-ordered canonical populations scatter consecutive trees
            // over an entire tile. Prepared Morton ranges must substantially
            // tighten bounds while retaining every shader record exactly.
            graphics::TerrainVegetationTile shuffled;
            shuffled.id={-2,3};
            std::unordered_map<std::uint64_t,graphics::TerrainVegetationInstance> by_id;
            for(std::uint32_t i=0U;i<1024U;++i) {
                const auto cell=(i*405U+37U)%1024U;
                graphics::TerrainVegetationInstance tree;
                tree.stable_id=static_cast<std::uint64_t>(cell+1U)*4U;
                tree.position[0]=-1024.0F+static_cast<float>(cell%32U)*16.0F+8.0F;
                tree.position[1]=static_cast<float>(cell%7U);
                tree.position[2]=1536.0F+static_cast<float>(cell/32U)*16.0F+8.0F;
                tree.scale=1.0F+static_cast<float>(cell%3U)*.1F;
                tree.yaw=static_cast<float>(cell)*.001F;tree.land_cover=(2U<<8U)|3U;
                shuffled.instances.push_back(tree);by_id.emplace(tree.stable_id,tree);
            }
            const auto original_chunks=graphics::vegetation_visibility_chunks(
                shuffled.instances,3.85,10.5,graphics::prepared_vegetation_visibility_chunk_size);
            const std::array raw{shuffled};
            const auto compact=graphics::prepare_vegetation_render_scene(raw);
            require(compact->instance_count==1024U&&compact->tiles.size()==1U,
                "Morton sorting changed population");
            const auto& prepared=*compact->tiles.front();
            require(prepared.instances[0U].size()==1024U&&prepared.chunks[0U].size()==16U,
                "resident spatial range size changed");
            std::set<std::uint64_t> seen;
            for(const auto& record:prepared.instances[0U]) {
                require(seen.insert(record.stable_id).second,"Morton sorting duplicated a tree");
                auto actual=record;
                actual.land_cover&=~graphics::terrain_vegetation_ready_mask_bits;
                const auto& expected_record=by_id.at(actual.stable_id);
                require(std::memcmp(&actual,&expected_record,sizeof(actual))==0,
                    "Morton sorting changed tree attributes");
            }
            const auto area=[](const auto& chunks) {
                double sum=0.0;
                for(const auto& chunk:chunks) sum+=
                    static_cast<double>(chunk.bounds.maximum[0]-chunk.bounds.minimum[0])*
                    static_cast<double>(chunk.bounds.maximum[2]-chunk.bounds.minimum[2]);
                return sum;
            };
            require(area(prepared.chunks[0U])<area(original_chunks)*.25,
                "Morton ordering did not tighten spatial ranges");
            require(graphics::prepare_vegetation_render_scene(raw,compact)==compact,
                "spatial permutation prevented exact payload reuse");
            auto reversed=raw;
            std::reverse(reversed[0U].instances.begin(),reversed[0U].instances.end());
            const auto reordered=graphics::prepare_vegetation_render_scene(reversed);
            require(std::memcmp(prepared.instances[0U].data(),
                reordered->tiles[0U]->instances[0U].data(),1024U*sizeof(graphics::TerrainVegetationInstance))==0,
                "spatial GPU order depends on canonical enumeration order");
        }
        {
            const auto tile=[](std::int32_t x,std::uint32_t lod,std::uint64_t id) {
                graphics::TerrainVegetationTile value;value.id={x,0};
                graphics::TerrainVegetationInstance instance{};instance.stable_id=id;
                instance.land_cover=lod<<8U;value.instances.push_back(instance);return value;
            };
            graphics::TerrainVegetationPublicationCache cache;
            graphics::TerrainVegetationResult a;a.view.center={0,0};
            a.tiles.push_back(tile(1,2U,101U));cache.apply(std::move(a));
            graphics::TerrainVegetationResult b;b.view.center={1024,0};
            b.tiles.push_back(tile(2,2U,202U));cache.apply(std::move(b));
            require(cache.regions()==2U&&cache.tiles().size()==2U,
                "two-region cache did not retain both full views");
            graphics::TerrainVegetationResult back;back.view.center={0,0};
            back.publication=graphics::TerrainVegetationResult::Publication::NearDelta;
            back.tiles.push_back(tile(1,0U,111U));cache.apply(std::move(back));
            require(cache.regions()==2U&&cache.tiles().size()==3U,
                "return delta discarded retained far coverage");
            graphics::TerrainVegetationResult c;c.view.center={2048,0};
            c.publication=graphics::TerrainVegetationResult::Publication::NearDelta;
            c.tiles.push_back(tile(3,2U,303U));cache.apply(std::move(c));
            require(cache.regions()==3U&&cache.tiles().size()==4U,
                "partial moving view evicted complete coverage");
            graphics::TerrainVegetationResult complete;complete.view.center={2048,0};
            complete.publication=graphics::TerrainVegetationResult::Publication::Replace;
            complete.tiles.push_back(tile(3,2U,303U));cache.apply(std::move(complete));
            require(cache.regions()==2U&&cache.tiles().size()==3U,
                "complete moving view did not prune old coverage");
            cache.clear();require(cache.regions()==0U&&cache.tiles().empty(),
                "world epoch clear retained vegetation regions");
        }
        {
            graphics::AsyncTerrainVegetation progressive;
            require(progressive.request(terrain,roads,1,view),"progressive initial change");
            auto publications=drain_all(progressive);
            require(publications.size()>=2U,"tile batches were not published before full view");
            require(publications.front().publication==
                graphics::TerrainVegetationResult::Publication::NearDelta,
                "first publication was not a near-tile delta");
            require(publications.front().render_scene->tiles.size()<=4U&&
                publications.front().instances<publications.back().instances,
                "first tile batch was not bounded below full population");
            require(std::all_of(publications.front().render_scene->tiles.begin(),
                publications.front().render_scene->tiles.end(),
                [](const auto& tile){return tile->lod==0U;}),
                "first tile batch contained distant LODs");
            require(publications.back().publication==
                graphics::TerrainVegetationResult::Publication::Replace,
                "progressive sequence did not finish with full replacement");
            const auto resident=publications.back().render_scene;
            const auto full_size=resident->tiles.size();
            auto moved=view;moved.center.x+=1024.0;
            require(!progressive.request(terrain,roads,1,moved),"camera move changed epoch");
            auto moved_publications=drain_all(progressive);
            require(!moved_publications.empty()&&moved_publications.front().publication==
                graphics::TerrainVegetationResult::Publication::NearDelta,
                "fast move did not publish Near first");
            require(moved_publications.front().render_scene->tiles.size()>=full_size,
                "Near delta erased ready distant coverage");
        }
        {
            // A camera move supersedes any unfinished tile plan. Changing the
            // world epoch while its first batch runs must not publish old trees.
            graphics::AsyncTerrainVegetation epoch_worker;
            auto second=view;second.center.x+=1024.0;
            require(epoch_worker.request(terrain,roads,20,view),"epoch setup world missing");
            require(!epoch_worker.request(terrain,roads,20,second),"camera move changed setup epoch");
            const auto moved_batches=drain_all(epoch_worker);
            require(!moved_batches.empty()&&
                moved_batches.back().view.center.x==second.center.x&&
                moved_batches.back().publication==graphics::TerrainVegetationResult::Publication::Replace,
                "latest camera plan was not completed");
            require(epoch_worker.request(terrain,roads,21,view),"road epoch change missed");
            const auto after_change=drain_all(epoch_worker);
            // An edit inside the same world withholds the partial near batches so the renderer
            // keeps the previous forest; the first published result is the complete rebuild.
            require(!after_change.empty()&&after_change.front().publication==
                graphics::TerrainVegetationResult::Publication::Replace,
                "edited world must publish its complete rebuild first");
        }
        graphics::AsyncTerrainVegetation worker;
        require(worker.request(terrain, roads, 1, view), "initial content change");
        auto first = drain(worker);
        require(first.has_value(), "first population missing");
        require(first->instances==expected.instances,"initial scene population changed");
        equal(*first, expected);
        require(!worker.request(terrain, roads, 1, view), "unchanged world invalidated");
        auto reused = drain(worker);
        require(reused && reused->generated_tiles == 0, "same tiles regenerated");
        equal(*reused, expected);
        require(first->render_scene==reused->render_scene,"worker rebuilt an unchanged render scene");
        for(std::size_t i=0U;i<first->render_scene->tiles.size();++i)
            require(first->render_scene->tiles[i]==reused->render_scene->tiles[i],
                "worker did not preserve immutable tile identity");
        require(worker.metrics().scene_snapshots == 1, "scene copied repeatedly");
        auto moved_inside_tile=view;
        moved_inside_tile.center.x+=32.0;
        require(!worker.request(terrain,roads,1,moved_inside_tile),"local camera move invalidated forest placement");
        auto stable_tiles=drain(worker);
        require(stable_tiles && stable_tiles->render_scene==first->render_scene,
            "movement inside the same tile coverage rewrote immutable LOD payloads");

        {
            std::optional<graphics::TerrainVegetationInstance> target;
            for(const auto& tile:expected.tiles) for(const auto& tree:tile.instances)
                if(!target && std::abs(tree.position[0])<300 && std::abs(tree.position[2])<300) target=tree;
            require(target.has_value(),"facility exclusion fixture has no trees");
            auto airport=view;
            airport.excluded_footprints.push_back({target->position[0],target->position[2],55,200,.67});
            const auto filtered_reference=reference(airport);
            require(filtered_reference.instances<expected.instances,"rotated facility did not exclude any real tree");
            for(const auto& tile:filtered_reference.tiles) for(const auto& tree:tile.instances) {
                const auto& site=airport.excluded_footprints.front();
                const double dx=tree.position[0]-site.center_x,dz=tree.position[2]-site.center_z;
                const double c=std::cos(site.rotation),s=std::sin(site.rotation);
                require(std::abs(dx*c+dz*s)>site.width*.5+graphics::vegetation_facility_clearance ||
                    std::abs(-dx*s+dz*c)>site.depth*.5+graphics::vegetation_facility_clearance,
                    "tree crown entered the rotated physical site");
            }
            const auto immediate=graphics::exclude_vegetation_footprints(first->render_scene,airport.excluded_footprints);
            require(immediate && immediate!=first->render_scene && immediate->instance_count<first->instances,
                "new site did not immediately clear its resident trees");
            require(graphics::exclude_vegetation_footprints(immediate,airport.excluded_footprints)==immediate,
                "already protected vegetation was needlessly replaced on publication");
            const auto guarded=graphics::prepare_terrain_vegetation_publication(*first,airport.excluded_footprints);
            require(guarded && guarded->instance_count==immediate->instance_count,
                "an older publication restored trees into the new site");
            graphics::TerrainVegetationResult guarded_result;
            guarded_result.render_scene=guarded;guarded_result.instances=guarded->instance_count;
            equal(guarded_result,filtered_reference);
            graphics::TerrainVegetationResult immediate_result;
            immediate_result.render_scene=immediate;immediate_result.instances=immediate->instance_count;
            equal(immediate_result,filtered_reference);
            require(std::any_of(first->render_scene->tiles.begin(),first->render_scene->tiles.end(),[&](const auto& old_tile) {
                return std::find(immediate->tiles.begin(),immediate->tiles.end(),old_tile)!=immediate->tiles.end();
            }),"facility edit unnecessarily rebuilt every forest tile");

            worker.request(terrain,roads,1,view); // Leave a prior unfiltered job in flight.
            const auto before=worker.metrics().discarded;
            require(worker.request(terrain,roads,1,airport),"facility change did not invalidate the worker");
            const auto built=drain(worker);
            require(built && worker.metrics().discarded>before,"stale pre-construction vegetation was published");
            equal(*built,filtered_reference);
            require(graphics::prepare_terrain_vegetation_publication(*built,airport.excluded_footprints)==built->render_scene,
                "matching worker publication needlessly rebuilt a safe scene");
            require(worker.request(terrain,roads,1,view),"facility removal did not invalidate the worker");
            const auto restored=drain(worker);
            require(restored && restored->instances==expected.instances,"demolition did not restore natural trees");
            equal(*restored,expected);
        }

        // Streaming pages changes owned storage, not the world or canonical IDs.
        const auto snapshots_before_stream=worker.metrics().scene_snapshots;
        const auto content_before_stream = terrain.render_content_hash();
        const auto residency_before_stream = terrain.render_revision();
        terrain.update_residency(8192, 0, 1);
        require(terrain.render_revision() != residency_before_stream &&
            terrain.render_content_hash() == content_before_stream, "invalid residency-only setup");
        require(!worker.request(terrain, roads, 1, view), "page streaming invalidated world");
        auto streamed = drain(worker);
        require(streamed && streamed->generated_tiles == 0, "streaming regenerated canonical trees");
        equal(*streamed, expected);
        require(worker.metrics().scene_snapshots == snapshots_before_stream+1, "resident page snapshot not refreshed");
        terrain.update_residency(0, 0, 2);

        // Exercise all three LOD rings, not only nearby tiles.
        unsigned lod_mask = 0;
        for (const auto center_x : {128.0, -800.0, -2400.0}) {
            auto ring_view = view; ring_view.center.x = center_x;
            worker.request(terrain, roads, 1, ring_view);
            auto ring = drain(worker);
            require(ring.has_value(), "ring missing");
            equal(*ring, reference(ring_view));
            for(const auto& tile:ring->render_scene->tiles) lod_mask|=1U<<tile->lod;
        }
        require(lod_mask == 7U, "Near/Mid/Far parity coverage missing");

        // Rapid camera requests remain latest-only, while the last completed
        // view stays valid for renderer fallback until its replacement arrives.
        auto rapid_a=view;rapid_a.center.x=-3000.0;
        auto rapid_b=view;rapid_b.center.x=3000.0;
        auto rapid_c=view;rapid_c.center.y=3000.0;
        const auto discarded_before_move=worker.metrics().discarded;
        require(!worker.request(terrain,roads,1,rapid_a),"camera move invalidated world");
        require(!worker.request(terrain,roads,1,rapid_b),"rapid move invalidated world");
        require(!worker.request(terrain,roads,1,rapid_c),"latest move invalidated world");
        auto rapid=drain(worker);
        require(rapid&&rapid->view.center.x==rapid_c.center.x&&
            rapid->view.center.y==rapid_c.center.y,"rapid move did not publish latest view");
        require(worker.metrics().coalesced>0,"rapid requests were not bounded/coalesced");
        require(worker.metrics().discarded==discarded_before_move,
            "completed same-world moving tiles were discarded");

        // Mutating live roads cannot change an already submitted snapshot.
        worker.request(terrain, roads, 1, view);
        require(roads.add_node({61U, {-512.0, 128.0}, {}}), "road node");
        require(roads.add_node({62U, {1024.0, 128.0}, {}}), "road node");
        require(roads.add_segment({71U,61U,62U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,128.0,1.0,{}}), "road segment");
        auto isolated_roads = drain(worker);
        require(isolated_roads.has_value(), "old-road job lost");
        equal(*isolated_roads, expected);
        require(worker.request(terrain, roads, 10, view), "new roads not detected");
        auto new_roads = drain(worker);
        require(new_roads && new_roads->instances < expected.instances, "road clearance not applied");
        equal(*new_roads, reference(view));

        // Snapshot owns every page/view, including edited pages evicted to storage.
        auto& page = terrain.ensure_resident({0,0});
        std::fill(page.heights.begin(), page.heights.end(), 4.0F);
        page.edited = true; ++page.version; terrain.notify_render_content_changed();
        const auto snapshot = terrain.render_world_snapshot();
        require(snapshot->find_page({0,0}) != &page, "snapshot borrows live page");
        for (const auto* owned : snapshot->resident_pages())
            require(owned == snapshot->find_page(owned->coord), "snapshot views point into source");
        require(terrain.release({0,0}), "edited page release");
        const auto stored = terrain.render_world_snapshot();
        require(stored->sample_render_height(40,40) == 4, "stored edits lost");
        auto& edited = terrain.ensure_resident({0,0});
        std::fill(edited.heights.begin(), edited.heights.end(), 8.0F);
        edited.edited = true; ++edited.version; terrain.notify_render_content_changed();
        require(snapshot->sample_render_height(40,40) == 4 && stored->sample_render_height(40,40) == 4,
            "source mutation leaked into snapshot");

        // A terrain-only edit must invalidate an in-flight result even when
        // road identity and camera coordinates are unchanged.
        worker.request(terrain, roads, 10, view);
        const auto discarded_before_edit = worker.metrics().discarded;
        std::fill(edited.heights.begin(), edited.heights.end(), 12.0F);
        ++edited.version; terrain.notify_render_content_changed();
        require(worker.request(terrain, roads, 10, view), "terrain-only edit not detected");
        auto sculpted = drain(worker);
        require(sculpted && worker.metrics().discarded > discarded_before_edit,
            "old terrain result published");
        equal(*sculpted, reference(view));

        // Content replacement rejects an old future even if it already finished.
        worker.request(terrain, roads, 1, view);
        const auto discarded = worker.metrics().discarded;
        require(worker.request(terrain, roads, 2, view), "road replacement missed");
        auto latest = view; latest.center.x += 64;
        worker.request(terrain, roads, 2, latest);
        auto newest = drain(worker);
        require(newest && newest->view.center.x == latest.center.x, "latest camera request lost");
        require(worker.metrics().discarded > discarded && worker.metrics().coalesced > 0,
            "stale scene or queue coalescing not checked");
        equal(*newest, reference(latest));

        // The queued job retains the exclusion contract used by authored cities.
        auto excluded = view;
        excluded.excluded_bounds = graphics::RoadRenderBounds{-256,-256,512,512};
        worker.request(terrain, roads, 2, excluded);
        auto filtered = drain(worker);
        require(filtered && filtered->instances < newest->instances, "exclusion ignored");
        equal(*filtered, reference(excluded));

        worker.request(terrain, roads, 2, view);
        worker.invalidate();
        require(!drain(worker), "invalidated world republished");
        require(worker.request(terrain, roads, 2, view), "reset did not request same-ID world");
        require(drain(worker).has_value(), "reset did not recover");
        {
            graphics::AsyncTerrainVegetation joining;
            joining.request(terrain, roads, 2, view);
        } // Joins safely with work in flight.
        {
            // Authored terraces still own their parks and field trees. Only
            // non-buildable V5 hillsides may bypass the blueprint exclusion.
            terrain::TerrainConfig hillside_config;
            hillside_config.generator_version = terrain::terrain_generator_hachiyo_version;
            hillside_config.sample_spacing = 8.0;
            terrain::TerrainHeightfield hillside(hillside_config);
            transport::RoadNetworkSource empty_roads;
            graphics::TerrainVegetationCanonicalCache cache;
            cache.invalidate(hillside_config.seed, hillside.render_content_hash(), 0U);
            graphics::TerrainVegetationView local{{-512,512,1024,1024},{256,768},
                graphics::RoadRenderBounds{-512,512,1024,1024}};
            require(graphics::build_terrain_vegetation_view(cache,hillside,empty_roads,local).instances==0U,
                "default authored exclusion became porous");
            local.hachiyo_hillside_handoff=true;
            const auto near=graphics::build_terrain_vegetation_view(cache,hillside,empty_roads,local);
            require(near.instances>100U,"hillside handoff is vacuous");
            const auto population=[](const graphics::TerrainVegetationResult& result) {
                std::map<std::uint64_t,graphics::TerrainVegetationInstance> records;
                for(const auto& tile:result.tiles) for(auto tree:tile.instances) {
                    require(terrain::hachiyo_height(tree.position[0],tree.position[2])>1.0,
                        "flat authored parks or farmland duplicated");
                    require(!terrain::hachiyo_buildable_land(tree.position[0],tree.position[2]),
                        "authored building terrace invaded by forest");
                    tree.land_cover &= 255U | graphics::terrain_vegetation_species_mask |
                        graphics::terrain_vegetation_lake_scrub_bit |
                        (graphics::vegetation_terrain_normal_mask << graphics::vegetation_terrain_normal_source_shift) |
                        graphics::terrain_vegetation_full_growth_bit;
                    const auto [it,inserted]=records.emplace(tree.stable_id,tree);
                    if(!inserted) require(std::memcmp(&it->second,&tree,sizeof(tree))==0,
                        "overlapping LODs disagree on canonical tree");
                }
                return records;
            };
            const auto near_records=population(near);
            const auto same=[&](const graphics::TerrainVegetationResult& result) {
                const auto actual=population(result);
                require(actual.size()==near_records.size(),"camera or publication changed woodland population");
                for(const auto& [id,tree]:near_records) {
                    const auto found=actual.find(id);
                    require(found!=actual.end()&&std::memcmp(&tree,&found->second,sizeof(tree))==0,
                        "hillside tree identity, position or scale popped across LOD");
                }
            };
            same(graphics::build_terrain_vegetation_bootstrap(cache,hillside,empty_roads,local));
            auto distant=local; distant.center={-4000,768};
            same(graphics::build_terrain_vegetation_view(cache,hillside,empty_roads,distant));
            require(cache.generated_tiles()==3U,"camera regenerated canonical woodland tiles");
            // Other generators and asset audits must never inherit this exception.
            graphics::TerrainVegetationCanonicalCache legacy_cache;
            legacy_cache.invalidate(config.seed,terrain.render_content_hash(),0U);
            require(graphics::build_terrain_vegetation_view(legacy_cache,terrain,empty_roads,local).instances==0U,
                "V5 ownership exception leaked into another generator");
            graphics::AsyncTerrainVegetation ownership_worker;
            require(ownership_worker.request(hillside,empty_roads,1U,local),"initial hillside ownership missed");
            require(drain(ownership_worker).has_value(),"hillside publication missing");
            local.hachiyo_hillside_handoff=false;
            require(ownership_worker.request(hillside,empty_roads,1U,local),"ownership change did not clear stale woodland");
            const auto cleared=drain(ownership_worker);
            require(cleared&&cleared->instances==0U,"strict exclusion retained old hillside trees");
        }
        std::cout << "async vegetation: immutable snapshots, population parity, cache reuse, bounded queue, stale rejection, reset PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
