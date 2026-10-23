#include "engine/assets/high_office_rebuilds.h"
#include "engine/assets/photo_detached_houses.h"
#include "tools/builtin_review_hashes.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/async_parcel_dressing.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/persistence/building_save.h"
#include "engine/terrain/terrain_heightfield.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
void check(bool ok,const std::string& message) {
    if(!ok)throw std::runtime_error(message);
}
// Captured by deterministic_hash(make_builtin_growable_buildings()[i].document)
// at upstream 2e7cea8046b64e3c5fd823bc7afd8a0ccb542361, before these replacements.
constexpr std::array<std::uint64_t,82> original_hashes{
    11989062824352436400ULL, 6387909984142891562ULL, 9842006414649319894ULL,
    16607223345147261873ULL, 14823063320516464913ULL, 4743679782441083557ULL,
    15627799288186810068ULL, 17606619178143229160ULL, 3502104844199460651ULL,
    2048519589677165217ULL, 15006133536312633870ULL, 9170123079456952961ULL,
    1543406372701372459ULL, 13612842621664233455ULL, 4742708431580772042ULL,
    12121447738339763186ULL, 3770069940710753976ULL, 14503756925829612433ULL,
    1080287798380188834ULL, 17103665940711754470ULL, 17339737170179587306ULL,
    6267477049878026477ULL, 16750032187993698806ULL, 13168247772458269422ULL,
    16481108139712812379ULL, 6168970322123321956ULL, 7046605334749591824ULL,
    49209308170662775ULL, 15832115260264133774ULL, 1956693618047094673ULL,
    15373522462831056418ULL, 8666779039278751327ULL, 7993796306373585390ULL,
    10217200827038495984ULL, 14303246719517089236ULL, 12944082529484882551ULL,
    11208344754685211518ULL, 14406818115872951891ULL, 13062094649383375358ULL,
    5943311065855043997ULL, 137045995589946138ULL, 16702682728632483232ULL,
    14023611305503992822ULL, 16145363173018888701ULL, 4842624744975224464ULL,
    12974355914653985751ULL, 11015853871270972993ULL, 22888126898426269ULL,
    14541034633064879498ULL, 7114528637639934574ULL, 6616795688285053431ULL,
    6840840034264090786ULL, 11996822229283012877ULL, 14630769014660857010ULL,
    7499329498998616581ULL, 5597779033872575294ULL, 3008501926178444667ULL,
    2829359576578916662ULL, 8350655063847601674ULL, 915107477937501800ULL,
    6092318237053033205ULL, 15359200423609664988ULL, 5955519474628536142ULL,
    14127706901440944118ULL, 2244188171284195540ULL, 13367793954545326380ULL,
    17583612724721454339ULL, 218681368760797222ULL, 9692088279154784129ULL,
    3818257661977913200ULL, 13444437417894247734ULL, 15906389686067854872ULL,
    18171601293699318938ULL, 17618282023464862468ULL, 18165370311945186855ULL,
    479837586579117359ULL, 8301532032531503725ULL, 6384279536883884135ULL,
    10541216710058157627ULL, 6001494435958202351ULL, 12334676174241984276ULL,
    418056354169755180ULL,
};
struct House {std::size_t slot;float width,depth,legacy_width,legacy_depth;};
constexpr std::array<House,4> houses{{
    {37,9.2F,13.4F,5.4F,6.8F},{1,6.4F,10.2F,4.5F,6.5F},
    {38,5.8F,9.4F,4.2F,7.4F},{43,5.4F,9.4F,5.4F,7.F}}};
bool replaced(std::size_t slot) {
    return std::any_of(houses.begin(),houses.end(),[&](const auto& h){return h.slot==slot;});
}
void same_mesh(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b,
    const std::string& label) {
    check(a.indices==b.indices && a.structural_values==b.structural_values &&
        a.vertices.size()==b.vertices.size(),label+" topology");
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        check(std::equal(std::begin(x.position),std::end(x.position),std::begin(y.position)) &&
            std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)) &&
            std::equal(std::begin(x.road_coordinates),std::end(x.road_coordinates),std::begin(y.road_coordinates)) &&
            x.road_profile==y.road_profile && x.road_flags==y.road_flags && x.asset_material==y.asset_material,
            label+" vertex attributes");
    }
}
void inspect(const graphics::RoadRenderMesh& mesh,const House& house) {
    check(!mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3==0,"drawable triangles");
    check(mesh.structural_values.empty() || mesh.structural_values.size()==mesh.vertices.size(),"complete optional structural stream");
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)check(std::isfinite(p),"finite geometry");
        check(std::abs(v.position[0])<=house.width*.5+.001 &&
            std::abs(v.position[2])<=house.depth*.5+.001,"house "+std::to_string(house.slot)+" geometry stays inside occupied lot");
        check(v.position[1]>=-.41 && v.position[1]<12.5,"authored height bound");
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        for(unsigned j=0;j<3;++j)check(mesh.indices[i+j]<mesh.vertices.size(),"valid triangle index");
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& b=mesh.vertices[mesh.indices[i+1]].position;
        const auto& c=mesh.vertices[mesh.indices[i+2]].position;
        std::array<double,3> u{},v{};
        for(unsigned k=0;k<3;++k){u[k]=b[k]-a[k];v[k]=c[k]-a[k];}
        const double x=u[1]*v[2]-u[2]*v[1],y=u[2]*v[0]-u[0]*v[2],z=u[0]*v[1]-u[1]*v[0];
        check(x*x+y*y+z*z>1e-16,"nondegenerate triangles");
    }
}
// Clip complete triangles to each tread/approach rectangle before testing
// clearance. This is an exterior game-mesh regression, not code certification.
double headroom(const graphics::RoadRenderMesh& mesh,double x0,double floor,double z0,double x1,double z1) {
    using Point=std::array<double,3>;
    double clearance=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        std::vector<Point> polygon;
        for(unsigned j=0;j<3;++j) {
            const auto& p=mesh.vertices[mesh.indices[i+j]].position;
            polygon.push_back({p[0],p[1],p[2]});
        }
        for(const auto clip:std::array<std::array<double,3>,4>{{{0,x0,1},{0,x1,-1},{2,z0,1},{2,z1,-1}}}) {
            const auto axis=static_cast<unsigned>(clip[0]);std::vector<Point> clipped;
            for(std::size_t j=0;j<polygon.size();++j) {
                const auto& a=polygon[j];const auto& b=polygon[(j+1)%polygon.size()];
                const double da=(a[axis]-clip[1])*clip[2],db=(b[axis]-clip[1])*clip[2];
                if(da>=0)clipped.push_back(a);
                if((da<0)!=(db<0)) {
                    const double t=da/(da-db);
                    clipped.push_back({a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])});
                }
            }
            polygon=std::move(clipped);
        }
        if(polygon.empty())continue;
        double lo=1e20,hi=-1e20;
        for(const auto& p:polygon){lo=std::min(lo,p[1]);hi=std::max(hi,p[1]);}
        if(hi<=floor+.015)continue; // supporting finish, including stair nosing
        clearance=std::min(clearance,std::max(lo,floor)-floor);
    }
    return clearance;
}
void routes(const graphics::RoadRenderMesh& mesh,const House& h) {
    auto sweep=[&](double x0,double floor,double z0,double x1,double z1) {
        const auto clear=headroom(mesh,x0,floor,z0,x1,z1);
        check(clear>=2.,"house "+std::to_string(h.slot)+" obstructed route: floor="+
            std::to_string(floor)+" z="+std::to_string(z0)+" clearance="+std::to_string(clear));
    };
    if(h.slot==37) {
        sweep(-3.28,.13,2.80,-2.43,6.40);sweep(-3.28,.23,2.445,-2.43,2.78);
        sweep(-3.28,.38,2.17,-2.43,2.425);sweep(-3.28,.44,1.67,-2.43,2.13);
        sweep(-3.28,.49,1.35,-2.43,1.645);
    } else if(h.slot==1) {
        for(int i=0;i<6;++i) {
            const double center=4.57-.30*i;
            sweep(1.02,.08+(i+1)*1.04/6,center-.12,2.15,center+.12);
        }
        sweep(1.02,1.12,1.88,2.15,2.89);
        sweep(1.02,.08,4.78,2.15,4.855);sweep(1.02,.098,4.855,2.15,5.015);
        sweep(1.02,.08,5.015,2.15,5.06); // separate drain-grate finish top
        sweep(1.17,1.15,1.745,1.99,1.86); // ahead of the closed door's projecting pull
    } else if(h.slot==38) {
        sweep(.36,.24,1.32,1.62,2.60);sweep(-1.30,3.30,1.35,1.33,2.43);
        sweep(2.17,.086,1.16,2.63,4.61);sweep(.33,.14,3.04,1.66,4.60);
        sweep(.36,.24,2.70,1.62,3.01);
    } else if(h.slot==43) {
        sweep(.20,.24,2.68,1.10,3.42);sweep(.20,.16,3.62,1.10,3.92);
        sweep(.20,.27,2.56,1.10,2.66); // ahead of the closed door's projecting pull
        sweep(.20,.10,4.,1.10,4.42);
    }
}
void export_mesh(const graphics::RoadRenderMesh& mesh,const std::filesystem::path& path) {
    std::ofstream out(path);out.precision(9);out<<mesh.vertices.size()<<' '<<mesh.indices.size()<<'\n';
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)out<<p<<' ';
        for(float c:v.color)out<<c<<' ';
        out<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';
    }
    for(auto index:mesh.indices)out<<index<<' ';
    check(bool(out),"production mesh export");
}
void catalog_and_archives(const assets::GrowableBuildingCatalog& catalog) {
    check(catalog.size()==94,"catalog includes older sites and seven new industrial sites");
    for(std::size_t slot=0;slot<original_hashes.size();++slot) {
        const auto& a=catalog.assets()[slot];
        check(a.revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot),"stable catalog order and UUID");
        check(a.revision.id==a.document.id,"catalog/document UUID agreement");
        if(!replaced(slot))check(assets::deterministic_hash((slot==9 || slot==8 || slot==0 || slot==2 || slot==36 || slot==3 || slot==4 || (slot>=15 && slot<=21) || assets::residential_rebuilds::owns_lot(catalog.assets()[slot].document) || assets::low_office_rebuilds::owns_lot(catalog.assets()[slot].document) || assets::medium_office_rebuilds::owns_lot(catalog.assets()[slot].document) || assets::high_office_rebuilds::owns_lot(catalog.assets()[slot].document) || assets::daily_shops::owns_lot(catalog.assets()[slot].document) || assets::medium_commercial::owns_lot(catalog.assets()[slot].document) || assets::high_commercial::owns_lot(catalog.assets()[slot].document))?*catalog.resolve({a.revision.id,1}):a.document)==review::baseline_hash(slot,original_hashes[slot]),
            "untouched asset hash changed at slot "+std::to_string(slot));
    }
    for(const auto& h:houses) {
        const auto& a=catalog.assets()[h.slot];
        check(a.revision.revision==3 && a.document.revision==0,"published revision3 with editable revision0");
        check(assets::photo_detached_houses::index(a.document)==static_cast<int>(h.slot),"distinct completed-lot identity");
        const auto* legacy=catalog.resolve({a.revision.id,1});
        check(legacy && assets::deterministic_hash(*legacy)==original_hashes[h.slot],"archived revision1 exact original document");
        check(legacy->growable.footprint_width==h.legacy_width && legacy->growable.footprint_depth==h.legacy_depth,
            "legacy fitting dimensions preserved");
        check(!assets::photo_detached_houses::owns_lot(*legacy),"old save does not receive new site props");
        check(!building::find_direct_building(catalog,building::direct_building_key({a.revision.id,1})),
            "archive excluded from direct-construction picker");
        const auto copied=catalog;
        check(copied.resolve({a.revision.id,1}) && copied.resolve(a.revision),"copied catalog resolves both immutable revisions");
    }
    check(catalog.assets()[44].document.name=="Two Tone Townhouse" &&
        catalog.assets()[81].document.name=="Charcoal Piloti House","polished houses preserved");
}
void legacy_save(const assets::GrowableBuildingCatalog& catalog,const House& h) {
    // Old occupied parcels keep their serialized footprint, selected scale and
    // offset. A close neighbor makes accidental expansion materially visible.
    building::ParcelBuildingSystem original(1);original.set_growable_asset_catalog(&catalog);
    const auto base=*building::direct_building_spec(catalog.assets()[0]);
    const building::ParcelFootprint first{0,0,base.width,base.depth,.37};
    auto neighbor=first;
    neighbor.center_x=(first.width+.20)*std::cos(first.rotation);
    neighbor.center_z=(first.width+.20)*std::sin(first.rotation);
    const auto a=original.create_direct_building(0,1,first,1,base.revision,base.base_cost,1);
    const auto b=original.create_direct_building(0,1,neighbor,1,base.revision,base.base_cost,1);
    check(a.id && b.id,"adjacent legacy fixture");
    auto state=original.capture_persistent_state();
    auto& binding=state.asset_bindings.front();
    binding.revision={catalog.assets()[h.slot].revision.id,1};binding.scale=.88F;
    binding.offset_x=.23F;binding.offset_z=.41F;binding.player_placed=false;
    state.metrics.state_hash=0;
    std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState decoded;
    check(persistence::encode_building_state(state,bytes) && persistence::decode_building_state(bytes,decoded),"legacy binding save decode");
    building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
    check(loaded.restore_persistent_state(decoded) && loaded.validate_invariants(),"legacy archive save restore");
    const auto& saved=*loaded.asset_binding(a.id);
    const auto& parcel=*loaded.find(loaded.find(a)->parcel);
    const auto& other=*loaded.find(loaded.find(b)->parcel);
    check(saved.revision==binding.revision && saved.scale==binding.scale &&
        saved.offset_x==binding.offset_x && saved.offset_z==binding.offset_z,"legacy binding does not migrate silently");
    check(parcel.footprint.width==first.width && parcel.footprint.depth==first.depth &&
        parcel.footprint.rotation==first.rotation && !building::parcel_footprints_overlap(parcel.footprint,other.footprint),
        "occupied parcels and neighboring separation remain unchanged");
    const auto* doc=catalog.resolve(saved.revision);
    check(doc!=nullptr,"loaded legacy revision remains resolvable");
    const auto fitted=building::fitted_building_occupancy_footprint(parcel.footprint,
        doc->growable.footprint_width,doc->growable.footprint_depth,saved.scale,saved.offset_x,saved.offset_z);
    check(std::abs(fitted.width-double(h.legacy_width)*binding.scale)<1e-6 &&
        std::abs(fitted.depth-double(h.legacy_depth)*binding.scale)<1e-6,"legacy occupancy uses original dimensions");
}
void editable_roundtrip(const assets::PublishedBuildingAsset& a,const std::filesystem::path& project) {
    std::string error;check(assets::validate(a.document,&error),error);
    std::vector<std::byte> bytes;assets::AssetDocument decoded;assets::AssetRevision revision;
    check(assets::encode_runtime(a.document,a.revision,bytes,&error),error);
    check(assets::decode_runtime(bytes,decoded,revision,&error),error);
    check(revision==a.revision && assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable runtime roundtrip");
    check(assets::save_document(project,a.document,&error),error);
    check(assets::load_document(project,decoded,&error),error);
    check(assets::deterministic_hash(decoded)==assets::deterministic_hash(a.document),"editable project roundtrip");
}
void natural_selection(const assets::GrowableBuildingCatalog& catalog,const House& h) {
    bool reachable=false;
    const auto id=catalog.assets()[h.slot].revision.id;
    for(std::uint64_t seed=0;seed<1024;++seed) {
        const auto pick=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,h.width,h.depth,seed);
        if(pick && pick->revision.id==id) {
            check(pick->scale==1 && pick->revision.revision==3,"natural growth uses full-size replacement revision3");reachable=true;
        }
        for(const auto shape:std::array<std::array<float,2>,3>{{{h.width-.05F,h.depth},{h.width,h.depth-.05F},{20,20}}}) {
            const auto choice=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,1,shape[0],shape[1],seed);
            if(choice)for(const auto& other:houses)if(choice->revision.id==catalog.assets()[other.slot].revision.id)
                check(choice->revision.revision==3,"archived geometry excluded from natural selection");
            if(shape[0]<h.width || shape[1]<h.depth)check(!choice || choice->revision.id!=id,"too-small lot cannot shrink completed site");
        }
    }
    check(reachable,"natural selection can reach house "+std::to_string(h.slot));
}
void natural_fitted_mesh(const assets::GrowableBuildingCatalog& catalog,const House& h,
    const std::filesystem::path& root) {
    // Exercise the real binding path on an ordinary >=120m2 growth parcel.
    // It front-aligns the complete authored lot inside a deeper rotated plot.
    const double width=std::max(10.,double(h.width)+.20),depth=std::max(double(h.depth)+1.,130./width);
    const building::ParcelFootprint footprint{20,-14,width,depth,.37};
    std::optional<std::uint64_t> seed;
    const auto expected=catalog.assets()[h.slot].revision;
    for(std::uint64_t candidate=1;candidate<4096 && !seed;++candidate) {
        const auto selected=catalog.select(assets::GrowableBuildingUse::Residential,assets::GrowableBuildingDensity::Low,
            1,float(width),float(depth),candidate,20,-14);
        if(selected && selected->revision==expected)seed=candidate;
    }
    check(seed.has_value(),"replacement reachable on ordinary growth parcel");
    building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
    building::ParcelFormationInput formation;formation.use_explicit_candidates=true;
    formation.candidates.push_back({footprint,1,building::BuildingUse::Residential});
    check(world.rebuild_dirty(std::span{&formation,1})==1 && world.parcels().size()==1,"ordinary natural parcel formation");
    building::BuildingEntity prototype;prototype.asset_id=1;prototype.land_use=building::BuildingUse::Residential;
    prototype.floor_count=2;prototype.floor_area=footprint.width*footprint.depth;
    prototype.variation_seed=*seed;prototype.lifecycle=building::BuildingLifecycleState::Active;
    prototype.development_level=building::DevelopmentDensity::Low;
    const auto parcel=world.parcels().front();
    const auto ref=world.create_building({parcel.id,parcel.generation},prototype);
    // Attaching the catalog binds unbound active buildings through the same
    // bind_asset path used by natural development.
    world.set_growable_asset_catalog(&catalog);
    check(ref.id!=0 && world.asset_binding(ref.id) && world.asset_binding(ref.id)->revision==expected,
        "natural binding path selects revision3");
    const auto binding=*world.asset_binding(ref.id);
    check(binding.scale==1 && !binding.player_placed,"natural binding remains full-size and unpinned");
    const auto fitted=building::fitted_building_occupancy_footprint(footprint,h.width,h.depth,
        binding.scale,binding.offset_x,binding.offset_z);
    check(std::abs(fitted.width-h.width)<1e-6 && std::abs(fitted.depth-h.depth)<1e-6 && binding.offset_z>0,
        "natural fitting front-aligns without scaling completed lot");
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
    terrain::TerrainHeightfield terrain(config);
    const auto support=graphics::sample_building_grounding(&terrain,fitted.center_x,fitted.center_z,
        fitted.rotation,fitted.width,fitted.depth);
    check(support.valid,"terrain grounding of fitted natural lot");
    graphics::RoadRenderMesh body;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
    check(graphics::build_growable_building_mesh(world,catalog,root,&terrain,1,body,&metrics,&error),error);
    check(metrics.authored_buildings==1 && metrics.skipped_steep_terrain==0,"natural terrain-grounded production body");
    const double c=std::cos(fitted.rotation),s=std::sin(fitted.rotation);
    for(auto& v:body.vertices) {
        const double x=v.position[0]-fitted.center_x,z=v.position[2]-fitted.center_z;
        v.position[0]=float(x*c+z*s);v.position[2]=float(-x*s+z*c);v.position[1]-=support.placement_height;
    }
    inspect(body,h);routes(body,h);
    graphics::ParcelLifeDressingContext ctx;ctx.photo_detached_index=static_cast<int>(h.slot);
    ctx.photo_detached_house_height=support.placement_height;ctx.building_occupancy=fitted;
    ctx.ground_boundary=graphics::parcel_ground::corners(footprint);
    ctx.sample_ground_height=[&](double x,double z){return float(terrain.sample_render_height(x,z));};
    const auto plan=graphics::photo_detached_lot::plan(parcel,ctx,support.placement_height);
    check(plan.size()==graphics::photo_detached_lot::layout(static_cast<int>(h.slot)).size(),
        "full-size shared props fit the offset natural lot");
}
graphics::ParcelLifeDressingContext context(const House& h,const building::ParcelFootprint& f) {
    graphics::ParcelLifeDressingContext c;c.photo_detached_index=static_cast<int>(h.slot);
    c.photo_detached_house_height=0.F;c.building_occupancy=f;
    c.ground_boundary=graphics::parcel_ground::corners(f);
    c.sample_ground_height=[](double,double){return 0.F;};
    return c;
}
void props(const House& h,const building::ParcelBuildingSystem& world,const assets::GrowableBuildingCatalog& catalog,
    building::BuildingReference ref,const building::ParcelRecord& lot,const building::BuildingEntity& entity) {
    auto ctx=context(h,lot.footprint);
    for(float density:{1.F,.5F})for(std::uint64_t seed=0;seed<6;++seed) {
        ctx.detail_density=density;auto household=entity;household.variation_seed=seed;
        graphics::RoadRenderMesh a,b;
        const auto stats=graphics::append_parcel_life_dressing(a,lot,household,seed,{},0,ctx);
        const auto again=graphics::append_parcel_life_dressing(b,lot,household,seed,{},0,ctx);
        check(stats.props>0 && stats.props==again.props,"shared residential props emitted");
        same_mesh(a,b,"deterministic household");
        check(a.vertices.size()<6000 && a.indices.size()<30000,"household mesh budget");
        graphics::transform_asset_preview_mesh(a,0,0,0,-lot.footprint.rotation);inspect(a,h);
    }
    ctx.detail_density=1;
    graphics::RoadRenderMesh none;
    auto rejected=[&](const auto& invalid,const std::string& reason) {
        check(graphics::photo_detached_lot::append(none,lot,invalid,0,entity.variation_seed)==0 && none.vertices.empty(),reason);
    };
    auto invalid=ctx;invalid.surface_only=true;rejected(invalid,"Far suppresses small shared props");
    invalid=ctx;invalid.photo_detached_house_height.reset();rejected(invalid,"missing terrain host support rejects props");
    invalid=ctx;invalid.sample_ground_height=[](double x,double){return float(x*.08);};rejected(invalid,"sloped support rejects rigid props");
    invalid=ctx;invalid.sample_ground_height=[](double,double){return std::numeric_limits<float>::quiet_NaN();};rejected(invalid,"nonfinite terrain rejects props");
    invalid=ctx;invalid.ground_boundary={{-1,-1},{1,-1},{1,1},{-1,1}};rejected(invalid,"road-clipped property rejects props");
    invalid=ctx;invalid.building_occupancy->width*=.9;rejected(invalid,"scaled site suppresses full-size props");
    invalid=ctx;invalid.building_occupancy->width=std::numeric_limits<double>::quiet_NaN();rejected(invalid,"nonfinite lot width rejects props");
    invalid=ctx;invalid.photo_detached_house_height=std::numeric_limits<float>::quiet_NaN();rejected(invalid,"nonfinite host height rejects props");
    invalid=ctx;invalid.ground_boundary.front()[0]=std::numeric_limits<double>::quiet_NaN();rejected(invalid,"nonfinite boundary rejects props");
    invalid=ctx;invalid.detail_density=std::numeric_limits<float>::quiet_NaN();rejected(invalid,"nonfinite detail density rejects props");
    invalid=ctx;invalid.building_mesh_present=false;rejected(invalid,"missing body suppresses floating props");
    graphics::ParcelLifeDressingBudget zero;zero.max_vertices=0;
    check(graphics::append_parcel_life_dressing(none,lot,entity,entity.variation_seed,zero,0,ctx).props==0 && none.vertices.empty(),"atomic household budget rejection");
    if(lot.footprint.rotation!=0)return;
    graphics::ParcelLifeDressingCache cache;cache.begin_update();
    const auto& first=cache.get(lot,entity,entity.variation_seed,{},0,ctx,1);
    check(!first.mesh.vertices.empty(),"cached household");
    const float y=first.mesh.vertices.front().position[1];
    (void)cache.get(lot,entity,entity.variation_seed,{},0,ctx,1);
    check(cache.reused()==1,"unchanged household cache reuse");
    auto raised=ctx;raised.photo_detached_house_height=2.F;raised.sample_ground_height=[](double,double){return 2.F;};
    const auto& higher=cache.get(lot,entity,entity.variation_seed,{},0,raised,1);
    check(cache.rebuilt()==2 && !higher.mesh.vertices.empty() &&
        std::abs(higher.mesh.vertices.front().position[1]-y-2)<1e-5,"host support height independently invalidates household cache");
    invalid=ctx;invalid.photo_detached_index=h.slot==37?1:37;
    const auto& changed=cache.get(lot,entity,entity.variation_seed,{},0,invalid,1);
    check(cache.rebuilt()==3 && changed.mesh.vertices.empty(),"house identity invalidates household cache");
    terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-10;
    terrain::TerrainHeightfield terrain(config);graphics::parcel_ground::Plan plan;plan.prepare(world.parcels());
    const std::array ids{ref.id};
    const auto tile=graphics::build_parcel_dressing_tile(world,catalog,terrain,plan,ids,{}, {},{0,0});
    auto production=ctx;
    production.sample_ground_height=[&](double x,double z){return float(terrain.sample_render_height(x,z));};
    const auto& f=*production.building_occupancy;
    production.photo_detached_house_height=graphics::sample_building_grounding(&terrain,
        f.center_x,f.center_z,f.rotation,f.width,f.depth).placement_height;
    graphics::RoadRenderMesh direct;
    (void)graphics::append_parcel_life_dressing(direct,lot,entity,entity.variation_seed,{},0,production);
    same_mesh(tile.mesh,direct,"production worker/synchronous planner parity");
}
void construction(const assets::GrowableBuildingCatalog& catalog,const House& h,const building::ParcelBuildingPersistentState& state,
    const std::filesystem::path& assets_root) {
    auto staged=state;
    staged.buildings.front().lifecycle=building::BuildingLifecycleState::UnderConstruction;
    staged.buildings.front().construction_started_tick=1;staged.buildings.front().construction_duration=160;
    staged.parcels.front().development_state=building::ParcelDevelopmentState::UnderConstruction;
    staged.metrics.state_hash=0;
    building::ParcelBuildingSystem site(1);site.set_growable_asset_catalog(&catalog);
    check(site.restore_persistent_state(staged),"construction fixture restore");
    graphics::RoadRenderMesh furniture;
    const auto& parcel=site.parcels().front();const auto& entity=site.buildings().front();
    check(graphics::append_parcel_life_dressing(furniture,parcel,entity,entity.variation_seed,{},0,context(h,parcel.footprint)).props==0 &&
        furniture.vertices.empty(),"construction site omits finished household furniture");
    double previous=0;
    for(std::uint64_t tick:{1,81,159}) {
        graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;std::string error;
        check(graphics::build_growable_building_mesh(site,catalog,assets_root,nullptr,tick,mesh,&metrics,&error,{},graphics::GrowableMeshLayer::FarBase),error);
        check(metrics.construction_proxies==1 && !mesh.vertices.empty(),"Far cache preserves construction proxy");
        inspect(mesh,h);
        double height=0;for(const auto& v:mesh.vertices)height=std::max(height,double(v.position[1]));
        check(height>previous+.1,"construction proxy advances between stages");previous=height;
    }
}
void export_production(const assets::GrowableBuildingCatalog& catalog,const std::filesystem::path& root,
    const std::filesystem::path& output) {
    std::filesystem::create_directories(output);
    unsigned failed=0;
    for(const auto& h:houses) {
        try {
        const auto& a=catalog.assets()[h.slot];const auto spec=*building::direct_building_spec(a);
        building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
        const building::ParcelFootprint footprint{0,0,spec.width,spec.depth,0};
        const auto ref=world.create_direct_building(0,1,footprint,1,a.revision,spec.base_cost,1);
        check(ref.id!=0,"production export placement");
        const auto& entity=*world.find(ref);const auto& lot=*world.find(entity.parcel);
        std::string error;
        check(assets::save_document(output/("house-"+std::to_string(h.slot)+".massetproj"),a.document,&error),error);
        for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
            graphics::RoadRenderMesh mesh;graphics::GrowableBuildingMeshMetrics metrics;
            check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,mesh,&metrics,&error,{},layer),error);
            check(metrics.authored_buildings==1 && metrics.skipped_limits==0,"production export emits selected mesh");
            const bool far=layer==graphics::GrowableMeshLayer::FarBase,near=layer==graphics::GrowableMeshLayer::Combined;
            if(!far) {
                auto ctx=context(h,footprint);ctx.detail_density=near?1.F:.5F;
                graphics::photo_detached_lot::append(mesh,lot,ctx,0,entity.variation_seed);
            }
            const std::string name=far?"far":near?"near":"compact";
            export_mesh(mesh,output/("house-"+std::to_string(h.slot)+"-"+name+".mesh"));
        }
        }catch(const std::exception& e){++failed;std::cerr<<"house "<<h.slot<<" export: "<<e.what()<<'\n';}
    }
    check(failed==0,"production export failures: "+std::to_string(failed));
    std::cout<<"Exported production meshes only; validation requires the ordinary review invocation.\n";
}
} // namespace

int main(int argc,char** argv)try {
    check(argc==2 || argc==3 || (argc==4 && std::string(argv[3])=="--export-only"),
        "usage: photo_detached_review assets [output [--export-only]]");
    const std::filesystem::path root=argv[1];
    const std::filesystem::path output=argc>=3?std::filesystem::path(argv[2]):std::filesystem::temp_directory_path();
    if(argc>=3)std::filesystem::create_directories(output);
    assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    if(argc==4){export_production(catalog,root,output);return 0;}
    catalog_and_archives(catalog);
    std::string error;
    unsigned failed=0;
    for(const auto& h:houses) {
        try {
        std::cout<<"review house "<<h.slot<<" "<<catalog.assets()[h.slot].document.name<<'\n';
        const auto& a=catalog.assets()[h.slot];
        const auto project=output/("house-"+std::to_string(h.slot)+(argc==3?"":"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))+".massetproj");
        editable_roundtrip(a,project);if(argc!=3)std::filesystem::remove(project);
        legacy_save(catalog,h);natural_selection(catalog,h);natural_fitted_mesh(catalog,h,root);
        const auto spec=*building::direct_building_spec(a);
        check(spec.completed_photo_detached==static_cast<int>(h.slot) && !spec.completed_piloti && !spec.completed_townhouse,
            "individual direct-construction contract");
        check(spec.floors==2,"existing low-residential economic floor default preserved");
        check(std::abs(spec.width-h.width)<.001 && std::abs(spec.depth-h.depth)<.001 &&
            std::abs(spec.base_cost-spec.width*spec.depth*.55*spec.floors*(1+double(spec.density)*.35))<1e-8,
            "authoritative complete-footprint price");
        graphics::RoadRenderMesh full,compact,detail;
        check(graphics::build_asset_preview_mesh(root,a.document,full,&error),error);
        graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
        check(graphics::build_asset_preview_mesh(root,a.document,compact,&error,limits),error);
        limits.compact_facade_panels=false;limits.facade_detail_only=true;
        check(graphics::build_asset_preview_mesh(root,a.document,detail,&error,limits),error);
        inspect(full,h);inspect(compact,h);if(!detail.vertices.empty())inspect(detail,h);
        routes(full,h);
        check(full.indices.size()==compact.indices.size()+detail.indices.size(),"compact and detail complementary topology");
        check(full.vertices.size()<=20000 && compact.vertices.size()<10000,"body near/compact budgets");
        for(double rotation:{0.,.37,std::numbers::pi*.5,std::numbers::pi}) {
            building::ParcelBuildingSystem world(1);world.set_growable_asset_catalog(&catalog);
            const building::ParcelFootprint footprint{0,0,spec.width,spec.depth,rotation};
            int charges=0;double charged=0;
            const auto commit=[&](double quote,bool pay=true) {return building::commit_direct_building(world,catalog,
                building::direct_building_key(a.revision),footprint,0,1,1,1,quote,10000,1,
                []{return true;},[&](double cost){++charges;charged=cost;return pay;});};
            check(!commit(spec.base_cost+1).id && charges==0 && world.buildings().empty(),"stale price rejected before charge");
            check(!commit(spec.base_cost,false).id && charges==1 && world.buildings().empty(),"failed charge rolls back complete placement");
            charges=0;
            const auto ref=commit(spec.base_cost);
            check(ref.id && charges==1 && charged==spec.base_cost && world.validate_invariants(),"paid full-size direct placement");
            check(!commit(spec.base_cost).id && charges==1,"overlap rejected without charge");
            const auto entity=*world.find(ref);const auto lot=*world.find(entity.parcel);const auto binding=*world.asset_binding(ref.id);
            check(binding.revision==a.revision && binding.scale==1 && binding.offset_x==0 && binding.offset_z==0 && binding.player_placed,
                "saved immutable real-size placement binding");
            std::vector<std::uint8_t> bytes;building::ParcelBuildingPersistentState saved;
            check(persistence::encode_building_state(world.capture_persistent_state(),bytes) && persistence::decode_building_state(bytes,saved),"direct save encoding");
            building::ParcelBuildingSystem loaded(1);loaded.set_growable_asset_catalog(&catalog);
            check(loaded.restore_persistent_state(saved) && loaded.validate_invariants(),"direct save restore");
            check(loaded.asset_binding(ref.id)->revision==a.revision && loaded.find(ref)->variation_seed==entity.variation_seed &&
                loaded.find(loaded.find(ref)->parcel)->footprint.rotation==rotation,"save retains revision, seed and rotation");
            if(lot.area<120.) {
                auto forged=saved;forged.asset_bindings.front().player_placed=false;forged.metrics.state_hash=0;
                check(!loaded.restore_persistent_state(forged),"small-site minimum-area exception requires paid binding");
            }
            check(loaded.demolish(ref) && loaded.restore_persistent_state(loaded.capture_persistent_state()),"demolition remnant reload");
            props(h,world,catalog,ref,lot,entity);
            for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}) {
                graphics::RoadRenderMesh placed;graphics::GrowableBuildingMeshMetrics metrics;
                check(graphics::build_growable_building_mesh(world,catalog,root,nullptr,1,placed,&metrics,&error,{},layer),error);
                check(metrics.authored_buildings==1 && metrics.skipped_limits==0 && metrics.missing_revisions==0,"actual production mesh placement");
                graphics::transform_asset_preview_mesh(placed,0,0,0,-rotation);inspect(placed,h);
                const bool far=layer==graphics::GrowableMeshLayer::FarBase;
                const bool near=layer==graphics::GrowableMeshLayer::Combined;
                check(placed.vertices.size()<(near?20001U:10000U),"production LOD body budget");
                if(!far) {
                    placed.structural_values.resize(placed.vertices.size(),0);
                    auto local=lot;local.footprint.rotation=0;
                    auto ctx=context(h,local.footprint);ctx.detail_density=near?1.F:.5F;
                    graphics::photo_detached_lot::append(placed,local,ctx,0,entity.variation_seed);inspect(placed,h);routes(placed,h);
                }
                if(rotation==0) {
                    const std::string name=far?"far":near?"near":"compact";
                    std::cout<<"house-"<<h.slot<<' '<<name<<" body="<<(far?placed.vertices.size():near?full.vertices.size():compact.vertices.size())
                        <<" total="<<placed.vertices.size()<<" triangles="<<placed.indices.size()/3<<'\n';
                    if(argc==3)export_mesh(placed,output/("house-"+std::to_string(h.slot)+"-"+name+".mesh"));
                }
            }
            if(rotation==0)construction(catalog,h,saved,root);
        }
        }catch(const std::exception& e){++failed;std::cerr<<"house "<<h.slot<<" review: "<<e.what()<<'\n';}
    }
    check(failed==0,"house review failures: "+std::to_string(failed));
    std::cout<<"PASS: 78 unchanged hashes, four exact archives, catalog identity, editable roundtrips, legacy fitting, natural selection, price/overlap/save, rotations, support/clipping, cache/worker parity, production LOD and construction stages\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
