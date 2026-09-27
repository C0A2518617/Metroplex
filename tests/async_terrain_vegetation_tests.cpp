#include "engine/graphics/async_terrain_vegetation.h"
#include "engine/terrain/hachiyo_region.h"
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
        for(std::size_t variant=0U;variant<4U;++variant) {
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
        for(const auto& variant:tile->instances) for(const auto& instance:variant) {
            readiness[instance.stable_id]|=1U<<tile->lod;
            ++actual_count;
        }
    }
    require(actual_count==scene.instance_count,"prepared instance accounting changed");
    for(const auto& tile:scene.tiles) for(const auto& variant:tile->instances)
        for(const auto& instance:variant)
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
        const auto expected = reference(view);
        require(expected.instances > 100, "vacuous empty reference");
        {
            // Partial LOD populations must encode per-tree availability, not
            // simply the set of LOD layers present in the surrounding tile.
            std::vector<graphics::TerrainVegetationTile> raw(3U);
            raw[0].id={0,0};raw[1].id={0,0};raw[2].id={1,0};
            for(std::uint64_t id=1U;id<=12U;++id) {
                graphics::TerrainVegetationInstance tree;
                tree.stable_id=id;tree.position[0]=static_cast<float>(id)*4.0F;
                tree.land_cover=2U<<8U;raw[0].instances.push_back(tree);
                if(id<=5U) { tree.land_cover=0U;raw[1].instances.push_back(tree); }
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
            for(const auto& tile:initial->tiles) for(std::size_t variant=0U;variant<4U;++variant) {
                std::size_t covered=0U;
                for(const auto& chunk:tile->chunks[variant]) {
                    require(chunk.first==covered&&chunk.count>0U,"invalid prepared spatial chunks");
                    covered+=chunk.count;
                }
                require(covered==tile->instances[variant].size(),"chunk indexing lost trees");
                for(const auto& tree:tile->instances[variant]) {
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
            require(!after_change.empty()&&after_change.front().publication==
                graphics::TerrainVegetationResult::Publication::NearDelta,
                "new-world near batch missing");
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

        // Streaming pages changes owned storage, not the world or canonical IDs.
        const auto content_before_stream = terrain.render_content_hash();
        const auto residency_before_stream = terrain.render_revision();
        terrain.update_residency(8192, 0, 1);
        require(terrain.render_revision() != residency_before_stream &&
            terrain.render_content_hash() == content_before_stream, "invalid residency-only setup");
        require(!worker.request(terrain, roads, 1, view), "page streaming invalidated world");
        auto streamed = drain(worker);
        require(streamed && streamed->generated_tiles == 0, "streaming regenerated canonical trees");
        equal(*streamed, expected);
        require(worker.metrics().scene_snapshots == 2, "resident page snapshot not refreshed");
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
                    tree.land_cover &= 0xffU;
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
