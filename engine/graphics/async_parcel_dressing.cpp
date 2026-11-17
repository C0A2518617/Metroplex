#include "engine/graphics/cpu_phase_timer.h"
#include "engine/graphics/geometry_checksum.h"
#include <deque>
#include "engine/graphics/townhouse_lot.h"
#include "engine/graphics/piloti_lot.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/staged_building_geometry.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/jobs/job_system.h"
#include "engine/core/log.h"
#include "engine/terrain/terrain_heightfield.h"
#include <atomic>
#include <bit>
#include <chrono>
#include <future>
#include <stdexcept>
#include <unordered_set>

namespace metroplex::graphics {
namespace {
constexpr std::uint64_t offset_basis = 1469598103934665603ULL;
std::uint64_t mix(std::uint64_t a, std::uint64_t b) { return (a ^ b) * 1099511628211ULL; }
void mix_footprint(std::uint64_t& hash, const building::ParcelFootprint& footprint) {
    for (double value : {footprint.center_x,footprint.center_z,footprint.width,footprint.depth,footprint.rotation})
        hash = mix(hash,std::bit_cast<std::uint64_t>(value));
}
void accumulate(ParcelLifeDressingMetrics& a, const ParcelLifeDressingMetrics& b) {
    a.props+=b.props;a.vertices+=b.vertices;a.indices+=b.indices;a.budget_rejected+=b.budget_rejected;
    for (std::size_t i=0;i<ParcelLifePropFamilyCount;++i) {
        a.family_counts[i]+=b.family_counts[i];
        a.family_vertices[i]+=b.family_vertices[i];
        a.family_indices[i]+=b.family_indices[i];
    }
}
struct Membership {
    std::unordered_set<building::BuildingId> authored;
    std::unordered_map<building::BuildingId,building::ParcelFootprint> fallback;
    Membership(std::span<const building::BuildingId> ids, std::span<const ParcelDressingFallback> alternatives)
        : authored(ids.begin(),ids.end()) {
        fallback.reserve(alternatives.size());
        for (const auto& item:alternatives) fallback.emplace(item.id,item.occupancy);
    }
};
// Record every terrain read performed while constructing a tile. If those
// pages are unchanged, the same control flow makes the same subsequent reads;
// this also covers sites that return early after a failed terrain check.
struct TerrainSamples {
    double min_x=std::numeric_limits<double>::infinity(),min_z=min_x;
    double max_x=-min_x,max_z=-min_x;
    bool invalid=false;
    void include(double x,double z) {
        if(!std::isfinite(x)||!std::isfinite(z)){invalid=true;return;}
        min_x=std::min(min_x,x);min_z=std::min(min_z,z);
        max_x=std::max(max_x,x);max_z=std::max(max_z,z);
    }
    void include_grounding(const building::ParcelFootprint& footprint) {
        // sample_building_grounding reads nine points in this footprint.
        for(const auto point:parcel_ground::corners(footprint))include(point[0],point[1]);
    }
    [[nodiscard]] std::uint64_t revision(const terrain::TerrainHeightfield& terrain) const {
        const double spacing=terrain.config().sample_spacing;
        if(invalid || !std::isfinite(min_x) || !std::isfinite(spacing) || spacing<=0.)
            return terrain.render_content_hash();
        // Cover the bilinear lattice on both sides of a page boundary, as in
        // footprint_render_height_dependency_hash(). Invalid bounds fall back
        // to the global hash inside render_height_region_hash().
        const double padding=2.*spacing;
        return terrain.render_height_region_hash(min_x-padding,min_z-padding,max_x+padding,max_z+padding);
    }
};
bool surface_only(const building::ParcelRecord& parcel, const ParcelDressingOptions& options) {
    return options.surface_only_far && options.focus.enabled &&
        std::hypot(parcel.footprint.center_x-options.focus.x,
            parcel.footprint.center_z-options.focus.z)>options.focus.radius;
}
ParcelLifeDressingContext context_for(const building::ParcelRecord& parcel,
    const building::BuildingEntity& building, const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const terrain::TerrainHeightfield& terrain,
    const parcel_ground::Plan& plan, const Membership& membership, const ParcelDressingOptions& options,
    float ground_y, TerrainSamples* samples) {
    ParcelLifeDressingContext context;
    context.surface_only=surface_only(parcel,options);
    context.far_coarse_ground=options.far_coarse_ground;
    context.detail_density=options.detail_density;
    context.authored_surface_override=options.authored_surface_override;
    context.landscaped_backland=terrain.config().generator_version==terrain::terrain_generator_new200k_version;
    // Keyart imports complete shared-edge properties, rather than isolated
    // building footprints. Extending these again creates diagonal mineral
    // patches across gardens, fields and the centre of a block.
    context.ground_boundary=options.authored_surface_override ? parcel_ground::corners(parcel.footprint) :
        plan.property(parcel,system.parcels(),
            parcel_ground::property_extension(building, terrain.config().generator_version));
    bool supported=context.ground_boundary.size()>=3;
    for (std::size_t i=0;i<context.ground_boundary.size()&&supported;++i) {
        const auto a=context.ground_boundary[i],b=context.ground_boundary[(i+1)%context.ground_boundary.size()];
        const auto sample_count=static_cast<unsigned>(std::ceil(std::hypot(b[0]-a[0],b[1]-a[1])/3.))+1U;
        for (unsigned step=0;step<=sample_count;++step) {
            const double t=static_cast<double>(step)/sample_count;
            const double x=a[0]+(b[0]-a[0])*t,z=a[1]+(b[1]-a[1])*t;
            if(samples)samples->include(x,z);
            const double y=terrain.sample_render_height(x,z);
            if (y<=terrain.config().water_level+.08 || std::abs(y-ground_y)>1.25) {supported=false;break;}
        }
    }
    if (!supported) context.ground_boundary=parcel_ground::corners(parcel.footprint);
    context.sample_ground_height=[&terrain,samples](double x,double z) {
        if(samples)samples->include(x,z);
        return static_cast<float>(terrain.sample_render_height(x,z));
    };
    const auto* binding=system.asset_binding(building.id);
    const auto presentation=resolve_presentation_binding(catalog,building,parcel,binding,generated_buildings_only());
    binding=presentation ? &*presentation : nullptr;
    const auto* document=binding && membership.authored.contains(building.id) ? catalog.resolve(binding->revision) : nullptr;
    if (binding)context.surface_override=binding->surface_override;
    if (document) {
        context.authored_complete_site=is_procedural_building(*document);
        context.townhouse_frontage=owns_townhouse_lot(*document);
        context.piloti_frontage=assets::piloti_house::owns_lot(*document);
        context.photo_detached_index=binding->revision.revision>=1 ?
            assets::photo_building_sites::index(*document) : -1;
        context.building_mesh_present=membership.authored.contains(building.id);
        const auto fit_scale=std::max(0.05F,std::min(binding->scale, std::min(
            static_cast<float>(parcel.footprint.width)/std::max(0.01F,document->growable.footprint_width),
            static_cast<float>(parcel.footprint.depth)/std::max(0.01F,document->growable.footprint_depth))));
        context.building_occupancy=building::fitted_building_occupancy_footprint(parcel.footprint,
            document->growable.footprint_width,document->growable.footprint_depth,fit_scale,
            binding->offset_x,binding->offset_z);
        if (context.townhouse_frontage || context.piloti_frontage || context.photo_detached_index>=0) {
            const auto& f=*context.building_occupancy;
            if(samples)samples->include_grounding(f);
            const auto grounding=sample_building_grounding(&terrain,
                f.center_x,f.center_z,f.rotation,f.width,f.depth);
            if (grounding.valid) {
                if(context.townhouse_frontage)context.townhouse_house_height=grounding.placement_height;
                if(context.piloti_frontage)context.piloti_house_height=grounding.placement_height;
                if(context.photo_detached_index>=0)context.photo_detached_house_height=grounding.placement_height;
                context.yard_base_height=grounding.placement_height;
            }
        }
        collect_yard_plants(context,*document,binding->scale,binding->offset_x,binding->offset_z);
        for (const auto& object:document->objects) {
            if (object.name!="Street entrance threshold" && object.name!="Entrance step" &&
                object.name!="Reference lobby landing" &&
                object.name!="Reference shopfront floor") continue;
            const float outer_z=object.position[2]+object.dimensions[2]*.5F;
            if (outer_z<document->growable.footprint_depth*.25F) continue;
            context.entrance_local=std::array<float,2>{object.position[0]*binding->scale+binding->offset_x,outer_z*binding->scale+binding->offset_z};
            break;
        }
    } else {
        const auto found=membership.fallback.find(building.id);
        context.building_mesh_present=found!=membership.fallback.end();
        if (context.building_mesh_present) context.building_occupancy=found->second;
    }
    return context;
}
ParcelDressingTileResult build_tile(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const terrain::TerrainHeightfield& terrain,
    const parcel_ground::Plan& plan, const Membership& membership,
    ParcelDressingOptions options, BuildingDetailTile tile,
    std::span<const building::BuildingEntity* const> candidates={}, TerrainSamples* samples=nullptr) {
    ParcelDressingTileResult result;
    const auto bounds=tile.bounds();
    constexpr auto maximum=std::numeric_limits<std::uint32_t>::max();
    const auto count=candidates.empty()?system.buildings().size():candidates.size();
    std::size_t far_lots=0U;
    bool far_lot_sampled=false;
    for(std::size_t i=0;i<count;++i) {
        const auto& building=candidates.empty()?system.buildings()[i]:*candidates[i];
        const auto* parcel=system.find(building.parcel);
        if (!parcel || parcel->footprint.center_x<bounds.minimum_x || parcel->footprint.center_x>=bounds.maximum_x ||
            parcel->footprint.center_z<bounds.minimum_y || parcel->footprint.center_z>=bounds.maximum_y) continue;
        if(samples)samples->include(parcel->footprint.center_x,parcel->footprint.center_z);
        const auto ground_y=static_cast<float>(terrain.sample_render_height(parcel->footprint.center_x,parcel->footprint.center_z));
        const auto context=context_for(*parcel,building,system,catalog,terrain,plan,membership,options,ground_y,samples);
        const ParcelLifeDressingBudget budget{maximum-result.mesh.vertices.size(),
            maximum-result.mesh.indices.size(),std::numeric_limits<std::size_t>::max()};
        const auto added=append_parcel_life_dressing(result.mesh,*parcel,building,
            building.variation_seed,budget,ground_y,context,&result.individuals);
        accumulate(result.metrics,added);
        if(!options.far_coarse_ground) continue;
        if(added.vertices>0U) ++far_lots;
        if(far_lot_sampled || added.vertices==0U) continue;
        far_lot_sampled=true;
        // Temporary measurement while the far prototype owns this tile: the
        // legacy lot composition of one parcel, split by dominant owner.
        auto near_options=options;
        near_options.far_coarse_ground=false;
        const auto near_context=context_for(*parcel,building,system,catalog,terrain,plan,
            membership,near_options,ground_y,samples);
        RoadRenderMesh near_mesh;
        const ParcelLifeDressingBudget near_budget{maximum,maximum,
            std::numeric_limits<std::size_t>::max()};
        const auto near_metrics=append_parcel_life_dressing(near_mesh,*parcel,building,
            building.variation_seed,near_budget,ground_y,near_context,nullptr);
        const std::size_t ground=near_metrics.family_indices[
            static_cast<std::size_t>(ParcelLifePropFamily::ResidentialGravel)]+
            near_metrics.family_indices[static_cast<std::size_t>(ParcelLifePropFamily::ResidentialDriveway)]+
            near_metrics.family_indices[static_cast<std::size_t>(ParcelLifePropFamily::PavedForecourt)]+
            near_metrics.family_indices[static_cast<std::size_t>(ParcelLifePropFamily::IndustrialYard)];
        const std::size_t plants=near_metrics.family_indices[
            static_cast<std::size_t>(ParcelLifePropFamily::Tree)]+
            near_metrics.family_indices[static_cast<std::size_t>(ParcelLifePropFamily::Shrub)];
        core::log_format(core::LogLevel::Info,
            "Far lot sample: parcel {} triangles {} ground {} plants {} props {}",
            parcel->id,near_metrics.indices/3U,ground/3U,plants/3U,
            (near_metrics.indices-ground-plants)/3U);
    }
    if(options.far_coarse_ground)
        core::log_format(core::LogLevel::Info,"Far lot: lots {} triangles {}",
            far_lots,result.mesh.indices.size()/3U);
    if(options.mid_cards) {
        flatten_optional_props(result.mesh);
        result.metrics.vertices=result.mesh.vertices.size();
        result.metrics.indices=result.mesh.indices.size();
    }
    return result;
}
std::uint64_t support_revision(const ParcelDressingGroundSupport& support) {
    // The owner revision is an invalidation hint, not geometry. The complete
    // immutable corridors and reserved polygons below define the dependency.
    auto hash=offset_basis;
    for (const auto& corridor:support.corridors)
        for (double value:{corridor.from[0],corridor.from[1],corridor.to[0],corridor.to[1],corridor.half_width})
            hash=mix(hash,std::bit_cast<std::uint64_t>(value));
    for (const auto& polygon:support.reserved_surfaces) {
        hash=mix(hash,polygon.size());
        for (const auto point:polygon) for (double value:point) hash=mix(hash,std::bit_cast<std::uint64_t>(value));
    }
    return hash;
}
void mix_local_support(std::uint64_t& hash,const building::ParcelRecord& parcel,
    const parcel_ground::Plan& plan) {
    const auto roads=plan.nearby_roads(parcel);
    hash=mix(hash,roads.size());
    for(const auto index:roads) {
        const auto& corridor=plan.corridors[index];
        for(const double value:{corridor.from[0],corridor.from[1],corridor.to[0],corridor.to[1],corridor.half_width})
            hash=mix(hash,std::bit_cast<std::uint64_t>(value));
    }
    const auto surfaces=plan.nearby_public_surfaces(parcel);
    hash=mix(hash,surfaces.size());
    for(const auto index:surfaces) {
        const auto& polygon=plan.public_surfaces[index].polygon;
        hash=mix(hash,polygon.size());
        for(const auto point:polygon)for(const double value:point)hash=mix(hash,std::bit_cast<std::uint64_t>(value));
    }
}
}
ParcelDressingTileResult build_parcel_dressing_tile(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const terrain::TerrainHeightfield& terrain,
    const parcel_ground::Plan& plan, std::span<const building::BuildingId> ids,
    std::span<const ParcelDressingFallback> fallbacks, ParcelDressingOptions options, BuildingDetailTile tile) {
    return build_tile(system,catalog,terrain,plan,Membership(ids,fallbacks),options,tile);
}

struct AsyncParcelDressing::State {
    struct Snapshot {
        std::shared_ptr<const building::ParcelBuildingSystem> buildings;
        assets::GrowableBuildingCatalog catalog;
        std::shared_ptr<const terrain::TerrainHeightfield> terrain;
        std::vector<building::BuildingId> authored;
        std::vector<ParcelDressingFallback> fallback;
        std::shared_ptr<const ParcelDressingGroundSupport> support;
        ParcelDressingOptions options;
        std::uint64_t epoch=0,sequence=0,reset=0;
    };
    struct Output {ParcelDressingResult result;std::uint64_t sequence=0;};
    struct CachedTile {std::shared_ptr<const BuildingBaseTile> tile;ParcelLifeDressingMetrics metrics;
        std::shared_ptr<const IndividualVisualBatch> individuals;
        std::uint64_t base_revision=0,terrain_revision=0;TerrainSamples terrain_samples;};
    std::atomic<std::uint64_t> sequence{0};
    std::uint64_t reset=0;
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot;
    std::shared_ptr<const Snapshot> pending;
    // Retain only deletion metadata. Worker cache and actual scene consumers
    // own geometry; poll must not release a redundant city-sized snapshot.
    std::vector<BuildingDetailTile> published_tiles;
    std::future<Output> running;
    // Worker-only state, bounded by the latest requested city's tile set.
    std::unordered_map<std::uint64_t,CachedTile> cache;
    parcel_ground::Plan plan;
    std::uint64_t plan_revision=0;
    bool plan_valid=false;
    unsigned tile_workers=2;
    jobs::JobSystem tile_pool{2};
    jobs::JobSystem worker{1};
    explicit State(unsigned count):tile_workers(std::clamp(count,1U,2U)) {}

    void start() {
        if (running.valid()||!pending) return;
        auto input=std::move(pending);
        auto task=std::make_shared<std::packaged_task<Output()>>([this,queued=std::move(input)]() mutable {
            auto input=std::move(queued); // heavy model destruction stays off the owner thread
            Output output;output.sequence=input->sequence;
            const auto started=std::chrono::steady_clock::now();
            const auto coordinator_cpu=current_thread_cpu_ms();
            try {
                const auto support_hash=support_revision(*input->support);
                auto layout_hash=support_hash;
                for (const auto& parcel:input->buildings->parcels()) {
                    layout_hash=mix(layout_hash,parcel.id);mix_footprint(layout_hash,parcel.footprint);
                }
                if (!plan_valid||plan_revision!=layout_hash) {
                    plan={};plan.corridors=input->support->corridors;
                    for (const auto& polygon:input->support->reserved_surfaces) plan.reserve(polygon);
                    plan.prepare(input->buildings->parcels());
                    plan_revision=layout_hash;plan_valid=true;
                }
                const Membership membership(input->authored,input->fallback);
                // Stable source order and the same half-open 128m ownership.
                // Include every lifecycle here; build_tile retains the exact
                // production filtering used by its full-scan reference path.
                std::unordered_map<std::uint64_t,std::vector<const building::BuildingEntity*>> members;
                for(const auto& entity:input->buildings->buildings()) {
                    const auto* parcel=input->buildings->find(entity.parcel);
                    if(!parcel)continue;
                    const BuildingDetailTile tile{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.)),
                        static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.))};
                    members[tile.key()].push_back(&entity);
                }
                // The global identity is retained for scene publication; only
                // local dependencies belong in each reusable tile revision.
                auto identity=mix(mix(support_hash,input->terrain->render_content_hash()),mix(input->epoch,input->reset));
                // The far coarse-ground prototype republishes the lot scene;
                // it must never alias the resident near-view revision.
                identity=mix(identity,input->options.far_coarse_ground);
                const auto tile_identity=mix(offset_basis,mix(input->epoch,input->reset));
                std::map<std::uint64_t,std::pair<BuildingDetailTile,std::uint64_t>> revisions;
                for (const auto& building:input->buildings->buildings()) {
                    if (sequence.load()!=input->sequence) return output;
                    const auto* parcel=input->buildings->find(building.parcel);
                    if (!parcel || building.lifecycle==building::BuildingLifecycleState::Demolished) continue;
                    const BuildingDetailTile coordinate{
                        static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.0)),
                        static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.0))};
                    auto& hash=revisions.try_emplace(coordinate.key(),coordinate,tile_identity).first->second.second;
                    hash=mix(hash,parcel_life_dressing_revision(*parcel,building));
                    hash=mix(hash,membership.authored.contains(building.id));
                    const bool only_surfaces=surface_only(*parcel,input->options);
                    hash=mix(hash,only_surfaces);
                    // Far coarse lots change both the ground and the omitted
                    // detail; near and far tiles must never share a revision.
                    hash=mix(hash,input->options.far_coarse_ground);
                    // Density and cards affect optional props only; distant
                    // durable ground contains no optional vertices to flatten.
                    hash=mix(hash,input->options.authored_surface_override?1U:0U);
                    if(!only_surfaces) {
                        hash=mix(hash,std::bit_cast<std::uint32_t>(input->options.detail_density));
                        hash=mix(hash,input->options.mid_cards?1U:0U);
                    }
                    if (const auto presentation=resolve_presentation_binding(input->catalog,building,*parcel,input->buildings->asset_binding(building.id),generated_buildings_only())) {
                        const auto* binding=&*presentation;
                        for (auto word:binding->revision.id.words) hash=mix(hash,word);
                        hash=mix(hash,binding->revision.revision);hash=mix(hash,std::bit_cast<std::uint32_t>(binding->scale));
                        hash=mix(hash,std::bit_cast<std::uint32_t>(binding->offset_x));
                        hash=mix(hash,std::bit_cast<std::uint32_t>(binding->offset_z));
                        hash=mix(hash,static_cast<std::uint8_t>(binding->surface_override));
                    }
                    const auto fallback=membership.fallback.find(building.id);
                    hash=mix(hash,fallback!=membership.fallback.end());
                    if (fallback!=membership.fallback.end()) mix_footprint(hash,fallback->second);
                    // Match Plan::property's maximum neighbour query exactly.
                    // A new/moved/deleted neighbouring parcel must invalidate
                    // this property even if its own simulation record is stable.
                    for (auto index:plan.nearby_parcels(*parcel)) {
                        const auto& neighbor=input->buildings->parcels()[index];
                        // property() ignores the owner and reads only the
                        // footprint of every other candidate. Road refreshes
                        // can recreate vacant parcels with new IDs while
                        // leaving their geometry and order unchanged.
                        if(neighbor.id!=parcel->id)mix_footprint(hash,neighbor.footprint);
                    }
                    // Use exactly the candidates property() visits, in source
                    // order, so additions, removals and undo all invalidate
                    // neighbouring lots without touching distant pages.
                    mix_local_support(hash,*parcel,plan);
                }
                std::erase_if(cache,[&](const auto& item){return !revisions.contains(item.first);});
                auto scene=std::make_shared<ParcelDressingScene>();scene->epoch=input->epoch;scene->revision=identity;
                scene->tiles.resize(revisions.size());
                scene->individuals.resize(revisions.size());
                struct BuiltTile {
                    CachedTile value;
                    double geometry_ms=0,tags_ms=0,geometry_cpu_ms=0,job_cpu_ms=0;
                };
                struct Pending {std::uint64_t key;std::size_t slot;std::future<BuiltTile> work;};
                struct Drain {
                    std::deque<Pending> jobs;
                    ~Drain(){for(auto& job:jobs)if(job.work.valid())job.work.wait();}
                } pending_tiles;
                const auto collect=[&] {
                    auto pending=std::move(pending_tiles.jobs.front());pending_tiles.jobs.pop_front();
                    auto result=pending.work.get();const auto tile=result.value.tile;
                    scene->geometry_ms+=result.geometry_ms;scene->geometry_cpu_ms+=result.geometry_cpu_ms;
                    scene->tags_ms+=result.tags_ms;scene->worker_cpu_ms+=result.job_cpu_ms;
                    scene->compression_ms+=tile->compression_total_ms;scene->compression_cpu_ms+=tile->compression_cpu_ms;
                    scene->compression_probe_ms+=tile->compression_probe_ms;scene->compression_encode_ms+=tile->compression_encode_ms;
                    scene->compression_hash_ms+=tile->compression_hash_ms;
                    scene->individuals[pending.slot]=result.value.individuals;
                    cache[pending.key]=std::move(result.value);scene->tiles[pending.slot]=tile;
                };
                std::size_t slot=0;
                for(const auto& [key,item]:revisions) {
                    if(sequence.load()!=input->sequence)return output;
                    const auto found=cache.find(key);
                    if(found==cache.end() || found->second.base_revision!=item.second ||
                        found->second.terrain_revision!=found->second.terrain_samples.revision(*input->terrain)) {
                        auto task=std::make_shared<std::packaged_task<BuiltTile()>>([&,key,coordinate=item.first,revision=item.second] {
                            BuiltTile built;const auto cpu=current_thread_cpu_ms();
                            const auto geometry_started=std::chrono::steady_clock::now();
                            TerrainSamples samples;
                            auto result=build_tile(*input->buildings,input->catalog,*input->terrain,plan,
                                membership,input->options,coordinate,members.at(key),&samples);
                            built.geometry_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-geometry_started).count();
                            built.geometry_cpu_ms=current_thread_cpu_ms()-cpu;
                            const auto tags_started=std::chrono::steady_clock::now();
                            const auto terrain_revision=samples.revision(*input->terrain);
                            auto tile=std::make_shared<BuildingBaseTile>();tile->tile=coordinate;tile->revision=mix(revision,terrain_revision);
                            tile->mesh=std::move(result.mesh);tile->bounds=mesh_vertex_bounds(tile->mesh.vertices);
                            tile->bounds.count=static_cast<std::uint32_t>(tile->mesh.indices.size());
                            bool smoke=false;tile->surface_tags=authored_surface_tags(tile->mesh,industrial_smoke_marker,&smoke);
                            if(smoke)tile->smoke_ranges=industrial_smoke_ranges(tile->mesh.vertices,tile->mesh.indices);
                            built.tags_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-tags_started).count();
                            (void)tile->compress_geometry();
                            built.value={std::move(tile),result.metrics,
                                std::make_shared<IndividualVisualBatch>(std::move(result.individuals)),
                                revision,terrain_revision,samples};
                            built.job_cpu_ms=current_thread_cpu_ms()-cpu;
                            return built;
                        });
                        auto future=task->get_future();tile_pool.submit_named("bounded parcel tile",[task]{(*task)();});
                        pending_tiles.jobs.push_back({key,slot,std::move(future)});++scene->rebuilt_tiles;
                        if(pending_tiles.jobs.size()>=tile_workers)collect();
                    } else {scene->tiles[slot]=found->second.tile;
                        scene->individuals[slot]=found->second.individuals;++scene->reused_tiles;}
                    ++slot;
                }
                while(!pending_tiles.jobs.empty())collect();
                scene->content_hash=offset_basis;
                for(const auto& tile:scene->tiles) {
                    scene->revision=mix(mix(scene->revision,tile->tile.key()),tile->revision);
                    accumulate(scene->metrics,cache.at(tile->tile.key()).metrics);
                    const auto checksum=tile->compressed_geometry.empty() ?
                        mix(graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.vertices))),
                            graphics::geometry_checksum(std::as_bytes(std::span(tile->mesh.indices)))) : tile->geometry_checksum;
                    scene->content_hash=mix(mix(scene->content_hash,tile->tile.key()),checksum);
                }
                scene->worker_cpu_ms+=current_thread_cpu_ms()-coordinator_cpu;
                scene->build_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
                output.result.scene=std::move(scene);
            } catch(const std::exception& exception) {cache.clear();output.result.error=exception.what();}
            return output;
        });
        running=task->get_future();worker.submit_named("parcel dressing tiles",[task]{(*task)();});
    }
};
AsyncParcelDressing::AsyncParcelDressing(unsigned count):state_(std::make_unique<State>(count)){}
AsyncParcelDressing::~AsyncParcelDressing(){++state_->sequence;}
bool AsyncParcelDressing::busy() const noexcept{return state_->running.valid()||bool(state_->pending);}
void AsyncParcelDressing::invalidate(){
    ++state_->sequence;++state_->reset;
    state_->pending.reset();state_->published_tiles.clear();state_->terrain_snapshot.reset();
    if (!state_->running.valid()){state_->cache.clear();state_->plan={};state_->plan_valid=false;}
}
void AsyncParcelDressing::request(const building::ParcelBuildingSystem& buildings,
    const assets::GrowableBuildingCatalog& catalog,const terrain::TerrainHeightfield& terrain,
    std::span<const building::BuildingId> ids,std::span<const ParcelDressingFallback> fallbacks,
    std::shared_ptr<const ParcelDressingGroundSupport> support,ParcelDressingOptions options,std::uint64_t epoch){
    request_shared(buildings.shared_snapshot(),
        catalog,terrain,ids,fallbacks,std::move(support),options,epoch);
}
void AsyncParcelDressing::request_shared(std::shared_ptr<const building::ParcelBuildingSystem> buildings,
    const assets::GrowableBuildingCatalog& catalog,const terrain::TerrainHeightfield& terrain,
    std::span<const building::BuildingId> ids,std::span<const ParcelDressingFallback> fallbacks,
    std::shared_ptr<const ParcelDressingGroundSupport> support,ParcelDressingOptions options,std::uint64_t epoch,
    std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot){
    if (!buildings) throw std::invalid_argument("parcel snapshot is null");
    auto& state=*state_;
    if (terrain_snapshot) state.terrain_snapshot=std::move(terrain_snapshot);
    if (!state.terrain_snapshot||state.terrain_snapshot->render_content_hash()!=terrain.render_content_hash())
        state.terrain_snapshot=terrain.render_world_snapshot();
    auto input=std::make_shared<State::Snapshot>();input->buildings=std::move(buildings);input->catalog=catalog;
    input->terrain=state.terrain_snapshot;input->authored.assign(ids.begin(),ids.end());
    input->fallback.assign(fallbacks.begin(),fallbacks.end());
    input->support=support?std::move(support):std::make_shared<ParcelDressingGroundSupport>();
    input->options=options;input->epoch=epoch;input->reset=state.reset;input->sequence=++state.sequence;
    state.pending=std::move(input);state.start();
}
std::optional<ParcelDressingResult> AsyncParcelDressing::poll(){
    auto& state=*state_;
    if (!state.running.valid()||state.running.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
    auto output=state.running.get();const bool current=output.sequence==state.sequence.load();
    if (!current&&!state.pending){state.cache.clear();state.plan={};state.plan_valid=false;}
    if (current&&output.result.scene){
        auto scene=std::const_pointer_cast<ParcelDressingScene>(output.result.scene);
        std::unordered_set<std::uint64_t> active;
        for(const auto& tile:scene->tiles)active.insert(tile->tile.key());
        for(const auto& tile:state.published_tiles)
            if(!active.contains(tile.key()))scene->removed_tiles.push_back(tile);
        state.published_tiles.clear();state.published_tiles.reserve(scene->tiles.size());
        for(const auto& tile:scene->tiles)state.published_tiles.push_back(tile->tile);
    }
    state.start();if(!current)return {};return std::move(output.result);
}
}
