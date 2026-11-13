#include "engine/graphics/asset_preview.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/regional_transport_render.h"
#include "engine/assets/grocery_hybrid_materials.h"
#include "engine/graphics/tile_mesh_compaction.h"
#include "engine/graphics/staged_building_geometry.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using namespace metroplex;
void require(bool value,const std::string& message) {
    if(!value) throw std::runtime_error(message);
}
struct TemporaryDirectory {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("metroplex-texture-transport-"+std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryDirectory() { std::filesystem::create_directories(path/"textures/buildings"); }
    ~TemporaryDirectory() { std::error_code ignored;std::filesystem::remove_all(path,ignored); }
};
assets::AssetDocument document(std::uint64_t texture,bool photograph=false) {
    assets::AssetDocument result;
    result.id=assets::make_test_asset_uuid(71);result.name="stable material transport";
    result.materials.push_back({photograph?"Commercial photograph: fixture":"Facade",
        "t"+std::to_string(texture),.17F,.63F,.2F});
    result.materials[0].alpha_mode=assets::AssetAlphaMode::Mask;
    result.materials[0].alpha_cutoff=.42F;result.materials[0].double_sided=true;
    assets::AssetObject object;
    object.id=1;object.name="fixture";object.kind=assets::AssetObjectKind::Box;
    object.dimensions={4,6,8};object.position={0,3,0};result.objects.push_back(object);
    return result;
}
void write_manifest(const std::filesystem::path& root,bool reversed,bool dense=false) {
    std::ofstream manifest(root/"textures/buildings/textures.manifest");
    const auto write=[&](std::uint64_t id) {
        auto name="t"+std::to_string(id);
        if(id==assets::grocery_hybrid::produce_encoded_texture)name=assets::grocery_hybrid::produce_texture;
        if(id==assets::grocery_hybrid::interior_encoded_texture)name=assets::grocery_hybrid::interior_texture;
        manifest<<"texture|"<<id<<'|'<<name<<"|wall.png|BaseColor|test|generated|project\n";
    };
    if(dense) {
        for(unsigned n=1;n<=2000;++n)write(reversed?2001-n:n);
        write(graphics::authored_texture_id_mask);write(std::uint64_t{graphics::authored_texture_id_mask}+1U);
        return;
    }
    // Exercise every boundary/family below without parsing 2002 entries for
    // every individual mesh. The dense registry is still checked separately.
    constexpr std::array<std::uint64_t,16> ids{1,126,127,128,143,144,145,146,
        176,177,183,255,256,2000,graphics::authored_texture_id_mask,std::uint64_t{graphics::authored_texture_id_mask}+1U};
    for(std::size_t n=0;n<ids.size();++n)write(ids[reversed?ids.size()-1U-n:n]);
}
graphics::RoadRenderMesh build(const std::filesystem::path& root,const assets::AssetDocument& doc) {
    graphics::RoadRenderMesh result;std::string error;
    require(graphics::build_asset_preview_mesh(root,doc,result,&error),error);
    require(!result.vertices.empty(),"empty material transport fixture");return result;
}
void check_mesh(const graphics::RoadRenderMesh& mesh,std::uint32_t id,bool legacyPhoto=false) {
    for(const auto& vertex:mesh.vertices) {
        require(graphics::authored_texture_index(vertex)==id,"stable manifest ID changed");
        require((vertex.asset_material&3U)==3U && ((vertex.asset_material>>8U)&255U)==107U,
            "texture identity overwrote alpha, sidedness or cutoff");
        require((vertex.road_flags&0x00ffffffU)==(43U|(161U<<8U)|(51U<<16U)),
            "texture identity overwrote physical material response");
        if(id<=127U || legacyPhoto)
            require(vertex.authored_texture_id==0U,"legacy packed material bytes changed");
        else require(vertex.authored_texture_id==id && (vertex.road_flags&0x7f000000U)==0U,
            "extended identity aliases a legacy texture family");
    }
}
}

int main(int argc,char** argv) try {
    using namespace metroplex;
    if(argc>2) {std::cerr<<"expected one case name\n";return 1;}
    TemporaryDirectory temporary;
    std::ofstream(temporary.path/"textures/buildings/wall.png")<<"fixture source";
    bool matched=argc==1,failed=false;
    const auto run=[&](std::string_view name,const auto& test) {
        if(argc==2 && name!=argv[1])return;
        matched=true;
        try {
            write_manifest(temporary.path,false);
            test();
            std::cout<<name<<" passed\n";
        } catch(const std::exception& error) {
            std::cerr<<name<<": "<<error.what()<<'\n';
            failed=true;
        }
    };
    run("preview-batch",[&] {
        const auto doc=document(2000);
        {
            graphics::AssetPreviewTextureScope batch;
            check_mesh(build(temporary.path,doc),2000);
            // An already validated batch still checks that the selected file exists.
            std::filesystem::remove(temporary.path/"textures/buildings/wall.png");
            graphics::RoadRenderMesh missing; std::string error;
            require(!graphics::build_asset_preview_mesh(temporary.path,doc,missing,&error) &&
                error.find("missing texture")!=std::string::npos,"batch accepted a removed texture");
            std::ofstream(temporary.path/"textures/buildings/wall.png")<<"fixture source";
            {
                std::ofstream manifest(temporary.path/"textures/buildings/textures.manifest");
                manifest<<"texture|256|t2000|wall.png|BaseColor|test|generated|project\n";
            }
            {
                graphics::AssetPreviewTextureScope nested;
                check_mesh(build(temporary.path,doc),256);
            }
            check_mesh(build(temporary.path,doc),2000);
        }
        // Each new batch and ordinary editor previews observe the current manifest.
        check_mesh(build(temporary.path,doc),256);
        graphics::AssetPreviewTextureScope next_batch;
        check_mesh(build(temporary.path,doc),256);
    });
    run("building-metadata",[&] {
        using M=graphics::AuthoredBuildingMaterial;
        constexpr std::array<std::pair<std::string_view,M>,20> mapping{{
            {"[pg:wall-plaster]",M::Plaster},{"[pg:wall-siding]",M::Siding},
            {"[pg:wall-tile]",M::Tile},{"[pg:wall-concrete]",M::Concrete},
            {"[pg:wall-wood]",M::Wood},{"[pg:trim]",M::Trim},
            {"[pg:window-glass]",M::WindowGlass},{"[pg:shop-glass]",M::ShopGlass},
            {"[pg:door]",M::Trim},{"[pg:roof-tile]",M::RoofTile},
            {"[pg:roof-metal]",M::Roof},{"[pg:roof-slate]",M::Roof},
            {"[pg:roof-flat]",M::Roof},{"[pg:metal]",M::Metal},
            {"[pg:sign]",M::Sign},{"[pg:fabric]",M::Trim},
            {"[pg:emissive]",M::Sign},{"[pg:ground]",M::Ground},
            {"[pg:vegetation]",M::Vegetation},{"[pg:boards]",M::Boards}}};
        for (const auto& [tag,expected]:mapping) {
            auto tagged=document(2000);tagged.materials[0].name=std::string(tag)+" fixture";
            const auto mesh=build(temporary.path,tagged);
            for(const auto& vertex:mesh.vertices) {
                const auto word=graphics::pack_authored_building_metadata(vertex.authored_texture_id,3U,
                    graphics::authored_building_material(vertex.authored_texture_id),61U);
                require(graphics::authored_building_material(word)==expected &&
                    graphics::authored_building_band(word)==3U && graphics::authored_building_seed(word)==61U &&
                    (word&graphics::authored_texture_id_mask)==2000U,
                    "material class, band, seed or texture ID changed");
            }
        }
        graphics::RoadRenderVertex legacy{};
        legacy.road_flags=16U<<24U;
        legacy.authored_texture_id=graphics::pack_authored_building_metadata(0U,2U,M::Concrete,63U);
        require(graphics::authored_texture_index(legacy)==16U,"metadata disabled legacy texture decoding");
    });
    run("transport",[&] {
    std::vector<graphics::RoadRenderMesh> originals;
    constexpr std::array<std::uint32_t,9> ids{1,126,127,177,183,255,256,2000,graphics::authored_texture_id_mask};
    for(const auto id:ids) {
        auto mesh=build(temporary.path,document(id));check_mesh(mesh,id);originals.push_back(mesh);
        graphics::transform_asset_preview_mesh(mesh,50,4,-20,.7);
        check_mesh(mesh,id);
        std::vector<std::uint8_t> tags(mesh.vertices.size(),254U);
        const auto compact=graphics::compact_tile_mesh(mesh,tags);
        for(std::size_t n=0;n<compact.dictionary.attributes.size();++n)
            require(graphics::decode_packed_tile_attribute(compact.attribute_words,n)==
                compact.dictionary.attributes[n],"GPU dictionary dropped stable texture ID");
        for(std::size_t n=0;n<compact.dictionary.vertices.size();++n)
            require(graphics::authored_texture_index(graphics::decode_tile_dictionary_vertex(
                compact.dictionary,n))==id,"compacted vertex changed stable texture ID");
        graphics::flatten_optional_props(mesh);check_mesh(mesh,id);
    }
    {
        graphics::RoadRenderMesh seams;
        auto vertex=originals.back().vertices.front();
        for(const auto id:{256U,2000U,256U}) {
            vertex.authored_texture_id=id;seams.vertices.push_back(vertex);
        }
        seams.indices={0,1,2};
        const std::array<std::uint8_t,3> tags{254,254,254};
        const auto compact=graphics::compact_tile_mesh(seams,tags);
        require(compact.dictionary.vertices.size()==2U,
            "welding merged different material identities at coincident vertices");
        require(graphics::authored_texture_index(graphics::decode_tile_dictionary_vertex(
            compact.dictionary,compact.indices16[0]))==256U &&
            graphics::authored_texture_index(graphics::decode_tile_dictionary_vertex(
            compact.dictionary,compact.indices16[1]))==2000U,
            "material seam changed after GPU palette compaction");
    }
    write_manifest(temporary.path,true);
    for(std::size_t n=0;n<ids.size();++n) {
        const auto reordered=build(temporary.path,document(ids[n]));
        require(reordered.indices==originals[n].indices && reordered.vertices.size()==originals[n].vertices.size() &&
            std::memcmp(reordered.vertices.data(),originals[n].vertices.data(),
                reordered.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,
            "manifest row order changed material identity/mesh");
    }
    for(const bool reversed:{false,true}) {
        write_manifest(temporary.path,reversed,true);
        const auto dense=build(temporary.path,document(2000));
        check_mesh(dense,2000);
    }
    });
    run("legacy",[&] {
    const auto check_legacy_families=[&] {
        for(const auto id:{128U,143U,146U,176U}) {
            // Accepted commercial mask families keep their original packed
            // bytes; generic surfaces cannot reuse those reserved meanings.
            check_mesh(build(temporary.path,document(id,true)),id,true);
            graphics::RoadRenderMesh rejected;std::string error;
            require(!graphics::build_asset_preview_mesh(temporary.path,document(id),rejected,&error) &&
                error.find("legacy building photographic material contract")!=std::string::npos,
                "reserved legacy texture accepted an unrelated material family");
        }
        auto repeating=document(176);
        repeating.materials[0].name="Commercial repeating texture: fixture";
        repeating.materials[0].alpha_mode=assets::AssetAlphaMode::Opaque;
        const auto opaque=build(temporary.path,repeating);
        require(graphics::authored_texture_index(opaque.vertices.front())==176U &&
            opaque.vertices.front().authored_texture_id==0U,
            "legacy opaque repeating family changed its packed identity");
        repeating.materials[0].alpha_mode=assets::AssetAlphaMode::Mask;
        graphics::RoadRenderMesh rejected;std::string error;
        require(!graphics::build_asset_preview_mesh(temporary.path,repeating,rejected,&error) &&
            error.find("legacy building photographic material contract")!=std::string::npos,
            "legacy repeating family accepted an unsupported alpha mode");
    };
        check_legacy_families();
        write_manifest(temporary.path,true);
        check_legacy_families();
    });
    run("grocery",[&] {
    // 144/145 are reserved photographic contracts, never generic surfaces.
    // Widening transport must not make invalid legacy materials renderable.
    for(const auto id:{144U,145U}) {
        auto reserved=document(id);
        reserved.materials[0]=id==144U ? assets::grocery_hybrid::produce_material(0) :
            assets::grocery_hybrid::interior_material(false);
        const auto valid=build(temporary.path,reserved);
        for(const auto& vertex:valid.vertices)
            require(graphics::authored_texture_index(vertex)==id && vertex.authored_texture_id==0U,
                "reserved grocery texture lost its legacy material route");
        for(unsigned violation=0;violation<4;++violation) {
            auto invalid=reserved;
            if(violation==0)invalid.materials[0].alpha_mode=assets::AssetAlphaMode::Mask;
            if(violation==1)invalid.materials[0].name="Unrecognized grocery family";
            if(violation==2)invalid.materials[0].base_color[3]=.5F;
            if(violation==3)invalid.materials[0].name="Commercial photograph: unrelated family";
            graphics::RoadRenderMesh rejected;std::string error;
            require(!graphics::build_asset_preview_mesh(temporary.path,invalid,rejected,&error) &&
                error.find("grocery photographic material contract")!=std::string::npos,
                "generic transport bypassed reserved grocery material validation");
        }
    }
    });
    run("persistence",[&] {
    auto persisted=document(2000);std::string error;
    require(assets::save_document(temporary.path/"fixture.asset",persisted,&error),error);
    assets::AssetDocument restored;
    require(assets::load_document(temporary.path/"fixture.asset",restored,&error),error);
    require(assets::deterministic_hash(restored)==assets::deterministic_hash(persisted),
        "render transport changed persisted asset schema");
    check_mesh(build(temporary.path,restored),2000);
    // Triangle primitive path must carry the same field as quad primitives.
    auto cylinder=document(2000);cylinder.objects.front().kind=assets::AssetObjectKind::Cylinder;
    check_mesh(build(temporary.path,cylinder),2000);
    // OBJ import is a separate production path from the procedural object builder.
    std::filesystem::create_directories(temporary.path/"models");
    std::ofstream(temporary.path/"models/fixture.obj")<<"v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    auto imported=document(2000);imported.objects.clear();imported.mesh_path="models/fixture.obj";
    check_mesh(build(temporary.path,imported),2000);
    graphics::RoadRenderMesh rejected;
    require(!graphics::build_asset_preview_mesh(temporary.path,document(std::uint64_t{graphics::authored_texture_id_mask}+1U),
        rejected,&error) && error.find("20-bit")!=std::string::npos,
        "out-of-range manifest ID silently truncated into metadata");
    });
    run("regional-terminal-finishes",[] {
        using Kind=transport::RegionalTransportKind;
        for(const auto kind:{Kind::CargoPort,Kind::RegionalAirport}) {
            graphics::RoadRenderMesh mesh;
            graphics::regional_transport_art::Builder builder{mesh,{100,0,200},.7};
            graphics::regional_transport_art::facility(builder,kind);
            const auto tags=graphics::authored_surface_tags(mesh);
            bool asphalt=false, concrete=false, metal=false, glazing=false, scaled_uv=false;
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& vertex=mesh.vertices[i];
                const auto texture=graphics::authored_texture_index(vertex);
                const bool pane=graphics::authored_building_material(vertex.authored_texture_id)==
                    graphics::AuthoredBuildingMaterial::WindowGlass;
                require(texture!=0U,"terminal surface has no texture");
                require(tags[i]==254U && ((vertex.road_flags&0x80000000U)!=0U ||
                    graphics::is_building_surface_texture(texture)),
                    "terminal material bypasses the authored shader");
                asphalt|=texture==1374U;
                concrete|=texture==1371U || texture==1372U;
                metal|=texture==1390U || texture==1378U;
                glazing|=pane && (vertex.road_flags&255U)>64U;
                scaled_uv|=texture==1374U && std::abs(vertex.road_coordinates[1])>8.0F;
            }
            require(asphalt && concrete && metal && glazing && scaled_uv,
                "regional facility lost a finish or metre-scaled UVs");
            if(kind==Kind::CargoPort)for(std::uint32_t id=1424U;id<=1427U;++id)
                require(std::any_of(mesh.vertices.begin(),mesh.vertices.end(),[id](const auto& vertex){
                    return graphics::authored_texture_index(vertex)==id;
                }),"container yard lost a paint texture");
        }
    });
    run("surface-textures-preserve-material", [&] {
        auto doc = document(1U);
        doc.materials[0].name = "Architectural clear glazing";
        doc.materials[0].texture.clear();
        doc.materials[0].alpha_mode = assets::AssetAlphaMode::Opaque;
        const auto mesh = build(temporary.path,doc);
        for (const auto& vertex : mesh.vertices) {
            require(graphics::authored_texture_index(vertex)==graphics::surface_glass &&
                graphics::is_authored_clear_glazing(254U,vertex.road_profile,vertex.asset_material),
                "image assignment must preserve clear-glass routing");
        }
        using Kind=transport::RegionalTransportKind;
        using Style=transport::BusStopStyle;
        for (const auto [kind,style] : {
            std::pair{Kind::BusStop,Style::Pole}, std::pair{Kind::BusStop,Style::Shelter},
            std::pair{Kind::BusStop,Style::LegacyShelter}, std::pair{Kind::Harbor,Style::Pole},
            std::pair{Kind::Airfield,Style::Pole}}) {
            graphics::RoadRenderMesh facility;
            graphics::regional_transport_art::Builder builder{facility,{0,0,0},0};
            graphics::regional_transport_art::facility(builder,kind,style);
            require(!facility.indices.empty(),"missing regional facility");
            for (const auto index : facility.indices)
                require(graphics::has_building_surface_image(facility.vertices.at(index)),
                    "regional facility has an image-free face");
        }
    });
    if(!matched) {std::cerr<<"unknown authored texture transport case\n";return 1;}
    return failed?1:0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';return 1;
}
