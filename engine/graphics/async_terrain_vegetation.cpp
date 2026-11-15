#include "engine/graphics/async_terrain_vegetation.h"
#include "engine/core/hitch_scope.h"
#include "engine/jobs/job_system.h"
#include "engine/terrain/hachiyo_region.h"
#include <atomic>
#include <chrono>
#include <future>
#include <iterator>
#include <set>
#include <tuple>

namespace metroplex::graphics {
namespace {
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}
bool same_footprints(std::span<const building::ParcelFootprint> a,
    std::span<const building::ParcelFootprint> b) {
    return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),[](const auto& x,const auto& y) {
        return x.center_x==y.center_x && x.center_z==y.center_z && x.width==y.width &&
            x.depth==y.depth && x.rotation==y.rotation;
    });
}
bool same_area_boundaries(std::span<const land_use::PlacedArea> left,
    std::span<const land_use::PlacedArea> right) {
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
        [](const auto& a, const auto& b) { return a.boundary == b.boundary; });
}
void exclude_authored_landscape(std::vector<TerrainVegetationTile>& tiles,
    const terrain::TerrainHeightfield& terrain, const TerrainVegetationView& view) {
    if (!view.excluded_bounds && view.excluded_footprints.empty() && view.excluded_areas.empty()) return;
    const auto sites=vegetation_facility_exclusions(view.excluded_footprints, view.excluded_areas);
    const bool handoff = view.hachiyo_hillside_handoff &&
        terrain::terrain_generator_is_hachiyo(terrain.config().generator_version);
    for (auto& tile : tiles) {
      std::vector<const VegetationFacilityExclusion*> local;
      for(const auto& site:sites) if(site.intersects(tile.bounds)) local.push_back(&site);
      std::erase_if(tile.instances, [&](const auto& instance) {
        const double x = instance.position[0], z = instance.position[2];
        if(std::any_of(local.begin(),local.end(),[&](const auto* site){return site->contains(x,z);})) return true;
        if(!view.excluded_bounds) return false;
        const auto& bounds=*view.excluded_bounds;
        if (!(x >= bounds.minimum_x && x < bounds.maximum_x &&
              z >= bounds.minimum_y && z < bounds.maximum_y)) return false;
        const auto cover = static_cast<terrain::TerrainLandCover>(instance.land_cover & 0xffU);
        const bool woodland = cover == terrain::TerrainLandCover::Forest ||
            cover == terrain::TerrainLandCover::SparseForest ||
            cover == terrain::TerrainLandCover::RiparianForest;
        // Original geography owns this decision, never camera LOD, page
        // residency or an edited height that could turn a city lot into forest.
        return !(handoff && woodland && (terrain.config().generator_version == terrain::terrain_generator_alpine_hachiyo_version ?
            terrain::hachiyo_alpine_height(x,z) : terrain.config().generator_version == terrain::terrain_generator_landform_hachiyo_version ?
            terrain::hachiyo_landform_height(x, z) : terrain::hachiyo_height(x, z)) > 1.0);
      });
    }
    std::erase_if(tiles, [](const auto& tile) { return tile.instances.empty(); });
}
bool same_exclusion(const TerrainVegetationView& a, const TerrainVegetationView& b) {
    if (!same_footprints(a.excluded_footprints,b.excluded_footprints) ||
        !same_area_boundaries(a.excluded_areas,b.excluded_areas) ||
        a.hachiyo_hillside_handoff != b.hachiyo_hillside_handoff ||
        a.excluded_bounds.has_value() != b.excluded_bounds.has_value()) return false;
    if (!a.excluded_bounds) return true;
    return a.excluded_bounds->minimum_x == b.excluded_bounds->minimum_x &&
        a.excluded_bounds->minimum_y == b.excluded_bounds->minimum_y &&
        a.excluded_bounds->maximum_x == b.excluded_bounds->maximum_x &&
        a.excluded_bounds->maximum_y == b.excluded_bounds->maximum_y;
}

struct VegetationWorkTile {
    TerrainVegetationTileId id{};
    TerrainVegetationLod lod=TerrainVegetationLod::Near;
};

std::vector<VegetationWorkTile> plan_vegetation_tiles(const TerrainVegetationView& view,
    transport::RoadWorldPosition previous_center) {
    std::vector<VegetationWorkTile> plan;
    constexpr double tile_size=512.0;
    if (!(view.bounds.minimum_x<view.bounds.maximum_x &&
          view.bounds.minimum_y<view.bounds.maximum_y) ||
        !std::isfinite(view.bounds.minimum_x) || !std::isfinite(view.bounds.maximum_x) ||
        !std::isfinite(view.bounds.minimum_y) || !std::isfinite(view.bounds.maximum_y) ||
        !std::isfinite(view.center.x) || !std::isfinite(view.center.y)) return plan;
    const double first_x=std::floor(view.bounds.minimum_x/tile_size);
    const double last_x=std::floor(std::nextafter(
        view.bounds.maximum_x,view.bounds.minimum_x)/tile_size);
    const double first_z=std::floor(view.bounds.minimum_y/tile_size);
    const double last_z=std::floor(std::nextafter(
        view.bounds.maximum_y,view.bounds.minimum_y)/tile_size);
    constexpr double index_min=static_cast<double>(std::numeric_limits<std::int32_t>::min());
    constexpr double index_max=static_cast<double>(std::numeric_limits<std::int32_t>::max());
    if (first_x<index_min || last_x>index_max || first_z<index_min || last_z>index_max ||
        last_x<first_x || last_z<first_z) return plan;
    const auto x0=static_cast<std::int64_t>(first_x);
    const auto x1=static_cast<std::int64_t>(last_x);
    const auto z0=static_cast<std::int64_t>(first_z);
    const auto z1=static_cast<std::int64_t>(last_z);
    if (x1<x0 || z1<z0 ||
        x1-x0>100'000 || z1-z0>100'000 ||
        (x1-x0+1)*(z1-z0+1)>100'000) return plan;
    const double predicted_x=view.center.x+std::clamp((view.center.x-previous_center.x)*2.0,
        -3.0*tile_size,3.0*tile_size);
    const double predicted_z=view.center.y+std::clamp((view.center.y-previous_center.y)*2.0,
        -3.0*tile_size,3.0*tile_size);
    for (std::size_t lod=0U;lod<terrain_vegetation_lod_rings.size();++lod) {
        const auto& ring=terrain_vegetation_lod_rings[lod];
        std::vector<TerrainVegetationTileId> selected;
        for (auto z=z0;z<=z1;++z) for (auto x=x0;x<=x1;++x) {
            const double min_x=x*tile_size,min_z=z*tile_size;
            const double max_x=min_x+tile_size,max_z=min_z+tile_size;
            const double nearest=std::hypot(std::clamp(view.center.x,min_x,max_x)-view.center.x,
                std::clamp(view.center.y,min_z,max_z)-view.center.y);
            const double farthest=std::max({std::hypot(min_x-view.center.x,min_z-view.center.y),
                std::hypot(max_x-view.center.x,min_z-view.center.y),
                std::hypot(min_x-view.center.x,max_z-view.center.y),
                std::hypot(max_x-view.center.x,max_z-view.center.y)});
            if (nearest<ring.resident_maximum && farthest>=ring.resident_minimum)
                selected.push_back({static_cast<std::int32_t>(x),static_cast<std::int32_t>(z)});
        }
        const auto distance_squared=[&](const TerrainVegetationTileId& id,
            double center_x,double center_z) {
            const double dx=(id.x+.5)*tile_size-center_x;
            const double dz=(id.z+.5)*tile_size-center_z;
            return dx*dx+dz*dz;
        };
        std::stable_sort(selected.begin(),selected.end(),[&](const auto& a,const auto& b) {
            const double da=distance_squared(a,view.center.x,view.center.y);
            const double db=distance_squared(b,view.center.x,view.center.y);
            return da!=db?da<db:(a.z!=b.z?a.z<b.z:a.x<b.x);
        });
        selected.resize(std::min(selected.size(),ring.maximum_tiles));
        // Membership stays identical to the synchronous renderer; movement
        // only changes which already selected tiles are populated first.
        std::stable_sort(selected.begin(),selected.end(),[&](const auto& a,const auto& b) {
            const double da=distance_squared(a,predicted_x,predicted_z);
            const double db=distance_squared(b,predicted_x,predicted_z);
            return da!=db?da<db:(a.z!=b.z?a.z<b.z:a.x<b.x);
        });
        for (const auto id:selected)
            plan.push_back({id,static_cast<TerrainVegetationLod>(lod)});
    }
    return plan;
}

std::shared_ptr<const PreparedVegetationScene> prepare_vegetation_delta(
    const TerrainVegetationPublicationCache& publications,
    const std::shared_ptr<const PreparedVegetationScene>& previous,
    const std::set<std::array<std::int32_t,2U>>& changed_ids) {
    auto affected=changed_ids;
    const auto active=publications.active_keys();
    if(previous) for(const auto& tile:previous->tiles)
        if(!active.contains({tile->id.x,tile->id.z,static_cast<std::int32_t>(tile->lod)}))
            affected.insert({tile->id.x,tile->id.z});
    if(affected.empty()) return previous?previous:
        std::make_shared<PreparedVegetationScene>();
    const auto changed=publications.tiles_for_ids(affected);
    const auto fresh=prepare_vegetation_render_scene(changed,previous);
    if(!previous) return fresh;
    auto merged=std::make_shared<PreparedVegetationScene>();
    merged->tiles.reserve(previous->tiles.size()+fresh->tiles.size());
    for(const auto& tile:previous->tiles) {
        if(affected.contains({tile->id.x,tile->id.z})) continue;
        merged->tiles.push_back(tile);
        merged->instance_count+=tile->packed_instances.size();
    }
    for(const auto& tile:fresh->tiles) {
        merged->tiles.push_back(tile);
        merged->instance_count+=tile->packed_instances.size();
    }
    std::sort(merged->tiles.begin(),merged->tiles.end(),[](const auto& a,const auto& b) {
        return std::tuple{a->id.x,a->id.z,a->lod}<
            std::tuple{b->id.x,b->id.z,b->lod};
    });
    if(previous&&previous->instance_count==merged->instance_count&&
        previous->tiles==merged->tiles) return previous;
    return merged;
}
}

std::shared_ptr<const PreparedVegetationScene> exclude_vegetation_footprints(
    const std::shared_ptr<const PreparedVegetationScene>& scene,
    std::span<const building::ParcelFootprint> footprints,
    std::span<const land_use::PlacedArea> areas) {
    if(!scene || (footprints.empty() && areas.empty())) return scene;
    const auto sites=vegetation_facility_exclusions(footprints, areas);
    if(sites.empty()) return scene;
    std::set<std::array<std::int32_t,2U>> changed;
    // Most worker publications already exclude the current sites. Find a
    // real conflicting tree first so camera updates do not copy nearby tiles.
    for(const auto& tile:scene->tiles) {
        if(changed.contains({tile->id.x,tile->id.z})) continue;
        const RoadRenderBounds bounds{tile->id.x*512.0,tile->id.z*512.0,
            (tile->id.x+1.0)*512.0,(tile->id.z+1.0)*512.0};
        if(std::none_of(sites.begin(),sites.end(),[&](const auto& site) {return site.intersects(bounds);}))
            continue;
        bool hit=false;
        for(std::size_t variant=0;variant<forest_species.size() && !hit;++variant)
            hit=std::any_of(tile->instances[variant].begin(),tile->instances[variant].end(),[&](const auto& tree) {
                return std::any_of(sites.begin(),sites.end(),[&](const auto& site) {
                    return site.contains(tree.position[0],tree.position[2]);
                });
            });
        if(hit) changed.insert({tile->id.x,tile->id.z});
    }
    if(changed.empty()) return scene;
    std::vector<TerrainVegetationTile> candidates;
    for(const auto& tile:scene->tiles) {
        if(!changed.contains({tile->id.x,tile->id.z})) continue;
        const RoadRenderBounds bounds{tile->id.x*512.0,tile->id.z*512.0,
            (tile->id.x+1.0)*512.0,(tile->id.z+1.0)*512.0};
        std::vector<const VegetationFacilityExclusion*> local;
        for(const auto& site:sites) if(site.intersects(bounds)) local.push_back(&site);
        TerrainVegetationTile raw{};raw.id=tile->id;raw.bounds=bounds;
        for(std::size_t variant=0;variant<forest_species.size();++variant)
            for(auto tree:tile->instances[variant]) {
                if(std::any_of(local.begin(),local.end(),[&](const auto* site) {
                    return site->contains(tree.position[0],tree.position[2]);
                })) {
                    continue;
                }
                tree.land_cover &= ~(vegetation_stand_member_bit|terrain_vegetation_ready_mask_bits);
                raw.instances.push_back(tree);
            }
        candidates.push_back(std::move(raw));
    }
    const auto rebuilt=prepare_vegetation_render_scene(candidates,scene);
    auto result=std::make_shared<PreparedVegetationScene>();
    result->tiles.reserve(scene->tiles.size());
    for(const auto& tile:scene->tiles) if(!changed.contains({tile->id.x,tile->id.z})) {
        result->tiles.push_back(tile);result->instance_count+=
            tile->packed_instances.size()-tile->instances[vegetation_stand_variant].size();
    }
    for(const auto& tile:rebuilt->tiles) {
        result->tiles.push_back(tile);result->instance_count+=
            tile->packed_instances.size()-tile->instances[vegetation_stand_variant].size();
    }
    // Upload replacements for the edited site before already-resident tiles.
    std::sort(result->tiles.begin(),result->tiles.end(),[&](const auto& a,const auto& b) {
        const bool changed_a=changed.contains({a->id.x,a->id.z});
        const bool changed_b=changed.contains({b->id.x,b->id.z});
        if(changed_a!=changed_b) return changed_a>changed_b;
        return std::tuple{a->id.x,a->id.z,a->lod}<std::tuple{b->id.x,b->id.z,b->lod};
    });
    return result;
}

std::shared_ptr<const PreparedVegetationScene> prepare_terrain_vegetation_publication(
    const TerrainVegetationResult& result, std::span<const building::ParcelFootprint> footprints,
    std::span<const land_use::PlacedArea> areas) {
    if(same_footprints(result.view.excluded_footprints,footprints) &&
        same_area_boundaries(result.view.excluded_areas,areas)) return result.render_scene;
    return exclude_vegetation_footprints(result.render_scene,footprints,areas);
}

TerrainVegetationResult build_terrain_vegetation_view(TerrainVegetationCanonicalCache& cache,
    const terrain::TerrainHeightfield& terrain, const transport::RoadNetworkSource& roads,
    const TerrainVegetationView& view) {
    TerrainVegetationResult result;
    result.view = view;
    const auto generated_before = cache.generated_tiles();
    const auto append = [&](TerrainVegetationLod lod, std::size_t tiles,
        std::size_t instances, double minimum, double maximum) {
        TerrainVegetationTileRequest request;
        request.bounds = view.bounds;
        request.priority_center = view.center;
        request.has_priority_center = true;
        request.tile_size = 512.0;
        request.maximum_resident_tiles = tiles;
        request.maximum_instances = instances;
        request.base_instances_per_tile = 4096U;
        request.lod = lod;
        request.minimum_distance = minimum;
        request.maximum_distance = maximum;
        request.include_complete_tiles = true;
        TerrainVegetationMetrics metrics{};
        auto layer = cache.select_lod(terrain, roads, terrain.config().seed, request, &metrics);
        result.population.trees += metrics.trees;
        result.population.biome_rejected += metrics.biome_rejected;
        result.population.slope_rejected += metrics.slope_rejected;
        result.population.road_rejected += metrics.road_rejected;
        result.population.budget_rejected += metrics.budget_rejected;
        result.population.resident_tiles_omitted += metrics.resident_tiles_omitted;
        result.tiles.insert(result.tiles.end(), std::make_move_iterator(layer.begin()),
            std::make_move_iterator(layer.end()));
    };
    for(std::size_t lod=0U;lod<terrain_vegetation_lod_rings.size();++lod) {
        const auto& ring=terrain_vegetation_lod_rings[lod];
        append(static_cast<TerrainVegetationLod>(lod),ring.maximum_tiles,
            ring.maximum_instances,ring.resident_minimum,ring.resident_maximum);
    }
    exclude_authored_landscape(result.tiles, terrain, view);
    for (const auto& tile : result.tiles) result.instances += tile.instances.size();
    result.generated_tiles = cache.generated_tiles() - generated_before;
    return result;
}

TerrainVegetationResult build_terrain_vegetation_bootstrap(
    TerrainVegetationCanonicalCache& cache,const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,const TerrainVegetationView& view) {
    TerrainVegetationResult result;
    result.view=view;
    result.publication=TerrainVegetationResult::Publication::NearDelta;
    const auto generated_before=cache.generated_tiles();
    TerrainVegetationTileRequest request;
    request.bounds=view.bounds;request.priority_center=view.center;request.has_priority_center=true;
    request.tile_size=512.0;request.maximum_resident_tiles=9U;
    request.maximum_instances=std::numeric_limits<std::size_t>::max();
    request.base_instances_per_tile=4096U;
    request.include_complete_tiles=true;
    request.lod=TerrainVegetationLod::Near;request.minimum_distance=0.0;
    request.maximum_distance=900.0;
    result.tiles=cache.select_lod(terrain,roads,terrain.config().seed,request,&result.population);
    // Publish the first mid-distance canopy with the close trees. A new
    // world no longer waits for the full 12 km population before its visible
    // district has any foliage beyond the 900 m bootstrap ring.
    request.lod=TerrainVegetationLod::MidCluster;
    request.minimum_distance=500.0;
    request.maximum_distance=3200.0;
    request.maximum_resident_tiles=25U;
    TerrainVegetationMetrics mid_metrics{};
    auto mid=cache.select_lod(terrain,roads,terrain.config().seed,request,&mid_metrics);
    result.population.trees+=mid_metrics.trees;
    result.population.biome_rejected+=mid_metrics.biome_rejected;
    result.population.slope_rejected+=mid_metrics.slope_rejected;
    result.population.road_rejected+=mid_metrics.road_rejected;
    result.population.budget_rejected+=mid_metrics.budget_rejected;
    result.population.resident_tiles_omitted+=mid_metrics.resident_tiles_omitted;
    result.tiles.insert(result.tiles.end(),std::make_move_iterator(mid.begin()),
        std::make_move_iterator(mid.end()));
    exclude_authored_landscape(result.tiles, terrain, view);
    for(const auto& tile:result.tiles) result.instances+=tile.instances.size();
    result.generated_tiles=cache.generated_tiles()-generated_before;
    return result;
}

void apply_terrain_vegetation_publication(
    std::vector<TerrainVegetationTile>& resident,TerrainVegetationResult&& publication) {
    if(publication.publication==TerrainVegetationResult::Publication::Replace) {
        resident=std::move(publication.tiles);
        return;
    }
    const auto same_tile=[](const TerrainVegetationTile& left,
        const TerrainVegetationTile& right) {
        return left.id==right.id&&!left.instances.empty()&&!right.instances.empty()&&
            ((left.instances.front().land_cover>>8U)&3U)==
            ((right.instances.front().land_cover>>8U)&3U);
    };
    for(auto& tile:publication.tiles) {
        const auto found=std::find_if(resident.begin(),resident.end(),
            [&](const auto& current) { return same_tile(current,tile); });
        if(found==resident.end()) resident.push_back(std::move(tile));
        else *found=std::move(tile);
    }
}

void TerrainVegetationPublicationCache::clear() noexcept {
    entries_.clear();flattened_.clear();
}

void TerrainVegetationPublicationCache::apply(TerrainVegetationResult&& publication,
    bool rebuild_now) {
    const bool complete=publication.publication==TerrainVegetationResult::Publication::Replace;
    const std::array<std::int32_t,2U> region{
        static_cast<std::int32_t>(std::floor(publication.view.center.x/512.0)),
        static_cast<std::int32_t>(std::floor(publication.view.center.y/512.0))};
    auto found=std::find_if(entries_.begin(),entries_.end(),
        [&](const Entry& entry) { return entry.region==region; });
    if(found==entries_.end()) {
        // A partial moving-camera view must not evict the previous complete
        // forest. It remains a world-stable fallback until a new full view is
        // ready. Bound an unusually long uninterrupted traversal as well.
        if(entries_.size()==8U) entries_.erase(entries_.begin());
        entries_.push_back(Entry{region,{}});
        found=std::prev(entries_.end());
    } else if(std::next(found)!=entries_.end()) {
        Entry touched=std::move(*found);
        entries_.erase(found);entries_.push_back(std::move(touched));
        found=std::prev(entries_.end());
    }
    apply_terrain_vegetation_publication(found->tiles,std::move(publication));
    if(complete) while(entries_.size()>2U) entries_.erase(entries_.begin());
    if(rebuild_now) rebuild();
}

std::vector<TerrainVegetationTile> TerrainVegetationPublicationCache::tiles_for_ids(
    const std::set<std::array<std::int32_t,2U>>& ids) const {
    std::vector<TerrainVegetationTile> result;
    std::set<std::array<std::int32_t,3U>> seen;
    for(auto entry=entries_.rbegin();entry!=entries_.rend();++entry)
        for(const auto& tile:entry->tiles) {
            if(tile.instances.empty() || !ids.contains({tile.id.x,tile.id.z})) continue;
            const auto lod=(tile.instances.front().land_cover>>8U)&3U;
            if(seen.insert({tile.id.x,tile.id.z,static_cast<std::int32_t>(lod)}).second)
                result.push_back(tile);
        }
    return result;
}

std::set<std::array<std::int32_t,3U>> TerrainVegetationPublicationCache::active_keys() const {
    std::set<std::array<std::int32_t,3U>> keys;
    for(const auto& entry:entries_) for(const auto& tile:entry.tiles) {
        if(tile.instances.empty()) continue;
        const auto lod=(tile.instances.front().land_cover>>8U)&3U;
        keys.insert({tile.id.x,tile.id.z,static_cast<std::int32_t>(lod)});
    }
    return keys;
}

void TerrainVegetationPublicationCache::rebuild() {
    flattened_.clear();
    const auto lod_of=[](const TerrainVegetationTile& tile) {
        return tile.instances.empty()?3U:((tile.instances.front().land_cover>>8U)&3U);
    };
    std::set<std::array<std::int32_t,3U>> seen;
    std::size_t tile_count=0U;
    for(const auto& entry:entries_) tile_count+=entry.tiles.size();
    flattened_.reserve(tile_count);
    // Newest wins in overlap. Index tile identities instead of rescanning the
    // growing union for every Far tile (quadratic in the residency radius).
    for(auto entry=entries_.rbegin();entry!=entries_.rend();++entry)
        for(const auto& tile:entry->tiles) {
            if(tile.instances.empty()) continue;
            const auto lod=lod_of(tile);
            if(seen.insert({tile.id.x,tile.id.z,static_cast<std::int32_t>(lod)}).second)
                flattened_.push_back(tile);
        }
}

struct AsyncTerrainVegetation::State {
    struct Scene {
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::shared_ptr<const transport::RoadNetworkSource> roads;
    };
    struct Input {
        struct Session {
            std::vector<VegetationWorkTile> plan;
            std::vector<TerrainVegetationTile> accumulated;
            std::size_t next=0U;
            TerrainVegetationMetrics population{};
        };
        std::shared_ptr<const Scene> scene;
        TerrainVegetationView view;
        std::uint64_t epoch;
        std::uint64_t serial;
        std::shared_ptr<Session> session;
    };
    struct Output {
        TerrainVegetationResult result;
        std::uint64_t epoch;
        std::uint64_t serial;
        bool done;
        double worker_ms;
    };
    std::uint64_t epoch = 0, terrain_revision = 0, road_revision = 0;
    // After an edit invalidates the cumulative scene the worker restarts from nothing.
    // Its partial results would replace a full forest with a few near tiles, so the
    // renderer keeps the previous scene until the first complete publication (or a
    // timeout, so a continuously moving camera cannot freeze the forest forever).
    bool holding_previous_scene = false;
    Clock::time_point hold_started{};
    std::uint64_t residency_revision = 0;
    std::uint64_t next_serial=1U;
    std::atomic<std::uint64_t> latest_serial{0U};
    std::shared_ptr<const Scene> scene;
    std::unique_ptr<Input> queued;
    std::unique_ptr<Input> latest;
    std::future<Output> running;
    TerrainVegetationCanonicalCache cache; // only the serial worker touches it
    TerrainVegetationPublicationCache publications; // also worker-only
    std::shared_ptr<const PreparedVegetationScene> prepared_scene;
    std::uint64_t prepared_epoch=std::numeric_limits<std::uint64_t>::max();
    AsyncTerrainVegetationMetrics metrics;
    // Last member: joins before any captured state is destroyed.
    jobs::JobSystem worker{1};
};

AsyncTerrainVegetation::AsyncTerrainVegetation() : state_(std::make_unique<State>()) {}
AsyncTerrainVegetation::~AsyncTerrainVegetation() = default;
const AsyncTerrainVegetationMetrics& AsyncTerrainVegetation::metrics() const noexcept { return state_->metrics; }

bool AsyncTerrainVegetation::request(const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads, std::uint64_t road_revision, TerrainVegetationView view) {
    auto& state = *state_;
    const auto revision = terrain.render_content_hash();
    const bool changed = !state.scene || revision != state.terrain_revision || road_revision != state.road_revision ||
        (state.latest && !same_exclusion(state.latest->view, view));
    if (changed || terrain.render_revision() != state.residency_revision) {
        const auto started = Clock::now();
        auto scene = std::make_shared<State::Scene>();
        {
            core::HitchScope hitch_scope_1("vegetation-terrain-snapshot", "roads", roads.segments().size());
            scene->terrain = terrain.render_world_snapshot();
        }
        {
            core::HitchScope hitch_scope_2("vegetation-road-copy", "roads", roads.segments().size());
            scene->roads = changed ? std::make_shared<const transport::RoadNetworkSource>(roads) : state.scene->roads;
        }
        // Only an edit inside the same world keeps the old forest on screen; a different
        // seed is a new world whose first trees must appear immediately.
        const bool had_previous_scene = state.scene && state.scene->terrain &&
            state.scene->terrain->config().seed == terrain.config().seed;
        state.scene = std::move(scene);
        state.terrain_revision = revision;
        state.road_revision = road_revision;
        state.residency_revision = terrain.render_revision();
        // A streamed page refresh changes the worker's owned sample storage,
        // not the canonical world or cached tree identity.
        if (changed) {
            if (had_previous_scene) {
                state.holding_previous_scene = true;
                state.hold_started = Clock::now();
            }
            ++state.epoch;
        }
        ++state.metrics.scene_snapshots;
        const auto elapsed = milliseconds(Clock::now() - started);
        state.metrics.snapshot_ms += elapsed;
        state.metrics.maximum_snapshot_ms = std::max(state.metrics.maximum_snapshot_ms, elapsed);
    }
    const auto previous_center=state.latest?state.latest->view.center:view.center;
    auto session=std::make_shared<State::Input::Session>();
    session->plan=plan_vegetation_tiles(view,previous_center);
    auto latest=std::make_unique<State::Input>(State::Input{state.scene,std::move(view),state.epoch,
        state.next_serial++,std::move(session)});
    state.latest=std::make_unique<State::Input>(*latest);
    state.latest_serial.store(state.latest->serial,std::memory_order_release);
    if(state.queued) ++state.metrics.coalesced;
    state.queued=std::move(latest);
    state.metrics.queued=state.queued?1U:0U;
    launch();
    return changed;
}

void AsyncTerrainVegetation::launch() {
    auto& state = *state_;
    if (state.running.valid() || !state.queued) return;
    auto task = std::make_shared<std::packaged_task<State::Output()>>(
        [&state, pending_input = std::move(state.queued)]() mutable {
            // packaged_task retains its callable in the future's shared state.
            // Empty that capture before working so the last input/snapshot
            // reference is released here, not by the main thread's future.get().
            // Local destruction also precedes publication of ready/exception.
            auto input=std::move(pending_input);
            const auto started = Clock::now();
            const auto& terrain = *input->scene->terrain;
            state.cache.invalidate(terrain.config().seed, input->epoch, 0U);
            if(state.prepared_epoch!=input->epoch) {
                state.publications.clear();
                state.prepared_scene.reset();
                state.prepared_epoch=input->epoch;
            }
            auto& session=*input->session;
            TerrainVegetationResult result;
            result.view=input->view;
            const auto generated_before=state.cache.generated_tiles();
            const auto initial_lod=session.next<session.plan.size()?
                session.plan[session.next].lod:TerrainVegetationLod::Near;
            const std::size_t batch_limit=initial_lod==TerrainVegetationLod::Near?4U:
                initial_lod==TerrainVegetationLod::MidCluster?24U:48U;
            std::size_t processed=0U;
            while(session.next<session.plan.size() && processed<batch_limit &&
                session.plan[session.next].lod==initial_lod) {
                const auto work=session.plan[session.next++];
                ++processed;
                TerrainVegetationTileRequest request;
                request.tile_size=512.0;
                request.bounds={work.id.x*512.0,work.id.z*512.0,
                    (work.id.x+1.0)*512.0-1.0,(work.id.z+1.0)*512.0-1.0};
                // select_lod applies nextafter before dividing by tile size.
                // At zero that can underflow to signed zero, making a nominal
                // half-open single-tile bound include its positive neighbor.
                // The inset affects selection only; canonical generation and
                // returned instance positions still cover the complete tile.
                request.priority_center=input->view.center;
                request.has_priority_center=true;
                request.maximum_resident_tiles=1U;
                request.maximum_instances=std::numeric_limits<std::size_t>::max();
                request.base_instances_per_tile=4096U;
                request.lod=work.lod;
                const auto& ring=terrain_vegetation_lod_rings[static_cast<std::size_t>(work.lod)];
                request.minimum_distance=ring.resident_minimum;
                request.maximum_distance=ring.resident_maximum;
                request.include_complete_tiles=true;
                TerrainVegetationMetrics metrics{};
                auto tiles=state.cache.select_lod(terrain,*input->scene->roads,
                    terrain.config().seed,request,&metrics);
                session.population.trees+=metrics.trees;
                session.population.biome_rejected+=metrics.biome_rejected;
                session.population.slope_rejected+=metrics.slope_rejected;
                session.population.road_rejected+=metrics.road_rejected;
                session.population.budget_rejected+=metrics.budget_rejected;
                exclude_authored_landscape(tiles,terrain,input->view);
                for(auto& tile:tiles) {
                    session.accumulated.push_back(tile);
                    result.tiles.push_back(std::move(tile));
                }
            }
            const bool done=session.next==session.plan.size();
            result.generated_tiles=state.cache.generated_tiles()-generated_before;
            if(done) {
                const bool current_serial=input->serial==
                    state.latest_serial.load(std::memory_order_acquire);
                result.publication=current_serial?
                    TerrainVegetationResult::Publication::Replace:
                    TerrainVegetationResult::Publication::NearDelta;
                result.tiles=std::move(session.accumulated);
                result.population=session.population;
            } else result.publication=TerrainVegetationResult::Publication::NearDelta;
            // Transfer only the small scene handle through the future. Raw
            // population merging, ready-ID lookup and chunk bounds all happen
            // on this serial worker, never on the frame's publication path.
            std::set<std::array<std::int32_t,2U>> changed_ids;
            if(result.publication!=TerrainVegetationResult::Publication::Replace)
                for(const auto& tile:result.tiles)
                changed_ids.insert({tile.id.x,tile.id.z});
            TerrainVegetationResult publication;
            publication.view=result.view;publication.publication=result.publication;
            publication.tiles=std::move(result.tiles);
            const bool replace=result.publication==TerrainVegetationResult::Publication::Replace;
            state.publications.apply(std::move(publication),replace);
            state.prepared_scene=replace?
                prepare_vegetation_render_scene(state.publications.tiles(),state.prepared_scene):
                prepare_vegetation_delta(state.publications,state.prepared_scene,changed_ids);
            result.render_scene=state.prepared_scene;
            result.instances=state.prepared_scene->instance_count;
            return State::Output{std::move(result),input->epoch,input->serial,done,
                milliseconds(Clock::now()-started)};
        });
    state.running = task->get_future();
    state.worker.submit_named("terrain vegetation population", [task] { (*task)(); });
    ++state.metrics.submitted;
    state.metrics.running = 1;
    state.metrics.queued = 0;
}

std::optional<TerrainVegetationResult> AsyncTerrainVegetation::poll() {
    auto& state = *state_;
    if (!state.running.valid() || state.running.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    auto output = state.running.get(); // Ready only; surface worker failures.
    state.metrics.running = 0;
    state.metrics.worker_ms += output.worker_ms;
    state.metrics.maximum_worker_ms = std::max(state.metrics.maximum_worker_ms, output.worker_ms);
    state.metrics.generated_tiles += output.result.generated_tiles;
    const bool same_world = state.scene && output.epoch == state.epoch;
    const bool latest = same_world && state.latest && output.serial==state.latest->serial;
    if (same_world) {
        ++state.metrics.completed;
        state.metrics.last_instances = output.result.instances;
    } else ++state.metrics.discarded;
    if(latest&&!output.done&&!state.queued) {
        state.queued=std::make_unique<State::Input>(*state.latest);
        state.metrics.queued=1U;
    }
    launch();
    // Camera movement only supersedes future tile priorities. Completed
    // batches from the same world still add stable trees to the cumulative
    // scene and should reach the renderer immediately.
    if (same_world) {
        if (state.holding_previous_scene) {
            const bool complete = output.result.publication == TerrainVegetationResult::Publication::Replace;
            const bool timed_out = Clock::now() - state.hold_started > std::chrono::seconds{4};
            if (complete || timed_out) state.holding_previous_scene = false;
            else return {};
        }
        return std::move(output.result);
    }
    return {};
}

void AsyncTerrainVegetation::invalidate() {
    auto& state = *state_;
    ++state.epoch;
    state.scene.reset();
    state.holding_previous_scene = false;
    state.queued.reset();
    state.latest.reset();
    state.latest_serial.store(0U,std::memory_order_release);
    state.metrics.queued = 0;
}

} // namespace metroplex::graphics
