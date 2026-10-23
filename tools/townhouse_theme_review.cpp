// Production mesh export and house-local semantic palette regression.
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace metroplex;
static void check(bool ok,const char* message) { if(!ok)throw std::runtime_error(message); }
int main(int argc,char** argv) try {
    check(argc==2 || argc==3,"usage: townhouse_theme_review asset_root [output_directory]");
    const auto builtins=assets::make_builtin_growable_buildings(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    const auto& source=builtins.at(44).document;
    check(source.name=="Two Tone Townhouse" && source.appearances.size()==12,"six themes with two paint batches");
    assets::GrowableBuildingCatalog catalog; catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    std::string error;
    check(assets::validate(source,&error),error.c_str());
    std::vector<std::byte> bytes;
    check(assets::encode_runtime(source,builtins.at(44).revision,bytes,&error),error.c_str());
    assets::AssetDocument loaded; assets::AssetRevision revision;
    check(assets::decode_runtime(bytes,loaded,revision,&error),error.c_str());
    auto reordered=loaded; std::reverse(reordered.appearances.begin(),reordered.appearances.end());
    std::set<std::string> selected;
    for(std::uint64_t seed=0;seed<2048;++seed) {
        const auto a=assets::resolve_asset_appearance(source,seed);
        const auto b=assets::resolve_asset_appearance(loaded,seed);
        const auto c=assets::resolve_asset_appearance(reordered,seed);
        check(a.id==b.id && a.id==c.id,"stable selection after load/reorder");
        check(assets::deterministic_hash(a.document)==assets::deterministic_hash(b.document),"material roundtrip");
        selected.insert(a.id);
    }
    check(selected.size()==12,"all six themes and paint batches reachable");
    std::set<std::array<float,4>> upper_colors,lower_colors,roof_colors;
    if(argc==3)std::filesystem::create_directories(argv[2]);
    for(const auto& appearance:source.appearances) {
        auto doc=source; doc.appearances.clear();
        check(appearance.overrides.size()==5,"only attic/upper/lower/sealant/dedicated roof coating may change");
        for(const auto& entry:appearance.overrides) {
            const auto& original=source.materials.at(entry.slot);
            check(original.name=="Roof" || original.name=="Facade" || original.name=="Charcoal siding" || original.name=="Siding sealant" || original.name=="Standing seam coated steel","protected semantic material");
            check(entry.material.emission==0 && entry.material.roughness==original.roughness && entry.material.reflectivity==original.reflectivity && entry.material.texture_scale_m==original.texture_scale_m,"preserve surface response");
            check(entry.material.base_color[3]==original.base_color[3],"preserve alpha");
            doc.materials[entry.slot]=entry.material;
        }
        check(doc.materials[0].base_color==doc.materials[1].base_color,"attic and wall match");
        const auto lower=std::find_if(doc.materials.begin(),doc.materials.end(),[](const auto& m){return m.name=="Charcoal siding";});
        check(lower!=doc.materials.end(),"lower siding exists");
        for(unsigned c=0;c<3;++c)check(doc.materials[1].base_color[c]-lower->base_color[c]>.24F,"two-tone contrast");
        const auto roof=std::find_if(doc.materials.begin(),doc.materials.end(),[](const auto& m){return m.name=="Standing seam coated steel";});
        check(roof!=doc.materials.end(),"actual roof coating exists");
        const auto roof_slot=static_cast<std::size_t>(std::distance(doc.materials.begin(),roof));
        const auto& original_roof=source.materials[roof_slot];
        check(roof->base_color!=doc.materials[0].base_color,"actual roof differs from attic siding");
        check(roof->texture==original_roof.texture,"preserve roof texture identity");
        const bool micro=appearance.id.ends_with("-micro");
        if(micro) {
            const auto id=appearance.id.substr(0,appearance.id.size()-6);
            const auto base=std::find_if(source.appearances.begin(),source.appearances.end(),[&](const auto& a){return a.id==id;});
            check(base!=source.appearances.end(),"micro parent exists");
            for(std::size_t i=0;i<base->overrides.size();++i)
                for(unsigned c=0;c<3;++c)
                    check(std::abs(base->overrides[i].material.base_color[c]-appearance.overrides[i].material.base_color[c])<=.01F,"micro bound");
            const auto base_roof=std::find_if(base->overrides.begin(),base->overrides.end(),[&](const auto& entry){return entry.slot==roof_slot;});
            check(base_roof!=base->overrides.end() && base_roof->material.base_color==roof->base_color,"microvariation remains wall-only");
        } else {upper_colors.insert(doc.materials[1].base_color);lower_colors.insert(lower->base_color);roof_colors.insert(roof->base_color);}
        for(unsigned lod=0;lod<3;++lod) {
            graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;limits.facade_detail_only=lod==2;
            graphics::RoadRenderMesh original,mesh;
            check(graphics::build_asset_preview_mesh(argv[1],source,original,&error,limits),error.c_str());
            check(graphics::build_asset_preview_mesh(argv[1],doc,mesh,&error,limits),error.c_str());
            check(original.indices==mesh.indices && original.vertices.size()==mesh.vertices.size(),"unchanged LOD topology");
            // Both siding textures are the only texture identities changed.
            std::set<std::uint32_t> siding_ids;
            std::size_t roof_vertices=0,protected_vertices=0;
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& a=original.vertices[i];const auto& b=mesh.vertices[i];
                check(std::equal(std::begin(a.position),std::end(a.position),std::begin(b.position)),"unchanged geometry");
                if(a.road_flags!=b.road_flags)siding_ids.insert((a.road_flags>>24U)&127U);
                check(a.asset_material==b.asset_material,"unchanged emission/material flags");
                const auto color_is=[&](const auto& color){return std::equal(color.begin(),color.end(),std::begin(a.color));};
                const bool paintable=std::any_of(appearance.overrides.begin(),appearance.overrides.end(),[&](const auto& entry){return color_is(source.materials[entry.slot].base_color);});
                if(!paintable) {
                    ++protected_vertices;
                    check(std::equal(std::begin(a.color),std::end(a.color),std::begin(b.color)) && a.road_flags==b.road_flags,"protected glass/trim/foundation/foliage/equipment/light vertices unchanged");
                }
                if(a.position[1]>5.F && color_is(original_roof.base_color) && ((a.road_flags>>24U)&127U)==0U) {
                    ++roof_vertices;
                    check(std::equal(roof->base_color.begin(),roof->base_color.end(),std::begin(b.color)),"actual elevated roof vertices receive theme coating");
                }
            }
            check(siding_ids.size()<=1,"only lower siding texture changes");
            check(protected_vertices>0,"protected vertices exercised in each LOD");
            if(lod!=2)check(roof_vertices>=24,"actual roof surface/seam vertices exercised in full and compact modes");
            if(lod==0) {
                graphics::RoadRenderMesh gallery;
                check(graphics::build_growable_building_gallery_page_mesh(catalog,argv[1],44U,1U,gallery,nullptr,&error,false,appearance.id),error.c_str());
                check(gallery.vertices.size()>=mesh.vertices.size(),"gallery includes authored body");
                for(std::size_t i=0;i<mesh.vertices.size();++i)
                    check(std::equal(std::begin(mesh.vertices[i].color),std::end(mesh.vertices[i].color),std::begin(gallery.vertices[i].color)),"explicit appearance bypasses global/district tint including protected regions");
            }
            if(argc==3 && !micro && lod==0) {
                std::ofstream out(std::filesystem::path(argv[2])/(appearance.id+".mesh"));
                out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
                for(const auto& v:mesh.vertices) {
                    for(float x:v.position)out<<x<<' ';
                    for(float x:v.color)out<<x<<' ';
                    out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
                }
                for(auto i:mesh.indices)out<<i<<' ';
                out<<'\n';out.close();check(bool(out),"mesh export");
                std::cout<<appearance.id<<" vertices="<<mesh.vertices.size()<<" triangles="<<mesh.indices.size()/3<<'\n';
            }
        }
    }
    check(upper_colors.size()==6 && lower_colors.size()==6 && roof_colors.size()==6,"six distinct upper/lower/actual-roof palettes");
    std::cout<<"PASS: protected slots/vertices, six actual roof coatings, six coherent themes, bounded microvariation, 2048 seeds, runtime roundtrip/reorder, full/compact/detail geometry\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
