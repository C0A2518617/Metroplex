#include "engine/graphics/async_building_details.h"
#include "engine/graphics/building_detail_publication.h"
#include "engine/graphics/overlay_pass_ranges.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include "builtin_catalog_fixture.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/building_material_palette.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/terrain/terrain_heightfield.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
using namespace metroplex;
namespace {
void require(bool ok, const std::string& reason) { if (!ok) throw std::runtime_error(reason); }
void check_compacted_detail(const char* label,const graphics::RoadRenderMesh& source,
    const graphics::BuildingDetailRenderData& data) {
    const auto indices=data.overlay_bins.upload_indices.empty() ?
        std::span<const std::uint32_t>(source.indices) : std::span<const std::uint32_t>(data.overlay_bins.upload_indices);
    const auto tags=graphics::authored_surface_tags(source);
    const auto ordinary_bytes=source.vertices.size()*53U+indices.size()*4U;
    if(!data.dictionary) {
        require(data.compact.dictionary.vertices.empty(),"ordinary detail kept redundant compact data");
        std::cout<<"detail compact "<<label<<" source_bytes="<<ordinary_bytes<<" ordinary fallback\n";
        return;
    }
    const auto& compact=data.compact;
    require(compact.dictionary.surface_tags_packed && !compact.shared_shape_mode(),"detail dictionary encoding mismatch");
    const auto compact_count=compact.narrow_indices ? compact.indices16.size() : compact.indices32.size();
    require(compact_count==indices.size(),"detail dictionary lost overlay/shadow index stream");
    for(std::size_t i=0;i<indices.size();++i) {
        const auto index=compact.narrow_indices ? static_cast<std::uint32_t>(compact.indices16[i]) : compact.indices32[i];
        const auto& vertex=compact.dictionary.vertices.at(index);
        const auto attributes=graphics::decode_packed_tile_attribute(compact.attribute_words,vertex.attribute&0x00ffffffU);
        graphics::RoadRenderVertex decoded{};
        std::memcpy(decoded.position,vertex.position,sizeof(decoded.position));
        std::memcpy(reinterpret_cast<std::byte*>(&decoded)+offsetof(graphics::RoadRenderVertex,color),
            attributes.words.data(),sizeof(attributes));
        require(std::memcmp(&source.vertices.at(indices[i]),&decoded,sizeof(decoded))==0 &&
            (vertex.attribute>>24U)==tags.at(indices[i]),
            "GPU detail dictionary changed vertex bits, structural semantics or overlay index order");
    }
    const auto smoke=graphics::industrial_smoke_ranges(source.vertices,source.indices);
    require(smoke.size()==data.smoke_ranges.size(),"detail dictionary lost smoke index ranges");
    for(std::size_t i=0;i<smoke.size();++i) {
        const auto& a=smoke[i];const auto& b=data.smoke_ranges[i];
        require(a.first==b.first && a.count==b.count && a.minimum==b.minimum && a.maximum==b.maximum,
            "detail dictionary changed smoke range bounds/order");
    }
    const auto stored_bytes=compact.dictionary.vertices.size()*sizeof(graphics::TileDictionaryVertex)+
        compact.attribute_words.size()*4U+compact.index_bytes().size();
    std::cout<<"detail compact "<<label<<" source_vertices="<<source.vertices.size()
        <<" stored_vertices="<<compact.dictionary.vertices.size()<<" source_bytes="<<ordinary_bytes
        <<" stored_bytes="<<stored_bytes<<" saved_percent="
        <<(ordinary_bytes?100.0*(1.0-double(stored_bytes)/double(ordinary_bytes)):0.0)<<'\n';
}
void check_detail_dictionary() {
    graphics::RoadRenderMesh mesh;
    for(std::uint32_t i=0;i<12;++i) {
        graphics::RoadRenderVertex vertex{};
        vertex.position[0]=float(i%3);vertex.position[1]=float(i%2);
        vertex.color[0]=.5F;vertex.color[3]=i<3?.4F:1.F;
        if(i==3)vertex.road_coordinates[0]=std::bit_cast<float>(0x80000000U);
        if(i==4)vertex.road_coordinates[1]=std::bit_cast<float>(0x7fc00042U);
        if(i==5)vertex.color[0]=.7F;
        if(i==6)vertex.asset_material=17U;
        if(i==7)vertex.authored_texture_id=18U;
        if(i==8)vertex.road_profile=19U;
        if(i==9)vertex.road_flags=20U;
        mesh.vertices.push_back(vertex);mesh.indices.push_back(i);
    }
    graphics::append_industrial_smoke(mesh,3.F,4.F,5.F,7U,1U);
    mesh.structural_values.resize(mesh.vertices.size(),254U);
    mesh.structural_values[10]=30U;
    const auto vertex_count=static_cast<std::uint32_t>(mesh.vertices.size());
    const auto original_vertices=mesh.vertices;
    const auto original_indices=mesh.indices;
    const auto original_tags=mesh.structural_values;
    mesh.vertices.insert(mesh.vertices.end(),original_vertices.begin(),original_vertices.end());
    mesh.structural_values.insert(mesh.structural_values.end(),original_tags.begin(),original_tags.end());
    mesh.structural_values[vertex_count+10]=31U;
    for(auto index:original_indices)mesh.indices.push_back(index+vertex_count);
    auto data=graphics::prepare_building_detail_render_data(mesh);
    require(data.dictionary && !data.overlay_bins.upload_indices.empty(),"fixture lacks compact overlay suffix");
    check_compacted_detail("synthetic-full-tags",mesh,data);
    mesh.structural_values.clear();
    data=graphics::prepare_building_detail_render_data(mesh);
    require(data.dictionary,"empty structural stream disabled lossless detail compaction");
    check_compacted_detail("synthetic-empty-tags",mesh,data);
    graphics::RoadRenderMesh wide;
    wide.vertices.resize(65538U);
    for(std::uint32_t i=0;i<wide.vertices.size();++i) {
        wide.vertices[i].position[0]=static_cast<float>(i);
        wide.vertices[i].color[3]=1.F;
        wide.indices.push_back(i);
    }
    const auto wide_data=graphics::prepare_building_detail_render_data(wide);
    require(wide_data.dictionary && !wide_data.compact.narrow_indices,"large detail truncated its vertex indices");
    check_compacted_detail("synthetic-wide-indices",wide,wide_data);
}
// Compare oriented triangles INCLUDING material, UV, tint and lighting bits;
// multiplicity catches duplicated outward panels / z-fighting as well as holes.
using Triangle = std::array<std::uint32_t,36>;
std::map<Triangle,int> triangles(const graphics::RoadRenderMesh& mesh) {
    std::map<Triangle,int> result;
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        Triangle key{};
        for (std::size_t c=0;c<3;++c) {
            const auto& v=mesh.vertices.at(mesh.indices.at(i+c));
            std::size_t p=c*12;
            for (float x:v.position) key[p++]=std::bit_cast<std::uint32_t>(x);
            for (float x:v.color) key[p++]=std::bit_cast<std::uint32_t>(x);
            for (float x:v.road_coordinates) key[p++]=std::bit_cast<std::uint32_t>(x);
            key[p++]=v.road_profile; key[p++]=v.road_flags; key[p++]=v.asset_material;
        }
        ++result[key];
    }
    return result;
}
void combined_equal(const graphics::RoadRenderMesh& full, const graphics::RoadRenderMesh& base,
    const graphics::RoadRenderMesh& details) {
    auto sum=triangles(base);
    for (const auto& [t,n]:triangles(details)) sum[t]+=n;
    require(sum==triangles(full),"base + details differs from original geometry/materials");
}
struct OverlayAuditCounters {
    std::size_t triangles = 0, submitted = 0, fallback_meshes = 0;
};
void check_compact_overlay_bins() {
    graphics::RoadRenderMesh mesh;
    // Interleave opaque, transparent, and ambiguous triangles across two
    // culling blocks; the latter must appear once in each colour stream.
    mesh.vertices.resize(15);
    for (std::uint32_t i = 0; i < 15; ++i) {
        mesh.indices.push_back(i);
        mesh.vertices[i].color[3] = i < 3 || (i >= 9 && i < 12) ? 1.F :
            i < 6 || i >= 12 ? .4F : .999F;
    }
    const std::vector<std::uint8_t> tags(mesh.vertices.size(),254U);
    const std::vector<graphics::MeshVisibilityRange> ranges{{0U,6U},{6U,9U}};
    const auto bins = graphics::build_overlay_pass_bins(mesh,tags,ranges);
    require(bins.usable && !bins.upload_indices.empty(),"mixed overlay bins were not built");
    require(std::equal(mesh.indices.begin(),mesh.indices.end(),bins.upload_indices.begin()),
        "compact overlay bins changed the original shadow index prefix");
    for (unsigned pass = 0; pass < 2U; ++pass) {
        for (unsigned excluded = 0; excluded < 3U; ++excluded) {
            std::vector<std::uint32_t> expected, actual;
            for (std::size_t r = 0; r < ranges.size(); ++r) {
                if (r == excluded) continue;
                for (std::size_t first = ranges[r].first; first < ranges[r].first+ranges[r].count; first += 3U) {
                    const auto membership = graphics::overlay_pass_detail::classify(mesh,tags,first);
                    if ((pass == 0U && membership == graphics::overlay_pass_detail::Membership::transparent) ||
                        (pass == 1U && membership == graphics::overlay_pass_detail::Membership::opaque)) continue;
                    expected.insert(expected.end(),mesh.indices.begin()+first,mesh.indices.begin()+first+3U);
                }
            }
            graphics::draw_overlay_pass_bins(bins,ranges,pass == 0U ? graphics::OverlayPass::opaque :
                graphics::OverlayPass::transparent,[&](const auto& range) {
                    return excluded >= ranges.size() || range.first != ranges[excluded].first;
                },[&](std::uint32_t first,std::uint32_t count) {
                    require(first <= bins.upload_indices.size() && count <= bins.upload_indices.size()-first,
                        "overlay bin escaped the uploaded index buffer");
                    actual.insert(actual.end(),bins.upload_indices.begin()+first,bins.upload_indices.begin()+first+count);
                });
            require(actual == expected,"compact overlay bins lost or reordered a colour-pass triangle");
        }
    }
    auto bad_ranges = ranges;
    bad_ranges[1].first += 3U;
    require(!graphics::build_overlay_pass_bins(mesh,tags,bad_ranges).usable,
        "noncontiguous overlay ranges must fall back to the original submission");
}
void check_overlay_partition(const graphics::RoadRenderMesh& mesh, OverlayAuditCounters& totals) {
    const auto tags = graphics::authored_surface_tags(mesh);
    const auto ranges = graphics::build_overlay_pass_ranges(mesh, tags);
    std::vector<unsigned char> membership(mesh.indices.size()/3U, 0U);
    std::size_t submitted = 0;
    for (unsigned pass = 0; pass < 2U; ++pass) {
        std::uint32_t last_end = 0;
        // Exercise the same 64-triangle boundaries used by detail culling.
        for (std::size_t first = 0; first < mesh.indices.size(); first += 192U) {
            const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(192U,mesh.indices.size()-first));
            graphics::for_each_overlay_pass_range(ranges, pass == 0U ?
                graphics::OverlayPass::opaque : graphics::OverlayPass::transparent,
                static_cast<std::uint32_t>(first), count,
                [&](std::uint32_t start, std::uint32_t size) {
                    require(start >= last_end && size > 0U && start%3U == 0U && size%3U == 0U &&
                        start >= first && start+size <= first+count,
                        "detail pass reordered or escaped the original index range");
                    for (std::size_t i = start/3U; i < (start+size)/3U; ++i) {
                        const auto bit = static_cast<unsigned char>(1U << pass);
                        require((membership.at(i)&bit) == 0U,"detail triangle duplicated inside a pass");
                        membership[i] |= bit;
                    }
                    last_end = start+size;
                    submitted += size/3U;
                });
        }
    }
    require(std::all_of(membership.begin(),membership.end(),[](auto value) { return value != 0U; }),
        "detail pass classification lost an original triangle");
    if (ranges.usable) {
        require(submitted == ranges.opaque_only_triangles + ranges.transparent_only_triangles +
            2U*ranges.uncertain_triangles,"detail pass membership counts disagree");
    } else {
        require(submitted == 2U*membership.size(),"unclassified detail did not retain both passes");
        ++totals.fallback_meshes;
    }
    totals.triangles += membership.size();
    totals.submitted += submitted;
}
std::optional<graphics::BuildingDetailResult> drain(graphics::AsyncBuildingDetails& worker) {
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while (worker.busy()) {
        auto result=worker.poll();
        if (result) return result;
        require(std::chrono::steady_clock::now()<limit,"worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return {};
}
void check_detail_storage_only() {
    const auto root=std::filesystem::path(METROPLEX_BUILDING_DETAIL_FIXTURE);
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    catalog=test::revision_one_catalog(catalog);
    building::ParcelBuildingConfig config;
    config.chunk_world_size=16;config.minimum_area=20;config.minimum_frontage=4;
    config.maximum_frontage=16;config.usable_depth=10;config.update_period=1;
    config.maximum_parcel_evaluations=8;config.maximum_building_evaluations=8;config.construction_duration_low=32;
    building::ParcelBuildingSystem city(1,config);city.set_growable_asset_catalog(&catalog);
    const std::vector<building::ParcelFormationInput> formation{
        {1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0}};
    (void)city.rebuild_dirty(formation);
    std::vector<building::ParcelDevelopmentInput> inputs(1);
    inputs[0].demand[0]=1;inputs[0].land_value=.2;inputs[0].accessibility=.2;
    inputs[0].civic_quality=.5;inputs[0].freight_accessibility=.5;inputs[0].municipality_condition=.5;
    for(std::uint64_t tick=0;tick<720;++tick)(void)city.tick(tick,inputs,true);
    require(city.buildings().size()==1,"storage fixture lacks one building");
    terrain::TerrainConfig terrain_config;terrain_config.fixture=terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield terrain(terrain_config);
    std::string error;
    const auto audit=[&](bool tower) {
        const auto* parcel=std::as_const(city).find(city.buildings().front().parcel);
        require(parcel!=nullptr,"storage fixture lacks parcel");
        const graphics::BuildingDetailTile tile{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128.)),
            static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128.))};
        graphics::AsyncBuildingDetails worker;worker.prepare(city,catalog,root,terrain,720);
        for(const auto layer:{graphics::GrowableMeshLayer::NearDetails,graphics::GrowableMeshLayer::MidDetails}) {
            require(worker.request(tile,false,1.F,layer),"storage worker request failed");
            const auto result=drain(worker);
            require(result && result->error.empty() && !result->mesh.indices.empty(),"storage worker produced no details");
            const auto label=tower ? (layer==graphics::GrowableMeshLayer::NearDetails?"tower-near":"tower-mid") :
                (layer==graphics::GrowableMeshLayer::NearDetails?"residential-near":"residential-mid");
            check_compacted_detail(label,result->mesh,result->render_data);
        }
    };
    audit(false);
    auto state=city.capture_persistent_state();
    const auto asset=std::find_if(catalog.assets().begin(),catalog.assets().end(),[](const auto& item) {
        return std::any_of(item.document.objects.begin(),item.document.objects.end(),
            [](const auto& object){return object.name=="Reference sleeve housing";});
    });
    require(asset!=catalog.assets().end(),"storage fixture lacks tower asset");
    state.buildings.front().floor_count=72U;
    state.buildings.front().floor_area=state.parcels.front().area*.55*72.0;
    state.buildings.front().development_level=building::DevelopmentDensity::High;
    state.asset_bindings={{state.buildings.front().id,asset->revision,1.12F}};
    state.metrics.state_hash=0;
    require(city.restore_persistent_state(state,&error),error);city.set_growable_asset_catalog(&catalog);
    audit(true);
}
}
int main(int argc,char** argv) {
    try {
        std::cout<<std::unitbuf;
        check_detail_dictionary();
        if(argc==2 && std::string_view(argv[1])=="--storage-only") {
            check_detail_storage_only();
            return 0;
        }
        // The retained working set must cover the production demand at every
        // zoom that can actually draw optional geometry, including cell edges.
        for (const auto projection : {graphics::CameraProjection::Perspective, graphics::CameraProjection::Orthographic})
        for (const double pitch : {.2, .35, .64, .72, 1.1, 1.45})
        for (const float radius : {1.F,2.F}) {
            graphics::RoadCamera camera;
            camera.center_x=-65.0;camera.center_y=127.0;camera.pitch=pitch;camera.yaw=2.1;
            if (pitch==.64) {
                // BAT Hachiyo: Slow play logs pitch before yaw.
                camera.center_x=3840.0;camera.center_y=3072.0;
                camera.yaw=.35;camera.vertical_fov=graphics::road_camera_default_vertical_fov;
                camera.high_resolution=true;
            }
            camera.projection=projection;camera.allow_horizon=true;
            graphics::VisualTuningValues tuning;
            (void)tuning.set(graphics::VisualTuningId::DetailRadius,radius);
            graphics::BuildingDetailResidency residency;
            require(residency.update(camera,1920U,1080U,tuning),"initial residency missing");
            const auto& near_keys=residency.keys(graphics::GrowableMeshLayer::NearDetails);
            const auto& mid_keys=residency.keys(graphics::GrowableMeshLayer::MidDetails);
            const std::set<std::uint64_t> near_set(near_keys.begin(),near_keys.end()),mid_set(mid_keys.begin(),mid_keys.end());
            if(pitch==.64 && radius==2.F && projection==graphics::CameraProjection::Perspective)
                std::cout<<"Hachiyo retained details near="<<near_keys.size()<<" mid="<<mid_keys.size()
                    <<" union="<<residency.keys().size()<<'\n';
            for (double height=2.0;height<100000.0;height*=1.13) {
                camera.world_height=height;
                camera.distance=height/(2.0*std::tan(camera.vertical_fov*.5));
                require(!residency.update(camera,1920U,1080U,tuning),"zoom changed retained detail envelope");
                for (auto previous : {graphics::VisualDetailBand::Near,graphics::VisualDetailBand::Mid}) {
                    const auto band=graphics::visual_detail_band_for_camera(1080U,camera.distance,camera.vertical_fov,
                        height,projection==graphics::CameraProjection::Perspective,previous,tuning);
                    if (band>graphics::VisualDetailBand::Mid) continue;
                    for (auto tile:graphics::building_detail_tiles(camera,1920U,1080U,tuning))
                        require((band==graphics::VisualDetailBand::Mid?mid_set:near_set).contains(tile.key()),
                            "zoom requested a tile outside its retained LOD envelope");
                }
            }
            camera.center_x+=256.0;
            require(residency.update(camera,1920U,1080U,tuning),"pan failed to move retained detail envelope");
            camera.yaw+=3.141592653589793;
            require(residency.update(camera,1920U,1080U,tuning),"yaw failed to move retained detail envelope");
            camera.high_resolution=!camera.high_resolution;
            require(residency.update(camera,1920U,1080U,tuning),"detail clip distance failed to update retained envelope");
        }
        check_compact_overlay_bins();
        using assets::GrowableBuildingDensity;
        using assets::GrowableBuildingUse;
        const std::array<float, 3> palette_base{.52F, .56F, .57F};
        const auto paint = [&](std::uint32_t texture, GrowableBuildingDensity density,
                               std::uint64_t key) {
            return graphics::authored_building_material_color(
                palette_base, texture, GrowableBuildingUse::Office, density, key);
        };
        require(paint(91U, GrowableBuildingDensity::High, 0U) ==
            paint(91U, GrowableBuildingDensity::High, 0U), "roof palette not stable");
        require(paint(91U, GrowableBuildingDensity::High, 0U) !=
            paint(91U, GrowableBuildingDensity::High, 8U), "roof coatings did not vary");
        require(paint(91U, GrowableBuildingDensity::High, 0U)[0] >
            paint(91U, GrowableBuildingDensity::High, 32U)[0], "white/charcoal roof contrast missing");
        require(paint(91U, GrowableBuildingDensity::Low, 8U) == palette_base,
            "approved low-rise roof recolored");
        require(paint(18U, GrowableBuildingDensity::High, 8U) == palette_base &&
            paint(46U, GrowableBuildingDensity::High, 8U) == palette_base &&
            paint(0U, GrowableBuildingDensity::High, 8U) == palette_base,
            "glass, sign or untextured equipment recolored");
        require(paint(95U, GrowableBuildingDensity::High, 0U) !=
            paint(95U, GrowableBuildingDensity::High, 2560U),
            "mineral wall district colors did not vary");
        require(paint(88U, GrowableBuildingDensity::Medium, 0U) !=
            paint(88U, GrowableBuildingDensity::Medium, 1U),
            "adjacent midrise buildings collapsed to one district color");
        require(paint(96U, GrowableBuildingDensity::High, 1U) == palette_base &&
            paint(101U, GrowableBuildingDensity::High, 1U) == palette_base,
            "business lettering was tinted as wall paint");
        const auto light_wall = paint(88U, GrowableBuildingDensity::Medium, 0U);
        const auto dark_wall = paint(88U, GrowableBuildingDensity::Medium, 2560U);
        require(light_wall[0] - dark_wall[0] > .35F,
            "midrise wall lightness contrast collapsed");
        const auto root=std::filesystem::path(METROPLEX_BUILDING_DETAIL_FIXTURE);
        assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        const auto current_snapshot=catalog;
        require(catalog.assets()[0].document.appearances.empty(),
            "legacy detached-home appearance was changed");
        // Fixed material-slot taxonomy belongs to the archived generic residence.
        const auto& appearance_asset=*current_snapshot.resolve({catalog.assets()[61U].revision.id,1U});
        require(appearance_asset.appearances.size()>=3U,
            "urban catalog has no coherent appearance sets");
        for (const auto& variant:appearance_asset.appearances) {
            const auto color_for=[&variant](std::uint16_t slot) {
                const auto found=std::find_if(variant.overrides.begin(),
                    variant.overrides.end(),[slot](const auto& item) {
                        return item.slot==slot;
                    });
                return found==variant.overrides.end() ?
                    std::array<float,4>{} : found->material.base_color;
            };
            require(color_for(0U)!=std::array<float,4>{} &&
                color_for(5U)!=std::array<float,4>{} &&
                color_for(0U)!=color_for(5U) &&
                color_for(1U)!=color_for(0U),
                "appearance lost primary/secondary wall and roof contrast");
        }
        const auto& anchor_appearances=catalog.resolve({catalog.assets()[58U].revision.id,1U})->appearances;
        require(!anchor_appearances.empty(),"commercial anchor lacks appearances");
        const auto& anchor_overrides=anchor_appearances.front().overrides;
        const auto anchor_color=[&anchor_overrides](std::uint16_t slot) {
            const auto found=std::find_if(anchor_overrides.begin(),
                anchor_overrides.end(),[slot](const auto& item) {
                    return item.slot==slot;
                });
            return found==anchor_overrides.end() ?
                std::array<float,4>{} : found->material.base_color;
        };
        require(anchor_color(7U)!=std::array<float,4>{} &&
            anchor_color(7U)!=anchor_color(6U),
            "window frame was colored as glazing");
        const auto appearance_seed=0x123456789abcdef0ULL;
        const auto* selected_appearance=assets::select_asset_appearance(
            appearance_asset,appearance_seed);
        require(selected_appearance!=nullptr &&
            selected_appearance==assets::select_asset_appearance(
                appearance_asset,appearance_seed),
            "appearance selection is not stable for saved site seed");
        const auto materialized_appearance=assets::resolve_asset_appearance(
            appearance_asset,appearance_seed);
        require(materialized_appearance.id==selected_appearance->id &&
            materialized_appearance.document.appearances.empty() &&
            materialized_appearance.document.id==appearance_asset.id,
            "appearance resolution lost variant identity or asset binding");
        std::string error;
        auto material_probe=appearance_asset;
        material_probe.appearances.clear();
        auto glass=material_probe.materials[6U];
        glass.base_color={.17F,.48F,.63F,1.0F};
        glass.reflectivity=.71F;
        glass.roughness=.11F;
        glass.emission=.29F;
        assets::AssetAppearanceVariant glass_variant;
        glass_variant.id="glass-probe";
        glass_variant.name="Glass probe";
        glass_variant.overrides.push_back({6U,glass});
        material_probe.appearances.push_back(glass_variant);
        const auto glass_document=assets::resolve_asset_appearance(material_probe,1U);
        graphics::RoadRenderMesh glass_mesh;
        require(graphics::build_asset_preview_mesh(root,glass_document.document,
            glass_mesh,&error),error);
        const auto glass_compiled=std::any_of(glass_mesh.vertices.begin(),
            glass_mesh.vertices.end(),[](const auto& vertex) {
                return vertex.color[0]==.17F && vertex.color[1]==.48F &&
                    vertex.color[2]==.63F &&
                    (vertex.road_flags&255U)==static_cast<std::uint32_t>(
                        std::lround(.71F*255.0F)) &&
                    ((vertex.road_flags>>8U)&255U)==static_cast<std::uint32_t>(
                        std::lround(.11F*255.0F)) &&
                    ((vertex.road_flags>>16U)&255U)==static_cast<std::uint32_t>(
                        std::lround(.29F*255.0F));
            });
        require(glass_compiled,
            "selected appearance glazing color, reflection or emission did not compile");
        graphics::RoadRenderMesh appearance_capture;
        require(graphics::build_growable_building_gallery_page_mesh(catalog,root,
            61U,1U,appearance_capture,nullptr,&error,false,
            catalog.assets()[61U].document.appearances.front().id) && !appearance_capture.vertices.empty(),
            "quality appearance capture did not compile selected preset");
        require(!graphics::build_growable_building_gallery_page_mesh(catalog,root,
            61U,1U,appearance_capture,nullptr,&error,false,"missing-preset") &&
            error=="unknown growable appearance ID",
            "quality appearance capture accepted an unknown preset");
        // The remaining template/slot contracts describe saved revision1.
        // Current complete-site models have their own exhaustive catalogue test.
        catalog=test::revision_one_catalog(catalog);
        // The complete gallery goes through the production lot-dressing path,
        // not just the authored document. Only the eight finished house IDs
        // suppress the legacy solid-green planter boxes.
        for(const std::size_t house_index:std::array<std::size_t,10>{0,1,2,36,37,38,43,44,3,4}) {
            const bool finished_site=house_index!=3 && house_index!=4;
            const auto& house_doc=*catalog.resolve({catalog.assets()[house_index].revision.id,1U});
            graphics::RoadRenderMesh site_mesh;
            require(graphics::build_growable_building_gallery_page_mesh(catalog,root,house_index,1,site_mesh,nullptr,&error),error);
            std::size_t planter_vertices=0;
            for(const auto& site_vertex:site_mesh.vertices)
                if(std::abs(site_vertex.color[0]-.20F)<1e-6F &&
                    std::abs(site_vertex.color[1]-.29F)<1e-6F &&
                    std::abs(site_vertex.color[2]-.15F)<1e-6F) ++planter_vertices;
            const auto site_seed=static_cast<std::uint64_t>(house_index+1U)*0x9E3779B97F4A7C15ULL;
            const auto site_variant=(site_seed^(site_seed>>32U))&3U;
            require(planter_vertices==(finished_site?0U:site_variant==0?8U:16U),
                "finished house IDs suppress green boxes; other residential seeds retain exact planter count");
            if(!finished_site) continue;
            const bool modern_site=house_index==37 || house_index==38 || house_index==43 || house_index==44;
            unsigned boundary_pieces=0;
            for(const auto& boundary:house_doc.objects) {
                if(boundary.name!="House side boundary wall" && boundary.name!="House boundary coping" &&
                    boundary.name!="House front garden wall" && boundary.name!="House front garden coping") continue;
                ++boundary_pieces;
                const auto boundary_slot=boundary.face_materials[0];
                require(boundary_slot!=2 && boundary_slot!=4,"boundary finish independent of foundation and sash");
                const auto& boundary_finish=house_doc.materials[boundary_slot];
                require(boundary_finish.texture==(modern_site?"wall_mortar_light_01":"wall_concrete_stained_01"),
                    "boundary age profile uses an existing explicit texture");
                require(boundary_finish.emission==0,"boundary is not luminous");
                require(boundary.position[1]+boundary.dimensions[1]*.5F<=(modern_site?.481F:.841F),
                    "new homes have low clean boundaries, old homes retain their established walls");
                require(std::abs(boundary.position[0])+boundary.dimensions[0]*.5F<=house_doc.growable.footprint_width*.5F+.001F &&
                    std::abs(boundary.position[2])+boundary.dimensions[2]*.5F<=house_doc.growable.footprint_depth*.5F+.001F,
                    "boundary replacement remains inside the original lot");
            }
            // Only the generic narrow-house template owns these four named pieces.
            // Complete photo sites use their own architectural boundary assemblies.
            require(boundary_pieces==0 || boundary_pieces==4,"generic boundary replacement remains a complete four-piece assembly");
        }
        bool horizontal_sign_housing=false,vertical_sign_housing=false;
        bool mixed_sign_housing=false,ordinary_height_growth=false;
        OverlayAuditCounters overlay_audit;
        for (const auto& asset:catalog.assets()) {
            graphics::RoadRenderMesh full,base,detail;
            graphics::AssetPreviewLimits compact,extra;
            compact.compact_facade_panels=true; extra.facade_detail_only=true;
            require(graphics::build_asset_preview_mesh(root,asset.document,full,&error),error);
            require(graphics::build_asset_preview_mesh(root,asset.document,base,&error,compact),error);
            require(graphics::build_asset_preview_mesh(root,asset.document,detail,&error,extra),error);
            combined_equal(full,base,detail);
            check_overlay_partition(detail,overlay_audit);
            const auto verify_groups=[&](const graphics::RoadRenderMesh& mesh) {
                const auto centers=graphics::japanese_sign_face_centers(mesh);
                std::vector<bool> grouped(mesh.vertices.size(),false);
                for(const auto& group:mesh.rigid_height_groups) {
                    require(group.vertex_count>0U &&
                        group.first_vertex<=mesh.vertices.size() &&
                        group.vertex_count<=mesh.vertices.size()-group.first_vertex,
                        "invalid rigid sign housing range");
                    float min_x=std::numeric_limits<float>::max(),max_x=-min_x;
                    float min_y=min_x,max_y=-min_x,min_z=min_x,max_z=-min_x;
                    bool sign_face=false,plain_housing=false;
                    for(std::size_t i=group.first_vertex;
                        i<group.first_vertex+group.vertex_count;++i) {
                        grouped[i]=true;
                        const auto& vertex=mesh.vertices[i];
                        min_x=std::min(min_x,vertex.position[0]); max_x=std::max(max_x,vertex.position[0]);
                        min_y=std::min(min_y,vertex.position[1]); max_y=std::max(max_y,vertex.position[1]);
                        min_z=std::min(min_z,vertex.position[2]); max_z=std::max(max_z,vertex.position[2]);
                        require(std::abs(centers[i]-group.center_y)<1e-5F,
                            "sign housing faces do not share their object centre");
                        const auto texture=(vertex.road_flags>>24U)&127U;
                        const bool sign=graphics::is_japanese_sign_texture(texture);
                        sign_face|=sign; plain_housing|=!sign;
                        constexpr float scale=1.31F,height_factor=1.47F,vertical_scale=2.25F,ground=7.0F;
                        const auto transformed=graphics::japanese_sign_world_height(vertex.position[1],
                            centers[i],scale,height_factor,vertical_scale,ground);
                        const auto expected_center=ground+scale*group.center_y*height_factor*vertical_scale;
                        require(std::abs((transformed-expected_center)-scale*(vertex.position[1]-group.center_y))<2e-4F,
                            "high-rise scale distorted a rigid sign housing");
                    }
                    mixed_sign_housing|=sign_face&&plain_housing;
                    const float width=std::max(max_x-min_x,max_z-min_z),height=max_y-min_y;
                    horizontal_sign_housing|=sign_face&&width>height*3.5F;
                    vertical_sign_housing|=sign_face&&height>width*3.5F;
                }
                if(!mesh.rigid_height_groups.empty()) {
                    float low=std::numeric_limits<float>::max(),high=-low;
                    for(std::size_t i=0;i<mesh.vertices.size();++i) if(!grouped[i]) {
                        low=std::min(low,mesh.vertices[i].position[1]);
                        high=std::max(high,mesh.vertices[i].position[1]);
                    }
                    if(high>low) {
                        constexpr float scale=1.31F,height_factor=1.47F,vertical_scale=2.25F;
                        const float before=high-low;
                        const float after=graphics::japanese_sign_world_height(high,
                            std::numeric_limits<float>::quiet_NaN(),scale,height_factor,vertical_scale,0)-
                            graphics::japanese_sign_world_height(low,
                            std::numeric_limits<float>::quiet_NaN(),scale,height_factor,vertical_scale,0);
                        ordinary_height_growth|=std::abs(after-before*scale*height_factor*vertical_scale)<2e-4F;
                    }
                }
            };
            verify_groups(full); verify_groups(base); verify_groups(detail);
            const auto group_vertices=[](const graphics::RoadRenderMesh& mesh) {
                std::size_t count=0; for(const auto& group:mesh.rigid_height_groups) count+=group.vertex_count;
                return count;
            };
            require(group_vertices(full)==group_vertices(base)+group_vertices(detail),
                "compact/detail split lost rigid sign housing faces");
            auto placed=full;
            graphics::transform_asset_preview_mesh(placed,13.0,5.5,-7.0,0.73);
            require(placed.rigid_height_groups.size()==full.rigid_height_groups.size(),
                "preview world transform lost rigid sign metadata");
            for(std::size_t i=0;i<full.rigid_height_groups.size();++i)
                require(std::abs(placed.rigid_height_groups[i].center_y-
                    (full.rigid_height_groups[i].center_y+5.5F))<1e-5F,
                    "preview world transform left a stale rigid sign centre");
            graphics::RoadRenderMesh reused=full;
            const auto reused_vertices=reused.vertices;
            const auto reused_indices=reused.indices;
            const auto reused_groups=reused.rigid_height_groups;
            graphics::AssetPreviewLimits invalid{}; invalid.max_vertices=0U;
            require(!graphics::build_asset_preview_mesh(root,asset.document,reused,&error,invalid),
                "invalid preview limits unexpectedly succeeded");
            require(reused.vertices.size()==reused_vertices.size()&&
                std::memcmp(reused.vertices.data(),reused_vertices.data(),
                    reused_vertices.size()*sizeof(graphics::RoadRenderVertex))==0&&
                reused.indices==reused_indices&&
                reused.rigid_height_groups.size()==reused_groups.size(),
                "failed preview changed transactional mesh output");
            for(std::size_t i=0;i<reused_groups.size();++i)
                require(reused.rigid_height_groups[i].first_vertex==reused_groups[i].first_vertex&&
                    reused.rigid_height_groups[i].vertex_count==reused_groups[i].vertex_count&&
                    reused.rigid_height_groups[i].center_y==reused_groups[i].center_y,
                    "failed preview changed transactional rigid metadata");
            require(graphics::build_asset_preview_mesh(root,asset.document,reused,&error,extra),error);
            require(group_vertices(reused)==group_vertices(detail),
                "reused preview retained rigid groups from its previous document");
        }
        require(horizontal_sign_housing&&vertical_sign_housing,
            "catalog lacks verified horizontal and sleeve sign housings");
        require(mixed_sign_housing,"sign metadata does not include the untextured housing");
        require(ordinary_height_growth,"ordinary walls lost growable height scaling");
        // Tile ownership and bounded working set across positive/negative edges.
        for (double x:{-5000.1,-128.0,-.001,0.,127.99,5000.1}) {
            const auto tiles=graphics::building_detail_tiles(x,x);
            require(tiles.size()<64,"working set is not bounded");
            std::set<std::uint64_t> keys;
            for (auto t:tiles) require(keys.insert(t.key()).second,"duplicate tile");
            for (double dx=-260;dx<=260;dx+=20)
                for (double dz=-260;dz<=260;dz+=20) {
                    if (std::hypot(dx,dz)>260) continue;
                    const auto owners=std::count_if(tiles.begin(),tiles.end(),[&](auto t) {
                        const auto b=t.bounds();
                        return x+dx>=b.minimum_x && x+dx<b.maximum_x && x+dz>=b.minimum_y && x+dz<b.maximum_y;
                    });
                    require(owners==1,"near detail hole or duplicate at tile boundary");
                }
        }
        // Optional geometry demand follows actual viewport scale. In
        // particular, the former 320 m zoom switch must not drop every tile.
        graphics::RoadCamera demand_camera;
        demand_camera.world_height=319.9;demand_camera.distance=300.0;
        demand_camera.pitch=.75;
        const auto before_zoom=graphics::building_detail_tiles(demand_camera,1920U,1080U);
        demand_camera.world_height=320.1;
        const auto after_zoom=graphics::building_detail_tiles(demand_camera,1920U,1080U);
        require(!before_zoom.empty()&&!after_zoom.empty(),"320 m zoom boundary dropped all building details");
        for(const auto projection:{graphics::CameraProjection::Perspective,graphics::CameraProjection::Orthographic})
        for(const auto height:{360U,1080U,2160U})
        for(const auto position:{-5000.1,-128.0,-.001,0.0,127.99,5000.1}) {
            demand_camera.projection=projection;
            demand_camera.world_height=320.1;
            demand_camera.center_x=position;demand_camera.center_y=position;
            const auto demand=graphics::building_detail_tiles(demand_camera,height*2U,height);
            require(!demand.empty()&&demand.size()<=graphics::building_detail_maximum_requested_tiles,
                "screen-aware building detail demand is empty or exceeds its bounded cache share");
            const auto repeated=graphics::building_detail_tiles(demand_camera,height*2U,height);
            std::set<std::uint64_t> keys;
            for(std::size_t index=0U;index<demand.size();++index) {
                require(keys.insert(demand[index].key()).second,"screen-aware detail demand duplicated a tile");
                require(demand[index].key()==repeated[index].key(),"screen-aware detail ordering is nondeterministic");
            }
            const graphics::BuildingDetailTile focused{
                static_cast<std::int32_t>(std::floor(position/128.0)),
                static_cast<std::int32_t>(std::floor(position/128.0))};
            require(keys.contains(focused.key()),"screen-aware detail demand lost the camera focus tile");
        }
        demand_camera.world_height=250000.0;
        require(graphics::building_detail_tiles(demand_camera,3840U,2160U).empty(),
            "subpixel overview requested full-world facade details");
        graphics::RoadCamera shallow_camera;
        shallow_camera.world_height=2500.0;
        shallow_camera.pitch=1.55;shallow_camera.allow_horizon=true;
        const auto shallow_demand=graphics::building_detail_tiles(shallow_camera,1920U,1080U);
        require(!shallow_demand.empty()&&shallow_demand.size()<=graphics::building_detail_maximum_requested_tiles,
            "subpixel far focus discarded legible near-eye perspective details");
        const auto shallow_eye=shallow_camera.eye_position();
        const graphics::BuildingDetailTile foreground{
            static_cast<std::int32_t>(std::floor(shallow_eye[0]/128.0)),
            static_cast<std::int32_t>(std::floor(shallow_eye[2]/128.0))};
        require(std::any_of(shallow_demand.begin(),shallow_demand.end(),[&](auto tile) {
            return tile.key()==foreground.key();
        }),"shallow perspective demand omitted the foreground tile");
        shallow_camera.pitch=0.0;shallow_camera.world_height=250000.0;
        require(graphics::building_detail_tiles(shallow_camera,3840U,2160U).empty(),
            "high-altitude perspective requested subpixel ground details");
        demand_camera.world_height=80.0;
        require(graphics::building_detail_tiles(demand_camera,0U,1080U).empty(),"zero viewport accepted");
        demand_camera.center_x=std::numeric_limits<double>::quiet_NaN();
        require(graphics::building_detail_tiles(demand_camera,1920U,1080U).empty(),"invalid camera accepted");
        building::ParcelBuildingConfig config{};
        config.chunk_world_size=16; config.minimum_area=20; config.minimum_frontage=4;
        config.maximum_frontage=16; config.usable_depth=10; config.update_period=1;
        config.maximum_parcel_evaluations=8; config.maximum_building_evaluations=8;
        config.construction_duration_low=32;
        building::ParcelBuildingSystem system(1,config);
        system.set_growable_asset_catalog(&catalog);
        std::vector<building::ParcelFormationInput> formation(1);
        formation[0]={1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0};
        (void)system.rebuild_dirty(formation);
        std::vector<building::ParcelDevelopmentInput> inputs(1);
        inputs[0].demand[0]=1; inputs[0].land_value=.2; inputs[0].accessibility=.2;
        inputs[0].civic_quality=.5; inputs[0].freight_accessibility=.5; inputs[0].municipality_condition=.5;
        for (std::uint64_t t=0;t<720;++t) (void)system.tick(t,inputs,true);
        require(!system.buildings().empty(),"fixture has no buildings");
        terrain::TerrainConfig tc; tc.fixture=terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(tc);
        graphics::RoadRenderMesh full,base,detail;
        const graphics::GrowableDetailFocus focus{true,0,0,1e9};
        auto build=[&](auto layer,auto& mesh,const graphics::RoadRenderBounds* bounds=nullptr) {
            require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,720,mesh,nullptr,&error,focus,layer,bounds),error);
        };
        build(graphics::GrowableMeshLayer::Combined,full);
        build(graphics::GrowableMeshLayer::CompactBase,base);
        graphics::RoadRenderMesh cached_base;
        build(graphics::GrowableMeshLayer::CompactBase,cached_base);
        require(triangles(base)==triangles(cached_base),"cached transformed bodies changed geometry/materials");
        build(graphics::GrowableMeshLayer::NearDetails,detail);
        require(!detail.indices.empty(),"fixture lacks near details");
        combined_equal(full,base,detail);
        const auto ground_support_vertices=[](const graphics::RoadRenderMesh& mesh) {
            return std::count_if(mesh.vertices.begin(),mesh.vertices.end(),[](const auto& vertex) {
                return vertex.color[0]==.40F&&vertex.color[1]==.41F&&vertex.color[2]==.39F;
            });
        };
        require(ground_support_vertices(full)>=8,"fixture lacks required ground-support box");
        require(ground_support_vertices(base)==ground_support_vertices(full)&&ground_support_vertices(detail)==0,
            "persistent foundation/entrance support depends on streamed detail tiles");
        graphics::RoadRenderMesh distant_combined;
        require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,720,
            distant_combined,nullptr,&error,{true,100000.0,100000.0,1.0},graphics::GrowableMeshLayer::Combined),
            error);
        require(triangles(distant_combined)==triangles(base),
            "far combined representation lost permanent support or retained optional details");
        // End-to-end high-rise regression: bind an actual catalogue asset that
        // contains both a horizontal fascia and a projecting sleeve, then run
        // the normal growable body/cache/detail route. This catches metadata
        // that is correct in a preview but lost before append_transformed.
        const auto tenant_asset=std::find_if(catalog.assets().begin(),catalog.assets().end(),[](const auto& asset) {
            bool fascia=false,sleeve=false;
            for(const auto& object:asset.document.objects) {
                fascia|=object.name=="Tenant sign face";
                sleeve|=object.name=="Reference sleeve housing";
            }
            return fascia&&sleeve;
        });
        require(tenant_asset!=catalog.assets().end(),"catalog lacks fascia+sleeve integration asset");
        auto tower_state=system.capture_persistent_state();
        require(tower_state.buildings.size()==1U&&tower_state.parcels.size()==1U,
            "high-rise fixture is not isolated");
        auto& tower_building=tower_state.buildings.front();
        tower_building.floor_count=72U;
        tower_building.floor_area=tower_state.parcels.front().area*.55*72.0;
        tower_building.development_level=building::DevelopmentDensity::High;
        tower_building.variation_seed=0x123456789abcdef0ULL;
        constexpr float requested_asset_scale=1.12F;
        tower_state.asset_bindings={{tower_building.id,tenant_asset->revision,requested_asset_scale}};
        tower_state.metrics.state_hash=0U;
        building::ParcelBuildingSystem tower_system(1,config);
        require(tower_system.restore_persistent_state(tower_state,&error),error);
        tower_system.set_growable_asset_catalog(&catalog);
        graphics::RoadRenderMesh source_full,source_base,source_detail;
        graphics::AssetPreviewLimits source_compact,source_extra;
        source_compact.compact_facade_panels=true; source_extra.facade_detail_only=true;
        require(graphics::build_asset_preview_mesh(root,tenant_asset->document,source_full,&error),error);
        require(graphics::build_asset_preview_mesh(root,tenant_asset->document,source_base,&error,source_compact),error);
        require(graphics::build_asset_preview_mesh(root,tenant_asset->document,source_detail,&error,source_extra),error);
        const auto* tower_parcel=tower_system.find(tower_system.buildings().front().parcel);
        require(tower_parcel!=nullptr,"high-rise fixture lost parcel");
        const float effective_scale=std::max(.05F,std::min(requested_asset_scale,
            std::min(static_cast<float>(tower_parcel->footprint.width)/tenant_asset->document.growable.footprint_width,
                static_cast<float>(tower_parcel->footprint.depth)/tenant_asset->document.growable.footprint_depth)));
        const graphics::GrowableDetailFocus tower_focus{true,tower_parcel->footprint.center_x,
            tower_parcel->footprint.center_z,1e9};
        auto tower_build=[&](auto layer,auto& mesh) {
            require(graphics::build_growable_building_mesh(tower_system,catalog,root,&terrain,720,
                mesh,nullptr,&error,tower_focus,layer),error);
        };
        graphics::RoadRenderMesh tower_full,tower_base,tower_base_cached,tower_detail;
        tower_build(graphics::GrowableMeshLayer::Combined,tower_full);
        tower_build(graphics::GrowableMeshLayer::CompactBase,tower_base);
        tower_build(graphics::GrowableMeshLayer::CompactBase,tower_base_cached);
        tower_build(graphics::GrowableMeshLayer::NearDetails,tower_detail);
        const auto chosen_tower=assets::resolve_asset_appearance(
            tenant_asset->document,tower_building.variation_seed);
        require(!chosen_tower.id.empty(),
            "high-rise runtime fixture did not select an appearance");
        graphics::RoadRenderMesh appearance_source;
        require(graphics::build_asset_preview_mesh(root,chosen_tower.document,
            appearance_source,&error),error);
        require(appearance_source.vertices.size()==source_full.vertices.size(),
            "appearance changed high-rise geometry topology");
        bool appearance_visible=false;
        for(std::size_t vertex=0U;vertex<appearance_source.vertices.size();++vertex) {
            const auto& selected=appearance_source.vertices[vertex];
            const auto& rendered=tower_full.vertices[vertex];
            const auto& original=source_full.vertices[vertex];
            for(unsigned channel=0U;channel<3U;++channel) {
                require(selected.color[channel]==rendered.color[channel],
                    "runtime palette overrode a selected appearance color");
                appearance_visible|=selected.color[channel]!=original.color[channel];
            }
        }
        require(appearance_visible,"selected appearance did not reach runtime mesh");
        require(triangles(tower_base)==triangles(tower_base_cached),
            "high-rise rigid sign changed through body cache");
        combined_equal(tower_full,tower_base,tower_detail);
        require(tower_full.vertices.size()>=source_full.vertices.size(),
            "high-rise output omitted authored body");
        bool integrated_horizontal=false,integrated_vertical=false,joined_housing=false;
        const auto distance=[](const auto& a,const auto& b) {
            const auto x=a.position[0]-b.position[0],y=a.position[1]-b.position[1],z=a.position[2]-b.position[2];
            return std::sqrt(x*x+y*y+z*z);
        };
        for(const auto& group:source_full.rigid_height_groups) {
            require(group.first_vertex+group.vertex_count<=source_full.vertices.size(),
                "integration source has invalid rigid group");
            for(std::size_t a=group.first_vertex;a<group.first_vertex+group.vertex_count;++a)
                for(std::size_t b=a+1;b<group.first_vertex+group.vertex_count;++b) {
                    if(distance(source_full.vertices[a],source_full.vertices[b])>1e-5F) continue;
                    require(distance(tower_full.vertices[a],tower_full.vertices[b])<2e-4F,
                        "high-rise transform split a sign housing corner");
                    joined_housing=true;
                }
            for(std::size_t triangle=0;triangle+5<source_full.indices.size();triangle+=3) {
                const std::array<std::uint32_t,4> quad{source_full.indices[triangle],
                    source_full.indices[triangle+1],source_full.indices[triangle+2],
                    source_full.indices[triangle+5]};
                if(source_full.indices[triangle+3]!=quad[0] ||
                    source_full.indices[triangle+4]!=quad[2] ||
                    std::any_of(quad.begin(),quad.end(),[&](auto i) {
                        return i<group.first_vertex||i>=group.first_vertex+group.vertex_count;
                    })) continue;
                const auto texture=(source_full.vertices[quad[0]].road_flags>>24U)&127U;
                if(!graphics::is_japanese_sign_texture(texture)) continue;
                const float source_width=distance(source_full.vertices[quad[0]],source_full.vertices[quad[1]]);
                const float source_height=distance(source_full.vertices[quad[1]],source_full.vertices[quad[2]]);
                const float final_width=distance(tower_full.vertices[quad[0]],tower_full.vertices[quad[1]]);
                const float final_height=distance(tower_full.vertices[quad[1]],tower_full.vertices[quad[2]]);
                require(source_width>.001F&&source_height>.001F&&final_height>.001F,
                    "degenerate integrated sign face");
                require(std::abs(final_width/final_height-source_width/source_height)<.01F,
                    "actual growable high-rise stretched sign lettering");
                require(std::abs(final_width-source_width*effective_scale)<2e-3F&&
                    std::abs(final_height-source_height*effective_scale)<2e-3F,
                    "actual growable sign housing ignored rigid asset scale");
                integrated_horizontal|=source_width/source_height>3.5F;
                integrated_vertical|=source_height/source_width>3.5F;
            }
        }
        require(joined_housing&&integrated_horizontal&&integrated_vertical,
            "actual growable route did not verify both joined sign housings");
        // A non-sign vertical edge proves that the same final mesh still uses
        // floor-count and per-building height variation for ordinary walls.
        std::vector<bool> rigid_source(source_full.vertices.size(),false);
        for(const auto& group:source_full.rigid_height_groups)
            std::fill_n(rigid_source.begin()+group.first_vertex,group.vertex_count,true);
        bool integrated_wall_growth=false;
        for(std::size_t a=0;a<source_full.vertices.size()&&!integrated_wall_growth;++a)
            for(std::size_t b=a+1;b<source_full.vertices.size();++b) {
                if(rigid_source[a]||rigid_source[b]) continue;
                const auto& x=source_full.vertices[a]; const auto& y=source_full.vertices[b];
                if(std::abs(x.position[0]-y.position[0])>.0001F ||
                    std::abs(x.position[2]-y.position[2])>.0001F ||
                    std::abs(x.position[1]-y.position[1])<1.0F) continue;
                const float ratio=std::abs(tower_full.vertices[a].position[1]-tower_full.vertices[b].position[1])/
                    std::abs(x.position[1]-y.position[1]);
                require(ratio>effective_scale*1.5F,
                    "72-floor actual growable wall did not receive vertical scaling");
                require(std::abs(ratio/(effective_scale*graphics::growable_skyline_vertical_scale(72U))-1.0F)>.01F,
                    "fixture accidentally used unit building height variation");
                integrated_wall_growth=true; break;
            }
        require(integrated_wall_growth,"integration fixture lacks an ordinary vertical wall edge");
        const graphics::BuildingDetailTile tower_tile{
            static_cast<std::int32_t>(std::floor(tower_parcel->footprint.center_x/128)),
            static_cast<std::int32_t>(std::floor(tower_parcel->footprint.center_z/128))};
        graphics::AsyncBuildingDetails tower_worker;
        tower_worker.prepare(tower_system,catalog,root,terrain,720);
        require(tower_worker.request(tower_tile),"high-rise detail request failed");
        auto tower_ready=drain(tower_worker);
        require(tower_ready&&tower_ready->error.empty()&&
            triangles(tower_ready->mesh)==triangles(tower_detail),
            "high-rise async detail changed rigid sign geometry");
        check_compacted_detail("tower-near",tower_detail,tower_ready->render_data);
        tower_worker.prepare(tower_system,catalog,root,terrain,720);
        require(tower_worker.request({},true),"high-rise compact request failed");
        auto tower_compact_ready=drain(tower_worker);
        require(tower_compact_ready&&tower_compact_ready->error.empty()&&
            triangles(tower_compact_ready->mesh)==triangles(tower_base),
            "high-rise async compact body changed rigid sign geometry");
        const auto* parcel=system.find(system.buildings().front().parcel);
        const graphics::BuildingDetailTile tile{static_cast<std::int32_t>(std::floor(parcel->footprint.center_x/128)),
            static_cast<std::int32_t>(std::floor(parcel->footprint.center_z/128))};
        graphics::AsyncBuildingDetails worker;
        worker.prepare_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,terrain.render_world_snapshot(),720);
        require(worker.request(tile),"request failed");
        require(!worker.request(tile),"unbounded worker queue");
        const auto state=system.capture_persistent_state();
        system=building::ParcelBuildingSystem(0); // running job owns its source
        auto ready=drain(worker);
        require(ready && ready->error.empty(),"no ready tile");
        require(ready->layer==graphics::GrowableMeshLayer::NearDetails,
            "near worker result lost the destination LOD");
        require(triangles(ready->mesh)==triangles(detail),"snapshot tile changed");
        check_compacted_detail("residential-near",detail,ready->render_data);
        require(worker.request(tile,false,1.F,graphics::GrowableMeshLayer::MidDetails),
            "retained mid detail request failed");
        auto mid_ready=drain(worker);
        require(mid_ready && mid_ready->error.empty() &&
            mid_ready->layer==graphics::GrowableMeshLayer::MidDetails &&
            mid_ready->tile.key()==ready->tile.key(),
            "mid worker result could overwrite the retained near LOD");
        require(system.restore_persistent_state(state,&error),error);
        graphics::RoadRenderMesh raw_mid;
        build(graphics::GrowableMeshLayer::MidDetails,raw_mid);
        check_compacted_detail("residential-mid",raw_mid,mid_ready->render_data);
        worker.prepare(system,catalog,root,terrain,720);
        require(worker.request({},true),"compact base request failed");
        auto base_ready=drain(worker);
        require(base_ready && base_ready->error.empty(),"no ready compact base");
        require(triangles(base_ready->mesh)==triangles(base),"worker compact base changed geometry/materials");
        require(!base_ready->metrics.rendered_building_ids.empty(),"worker lost building ownership metrics");
        worker.request(tile);
        worker.prepare(system,catalog,root,terrain,721); // changed world rejects stale result
        require(!drain(worker),"stale world published");
        worker.request(tile);
        worker.invalidate();
        require(!drain(worker),"invalidated world published");
        graphics::BuildingDetailPublication publication;
        publication.begin_city(41);
        worker.prepare(system,catalog,root,terrain,720,41);
        require(worker.request(tile),"city A request failed");
        auto held=drain(worker); // polled already: worker.invalidate cannot revoke it
        require(held && held->city_epoch==41,"worker lost immutable city identity");
        require(!publication.accepts(held->city_epoch),"details preceded initial body");
        publication.publish_body(41);
        require(publication.accepts(held->city_epoch),"published city rejected own details");
        worker.prepare(system,catalog,root,terrain,721,41); // ordinary same-city update
        require(publication.accepts(held->city_epoch),"refresh hid previous completed tile");
        require(worker.request(tile),"old city queued request failed");
        worker.invalidate();
        publication.begin_city(42);
        worker.prepare(system,catalog,root,terrain,720,42); // same coordinates and tick
        require(!drain(worker),"late city A worker escaped invalidate/prepare");
        publication.publish_body(42);
        require(!publication.accepts(held->city_epoch),"held city A result entered city B");
        require(worker.request(tile),"city B request failed");
        auto current=drain(worker);
        require(current && current->error.empty() && current->city_epoch==42 &&
            publication.accepts(current->city_epoch),"city B could not publish own result");
        worker.invalidate();
        publication.begin_city(43); // reload identical save, still a new epoch
        require(!publication.accepts(current->city_epoch),"reload kept old CPU result");
        { graphics::AsyncBuildingDetails exiting; exiting.prepare(system,catalog,root,terrain,720); exiting.request(tile); }
        require(overlay_audit.triangles > 0U && overlay_audit.submitted < 2U*overlay_audit.triangles,
            "generated detail fixture exercises no eligible pass reduction");
        std::cout << "detail CPU submission fixture: triangles=" << overlay_audit.triangles
            << " legacy_two_pass=" << 2U*overlay_audit.triangles
            << " filtered=" << overlay_audit.submitted
            << " fallback_meshes=" << overlay_audit.fallback_meshes << '\n';
        std::cout<<"building detail geometry, tiles and async tests passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
