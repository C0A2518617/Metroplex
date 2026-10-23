#include "engine/assets/photo_detached_houses.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/persistence/building_save.h"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>

using namespace metroplex;
namespace {
void check(bool ok,const std::string& message) {if(!ok)throw std::runtime_error(message);}
using Mesh=graphics::RoadRenderMesh;
using Layer=graphics::GrowableMeshLayer;
constexpr std::array layers{Layer::Combined,Layer::CompactBase,Layer::FarBase};
constexpr std::array layer_names{"near","compact","far"};
struct House {std::size_t slot;std::vector<float> weights;std::vector<std::uint16_t> wood;};
const std::array<House,4> houses{{{37,{52,26,16,6},{6,7}},{1,{64,24,12},{4}},
    {38,{72,18,10},{5}},{43,{58,27,15},{5,6}}}};
double maximum_seed_position_delta=0;
struct Variant {std::string id,name;float weight;std::uint64_t seed;std::string mesh_slot;};
struct Result {std::size_t slot;std::string name;std::vector<Variant> variants;};
bool material_equal(const assets::AssetMaterialSlot& a,const assets::AssetMaterialSlot& b,
    bool color=true,bool texture=true,bool name=true) {
    return (!name||a.name==b.name) && (!texture||a.texture==b.texture) &&
        (!color||a.base_color==b.base_color) && a.reflectivity==b.reflectivity &&
        a.roughness==b.roughness && a.emission==b.emission && a.texture_scale_m==b.texture_scale_m &&
        a.alpha_mode==b.alpha_mode && a.alpha_cutoff==b.alpha_cutoff && a.double_sided==b.double_sided;
}
void same_mesh(const Mesh& a,const Mesh& b,const std::string& label,bool color=true,double epsilon=0,std::size_t uv_vertices=std::numeric_limits<std::size_t>::max()) {
    check(a.vertices.size()==b.vertices.size() && a.indices==b.indices &&
        a.structural_values==b.structural_values,label+": topology/structural stream");
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        for(unsigned axis=0;axis<3;++axis) {
            const double delta=std::abs(double(x.position[axis])-y.position[axis]);
            if(!color)maximum_seed_position_delta=std::max(maximum_seed_position_delta,delta);
            check(delta<=epsilon,label+": position vertex="+std::to_string(i)+" axis="+std::to_string(axis)+
                " delta="+std::to_string(delta));
        }
        // Property paving carries world-aligned texture coordinates; rotating
        // its positions back does not rotate that world-space texture basis.
        if(i<uv_vertices)
        for(unsigned axis=0;axis<2;++axis)check(std::abs(double(x.road_coordinates[axis])-y.road_coordinates[axis])<=epsilon,label+": UV vertex="+std::to_string(i)+" axis="+std::to_string(axis)+" delta="+std::to_string(std::abs(double(x.road_coordinates[axis])-y.road_coordinates[axis])));
        check(x.road_profile==y.road_profile,label+": profile");
        if(color) {
            check(std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)),label+": color");
            check(x.road_flags==y.road_flags && x.asset_material==y.asset_material,label+": material flags");
        }
    }
}
void export_mesh(const Mesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)out<<p<<' ';for(float c:v.color)out<<c<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto i:mesh.indices)out<<i<<' ';check(bool(out),"mesh export");
}
Mesh preview(const assets::AssetDocument& doc,Layer layer,const std::filesystem::path& root) {
    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=layer==Layer::CompactBase;
    const auto source=layer==Layer::FarBase?assets::photo_detached_houses::distant_document(doc):doc;
    Mesh result;std::string error;check(graphics::build_asset_preview_mesh(root,source,result,&error,limits),error);
    check(!result.indices.empty() && result.vertices.size()<(layer==Layer::FarBase?1500U:
        layer==Layer::CompactBase?10000U:20001U),"unchanged per-house body budget");
    return result;
}
void inspect_rooflight_lod(const assets::AssetDocument& resolved,const std::filesystem::path& root) {
    auto near_doc=resolved;
    auto far_doc=assets::photo_detached_houses::distant_document(resolved);
    const auto near_curb=std::find_if(near_doc.objects.begin(),near_doc.objects.end(),
        [](const auto& o){return o.name=="Lantern skylight curb side";});
    const auto far_curb=std::find_if(far_doc.objects.begin(),far_doc.objects.end(),
        [](const auto& o){return o.name=="Lantern distant rooflight curb";});
    check(near_curb!=near_doc.objects.end() && far_curb!=far_doc.objects.end(),"Near/Far rooflight curbs exist");
    check(near_curb->face_materials==far_curb->face_materials,"Far rooflight curb inherits resolved Near palette slots");
    const auto near_object=*near_curb,far_object=*far_curb;
    near_doc.objects={near_object};far_doc.objects={far_object};
    const auto near_mesh=preview(near_doc,Layer::Combined,root);
    const auto far_mesh=preview(far_doc,Layer::Combined,root);
    check(near_mesh.vertices.size()==far_mesh.vertices.size(),"Near/Far curb material samples match");
    for(std::size_t i=0;i<near_mesh.vertices.size();++i) {
        const auto& a=near_mesh.vertices[i];const auto& b=far_mesh.vertices[i];
        check(std::equal(std::begin(a.color),std::end(a.color),std::begin(b.color)) &&
            a.road_flags==b.road_flags && a.asset_material==b.asset_material,
            "Near/Far rooflight curb palette colors and material flags match");
    }
}
bool appliance(std::string_view name) {
    for(auto word:{"condenser"," AC ","meter","intercom","letterbox","mailbox","water heater","antenna","dish"})
        if(name.find(word)!=name.npos)return true;
    return false;
}
void inspect_materials(const House& h,const assets::AssetDocument& doc,const assets::AssetDocument& old) {
    check(doc.objects.size()==old.objects.size() && doc.materials.size()>old.materials.size(),"paint slots add no geometry");
    for(std::size_t i=0;i<old.materials.size();++i)
        check(material_equal(doc.materials[i],old.materials[i]),"original base material slots unchanged");
    std::map<std::uint16_t,std::uint16_t> clones;
    for(std::size_t i=old.materials.size();i<doc.materials.size();++i) {
        const auto& clone=doc.materials[i];
        const auto suffix=clone.name.find(" / architectural ");
        check(suffix!=std::string::npos,"new paint slot has architectural role");
        const auto name=clone.name.substr(0,suffix);
        const auto found=std::find_if(old.materials.begin(),old.materials.end(),[&](const auto& m){return m.name==name;});
        check(found!=old.materials.end() && material_equal(clone,*found,true,true,false),"architectural slot exactly clones original finish");
        clones.emplace(static_cast<std::uint16_t>(i),static_cast<std::uint16_t>(found-old.materials.begin()));
    }
    std::set<std::uint16_t> used_clones;
    for(std::size_t i=0;i<old.objects.size();++i) {
        const auto& a=doc.objects[i];const auto& b=old.objects[i];
        check(a.id==b.id && a.name==b.name && a.kind==b.kind && a.position==b.position &&
            a.rotation_degrees==b.rotation_degrees && a.dimensions==b.dimensions &&
            a.array_count==b.array_count && a.array_spacing==b.array_spacing && a.segments==b.segments,
            "palette edit preserves every editable primitive");
        for(unsigned face=0;face<6;++face)if(a.face_materials[face]!=b.face_materials[face]) {
            const auto found=clones.find(a.face_materials[face]);
            check(found!=clones.end() && found->second==b.face_materials[face],"face remaps only to its original material clone");
            check(!appliance(a.name),"equipment faces must not join architectural repaint");
            used_clones.insert(found->first);
        }
    }
    check(used_clones.size()==clones.size(),"all architectural clone slots are used");
    for(const auto& variant:doc.appearances)for(const auto& override:variant.overrides) {
        const auto slot=override.slot;check(slot<doc.materials.size(),"palette slot exists");
        const bool wood=std::find(h.wood.begin(),h.wood.end(),slot)!=h.wood.end();
        check(slot==0 || wood || clones.contains(slot),"palette overrides only walls, assigned timber, roof and trim");
        check(material_equal(override.material,doc.materials[slot],false,false),"palette preserves finish physics/alpha/texture scale");
        if(override.material.texture!=doc.materials[slot].texture)
            check(slot==0 && variant.id!=old.appearances.front().id &&
                override.material.texture=="japan_house_refine_siding_warmwhite_v01","only alternate wall texture122 is allowed");
    }
}
std::vector<Variant> inspect_selection(const House& h,const assets::AssetDocument& doc,const assets::AssetDocument& old) {
    check(doc.appearances.size()==h.weights.size(),"house-specific variant count");
    check(doc.appearances.front().id==old.appearances.front().id,"charcoal stable appearance ID");
    float sum=0;std::set<std::string> ids;
    for(std::size_t i=0;i<h.weights.size();++i) {
        check(doc.appearances[i].weight==h.weights[i],"planned house-specific palette weight");
        check(ids.insert(doc.appearances[i].id).second,"unique stable palette IDs");sum+=h.weights[i];
    }
    check(sum==100,"palette weights total100");
    auto reordered=doc;std::reverse(reordered.appearances.begin(),reordered.appearances.end());
    std::map<std::string,unsigned> frequency;std::map<std::string,std::uint64_t> seeds;
    constexpr unsigned samples=20000;
    for(std::uint64_t seed=1;seed<=samples;++seed) {
        const auto* chosen=assets::select_asset_appearance(doc,seed);
        const auto* repeat=assets::select_asset_appearance(doc,seed);
        const auto* reordered_choice=assets::select_asset_appearance(reordered,seed);
        check(chosen && repeat && reordered_choice && chosen->id==repeat->id && chosen->id==reordered_choice->id,
            "weighted palette choice is deterministic and independent of list order");
        ++frequency[chosen->id];seeds.try_emplace(chosen->id,seed);
    }
    std::vector<Variant> result;
    for(std::size_t i=0;i<doc.appearances.size();++i) {
        const auto& variant=doc.appearances[i];
        const double observed=100.*frequency[variant.id]/samples;
        check(std::abs(observed-variant.weight)<=2.,"sampled palette frequency within2percentage points");
        check(seeds.contains(variant.id),"every nonzero palette is reachable");
        std::cout<<"house "<<h.slot<<' '<<variant.id<<" target="<<variant.weight<<"% observed="<<observed<<"% seed="<<seeds[variant.id]<<'\n';
        result.push_back({variant.id,variant.name,variant.weight,seeds[variant.id],std::to_string(h.slot)+"-palette"+std::to_string(i)});
    }
    return result;
}
building::BuildingReference place(building::ParcelBuildingSystem& world,const assets::PublishedBuildingAsset& asset,
    std::uint64_t seed,double x=0,double z=0,double rotation=0) {
    const auto spec=building::direct_building_spec(asset);check(spec.has_value(),"palette house direct spec");
    const auto ref=world.create_direct_building(0,1,{x,z,spec->width,spec->depth,rotation},1,asset.revision,spec->base_cost,1,seed);
    check(ref.id && world.find(ref)->variation_seed==seed,"genuine persisted palette seed");return ref;
}
Mesh production(const building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& root,Layer layer,bool props=true) {
    Mesh result;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
    check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,result,&metrics,&error,{},layer),error);
    check(metrics.authored_buildings==world.buildings().size() && metrics.skipped_limits==0 &&
        metrics.missing_revisions==0,"production emitted all palette buildings");
    if(props && layer!=Layer::FarBase)for(const auto& entity:world.buildings()) {
        const auto& lot=*world.find(entity.parcel);const auto& binding=*world.asset_binding(entity.id);
        const auto* doc=catalog.resolve(binding.revision);check(doc!=nullptr,"production prop document");
        graphics::ParcelLifeDressingContext ctx;
        ctx.photo_detached_index=assets::photo_detached_houses::index(*doc);ctx.photo_detached_house_height=0.F;
        ctx.detail_density=layer==Layer::Combined?1.F:.5F;
        ctx.building_occupancy=building::fitted_building_occupancy_footprint(lot.footprint,
            doc->growable.footprint_width,doc->growable.footprint_depth,binding.scale,binding.offset_x,binding.offset_z);
        ctx.ground_boundary=graphics::parcel_ground::corners(lot.footprint);
        check(graphics::photo_detached_lot::append(result,lot,ctx,0,entity.variation_seed)>0,"actual shared props emitted");
    }
    return result;
}
building::ParcelBuildingSystem reload(const building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog) {
    std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
    check(persistence::encode_building_state(world.capture_persistent_state(),bytes) &&
        persistence::decode_building_state(bytes,decoded),"palette save encoding");
    building::ParcelBuildingSystem result(1);result.set_growable_asset_catalog(&catalog);
    check(result.restore_persistent_state(decoded) && result.validate_invariants(),"palette saved world restores");
    return result;
}
Result review(const House& h,const assets::GrowableBuildingCatalog& catalog,const std::filesystem::path& root,
    const std::filesystem::path& output) {
    const auto& asset=catalog.assets()[h.slot];const auto& doc=asset.document;
    check(asset.revision.revision==3,"palette published as immutable revision3");
    const auto* previous=catalog.resolve({asset.revision.id,2});check(previous!=nullptr,"original charcoal revision2 available");
    std::string error;check(assets::validate(doc,&error),error);
    inspect_materials(h,doc,*previous);
    Result result{h.slot,doc.name,inspect_selection(h,doc,*previous)};
    std::array<Mesh,3> original;
    for(std::size_t l=0;l<layers.size();++l)original[l]=preview(*previous,layers[l],root);
    std::vector<std::array<Mesh,3>> saved_meshes;
    for(const auto& variant:result.variants) {
        const auto resolved=assets::resolve_asset_appearance(doc,variant.seed);
        check(resolved.id==variant.id,"saved seed resolves expected palette");
        if(h.slot==43)inspect_rooflight_lod(resolved.document,root);
        for(std::size_t slot=0;slot<previous->materials.size();++slot)
            if(slot!=0 && std::find(h.wood.begin(),h.wood.end(),slot)==h.wood.end())
                check(material_equal(resolved.document.materials[slot],previous->materials[slot]),"protected original material unchanged after palette resolution");
        const bool charcoal=variant.id==previous->appearances.front().id;
        for(std::size_t l=0;l<layers.size();++l) {
            const auto mesh=preview(resolved.document,layers[l],root);
            same_mesh(original[l],mesh,"palette preview vs archived2 "+variant.id+" "+layer_names[l],charcoal);
        }
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        place(world,asset,variant.seed);const auto restored=reload(world,catalog);
        std::optional<building::ParcelBuildingSystem> original_world;
        if(charcoal) {
            auto state=world.capture_persistent_state();state.asset_bindings.front().revision.revision=2;
            state.metrics.state_hash=0;original_world.emplace(1);original_world->set_growable_asset_catalog(&catalog);
            check(original_world->restore_persistent_state(state),"original revision2 saved-world fixture");
        }
        std::array<Mesh,3> meshes;
        for(std::size_t l=0;l<layers.size();++l) {
            meshes[l]=production(world,catalog,root,layers[l]);
            same_mesh(meshes[l],production(restored,catalog,root,layers[l]),"saved palette mesh");
            if(original_world)same_mesh(meshes[l],production(*original_world,catalog,root,layers[l]),
                "production charcoal remains identical to saved revision2");
            // The fixed-height reciprocal cancels the saved seed's float
            // height factor. Different factors can round by one final ULP;
            // retain a two-micrometre ceiling, with exact preview geometry.
            if(!saved_meshes.empty())same_mesh(saved_meshes.front()[l],meshes[l],"runtime palette geometry/UV",false,2e-6);
            if(!output.empty())export_mesh(meshes[l],output/("house-"+variant.mesh_slot+"-"+layer_names[l]+".mesh"));
        }
        for(double rotation:{.37,std::numbers::pi*.5}) {
            building::ParcelBuildingSystem rotated(1);rotated.set_growable_asset_catalog(&catalog);
            const auto ref=place(rotated,asset,variant.seed,0,0,rotation);
            check(assets::select_asset_appearance(doc,rotated.find(ref)->variation_seed)->id==variant.id,"rotation keeps saved palette");
            for(std::size_t l=0;l<layers.size();++l) {
                auto mesh=production(rotated,catalog,root,layers[l]);
                graphics::transform_asset_preview_mesh(mesh,0,0,0,-rotation);
                const auto body=production(rotated,catalog,root,layers[l],false);
                same_mesh(meshes[l],mesh,"rotation/LOD preserves palette",true,3e-5,body.vertices.size());
            }
        }
        saved_meshes.push_back(std::move(meshes));
    }
    // Alternate existing cached appearances in reverse order, then revisit
    // charcoal. A cache keyed only by UUID/LOD would return a neighbor's paint.
    for(std::size_t pass=0;pass<2;++pass)for(std::size_t reverse=0;reverse<result.variants.size();++reverse) {
        const auto i=result.variants.size()-1-reverse;
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        place(world,asset,result.variants[i].seed);
        for(std::size_t l=0;l<layers.size();++l)
            same_mesh(saved_meshes[i][l],production(world,catalog,root,layers[l]),"alternating palette cache isolation");
    }
    return result;
}
struct StreetItem {std::size_t slot;double x,z;std::uint64_t seed,charcoal_seed;std::string palette;};
std::vector<StreetItem> street(const assets::GrowableBuildingCatalog& catalog,const std::vector<Result>& results,
    const std::filesystem::path& root,const std::filesystem::path& output) {
    constexpr double gap=.80;
    double total=7*gap;for(unsigned i=0;i<8;++i)total+=building::direct_building_spec(catalog.assets()[houses[i%4].slot])->width;
    std::vector<StreetItem> items;
    bool varied=false;
    // Take the first sequential eight-seed sample containing an alternate;
    // no palette-frequency balancing is applied to this illustrative street.
    for(std::uint64_t start=1;start<100 && !varied;++start) {
        items.clear();double x=-total*.5;
        for(unsigned i=0;i<8;++i) {
            const auto h=i%4;const auto& asset=catalog.assets()[houses[h].slot];const auto spec=*building::direct_building_spec(asset);
            const auto seed=start+i;const auto* chosen=assets::select_asset_appearance(asset.document,seed);
            check(chosen!=nullptr,"street seed has palette");
            const auto charcoal=results[h].variants.front().seed;
            varied|=chosen->id!=results[h].variants.front().id;
            items.push_back({houses[h].slot,x+spec.width*.5,6.7-spec.depth*.5,seed,charcoal,chosen->id});
            x+=spec.width+gap;
        }
    }
    check(varied,"street sample includes a selected alternate");
    building::ParcelBuildingSystem mixed(1),charcoal(1);
    mixed.set_growable_asset_catalog(&catalog);charcoal.set_growable_asset_catalog(&catalog);
    for(const auto& item:items) {
        place(mixed,catalog.assets()[item.slot],item.seed,item.x,item.z);
        place(charcoal,catalog.assets()[item.slot],item.charcoal_seed,item.x,item.z);
    }
    auto colored=production(mixed,catalog,root,Layer::Combined);
    auto original=production(charcoal,catalog,root,Layer::Combined);
    same_mesh(original,colored,"street comparison identical geometry/placement/UV",false,2e-6);
    if(!output.empty()) {
        export_mesh(colored,output/"house-mixed-street-near.mesh");
        export_mesh(original,output/"house-charcoal-street-near.mesh");
    }
    return items;
}
void manifest(const std::filesystem::path& output,const std::vector<Result>& results,const std::vector<StreetItem>& street) {
    std::ofstream out(output/"palettes.json");out<<"{\"houses\":[";
    for(std::size_t h=0;h<results.size();++h) {
        const auto& house=results[h];if(h)out<<',';
        out<<"{\"slot\":"<<house.slot<<",\"name\":"<<std::quoted(house.name)<<",\"variants\":[";
        for(std::size_t v=0;v<house.variants.size();++v) {
            const auto& variant=house.variants[v];if(v)out<<',';
            out<<"{\"id\":"<<std::quoted(variant.id)<<",\"name\":"<<std::quoted(variant.name)<<",\"weight\":"<<variant.weight
                <<",\"seed\":"<<variant.seed<<",\"mesh_slot\":"<<std::quoted(variant.mesh_slot)<<'}';
        }
        out<<"]}";
    }
    out<<"],\"street\":[";
    for(std::size_t i=0;i<street.size();++i) {
        const auto& item=street[i];if(i)out<<',';
        out<<"{\"slot\":"<<item.slot<<",\"x\":"<<item.x<<",\"z\":"<<item.z<<",\"seed\":"<<item.seed
            <<",\"charcoal_seed\":"<<item.charcoal_seed<<",\"palette_id\":"<<std::quoted(item.palette)<<'}';
    }
    out<<"]}\n";check(bool(out),"palette manifest export");
}
}
int main(int argc,char** argv)try {
    check(argc==2 || argc==3,"usage: photo_palette_review assets [output]");
    const std::filesystem::path root=argv[1],output=argc==3?std::filesystem::path(argv[2]):std::filesystem::path{};
    if(!output.empty())std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);check(catalog.size()==94,"catalog includes seven new industrial sites");
    std::vector<Result> results;
    for(const auto& house:houses)results.push_back(review(house,catalog,root,output));
    const auto street_items=street(catalog,results,root,output);
    if(!output.empty())manifest(output,results,street_items);
    std::cout<<"Maximum seed-dependent production position rounding="<<std::setprecision(9)<<maximum_seed_position_delta<<" m\n";
    std::cout<<"PASS:13 weighted palettes,80,000 deterministic samples,protected finishes,all3LOD geometry/UV,charcoal equivalence,saved colors,rotation,cache isolation,and identical-placement street comparison\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
