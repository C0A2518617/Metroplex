#include "engine/assets/bc7_image.h"
#include "engine/graphics/shared_mesh_cache.h"
#include <algorithm>
#include "engine/graphics/geometry_checksum.h"
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/building_base_package.h"
#include "engine/graphics/tile_vertex_dictionary.h"
#include "engine/graphics/tile_mesh_compaction.h"
#include "engine/graphics/actor_mesh_welding.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/local_lamp_tiles.h"
#include "engine/graphics/static_instance_visibility.h"
#include "engine/graphics/fallback_building_mesh.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/construction_update_policy.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/terrain/terrain_heightfield.h"
#include <bit>
#include <chrono>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <cstring>
#include <future>
using namespace metroplex;
namespace {
void require(bool okay, const char* message) { if (!okay) throw std::runtime_error(message); }
void benchmark_catalog_copy() {
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    std::vector<double> times;
    std::size_t observed=0;
    for (unsigned i=0;i<32;++i) {
        const auto start=std::chrono::steady_clock::now();
        {
            auto snapshot=catalog;
            observed+=snapshot.size();
        }
        times.push_back(std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count());
    }
    std::sort(times.begin(),times.end());
    std::cout<<"catalog copy+release median_ms="<<times[times.size()/2]
        <<" p95_ms="<<times[30]<<" assets="<<catalog.size()<<" observed="<<observed<<'\n';
}
void verify_catalog_snapshots(const assets::GrowableBuildingCatalog& builtin) {
    assets::GrowableBuildingCatalog empty;
    require(empty.assets().empty() && empty.resolve({})==nullptr,
        "empty catalog is not queryable");
    auto owner=builtin;
    const auto snapshot=owner;
    const auto first=builtin.assets().front().revision;
    const assets::AssetRevision historical{first.id,1U};
    require(snapshot.assets().data()==owner.assets().data() &&
        snapshot.resolve(first)==owner.resolve(first) &&
        snapshot.resolve(historical)!=nullptr &&
        snapshot.resolve(historical)==owner.resolve(historical),
        "catalog snapshot copied current or historical asset storage");
    const auto current_hash=assets::deterministic_hash(*snapshot.resolve(first));
    const auto history_hash=assets::deterministic_hash(*snapshot.resolve(historical));
    const auto root=std::filesystem::temp_directory_path()/
        ("metroplex_catalog_snapshot_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assets::PublishedAssetCatalog published;
    auto changed=*snapshot.resolve(historical);
    changed.name="Historical snapshot isolation";
    assets::AssetRevision replacement;
    std::string error;
    require(published.publish(changed,root,replacement,&error),"cannot publish history fixture");
    require(replacement==historical,"history fixture revision mismatch");
    auto reader=std::async(std::launch::async,[snapshot,first,current_hash] {
        for(unsigned i=0;i<50;++i)
            require(assets::deterministic_hash(*snapshot.resolve(first))==current_hash,
                "catalog reader observed a partial publication");
    });
    owner.append(published);
    require(owner.resolve(historical)->name==changed.name &&
        assets::deterministic_hash(*snapshot.resolve(historical))==history_hash &&
        assets::deterministic_hash(*snapshot.resolve(first))==current_hash,
        "append mutated a published catalog snapshot");
    changed.id=assets::make_test_asset_uuid(0xCA7A106U);
    changed.name="New snapshot fixture";
    assets::AssetRevision added;
    require(published.publish(changed,root,added,&error),"cannot publish new catalog fixture");
    owner.append(published);
    require(owner.resolve(added)!=nullptr && snapshot.resolve(added)==nullptr &&
        owner.size()==snapshot.size()+1,"append lost new entry or changed an older snapshot");
    const auto extended=owner;
    owner.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    require(owner.resolve(added)==nullptr && extended.resolve(added)!=nullptr &&
        assets::deterministic_hash(*snapshot.resolve(historical))==history_hash,
        "reset modified a catalog still used by a worker");
    auto moved=std::move(owner);
    require(moved.resolve(first)!=nullptr && owner.assets().empty() && owner.resolve(first)==nullptr,
        "moved-from catalog is not safely queryable");
    reader.get();
    for(const auto revision:published.revisions())
        std::filesystem::remove(root/"published"/(assets::to_string(revision.id)+"-"+
            std::to_string(revision.revision)+".mplxasset"));
    std::filesystem::remove(root/"published");std::filesystem::remove(root);
}
void verify_shared_lookup_snapshots() {
    core::SharedLookup<unsigned,unsigned> lookup;
    lookup=std::unordered_map<unsigned,unsigned>{{3,7}};
    const auto snapshot=lookup;
    require(&lookup.find(3)->second==&snapshot.find(3)->second,
        "lookup snapshot copied immutable hash nodes");
    lookup=std::unordered_map<unsigned,unsigned>{{3,11},{4,12}};
    require(snapshot.find(3)->second==7 && snapshot.find(4)==snapshot.end() &&
        lookup.find(3)->second==11,"lookup replacement changed a published snapshot");
    const auto moved=std::move(lookup);
    require(moved.find(4)->second==12 && lookup.find(999)==lookup.end(),
        "lookup move left an invalid query surface");
    building::ParcelBuildingSystem model(1U);
    model.set_road_utility_access({{42,std::uint8_t{1}}},true);
    model.set_road_utility_rates({{42,{.2,.3,.4}}});
    const auto city_snapshot=model;
    const auto revision=city_snapshot.road_utility_revision();
    model.set_road_utility_access({{42,std::uint8_t{7}}},true);
    model.set_road_utility_rates({{42,{.9,.8,.7}}});
    require(city_snapshot.road_utility_access(42)==1 && model.road_utility_access(42)==7 &&
        city_snapshot.road_utility_revision()==revision && model.road_utility_revision()!=revision,
        "utility lookup mutation changed immutable city snapshot or revision");
    require(city_snapshot.road_utility_service(42,std::array<double,3>{1,1,1})==
        std::array<double,3>{.2,0,0},"utility snapshot service changed after replacement");
}
void verify_production_actor_welding() {
    std::size_t actor_source_vertices=0,actor_welded_vertices=0;
    for (std::uint8_t style=0;style<7U;++style) for (const auto lod:{1U,2U}) {
        auto welded=graphics::build_parked_road_vehicle_visual(style,1200,2300,4,.37,
            {.2F,.4F,.6F,.5F},lod);
        const auto original=welded;
        actor_source_vertices+=original.vertices.size();
        (void)graphics::weld_actor_mesh_vertices(welded);
        actor_welded_vertices+=welded.vertices.size();
        require(welded.indices.size()==original.indices.size(),"vehicle weld reordered primitives");
        for (std::size_t i=0;i<welded.indices.size();++i) {
            const auto a=welded.indices[i],b=original.indices[i];
            require(std::memcmp(&welded.vertices[a],&original.vertices[b],
                sizeof(graphics::RoadRenderVertex))==0 &&
                welded.structural_values[a]==original.structural_values[b],
                "production vehicle weld changed expanded triangle bytes");
        }
    }
    require(actor_welded_vertices<actor_source_vertices,"vehicle welding reduced no production geometry");
    std::cout<<"actor welding vertices "<<actor_source_vertices<<" -> "<<actor_welded_vertices<<'\n';
}
void verify_actor_welding() {
    graphics::RoadRenderMesh mesh;
    mesh.vertices.resize(9U);mesh.structural_values.assign(9U,50U);
    for (std::uint32_t i=0;i<9U;++i) {
        auto& vertex=mesh.vertices[i];vertex.position[0]=float(i%3U);
        vertex.color[3]=1.F;mesh.indices.push_back(i);
    }
    mesh.vertices[6].color[3]=.5F;
    mesh.structural_values[7]=51U;
    mesh.vertices[8].road_coordinates[0]=-.0F;
    const auto source=mesh;
    require(graphics::weld_actor_mesh_vertices(mesh) && mesh.vertices.size()==6U,
        "actor welding missed duplicates or merged alpha/tag/signed-zero seams");
    require(mesh.indices.size()==source.indices.size(),"actor welding changed primitive count");
    for (std::size_t i=0;i<mesh.indices.size();++i) {
        require(std::memcmp(&mesh.vertices[mesh.indices[i]],&source.vertices[source.indices[i]],
            sizeof(graphics::RoadRenderVertex))==0 &&
            mesh.structural_values[mesh.indices[i]]==source.structural_values[source.indices[i]],
            "actor welding changed expanded triangle bytes or order");
    }
    mesh.structural_values.clear();
    require(!graphics::weld_actor_mesh_vertices(mesh),"actor welding accepted missing semantic tags");
}
void verify_memory_storage() {
    graphics::SharedMeshCache<unsigned,std::hash<unsigned>> cache(2048U);
    graphics::RoadRenderMesh first;first.vertices.resize(32U);
    first.vertices[0].position[0]=7.F;
    cache.emplace(1U,first);
    const auto held=cache.find(1U);
    require(held!=cache.end(),"shared template cache miss");
    std::thread worker([&] {
        const auto same=cache.find(1U);
        require(&same->second==&held->second,"workers duplicated immutable templates");
        cache.emplace(2U,first);
    });
    worker.join();
    require(cache.find(1U)==cache.end() && held->second.vertices[0].position[0]==7.F,
        "eviction invalidated pinned template or ignored byte budget");
    const auto file=std::filesystem::temp_directory_path()/"metroplex_bc7_reader_test.dds";
    std::array<std::uint32_t,49> dds{};
    dds[0]=0x20534444U;dds[1]=124;dds[3]=dds[4]=4;dds[7]=3;dds[19]=32;
    dds[21]=0x30315844U;dds[32]=99;dds[33]=3;dds[35]=1;
    const auto write=[&](std::size_t size) {
        std::ofstream out(file,std::ios::binary|std::ios::trunc);
        out.write(reinterpret_cast<const char*>(dds.data()),static_cast<std::streamsize>(size));
    };
    std::vector<std::vector<std::byte>> image;
    write(sizeof(dds));
    require(assets::load_bc7_image(file,4,4,3,image)&&image.size()==3&&image[2].size()==16,
        "BC7 mip tail blocks rejected");
    write(sizeof(dds)-1U);
    require(!assets::load_bc7_image(file,4,4,3,image),"truncated BC7 accepted");
    dds[35]=2;write(sizeof(dds));
    require(!assets::load_bc7_image(file,4,4,3,image),"BC7 array accepted as one slice");
    std::filesystem::remove(file);

    graphics::RoadRenderMesh boxes;
    constexpr std::array<unsigned,30> triangles{4,5,6,4,6,7,0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
    for(unsigned i=0;i<200;++i) {
        const auto base=static_cast<std::uint32_t>(boxes.vertices.size());
        for(unsigned j=0;j<8;++j) {
            graphics::RoadRenderVertex v;
            v.position[0]=static_cast<float>(i)*3.F+((j%4U==1U||j%4U==2U)?1.F:0.F);
            v.position[1]=j<4U ? -0.0F : 12.F;
            v.position[2]=j%4U>=2U ? 1.F : 0.F;
            v.color[0]=.5F;v.color[3]=1;boxes.vertices.push_back(v);
        }
        for(auto index:triangles)boxes.indices.push_back(base+index);
    }
    std::vector<std::uint8_t> tags(boxes.vertices.size(),254);
    const auto packed=graphics::compact_tile_mesh(boxes,tags);
    require(packed.shared_shape_mode()&&packed.shared_shapes==200,"repeated box shapes not shared");
    for(std::size_t i=0;i<boxes.indices.size();++i) {
        const auto vertex=graphics::decode_shared_tile_vertex(packed,packed.shared_shape_indices[i]);
        const auto& original=boxes.vertices[boxes.indices[i]];
        require(std::memcmp(vertex.position,original.position,sizeof(vertex.position))==0,
            "shared shape changed position bits or triangle order");
        require((vertex.attribute>>24U)==254U,"shared shape lost surface tag");
    }
}
void verify_building_package() {
    const auto path=std::filesystem::temp_directory_path()/"metroplex-building-package-test.mpx";
    auto tile=std::make_shared<graphics::BuildingBaseTile>();
    tile->tile={-3,7};tile->lod=graphics::BuildingBaseLod::Far;
    tile->mesh.vertices.resize(3);tile->mesh.indices={0,1,2};tile->surface_tags={2,3,4};
    tile->metrics.authored_buildings=1;tile->metrics.rendered_building_ids={42};
    const std::array<graphics::BuildingPackageEntry,1> input{{{123,tile}}};
    require(graphics::write_building_package(path,456,input),"building package write failed");
    const auto loaded=graphics::read_building_package(path,456);
    require(loaded.size()==1 && loaded.at(tile->tile.key()).semantic_revision==123 &&
        loaded.at(tile->tile.key()).tile->mesh.indices==tile->mesh.indices &&
        loaded.at(tile->tile.key()).tile->surface_tags==tile->surface_tags &&
        loaded.at(tile->tile.key()).tile->metrics.rendered_building_ids==tile->metrics.rendered_building_ids &&
        loaded.at(tile->tile.key()).tile->metrics.authored_buildings==1,
        "building package round trip changed tile data");
    require(graphics::read_building_package(path,457).empty(),"stale building package accepted");
    {
        std::fstream file(path,std::ios::binary|std::ios::in|std::ios::out);
        file.seekp(-1,std::ios::end);const char byte=0x42;file.write(&byte,1);
    }
    require(graphics::read_building_package(path,456).empty(),"corrupt building package accepted");
    std::filesystem::remove(path);
}
void verify_construction_groups() {
    std::vector<std::pair<std::uint64_t,int>> uploads{{3,30},{1,10},{4,40},{2,20},{5,50},{6,60}};
    const std::unordered_map<std::uint64_t,std::uint64_t> coordinates{{1,10},{2,10},{3,20},{4,20}};
    const auto ends=graphics::construction_spatial_groups(uploads,coordinates);
    require(ends==std::vector<std::size_t>{2,4,6},"body/ground pair split or facility tail lost");
    require(uploads==std::vector<std::pair<std::uint64_t,int>>{{1,10},{2,20},{3,30},{4,40},{5,50},{6,60}},
        "spatial publication changed, lost or reordered a tile within its group");
    const auto tile_key=[](std::int32_t x,std::int32_t z) {
        return (std::uint64_t(static_cast<std::uint32_t>(x))<<32U) | static_cast<std::uint32_t>(z);
    };
    std::vector<std::pair<std::uint64_t,int>> prioritized{{1,1},{2,2},{3,3},{4,4},{5,5}};
    const std::unordered_map<std::uint64_t,std::uint64_t> tile_groups{
        {1,tile_key(4,0)},{2,tile_key(-1,0)},{3,tile_key(4,0)},{4,tile_key(-1,0)}};
    const auto prioritized_ends=graphics::construction_spatial_groups(prioritized,tile_groups,-64.0,64.0,true);
    require(prioritized_ends==std::vector<std::size_t>{2,4,5} &&
        prioritized[0].first==2 && prioritized[1].first==4 && prioritized[2].first==1 &&
        prioritized[3].first==3 && prioritized[4].first==5,
        "camera priority split a body/ground pair or misplaced the facility tail");
    std::vector<std::pair<std::uint64_t,int>> first_view{{1,1},{2,2},{3,3},{4,4},{5,5}};
    const std::unordered_set<std::uint64_t> visible_groups{tile_key(4,0)};
    const auto first_view_ends=graphics::construction_spatial_groups(first_view,tile_groups,
        -64.0,64.0,true,&visible_groups);
    require(first_view_ends==std::vector<std::size_t>{1,3,5} && first_view[0].first==5 &&
        first_view[1].first==1 && first_view[2].first==3 && first_view[3].first==2 && first_view[4].first==4,
        "first-view ordering did not keep facilities and complete visible groups first");
    require(graphics::construction_tile_distance(tile_key(-1,0),-64.0,64.0)==0.0,
        "negative tile coordinate decoded incorrectly");
    require(graphics::construction_upload_slice_ms(0,false)==1.5 &&
        graphics::construction_upload_slice_ms(4,false)==2.0 &&
        graphics::construction_upload_slice_ms(100,false)==2.0 &&
        graphics::construction_upload_slice_ms(std::numeric_limits<double>::quiet_NaN(),false)==1.5 &&
        graphics::construction_upload_slice_ms(0,true)==32.0,"construction scheduling lost its bounded fallback");
}
void verify_dictionary_growth() {
    std::vector<graphics::RoadRenderVertex> source;
    std::unordered_map<graphics::TileDictionaryAttribute,std::uint32_t,
        graphics::TileDictionaryAttributeHash> reference;
    std::vector<graphics::TileDictionaryAttribute> attributes;
    std::vector<std::uint32_t> indices;
    for(std::uint32_t i=0;i<150000U;++i) {
        graphics::RoadRenderVertex vertex{};
        const auto key=(i*7919U)%50003U;
        vertex.position[0]=static_cast<float>(i);
        vertex.road_flags=key;
        vertex.color[0]=std::bit_cast<float>(key%13U==0U ? 0x7FC00000U+key : 0x80000000U+key);
        vertex.road_coordinates[0]=static_cast<float>(key%4099U);
        graphics::TileDictionaryAttribute attribute;
        std::memcpy(attribute.words.data(),reinterpret_cast<const std::byte*>(&vertex)+
            offsetof(graphics::RoadRenderVertex,color),sizeof(attribute));
        const auto [entry,inserted]=reference.try_emplace(attribute,static_cast<std::uint32_t>(attributes.size()));
        if(inserted) attributes.push_back(attribute);
        indices.push_back(entry->second);source.push_back(vertex);
    }
    const auto packed=graphics::build_tile_vertex_dictionary(source);
    require(packed.attributes==attributes,"flat dictionary changed first occurrence order across growth");
    for(std::size_t i=0;i<source.size();++i) {
        require(packed.vertices[i].attribute==indices[i],"dictionary rehash lost an attribute");
        const auto decoded=graphics::decode_tile_dictionary_vertex(packed,i);
        require(std::memcmp(&decoded,&source[i],sizeof(decoded))==0,"dictionary growth changed vertex bits");
    }
}
void verify_local_lamp_tiles() {
    std::array<std::array<float,4>,64> lamps;
    for(std::size_t i=0;i<lamps.size();++i)
        lamps[i]={static_cast<float>(static_cast<int>(i%8U)-4)*22.F,
            static_cast<float>(static_cast<int>(i/8U)-4)*13.F,25.F+static_cast<float>(i)*3.F,20.F};
    for(const float tangent:{.27F,.45F,.8F}) for(const float aspect:{.7F,1.F,1.94F}) {
        const auto masks=graphics::local_lamp_tile_masks(lamps,tangent,aspect);
        // Points throughout each influence sphere, including screen/cell edges.
        for(std::size_t lamp=0;lamp<lamps.size();++lamp)
        for(int z=-4;z<=4;++z) for(int y=-4;y<=4;++y) for(int x=-4;x<=4;++x) {
            if(x*x+y*y+z*z>16)continue;
            const auto& p=lamps[lamp];
            const float depth=p[2]+static_cast<float>(z)*5.F;
            if(depth<=0.F)continue;
            const float u=.5F+(p[0]+static_cast<float>(x)*5.F)/(2.F*depth*tangent*aspect);
            const float v=.5F-(p[1]+static_cast<float>(y)*5.F)/(2.F*depth*tangent);
            if(u<0.F||u>1.F||v<0.F||v>1.F)continue;
            const auto cell=std::min(7,static_cast<int>(v*8.F))*8+std::min(7,static_cast<int>(u*8.F));
            require((masks[static_cast<std::size_t>(cell)*2U+lamp/32U]&(1U<<(lamp%32U)))!=0U,
                "lamp broad phase removed a receiver inside its influence");
        }
    }
    lamps[0]={0.F,0.F,0.F,20.F};lamps[1]={0.F,0.F,0.F,0.F};
    const auto near=graphics::local_lamp_tile_masks(lamps,.45F,1.9F);
    for(std::size_t i=0;i<64U;++i)require(near[i*2U]==1U&&near[i*2U+1U]==0U,
        "near-plane light or source termination was not conservative");
    lamps={};lamps[0]={0.F,0.F,150.F,5.F};
    const auto small=graphics::local_lamp_tile_masks(lamps,.45F,1.9F);
    unsigned candidates=0;for(auto mask:small)candidates+=std::popcount(mask);
    require(candidates==4U,"small central sphere still selects unrelated screen cells");
    // Independent receiver samples on the influence sphere, rather than a
    // reimplementation of the separating-plane test. Include tiny/distant,
    // edge-of-screen and near-camera emitters across camera aspect/FOV.
    std::uint64_t random=947183ULL;
    const auto sample=[&](){random^=random<<13;random^=random>>7;random^=random<<17;
        return static_cast<float>(random&65535U)/32767.5F-1.F;};
    for(float radius:{.1F,5.F,20.F,80.F})for(float depth:{.02F,30.F,150.F,600.F})
    for(float tangent:{.27F,.8F})for(float aspect:{.7F,1.94F}) {
        lamps={};lamps[0]={depth*tangent*aspect,depth*tangent*.5F,depth,radius};
        const auto masks=graphics::local_lamp_tile_masks(lamps,tangent,aspect);
        for(unsigned i=0;i<2048U;++i) {
            float dx=sample(),dy=sample(),dz=sample();
            const float length=std::sqrt(dx*dx+dy*dy+dz*dz);if(length<.001F)continue;
            const float scale=radius/length;
            const float z=depth+dz*scale;if(z<=.01F)continue;
            const float u=.5F+(lamps[0][0]+dx*scale)/(2.F*z*tangent*aspect);
            const float w=.5F-(lamps[0][1]+dy*scale)/(2.F*z*tangent);
            if(u<0.F||u>1.F||w<0.F||w>1.F)continue;
            const auto cell=std::min(7,static_cast<int>(w*8.F))*8+std::min(7,static_cast<int>(u*8.F));
            require((masks[static_cast<std::size_t>(cell)*2U]&1U)!=0U,
                "lamp sphere tangent receiver lost at a screen-cell boundary");
        }
    }
}
void verify_tile_compaction() {
    graphics::RoadRenderMesh mesh;
    std::vector<std::uint8_t> tags;
    // Include tag, material, signed-zero and NaN-payload seams. Identical
    // positions alone are never sufficient for welding.
    for (std::size_t i=0;i<12000;++i) {
        graphics::RoadRenderVertex v{};
        v.position[0]=static_cast<float>(i%41);
        v.position[1]=std::bit_cast<float>(std::uint32_t{0x80000000U});
        v.color[0]=.35F;v.road_profile=static_cast<std::uint32_t>(i%7);
        v.road_coordinates[1]=std::bit_cast<float>(std::uint32_t{0x7FC00042U});
        if (i%17==0) v.position[1]=0.F;
        if (i%19==0) v.road_coordinates[1]=std::bit_cast<float>(std::uint32_t{0x7FC00043U});
        mesh.vertices.push_back(v);tags.push_back(static_cast<std::uint8_t>(i%3==0 ? i%256 : i%3));
    }
    for (std::uint32_t i=0;i<40000;++i) mesh.indices.push_back((i*683U)%12000U);
    const auto verify=[&](const auto& compact) {
        for (std::size_t i=0;i<compact.dictionary.attributes.size();++i)
            require(graphics::decode_packed_tile_attribute(compact.attribute_words,i)==compact.dictionary.attributes[i],
                "GPU palette changed original UV/colour/material bits");
        require(compact.index_bytes().size()==mesh.indices.size()*(compact.narrow_indices?2U:4U),"compaction changed draw count");
        for (std::size_t i=0;i<mesh.indices.size();++i) {
            const auto index=compact.narrow_indices?static_cast<std::uint32_t>(compact.indices16[i]):compact.indices32[i];
            const auto decoded=graphics::decode_tile_dictionary_vertex(compact.dictionary,index);
            require(std::memcmp(&decoded,&mesh.vertices[mesh.indices[i]],sizeof(decoded))==0,"compaction changed ordered vertex bits");
            require(compact.surface_tags.at(index)==tags[mesh.indices[i]],"compaction changed surface-tag seam");
            require(compact.dictionary.surface_tags_packed &&
                (compact.dictionary.vertices[index].attribute>>24U)==tags[mesh.indices[i]],
                "GPU vertex lost packed surface tag");
        }
        require(compact.gpu_surface_tags().empty(),"packed tile retained a redundant GPU tag stream");
    };
    const auto compact=graphics::compact_tile_mesh(mesh,tags);verify(compact);
    require(compact.dictionary.vertices.size()<mesh.vertices.size()/2 && compact.narrow_indices,"repeated tile not compacted");
    mesh.vertices.resize(65537);tags.resize(mesh.vertices.size(),4U);mesh.indices.clear();
    for (std::uint32_t i=0;i<mesh.vertices.size();++i) {
        mesh.vertices[i]={};mesh.vertices[i].position[0]=static_cast<float>(i);mesh.indices.push_back(i);
    }
    const auto wide=graphics::compact_tile_mesh(mesh,tags);verify(wide);
    require(!wide.narrow_indices && wide.indices32.back()==65536U,"large tile lost 32-bit index fallback");
    mesh.vertices.pop_back();mesh.indices.pop_back();tags.pop_back();
    const auto boundary=graphics::compact_tile_mesh(mesh,tags);verify(boundary);
    require(boundary.narrow_indices && boundary.indices16.back()==65535U,"16-bit boundary index clipped");
    mesh.indices.push_back(65536U);
    bool rejected=false;
    try { (void)graphics::compact_tile_mesh(mesh,tags); } catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"out-of-range compaction index accepted");
    require(graphics::compact_tile_mesh({},{}).bytes()==0U,"empty compaction changed");
    auto invalid=graphics::build_tile_vertex_dictionary(std::span(mesh.vertices).first(1));
    invalid.vertices[0].attribute=0x01000000U;
    require(!graphics::pack_tile_surface_tags(invalid,std::span(tags).first(1)) &&
        invalid.vertices[0].attribute==0x01000000U,"out-of-range packed attribute silently truncated");
}
using Triangle = std::array<std::uint32_t,36>;
using Triangles = std::map<Triangle,std::size_t>;
void append_triangles(Triangles& result, const graphics::RoadRenderMesh& mesh) {
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        Triangle key{};
        for (std::size_t corner=0;corner<3;++corner) {
            const auto& vertex=mesh.vertices.at(mesh.indices.at(i+corner));
            auto offset=corner*12;
            for (auto x:vertex.position) key[offset++]=std::bit_cast<std::uint32_t>(x);
            for (auto x:vertex.color) key[offset++]=std::bit_cast<std::uint32_t>(x);
            for (auto x:vertex.road_coordinates) key[offset++]=std::bit_cast<std::uint32_t>(x);
            key[offset++]=vertex.road_profile; key[offset++]=vertex.road_flags; key[offset++]=vertex.asset_material;
        }
        ++result[key];
    }
}
std::shared_ptr<const graphics::BuildingBaseScene> drain(graphics::AsyncBuildingBase& worker) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    std::shared_ptr<const graphics::BuildingBaseScene> result;
    while (worker.busy()) {
        if (auto output=worker.poll()) {
            require(output->error.empty(),output->error.c_str());
            require(bool(output->scene),"current output lacks scene");
            result=std::move(output->scene);
        }
        require(std::chrono::steady_clock::now()<deadline,"base worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return result;
}
void geometry_equal(const graphics::BuildingBaseScene& scene, const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& root,
    const terrain::TerrainHeightfield& terrain, std::uint64_t tick) {
    graphics::RoadRenderMesh base;
    graphics::GrowableBuildingMeshMetrics metrics;
    std::string error;
    require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,tick,base,&metrics,
        &error,{true,0,0,260},graphics::GrowableMeshLayer::CompactBase),error.c_str());
    Triangles expected,actual;
    append_triangles(expected,base);
    std::set<building::BuildingId> ids;
    for (const auto& tile:scene.tiles) {
        const auto geometry=tile->decoded_geometry();
        append_triangles(actual,geometry);
        require(tile->surface_tags.size()==geometry.vertices.size(),"missing worker surface tags");
        require(tile->bounds.count==geometry.indices.size(),"invalid worker draw range");
        for (const auto& vertex:geometry.vertices) for (unsigned axis=0;axis<3;++axis)
            require(vertex.position[axis]>=tile->bounds.minimum[axis]&&
                vertex.position[axis]<=tile->bounds.maximum[axis],"tile culling clips crossing geometry");
        for (auto id:tile->metrics.rendered_building_ids)
            require(ids.insert(id).second,"building duplicated across tile boundary");
    }
    require(actual==expected,"tile scene differs from complete CompactBase geometry/materials");
    require(scene.metrics.authored_buildings==metrics.authored_buildings,"aggregate body count differs");
    require(scene.metrics.body_vertices==metrics.body_vertices,"aggregate body vertex count differs");
    require(ids.size()==metrics.rendered_building_ids.size(),"tile scene dropped building identity");
}
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--benchmark-catalog") {
        benchmark_catalog_copy();return 0;
    }
    verify_building_package();
    verify_construction_groups();
    verify_dictionary_growth();
    verify_local_lamp_tiles();
    try {
        verify_memory_storage();
        verify_shared_lookup_snapshots();
        verify_actor_welding();
        verify_production_actor_welding();
        verify_tile_compaction();
        const std::string crc_fixture="123456789";
        require(graphics::geometry_checksum(std::as_bytes(std::span(crc_fixture)))==0x6C40DF5F0B497347ULL,
            "geometry CRC64 known vector mismatch");
        std::array<std::byte,513> crc_bytes{};
        std::uint32_t random_state=0xC3A59687U;
        for(auto& byte:crc_bytes) {random_state^=random_state<<13;random_state^=random_state>>17;
            random_state^=random_state<<5;byte=static_cast<std::byte>(random_state&255U);}
        for(std::size_t offset=0;offset<8;++offset)for(std::size_t n=0;n<500;++n) {
            const auto bytes=std::span(crc_bytes).subspan(offset,n);std::uint64_t reference=0;
            for(const auto byte:bytes) {
                reference^=static_cast<std::uint64_t>(std::to_integer<unsigned char>(byte))<<56U;
                for(unsigned bit=0;bit<8;++bit)reference=(reference<<1U)^((reference>>63U)?0x42F0E1EBA9EA3693ULL:0ULL);
            }
            require(graphics::geometry_checksum(bytes)==reference,"sliced CRC differs from independent bitwise reference");
        }

        // Compression is a storage change, including exact float bit patterns,
        // index order and material tags. It must not become another LOD.
        graphics::BuildingBaseTile packed;
        packed.mesh.vertices.resize(4096);
        for(std::size_t i=0;i<packed.mesh.vertices.size();++i) {
            auto& v=packed.mesh.vertices[i];v.position[0]=static_cast<float>(i%17);
            v.position[1]=std::bit_cast<float>(std::uint32_t{0x80000000U});
            v.color[0]=.123456789F;v.road_profile=0xA1234567U;v.asset_material=0x87654321U;
            v.authored_texture_id=2000U+static_cast<std::uint32_t>(i%3);
            packed.mesh.indices.push_back(static_cast<std::uint32_t>(i));
            packed.mesh.structural_values.push_back(static_cast<std::uint8_t>(i%251));
        }
        packed.surface_tags=packed.mesh.structural_values;packed.revision=123;
        const auto original=packed.mesh;
        const auto dictionary=graphics::build_tile_vertex_dictionary(original.vertices);
        require(dictionary.bytes()<original.vertices.size()*sizeof(graphics::RoadRenderVertex),
            "repeated tile attributes were not shared");
        for(std::size_t i=0;i<original.vertices.size();++i) {
            const auto decoded=graphics::decode_tile_dictionary_vertex(dictionary,i);
            require(std::memcmp(&decoded,&original.vertices[i],sizeof(decoded))==0,
                "GPU dictionary changed original float/material bits or vertex order");
        }
        auto seams=original.vertices;
        seams[1]=seams[0];seams[1].color[0]=std::bit_cast<float>(std::uint32_t{0x80000000U});
        seams[2]=seams[0];seams[2].road_coordinates[0]=std::bit_cast<float>(std::uint32_t{0x7FC00042U});
        seams[3]=seams[0];seams[3].asset_material^=1U;
        seams[4]=seams[0];seams[4].authored_texture_id^=1U;
        const auto seam_dictionary=graphics::build_tile_vertex_dictionary(seams);
        require(seam_dictionary.vertices[0].attribute!=seam_dictionary.vertices[1].attribute &&
            seam_dictionary.vertices[0].attribute!=seam_dictionary.vertices[2].attribute &&
            seam_dictionary.vertices[0].attribute!=seam_dictionary.vertices[3].attribute &&
            seam_dictionary.vertices[0].attribute!=seam_dictionary.vertices[4].attribute,
            "GPU dictionary merged distinct material or bit-pattern seams");
        for(std::size_t i=0;i<5;++i) {
            const auto decoded=graphics::decode_tile_dictionary_vertex(seam_dictionary,i);
            require(std::memcmp(&decoded,&seams[i],sizeof(decoded))==0,"dictionary seam changed");
        }
        require(graphics::build_tile_vertex_dictionary({}).vertices.empty(),"empty GPU dictionary changed");
#if defined(_WIN32)
        auto detached=packed;
        auto detached_bytes=detached.detach_compression_input();
        require(!detached_bytes.empty() && detached.mesh.vertices.capacity()==0 && detached.mesh.indices.capacity()==0,
            "detached compressor retained original geometry allocations");
        require(detached.compress_detached_geometry(std::move(detached_bytes)),"detached compression failed");
        const auto detached_mesh=detached.decoded_geometry();
        require(detached_mesh.indices==original.indices && detached_mesh.structural_values==original.structural_values &&
            detached_mesh.vertices.size()==original.vertices.size() &&
            std::memcmp(detached_mesh.vertices.data(),original.vertices.data(),original.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,
            "detached compression changed source bytes");
        graphics::BuildingBaseTile noisy;noisy.mesh.vertices.resize(4096);
        std::uint32_t noise_state=0xAC183579U;
        for(auto& byte:std::as_writable_bytes(std::span(noisy.mesh.vertices))) {
            noise_state^=noise_state<<13;noise_state^=noise_state>>17;noise_state^=noise_state<<5;
            byte=static_cast<std::byte>(noise_state&255U);
        }
        const auto noisy_original=noisy.mesh;auto noisy_raw=noisy.detach_compression_input();
        const bool noise_compressed=noisy.compress_detached_geometry(std::move(noisy_raw));
        const auto noisy_restored=noisy.decoded_geometry();
        require(noisy_restored.vertices.size()==noisy_original.vertices.size() &&
            std::memcmp(noisy_restored.vertices.data(),noisy_original.vertices.data(),noisy_original.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,
            "incompressible fallback lost detached source bytes");
        require(noise_compressed || !noisy.mesh.vertices.empty(),"incompressible fallback left an unpublished empty tile");
#endif
        const bool compressed=packed.compress_geometry();
#if defined(_WIN32)
        require(compressed,"large redundant geometry did not compress");
        require(packed.cpu_geometry_bytes()<packed.source_geometry_capacity_bytes/2,
            "compressed cache retained the full vertex allocation");
#else
        require(!compressed,"unsupported platform created a compressed cache");
#endif
        for(unsigned pass=0;pass<2;++pass) {
            const auto decoded=packed.decoded_geometry();
            require(decoded.indices==original.indices&&decoded.structural_values==original.structural_values,
                "compression changed triangle order or structural values");
            require(decoded.vertices.size()==original.vertices.size()&&
                std::memcmp(decoded.vertices.data(),original.vertices.data(),decoded.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,
                "compression changed exact vertex/material bytes");
        }
        require(packed.index_count()==original.indices.size()&&packed.revision==123&&
            packed.surface_tags==original.structural_values,"compression changed persistent tile identity or tags");
        if(compressed) {
            packed.geometry_checksum^=1;bool rejected=false;
            try{(void)packed.decoded_geometry();}catch(const std::runtime_error&){rejected=true;}
            require(rejected,"corrupted geometry was accepted");
        }
        graphics::BuildingBaseTile empty;
        require(!empty.compress_geometry()&&empty.index_count()==0,"empty tile/tombstone changed");
        assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
        verify_catalog_snapshots(catalog);
        const auto root=std::filesystem::current_path()/"bin/assets";
        building::ParcelBuildingConfig config;
        config.chunk_world_size=16; config.minimum_area=20; config.minimum_frontage=4;
        config.maximum_frontage=16; config.usable_depth=10; config.update_period=1;
        config.maximum_parcel_evaluations=8; config.maximum_building_evaluations=8;
        config.construction_duration_low=32;
        building::ParcelBuildingSystem system(3,config); system.set_growable_asset_catalog(&catalog);
        std::vector<building::ParcelFormationInput> formation(3,
            {1U,1.0,1U,.95,0.0,building::BuildingUse::Residential,1.0});
        (void)system.rebuild_dirty(formation);
        std::vector<building::ParcelDevelopmentInput> inputs(3);
        for (auto& input:inputs) {
            input.demand[0]=1;input.land_value=.2;input.accessibility=.2;
            input.civic_quality=.5;input.freight_accessibility=.5;input.municipality_condition=.5;
        }
        for (std::uint64_t tick=0;tick<720;++tick) (void)system.tick(tick,inputs,true);
        auto initial=system.capture_persistent_state();
        require(initial.parcels.size()==3&&initial.buildings.size()==3,"fixture lacks three buildings");
        const std::array<double,3> positions{-128.0,0.0,128.0};
        for (std::size_t i=0;i<3;++i) {
            initial.parcels[i].footprint.center_x=positions[i];initial.parcels[i].footprint.center_z=16;
        }
        std::string error;
        auto restore=[&](auto state) {
            state.metrics.state_hash=0;
            require(system.restore_persistent_state(state,&error),error.c_str());
            system.set_growable_asset_catalog(&catalog);
        };
        restore(initial);
        terrain::TerrainConfig terrain_config;terrain_config.fixture=terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        // A binding alone is not published GPU geometry. While the initial
        // async body batch is pending every completed building needs an opaque
        // fallback; only confirmed IDs may remove those temporary envelopes.
        const auto fallback_catalog=graphics::BuildingAssetCatalog::make_procedural_generalized();
        const std::vector<building::BuildingId> unpublished;
        graphics::ParcelBuildingProjectionMetrics provisional_metrics;
        const auto provisional=graphics::project_parcel_buildings(system,fallback_catalog,720,
            &provisional_metrics,&terrain,&unpublished);
        require(provisional_metrics.visual_buildings==3U && provisional_metrics.authored_buildings==0U,
            "pending authored bindings hid completed loading envelopes");
        std::vector<building::BuildingId> published;
        for(const auto& entity:system.buildings())published.push_back(entity.id);
        graphics::ParcelBuildingProjectionMetrics published_metrics;
        (void)graphics::project_parcel_buildings(system,fallback_catalog,720,&published_metrics,&terrain,&published);
        require(published_metrics.visual_buildings==0U && published_metrics.authored_buildings==3U,
            "confirmed body publication did not retire loading envelopes");
        graphics::AsyncBuildingBase worker;
        worker.request(system,catalog,root,terrain,720,1);
        auto first=drain(worker);
        require(first&&first->tiles.size()==3&&first->rebuilt_tiles==3,"initial tiles missing");
        geometry_equal(*first,system,catalog,root,terrain,720);
        {
            // Monthly tenant changes must identify only the owning body tile,
            // so publishing it invalidates that tile's two optional LODs only.
            auto tenant_city=system;
            graphics::AsyncBuildingBase tenant_worker;
            tenant_worker.request(tenant_city,catalog,root,terrain,720,1);
            const auto before_tenant=drain(tenant_worker);
            require(tenant_city.set_tenant_appearance(initial.buildings[0].id,
                building::TenantAppearance::Retail),"tenant appearance did not change");
            tenant_worker.request(tenant_city,catalog,root,terrain,720,1);
            const auto after_tenant=drain(tenant_worker);
            require(before_tenant && after_tenant && after_tenant->rebuilt_tiles==1 &&
                after_tenant->reused_tiles==2,"tenant change invalidated unrelated body tiles");
            std::size_t retained=0;
            for(const auto& tile:after_tenant->tiles)
                retained+=std::find(before_tenant->tiles.begin(),before_tenant->tiles.end(),tile)!=
                    before_tenant->tiles.end() ? 1U : 0U;
            require(retained==2,"tenant change discarded unrelated immutable tile geometry");
            std::size_t changed_content=0;
            for(const auto& tile:after_tenant->tiles) {
                const auto previous=std::find_if(before_tenant->tiles.begin(),before_tenant->tiles.end(),
                    [&](const auto& old){return old->tile.key()==tile->tile.key();});
                require(previous!=before_tenant->tiles.end() && tile->content_revision!=0,
                    "tenant tile lost its content identity");
                changed_content+=(*previous)->content_revision!=tile->content_revision ? 1U : 0U;
            }
            require(changed_content==1,"tenant content identity invalidated unrelated detail tiles");
            require(!tenant_city.set_tenant_appearance(initial.buildings[0].id,
                building::TenantAppearance::Retail),"unchanged tenant forced refresh");
        }
        graphics::AsyncBuildingBase progress_worker;
        progress_worker.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),{},true);
        const auto progress_scene=drain(progress_worker);
        std::size_t progress_count=0;
        while (const auto tile=progress_worker.poll_progress()) {
            require(std::find(progress_scene->tiles.begin(),progress_scene->tiles.end(),tile)!=progress_scene->tiles.end(),
                "progress tile did not belong to the completed immutable scene");
            ++progress_count;
        }
        require(progress_count==progress_scene->tiles.size(),"initial progress tiles were lost");
        progress_worker.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),{},true);
        (void)drain(progress_worker);
        progress_worker.invalidate();
        require(!progress_worker.poll_progress(),"invalidated request retained progress tiles");
        graphics::RoadCamera progress_camera{};
        progress_camera.center_x=12000.0; progress_camera.center_y=12000.0;
        const auto progress_view=graphics::building_base_view(progress_camera,1080);
        graphics::AsyncBuildingBase view_reference, view_prioritized;
        view_reference.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),progress_view);
        view_prioritized.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),progress_view,true);
        const auto reference_scene=drain(view_reference);
        const auto prioritized_scene=drain(view_prioritized);
        require(reference_scene->revision==prioritized_scene->revision &&
            reference_scene->content_hash==prioritized_scene->content_hash,
            "camera-priority execution changed canonical scene identity");
        const auto worker_package_path=std::filesystem::temp_directory_path()/"metroplex-building-worker-test.mpx";
        graphics::AsyncBuildingBase package_writer;
        package_writer.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),{},false,
            worker_package_path,true);
        const auto exported_scene=drain(package_writer);
        graphics::AsyncBuildingBase package_reader;
        package_reader.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,
            terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot(),{},false,
            worker_package_path,false);
        const auto imported_scene=drain(package_reader);
        require(imported_scene->package_tiles==exported_scene->tiles.size() &&
            imported_scene->content_hash==exported_scene->content_hash &&
            imported_scene->revision==exported_scene->revision,
            "building worker package changed canonical geometry or missed tiles");
        geometry_equal(*imported_scene,system,catalog,root,terrain,720);
        for(std::size_t i=0;i<imported_scene->tiles.size();++i)
            require(imported_scene->tiles[i]->content_revision==exported_scene->tiles[i]->content_revision &&
                imported_scene->tiles[i]->content_revision!=0,"package reuse lost body content identity");
        std::filesystem::remove(worker_package_path);
        graphics::AsyncBuildingBase serial_worker(false);
        serial_worker.request_shared(std::make_shared<const building::ParcelBuildingSystem>(system),catalog,root,terrain,720,1,graphics::GrowableMeshLayer::CompactBase,{},terrain.render_world_snapshot());const auto serial_first=drain(serial_worker);
        require(serial_first && serial_first->content_hash==first->content_hash && serial_first->revision==first->revision,
            "serial/overlapped base geometry or revision differs");
        geometry_equal(*serial_first,system,catalog,root,terrain,720);
        worker.request(system,catalog,root,terrain,721,1);
        auto unchanged=drain(worker);
        require(unchanged&&unchanged->rebuilt_tiles==0&&unchanged->reused_tiles==3,"unchanged city rebuilt");
        for (std::size_t i=0;i<3;++i) require(first->tiles[i]==unchanged->tiles[i],"unchanged tile copied");
        // Crossing site maturity bands must keep exact body geometry/reuse,
        // while the separately generated parcel dressing still invalidates.
        auto young=initial;
        for(auto& entity:young.buildings)entity.age_ticks=0;
        restore(young);
        const auto young_body=graphics::growable_building_body_revision(system,&terrain,721);
        // Continuous condition changes within a band must not invalidate the
        // body, while crossing a presentation band must publish new geometry.
        auto condition_state=young;
        condition_state.buildings[0].lifecycle=building::BuildingLifecycleState::Active;
        condition_state.buildings[0].condition=.9;
        restore(condition_state);
        const auto healthy_revision=graphics::growable_building_body_revision(system,&terrain,721);
        condition_state.buildings[0].condition=.6;
        restore(condition_state);
        require(graphics::growable_building_body_revision(system,&terrain,721)==healthy_revision,
            "continuous condition invalidated an unchanged band");
        condition_state.buildings[0].condition=.4;
        restore(condition_state);
        require(graphics::growable_building_body_revision(system,&terrain,721)!=healthy_revision,
            "condition band transition did not invalidate body");
        restore(young);
        graphics::ParcelDressingGroundSupport geographic_support;
        const auto young_layout=graphics::construction_layout_identity(system,geographic_support,terrain.render_content_hash());
        require(young_layout!=0,"stable layout did not support independent publication");
        geographic_support.corridors.push_back({{0,0},{10,10},4});
        require(graphics::construction_layout_identity(system,geographic_support,terrain.render_content_hash())!=young_layout,
            "road/ground support edit retained paired-publication identity");
        geographic_support={};
        const auto young_scene=graphics::growable_building_revisions(system,&terrain,721).scene;
        const auto young_lot=graphics::parcel_life_dressing_revision(*system.find(young.buildings[0].parcel),system.buildings()[0]);
        const std::array layers{graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase,
            graphics::GrowableMeshLayer::NearDetails,graphics::GrowableMeshLayer::MidDetails};
        std::array<graphics::RoadRenderMesh,4> young_meshes;
        for(std::size_t layer=0;layer<layers.size();++layer)
            require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,721,
                young_meshes[layer],nullptr,&error,{true,0,0,260},layers[layer]),error.c_str());
        for(const auto age:{256ULL,1024ULL}) {
            auto aged=young;for(auto& entity:aged.buildings)entity.age_ticks=age;
            restore(aged);
            require(graphics::construction_layout_identity(system,geographic_support,terrain.render_content_hash())==young_layout,
                "site age changed geographic publication identity");
            require(graphics::growable_building_body_revision(system,&terrain,721)==young_body,
                "site age invalidated unchanged body");
            require(graphics::growable_building_revisions(system,&terrain,721).scene!=young_scene &&
                graphics::parcel_life_dressing_revision(*system.find(aged.buildings[0].parcel),system.buildings()[0])!=young_lot,
                "site age stopped invalidating parcel dressing");
            for(std::size_t layer=0;layer<layers.size();++layer) {
                graphics::RoadRenderMesh aged_mesh;
                require(graphics::build_growable_building_mesh(system,catalog,root,&terrain,721,
                    aged_mesh,nullptr,&error,{true,0,0,260},layers[layer]),error.c_str());
                const auto& reference=young_meshes[layer];
                require(aged_mesh.indices==reference.indices && aged_mesh.structural_values==reference.structural_values &&
                    aged_mesh.vertices.size()==reference.vertices.size() &&
                    std::memcmp(aged_mesh.vertices.data(),reference.vertices.data(),reference.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,
                    "age-only update changed body/detail geometry bits");
            }
            worker.request(system,catalog,root,terrain,721,1);const auto aged_scene=drain(worker);
            require(aged_scene && aged_scene->rebuilt_tiles==0 && aged_scene->content_hash==first->content_hash,
                "site age rebuilt or changed a cached body tile");
            for(std::size_t tile=0;tile<first->tiles.size();++tile)
                require(aged_scene->tiles[tile]==first->tiles[tile],"site age copied body storage");
        }
        restore(initial);
        auto constructing=initial;
        constructing.buildings[1].lifecycle=building::BuildingLifecycleState::UnderConstruction;
        constructing.buildings[1].construction_started_tick=720;
        constructing.buildings[1].construction_duration=160;
        constructing.parcels[1].development_state=building::ParcelDevelopmentState::UnderConstruction;
        restore(constructing);
        worker.request(system,catalog,root,terrain,720,1);
        auto started=drain(worker);
        require(started&&started->rebuilt_tiles==1&&started->reused_tiles==2,"one start rebuilt unrelated tiles");
        require(started->static_revision!=first->static_revision,"start failed to update static scene identity");
        geometry_equal(*started,system,catalog,root,terrain,720);
        worker.request(system,catalog,root,terrain,760,1);
        auto progress=drain(worker);
        require(progress&&progress->rebuilt_tiles==1&&progress->static_revision==started->static_revision,
            "progress rebuilt unchanged tile or invalidated static overview");
        geometry_equal(*progress,system,catalog,root,terrain,760);
        restore(initial);worker.request(system,catalog,root,terrain,900,1);
        auto finished=drain(worker);
        require(finished&&finished->rebuilt_tiles==1&&finished->static_revision==first->static_revision,
            "completion failed to replace only its construction tile");
        geometry_equal(*finished,system,catalog,root,terrain,900);
        restore(constructing);worker.request(system,catalog,root,terrain,760,1);
        require(bool(drain(worker)),"construction fixture restore failed");
        auto moved=constructing;moved.parcels[2].footprint.center_x=256;
        restore(moved);worker.request(system,catalog,root,terrain,760,1);
        require(graphics::construction_layout_identity(system,geographic_support,terrain.render_content_hash())!=young_layout,
            "moving a parcel retained independent-publication identity");
        auto relocated=drain(worker);
        require(relocated&&relocated->removed_tiles.size()==1&&relocated->removed_tiles[0].x==1,
            "moved building left old tile resident");
        require(relocated->rebuilt_tiles==1,"move rebuilt unrelated tiles");
        geometry_equal(*relocated,system,catalog,root,terrain,760);
        // Raise the complete footprint of the negative-coordinate building.
        // Fitted footprint probes can differ from parcel probes; the edited
        // building updates while unrelated body tiles remain cached.
        for (std::int32_t x=-5;x<=-4;++x) {
            auto& page=terrain.ensure_resident({x,0});
            std::fill(page.heights.begin(),page.heights.end(),2.0F);page.edited=true;++page.version;
        }
        terrain.notify_render_content_changed();
        worker.request(system,catalog,root,terrain,760,1);
        auto raised=drain(worker);
        require(raised&&raised->rebuilt_tiles==1&&raised->reused_tiles==2,
            "terrain edit did not isolate the affected fitted grounding");
        geometry_equal(*raised,system,catalog,root,terrain,760);
        // Several queued snapshots resolve to the newest complete scene only;
        // mutating/destroying their caller-side system cannot affect the jobs.
        worker.request(system,catalog,root,terrain,780,1);
        restore(initial);worker.request(system,catalog,root,terrain,800,2);
        restore(moved);worker.request(system,catalog,root,terrain,810,3);
        system=building::ParcelBuildingSystem(0);
        auto latest=drain(worker);
        require(latest&&latest->epoch==3,"stale queued snapshot published");
        restore(moved);geometry_equal(*latest,system,catalog,root,terrain,810);
        worker.request(system,catalog,root,terrain,820,3);worker.invalidate();
        require(!drain(worker),"invalidated scene published");
        worker.request(system,catalog,root,terrain,820,3);
        auto reset=drain(worker);
        require(reset&&reset->rebuilt_tiles==3,"invalidate reused old cache generation");
        const std::weak_ptr<const graphics::BuildingBaseScene> released_scene=reset;
        const std::weak_ptr<const graphics::BuildingBaseTile> cached_tile=reset->tiles.front();
        reset.reset();
        require(released_scene.expired(),"body worker retained an unnecessary full published scene");
        require(!cached_tile.expired(),"dropping publication metadata removed needed worker cache geometry");
        // Demolition publishes a complete empty scene plus all tombstones.
        auto demolished=moved;
        for(auto& entity:demolished.buildings) entity.lifecycle=building::BuildingLifecycleState::Demolished;
        for(auto& parcel:demolished.parcels) parcel.development_state=building::ParcelDevelopmentState::Demolished;
        restore(demolished);worker.request(system,catalog,root,terrain,830,3);
        auto cleared=drain(worker);
        require(cleared&&cleared->tiles.empty()&&cleared->removed_tiles.size()==3,
            "demolition retained old geometry or omitted tombstones");
        require(cached_tile.expired(),"demolished body geometry remained pinned by publication metadata");
        require(first->metrics.authored_buildings==3&&!first->tiles[0]->decoded_geometry().indices.empty(),
            "later changes mutated previously published immutable scene");
        // Uncertified far substitution is disabled. Moving the focus must
        // reuse the exact same shell, not regenerate an identical tile.
        restore(initial);
        graphics::AsyncBuildingBase distance_worker;
        distance_worker.request(system,catalog,root,terrain,900,77);
        auto full=drain(distance_worker);
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{true,64,64,1});
        auto focused=drain(distance_worker);
        require(full&&focused&&focused->metrics.rendered_building_ids==full->metrics.rendered_building_ids,
            "distance LOD dropped authoritative building IDs");
        require(focused->metrics.body_vertices==full->metrics.body_vertices,"uncertified far bodies changed");
        for (const auto& tile:focused->tiles) if(tile->tile.x==0) {
            const auto found=std::find_if(full->tiles.begin(),full->tiles.end(),[](auto& t){return t->tile.x==0;});
            require(found!=full->tiles.end()&&*found==tile,"near base geometry changed");
        }
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{true,192,64,1});
        auto panned=drain(distance_worker);
        require(panned&&panned->metrics.rendered_building_ids==full->metrics.rendered_building_ids,
            "panning dropped building IDs");
        require(panned->rebuilt_tiles==0&&panned->reused_tiles==3,
            "panning rebuilt identical certified body shells");
        // A live camera can replace individual immutable pages by projected
        // size. Accepted building IDs and the old published scene must remain
        // valid throughout tier changes and repeated requests.
        graphics::RoadCamera lod_camera;
        lod_camera.projection=graphics::CameraProjection::Orthographic;
        lod_camera.world_height=2560;
        const auto far_view=graphics::building_base_view(lod_camera,1024);
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{},far_view);
        const auto far_scene=drain(distance_worker);
        require(far_scene && far_scene->metrics.rendered_building_ids==full->metrics.rendered_building_ids &&
            std::all_of(far_scene->tiles.begin(),far_scene->tiles.end(),[](const auto& tile){
                return tile->lod==graphics::BuildingBaseLod::Far && tile->index_count()!=0;
            }),"far page transition lost a building or failed to select far geometry");
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{},far_view);
        const auto same_far=drain(distance_worker);
        require(same_far && same_far->rebuilt_tiles==0 && same_far->reused_tiles==3,
            "unchanged projected-size demand rebuilt far pages");
        lod_camera.world_height=32768;
        const auto district_view=graphics::building_base_view(lod_camera,1024);
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{},district_view);
        const auto district_scene=drain(distance_worker);
        require(district_scene && district_scene->metrics.rendered_building_ids==full->metrics.rendered_building_ids &&
            std::all_of(district_scene->tiles.begin(),district_scene->tiles.end(),[](const auto& tile){
                return tile->lod==graphics::BuildingBaseLod::District && tile->index_count()!=0;
            }),"district page transition lost a building");
        require(std::all_of(far_scene->tiles.begin(),far_scene->tiles.end(),[](const auto& tile){
                return tile->lod==graphics::BuildingBaseLod::Far && tile->index_count()!=0;
            }),"district replacement mutated the previous published scene");
        distance_worker.request(system,catalog,root,terrain,900,77,
            graphics::GrowableMeshLayer::CompactBase,{},far_view);
        const auto returned_far=drain(distance_worker);
        require(returned_far && returned_far->metrics.rendered_building_ids==full->metrics.rendered_building_ids,
            "zooming back into a district lost a building");
        for(const auto& representation:{far_scene,district_scene,returned_far})
            for(const auto& tile:representation->tiles) {
                const auto source_tile=std::find_if(full->tiles.begin(),full->tiles.end(),
                    [&](const auto& candidate){return candidate->tile.key()==tile->tile.key();});
                require(source_tile!=full->tiles.end() && tile->content_revision!=0 &&
                    tile->content_revision==(*source_tile)->content_revision,
                    "pure body LOD switch invalidated optional detail content");
            }
        // Bounds must contain the shader-transformed geometry, including the
        // foundation's independent vertical scale and rotated roof/attachments.
        graphics::FallbackBuildingMeshAtlas atlas;
        require(graphics::build_fallback_building_mesh_atlas(
            graphics::BuildingAssetCatalog::make_procedural_generalized(),atlas),"visibility atlas build failed");
        for (const auto& prototype : atlas.prototypes) for (const auto& lod : prototype.lods) {
            graphics::MeshVisibilityRange normalized;
            normalized.minimum.fill(std::numeric_limits<float>::infinity());
            normalized.maximum.fill(-std::numeric_limits<float>::infinity());
            for (std::uint32_t i = 0; i < lod.index_count; ++i) {
                const auto& vertex = atlas.vertices[atlas.indices[lod.first_index+i]];
                for (std::size_t axis=0;axis<3;++axis) {
                    normalized.minimum[axis]=std::min(normalized.minimum[axis],vertex.position[axis]);
                    normalized.maximum[axis]=std::max(normalized.maximum[axis],vertex.position[axis]);
                }
            }
            for (const auto yaw : {0.F,.7F,1.57F,3.8F}) for (const auto scale : {.1F,1.F,3.F}) {
                graphics::BuildingGpuInstance instance;
                instance.position_x=2290;instance.position_y=42;instance.position_z=2400;
                instance.rotation=yaw;instance.scale=scale;instance.size_x=20;instance.size_y=70;instance.size_z=15;
                instance.foundation_depth=35;
                const std::array population{instance,instance,instance};
                const auto ranges=graphics::static_instance_visibility_ranges(population,normalized,2);
                require(ranges.size()==2&&ranges[0].first==0&&ranges[0].count==2&&
                    ranges[1].first==2&&ranges[1].count==1,"visibility ranges lost or reordered instances");
                for(std::uint32_t i=0;i<lod.index_count;++i) {
                    const auto& v=atlas.vertices[atlas.indices[lod.first_index+i]];
                    const auto x=v.position[0]*instance.size_x*scale,z=v.position[2]*instance.size_z*scale;
                    const auto y=v.position[1]*(v.surface==5U?instance.foundation_depth:instance.size_y*scale);
                    const std::array<float,3> point{instance.position_x+x*std::cos(yaw)-z*std::sin(yaw),
                        instance.position_y+y,instance.position_z+x*std::sin(yaw)+z*std::cos(yaw)};
                    for(std::size_t axis=0;axis<3;++axis)require(point[axis]>=ranges[0].minimum[axis]&&
                        point[axis]<=ranges[0].maximum[axis],"instance culling bounds lost transformed geometry");
                }
            }
        }
        std::cout<<"incremental building base geometry, reuse, terrain, deletion and async tests passed\n";
        return 0;
    } catch(const std::exception& exception) {std::cerr<<exception.what()<<'\n';return 1;}
}
