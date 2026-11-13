#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/assets/high_office_rebuilds.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/asset_builder.h"
#include "engine/assets/asset_command.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/assets/industrial_interiors.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/kansa_building_rebuild.h"
#include "engine/assets/business_identity.h"
#include "engine/assets/japan_large_facilities.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/graphics/asset_preview.h"
#include "builtin_catalog_fixture.h"
#include "engine/assets/photo_building_sites.h"
#include "engine/graphics/asset_sky_visibility.h"
#include "engine/graphics/day_night.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/graphics/street_lighting.h"
#include "shader_source_contract.h"

#include <iostream>
#include <chrono>
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <limits>

namespace {
using metroplex::assets::AssetDocument;
using metroplex::graphics::AssetPreviewLimits;
using metroplex::graphics::RoadRenderMesh;

#define CHECK(expression) do { if (!(expression)) { std::cerr << "asset preview check failed at line " << __LINE__ << ": " << #expression << '\n'; return 1; } } while (false)

std::filesystem::path write_obj(const std::filesystem::path& root, const std::string& name, const std::string& body) {
    std::filesystem::create_directories(root / "models");
    const auto path = root / "models" / name;
    std::ofstream(path) << body;
    return path;
}
AssetDocument document(std::string path) {
    AssetDocument d{}; d.id = metroplex::assets::make_test_asset_uuid(7); d.name = "preview"; d.mesh_path = std::move(path); d.transform.size = 1.0F; return d;
}
bool loads(const std::filesystem::path& root, AssetDocument d, RoadRenderMesh& mesh, std::string* error = nullptr, AssetPreviewLimits limits = {}) {
    return metroplex::graphics::load_asset_preview_obj(root, d, mesh, error, limits);
}
std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    // Source contracts describe HLSL tokens, independent of checkout EOLs.
    text.erase(std::remove(text.begin(),text.end(),'\r'),text.end());
    return text;
}

// main.cpp is split into textual parts; contract checks read it as one source.
std::string read_app_source(const std::filesystem::path& root) {
    auto text=read_text(root/"engine"/"app"/"main.cpp");
    const std::string prefix="#include \"engine/app/main_parts/";
    for(auto at=text.find(prefix);at!=std::string::npos;at=text.find(prefix,at)) {
        const auto end=text.find('"',at+prefix.size());
        const auto part=text.substr(at+prefix.size(),end-at-prefix.size());
        text.replace(at,end+1-at,read_text(root/"engine"/"app"/"main_parts"/part));
    }
    return text;
}
bool same_render_mesh(const RoadRenderMesh& a,const RoadRenderMesh& b) {
    if(a.indices!=b.indices || a.vertices.size()!=b.vertices.size())return false;
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        if(!std::equal(std::begin(x.position),std::end(x.position),std::begin(y.position)) ||
            !std::equal(std::begin(x.color),std::end(x.color),std::begin(y.color)) ||
            !std::equal(std::begin(x.road_coordinates),std::end(x.road_coordinates),std::begin(y.road_coordinates)) ||
            x.road_profile!=y.road_profile || x.road_flags!=y.road_flags || x.asset_material!=y.asset_material ||
            x.authored_texture_id!=y.authored_texture_id)return false;
    }
    return true;
}
struct TemporalHistoryBounds {
    float minimum;
    float maximum;
    float clipped;
};
TemporalHistoryBounds temporal_history_bounds(
    const std::array<float,9U>& neighborhood,float history) {
    const auto [minimum,maximum]=std::minmax_element(
        neighborhood.begin(),neighborhood.end());
    float sum=0.0F, square_sum=0.0F;
    for (const float sample:neighborhood) {
        sum+=sample;
        square_sum+=sample*sample;
    }
    const float mean=sum/9.0F;
    const float sigma=std::sqrt(std::max(0.0F,square_sum/9.0F-mean*mean));
    const float lower=std::max(*minimum,mean-sigma*1.25F);
    const float upper=std::min(*maximum,mean+sigma*1.25F);
    return {lower,upper,std::clamp(history,lower,upper)};
}
double cinema_height_optical_length(double distance,double eye_height,double surface_height) {
    constexpr double scale_height=1800.0;
    const double start=std::clamp(eye_height,-100.0,12000.0);
    const double end=std::clamp(surface_height,-100.0,12000.0);
    const double delta=(end-start)/scale_height;
    const double density=std::exp(-start/scale_height);
    const double average=std::abs(delta)<1.0e-8 ? density :
        density*(1.0-std::exp(-delta))/delta;
    return std::max(0.0,distance)*std::max(0.0,average);
}
AssetDocument procedural_document(metroplex::assets::AssetObjectKind kind) {
    AssetDocument d{}; d.id=metroplex::assets::make_test_asset_uuid(71); d.name="procedural";
    d.materials.push_back({"Facade","",.1F,.7F,0.0F});
    d.materials.push_back({"Roof","",.2F,.8F,0.0F});
    metroplex::assets::AssetObject object; object.id=1U; object.name="shape"; object.kind=kind;
    object.dimensions={4.0F,6.0F,8.0F}; object.position={0.0F,3.0F,0.0F};
    object.face_materials={0U,0U,0U,0U,1U,0U}; d.objects.push_back(object); return d;
}
}

int main(int argc,char** argv) {
    const bool source_only=argc==2 && std::string(argv[1])=="--source-only";
    const bool utilities_only=argc==2 && std::string(argv[1])=="--utilities-only";
    const bool geometry_only=argc==2 && std::string(argv[1])=="--geometry-only";
    const auto sky_case=[&]() -> int {
    {
        using V=std::array<float,3>;
        metroplex::graphics::RoadRenderMesh room;
        const auto quad=[](metroplex::graphics::RoadRenderMesh& mesh,std::array<V,4> p,float alpha,std::uint32_t material=0U){
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto& a:p)mesh.vertices.push_back({{a[0],a[1],a[2]},{1,1,1,alpha},{},0,0,material});
            mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
        };
        quad(room,{{V{-1,0,0},V{1,0,0},V{1,0,-2},V{-1,0,-2}}},2);
        auto open=room;auto result=metroplex::graphics::bake_asset_sky_visibility(open);
        CHECK(result.vertices==4 && result.rays==128);
        for(const auto&v:open.vertices)CHECK(v.color[3]==3.F);
        quad(room,{{V{-1,1,0},V{1,1,0},V{1,1,-2},V{-1,1,-2}}},1);
        quad(room,{{V{-1,0,-2},V{1,0,-2},V{1,1,-2},V{-1,1,-2}}},1);
        quad(room,{{V{-1,0,0},V{-1,0,-2},V{-1,1,-2},V{-1,1,0}}},1);
        quad(room,{{V{1,0,0},V{1,0,-2},V{1,1,-2},V{1,1,0}}},1);
        auto geometry=room;auto shaded=room;metroplex::graphics::bake_asset_sky_visibility(shaded);
        const float front=(shaded.vertices[0].color[3]+shaded.vertices[1].color[3])*.5F;
        const float back=(shaded.vertices[2].color[3]+shaded.vertices[3].color[3])*.5F;
        CHECK(front>back+.05F); // actual open aperture, independent of camera
        auto glazed=room;quad(glazed,{{V{-1,0,0},V{1,0,0},V{1,1,0},V{-1,1,0}}},1,0x40000080U);
        metroplex::graphics::bake_asset_sky_visibility(glazed);
        for(unsigned i=0;i<4;++i)CHECK(glazed.vertices[i].color[3]==shaded.vertices[i].color[3]);
        quad(room,{{V{-1,0,0},V{1,0,0},V{1,1,0},V{-1,1,0}}},1);
        metroplex::graphics::bake_asset_sky_visibility(room);
        for(unsigned i=0;i<4;++i)CHECK(room.vertices[i].color[3]<2.01F);
        CHECK(shaded.indices==geometry.indices && shaded.vertices.size()==geometry.vertices.size());
        for(std::size_t i=0;i<geometry.vertices.size();++i){
            for(unsigned k=0;k<3;++k)CHECK(shaded.vertices[i].position[k]==geometry.vertices[i].position[k] && shaded.vertices[i].color[k]==geometry.vertices[i].color[k]);
            if(i>=4)CHECK(shaded.vertices[i].color[3]==geometry.vertices[i].color[3]);
        }
    }
        return 0;
    };
    const auto sky_result=(source_only || utilities_only) ? 0 : sky_case();
    if(argc==2 && std::string(argv[1])=="--sky-visibility-only")return sky_result;
    if(sky_result && ((argc==4 && std::string(argv[1])=="--floor-shadow-query") ||
        (argc==3 && std::string(argv[1])=="--sky-catalog-audit")))return sky_result;
    if(argc==4 && std::string(argv[1])=="--floor-shadow-query") {
        metroplex::assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        RoadRenderMesh mesh;std::string error;
        CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(catalog,argv[2],46U,1U,mesh,nullptr,&error));
        metroplex::graphics::asset_sky_detail::SkyMesh scene(mesh);
        const auto solar=metroplex::graphics::evaluate_solar_lighting(12.F);
        std::cerr<<"geometry vertices="<<mesh.vertices.size()<<" indices="<<mesh.indices.size()<<" sun="<<solar.direction[0]<<','<<solar.direction[1]<<','<<solar.direction[2]<<'\n';
        std::ifstream points(argv[3]);float x,y,z;char comma;
        while(points>>x>>comma>>y>>comma>>z) {
            const bool blocked=scene.blocked({x,y+.025F,z},solar.direction);
            std::cout<<x<<','<<y<<','<<z<<','<<blocked<<'\n';
        }
        return 0;
    }
    if(argc==3 && std::string(argv[1])=="--sky-catalog-audit") {
        const auto builtins=metroplex::assets::make_builtin_growable_buildings(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        for(const auto slot:{46U,60U}) {
            RoadRenderMesh mesh;std::string error;
            const auto generation_start=std::chrono::steady_clock::now();
            CHECK(metroplex::graphics::build_asset_preview_mesh(argv[2],builtins[slot].document,mesh,&error));
            const double generation_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-generation_start).count();
            std::vector<double> bake_ms;
            for(unsigned repeat=0;repeat<21;++repeat){
                const auto start=std::chrono::steady_clock::now();
                const auto result=metroplex::graphics::bake_asset_sky_visibility(mesh);
                CHECK(result.rays==result.vertices*32);
                bake_ms.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            }
            std::sort(bake_ms.begin(),bake_ms.end());
            const auto triangles=mesh.indices.size()/3;
            const auto temporary_upper=triangles*(sizeof(metroplex::graphics::asset_sky_detail::Triangle)+2*sizeof(metroplex::graphics::asset_sky_detail::Node))+mesh.vertices.size()*(sizeof(std::array<float,3>)+sizeof(unsigned));
            std::cout<<"cost "<<slot<<" generation_ms="<<generation_ms<<" bake_median_ms="<<bake_ms[10]<<" bake_p95_ms="<<bake_ms[19]<<" temporary_upper_bytes="<<temporary_upper<<" existing_mesh_bytes="<<(mesh.vertices.capacity()*sizeof(mesh.vertices.front())+mesh.indices.capacity()*sizeof(mesh.indices.front()))<<'\n';
            std::size_t count=0;float min=1,max=0;
            for(const auto&v:mesh.vertices)if(v.color[3]>=1.99F){
                ++count;min=std::min(min,v.color[3]-2);max=std::max(max,v.color[3]-2);
            }
            for(const bool detail:{false,true}) {
                AssetPreviewLimits limits;limits.facade_detail_only=detail;limits.compact_facade_panels=!detail;
                RoadRenderMesh lod;
                const auto lod_start=std::chrono::steady_clock::now();
                CHECK(metroplex::graphics::build_asset_preview_mesh(argv[2],builtins[slot].document,lod,&error,limits));
                std::cout<<"lod_cost "<<slot<<" detail="<<detail<<" generation_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-lod_start).count()<<'\n';
                for(const auto&v:lod.vertices)if(v.color[3]>=1.99F) {
                    const auto same=std::find_if(mesh.vertices.begin(),mesh.vertices.end(),[&](const auto&f){
                        return f.color[3]>=1.99F && std::equal(std::begin(v.position),std::end(v.position),std::begin(f.position)) && std::abs(v.color[3]-f.color[3])<.000001F;
                    });
                    CHECK(same!=mesh.vertices.end());
                }
            }
            std::cout<<"slot="<<slot<<" receiver_vertices="<<count<<" min_sky="<<min<<" max_sky="<<max<<'\n';
            for(const auto&v:mesh.vertices)if(v.color[3]>=1.99F)
                std::cout<<"sample "<<slot<<' '<<v.position[0]<<' '<<v.position[1]<<' '<<v.position[2]<<' '<<v.color[3]-2<<'\n';
        }
        return 0;
    }

    const auto geometry_case=[&]() -> int {
    // Public glazing and fixtures must survive mesh compilation distinctly
    // from randomly occupied rooms. A similarly configured ordinary pane or
    // alpha-masked asset must not acquire the architectural lighting contract.
    for (const std::string name : {"Metropolitan public glazing lobby 16",
            "Metropolitan continuous emission soffit 18", "Ordinary glazing"}) {
        for (bool masked : {false, true}) {
            auto d = procedural_document(metroplex::assets::AssetObjectKind::Box);
            d.materials.resize(1); d.materials[0].name = name;
            d.materials[0].alpha_mode = masked ? metroplex::assets::AssetAlphaMode::Mask :
                metroplex::assets::AssetAlphaMode::Opaque;
            // Mask materials require an image; untextured masks are invalid
            // documents before the renderer can evaluate their semantic name.
            if (masked) d.materials[0].texture = "concrete001";
            d.objects[0].face_materials.fill(0U);
            RoadRenderMesh mesh; std::string error;
            CHECK(metroplex::graphics::build_asset_preview_mesh(
                std::filesystem::current_path()/"bin/assets", d, mesh, &error));
            CHECK(!mesh.vertices.empty());
            for (const auto& v : mesh.vertices) {
                const auto flags = v.asset_material;
                CHECK(((flags & metroplex::graphics::architectural_lighting_material_marker) != 0U) ==
                    (!masked && name.starts_with("Metropolitan")));
                CHECK(((flags & metroplex::graphics::public_glazing_material_marker) != 0U) ==
                    (!masked && name.starts_with("Metropolitan public")));
                CHECK((flags & metroplex::graphics::storefront_glazing_material_marker) == 0U);
                CHECK((flags & 1U) == (masked ? 1U : 0U));
            }
        }
    }
    // Exact production height transform: an unrelated triangle prefix breaks
    // six-index alignment, and ordinary backing vertices must remain ordinary.
    CHECK(metroplex::graphics::is_japanese_sign_texture(110U));
    CHECK(metroplex::graphics::is_japanese_sign_texture(115U));
    CHECK(!metroplex::graphics::is_japanese_sign_texture(116U));
    for(unsigned texture:{46U,47U,48U,49U,50U,51U,52U,53U,58U,59U,60U,61U,62U,63U,64U,65U,66U,67U,68U,69U,70U,71U,72U,73U,102U,103U}) {
        RoadRenderMesh source;
        source.vertices.resize(3);source.indices={0,1,2};source.structural_values.resize(3);
        const double aspect=texture>=70U?.25:4.;
        metroplex::graphics::append_japanese_sign_face(source,1,3,2,aspect,1,.71,texture,{1,1,1,1},aspect);
        const auto centers=metroplex::graphics::japanese_sign_face_centers(source);
        for(unsigned i=0;i<3;++i) CHECK(!std::isfinite(centers[i]));
        for(unsigned i=3;i<7;++i) CHECK(std::abs(centers[i]-3.5F)<1e-6F);
        auto shared=source;shared.indices.insert(shared.indices.end(),{3U,1U,2U});
        const auto shared_centers=metroplex::graphics::japanese_sign_face_centers(shared);
        for(unsigned i=3;i<7;++i) CHECK(!std::isfinite(shared_centers[i]));
        for(float height:{.86F,1.18F}) for(float vertical:{1.F,2.60F}) for(float scale:{.75F,1.25F}) {
            CHECK(metroplex::graphics::japanese_sign_world_height(12.3F,centers[0],scale,height,vertical,7.F)==
                7.F+12.3F*scale*height*vertical);
            auto world=source;
            for(std::size_t i=0;i<world.vertices.size();++i) {
                auto& v=world.vertices[i];
                v.position[0]*=scale;v.position[2]*=scale;
                v.position[1]=metroplex::graphics::japanese_sign_world_height(v.position[1],centers[i],scale,height,vertical,7.F);
                for(float p:v.position) CHECK(std::isfinite(p));
                CHECK(v.road_flags==source.vertices[i].road_flags && v.road_coordinates[0]==source.vertices[i].road_coordinates[0] &&
                    v.road_coordinates[1]==source.vertices[i].road_coordinates[1]);
            }
            const auto& a=world.vertices[3];const auto& b=world.vertices[4];const auto& c=world.vertices[5];
            CHECK(std::abs(std::hypot(a.position[0]-b.position[0],a.position[2]-b.position[2])/
                (c.position[1]-b.position[1])-aspect)<.00002);
            CHECK(world.vertices.size()==source.vertices.size() && world.indices==source.indices);
            CHECK(std::abs((a.position[1]+c.position[1])*.5F-(7.F+3.5F*scale*height*vertical))<.00001F);
        }
    }
    for(const double aspect:{4.0,.25}) for(const double rotation:{0.0,.71,1.57}) {
        RoadRenderMesh sign;
        metroplex::graphics::append_japanese_sign_face(sign,2,3,5,3.2,1.2,rotation,58,{1,1,1,1},aspect);
        CHECK(sign.vertices.size()==4 && sign.indices.size()==6);
        const auto& a=sign.vertices[0];const auto& b=sign.vertices[1];const auto& c=sign.vertices[2];
        const double width=std::hypot(b.position[0]-a.position[0],b.position[2]-a.position[2]);
        const double height=c.position[1]-b.position[1];
        CHECK(std::abs(width/height-aspect)<.00001 && width<=3.20001 && height<=1.20001);
        CHECK(std::abs((a.position[0]+c.position[0])*.5-2)<.00001);
        CHECK(std::abs((a.position[1]+c.position[1])*.5-3.6)<.00001);
        CHECK(std::abs((a.position[2]+c.position[2])*.5-5)<.00001);
    }
    const auto atmosphere_extinction=[](double distance,double eye,double surface,
        double strength,double rain) {
        const double sigma=.000022+(.000040-.000022)*std::clamp(strength,0.0,1.0)+
            rain*.000090;
        return 1.0-std::exp(-cinema_height_optical_length(distance,eye,surface)*sigma);
    };
    const double near_clear=atmosphere_extinction(100.0,80.0,20.0,.5,0.0);
    const double far_clear=atmosphere_extinction(6000.0,1100.0,50.0,.5,0.0);
    CHECK(near_clear<.01 && far_clear>near_clear && far_clear<.22);
    CHECK(atmosphere_extinction(5000.0,3000.0,3000.0,.5,0.0)<
        atmosphere_extinction(5000.0,100.0,100.0,.5,0.0));
    CHECK(atmosphere_extinction(3000.0,500.0,50.0,.5,1.0)>
        atmosphere_extinction(3000.0,500.0,50.0,.5,0.0));
    const double whole=cinema_height_optical_length(6000.0,1000.0,100.0);
    const double segmented=cinema_height_optical_length(2400.0,1000.0,640.0)+
        cinema_height_optical_length(3600.0,640.0,100.0);
    CHECK(std::abs(whole-segmented)<whole*1.0e-9);
    // Landmark scaling must preserve existing cities and remain bounded even
    // when a loaded save contains an unexpectedly large floor count.
    using metroplex::graphics::growable_skyline_vertical_scale;
    for (std::uint16_t floors=0; floors<=56; ++floors) {
        const float previous=floors>=40
            ? std::min(1.70F,1.15F+static_cast<float>(floors-40)*0.035F) : 1.0F;
        CHECK(std::abs(growable_skyline_vertical_scale(floors)-previous)<0.00001F);
    }
    CHECK(growable_skyline_vertical_scale(58)>growable_skyline_vertical_scale(56));
    CHECK(growable_skyline_vertical_scale(64)>growable_skyline_vertical_scale(58));
    CHECK(growable_skyline_vertical_scale(72)>growable_skyline_vertical_scale(64));
    CHECK(growable_skyline_vertical_scale(65535)<=2.60F);
    using metroplex::graphics::growable_authored_vertical_scale;
    for (const auto floors:{std::uint16_t{3},std::uint16_t{24},std::uint16_t{39}})
        CHECK(growable_authored_vertical_scale(floors,46.F,1.2F,1.18F,true)==
            growable_skyline_vertical_scale(floors));
    CHECK(growable_authored_vertical_scale(72,46.F,1.2F,1.18F,false)==
        growable_skyline_vertical_scale(72));
    for (const auto height:{46.F,95.F}) for (const auto scale:{.75F,1.2F,2.F})
        for (const auto variation:{.86F,1.18F}) {
            const auto vertical=growable_authored_vertical_scale(72,height,scale,variation,true);
            CHECK(height*scale*variation*vertical<=height*1.20F+.001F);
            CHECK(vertical>0.F && vertical<=growable_skyline_vertical_scale(72));
        }
    const auto root = std::filesystem::temp_directory_path() / "metroplex_asset_preview_tests";
    std::error_code ec; std::filesystem::remove_all(root, ec); std::filesystem::create_directories(root);
    const auto tri_path = write_obj(root, "tri.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\n vn 0 0 1\nf 1//1 2//1 3//1\n");
    const auto quad = write_obj(root, "quad.obj", "v 0 0 0\nv 1 0 0\nv 1 0 1\nv 0 0 1\nf 1 2 3 4\n");
    const auto negative = write_obj(root, "negative.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf -3 -2 -1\n");
    const auto malformed = write_obj(root, "malformed.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1x 2 3\n");
    const auto out_of_range = write_obj(root, "range.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n");
    const auto degenerate = write_obj(root, "degenerate.obj", "v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\n");
    const auto nonfinite = write_obj(root, "nonfinite.obj", "v 0 0 nan\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

    RoadRenderMesh mesh{}; std::string error;
    {
        using namespace metroplex::assets;
        auto park=document("");
        const std::array<float,3> start{2.F,.07F,3.F},end{5.F,.07F,7.F};
        CHECK(append_building_component(park,AssetObjectKind::BronzeRail,start,end,0.F,&error));
        CHECK(append_building_component(park,AssetObjectKind::ParkBench,{0.F,.07F,0.F},{},90.F,&error));
        const auto rail=park.objects.front();
        CHECK(std::abs(rail.dimensions[0]-5.F)<.001F);
        CHECK(rail.position[0]==3.5F && rail.position[2]==5.F);
        auto moved=rail;
        CHECK(!position_building_component(moved,start,{5.F,.5F,7.F},0.F));
        CHECK(position_building_component(moved,start,{8.F,.07F,11.F},0.F));
        CHECK(moved.dimensions[0]==10.F && building_component_parts(moved).count>building_component_parts(rail).count);
        const auto project=root/"park.massetproj";
        CHECK(save_document(project,park,&error));
        AssetDocument loaded;
        CHECK(load_document(project,loaded,&error) && deterministic_hash(loaded)==deterministic_hash(park));
        std::vector<std::byte> bytes;
        AssetRevision ref{park.id,1};
        CHECK(encode_runtime(loaded,ref,bytes,&error) && decode_runtime(bytes,loaded,ref,&error));
        CHECK(loaded.objects.front().kind==AssetObjectKind::BronzeRail);
        RoadRenderMesh full,body,detail;
        AssetPreviewLimits compact; compact.compact_facade_panels=true;
        AssetPreviewLimits near; near.facade_detail_only=true;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,loaded,full,&error));
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,loaded,body,&error,compact));
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,loaded,detail,&error,near));
        CHECK(!body.indices.empty() && !detail.indices.empty() &&
            body.indices.size()+detail.indices.size()==full.indices.size());
    }
    // Matching theme/use and familiar part names do not opt user models into
    // the new aperture-wall topology. Preserve all six faces without its marker.
    for(const auto* name : {"Living room glazing","Side window surround jambs",
                           "Upper front meeting rail","Timber entrance door"}) {
        auto user_home=procedural_document(metroplex::assets::AssetObjectKind::Box);
        user_home.growable.theme="japan";
        user_home.growable.use=metroplex::assets::GrowableBuildingUse::Residential;
        user_home.growable.density=metroplex::assets::GrowableBuildingDensity::Low;
        user_home.objects.front().name=name;
        user_home.objects.front().dimensions={1.2F,1.6F,.08F};
        user_home.objects.front().position={0,2,3};
        RoadRenderMesh user_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,user_home,user_mesh,&error));
        CHECK(user_mesh.vertices.size()==24U && user_mesh.indices.size()==36U);
    }
    // Distant facade panels keep their outward surface and material, in all
    // four orientations, while reducing a 24-vertex box to one 4-vertex panel.
    for (int side=0; side<4; ++side) {
        auto panel=procedural_document(metroplex::assets::AssetObjectKind::Box);
        auto& object=panel.objects.front();
        object.dimensions={1.2F,1.6F,.08F};
        object.rotation_degrees[1]=static_cast<float>(side)*90.0F;
        const float angle=static_cast<float>(side)*1.57079632679F;
        object.position={5.0F*std::sin(angle),3.0F,5.0F*std::cos(angle)};
        RoadRenderMesh full, compact;
        AssetPreviewLimits limits; limits.compact_facade_panels=true;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,panel,full,&error));
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,panel,compact,&error,limits));
        CHECK(full.vertices.size()==24U && compact.vertices.size()==4U);
        for (const auto& vertex:compact.vertices) {
            const auto found=std::find_if(full.vertices.begin(),full.vertices.end(),[&](const auto& other) {
                return std::equal(std::begin(vertex.position),std::end(vertex.position),std::begin(other.position)) &&
                    vertex.asset_material==other.asset_material;
            });
            CHECK(found!=full.vertices.end());
        }
    }
    CHECK(loads(root, document("models/tri.obj"), mesh, &error) && mesh.indices.size() == 3U);
    RoadRenderMesh repeat{}; CHECK(loads(root, document("models/tri.obj"), repeat) && repeat.indices == mesh.indices && repeat.vertices.size() == mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        for (std::size_t c = 0; c < 3U; ++c) CHECK(mesh.vertices[i].position[c] == repeat.vertices[i].position[c]);
        for (std::size_t c = 0; c < 4U; ++c) CHECK(mesh.vertices[i].color[c] == repeat.vertices[i].color[c]);
        CHECK(mesh.vertices[i].road_profile == repeat.vertices[i].road_profile &&
            mesh.vertices[i].road_flags == repeat.vertices[i].road_flags &&
            mesh.vertices[i].asset_material == repeat.vertices[i].asset_material);
    }
    CHECK(loads(root, document("models/quad.obj"), mesh) && mesh.indices.size() == 6U);
    RoadRenderMesh world_transform{};
    world_transform.vertices.resize(1U);
    world_transform.vertices[0].position[0] = 2.0F;
    world_transform.vertices[0].position[1] = 3.0F;
    world_transform.vertices[0].position[2] = 4.0F;
    metroplex::graphics::transform_asset_preview_mesh(world_transform, 10.0, 1.0, 20.0,
        3.14159265358979323846 * 0.5);
    CHECK(std::abs(world_transform.vertices[0].position[0] - 6.0F) < 1.0e-5F);
    CHECK(std::abs(world_transform.vertices[0].position[1] - 4.0F) < 1.0e-5F);
    CHECK(std::abs(world_transform.vertices[0].position[2] - 22.0F) < 1.0e-5F);
    CHECK(loads(root, document("models/negative.obj"), mesh) && mesh.indices.size() == 3U);
    for (const auto& path : {malformed, out_of_range, degenerate, nonfinite}) { RoadRenderMesh unchanged{}; unchanged.indices = {9U, 8U, 7U}; const auto before = unchanged.indices; CHECK(!loads(root, document(std::filesystem::relative(path, root).string()), unchanged)); CHECK(unchanged.indices == before); }
    auto unsafe = document(tri_path.string()); CHECK(!loads(root, unsafe, mesh));
    auto traversal = document("../tri.obj"); CHECK(!loads(root, traversal, mesh));
    auto transform = document("models/tri.obj"); transform.transform.size = 2.0F; transform.transform.ground_offset = 3.0F; transform.transform.orientation_degrees = 90.0F; CHECK(loads(root, transform, mesh)); CHECK(std::abs(mesh.vertices[0].position[1] - 3.0F) < 1.0e-5F); CHECK(std::abs(mesh.vertices[1].position[0]) < 1.0e-5F && std::abs(mesh.vertices[1].position[2] - 2.0F) < 1.0e-5F);
    auto material = document("models/tri.obj"); material.materials.push_back({"preview", "", 1.0F, 0.0F, 1.0F}); CHECK(loads(root, material, mesh)); CHECK((mesh.vertices.front().road_flags & 0x80000000U) != 0U); CHECK((mesh.vertices.front().road_flags & 0xffU) == 255U); CHECK(((mesh.vertices.front().road_flags >> 8U) & 0xffU) == 0U); CHECK(((mesh.vertices.front().road_flags >> 16U) & 0xffU) == 255U);
    // Emission is displayed in a normalized 0..1 preview channel; authored
    // values above one (up to the document's 1000 limit) intentionally clamp.
    for (const float emission : {0.0F, 1.0F, 1000.0F}) { auto boundary = document("models/tri.obj"); boundary.materials.push_back({"preview", "", 0.0F, 1.0F, emission}); RoadRenderMesh boundary_mesh{}; CHECK(loads(root, boundary, boundary_mesh)); CHECK(((boundary_mesh.vertices.front().road_flags >> 16U) & 0xffU) == (emission == 0.0F ? 0U : 255U)); }
    auto material_repeat = material; RoadRenderMesh material_repeat_mesh{}; CHECK(loads(root, material_repeat, material_repeat_mesh)); CHECK(material_repeat_mesh.vertices.front().road_flags == mesh.vertices.front().road_flags);
    for (const auto& invalid_material : {std::array<float, 3>{-0.1F, 0.5F, 0.0F}, std::array<float, 3>{0.5F, 1.1F, 0.0F}, std::array<float, 3>{0.5F, 0.5F, std::numeric_limits<float>::quiet_NaN()}}) { auto invalid = document("models/tri.obj"); invalid.materials.push_back({"preview", "", invalid_material[0], invalid_material[1], invalid_material[2]}); RoadRenderMesh unchanged{}; unchanged.indices = {4U, 5U, 6U}; const auto before = unchanged.indices; CHECK(!loads(root, invalid, unchanged)); CHECK(unchanged.indices == before); }
    auto box=procedural_document(metroplex::assets::AssetObjectKind::Box); RoadRenderMesh box_mesh{};
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,box,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==24U && box_mesh.indices.size()==36U);
    CHECK((box_mesh.vertices[0].road_flags&0xffU)==26U && ((box_mesh.vertices[16].road_flags>>8U)&0xffU)==204U);
    // Exercise the generator's condition and LOD contract with synthetic objects.
    {
        auto tagged=box;
        tagged.objects[0].name="[lod:body] shell";
        const auto add=[&](const char* name,float x) {
            auto object=tagged.objects[0]; object.id=static_cast<std::uint32_t>(tagged.objects.size()+1);
            object.name=name; object.position[0]=x; tagged.objects.push_back(object);
        };
        add("[lod:body] [cond>=2] damaged",10.F);
        add("[lod:body] [cond<2] intact",20.F);
        add("[lod:mid] detail",30.F);
        add("[lod:near] detail",40.F);
        const auto has=[&](const RoadRenderMesh& result,float x) {
            return std::any_of(result.vertices.begin(),result.vertices.end(),[&](const auto& v){return std::abs(v.position[0]-x)<3.F;});
        };
        AssetPreviewLimits limits; limits.compact_facade_panels=true; limits.condition_band=0;
        RoadRenderMesh result;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,tagged,result,&error,limits));
        CHECK(has(result,0.F) && !has(result,10.F) && has(result,20.F) && !has(result,30.F));
        limits.condition_band=2;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,tagged,result,&error,limits));
        CHECK(has(result,10.F) && !has(result,20.F));
        limits.compact_facade_panels=false; limits.facade_detail_only=true; limits.mid_detail_only=true;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,tagged,result,&error,limits));
        CHECK(!has(result,0.F) && has(result,30.F) && !has(result,40.F));
        limits.mid_detail_only=false;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,tagged,result,&error,limits));
        CHECK(has(result,30.F) && has(result,40.F));
    }
    {
        auto coping=box;
        coping.provenance="Metroplex procedural building: chamfer test";
        coping.objects.front().name="[lod:mid] C roof overhanging metal coping";
        coping.objects.front().dimensions={4.F,.045F,.27F};
        coping.objects.front().position={0.F,0.F,0.F};
        AssetPreviewLimits limits;
        limits.facade_detail_only=true;
        limits.mid_detail_only=true;
        RoadRenderMesh middle, near;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,coping,middle,&error,limits));
        limits.mid_detail_only=false;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,coping,near,&error,limits));
        CHECK(middle.vertices.size()==24U && middle.indices.size()==36U);
        CHECK(near.vertices.size()==40U && near.indices.size()==60U);
        unsigned bevel_triangles=0;
        for (std::size_t i=0;i+2U<near.indices.size();i+=3U) {
            CHECK(near.indices[i]<near.vertices.size() && near.indices[i+1]<near.vertices.size() &&
                near.indices[i+2]<near.vertices.size());
            const auto& a=near.vertices[near.indices[i]].position;
            const auto& b=near.vertices[near.indices[i+1]].position;
            const auto& c=near.vertices[near.indices[i+2]].position;
            const std::array<float,3> ab{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
            const std::array<float,3> ac{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
            const std::array<float,3> normal{ab[1]*ac[2]-ab[2]*ac[1],
                ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
            const float outward=normal[0]*a[0]+normal[1]*a[1]+normal[2]*a[2];
            CHECK(std::isfinite(outward) && outward>0.F);
            if (normal[1]>0.F && (std::abs(normal[0])+std::abs(normal[2]))>0.F)
                ++bevel_triangles;
        }
        CHECK(bevel_triangles==8U);
    }
    {
        auto pane=procedural_document(metroplex::assets::AssetObjectKind::Plane);
        pane.materials[0].name="[pg:window-glass] pane";
        RoadRenderMesh result;
        CHECK(metroplex::graphics::build_asset_preview_mesh(root,pane,result,&error));
        for (unsigned axis=0;axis<2;++axis) {
            auto [lo,hi]=std::minmax_element(result.vertices.begin(),result.vertices.end(),
                [axis](const auto& a,const auto& b){return a.road_coordinates[axis]<b.road_coordinates[axis];});
            CHECK(lo->road_coordinates[axis]==0.F && hi->road_coordinates[axis]==1.F);
        }
    }
    auto array_box=box; array_box.objects[0].array_count={2U,1U,2U}; array_box.objects[0].array_spacing={5.0F,0.0F,9.0F};
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,array_box,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==96U && box_mesh.indices.size()==144U);
    auto plane=procedural_document(metroplex::assets::AssetObjectKind::Plane);
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,plane,box_mesh,&error) && box_mesh.vertices.size()==4U && box_mesh.indices.size()==6U);
    auto cylinder=procedural_document(metroplex::assets::AssetObjectKind::Cylinder); cylinder.objects[0].segments=8U;
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,cylinder,box_mesh,&error));
    CHECK(box_mesh.vertices.size()==80U && box_mesh.indices.size()==96U);
    auto sphere=procedural_document(metroplex::assets::AssetObjectKind::Sphere);
    sphere.objects[0].segments=8U;
    RoadRenderMesh sphere_mesh{};
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,sphere,sphere_mesh,&error));
    CHECK(sphere_mesh.vertices.size()==144U && sphere_mesh.indices.size()==144U);
    std::array<float,3> sphere_minimum{100,100,100},sphere_maximum{-100,-100,-100};
    for(const auto& vertex:sphere_mesh.vertices) for(unsigned axis=0;axis<3;++axis) {
        sphere_minimum[axis]=std::min(sphere_minimum[axis],vertex.position[axis]);
        sphere_maximum[axis]=std::max(sphere_maximum[axis],vertex.position[axis]);
    }
    for(unsigned axis=0;axis<3;++axis) {
        const float center=axis==1?3.F:0.F;
        const float radius=axis==0?2.F:axis==1?3.F:4.F;
        CHECK(std::abs(sphere_minimum[axis]-(center-radius))<1.e-4F);
        CHECK(std::abs(sphere_maximum[axis]-(center+radius))<1.e-4F);
    }
    for(std::size_t i=0;i<sphere_mesh.indices.size();i+=3) {
        const auto& a=sphere_mesh.vertices[sphere_mesh.indices[i]].position;
        const auto& b=sphere_mesh.vertices[sphere_mesh.indices[i+1]].position;
        const auto& c=sphere_mesh.vertices[sphere_mesh.indices[i+2]].position;
        const std::array<float,3> ab{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
        const std::array<float,3> ac{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
        const std::array<float,3> normal{ab[1]*ac[2]-ab[2]*ac[1],
            ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
        const std::array<float,3> outward{(a[0]+b[0]+c[0])/3.F,
            (a[1]+b[1]+c[1])/3.F-3.F,(a[2]+b[2]+c[2])/3.F};
        const float facing=normal[0]*outward[0]+normal[1]*outward[1]+normal[2]*outward[2];
        CHECK(std::isfinite(facing) && facing>1.e-5F);
    }
    const auto sphere_path=root/"sphere.asset";
    CHECK(metroplex::assets::save_document(sphere_path,sphere,&error));
    AssetDocument restored_sphere{};
    CHECK(metroplex::assets::load_document(sphere_path,restored_sphere,&error));
    CHECK(restored_sphere.objects.size()==1U &&
        restored_sphere.objects[0].kind==metroplex::assets::AssetObjectKind::Sphere &&
        restored_sphere.objects[0].segments==8U);
    std::filesystem::create_directories(root/"textures/buildings");
    std::ofstream(root/"textures/buildings/wall.png") << "test";
    std::ofstream(root/"textures/buildings/roof.png") << "test";
    std::ofstream(root/"textures/buildings/textures.manifest")
        << "texture|1|wall|wall.png|BaseColor|test|generated|project\n"
        << "texture|2|roof|roof.png|BaseColor|test|generated|project\n";
    auto textured=box; textured.materials[0].texture="wall"; textured.materials[1].texture="roof";
    textured.materials[0].alpha_mode=metroplex::assets::AssetAlphaMode::Mask;
    textured.materials[0].alpha_cutoff=0.42F; textured.materials[0].double_sided=true;
    CHECK(metroplex::graphics::build_asset_preview_mesh(root,textured,box_mesh,&error));
    CHECK(((box_mesh.vertices[0].road_flags>>24U)&0x7fU)==1U);
    CHECK(((box_mesh.vertices[16].road_flags>>24U)&0x7fU)==2U);
    CHECK((box_mesh.vertices[0].asset_material&1U)!=0U);
    CHECK((box_mesh.vertices[0].asset_material&2U)!=0U);
    CHECK(((box_mesh.vertices[0].asset_material>>8U)&0xffU)==107U);
    auto missing=textured; missing.materials[0].texture="missing";
    CHECK(!metroplex::graphics::build_asset_preview_mesh(root,missing,box_mesh,&error) && error.find("unknown building texture")!=std::string::npos);
    auto bad_dimension=box; bad_dimension.objects[0].dimensions[1]=0.0F; CHECK(!metroplex::assets::validate(bad_dimension,&error));
    auto bad_face=box; bad_face.objects[0].face_materials[2]=9U; CHECK(!metroplex::assets::validate(bad_face,&error));
    auto too_many=box; too_many.objects[0].array_count={64U,64U,2U}; CHECK(!metroplex::assets::validate(too_many,&error));
    auto caps = AssetPreviewLimits{}; caps.max_input_bytes = 1U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 4U; CHECK(!loads(root, document("models/quad.obj"), mesh, nullptr, caps)); caps = {}; caps.max_indices = 2U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps)); caps = {}; caps.max_vertices = 0U; CHECK(!loads(root, document("models/tri.obj"), mesh, nullptr, caps));
    const auto packaged_assets = std::filesystem::current_path()/"bin"/"assets";
    const auto builtins = metroplex::assets::make_builtin_growable_buildings(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    metroplex::assets::GrowableBuildingCatalog builtin_revisions;
    builtin_revisions.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    auto preview_assets=builtins;
    // New industrial documents are checked in industrial_rebuild_review. Keep
    // legacy material/part fixtures on the exact saved revision 1 documents.
    preview_assets.resize(84);
    for(const auto slot:metroplex::assets::industrial_rebuilds::replaced_indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    // Keep the detailed legacy facade fixtures meaningful for saved revision1
    // apartments. The 13 new designs have their own production review test.
    for(const auto slot:metroplex::assets::residential_rebuilds::indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    // Preserve the original low-office facade fixtures for old saves. New
    // revision 2 plans have full production coverage in low_office_review.
    for(const auto slot:metroplex::assets::low_office_rebuilds::indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    // Keep the saved revision 1 medium-office shape/material fixtures intact.
    // Current completed sites use the production-path medium_office_review.
    for(const auto slot:metroplex::assets::medium_office_rebuilds::indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    // Historic high-office taxonomy and exact facade/material slots belong to
    // saved revision 1. Current production meshes run in high_office_review.
    for(const auto slot:metroplex::assets::high_office_rebuilds::indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    for(const auto slot:metroplex::assets::high_commercial::indices) {
        const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[slot]={old,*archived};
    }
    // Daily/medium shop fixtures below describe saved revision 1. Their
    // reference successors have dedicated production and pedestrian reviews.
    const auto retain_legacy_shop_fixtures=[&](std::span<const std::size_t> slots) -> bool {
        for(const auto slot:slots)if(slot<preview_assets.size()) {
            const metroplex::assets::AssetRevision old{builtins[slot].revision.id,1U};
            const auto* archived=builtin_revisions.resolve(old);if(!archived)return false;
            preview_assets[slot]={old,*archived};
        }
        return true;
    };
    CHECK(retain_legacy_shop_fixtures(metroplex::assets::daily_shops::indices));
    CHECK(retain_legacy_shop_fixtures(metroplex::assets::medium_commercial::indices));
    // The crate/sphere/material-slot assertions below describe grocery rev1.
    // Revision 2 hybrid produce and interior meshes have their own review.
    {
        const metroplex::assets::AssetRevision old{builtins[8].revision.id,1U};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[8]={old,*archived};
    }
    {
        const metroplex::assets::AssetRevision old{builtins[9].revision.id,1U};
        const auto* archived=builtin_revisions.resolve(old);CHECK(archived);
        preview_assets[9]={old,*archived};
    }
    const metroplex::assets::AssetRevision original_maple{builtins[0].revision.id,1};
    const auto* maple_archive=builtin_revisions.resolve(original_maple);
    CHECK(maple_archive && maple_archive->name=="Maple Detached");
    preview_assets.push_back({original_maple,*maple_archive});
    const metroplex::assets::AssetRevision original_canal{builtins[2].revision.id,1};
    const auto* canal_archive=builtin_revisions.resolve(original_canal);
    CHECK(canal_archive && canal_archive->name=="Canal Row House");
    preview_assets.push_back({original_canal,*canal_archive});
    const metroplex::assets::AssetRevision original_machiya{builtins[36].revision.id,1};
    const auto* machiya_archive=builtin_revisions.resolve(original_machiya);
    CHECK(machiya_archive && machiya_archive->name=="Machiya Shop House");
    preview_assets.push_back({original_machiya,*machiya_archive});
    const metroplex::assets::AssetRevision original_sakura{builtins[3].revision.id,1};
    const auto* sakura_archive=builtin_revisions.resolve(original_sakura);
    CHECK(sakura_archive && sakura_archive->name=="Sakura Walkup");
    preview_assets.push_back({original_sakura,*sakura_archive});
    const metroplex::assets::AssetRevision original_riverside{builtins[4].revision.id,1};
    const auto* riverside_archive=builtin_revisions.resolve(original_riverside);
    CHECK(riverside_archive && riverside_archive->name=="Riverside Flats");
    preview_assets.push_back({original_riverside,*riverside_archive});
    // Also compile both archived geometries below. Their exact material, roof
    // and aperture contracts still matter to saved revision1/2 buildings.
    for(const std::size_t index:{1U,37U,38U,43U}) {
        const auto& current=builtins[index];
        CHECK(current.revision.revision==3U);
        for(const std::uint64_t revision:{1U,2U}) {
            const metroplex::assets::AssetRevision previous{current.revision.id,revision};
            const auto* legacy=builtin_revisions.resolve(previous);
            CHECK(legacy && legacy->id==current.document.id);
            preview_assets.push_back({previous,*legacy});
        }
    }
    CHECK(builtins.size() == 94U && std::filesystem::exists(packaged_assets/"textures"/"buildings"/"textures.manifest"));
    CHECK(builtins[42U].document.name == "Split Atrium Offices");
    CHECK(builtins[44U].document.name == "Two Tone Townhouse");
    CHECK(builtins[48U].document.name == "Business Street Slab");
    CHECK(builtins[52U].document.name == "Rail Side Studio");
    CHECK(builtins[55U].document.name == "Neighbourhood Court Block");
    CHECK(builtins[56U].document.name == "Bakery Mugi");
    CHECK(builtins[57U].document.name == "Neighbourhood Clinic");
    for (std::size_t i = 56U; i < 58U; ++i) {
        const auto& doc = builtins[i].document;
        CHECK(doc.growable.density == metroplex::assets::GrowableBuildingDensity::Low);
        CHECK(doc.growable.footprint_width >= (i==56U?7.0F:12.0F));
        CHECK(std::all_of(doc.objects.begin(), doc.objects.end(), [](const auto& o) {
            return o.position[1] + o.dimensions[1] * .5F < 11.0F;
        }));
    }
    // Ordinary high-density infill must have straight full-height walls,
    // rather than another tier/crown variation of the same landmark. Keep
    // the original medium-office specimens on their saved revision 1 shapes.
    for (std::size_t i=45U;i<53U;++i) {
        // Rebuilt commercial sites have dedicated production and archived-save
        // reviews; their historical paired/tiered shapes are not slab offices.
        if(std::find(metroplex::assets::high_commercial::indices.begin(),metroplex::assets::high_commercial::indices.end(),i)!=metroplex::assets::high_commercial::indices.end() ||
           std::find(metroplex::assets::medium_commercial::indices.begin(),metroplex::assets::medium_commercial::indices.end(),i)!=metroplex::assets::medium_commercial::indices.end())continue;
        const auto& doc=preview_assets[i].document;
        CHECK(std::none_of(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
            return o.name.find("setback")!=std::string::npos || o.name.find("crown")!=std::string::npos;
        }));
        const auto body=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
            return o.name=="Commercial upper floors" || o.name=="Office tower";
        });
        CHECK(body!=doc.objects.end() && body->dimensions[0]>=doc.growable.footprint_width*.90F);
        CHECK(doc.materials[6].texture.empty() && doc.materials[6].emission<.2F);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const auto* original=builtin_revisions.resolve({builtins[i].revision.id,1U});
        CHECK(original!=nullptr);
        const auto& objects = original->objects;
        for (const auto name : {"Cottage rain shutter pocket", "Cottage shutter slats"}) {
            const auto found = std::find_if(objects.begin(), objects.end(),
                [&](const auto& object) { return object.name == name; });
            CHECK(found != objects.end());
            if (found != objects.end()) {
                CHECK(found->position[1] - found->dimensions[1] * .5F > .18F);
                CHECK(found->position[0] + found->dimensions[0] * .5F <
                    original->growable.footprint_width * .5F);
            }
        }
        const auto hood = std::find_if(objects.begin(), objects.end(),
            [](const auto& object) { return object.name == "Cottage window hood"; });
        if (i == 0U) {
            CHECK(hood == objects.end());
            const auto canopy = std::find_if(objects.begin(), objects.end(),
                [](const auto& object) { return object.name == "Entrance canopy"; });
            CHECK(canopy != objects.end());
            if (canopy != objects.end()) {
                const auto wall_width=original->growable.footprint_width-.70F;
                const auto wall_depth=original->growable.footprint_depth-1.20F;
                const auto front=-.25F+wall_depth*.5F;
                CHECK(std::abs(canopy->dimensions[0]-(wall_width+.12F)) < 1.e-6F);
                CHECK(std::abs(canopy->position[0]) < 1.e-6F);
                CHECK(std::abs(canopy->position[1]-2.40F) < 1.e-6F);
                CHECK(std::abs(canopy->position[2]-(front+.20F)) < 1.e-6F);
                CHECK(std::abs(canopy->dimensions[1]-.12F) < 1.e-6F &&
                    std::abs(canopy->dimensions[2]-.62F) < 1.e-6F);
                CHECK(std::abs(canopy->rotation_degrees[0]-8.0F) < 1.e-6F);
            }
        } else {
            CHECK(hood != objects.end());
            if (hood != objects.end()) {
                const auto wall_width=original->growable.footprint_width-.70F;
                const auto wall_depth=original->growable.footprint_depth-1.20F;
                const auto front=-.25F+wall_depth*.5F;
                CHECK(std::abs(hood->position[0]-wall_width*.22F) < 1.e-6F &&
                    std::abs(hood->position[1]-2.08F) < 1.e-6F &&
                    std::abs(hood->position[2]-(front+.19F)) < 1.e-6F);
                CHECK(std::abs(hood->dimensions[0]-wall_width*.53F) < 1.e-6F &&
                    std::abs(hood->dimensions[1]-.08F) < 1.e-6F &&
                    std::abs(hood->dimensions[2]-.36F) < 1.e-6F);
            }
        }
    }
    // Shipped Asset Builder revisions use the same immutable catalog path as
    // user publications, but are staged beside the executable. This keeps the
    // command source authoritative and avoids duplicating the house in the
    // procedural built-in definitions.
    metroplex::assets::PublishedAssetCatalog shipped_catalog;
    CHECK(shipped_catalog.load_directory(packaged_assets, &error));
    CHECK(shipped_catalog.size() == 1U);
    const auto shipped_revisions = shipped_catalog.revisions();
    CHECK(shipped_revisions.size() == 1U);
    CHECK(shipped_revisions.front().revision == 7U);
    const auto* kawara_house = shipped_catalog.resolve(shipped_revisions.front());
    CHECK(kawara_house != nullptr && kawara_house->name == "瓦屋根の二階建て民家");
    CHECK(kawara_house->preview.camera == "orbit:18,14,22" &&
        kawara_house->preview.thumbnail == "bundled/buildings/japanese-kawara-house");
    CHECK(kawara_house->growable.enabled &&
        kawara_house->growable.use == metroplex::assets::GrowableBuildingUse::Residential &&
        kawara_house->growable.density == metroplex::assets::GrowableBuildingDensity::Low &&
        kawara_house->growable.level == 1U &&
        kawara_house->growable.footprint_width == 10.0F &&
        kawara_house->growable.footprint_depth == 11.0F &&
        kawara_house->growable.road_frontage == 10.0F &&
        kawara_house->growable.theme == "japan");
    CHECK(kawara_house->materials.size() == 8U && kawara_house->objects.size() == 40U);
    const auto glass_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Glass";
        });
    CHECK(glass_material != kawara_house->materials.end() &&
        glass_material->texture == "window01_dark" &&
        glass_material->emission > 0.99F &&
        glass_material->texture_scale_m > 1.0F &&
        glass_material->base_color[0] > 0.60F);
    const auto roof_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Roof";
        });
    const auto plaster_material = std::find_if(kawara_house->materials.begin(),
        kawara_house->materials.end(), [](const auto& material) {
            return material.name == "Plaster";
        });
    const auto gable_infill = std::find_if(kawara_house->objects.begin(),
        kawara_house->objects.end(), [](const auto& object) {
            return object.name == "Triangular gable infill";
        });
    CHECK(roof_material != kawara_house->materials.end() &&
        plaster_material != kawara_house->materials.end() &&
        gable_infill != kawara_house->objects.end() &&
        roof_material->texture_scale_m == 1.0F &&
        roof_material->base_color[0] > 0.55F &&
        gable_infill->rotation_degrees[0] == -90.0F &&
        gable_infill->rotation_degrees[2] == 0.0F &&
        gable_infill->dimensions[0] > 7.8F &&
        gable_infill->dimensions[2] < 2.3F &&
        gable_infill->face_materials[0] == static_cast<std::uint16_t>(
            std::distance(kawara_house->materials.begin(), roof_material)) &&
        gable_infill->face_materials[4] == static_cast<std::uint16_t>(
            std::distance(kawara_house->materials.begin(), plaster_material)));
    const auto has_object = [&](std::string_view name) {
        return std::any_of(kawara_house->objects.begin(), kawara_house->objects.end(),
            [&](const auto& object) { return object.name == name; });
    };
    const auto ridge_cap = std::find_if(kawara_house->objects.begin(),
        kawara_house->objects.end(), [](const auto& object) {
            return object.name == "Roof ridge cap";
        });
    CHECK(has_object("West Gable roof slope") &&
        has_object("East Gable roof slope") && has_object("Roof ridge cap") &&
        has_object("Timber entrance door") && has_object("Balcony floor") &&
        ridge_cap != kawara_house->objects.end() &&
        ridge_cap->kind == metroplex::assets::AssetObjectKind::Cylinder &&
        ridge_cap->segments == 8U);

    RoadRenderMesh kawara_preview;
    CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
        *kawara_house, kawara_preview, &error));
    CHECK(has_object("Side sash meeting rails") &&
        has_object("Gravel side drainage beds") && has_object("Door pull handle"));
    CHECK(kawara_preview.vertices.size() == 2678U &&
        kawara_preview.indices.size() / 3U == 1328U);
    // Distinct authored openings must not share the old UV-zero identity.
    // Seeds are stable on reload and constant across each window triangle.
    RoadRenderMesh repeated_kawara;
    CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
        *kawara_house, repeated_kawara, &error));
    CHECK(repeated_kawara.vertices.size() == kawara_preview.vertices.size());
    std::array<bool, 64U> opening_seeds{};
    for (std::size_t i = 0; i < kawara_preview.vertices.size(); ++i) {
        const auto& v = kawara_preview.vertices[i];
        CHECK(v.asset_material == repeated_kawara.vertices[i].asset_material);
        const auto texture = (v.road_flags >> 24U) & 0x7fU;
        if (texture >= 15U && texture <= 22U)
            opening_seeds[(v.asset_material >> 2U) & 63U] = true;
    }
    CHECK(std::count(opening_seeds.begin(), opening_seeds.end(), true) >= 4);
    for (std::size_t i = 0; i < kawara_preview.indices.size(); i += 3U) {
        const auto& a = kawara_preview.vertices[kawara_preview.indices[i]];
        const auto texture = (a.road_flags >> 24U) & 0x7fU;
        if (texture < 15U || texture > 22U) continue;
        CHECK(a.asset_material == kawara_preview.vertices[kawara_preview.indices[i+1]].asset_material);
        CHECK(a.asset_material == kawara_preview.vertices[kawara_preview.indices[i+2]].asset_material);
    }
    std::array<float, 3U> kawara_minimum{
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::infinity()};
    std::array<float, 3U> kawara_maximum{
        -std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()};
    bool saw_emissive_window = false;
    for (const auto& vertex : kawara_preview.vertices) {
        for (std::size_t axis = 0U; axis < 3U; ++axis) {
            kawara_minimum[axis] = std::min(kawara_minimum[axis], vertex.position[axis]);
            kawara_maximum[axis] = std::max(kawara_maximum[axis], vertex.position[axis]);
        }
        saw_emissive_window = saw_emissive_window ||
            ((vertex.road_flags >> 16U) & 0xffU) > 0U;
    }
    CHECK(std::abs(kawara_minimum[1]) < 1.0e-5F &&
        kawara_maximum[1] < 7.55F &&
        kawara_minimum[0] >= -5.0F && kawara_maximum[0] <= 5.0F &&
        kawara_minimum[2] >= -5.5F && kawara_maximum[2] <= 5.5F &&
        saw_emissive_window);

    metroplex::assets::GrowableBuildingCatalog shipped_growables;
    shipped_growables.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    shipped_growables.append(shipped_catalog);
    CHECK(shipped_growables.size() == builtins.size() + 1U);
    bool selected_kawara_house = false;
    for (std::uint64_t seed = 0U; seed < 4096U && !selected_kawara_house; ++seed) {
        const auto selected_house = shipped_growables.select(
            metroplex::assets::GrowableBuildingUse::Residential,
            metroplex::assets::GrowableBuildingDensity::Low,
            1U, 10.0F, 11.0F, seed);
        selected_kawara_house = selected_house.has_value() &&
            selected_house->revision.id == shipped_revisions.front().id &&
            selected_house->revision.revision >= shipped_revisions.front().revision &&
            std::abs(selected_house->scale - 1.0F) < 1.0e-5F;
    }
    CHECK(selected_kawara_house);

    RoadRenderMesh shipped_gallery_page;
    metroplex::graphics::GrowableBuildingGalleryLayout shipped_gallery_layout{};
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        shipped_growables, packaged_assets, builtins.size(), 1U, shipped_gallery_page,
        &shipped_gallery_layout, &error));
    CHECK(shipped_gallery_layout.building_count == 1U &&
        !shipped_gallery_page.vertices.empty() &&
        std::any_of(shipped_gallery_page.vertices.begin(),
            shipped_gallery_page.vertices.end(), [](const auto& vertex) {
                return (vertex.asset_material & (1U << 22U)) != 0U &&
                    ((vertex.road_flags >> 16U) & 0xffU) > 0U;
            }));
    // Detail pages rotate the authored +Z frontage toward world -Z. An
    // existing entrance must not acquire a second, floating lot-edge door.
    CHECK(std::none_of(shipped_gallery_page.vertices.begin(),
        shipped_gallery_page.vertices.end(), [](const auto& vertex) {
            return vertex.position[2] < -5.4F && vertex.position[1] > 1.5F;
        }));
    std::size_t emissive_window_facades=0U;
    std::size_t broad_high_density_assets=0U;
    std::size_t pitched_low_residential=0U;
    std::size_t gable_low_residential=0U;
    std::size_t hip_low_residential=0U;
    std::size_t mono_pitch_low_residential=0U;
    std::size_t terrace_low_residential=0U;
    std::size_t two_tone_low_residential=0U;
    std::size_t low_business_readable_walls=0U;
    std::size_t low_commercial_roof_copings=0U;
    std::size_t low_commercial_side_bays=0U;
    std::size_t low_office_roof_copings=0U;
    std::size_t low_office_window_bays=0U;
    std::size_t attached_storefronts=0U;
    std::size_t industrial_roof_variants=0U;
    std::size_t setback_terraces=0U;
    std::size_t high_urban_light_walls=0U;
    std::size_t high_urban_dark_faces=0U;
    std::size_t high_urban_warm_walls=0U;
    std::size_t high_urban_cool_walls=0U;
    std::size_t high_stepped_mass_assets=0U;
    std::size_t high_paired_mass_assets=0U;
    std::size_t structured_window_bay_assets=0U;
    std::size_t medium_residential_mass_variants=0U;
    std::size_t medium_commercial_mass_variants=0U;
    std::size_t medium_commercial_plate_assets=0U;
    std::size_t medium_commercial_l_shaped_assets=0U;
    std::size_t medium_commercial_rounded_assets=0U;
    std::size_t medium_commercial_stepped_assets=0U;
    std::size_t medium_office_mass_variants=0U;
    std::size_t medium_residential_courtyard_assets=0U;
    std::size_t medium_office_paired_assets=0U;
    std::size_t medium_l_shaped_assets=0U;
    std::size_t medium_stepped_assets=0U;
    std::size_t industrial_wide_halls=0U;
    std::size_t industrial_roof_materials=0U;
    std::size_t industrial_loading_door_rows=0U;
    std::size_t industrial_low_medium_scale_contracts=0U;
    bool industrial_sawtooth=false;
    bool industrial_long_span=false;
    bool industrial_clerestory=false;
    std::array<bool, 3U> industrial_roof_palette_seen{};
    std::size_t rebuilt_buildings=0U;
    std::size_t photo_houses=0U,archived_houses=0U,archived_photo_houses=0U;
    for (const auto& builtin : preview_assets) {
        const auto current=std::find_if(builtins.begin(),builtins.end(),[&](const auto& asset) {
            return asset.revision.id==builtin.revision.id;
        });
        CHECK(current!=builtins.end());
        const auto catalog_index=static_cast<std::size_t>(current-builtins.begin());
        const bool replaced_house=catalog_index==1U || catalog_index==37U ||
            catalog_index==38U || catalog_index==43U;
        const bool older_site=catalog_index==82U || catalog_index==83U;
        if(older_site || (replaced_house && (builtin.revision.revision==2U || builtin.revision.revision==3U))) {
            const auto& doc=builtin.document;
            if(older_site) {
                CHECK(builtin.revision.revision==1U &&
                    doc.provenance.starts_with("Metroplex older neighborhood v1;"));
                CHECK(doc.materials.size()==(catalog_index==82U?18U:17U));
            } else {
                if(builtin.revision.revision==3U)++photo_houses;
                else ++archived_photo_houses;
                CHECK(doc.provenance.find("photo detached v2")!=std::string::npos);
            }
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.growable.minimum_scale==1.F && doc.growable.maximum_scale==1.F);
            RoadRenderMesh full,compact,detail;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,full,&error));
            AssetPreviewLimits compact_limits;compact_limits.compact_facade_panels=true;
            AssetPreviewLimits detail_limits;detail_limits.facade_detail_only=true;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,compact,&error,compact_limits));
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,detail,&error,detail_limits));
            CHECK(!full.vertices.empty() && full.vertices.size()<=20000U &&
                !compact.vertices.empty() && compact.vertices.size()<10000U);
            CHECK(compact.vertices.size()+detail.vertices.size()==full.vertices.size());
            CHECK(compact.indices.size()+detail.indices.size()==full.indices.size());
            for(const auto& v:full.vertices) {
                for(float p:v.position)CHECK(std::isfinite(p));
                CHECK(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                    std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.001F);
            }
            continue;
        }
        if(replaced_house) {
            CHECK(builtin.revision.revision==1U &&
                builtin.document.provenance.find("photo detached v2")==std::string::npos);
            ++archived_houses;
        }
        if(metroplex::assets::is_kansa_building(catalog_index)) {
            // Built-ins 8 and 9 own their greengrocer and kissaten documents.
            // Keep the old Kansa contract for every other counted member.
            ++rebuilt_buildings;
            const auto& doc=builtin.document;
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.materials.size()>=16U && doc.materials.size()<=(catalog_index==8U?29U:24U));
            const bool greengrocer=catalog_index==8U;
            const bool retro_cafe=catalog_index==9U;
            if(greengrocer) {
                CHECK(doc.name=="Corner Grocery" &&
                    doc.id==metroplex::assets::make_test_asset_uuid(0x47524F5741424C45ULL+8ULL));
                CHECK(doc.provenance.starts_with("Metroplex Aoba greengrocer v5;"));
                CHECK(doc.growable.footprint_width==4.5F &&
                    doc.growable.footprint_depth==6.0F);
                CHECK(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                    return o.kind==metroplex::assets::AssetObjectKind::Sphere;
                })>=35);
                CHECK(doc.materials.size()==29U);
                if(doc.materials.size()>18U)
                    CHECK(doc.materials[18].name.starts_with("Metropolitan continuous emission") &&
                        doc.materials[18].emission>=.8F);
                std::size_t low_crates=0U, middle_decks=0U, high_decks=0U, price_cards=0U;
                std::size_t mikan=0U, potatoes=0U, ready_bags=0U, soft_hems=0U;
                std::array<bool,6U> price_materials_seen{};
                for(const auto& o:doc.objects) {
                    if(o.name=="Street crate open base") ++low_crates;
                    if(o.name=="Crate mound mikan" || o.name=="Crate upper mikan layer") ++mikan;
                    if(o.name=="Crate mound potatoes" || o.name=="Crate upper potato layer") ++potatoes;
                    if(o.name=="Filled produce bag paper sleeve") ++ready_bags;
                    if(o.name=="Canvas valance soft scallop") soft_hems+=o.array_count[0];
                    if(o.name=="Sloped canvas weather awning") CHECK(o.dimensions[2]<1.F);
                    if(o.name=="Display timber deck") {
                        if(o.position[2]>1.0F) ++middle_decks;
                        else ++high_decks;
                    }
                    if(o.name=="Japanese produce price placard") {
                        ++price_cards;
                        const auto price_material=o.face_materials[0];
                        if(price_material>=21U && price_material<=23U) price_materials_seen[price_material-21U]=true;
                        if(price_material>=26U && price_material<=28U) price_materials_seen[price_material-23U]=true;
                    }
                    if(o.name=="Street crate open base" || o.name=="Display timber deck" ||
                        o.name=="Street crate concealed packed base")
                        CHECK(std::abs(o.position[0])-o.dimensions[0]*.5F>=.55F-1.e-4F);
                }
                CHECK(low_crates==2U && middle_decks==2U && high_decks==2U);
                CHECK(mikan>=15U && potatoes>=15U && ready_bags==3U && soft_hems==10U);
                CHECK(price_cards==6U && std::all_of(price_materials_seen.begin(),
                    price_materials_seen.end(),[](bool seen){return seen;}));
            } else if(retro_cafe) {
                CHECK(doc.name=="Neighborhood Cafe" &&
                    doc.id==metroplex::assets::make_test_asset_uuid(0x47524F5741424C45ULL+9ULL));
                CHECK(doc.provenance.starts_with("Metroplex Komorebi retro kissaten v5;"));
                CHECK(doc.growable.use==metroplex::assets::GrowableBuildingUse::Commercial &&
                    doc.growable.density==metroplex::assets::GrowableBuildingDensity::Low &&
                    doc.growable.footprint_width==5.0F && doc.growable.footprint_depth==6.5F);
                CHECK(doc.materials.size()==24U &&
                    doc.materials[0].texture=="wall_sprayed_plaster_smallshop_02" &&
                    doc.materials[1].texture=="roof_metal_folded_smallshop_02" &&
                    doc.materials[9].texture=="sign_cafe_komorebi" &&
                    doc.materials[17].emission>=.5F && doc.materials[18].emission<=.05F &&
                    doc.materials[19].name=="Architectural clear glazing" &&
                    doc.materials[19].base_color[3]>=.08F &&
                    doc.materials[19].base_color[3]<=.14F &&
                    doc.materials[20].emission==0.F && doc.materials[19].emission==0.F);
                std::size_t tables=0U,chairs=0U,front_stiles=0U,rear_doors=0U;
                std::size_t roof_slopes=0U,sign_visors=0U,lit_niches=0U,front_bulbs=0U;
                std::size_t front_panes=0U,side_panes=0U;
                std::array<float,2U> entrance_jambs{};
                std::size_t entrance_jamb_count=0U;
                for(const auto& o:doc.objects) {
                    if(o.name=="Cafe round walnut table top") ++tables;
                    if(o.name=="Cafe chair cushioned seat") ++chairs;
                    if(o.name=="Cafe storefront timber window stile") ++front_stiles;
                    if(o.name=="Cafe rear service door") ++rear_doors;
                    if(o.name=="Cafe front clear glazing") {
                        ++front_panes;
                        CHECK(o.face_materials[0]==19U && o.dimensions[0]>2.5F &&
                            o.dimensions[1]>1.3F && o.dimensions[2]<.02F);
                    }
                    if(o.name=="Cafe side clear glazing") {
                        ++side_panes;
                        CHECK(o.face_materials[0]==19U && o.dimensions[2]>2.0F &&
                            o.dimensions[1]>1.3F && o.dimensions[0]<.02F);
                    }
                    if(o.name=="Cafe painted metal roof slope") {
                        ++roof_slopes;
                        CHECK(o.dimensions[2]<=6.16F && o.position[1]<3.15F &&
                            std::abs(o.position[2])<.01F);
                    }
                    if(o.name=="Cafe thin sign visor") {
                        ++sign_visors;
                        CHECK(o.dimensions[2]<=.16F && o.position[2]>3.10F);
                    }
                    if(o.name=="Cafe lit shelf niche") {
                        ++lit_niches;
                        CHECK(o.face_materials[0]==18U && o.position[2]<-2.80F);
                    }
                    if(o.name=="Cafe front pendant warm bulb") {
                        ++front_bulbs;
                        CHECK(o.face_materials[0]==17U && o.position[2]>2.40F &&
                            o.position[1]>1.70F && o.position[1]<2.35F);
                    }
                    if(o.name=="Cafe entrance timber jamb" && entrance_jamb_count<2U)
                        entrance_jambs[entrance_jamb_count++]=o.position[0];
                    if(o.name=="Komorebi timber sign housing")
                        CHECK(std::abs(o.dimensions[0]/o.dimensions[1]-4.F)<.001F &&
                            o.face_materials[0]==9U);
                    // The furniture and sample case stay left of the right
                    // doorway's 1.085 m clear interior interval.
                    if(o.name=="Cafe round walnut table top" ||
                        o.name=="Cafe chair cushioned seat" ||
                        o.name=="Cafe rear counter body" ||
                        o.name=="Cafe sample case base")
                        CHECK(o.position[0]+o.dimensions[0]*.5F<=.55F);
                }
                CHECK(tables==2U && chairs==4U && front_stiles==4U && rear_doors==1U &&
                    roof_slopes==2U && sign_visors==1U && lit_niches==1U && front_bulbs==2U &&
                    front_panes==1U && side_panes==2U);
                CHECK(entrance_jamb_count==2U &&
                    std::abs(entrance_jambs[1]-entrance_jambs[0])-.075F>=.85F);
            } else {
                CHECK(doc.provenance.starts_with("Metroplex kansa architecture rebuild "));
            }
            CHECK(doc.objects.size()<=(greengrocer?384U:256U));
            CHECK(doc.materials[0].emission==0 && doc.materials[5].emission==0);
            RoadRenderMesh rebuilt_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,rebuilt_mesh,&error));
            const std::size_t vertex_budget=greengrocer?18000U:retro_cafe?9000U:catalog_index<=7U?26000U:
                doc.growable.use==metroplex::assets::GrowableBuildingUse::Industrial?9000U:
                doc.growable.density==metroplex::assets::GrowableBuildingDensity::Low?5000U:9000U;
            if(greengrocer) std::cout<<"Greengrocer mesh vertices="<<rebuilt_mesh.vertices.size()
                <<" indices="<<rebuilt_mesh.indices.size()<<'\n';
            CHECK(!rebuilt_mesh.vertices.empty() && rebuilt_mesh.vertices.size()<=vertex_budget);
            CHECK(!rebuilt_mesh.indices.empty() && rebuilt_mesh.indices.size()<=vertex_budget*2U);
            std::size_t clear_glazing_vertices=0U;
            for(const auto& v:rebuilt_mesh.vertices) {
                CHECK(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]));
                CHECK(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.025F);
                CHECK(std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.025F);
                if(greengrocer) CHECK(v.position[1]>=-.025F && v.position[1]<=4.525F);
                if(retro_cafe) CHECK(v.position[1]>=-.025F && v.position[1]<=3.80F);
                if((v.asset_material&metroplex::graphics::clear_glazing_material_marker)!=0U)
                    ++clear_glazing_vertices;
            }
            if(retro_cafe) {
                CHECK(clear_glazing_vertices>=24U);
                CHECK(metroplex::graphics::collect_street_lamp_positions(rebuilt_mesh).empty());
                // CPU transparency routing sees packed profiles; PS sees the
                // decoded profile. Both must still classify real clear panes.
                for(const auto& v:rebuilt_mesh.vertices) {
                    CHECK((v.road_profile&0xc0000000U)==0x80000000U);
                    if((v.asset_material&metroplex::graphics::clear_glazing_material_marker)==
                        metroplex::graphics::clear_glazing_material_marker)
                        CHECK(metroplex::graphics::is_authored_clear_glazing(254U,v.road_profile,v.asset_material));
                }
                auto transformed=doc;
                transformed.transform={1.17F,.30F,37.F};
                RoadRenderMesh rotated;
                CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,transformed,rotated,&error));
                CHECK(rotated.vertices.size()==rebuilt_mesh.vertices.size());
                for(std::size_t vi=0;vi<rotated.vertices.size();++vi)
                    for(unsigned axis=0;axis<3;++axis) {
                        const float local=float((rotated.vertices[vi].road_profile>>(axis*10U))&1023U)*(16.F/1023.F)-8.F;
                        CHECK(std::abs(local-rebuilt_mesh.vertices[vi].position[axis])<.0081F);
                    }
            }
            continue;
        }
        // The three retail anchors have their own architectural grammar, not
        // the original tenant-window/podium grammar asserted below. Exercise
        // their compiler here; physical openings, signs, parking and bounds
        // are checked separately in product_geometry_tests.
        if (catalog_index >= 58U && catalog_index <= 60U) {
            CHECK(metroplex::assets::validate(builtin.document, &error));
            RoadRenderMesh anchor_preview;
            CHECK(metroplex::graphics::build_asset_preview_mesh(
                packaged_assets, builtin.document, anchor_preview, &error));
            CHECK(!anchor_preview.vertices.empty() &&
                !anchor_preview.indices.empty());
            CHECK(!anchor_preview.rigid_height_groups.empty());
            CHECK(builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Commercial);
            continue;
        }
        if(catalog_index>=61U && catalog_index<=72U) {
            const auto& doc=builtin.document;
            const bool residential=catalog_index<=65U;
            const bool commercial=catalog_index>=66U && catalog_index<=69U;
            CHECK(doc.growable.use==(residential?metroplex::assets::GrowableBuildingUse::Residential:
                commercial?metroplex::assets::GrowableBuildingUse::Commercial:metroplex::assets::GrowableBuildingUse::Office));
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.provenance.starts_with("Metroplex urban block architecture "));
            RoadRenderMesh full,compact,detail;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,full,&error));
            AssetPreviewLimits compact_limits;compact_limits.compact_facade_panels=true;
            AssetPreviewLimits detail_limits;detail_limits.facade_detail_only=true;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,compact,&error,compact_limits));
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,detail,&error,detail_limits));
            CHECK(!compact.vertices.empty() && !detail.vertices.empty() && full.vertices.size()<27000U);
            // Compact and streamed-detail faces partition the exact authored
            // mesh: inner courtyard windows must survive the compact half.
            CHECK(compact.vertices.size()+detail.vertices.size()==full.vertices.size());
            CHECK(compact.indices.size()+detail.indices.size()==full.indices.size());
            CHECK(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                return o.name.ends_with(" [face +Z]");
            }));
            CHECK(residential?full.rigid_height_groups.empty():!full.rigid_height_groups.empty());
            for(const auto& v:full.vertices) {
                CHECK(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]));
                CHECK(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.025F);
                CHECK(std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.025F);
            }
            std::cout<<doc.name<<" full="<<full.vertices.size()<<" compact="<<compact.vertices.size()<<" detail="<<detail.vertices.size()<<'\n';
            continue;
        }
        if((catalog_index>=73U && catalog_index<=80U) ||
            metroplex::assets::is_japan_large_facility(catalog_index)) {
            // Metropolitan geometry and individual solid letter fixings have
            // their own structural suite. Exercise the integrated catalog and
            // staged compiler here without inheriting legacy slot counts.
            const auto& doc=builtin.document;
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.provenance.starts_with("Metroplex metropolitan architecture "));
            CHECK(doc.objects.size()>100U && doc.objects.size()<450U);
            CHECK(doc.materials[4].name=="Metropolitan ceramic accent");
            CHECK(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                return o.name=="Extruded channel letter body";
            }));
            RoadRenderMesh metropolitan_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,metropolitan_mesh,&error));
            CHECK(!metropolitan_mesh.vertices.empty() && metropolitan_mesh.vertices.size()<36000U);
            CHECK(!metropolitan_mesh.indices.empty());
            continue;
        }
        if (builtin.revision.id == metroplex::assets::make_test_asset_uuid(0x47524F5741424C45ULL+81ULL)) {
            // Separate piloti grammar; the legacy eight homes below retain
            // their exact material/part contracts. Dedicated piloti review
            // checks route clearance, storeys, bounds and every production LOD.
            const auto& doc=builtin.document;
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.name=="Charcoal Piloti House" && doc.growable.theme=="japan");
            CHECK(doc.growable.minimum_scale==1 && doc.growable.maximum_scale==1);
            RoadRenderMesh piloti;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,piloti,&error));
            CHECK(!piloti.indices.empty() && piloti.vertices.size()<20000);
            continue;
        }
        if((catalog_index==0 && builtin.revision.revision==4) ||
            ((catalog_index==2 || catalog_index==36) && builtin.revision.revision==2) ||
            ((catalog_index==3 || catalog_index==4) && builtin.revision.revision==3)) {
            // Complete photographic sites keep the older narrow-house
            // grammar accessible through revision 1.
            const auto& doc=builtin.document;
            CHECK(builtin.revision.revision==(catalog_index==0?4U:catalog_index==3 || catalog_index==4?3U:2U));
            CHECK(metroplex::assets::validate(doc,&error));
            RoadRenderMesh photo_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,photo_mesh,&error));
            CHECK(!photo_mesh.indices.empty() && photo_mesh.vertices.size()<50000);
            continue;
        }
        const bool narrow_house = builtin.document.growable.use ==
            metroplex::assets::GrowableBuildingUse::Residential &&
            builtin.document.growable.density == metroplex::assets::GrowableBuildingDensity::Low;
        if (narrow_house) {
            const auto& doc = builtin.document;
            const bool terrace = doc.name == "Roof Terrace House";
            const bool refined=doc.name=="Two Tone Townhouse";
            CHECK(doc.growable.theme == "japan" && doc.materials.size() == (refined?21U:terrace?17U:14U));
            CHECK(metroplex::assets::validate(doc,&error));
            CHECK(doc.materials[0].name == "Roof" && doc.materials[5].name == "Glass" &&
                doc.materials[5].emission == 1.0F);
            std::size_t wall_panels=0U,cladding_panels=0U,front_windows=0U,side_windows=0U,joinery=0U;
            for(const auto& o:doc.objects) {
                wall_panels+=o.name.starts_with("Residential aperture wall");
                cladding_panels+=o.name.starts_with("Two tone lower ");
                if(o.name=="Side window glazing") side_windows=o.array_count[0]*o.array_count[1]*o.array_count[2];
                else front_windows+=o.name.ends_with(" glazing");
                if(o.name.find("surround")!=std::string::npos) {
                    joinery+=o.array_count[0]*o.array_count[1]*o.array_count[2];
                    CHECK(std::min({o.dimensions[0],o.dimensions[1],o.dimensions[2]})<=.051F);
                }
            }
            CHECK(wall_panels>=20U && wall_panels<=38U && cladding_panels<=(refined?24U:18U));
            CHECK(front_windows>=2U && front_windows<=5U && (side_windows==4U || side_windows==8U));
            CHECK(joinery==4U*(front_windows+side_windows));
            const std::size_t entrances=doc.name=="Canal Row House"?2U:1U;
            const bool two_tone=doc.name=="Two Tone Townhouse";
            // Debit only the new wall partition, four-piece joinery, eave and
            // entrance components; every pre-existing model keeps its budget.
            const auto added_objects=wall_panels+cladding_panels+11U+2U*entrances+front_windows-(two_tone?2U:0U);
            const auto added_instances=wall_panels+cladding_panels+4U+5U*entrances+
                3U*(front_windows+side_windows)-(two_tone?3U:0U);
            const auto domestic_objects=static_cast<std::size_t>(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                return o.name.starts_with("Domestic ");
            }));
            CHECK(domestic_objects>=30U && domestic_objects<=(refined?180U:80U));
            CHECK(doc.objects.size() >= 24U && doc.objects.size()-added_objects-domestic_objects <= (terrace?128U:64U));
            CHECK(terrace ? doc.mesh_path.empty() : doc.mesh_path.starts_with("models/houses/"));
            const auto has = [&](std::string_view part) {
                return std::any_of(doc.objects.begin(), doc.objects.end(),
                    [&](const auto& o) { return o.name.find(part) != std::string::npos; });
            };
            CHECK(has(terrace?"Reference entrance door":"Timber entrance door") && has("Side window glazing") &&
                has("Rear kitchen window") && has("Rain downpipes") && has("Condenser grille"));
            CHECK((refined?!has("House side boundary wall"):has("House side boundary wall")) && has(refined?"Townhouse bicycle parking pad":"House front garden wall") &&
                (refined?!has("House boundary coping"):has("House boundary coping")));
            CHECK(has(refined?"Domestic graphite letterbox":"Domestic red letterbox") && has("Domestic camera intercom") &&
                has("Domestic wall water heater") && has("Domestic water heater service pipe") &&
                has("Domestic street corner rainwater pipe") && has("Domestic parted linen curtain"));
            const auto pot_count=std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                return o.name=="Domestic terracotta pot";
            });
            CHECK(pot_count==(refined?0U:3U));
            for(const auto& o:doc.objects)if(o.name.starts_with("Domestic ")) {
                CHECK(std::abs(o.position[0])+o.dimensions[0]*.5F<=doc.growable.footprint_width*.5F+.025F);
                const float rx=o.rotation_degrees[0]*.01745329252F;
                const float depth_extent=(std::abs(std::cos(rx))*o.dimensions[2]+std::abs(std::sin(rx))*o.dimensions[1])*.5F;
                CHECK(std::abs(o.position[2])+depth_extent<=doc.growable.footprint_depth*.5F+.025F);
            }
            if(doc.name=="Maple Detached") {
                CHECK(doc.mesh_path=="models/houses/maple_roof.obj");
                CHECK(has("Residential eave fascia") && has("Residential eave soffit") && has("Foundation drip edge"));
                const auto door=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Timber entrance door";});
                CHECK(door!=doc.objects.end() && door->dimensions[0]>=.78F && door->dimensions[1]>=1.98F);
                for(const auto& o:doc.objects) if(o.name=="House front garden wall" || o.name=="House front garden coping")
                    CHECK(o.position[0]-o.dimensions[0]*.5F>door->position[0]+door->dimensions[0]*.5F);
            }
            if (doc.name == "Maple Detached" || doc.name == "Canal Row House" || doc.name == "Compact Hipped House") {
                CHECK(has("House boundary fence posts") && has("House boundary fence rails") &&
                    has("House boundary fence pickets"));
            }
            gable_low_residential += has("Gable roof") ? 1U : 0U;
            hip_low_residential += has("Hip roof") ? 1U : 0U;
            mono_pitch_low_residential += has("Mono-pitch roof") ? 1U : 0U;
            attached_storefronts += has("Ground-floor storefront") ? 1U : 0U;
            pitched_low_residential += terrace ? 0U : 1U;
            if (terrace) {
                CHECK(has("Roof terrace slab") && has("Roof terrace side parapets") &&
                    has("Roof terrace end parapets") && has("Roof terrace access hatch"));
                CHECK(std::none_of(doc.objects.begin(), doc.objects.end(), [](const auto& o) {
                    return o.kind == metroplex::assets::AssetObjectKind::ImportedMesh;
                }));
                ++terrace_low_residential;
            }
            if (doc.name == "Two Tone Townhouse") {
                CHECK(has("Two tone lower front cladding") && has("Two tone lower side cladding") && has("Two tone lower rear cladding"));
                CHECK(!has("Narrow house vertical accent") && !has("Post box"));
                CHECK(has("Domestic low eave gutter bottom") && has("Domestic gutter outlet") && has("Domestic condenser feet"));
                const auto lower=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Two tone lower front cladding";});
                CHECK(lower!=doc.objects.end() && lower->face_materials[0]!=2U);
                CHECK(doc.materials[lower->face_materials[0]].texture=="japan_house_refine_siding_charcoal_v01");
                const auto footing=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="House foundation";});
                CHECK(footing!=doc.objects.end() && footing->dimensions[1]>=.30F);
                const auto drain=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Rain downpipes";});
                CHECK(drain!=doc.objects.end() && drain->array_count[0]==1U && drain->position[0]<0.F);
                ++two_tone_low_residential;
            }
            RoadRenderMesh house_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,house_mesh,&error));
            // Compile the same construction volumes without the residential
            // hidden-face policy. Existing roof/cylinder costs cancel exactly;
            // all new instances are boxes (24 vertices apiece before pruning).
            if(refined) {
                CHECK(metroplex::graphics::collect_street_lamp_positions(house_mesh).empty());
                CHECK(doc.materials.back().emission>.5F);
                for(const auto& vertex:house_mesh.vertices) {
                    CHECK((vertex.asset_material&metroplex::graphics::reference_house_lighting_marker)!=0U);
                    for(unsigned axis=0;axis<3;++axis) {
                        const float local=float((vertex.road_profile>>(axis*10U))&1023U)*(16.F/1023.F)-8.F;
                        CHECK(std::abs(local-vertex.position[axis])<.008F);
                    }
                }
                // Retained illumination coordinates survive asset transforms;
                // placement/rotation must not slide the porch pool off the door.
                auto transformed=doc;
                transformed.transform={1.17F,.3F,37.F};
                RoadRenderMesh transformed_mesh;
                CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,transformed,transformed_mesh,&error));
                CHECK(transformed_mesh.vertices.size()==house_mesh.vertices.size());
                for(std::size_t vi=0;vi<house_mesh.vertices.size();++vi)
                    for(unsigned axis=0;axis<3;++axis) {
                        const auto packed=transformed_mesh.vertices[vi].road_profile;
                        const float local=float((packed>>(axis*10U))&1023U)*(16.F/1023.F)-8.F;
                        CHECK(std::abs(local-house_mesh.vertices[vi].position[axis])<.0081F);
                    }
            }
            auto construction_doc=doc;
            construction_doc.growable.theme="construction-budget-check";
            RoadRenderMesh construction_mesh,compact_house,detail_house;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,construction_doc,construction_mesh,&error));
            CHECK(construction_mesh.vertices.size()>=house_mesh.vertices.size());
            const auto saved_vertices=construction_mesh.vertices.size()-house_mesh.vertices.size();
            CHECK(saved_vertices+140U>=24U*added_instances);
            metroplex::graphics::AssetPreviewLimits compact_limits;
            compact_limits.compact_facade_panels=true;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,compact_house,&error,compact_limits));
            metroplex::graphics::AssetPreviewLimits detail_limits;
            detail_limits.facade_detail_only=true;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,detail_house,&error,detail_limits));
            CHECK(compact_house.vertices.size()+detail_house.vertices.size()==house_mesh.vertices.size());
            CHECK(compact_house.indices.size()+detail_house.indices.size()==house_mesh.indices.size());
            // Domestic furnishings must not consume the permanent body
            // allocation of every lot. Streaming them out preserves exactly
            // the same authored windows and roof as a home without furniture.
            auto house_without_life=doc;
            std::erase_if(house_without_life.objects,[](const auto& object) {
                return object.name.starts_with("Domestic ");
            });
            RoadRenderMesh permanent_house;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
                house_without_life,permanent_house,&error,compact_limits));
            CHECK(permanent_house.vertices.size()==compact_house.vertices.size());
            CHECK(permanent_house.indices==compact_house.indices);
            CHECK(detail_house.vertices.size()>domestic_objects*12U);
            // Conservative 100K regression: even if all 1,597 baseline
            // buildings were the worst +140-vertex house, landscape still
            // fits the unchanged 5M city allocation. Not a replacement for
            // the live fixture capture, which also tests placement/truncation.
            static_assert(4'110'186U+1'597U*140U+581'713U<5'000'000U);
            CHECK(house_mesh.indices.size()/3U < 2200U+12U*added_instances+64U*domestic_objects);
            std::size_t instances = 0U;
            for (const auto& o : doc.objects) instances += o.array_count[0]*o.array_count[1]*o.array_count[2];
            CHECK(instances <= 160U+added_instances+domestic_objects);
            CHECK(has("Residential end fascia") && has("Residential eave soffit") &&
                has("Entrance raised threshold") && has("Entrance reveal jambs"));
            const float wall_front=(doc.growable.footprint_depth-1.20F)*.5F-.25F;
            const float wall_side=(doc.growable.footprint_width-.70F)*.5F;
            const bool continuous_cottage_eave=doc.name=="Maple Detached";
            const float porch_recess=doc.name=="Cedar Cottage" ? .30F : 0.F;
            for(const auto& o:doc.objects) {
                if(o.name=="Residential eave fascia") CHECK(o.dimensions[1]>=.159F);
                if(o.name=="Entrance raised threshold") {
                    CHECK(std::abs(o.position[1]+o.dimensions[1]*.5F-(refined?.42F:.25F))<.001F);
                    CHECK(std::abs(o.position[2]-(wall_front+(refined?.17F:.09F)-porch_recess*.5F))<.001F);
                    CHECK(std::abs(o.dimensions[2]-((refined?.48F:.24F)+porch_recess))<.001F);
                    // The deeper porch keeps the outside edge fixed while
                    // carrying the raised landing back to the recessed door.
                    CHECK(std::abs(o.position[2]+o.dimensions[2]*.5F-
                        (wall_front+(refined?.41F:.21F)))<.001F);
                }
                if(o.name=="Entrance canopy" || o.name=="Reference entrance canopy") {
                    if(continuous_cottage_eave) {
                        CHECK(std::abs(o.dimensions[1]-.12F)<.001F);
                        CHECK(std::abs(o.rotation_degrees[0]-8.F)<.001F);
                        const float angle=o.rotation_degrees[0]*.01745329252F;
                        const float underside=o.position[1]-(o.dimensions[1]*std::cos(angle)+
                            o.dimensions[2]*std::abs(std::sin(angle)))*.5F;
                        CHECK(underside>2.25F); // Clear the entire door head.
                    } else CHECK(o.dimensions[1]>=(refined?.059F:.139F));
                }
                if(o.name=="Timber entrance door" || o.name=="Reference entrance door") {
                    CHECK(std::abs(o.position[2]-(wall_front-.09F-porch_recess))<.001F);
                    CHECK(std::abs(o.position[0]+wall_side*(entrances==2U?.5F:.56F))<.001F);
                }
                if(o.name.find("glazing")==std::string::npos) continue;
                const bool side=o.name=="Side window glazing";
                const unsigned normal=side?0U:2U,tangent=side?2U:0U;
                for(unsigned x=0;x<o.array_count[0];++x)
                for(unsigned y=0;y<o.array_count[1];++y)
                for(unsigned z=0;z<o.array_count[2];++z) {
                    const std::array<float,3> p{o.position[0]+x*o.array_spacing[0],
                        o.position[1]+y*o.array_spacing[1],o.position[2]+z*o.array_spacing[2]};
                    const float centered=p[normal]+(side?0.F:.25F);
                    const float extent=side?wall_side:wall_front+.25F;
                    CHECK(std::abs(extent-std::abs(centered)-.095F)<.001F);
                    // Entire glazing rectangle, not just its centre, must be
                    // unobstructed by wall or decorative lower cladding.
                    for(const auto& panel:doc.objects) {
                        if(!panel.name.starts_with("Residential aperture wall") && !panel.name.starts_with("Two tone lower ")) continue;
                        if(panel.dimensions[normal]>.17F || std::abs(panel.position[normal]-p[normal])>.20F) continue;
                        const bool overlap_u=std::abs(panel.position[tangent]-p[tangent])<
                            (panel.dimensions[tangent]+o.dimensions[tangent])*.5F-.001F;
                        const bool overlap_y=std::abs(panel.position[1]-p[1])<
                            (panel.dimensions[1]+o.dimensions[1])*.5F-.001F;
                        CHECK(!(overlap_u && overlap_y));
                    }
                }
            }
            float min_y = 100.0F;
            for (const auto& v : house_mesh.vertices) {
                CHECK(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]));
                CHECK(std::abs(v.position[0]) <= doc.growable.footprint_width*.5F+.001F);
                CHECK(std::abs(v.position[2]) <= doc.growable.footprint_depth*.5F+.001F);
                CHECK(v.position[1] >= -.001F && v.position[1] < 7.0F);
                min_y = std::min(min_y,v.position[1]);
            }
            CHECK(std::abs(min_y)<.001F);
            std::cout << doc.name << " objects=" << doc.objects.size() << " instances=" << instances
                << " triangles=" << house_mesh.indices.size()/3U << '\n';
            continue;
        }
        const bool detailed = builtin.document.growable.use != metroplex::assets::GrowableBuildingUse::Industrial ||
            builtin.document.name == "Automated Plant";
        const bool signed_business=builtin.document.growable.density==metroplex::assets::GrowableBuildingDensity::Low &&
            (builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Commercial ||
             builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Office);
        const bool balcony_resident=builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Residential;
        const bool tenant_frontage=builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Commercial && !signed_business;
        const auto reference_materials=builtin.document.name=="Repair Workshop" ? 3U : 0U;
        const bool reference_shop=builtin.document.name=="Corner Grocery" ||
            builtin.document.name=="Ekimae Tenant Building" || builtin.document.name=="Shopping Street Hall" ||
            builtin.document.name=="Neighborhood Cafe" || builtin.document.name=="Market Arcade";
        if(builtin.document.name=="Sakura Walkup" || builtin.document.name=="Split Atrium Offices") {
            const auto& doc=builtin.document;
            const auto part=[&](const char* name) {
                return std::find_if(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return o.name==name;});
            };
            const bool apartment=doc.name=="Sakura Walkup";
            const auto podium=part(apartment?"Residential podium":"Office podium");
            const auto glass=part(apartment?"Residential entrance bay":"Office lobby");
            const auto landing=part("Reference lobby landing"),lintel=part("Reference lobby lintel");
            const auto canopy=part("Entrance canopy");
            CHECK(podium!=doc.objects.end() && glass!=doc.objects.end() && landing!=doc.objects.end() &&
                lintel!=doc.objects.end() && canopy!=doc.objects.end());
            CHECK(glass->position[2]-glass->dimensions[2]*.5F>podium->position[2]+podium->dimensions[2]*.5F);
            CHECK(glass->position[2]+glass->dimensions[2]*.5F<doc.growable.footprint_depth*.5F-.60F);
            CHECK(glass->position[1]+glass->dimensions[1]*.5F<lintel->position[1]-lintel->dimensions[1]*.5F);
            CHECK(landing->position[1]-landing->dimensions[1]*.5F==0);
            CHECK(landing->dimensions[0]>=2.F && landing->dimensions[2]>=.65F);
            unsigned lobby_parts=0;
            for(const auto& o:doc.objects) {
                CHECK(!o.name.starts_with("Street entrance"));
                if(o.name.starts_with("Reference lobby") || o.name=="Street frontage piers" ||
                    o.name=="Entrance canopy" || o.name=="Residential entrance bay" || o.name=="Office lobby") {
                    ++lobby_parts;
                    CHECK(std::abs(o.position[0])+o.dimensions[0]*.5F<=doc.growable.footprint_width*.5F+.001F);
                    CHECK(std::abs(o.position[2])+o.dimensions[2]*.5F<=doc.growable.footprint_depth*.5F+.001F);
                }
                if(o.name=="Reference lobby canopy bracket") {
                    CHECK(o.position[2]-o.dimensions[2]*.5F<=podium->position[2]+podium->dimensions[2]*.5F);
                    CHECK(o.position[1]+o.dimensions[1]*.5F>=canopy->position[1]-canopy->dimensions[1]*.5F-.001F);
                }
                if(o.name=="Apartment balcony slabs") {
                    const auto wing=part("Apartment wing");CHECK(wing!=doc.objects.end());
                    CHECK(o.dimensions[2]>=.95F);
                    CHECK(o.position[2]-o.dimensions[2]*.5F<=wing->position[2]+wing->dimensions[2]*.5F);
                }
            }
            CHECK(lobby_parts==14U);
        }
        const auto storefront_materials=reference_shop?
            (builtin.document.name=="Corner Grocery"?6U:
                builtin.document.name=="Ekimae Tenant Building"?5U:4U):0U;
        const bool urban_sidewall=builtin.document.growable.density==
                metroplex::assets::GrowableBuildingDensity::Medium &&
            builtin.document.growable.use!=metroplex::assets::GrowableBuildingUse::Industrial;
        const auto sidewall_materials=urban_sidewall?1U:0U;
        const auto expression_materials=static_cast<std::size_t>(std::count_if(builtin.document.materials.begin(),builtin.document.materials.end(),
            [](const auto& m){return m.name=="Architectural ceramic accent" || m.name=="Architectural metal accent";}));
        CHECK(expression_materials==0 || expression_materials==2);
        const auto identity_materials=static_cast<std::size_t>(std::count_if(builtin.document.materials.begin(),builtin.document.materials.end(),
            [](const auto& m){return m.name=="Architectural office identity";}));
        CHECK(identity_materials<=1U);
        // Service fittings add one neutral enamel/grille pair and, only when
        // necessary, a portrait version of the property's existing tenant sign.
        // Count exact names rather than loosening the authored material budget.
        std::size_t service_enamel=0,service_grille=0,service_sleeve=0;
        for(const auto& service_material:builtin.document.materials) {
            const bool enamel=service_material.name=="Service equipment enamel";
            const bool grille=service_material.name=="Service equipment grille";
            if(enamel || grille) {
                if(enamel)++service_enamel;else ++service_grille;
                CHECK(service_material.texture.empty() && service_material.emission==0.F &&
                    service_material.roughness>=.70F && service_material.reflectivity<=.15F);
                CHECK(builtin.document.growable.density!=metroplex::assets::GrowableBuildingDensity::Low &&
                    builtin.document.growable.use!=metroplex::assets::GrowableBuildingUse::Industrial);
            } else if(service_material.name=="Street sleeve business sign") {
                ++service_sleeve;
                CHECK(service_material.texture=="sign_vertical_tenant" && service_material.emission<=.10F);
                CHECK(builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Commercial);
            }
        }
        CHECK(service_enamel<=1U && service_grille==service_enamel && service_sleeve<=service_enamel);
        const auto street_service_materials=service_enamel+service_grille+service_sleeve;
        CHECK(builtin.document.materials.size()==
            (balcony_resident || tenant_frontage ? 11U : signed_business ? 9U : 8U)+
            reference_materials+storefront_materials+sidewall_materials+expression_materials+identity_materials+
            street_service_materials);
        const auto sidewall_material=std::find_if(builtin.document.materials.begin(),
            builtin.document.materials.end(),[](const auto& material) {
                return material.name=="Sidewall service render";
            });
        CHECK((sidewall_material!=builtin.document.materials.end())==urban_sidewall);
        if(urban_sidewall) {
            CHECK(sidewall_material->texture=="wall_sprayed_mortar_japan_02" &&
                sidewall_material->texture_scale_m==2.4F && sidewall_material->emission==0.0F);
            const auto sidewall_index=static_cast<std::uint16_t>(
                std::distance(builtin.document.materials.begin(),sidewall_material));
            CHECK(std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [sidewall_index](const auto& object) {
                    return object.name.starts_with("Sidewall ") &&
                        std::find(object.face_materials.begin(),object.face_materials.end(),sidewall_index)!=
                            object.face_materials.end();
                }));
        }
        if (reference_shop) {
            const auto& doc=builtin.document;
            unsigned signs=0,handles=0,frontage_parts=0,store_panes=0;
            std::string first_sign;
            for(const auto& o:doc.objects) {
                CHECK(!o.name.starts_with("Street entrance")); // removed legacy freestanding doorway
                if(o.name.starts_with("Reference ") || o.name=="Tenant sign face" ||
                    o.name=="Tenant door handle" || o.name=="Street frontage piers" ||
                    o.name=="Shopfront" || o.name=="Continuous shopfront" || o.name=="Entrance canopy") {
                    ++frontage_parts;
                    CHECK(o.kind==(o.name=="Reference produce display"?metroplex::assets::AssetObjectKind::Cylinder:metroplex::assets::AssetObjectKind::Box));
                    if(o.name=="Reference produce display") CHECK(o.segments==6U);
                    CHECK(o.array_count[0]==1 && o.array_count[1]==1 && o.array_count[2]==1);
                }
                if(o.name=="Tenant sign face") {
                    ++signs;CHECK(std::abs(o.dimensions[0]/o.dimensions[1]-4.F)<.001F);
                    CHECK(o.dimensions[0]<=3.36F && o.dimensions[1]>=.45F);
                    CHECK(doc.materials[o.face_materials[0]].texture.starts_with("sign_"));
                    if(first_sign.empty()) first_sign=doc.materials[o.face_materials[0]].texture;
                    else if(doc.name=="Ekimae Tenant Building") CHECK(first_sign!=doc.materials[o.face_materials[0]].texture);
                    for(unsigned face=1;face<6;++face) CHECK(!doc.materials[o.face_materials[face]].texture.starts_with("sign_"));
                    for(const auto& wall:doc.objects) {
                        if(wall.id==o.id) continue;
                        for(unsigned ix=0;ix<wall.array_count[0];++ix)
                        for(unsigned iy=0;iy<wall.array_count[1];++iy)
                        for(unsigned iz=0;iz<wall.array_count[2];++iz) {
                            const float x=wall.position[0]+ix*wall.array_spacing[0];
                            const float y=wall.position[1]+iy*wall.array_spacing[1];
                            const float z=wall.position[2]+iz*wall.array_spacing[2];
                            const bool overlap_x=std::abs(x-o.position[0])<(wall.dimensions[0]+o.dimensions[0])*.5F;
                            const bool overlap_y=std::abs(y-o.position[1])<(wall.dimensions[1]+o.dimensions[1])*.5F;
                            if(overlap_x && overlap_y)
                                CHECK(o.position[2]+o.dimensions[2]*.5F>=z+wall.dimensions[2]*.5F+.025F);
                        }
                    }
                }
                if(o.name=="Tenant door handle") {
                    ++handles;
                    const float door_center=o.position[0]-.30F;
                    for(const auto& obstruction:doc.objects) {
                        if(!obstruction.name.starts_with("Reference produce") &&
                            obstruction.name!="Reference collection counter" &&
                            obstruction.name!="Reference shopfront sill") continue;
                        // Full 0.88m door opening continues out through the shop
                        // forecourt: neither a sill nor a display crosses it.
                        CHECK(obstruction.position[0]+obstruction.dimensions[0]*.5F<=door_center-.44F ||
                            obstruction.position[0]-obstruction.dimensions[0]*.5F>=door_center+.44F);
                    }
                }
                if(o.name=="Reference sleeve housing") CHECK(std::abs(o.dimensions[2]/o.dimensions[1]-.25F)<.001F);
                if(o.name.starts_with("Reference ") || o.name=="Tenant sign face" || o.name=="Tenant door handle") {
                    CHECK(std::abs(o.position[0])+o.dimensions[0]*.5F<=doc.growable.footprint_width*.5F+.001F);
                    CHECK(std::abs(o.position[2])+o.dimensions[2]*.5F<=doc.growable.footprint_depth*.5F+.001F);
                    CHECK(o.position[1]-o.dimensions[1]*.5F>=0);
                }
                if(o.name=="Shopfront" || o.name=="Continuous shopfront") {
                    ++store_panes;
                    const auto& m=doc.materials[o.face_materials[0]];
                    CHECK(m.name.starts_with("Storefront glazing: ") && m.texture.empty());
                    if(doc.name=="Corner Grocery") CHECK(m.name=="Storefront glazing: grocery");
                    if(doc.name=="Neighborhood Cafe") CHECK(m.name=="Storefront glazing: cafe");
                    if(doc.name=="Shopping Street Hall") CHECK(m.name=="Storefront glazing: laundry");
                    if(doc.name=="Market Arcade") CHECK(m.name=="Storefront glazing: retail");
                    CHECK(m.roughness<.34F && m.reflectivity>=.23F && m.emission>.05F);
                    for(unsigned face=1;face<6;++face)
                        CHECK(!doc.materials[o.face_materials[face]].name.starts_with("Storefront glazing: "));
                    CHECK(o.position[2]+o.dimensions[2]*.5F<doc.growable.footprint_depth*.5F-.5F);
                } else {
                    for(auto face_material_index:o.face_materials) CHECK(!doc.materials[face_material_index].name.starts_with("Storefront glazing: "));
                }
                if((doc.name=="Neighborhood Cafe" || doc.name=="Market Arcade") &&
                    (o.name.starts_with("Urban window") || o.name.starts_with("Ground side window"))) {
                    CHECK(o.dimensions[1]<=1.24F);
                    CHECK(std::min(o.dimensions[0],o.dimensions[2])<.20F);
                    CHECK(std::max(o.dimensions[0],o.dimensions[2])<=1.34F);
                }
            }
            CHECK(signs==(doc.name=="Ekimae Tenant Building"?2U:1U));
            CHECK(handles==signs);
            CHECK(store_panes==(doc.name=="Shopping Street Hall"?3U:doc.name=="Ekimae Tenant Building"?2U:1U));
            CHECK(frontage_parts==(doc.name=="Corner Grocery"?31U:doc.name=="Ekimae Tenant Building"?32U:doc.name=="Shopping Street Hall"?22U:15U));
            if(doc.name=="Corner Grocery") {
                std::vector<const metroplex::assets::AssetObject*> baskets,produce;
                for(const auto& o:doc.objects) {
                    if(o.name=="Reference produce tray") baskets.push_back(&o);
                    if(o.name=="Reference produce display") produce.push_back(&o);
                }
                CHECK(baskets.size()==2U && produce.size()==6U);
                CHECK(baskets[0]->dimensions[0]>baskets[1]->dimensions[0] && baskets[0]->position[1]>baskets[1]->position[1]);
                CHECK(produce[0]->face_materials[0]!=produce[3]->face_materials[0]);
            }
        } else if (tenant_frontage) {
            const auto& doc=builtin.document;
            std::size_t sign_count=0U,door_count=0U,shutter_count=0U;
            for (const auto& o:doc.objects) {
                if (o.name=="Tenant sign face") ++sign_count;
                if (o.name=="Tenant door handle") ++door_count;
                if (o.name=="Tenant closed shutter") ++shutter_count;
                if (o.name.starts_with("Tenant ")) {
                    CHECK(o.position[1]-o.dimensions[1]*.5F >= .1999F);
                    if(o.name=="Tenant sign face" || o.name=="Tenant sign backing") {
                        CHECK(o.position[1]-o.dimensions[1]*.5F>=2.989F);
                        CHECK(o.position[1]+o.dimensions[1]*.5F<=3.90F);
                        if(o.name=="Tenant sign face") CHECK(std::abs(o.dimensions[0]/o.dimensions[1]-4.F)<.001F);
                    } else CHECK(o.position[1]+o.dimensions[1]*.5F <= 3.4F);
                    CHECK(std::abs(o.position[0])+o.dimensions[0]*.5F <= doc.growable.footprint_width*.5F);
                    CHECK(o.position[2]>doc.growable.footprint_depth*.5F);
                }
            }
            CHECK(sign_count>=2U && sign_count<=4U);
            CHECK(door_count+shutter_count==sign_count && door_count>=1U);
        }
        CHECK(builtin.document.materials[3].name==(builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Industrial ?
            "Factory identification" : "Road frontage"));
        CHECK(builtin.document.materials[4].name=="Architectural accent");
        CHECK(builtin.document.materials[5].name=="Secondary facade");
        CHECK(builtin.document.materials[6].name=="Daytime glazing");
        CHECK(builtin.document.materials[6].texture == "window01_dark" ||
            builtin.document.materials[6].texture.empty());
        CHECK(builtin.document.materials[6].base_color[2] >
            builtin.document.materials[6].base_color[0]);
        CHECK(!builtin.document.objects.empty() && builtin.document.objects.size()<=
            (detailed || builtin.document.name=="Repair Workshop" ? 128U : 32U));
        if (!detailed) {
            CHECK(std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [](const auto& o){return o.name=="Factory shutter slats";}));
            CHECK(builtin.document.materials[0].emission==0.0F);
        }
        const auto& facade=builtin.document.materials.front();
        const bool window_facade=facade.texture.rfind("window",0U)==0U;
        CHECK(window_facade ? facade.emission>0.0F : facade.emission==0.0F);
        if (window_facade) ++emissive_window_facades;
        if (builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::High) {
            const bool narrow_infill=builtin.document.name=="Ekimae Tenant Building" ||
                builtin.document.name=="Station Side Offices";
            CHECK(builtin.document.growable.footprint_width>=(narrow_infill ? 11.0F : 13.0F));
            CHECK(builtin.document.growable.footprint_depth>=10.0F);
            ++broad_high_density_assets;
        }
        const auto has_named_part=[&builtin](const std::string& text) {
            return std::any_of(builtin.document.objects.begin(),builtin.document.objects.end(),
                [&text](const auto& object){return object.name.find(text)!=std::string::npos;});
        };
        const bool structured_urban = builtin.document.growable.density !=
            metroplex::assets::GrowableBuildingDensity::Low &&
            builtin.document.growable.use !=
                metroplex::assets::GrowableBuildingUse::Industrial;
        if (structured_urban) {
            CHECK(builtin.document.materials[7].base_color[0] < .5F);
            if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Residential) {
                CHECK(!has_named_part("side wing") && !has_named_part("crown"));
                CHECK(!has_named_part("upper setback") && !has_named_part("paired wing"));
                CHECK(builtin.document.materials[6].reflectivity >= .45F);
                CHECK(builtin.document.materials[7].base_color[0] < .5F);
                for (const auto& o : builtin.document.objects) {
                    if (o.name=="Apartment balcony guards") {
                        CHECK(o.array_count[0]==1U && o.array_count[2]==1U);
                        CHECK(o.dimensions[0] > builtin.document.growable.footprint_width*.8F);
                        const auto& guard=builtin.document.materials[o.face_materials[0]];
                        CHECK(guard.name=="Architectural ceramic accent" || guard.name=="Architectural metal accent");
                        CHECK(guard.texture.empty() && guard.emission==0.F);
                        CHECK(std::all_of(o.face_materials.begin(),o.face_materials.end(),
                            [&](const auto slot){return slot==o.face_materials[0];}));
                    }
                }
                CHECK(has_named_part("Apartment balcony end cheeks"));
                CHECK(has_named_part("Balcony clothes pole"));
                CHECK(has_named_part("Balcony planter"));
                for (const auto& o : builtin.document.objects) {
                    if (o.name.starts_with("Balcony ")) {
                        CHECK(builtin.document.materials[o.face_materials[0]].emission==0);
                        if (o.array_count[1]>1 && o.name!="Balcony party screens")
                            CHECK(o.array_spacing[1]>6.0F);
                    }
                    if (o.name.starts_with("Urban window glazing") && o.dimensions[2]==.025F && o.position[2]>0) {
                        CHECK(o.dimensions[0]>=2.0F);
                        CHECK(o.dimensions[1]>=2.0F);
                    }
                }
            }
            CHECK(has_named_part("Urban window frames"));
            CHECK(has_named_part("Urban window glazing"));
            CHECK(has_named_part("Urban sash mullions"));
            CHECK(has_named_part("Urban roof service plinth"));
            CHECK(has_named_part("Street frontage piers"));
            const auto upper_mass = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Apartment wing" ||
                        object.name == "Apartment courtyard wing" ||
                        object.name == "Residential tower" ||
                        object.name == "Commercial upper floors" ||
                        object.name == "Office tower";
                });
            CHECK(upper_mass != builtin.document.objects.end());
            CHECK(upper_mass->face_materials[0] == 5U);
            const auto podium = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Residential podium" ||
                        object.name == "Retail podium" ||
                        object.name == "Office podium";
                });
            CHECK(podium != builtin.document.objects.end());
            CHECK(podium->face_materials[0] == 5U);
            CHECK(podium->face_materials[1] == 5U);
            CHECK(podium->face_materials[2] == 5U);
            CHECK(podium->face_materials[3] == 5U);
            CHECK(podium->face_materials[4] == 1U);
            CHECK(podium->face_materials[5] == 2U);
            const auto canopy = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) { return object.name == "Entrance canopy"; });
            CHECK(canopy != builtin.document.objects.end());
            CHECK(canopy->face_materials[0] == 4U);
            CHECK(canopy->face_materials[1] == 4U);
            if (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Residential ||
                builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Office) {
                const auto entrance = std::find_if(
                    builtin.document.objects.begin(), builtin.document.objects.end(),
                    [](const auto& object) {
                        return object.name == "Residential entrance bay" ||
                            object.name == "Office lobby";
                });
                CHECK(entrance != builtin.document.objects.end());
                CHECK(entrance->face_materials[0] == 6U);
                CHECK(entrance->face_materials[1] == 4U);
                CHECK(entrance->dimensions[0] <=
                    builtin.document.growable.footprint_width * 0.50F);
            } else {
                const auto shopfront = std::find_if(
                    builtin.document.objects.begin(), builtin.document.objects.end(),
                    [](const auto& object) {
                        return object.name == "Continuous shopfront";
                    });
                CHECK(shopfront != builtin.document.objects.end());
                CHECK(reference_shop ? builtin.document.materials[shopfront->face_materials[0]].name.starts_with("Storefront glazing: ") : shopfront->face_materials[0] == 6U);
                CHECK(shopfront->face_materials[1] == 4U);
            }
            ++structured_window_bay_assets;
        }
        const bool medium_density = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::Medium;
        if (builtin.document.name == "Crescent Tech" ||
            builtin.document.name == "Harbor Offices" ||
            builtin.document.name == "Central Shops") {
            CHECK(!has_named_part("Office crown"));
            CHECK(!has_named_part("Commercial upper setback"));
            CHECK(builtin.document.materials[6].texture.empty());
            CHECK(builtin.document.materials[6].base_color[2] >
                builtin.document.materials[6].base_color[0]);
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Residential) {
            const bool courtyard = has_named_part("Apartment courtyard side wing");
            const bool slab = !courtyard && !has_named_part("Apartment side wing") &&
                !has_named_part("Apartment lower wing");
            const bool l_shape = has_named_part("Apartment side wing");
            const bool stepped = has_named_part("Apartment lower wing");
            CHECK(static_cast<unsigned>(slab) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(stepped) + static_cast<unsigned>(courtyard) == 1U);
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            medium_stepped_assets += stepped ? 1U : 0U;
            medium_residential_courtyard_assets += courtyard ? 1U : 0U;
            ++medium_residential_mass_variants;
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Commercial) {
            const bool l_shape = has_named_part("Commercial medium side wing");
            const bool rounded_core = has_named_part("Commercial rounded corner core");
            const bool stepped = has_named_part("Commercial medium upper setback");
            const bool low_side_wing = has_named_part("Commercial low side wing");
            CHECK(rounded_core == low_side_wing);
            const bool plate = !l_shape && !rounded_core && !stepped;
            CHECK(static_cast<unsigned>(plate) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(rounded_core) + static_cast<unsigned>(stepped) == 1U);
            CHECK(builtin.document.growable.level == 2U);
            CHECK(builtin.document.growable.footprint_width >= 6.5F &&
                builtin.document.growable.footprint_width <=
                    (builtin.document.name == "Civic Terrace Block" ? 14.0F : 8.0F));
            CHECK(builtin.document.growable.footprint_depth >= 8.0F &&
                builtin.document.growable.footprint_depth <=
                    (builtin.document.name == "Civic Terrace Block" ? 10.0F : 9.0F));
            if (rounded_core) {
                const auto core = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial rounded corner core";
                    });
                const auto low_wing = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial low side wing";
                    });
                const auto upper = std::find_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.name == "Commercial upper floors";
                    });
                CHECK(core != builtin.document.objects.end());
                CHECK(low_wing != builtin.document.objects.end());
                CHECK(upper != builtin.document.objects.end());
                CHECK(core->kind == metroplex::assets::AssetObjectKind::Cylinder);
                CHECK(core->segments == 8U);
                CHECK(std::count_if(builtin.document.objects.begin(),
                    builtin.document.objects.end(), [](const auto& object) {
                        return object.kind ==
                            metroplex::assets::AssetObjectKind::Cylinder;
                    }) == 1);
                CHECK(low_wing->dimensions[1] < upper->dimensions[1]);
            }
            medium_commercial_plate_assets += plate ? 1U : 0U;
            medium_commercial_l_shaped_assets += l_shape ? 1U : 0U;
            medium_commercial_rounded_assets += rounded_core ? 1U : 0U;
            medium_commercial_stepped_assets += stepped ? 1U : 0U;
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            ++medium_commercial_mass_variants;
        }
        if (medium_density && builtin.document.growable.use ==
                metroplex::assets::GrowableBuildingUse::Office) {
            const bool plate = has_named_part("Office service spine") ||
                builtin.document.name == "Canal Office Block" ||
                builtin.document.name == "Crescent Tech" ||
                builtin.document.name == "Harbor Offices" ||
                builtin.document.name == "Local Business House" ||
                builtin.document.name == "Rail Side Studio";
            const bool l_shape = has_named_part("Office medium side wing");
            const bool stepped = has_named_part("Office upper setback");
            const bool paired = has_named_part("Office medium paired wing");
            CHECK(static_cast<unsigned>(plate) + static_cast<unsigned>(l_shape) +
                static_cast<unsigned>(stepped) + static_cast<unsigned>(paired) == 1U);
            const auto tower = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) { return object.name == "Office tower"; });
            CHECK(tower != builtin.document.objects.end());
            CHECK(tower->dimensions[0] >= builtin.document.growable.footprint_width *
                (paired ? 0.42F : 0.68F));
            medium_l_shaped_assets += l_shape ? 1U : 0U;
            medium_stepped_assets += stepped ? 1U : 0U;
            medium_office_paired_assets += paired ? 1U : 0U;
            ++medium_office_mass_variants;
        }
        const bool low_business = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::Low &&
            (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Commercial ||
                builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Office);
        if (low_business) {
            const auto& wall = builtin.document.materials[5];
            CHECK(wall.texture == "wall_mortar_light_01" ||
                wall.texture == "wall_sprayed_mortar_japan_02" ||
                wall.texture == "wall_tile_beige_01" ||
                wall.texture == "wall_small_tile_japan_02" ||
                wall.texture == "wall_concrete_stained_01" ||
                wall.texture == "wall_microtile_warm_02");
            CHECK(wall.emission == 0.0F);
            CHECK(has_named_part("Low-rise roof coping front/rear"));
            CHECK(has_named_part("Low-rise roof coping sides"));
            const auto body = std::find_if(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return object.name == "Shop block" ||
                        object.name == "Office block";
                });
            CHECK(body != builtin.document.objects.end());
            if (reference_shop) {
                // Named low shops now own a plaster/panel finish instead of
                // sharing the legacy grey wall slot. Verify the actual body
                // assignment, not just the still-present unused slot 5.
                const auto finish_index=body->face_materials[0];
                CHECK(finish_index<builtin.document.materials.size());
                const auto& finish=builtin.document.materials[finish_index];
                CHECK(finish.name==(builtin.document.name=="Shopping Street Hall" ?
                    "Reference clean panel wall":"Reference warm plaster wall"));
                CHECK(finish.texture=="wall_sprayed_mortar_japan_02" && finish.emission==0.0F &&
                    finish.roughness>=.80F && finish.reflectivity<=.03F);
                CHECK(std::all_of(body->face_materials.begin(),body->face_materials.begin()+4,
                    [finish_index](auto index){return index==finish_index;}));
                CHECK(body->face_materials[4]==1U && body->face_materials[5]==2U);
            } else CHECK(body->face_materials[0] == 5U);
            CHECK(has_named_part("Roof equipment"));
            ++low_business_readable_walls;
            if (builtin.document.growable.use ==
                    metroplex::assets::GrowableBuildingUse::Commercial) {
                CHECK(has_named_part(reference_shop?"Tenant sign face":"Shop sign backing"));
                ++low_commercial_roof_copings;
                ++low_commercial_side_bays;
                CHECK(has_named_part(reference_shop?"Entrance canopy":"Shop canvas awning"));
                CHECK(has_named_part(reference_shop?"Reference shopfront awning support":"Shop canvas valance"));
                CHECK(has_named_part("Shop rear window glazing"));
                CHECK(has_named_part("Shop rear service door"));
                const auto& shop=builtin.document;
                CHECK(shop.materials[4].texture.empty());
                for (const auto& o:shop.objects) {
                    if (o.name.starts_with("Shop canvas")) {
                        CHECK(o.position[1]-o.dimensions[1]*.5F>2.65F);
                        CHECK(o.position[2]+o.dimensions[2]*.5F<=shop.growable.footprint_depth*.5F+.91F);
                        CHECK(o.dimensions[0]<=shop.growable.footprint_width);
                    }
                    if (o.name=="Shop rear window glazing") {
                        CHECK(o.position[2]<-shop.growable.footprint_depth*.5F);
                        CHECK(o.position[1]-o.dimensions[1]*.5F>3.0F);
                    }
                }
            } else {
                CHECK(has_named_part("Urban window glazing"));
                ++low_office_roof_copings;
                ++low_office_window_bays;
            }
        }
        if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Industrial) {
            if (has_named_part("Sawtooth roof")) industrial_sawtooth = true;
            if (has_named_part("Long-span roof")) industrial_long_span = true;
            if (has_named_part("Clerestory roof")) industrial_clerestory = true;
            if (has_named_part("Sawtooth roof") || has_named_part("Long-span roof") ||
                has_named_part("Clerestory roof")) ++industrial_roof_variants;
            const auto& roof = builtin.document.materials[1];
            CHECK(roof.texture == "roof_metal_folded_factory_01" ||
                roof.texture == "roof_metal_faded_corrugated_01" ||
                roof.texture == "roof_waterproof_concrete_01");
            CHECK(roof.base_color[0] >= 0.42F && roof.base_color[0] <= 0.66F);
            CHECK(roof.base_color[1] >= 0.52F && roof.base_color[1] <= 0.68F);
            CHECK(roof.base_color[2] >= 0.48F && roof.base_color[2] <= 0.65F);
            const auto industrial_roof_family =
                builtin.document.materials[1].texture ==
                    "roof_metal_folded_factory_01" ? 0U :
                builtin.document.materials[1].texture ==
                    "roof_metal_faded_corrugated_01" ? 1U : 2U;
            industrial_roof_palette_seen[industrial_roof_family] = true;
            ++industrial_roof_materials;
            const auto hall = std::find_if(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return object.name == "Production hall";
                });
            CHECK(hall != builtin.document.objects.end());
            for (const auto& object : builtin.document.objects) {
                if (object.name!="Process tank") continue;
                for (const auto axis : {0U,2U}) CHECK(
                    std::abs(object.position[axis]-hall->position[axis])+object.dimensions[axis]*.5F
                    <=hall->dimensions[axis]*.5F);
            }
            CHECK(hall->dimensions[0] >= builtin.document.growable.footprint_width * 0.60F &&
                hall->dimensions[2] >= builtin.document.growable.footprint_depth * 0.80F);
            ++industrial_wide_halls;
            const auto loading_doors = std::find_if(
                builtin.document.objects.begin(), builtin.document.objects.end(),
                [](const auto& object) {
                    return object.name == "Loading bay door row";
                });
            CHECK(loading_doors != builtin.document.objects.end());
            CHECK(loading_doors->face_materials[0] == 7U);
            CHECK(has_named_part("Factory rear service door"));
            CHECK(has_named_part("Factory side ventilation blades"));
            const auto find_part=[&](const char* name) {
                return std::find_if(builtin.document.objects.begin(),builtin.document.objects.end(),
                    [&](const auto& o){return o.name==name;});
            };
            const auto process=find_part("Processing block");
            if (process!=builtin.document.objects.end()) {
                CHECK(std::none_of(process->face_materials.begin(),process->face_materials.end(),
                    [](auto mat){return mat==4U;}));
                const auto plinth=find_part("Factory roof service plinth");
                const auto unit=find_part("Factory roof extraction unit");
                CHECK(plinth!=builtin.document.objects.end() && unit!=builtin.document.objects.end());
                CHECK(std::abs(plinth->position[1]-plinth->dimensions[1]*.5F-
                    process->position[1]-process->dimensions[1]*.5F)<.001F);
                CHECK(std::abs(unit->position[1]-unit->dimensions[1]*.5F-
                    plinth->position[1]-plinth->dimensions[1]*.5F)<.001F);
                for (const auto axis : {0U,2U}) {
                    CHECK(std::abs(plinth->position[axis]-process->position[axis])+
                        plinth->dimensions[axis]*.5F<=process->dimensions[axis]*.5F);
                    CHECK(std::abs(unit->position[axis]-plinth->position[axis])+
                        unit->dimensions[axis]*.5F<=plinth->dimensions[axis]*.5F);
                }
            }
            CHECK(loading_doors->array_count[0] >= 2U &&
                loading_doors->array_count[0] <= 4U);
            CHECK(loading_doors->dimensions[1] >= 2.5F &&
                loading_doors->dimensions[2] <= 0.20F);
            CHECK(builtin.document.materials[4].emission == 0.0F);
            CHECK(builtin.document.materials[4].base_color[2] >
                builtin.document.materials[4].base_color[0]);
            ++industrial_loading_door_rows;
            if (builtin.document.growable.density !=
                    metroplex::assets::GrowableBuildingDensity::High) {
                CHECK(builtin.document.growable.footprint_width >= 8.0F);
                CHECK(builtin.document.growable.footprint_depth >= 12.0F);
                CHECK(builtin.document.growable.footprint_width <= 11.0F);
                CHECK(builtin.document.growable.footprint_depth <= 15.5F);
                ++industrial_low_medium_scale_contracts;
            }
        }
        if (has_named_part("setback terrace")) ++setback_terraces;
        const bool high_urban = builtin.document.growable.density ==
            metroplex::assets::GrowableBuildingDensity::High &&
            builtin.document.growable.use != metroplex::assets::GrowableBuildingUse::Industrial;
        if (high_urban) {
            const auto& secondary = builtin.document.materials[5];
            CHECK(secondary.texture == "wall_mortar_light_01" ||
                secondary.texture == "wall_sprayed_mortar_japan_02" ||
                secondary.texture == "wall_siding_masonry_white_01" ||
                secondary.texture == "wall_tile_beige_01" ||
                secondary.texture == "wall_small_tile_japan_02" ||
                secondary.texture == "wall_concrete_stained_01" ||
                secondary.texture == "wall_microtile_warm_02");
            CHECK(secondary.emission == 0.0F);
            if (builtin.document.growable.use == metroplex::assets::GrowableBuildingUse::Commercial) {
                const std::array<std::array<float,4>,4> street_palette{{
                    {{.78F,.74F,.66F,1}}, {{.74F,.71F,.65F,1}},
                    {{.62F,.49F,.41F,1}}, {{.70F,.72F,.69F,1}}}};
                const bool infill=builtin.document.name=="Ekimae Tenant Building" ||
                    builtin.document.name=="Shopping Street Block";
                CHECK(infill ? secondary.base_color[0]>.70F && secondary.base_color[2]>.65F :
                    std::find(street_palette.begin(),street_palette.end(),secondary.base_color)!=street_palette.end());
            } else {
                CHECK(secondary.base_color[0] >= 0.64F &&
                    secondary.base_color[1] >= 0.68F && secondary.base_color[2] >= 0.62F &&
                    secondary.base_color[0] <= 0.86F && secondary.base_color[1] <= 0.82F &&
                    secondary.base_color[2] <= 0.84F);
            }
            if (secondary.base_color[0] > secondary.base_color[2] + 0.05F)
                ++high_urban_warm_walls;
            if (secondary.base_color[2] > secondary.base_color[0] + 0.05F)
                ++high_urban_cool_walls;
            if (has_named_part("Residential upper setback") ||
                has_named_part("Commercial upper setback") ||
                has_named_part("Office high upper setback"))
                ++high_stepped_mass_assets;
            if (has_named_part("Residential paired wing") ||
                has_named_part("Commercial paired wing") ||
                has_named_part("Office paired wing"))
                ++high_paired_mass_assets;
            const bool has_light_face = std::any_of(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return std::any_of(object.face_materials.begin(), object.face_materials.end(),
                        [](const auto material) { return material == 5U; });
                });
            const bool has_dark_face = std::any_of(builtin.document.objects.begin(),
                builtin.document.objects.end(), [](const auto& object) {
                    return std::any_of(object.face_materials.begin(), object.face_materials.end(),
                        [](const auto material) { return material == 0U; });
                });
            CHECK(has_light_face);
            ++high_urban_light_walls;
            if (has_dark_face) ++high_urban_dark_faces;
        }
        switch (builtin.document.growable.use) {
        case metroplex::assets::GrowableBuildingUse::Residential:
            CHECK(has_named_part("House") || has_named_part("Residential") ||
                has_named_part("Apartment"));
            break;
        case metroplex::assets::GrowableBuildingUse::Commercial:
            CHECK(has_named_part("Shopfront") || has_named_part("shopfront"));
            break;
        case metroplex::assets::GrowableBuildingUse::Industrial:
            CHECK(has_named_part("Production hall") && has_named_part("Exhaust stack"));
            break;
        case metroplex::assets::GrowableBuildingUse::Office:
            CHECK(has_named_part("Office"));
            break;
        default: CHECK(false); break;
        }
        RoadRenderMesh building_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(
            packaged_assets,builtin.document,building_mesh,&error));
        CHECK(!building_mesh.vertices.empty() && !building_mesh.indices.empty());
        if (builtin.document.growable.use==metroplex::assets::GrowableBuildingUse::Industrial) {
            CHECK(metroplex::assets::validate(builtin.document,&error));
            CHECK(building_mesh.indices.size()/3U<2000U);
            std::cout << "Industrial " << builtin.document.name << " objects="
                << builtin.document.objects.size() << " triangles=" << building_mesh.indices.size()/3U << '\n';
        }
        if (detailed) {
            CHECK(metroplex::assets::validate(builtin.document,&error));
            CHECK(building_mesh.indices.size()/3U < 16000U);
            const auto& objects=builtin.document.objects;
            if (builtin.document.name=="Automated Plant") {
                CHECK(has_named_part("Factory clerestory glazing"));
                CHECK(builtin.document.materials[0].emission==0.0F);
                CHECK(builtin.document.materials[0].texture=="wall_corrugated_zinc_bluegrey_02");
            } else {
                const auto plinth=std::find_if(objects.begin(),objects.end(),
                    [](const auto& o){return o.name=="Urban roof service plinth";});
                const auto equipment=std::find_if(objects.begin(),objects.end(),
                    [](const auto& o){return o.name=="Roof equipment";});
                CHECK(plinth!=objects.end() && equipment!=objects.end());
                CHECK(std::abs(equipment->position[1]-equipment->dimensions[1]*.5F-
                    plinth->position[1]-plinth->dimensions[1]*.5F)<.001F);
                CHECK(std::any_of(objects.begin(),objects.end(),[&](const auto& mass) {
                    return mass.dimensions[1]>=1.0F &&
                        std::abs(mass.position[1]+mass.dimensions[1]*.5F-
                            (plinth->position[1]-plinth->dimensions[1]*.5F))<.001F &&
                        std::abs(plinth->position[0]-mass.position[0])+plinth->dimensions[0]*.5F<=mass.dimensions[0]*.5F &&
                        std::abs(plinth->position[2]-mass.position[2])+plinth->dimensions[2]*.5F<=mass.dimensions[2]*.5F;
                }));
            }
            for (const auto& o : builtin.document.objects) {
                if (o.dimensions[1]>3.1F && o.dimensions[0]>1.4F && o.dimensions[2]>1.4F)
                    for (std::size_t f=0;f<4;++f)
                        CHECK(builtin.document.materials[o.face_materials[f]].emission==0.0F);
            }
            std::cout << builtin.document.name << " objects=" << builtin.document.objects.size()
                << " triangles=" << building_mesh.indices.size()/3U << '\n';
        }
    }
    CHECK(emissive_window_facades==0U);
    CHECK(rebuilt_buildings==23U);
    // IDs 28/33 now use the dedicated large-facility contracts above and in
    // metropolitan_building_tests, leaving 36 entries on the legacy grammar.
    CHECK(structured_window_bay_assets==27U);
    CHECK(medium_residential_mass_variants==5U);
    CHECK(medium_residential_courtyard_assets==0U);
    CHECK(medium_commercial_mass_variants==5U);
    CHECK(medium_commercial_plate_assets==3U);
    CHECK(medium_commercial_l_shaped_assets==0U);
    CHECK(medium_commercial_rounded_assets==1U);
    CHECK(medium_commercial_stepped_assets==1U);
    CHECK(medium_office_mass_variants==7U);
    CHECK(medium_office_paired_assets==1U);
    // The replaced Station Mall has an atrium; retained approved models have no L block.
    CHECK(medium_l_shaped_assets==0U);
    CHECK(medium_stepped_assets==0U); // Ordinary office walls no longer form tiered towers.
    CHECK(broad_high_density_assets==10U);
    CHECK(photo_houses==4U && archived_houses==4U && archived_photo_houses==4U);
    // Original house taxonomy includes resolved revision1 specimens; the four
    // selectable revision3 and archived revision2 photo houses were compiled
    // separately above.
    CHECK(pitched_low_residential==7U);
    CHECK(terrace_low_residential==1U && two_tone_low_residential==1U);
    CHECK(gable_low_residential==3U);
    CHECK(hip_low_residential==2U);
    CHECK(mono_pitch_low_residential==2U);
    CHECK(low_business_readable_walls==1U);
    CHECK(low_commercial_roof_copings==0U);
    CHECK(low_commercial_side_bays==0U);
    CHECK(low_office_roof_copings==1U);
    CHECK(low_office_window_bays==1U);
    CHECK(attached_storefronts==1U);
    // All seven industrial IDs are rebuilt and checked by the dedicated geometry test.
    CHECK(industrial_roof_variants==0U);
    CHECK(industrial_roof_materials==0U);
    CHECK(industrial_loading_door_rows==0U);
    CHECK(std::all_of(industrial_roof_palette_seen.begin(),
        industrial_roof_palette_seen.end(), [](const bool seen) { return !seen; }));
    CHECK(industrial_wide_halls==0U);
    CHECK(industrial_low_medium_scale_contracts==0U);
    CHECK(!industrial_sawtooth && !industrial_long_span && !industrial_clerestory);
    CHECK(setback_terraces>=1U); // Metroplex Tower now has its own terrace geometry suite.
    CHECK(high_urban_light_walls==10U);
    CHECK(high_urban_dark_faces==0U); // No upper mass retains the legacy photo material slot.
    CHECK(high_urban_warm_walls>=5U);
    CHECK(high_urban_cool_walls>=4U);
    CHECK(high_stepped_mass_assets==2U);
    CHECK(high_paired_mass_assets==1U);
    metroplex::assets::GrowableBuildingCatalog gallery_catalog;
    gallery_catalog.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    // Square and deep urban addresses must compare occupied plan area too;
    // aspect-mismatched assets previously left half these parcels unused.
    for(const auto site:std::array<std::array<float,2>,2>{{{18.F,18.F},{14.F,22.F}}}) {
        float best_area=0;
        for(const auto& asset:gallery_catalog.assets()) {
            const auto& g=asset.document.growable;
            if(!g.enabled || g.use!=metroplex::assets::GrowableBuildingUse::Office ||
                g.density!=metroplex::assets::GrowableBuildingDensity::Medium || g.level!=2U ||
                g.road_frontage*g.minimum_scale>site[0])continue;
            const float fit=std::min(site[0]/g.footprint_width,site[1]/g.footprint_depth);
            if(fit<g.minimum_scale)continue;
            const float scale=std::min(fit,g.maximum_scale);
            best_area=std::max(best_area,g.footprint_width*g.footprint_depth*scale*scale);
        }
        CHECK(best_area>0);
        for(std::uint64_t seed=0;seed<32;++seed) {
            const auto selected=gallery_catalog.select(metroplex::assets::GrowableBuildingUse::Office,
                metroplex::assets::GrowableBuildingDensity::Medium,2U,site[0],site[1],seed,120.F,140.F);
            CHECK(selected.has_value());
            const auto* selected_doc=gallery_catalog.resolve(selected->revision);
            CHECK(selected_doc!=nullptr);
            const auto& g=selected_doc->growable;
            CHECK(g.footprint_width*g.footprint_depth*selected->scale*selected->scale>=best_area*.84F-.001F);
        }
    }
    constexpr std::array<std::string_view,4U> storefront_material_names{
        "Storefront glazing: grocery","Storefront glazing: cafe",
        "Storefront glazing: laundry","Storefront glazing: retail"};
    // Start from an ordinary apartment glazing quad so each exact storefront
    // name is the only marked family in this focused metadata/UV fixture.
    const auto* apartment_source=gallery_catalog.resolve({gallery_catalog.assets()[3U].revision.id,1U});
    CHECK(apartment_source!=nullptr && apartment_source->name=="Sakura Walkup");
    auto storefront_source=*apartment_source;
    // This fixture renames a base material to probe storefront metadata. Its
    // copied builtin appearance overrides still name the original slot and
    // are irrelevant to this independently edited document.
    storefront_source.appearances.clear();
    const auto glazing_slot=std::find_if(storefront_source.materials.begin(),
        storefront_source.materials.end(),[](const auto& material) {
            return material.name=="Daytime glazing";
        });
    CHECK(glazing_slot!=storefront_source.materials.end());
    const auto glazing_index=static_cast<std::size_t>(
        std::distance(storefront_source.materials.begin(),glazing_slot));
    for (std::size_t family=0U;family<storefront_material_names.size();++family) {
        auto storefront_document=storefront_source;
        storefront_document.materials[glazing_index].name=storefront_material_names[family];
        storefront_document.materials[glazing_index].texture.clear();
        storefront_document.materials[glazing_index].alpha_mode=
            metroplex::assets::AssetAlphaMode::Opaque;
        RoadRenderMesh storefront_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
            storefront_document,storefront_mesh,&error));
        std::size_t marked=0U;
        std::array<float,2U> uv_min{1.0F,1.0F},uv_max{0.0F,0.0F};
        for (const auto& vertex:storefront_mesh.vertices) {
            if ((vertex.asset_material&metroplex::graphics::storefront_glazing_material_marker)==0U)
                continue;
            ++marked;
            CHECK(((vertex.asset_material&
                metroplex::graphics::storefront_glazing_family_mask)>>
                metroplex::graphics::storefront_glazing_family_shift)==family);
            CHECK((vertex.asset_material&3U)==0U);
            CHECK(vertex.road_coordinates[0]>=0.0F&&vertex.road_coordinates[0]<=1.0F);
            CHECK(vertex.road_coordinates[1]>=0.0F&&vertex.road_coordinates[1]<=1.0F);
            for (std::size_t axis=0U;axis<2U;++axis) {
                uv_min[axis]=std::min(uv_min[axis],vertex.road_coordinates[axis]);
                uv_max[axis]=std::max(uv_max[axis],vertex.road_coordinates[axis]);
            }
        }
        CHECK(marked>0U&&uv_min[0]==0.0F&&uv_min[1]==0.0F&&
            uv_max[0]==1.0F&&uv_max[1]==1.0F);
    }
    RoadRenderMesh ordinary_glazing_mesh;
    CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
        storefront_source,ordinary_glazing_mesh,&error));
    CHECK(std::none_of(ordinary_glazing_mesh.vertices.begin(),ordinary_glazing_mesh.vertices.end(),
        [](const auto& vertex) {
            return (vertex.asset_material&
                metroplex::graphics::storefront_glazing_material_marker)!=0U;
        }));
    // Room variants retain both previous revisions and the texture field's
    // legacy window/clear-glazing bit meanings in Near and Far meshes.
    {
        const auto& current=gallery_catalog.assets()[15U];
    CHECK(current.revision.revision==6U);
        const auto* old=gallery_catalog.resolve({current.revision.id,2U});
        CHECK(old && old->provenance.find("photographic room proof")==std::string::npos);
        const auto* proof=gallery_catalog.resolve({current.revision.id,3U});
        CHECK(proof && proof->materials[10].texture=="industrial_workshop_interior_daynight_v01");
        metroplex::graphics::RoadRenderVertex discriminator;
        discriminator.road_flags=16U<<24U;discriminator.asset_material=1U<<7U;
        CHECK(metroplex::graphics::authored_texture_index(discriminator)==16U);
        discriminator.asset_material|=metroplex::graphics::storefront_glazing_material_marker;
        CHECK(metroplex::graphics::authored_texture_index(discriminator)==144U);
        discriminator.asset_material|=metroplex::graphics::clear_glazing_material_marker;
        CHECK(metroplex::graphics::authored_texture_index(discriminator)==16U);
        for(const auto& source:{current.document,
            metroplex::assets::industrial_rebuilds::distant_document(current.document)}) {
            RoadRenderMesh room_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,source,room_mesh,&error));
            std::array<unsigned,3> rooms{};
            std::array<std::array<unsigned,2>,3> variants{};
            for(const auto& v:room_mesh.vertices) {
                CHECK((v.road_profile&0xc0000000U)==0x40000000U);
                CHECK((v.asset_material&metroplex::graphics::architectural_lighting_material_marker)!=0U);
                const auto texture=metroplex::graphics::authored_texture_index(v);
                if(texture<128U || texture>130U)continue;
                CHECK((v.asset_material&metroplex::graphics::storefront_glazing_material_marker)!=0U);
                const auto family=(v.asset_material>>24U)&3U;
                CHECK(family<3U);++rooms[family];
                if(family<2U)++variants[texture-128U][family];
                CHECK(v.road_coordinates[0]>=0 && v.road_coordinates[0]<=1);
                CHECK(v.road_coordinates[1]>=0 && v.road_coordinates[1]<=1);
            }
            CHECK(rooms[0]>0 && rooms[1]>0 && rooms[2]==4U);
            for(const auto& variant:variants)CHECK(variant[0]>0 && variant[1]>0);
            CHECK(metroplex::graphics::collect_street_lamp_positions(room_mesh).empty());
        }
        RoadRenderMesh archived;
        CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,*old,archived,&error));
        CHECK(std::none_of(archived.vertices.begin(),archived.vertices.end(),[](const auto& v) {
            return ((v.road_flags>>24U)&127U)==127U || v.road_profile!=0;
        }));
        CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,*proof,archived,&error));
        CHECK(std::any_of(archived.vertices.begin(),archived.vertices.end(),[](const auto& v) {
            return metroplex::graphics::authored_texture_index(v)==127U;
        }));
    }
    // Every trade owns one stable atlas in Near and Far, while the prior
    // published documents and their generated meshes remain exact archives.
    for(std::size_t ordinal=0;ordinal<metroplex::assets::industrial_interiors::indices.size();++ordinal) {
        const auto slot=metroplex::assets::industrial_interiors::indices[ordinal];
        const auto& current=gallery_catalog.assets()[slot];
        CHECK(current.revision.revision==(slot<84U?3U:2U));
        CHECK(metroplex::assets::industrial_interiors::active(current.document));
        const auto expected_texture=static_cast<unsigned>(131U+ordinal);
        for(const auto& source:{current.document,
            metroplex::assets::industrial_rebuilds::distant_document(current.document)}) {
            RoadRenderMesh room_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,source,room_mesh,&error));
            CHECK(!room_mesh.vertices.empty());
            std::array<unsigned,3> families{};
            for(const auto& v:room_mesh.vertices) {
                CHECK((v.road_profile&0xf0000000U)==0x20000000U);
                CHECK(((v.road_profile>>24U)&15U)==ordinal);
                CHECK((v.asset_material&metroplex::graphics::architectural_lighting_material_marker)!=0U);
                for(unsigned axis=0;axis<3;++axis) {
                    const float local=float((v.road_profile>>(axis*8U))&255U)*(64.F/255.F)-32.F;
                    CHECK(std::abs(local-std::clamp(v.position[axis],-32.F,32.F))<=32.F/255.F+.0001F);
                }
                const auto texture=metroplex::graphics::authored_texture_index(v);
                if(texture<131U || texture>143U)continue;
                CHECK(texture==expected_texture);
                CHECK((v.asset_material&metroplex::graphics::storefront_glazing_material_marker)!=0U);
                const auto family=(v.asset_material>>metroplex::graphics::storefront_glazing_family_shift)&3U;
                CHECK(family<3U);++families[family];
                for(const float uv:v.road_coordinates)CHECK(uv>=0.F && uv<=1.F);
            }
            // Foundry and food-production windows deliberately overlook the
            // factory floor. Other trades include their actual office views.
            if(slot!=20U && slot!=85U)CHECK(families[0]>0U);
            CHECK(families[1]+families[2]>0U && families[2]>0U);
            CHECK(metroplex::graphics::collect_street_lamp_positions(room_mesh).empty());
            unsigned rear_vertices=0U,plates=0U;
            for(const auto& object:source.objects) {
                if(!object.name.starts_with("Industrial photographic rear wall [face +Z]"))continue;
                ++plates;
                auto isolated=source;isolated.objects={object};
                RoadRenderMesh plate;
                CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,isolated,plate,&error));
                // The opening must not acquire opaque sides/back faces. This
                // also covers the warehouse's office-family reception plate.
                CHECK(plate.vertices.size()==4U && plate.indices.size()==6U);
                const auto family=(plate.vertices.front().asset_material>>
                    metroplex::graphics::storefront_glazing_family_shift)&3U;
                CHECK(family==2U || (slot==17U && family==0U));
                if(family==2U)rear_vertices+=4U;
                std::array<float,2> low{1,1},high{0,0};
                for(const auto& vertex:plate.vertices) {
                    CHECK(metroplex::graphics::authored_texture_index(vertex)==expected_texture);
                    for(unsigned axis=0;axis<2;++axis) {
                        low[axis]=std::min(low[axis],vertex.road_coordinates[axis]);
                        high[axis]=std::max(high[axis],vertex.road_coordinates[axis]);
                    }
                }
                CHECK(low[0]==0.F && low[1]==0.F && high[0]==1.F && high[1]==1.F);
            }
            CHECK(plates>0U && families[2]==rear_vertices);
            // A wide rear wall must not splice two independent photographic
            // vanishing points through the middle of a loading aperture.
            std::vector<std::array<float,3>> continuous_bays;
            if(slot==20U)continuous_bays={{{-3.F,4.4F,-11.65F}},{{9.3F,3.7F,.74F}}};
            if(slot==21U)continuous_bays={{{3.6F,5.2F,-11.65F}}};
            if(slot==88U)continuous_bays={{{3.F,4.2F,-9.1F}}};
            if(slot==89U)continuous_bays={{{-5.F,4.4F,-11.15F}},{{9.5F,3.8F,-.24F}}};
            if(slot==90U)continuous_bays={{{-6.4F,5.4F,-11.6F}},{{4.2F,5.F,-11.6F}}};
            for(const auto& bay:continuous_bays) {
                CHECK(std::any_of(source.objects.begin(),source.objects.end(),[&](const auto& rear_panel) {
                    return rear_panel.name.starts_with("Industrial photographic rear wall [face +Z]") &&
                        std::abs(rear_panel.position[2]-bay[2])<.001F &&
                        rear_panel.position[0]-rear_panel.dimensions[0]*.5F<=bay[0]-bay[1]*.5F+.001F &&
                        rear_panel.position[0]+rear_panel.dimensions[0]*.5F>=bay[0]+bay[1]*.5F-.001F;
                }));
            }
            if(slot==84U) {
                unsigned northlights=0;
                for(const auto& object:source.objects)if(object.name=="Sawtooth vertical northlight glazing") {
                    ++northlights;
                    for(const auto glazing_material:object.face_materials)
                        CHECK(source.materials[glazing_material].texture!=metroplex::assets::industrial_interiors::texture(slot));
                }
                CHECK(northlights==4U);
            }
        }
        const unsigned previous_revision=slot<84U?2U:1U;
        const auto* previous=gallery_catalog.resolve({current.revision.id,previous_revision});
        CHECK(previous && !metroplex::assets::industrial_interiors::active(*previous));
        std::string filename=current.document.name;
        for(auto& c:filename)c=c==' '?'-':static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        AssetDocument frozen;
        CHECK(metroplex::assets::load_document(packaged_assets/"projects/buildings/archive"/
            (filename+"-revision"+std::to_string(previous_revision)+".massetproj"),frozen,&error));
        CHECK(metroplex::assets::deterministic_hash(frozen)==metroplex::assets::deterministic_hash(*previous));
        CHECK(metroplex::assets::deterministic_hash(frozen)==metroplex::assets::deterministic_hash(
            metroplex::assets::industrial_rebuilds::previous_document(slot)));
        for(const bool distant:{false,true}) {
            const auto source=distant?metroplex::assets::industrial_rebuilds::distant_document(*previous):*previous;
            const auto archived=distant?metroplex::assets::industrial_rebuilds::distant_document(frozen):frozen;
            CHECK(metroplex::assets::deterministic_hash(source)==metroplex::assets::deterministic_hash(archived));
            RoadRenderMesh old_mesh,archive_mesh;
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,source,old_mesh,&error));
            CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,archived,archive_mesh,&error));
            CHECK(same_render_mesh(old_mesh,archive_mesh));
            for(const auto& vertex:old_mesh.vertices) {
                const auto texture=metroplex::graphics::authored_texture_index(vertex);
                CHECK(texture<131U || texture>143U);
                CHECK((vertex.road_profile&0xf0000000U)!=0x20000000U);
            }
        }
    }
    // Integration regression: a valid document is insufficient. Gallery and
    // live city both append lot dressing AFTER compiling that document; the
    // retired threshold-name heuristic used to create a second entrance here.
    unsigned recessed_gallery_checks=0;
    constexpr std::array<std::size_t,7> recessed_gallery_slots{3U,8U,9U,10U,42U,45U,56U};
    for(std::size_t index=0;index<gallery_catalog.assets().size();++index) {
        const auto& doc=gallery_catalog.assets()[index].document;
        // Stable slots survive reference-driven display-name changes.
        if(std::find(recessed_gallery_slots.begin(),recessed_gallery_slots.end(),index)==
            recessed_gallery_slots.end())continue;
        RoadRenderMesh body,complete;
        CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,body,&error));
        CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
            gallery_catalog,packaged_assets,index,1U,complete,nullptr,&error));
        CHECK(complete.vertices.size()>body.vertices.size()); // lot dressing or household props still present
        const auto centers=metroplex::graphics::japanese_sign_face_centers(body);
        for(std::size_t i=0;i<body.vertices.size();++i) if(std::isfinite(centers[i])) {
            for(std::size_t j=i+1;j<std::min(body.vertices.size(),i+4);++j) {
                if(centers[j]!=centers[i]) continue;
                // This is the final world body after append_transformed, not
                // merely the source document's nominal width/height ratio.
                CHECK(std::abs((complete.vertices[j].position[1]-complete.vertices[i].position[1])-
                    (body.vertices[j].position[1]-body.vertices[i].position[1]))<.00001F);
                const float source_width=std::hypot(body.vertices[j].position[0]-body.vertices[i].position[0],
                    body.vertices[j].position[2]-body.vertices[i].position[2]);
                const float world_width=std::hypot(complete.vertices[j].position[0]-complete.vertices[i].position[0],
                    complete.vertices[j].position[2]-complete.vertices[i].position[2]);
                CHECK(std::abs(source_width-world_width)<.00001F);
            }
        }
        for(std::size_t i=body.vertices.size();i<complete.vertices.size();++i) {
            const auto& v=complete.vertices[i];
            // Single-item page is at origin, rotated pi. No dressing-generated
            // vertical door or canopy may stand beyond the authored street face.
            CHECK(!(v.position[1]>.5F && v.position[1]<3.1F &&
                -v.position[2]>doc.growable.footprint_depth*.5F+.001F));
            CHECK(!(std::abs(v.color[0]-.82F)<1e-6F && std::abs(v.color[1]-.64F)<1e-6F &&
                std::abs(v.color[2]-.35F)<1e-6F)); // fallback wooden deck
        }
        ++recessed_gallery_checks;
    }
    CHECK(recessed_gallery_checks==7U);
    metroplex::graphics::GrowableBuildingGalleryLayout gallery_layout{};
    RoadRenderMesh gallery_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_mesh(
        gallery_catalog, packaged_assets, gallery_mesh, &gallery_layout, &error));
    CHECK(gallery_layout.building_count==builtins.size());
    CHECK(gallery_layout.width>80.0 && gallery_layout.depth>70.0);
    CHECK(gallery_layout.maximum_height>=44.0);
    CHECK(!gallery_mesh.vertices.empty() && !gallery_mesh.indices.empty());
    std::array<bool, 11U> medium_commercial_selection_coverage{};
    // Stable catalog identities across renamed, meter-authored storefronts.
    constexpr std::array<std::size_t,11> medium_slots{11,12,39,41,49,50,53,58,68,73,75};
    constexpr std::array<std::array<float,2>,11> medium_sites{{
        {12,15},{16,19},{10,13},{9,14},{12,14},{24,26},
        {24,24},{28,24},{28,26},{18,22},{16,20}}};
    for (const auto& site:medium_sites) for (std::uint64_t seed=0;seed<256;++seed) {
        const auto selection=gallery_catalog.select(
            metroplex::assets::GrowableBuildingUse::Commercial,
            metroplex::assets::GrowableBuildingDensity::Medium,2U,site[0],site[1],seed);
        CHECK(selection.has_value());
        const auto* selected=gallery_catalog.resolve(selection->revision);
        CHECK(selected!=nullptr);
        const auto found=std::find_if(medium_slots.begin(),medium_slots.end(),
            [&](const auto slot){return builtins[slot].revision.id==selection->revision.id;});
        CHECK(found!=medium_slots.end());
        medium_commercial_selection_coverage[static_cast<std::size_t>(found-medium_slots.begin())]=true;
        CHECK(selection->scale==1.F);
        CHECK(selected->growable.footprint_width<=site[0] && selected->growable.footprint_depth<=site[1]);
    }
    CHECK(std::all_of(medium_commercial_selection_coverage.begin(),
        medium_commercial_selection_coverage.end(),
        [](const bool selected) { return selected; }));
    RoadRenderMesh repeated_gallery;
    metroplex::graphics::GrowableBuildingGalleryLayout repeated_layout{};
    CHECK(metroplex::graphics::build_growable_building_gallery_mesh(
        gallery_catalog, packaged_assets, repeated_gallery, &repeated_layout, &error));
    CHECK(repeated_gallery.vertices.size()==gallery_mesh.vertices.size());
    CHECK(repeated_gallery.indices==gallery_mesh.indices);
    metroplex::graphics::GrowableBuildingGalleryLayout page_layout{};
    RoadRenderMesh page_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        gallery_catalog,packaged_assets,12U,6U,page_mesh,&page_layout,&error));
    CHECK(page_layout.building_count==6U);
    CHECK(page_layout.width>25.0 && page_layout.depth>25.0);
    CHECK(!page_mesh.vertices.empty() && !page_mesh.indices.empty());
    metroplex::graphics::GrowableBuildingGalleryLayout final_page_layout{};
    RoadRenderMesh final_page_mesh;
    CHECK(metroplex::graphics::build_growable_building_gallery_page_mesh(
        gallery_catalog,packaged_assets,24U,12U,final_page_mesh,&final_page_layout,&error));
    CHECK(final_page_layout.building_count==12U);
    constexpr std::array<std::size_t,6> japan_baseline_indices{0U,3U,8U,45U,56U,42U};
    RoadRenderMesh japan_baseline_mesh;
    CHECK(metroplex::graphics::build_growable_building_mixed_street_mesh(
        gallery_catalog,packaged_assets,japan_baseline_indices,japan_baseline_mesh,&error));
    CHECK(!japan_baseline_mesh.vertices.empty()&&!japan_baseline_mesh.indices.empty());
    std::size_t resolved_storefront_vertices=0U,storefront_interior_vertices=0U;
    std::array<bool,4U> storefront_families_seen{};
    std::array<bool,4U> expected_storefront_families{};
    // This street now mixes rebuilt physical storefronts and preserved legacy
    // interior-parallax storefronts. Require exactly the source families to
    // survive world transforms; all four encodings are tested above separately.
    for(const auto index:japan_baseline_indices) {
        const auto& source=gallery_catalog.assets()[index].document;
        for(const auto& object:source.objects)for(const auto slot:object.face_materials) {
            const auto& source_material=source.materials[slot];
            if(!source_material.texture.empty() || source_material.alpha_mode!=metroplex::assets::AssetAlphaMode::Opaque)
                continue;
            for(std::size_t family=0;family<storefront_material_names.size();++family)
                if(source_material.name==storefront_material_names[family])expected_storefront_families[family]=true;
        }
    }
    for (const auto& vertex:japan_baseline_mesh.vertices) {
        const auto texture=metroplex::graphics::authored_texture_index(vertex);
        CHECK(texture!=46U); // generic sign_shop must be resolved in the world path
        resolved_storefront_vertices+=texture>=58U&&texture<=69U?1U:0U;
        // This fixture counts untextured legacy parallax families only.
        // Textured grocery interiors have their own production review.
        if (texture==0U && (vertex.asset_material&
                metroplex::graphics::storefront_glazing_material_marker)!=0U) {
            ++storefront_interior_vertices;
            const auto family=(vertex.asset_material&
                metroplex::graphics::storefront_glazing_family_mask)>>
                metroplex::graphics::storefront_glazing_family_shift;
            storefront_families_seen[family]=true;
            CHECK((vertex.asset_material&(1U<<22U))!=0U); // schedule survives transform
            CHECK((vertex.asset_material&3U)==0U); // opaque, single sided
            CHECK(vertex.road_coordinates[0]>=0.0F&&vertex.road_coordinates[0]<=1.0F);
            CHECK(vertex.road_coordinates[1]>=0.0F&&vertex.road_coordinates[1]<=1.0F);
        }
    }
    CHECK(resolved_storefront_vertices>0U);
    const bool expects_legacy_interior=std::any_of(expected_storefront_families.begin(),expected_storefront_families.end(),[](const bool expected){return expected;});
    CHECK(expects_legacy_interior ? storefront_interior_vertices>0U : storefront_interior_vertices==0U);
    CHECK(storefront_families_seen==expected_storefront_families);
    for (std::size_t triangle=0U;triangle+2U<japan_baseline_mesh.indices.size();triangle+=3U) {
        const auto first=metroplex::graphics::authored_texture_index(
            japan_baseline_mesh.vertices[japan_baseline_mesh.indices[triangle]]);
        if (first<58U||first>69U) continue;
        CHECK(metroplex::graphics::authored_texture_index(
            japan_baseline_mesh.vertices[japan_baseline_mesh.indices[triangle+1U]])==first);
        CHECK(metroplex::graphics::authored_texture_index(
            japan_baseline_mesh.vertices[japan_baseline_mesh.indices[triangle+2U]])==first);
    }
    RoadRenderMesh repeated_japan_baseline;
    CHECK(metroplex::graphics::build_growable_building_mixed_street_mesh(
        gallery_catalog,packaged_assets,japan_baseline_indices,repeated_japan_baseline,&error));
    CHECK(repeated_japan_baseline.vertices.size()==japan_baseline_mesh.vertices.size());
    for (std::size_t vertex=0U;vertex<japan_baseline_mesh.vertices.size();++vertex)
        CHECK(repeated_japan_baseline.vertices[vertex].road_flags==
            japan_baseline_mesh.vertices[vertex].road_flags);
    // Built-ins now own their business identity before preview/world rendering.
    // Placeholder randomization must not rename a signed building per street copy.
    for(const auto& asset:gallery_catalog.assets()) {
        if(asset.document.growable.use==metroplex::assets::GrowableBuildingUse::Residential ||
            metroplex::assets::photo_building_sites::owns_lot(asset.document))continue;
        for(const auto placeholder:{"sign_shop","sign_office","sign_factory"}) {
            if(metroplex::assets::uses_business_texture(asset.document,placeholder))std::cerr<<"placeholder asset="<<asset.document.name<<" texture="<<placeholder<<'\n';
            CHECK(!metroplex::assets::uses_business_texture(asset.document,placeholder));
        }
    }
    // Signed shops/offices keep the identity contract below. Factory polish
    // also reuses authored company plates without renaming them per copy.
    constexpr std::array<std::size_t,15> signed_identity_indices{
        8U,45U,49U,53U,66U,68U,69U,22U,23U,24U,25U,47U,70U,71U,72U};
    unsigned identity_checks=0;
    const auto sign_catalog=metroplex::test::revision_one_catalog(gallery_catalog);
    for(const auto index:signed_identity_indices) {
        const auto& doc=sign_catalog.assets()[index].document;
        const auto* primary=metroplex::assets::primary_business_identity(doc);
        CHECK(primary!=nullptr && !metroplex::assets::signed_building_name(doc).empty());
        const auto printed_name=metroplex::assets::signed_building_name(doc);
        CHECK(printed_name.find(primary->name)!=std::string::npos);
        RoadRenderMesh source,world;
        CHECK(metroplex::graphics::build_asset_preview_mesh(packaged_assets,doc,source,&error));
        const std::array<std::size_t,1> indices{index};
        CHECK(metroplex::graphics::build_growable_building_mixed_street_mesh(
            sign_catalog,packaged_assets,indices,world,&error));
        unsigned active_identities=0;
        for(const auto& identity:metroplex::assets::business_sign_identities) {
            const auto has_texture=[&](const auto& mesh) {
                return std::any_of(mesh.vertices.begin(),mesh.vertices.end(),[&](const auto& v) {
                    return ((v.road_flags>>24U)&0x7fU)==identity.id;
                });
            };
            const bool authored=metroplex::assets::uses_business_texture(doc,identity.texture);
            CHECK(has_texture(source)==authored);
            CHECK(has_texture(world)==authored);
            active_identities+=authored?1U:0U;
        }
        CHECK(active_identities>0U);
        ++identity_checks;
    }
    CHECK(identity_checks==signed_identity_indices.size());
    // Caller order and exact catalogue IDs are part of the QA contract. A
    // reordered set must not silently collapse into a consecutive page or a
    // repeated first model.
    constexpr std::array<std::size_t,6> reordered_baseline{42U,56U,45U,8U,3U,0U};
    RoadRenderMesh reordered_baseline_mesh;
    CHECK(metroplex::graphics::build_growable_building_mixed_street_mesh(
        gallery_catalog,packaged_assets,reordered_baseline,reordered_baseline_mesh,&error));
    CHECK(reordered_baseline_mesh.vertices.size()==japan_baseline_mesh.vertices.size());
    CHECK(reordered_baseline_mesh.indices.size()==japan_baseline_mesh.indices.size());
    CHECK(!std::equal(reordered_baseline_mesh.vertices.begin(),
        reordered_baseline_mesh.vertices.end(),japan_baseline_mesh.vertices.begin(),
        [](const auto& left,const auto& right) {
            return std::equal(std::begin(left.position),std::end(left.position),
                std::begin(right.position))&&left.road_flags==right.road_flags;
        }));
    RoadRenderMesh invalid_mixed_mesh;
    const std::array<std::size_t,1> invalid_mixed_index{gallery_catalog.size()};
    CHECK(!metroplex::graphics::build_growable_building_mixed_street_mesh(
        gallery_catalog,packaged_assets,std::span<const std::size_t>{},
        invalid_mixed_mesh,&error));
    CHECK(!metroplex::graphics::build_growable_building_mixed_street_mesh(
        gallery_catalog,packaged_assets,invalid_mixed_index,invalid_mixed_mesh,&error));
    std::filesystem::remove_all(root, ec);
    return 0;
    };
    const auto source_case=[&]() -> int {
    auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(source_root/"shaders"/"basic.hlsl"))
        source_root=std::filesystem::current_path().parent_path().parent_path();
    const auto growableMeshSource=read_text(source_root/"engine"/"graphics"/
        "growable_building_mesh.cpp");
    // The mutation gate is deliberately exact: office and wayfinding IDs must
    // never enter the storefront identity pool.
    CHECK(growableMeshSource.find(
            "use==assets::GrowableBuildingUse::Commercial")!=std::string::npos &&
        growableMeshSource.find(
            "authored_texture_index(vertex)==46U")!=std::string::npos);
    const auto shader=read_text(source_root/"shaders"/"basic.hlsl");
    CHECK(shader.find("(encodedTexture >= 96U && encodedTexture <= 115U)") != std::string::npos);
    const auto storefrontShaderBegin=shader.find("float4 storefrontInterior(");
    const auto storefrontShaderEnd=shader.find("bool vegetationTexturesAvailable",
        storefrontShaderBegin);
    const auto storefrontShader=storefrontShaderBegin!=std::string::npos&&
        storefrontShaderEnd!=std::string::npos ?
        shader.substr(storefrontShaderBegin,storefrontShaderEnd-storefrontShaderBegin) :
        std::string{};
    CHECK(shader.find("float storefrontUvPhysicalAspect(PixelInput input)")!=
            std::string::npos &&
        shader.find("uvDx.x*uvDy.y-uvDy.x*uvDx.y")!=std::string::npos &&
        shader.find("if(abs(determinant)<1.0e-7f) return 1.0f")!=
            std::string::npos &&
        shader.find("metresU/metresV,.08f,12.0f")!=std::string::npos &&
        shader.find("machineUv.x*panePhysicalAspect/3.0f")!=
            std::string::npos &&
        shader.find("length(physicalDoorUv)")!=std::string::npos &&
        shader.find("float2 storefrontInteriorCoverUv(float2 sourceUv,float panePhysicalAspect)")!=
            std::string::npos &&
        shader.find("const float imageAspect=1.5f")!=std::string::npos &&
        shader.find("imageAspect/panePhysicalAspect")!=std::string::npos &&
        shader.find("panePhysicalAspect/imageAspect")!=std::string::npos &&
        shader.find("float4 storefrontInterior(float2 sourceUv,uint family,float footprint,")!=
            std::string::npos &&
        shader.find("family==0U")!=std::string::npos &&
        shader.find("family==1U")!=std::string::npos &&
        shader.find("family==2U")!=std::string::npos &&
        shader.find("storefrontFootprint=max(length(ddx(input.roadCoordinates))")!=
            std::string::npos &&
        shader.find("if(roadTextureSliceCount>=77U)")!=std::string::npos &&
        shader.find("float3(interiorUv,73.0f+storefrontFamily)")!=std::string::npos &&
        shader.find("sampleMaterialTextureGrad(")!=std::string::npos &&
        shader.find("reflectedLight*=.88f*(1.0f-paneFresnel)")!=std::string::npos &&
        shader.find("diagnosticGlazingRadiance*=.16f+.62f*paneFresnel")!=
            std::string::npos &&
        shader.find("authoredEmissionMask=.07f+interior.a*.16f")!=std::string::npos &&
        storefrontShader.find("camera")==std::string::npos &&
        storefrontShader.find("nightFactor")==std::string::npos);
    const auto postShader=read_text(source_root/"shaders"/"post_process.hlsl");
    CHECK(postShader.find("atmosphere_optical_depth(")!=
            std::string::npos &&
        postShader.find("color=color*transmission+activeAir*(1.0f-transmission)")!=
            std::string::npos &&
        postShader.find("if (!cinemaEnabled() && horizonHaze > 0.0f")==
            std::string::npos &&
        postShader.find("max(0.0f,centerDepth-80.0f)*.00014f")==std::string::npos);
    const auto terrainShader=read_text(source_root/"shaders"/"terrain.hlsl");
    // The optional normal specialization must not shift the b2 ABI. Its
    // constant alias is introduced only after the unchanged declaration.
    CHECK(terrainShader.find("    uint debugMode;")<terrainShader.find("#define debugMode 0U") &&
        terrainShader.find("#if defined(METROPLEX_SPECIALIZED_NORMAL_TERRAIN)")!=std::string::npos);

    // Zero-contribution weather fields may be elided, but no positive blend
    // weight or derivative-dependent material sampling may be discarded.
    const auto weatherGate=terrainShader.find("[branch] if (rockReveal > 0.0f || soilReveal > 0.0f || dryTurf > 0.0f)");
    const auto weatherField=terrainShader.find("const float2 weatherDomain =");
    const auto weatherLastBlend=terrainShader.find("color = lerp(color, drySoilColor, dryTurf)");
    CHECK(weatherGate!=std::string::npos && weatherGate<weatherField && weatherField<weatherLastBlend &&
        terrainShader.find("const float dryTurf =")<weatherGate);

    // Source contract only: river-close and H1100 captures still own visual
    // acceptance. Generated non-seamless RGB must use three interior patches;
    // its relative detail may modulate, but never replace, macro ecology.
    CHECK(terrainShader.find(
            "float4 sampleTerrainInteriorPatches(float2 worldXZ")!=
            std::string::npos &&
        terrainShader.find("for (uint index = 0U; index < 3U; ++index)")!=
            std::string::npos &&
        terrainShader.find("0.055f.xx, 0.945f.xx")!=std::string::npos &&
        terrainShader.find("const bool sampleMeadowPhoto")!=std::string::npos &&
        terrainShader.find("const bool sampleAlluviumPhoto")!=std::string::npos &&
        terrainShader.find("const float3 macroMeadow=cinemaMeadow")!=
            std::string::npos &&
        terrainShader.find("meadow = macroMeadow * lerp")!=std::string::npos &&
        terrainShader.find("float3 woodlandWeights : TEXCOORD5")!=
            std::string::npos &&
        terrainShader.find("dry_cover == 3U ? 1.0f : 0.0f")!=
            std::string::npos &&
        terrainShader.find("dry_cover == 4U ? 1.0f : 0.0f")!=
            std::string::npos &&
        terrainShader.find("dry_cover == 5U ? 1.0f : 0.0f")!=
            std::string::npos &&
        terrainShader.find("const float woodlandMembership = saturate")!=
            std::string::npos &&
        terrainShader.find("color = lerp(color, woodlandFloor, woodlandWeight * .90f)")!=
            std::string::npos &&
        terrainShader.find("surface_roughness = lerp(surface_roughness, woodlandRoughness")!=
            std::string::npos &&
        terrainShader.find("const float wetBank = 1.0f - smoothstep")!=
            std::string::npos &&
        terrainShader.find("const float dryBank = smoothstep")!=
            std::string::npos &&
        terrainShader.find("color=lerp(color,bank,shore_f);")!=
            std::string::npos);
    const auto woodland_one_hot=[](unsigned cover) {
        return std::array<double,3U>{cover==3U?1.0:0.0,
            cover==4U?1.0:0.0,cover==5U?1.0:0.0};
    };
    const auto interpolated_woodland=[&](unsigned left,unsigned right,double t) {
        const auto a=woodland_one_hot(left),b=woodland_one_hot(right);
        double sum=0.0;
        for(std::size_t i=0;i<a.size();++i) sum+=(1.0-t)*a[i]+t*b[i];
        return sum;
    };
    for(double t:{0.0,0.25,0.5,0.75,1.0}) {
        CHECK(interpolated_woodland(2U,6U,t)==0.0); // grass -> rock
        CHECK(std::abs(interpolated_woodland(4U,2U,t)-(1.0-t))<1.0e-12);
        CHECK(std::abs(interpolated_woodland(3U,5U,t)-1.0)<1.0e-12);
    }
    // Check the shader branches without depending on a comment or whitespace.
    const auto terrainTokens=metroplex::test_shader_contract::tokens(terrainShader);
    const auto cinematicWoodlandBegin=terrainTokens.find("if(cinemaEnabled()){");
    const auto normalWoodlandBegin=terrainTokens.find("if(!cinemaEnabled()){",cinematicWoodlandBegin);
    CHECK(cinematicWoodlandBegin!=std::string::npos && normalWoodlandBegin!=std::string::npos);
    const auto opening=terrainTokens.find('{',normalWoodlandBegin);
    std::size_t normalWoodlandEnd=opening;
    unsigned depth=0;
    for(;normalWoodlandEnd<terrainTokens.size();++normalWoodlandEnd) {
        if(terrainTokens[normalWoodlandEnd]=='{')++depth;
        else if(terrainTokens[normalWoodlandEnd]=='}' && --depth==0U)break;
    }
    CHECK(opening!=std::string::npos && normalWoodlandEnd<terrainTokens.size());
    const auto cinematicWoodland=terrainTokens.substr(cinematicWoodlandBegin,
        normalWoodlandBegin-cinematicWoodlandBegin);
    const auto normalWoodland=terrainTokens.substr(normalWoodlandBegin,
        normalWoodlandEnd-normalWoodlandBegin);
    CHECK(terrainTokens.find("constfloatlod=material_lod(cameraWorldHeight);")!=std::string::npos &&
        cinematicWoodland.find("woodlandMembership*grass_f;")!=std::string::npos &&
        cinematicWoodland.find("lerp(1.0f,.08f,lod)")==std::string::npos &&
        cinematicWoodland.find("color=lerp(color,woodlandFloor,woodlandWeight*.90f);")!=std::string::npos);
    CHECK(normalWoodland.find("woodlandFloorAlbedo(normalizedWoodland,")!=std::string::npos &&
        normalWoodland.find("woodlandMembership*saturate(1.0f-rock_f-shore_f);")!=std::string::npos &&
        normalWoodland.find("lerp(1.0f,.08f,lod)")==std::string::npos &&
        normalWoodland.find("color=lerp(color,woodlandFloor,woodlandWeight);")!=std::string::npos &&
        normalWoodland.find("roadTextureSliceCount>=17U")!=std::string::npos);
    const auto temporalBegin=postShader.find(
        "float4 temporalResolvePS(FullscreenOutput input) : SV_TARGET");
    const auto temporalEnd=postShader.find(
        "float4 bloomExtractPS(FullscreenOutput input) : SV_TARGET",temporalBegin);
    CHECK(temporalBegin!=std::string::npos && temporalEnd!=std::string::npos);
    const auto temporalShader=postShader.substr(
        temporalBegin,temporalEnd-temporalBegin);
    // TAA history is constrained by the measured 3x3 colour population. A
    // fixed HDR allowance can preserve a distinct mean on an otherwise flat
    // resident page, so the contract explicitly excludes that former path.
    CHECK(temporalShader.find("clampDirections[8]")!=std::string::npos &&
        temporalShader.find("neighborhoodSum / 9.0f")!=std::string::npos &&
        temporalShader.find("neighborhoodSquareSum / 9.0f")!=std::string::npos &&
        temporalShader.find("max(neighborhoodMin,")!=std::string::npos &&
        temporalShader.find("min(neighborhoodMax,")!=std::string::npos &&
        temporalShader.find("history = clamp(history, historyMinimum, historyMaximum)")!=
            std::string::npos &&
        temporalShader.find("0.012f")==std::string::npos);
    const auto lampDiagnosticBegin=postShader.find(
        "if (photoFocusDepth == -9.0f)");
    const auto lampDiagnosticEnd=postShader.find(
        "if (photoFocusDepth == -8.0f)",lampDiagnosticBegin);
    CHECK(lampDiagnosticBegin!=std::string::npos &&
        lampDiagnosticEnd!=std::string::npos);
    const auto lampDiagnostic=postShader.substr(
        lampDiagnosticBegin,lampDiagnosticEnd-lampDiagnosticBegin);
    // Both halves replay the complete camera through litScene. The only
    // difference is whether the production local-lamp depth-ray is applied.
    CHECK(postShader.find("float3 litScene(FullscreenOutput input,float localOcclusionEnabled)")!=
            std::string::npos &&
        postShader.find("if(localOcclusionEnabled>.5f && weight>.001f && postTier<3U)")!=
            std::string::npos &&
        postShader.find("float localLampDepthSoftness(float receiverDistance)")!=
            std::string::npos &&
        postShader.find("float localLampOcclusionVisibility(float maximumOcclusion,float continuousSupport)")!=
            std::string::npos &&
        postShader.find("currentMaximum=max(currentMaximum,sampleOcclusion)")!=
            std::string::npos &&
        postShader.find("if(currentSupport>=2.0f)")!=
            std::string::npos &&
        postShader.find("static const float2 emitterPattern[5]")!=
            std::string::npos &&
        postShader.find("const float emitterRadius=.30f")!=std::string::npos &&
        postShader.find("emitterNormal=normalize(localLampUpCutoff.xyz")!=
            std::string::npos &&
        postShader.find("emitterTangent=cross(emitterNormal,delta/max(.01f,distance))")!=
            std::string::npos &&
        postShader.find("emitterBitangent=normalize(")!=std::string::npos &&
        postShader.find("float3(emitterPattern[emitterSample]*emitterRadius,0.0f)")==
            std::string::npos &&
        postShader.find("emitterCount=postTier==0U?5U:postTier==1U?3U:1U")!=std::string::npos &&
        postShader.find("rayStepCount=postTier==0U?8U:postTier==1U?6U:4U")!=std::string::npos &&
        postShader.find("emitterSample<emitterCount")!=std::string::npos &&
        postShader.find("step<=rayStepCount")!=std::string::npos &&
        postShader.find("float(step)/float(rayStepCount+1U)")!=std::string::npos &&
        postShader.find("if (postTier==1U) emitterOffset=reducedPattern[emitterSample]")!=std::string::npos &&
        postShader.find("weight*=areaVisibility/float(emitterCount)")!=
            std::string::npos &&
        postShader.find("weight*=1-smoothstep(thickness,thickness+.65f,difference)")==
            std::string::npos &&
        lampDiagnostic.find("input.uv.x=frac(input.uv.x*2.0f)")!=
            std::string::npos &&
        lampDiagnostic.find("litScene(input,panel==0U ? 0.0f : 1.0f)")!=
            std::string::npos);
    const auto smooth_step=[](double edge0,double edge1,double value) {
        const auto t=std::clamp((value-edge0)/(edge1-edge0),0.0,1.0);
        return t*t*(3.0-2.0*t);
    };
    const auto local_lamp_visibility=[&](double maximum_occlusion,double support) {
        const auto confidence=smooth_step(.75,2.5,support);
        return 1.0-std::clamp(maximum_occlusion,0.0,1.0)*confidence*.92;
    };
    CHECK(local_lamp_visibility(0.0,8.0)==1.0);
    CHECK(local_lamp_visibility(1.0,1.0)>.90); // isolated depth hit
    CHECK(local_lamp_visibility(1.0,3.0)<.10); // continuous wall remains a shadow
    // Four open rays and one solid-wall ray retain most illumination; five
    // solid rays retain the real wall shadow instead of disabling occlusion.
    CHECK((4.0*local_lamp_visibility(0.0,0.0)+
        local_lamp_visibility(1.0,3.0))/5.0>.80);
    CHECK(local_lamp_visibility(1.0,3.0)<.10);
    // Never compensate for an opaque/alpha PSO mismatch by lifting scene AO.
    CHECK(postShader.find("color*=lerp(1.0f,ao,aoWeight)")!=std::string::npos &&
        postShader.find("const float aoWeight=.82f*(1-.72f*brightnessProtection)")!=std::string::npos &&
        postShader.find("glazingAoProtection")==std::string::npos);
    // Depth-guided broad AO and metric full-resolution contact use point-depth
    // rays consistently; no bilinear depth or room/glass exemption at edges.
    CHECK(postShader.find("Texture2D<float4> ambientOcclusion")!=std::string::npos &&
        postShader.find("uv=(floor(uv/inverseFullResolution)+.5f)*inverseFullResolution")!=std::string::npos &&
        postShader.find("float4 surface=depthNormalConfidence(uv,p)")!=std::string::npos &&
        postShader.find("const float3 current = applyAmbientOcclusion(input.uv,depth,raw)")!=std::string::npos &&
        postShader.find("abs(tap.y-p.z)")!=std::string::npos &&
        postShader.find("dot(n,tapNormal)")!=std::string::npos);
    const std::array<float,9U> flatNeighborhood{
        .2F,.2F,.2F,.2F,.2F,.2F,.2F,.2F,.2F};
    const auto flatHistory=temporal_history_bounds(flatNeighborhood,.8F);
    CHECK(std::abs(flatHistory.minimum-.2F)<1.0e-5F &&
        std::abs(flatHistory.maximum-.2F)<1.0e-5F &&
        std::abs(flatHistory.clipped-.2F)<1.0e-5F);
    const std::array<float,9U> nearlyFlatNeighborhood{
        .199F,.200F,.201F,.200F,.200F,.201F,.199F,.200F,.200F};
    const auto nearlyFlatHistory=temporal_history_bounds(nearlyFlatNeighborhood,.24F);
    CHECK(nearlyFlatHistory.clipped>=.199F && nearlyFlatHistory.clipped<=.201F &&
        nearlyFlatHistory.clipped<=nearlyFlatHistory.maximum);
    const std::array<float,9U> brightEdgeNeighborhood{
        .2F,.2F,.2F,.2F,.2F,.2F,.2F,.2F,1.0F};
    const auto brightEdgeHistory=temporal_history_bounds(brightEdgeNeighborhood,2.0F);
    CHECK(brightEdgeHistory.clipped>=.2F && brightEdgeHistory.clipped<=1.0F &&
        brightEdgeHistory.clipped==brightEdgeHistory.maximum &&
        brightEdgeHistory.maximum<1.0F);
    CHECK(shader.find("uint windowRoomHash(PixelInput input")!=std::string::npos);
    CHECK(shader.find("opening * 0x165667b1U")!=std::string::npos);
    CHECK(shader.find("float windowCurtainTransmission(float2 uv, uint roomHash)")!=std::string::npos &&
        shader.find("windowCurtainTransmission(input.roadCoordinates,room)")!=std::string::npos);
    // Close and aerial windows share the dusk schedule and blend individual
    // occupancy into its mean when the window detail becomes subpixel.
    const auto nightWindowShader=read_text(source_root/"shaders"/"night_window.hlsli");
    CHECK(shader.find("nightRoomAppearance(input.roadCoordinates,input.worldPosition,use,windowRoomHash")!=std::string::npos &&
        nightWindowShader.find("schedule=lerp(chance*1.05f,step(float(room&65535U)/65535.0f,chance)*brightness,detail)")!=std::string::npos &&
        nightWindowShader.find("lerp(chance,dusk,eveningLightWeight())*nightNearDensity(use)")!=std::string::npos);
    // Dark window photography is now treated as a pane mask over a neutral
    // absorptive base, then receives analytic environment radiance. Preserve
    // that current glass contract instead of checking the removed lift scalar.
    CHECK(shader.find("glazingPaneMask")!=std::string::npos &&
        shader.find("neutralPane")!=std::string::npos &&
        shader.find("cinemaArchitecturalGlazing(reflectedView")!=std::string::npos &&
        shader.find("assetWindowGraphic || analyticPane")!=std::string::npos);
    CHECK(shader.find("const bool architecturalRelief=")!=std::string::npos &&
        shader.find("parcelGroundSurface ? .016f : .022f")!=std::string::npos &&
        shader.find("roughness+materialFamilyVariation*.075f")!=std::string::npos);
    CHECK(shader.find("const bool authoredHedge=")!=std::string::npos &&
        shader.find("(input.assetMaterial&0x2e000000U)==0x2a000000U")!=std::string::npos &&
        shader.find("const float3 hedgeAxis=abs(n)")!=std::string::npos &&
        shader.find("hedgeAxis.y>.65f ? input.worldPosition.xz")!=std::string::npos &&
        shader.find("float3(hedgeUv,91.0f)")!=std::string::npos &&
        shader.find("roadTextureSliceCount>=92U")!=std::string::npos);
    const auto groundMaterialBegin=shader.find("const bool parcelGroundSurface");
    const auto groundMaterialEnd=shader.find("const bool waterSurface",groundMaterialBegin);
    CHECK(groundMaterialBegin!=std::string::npos && groundMaterialEnd!=std::string::npos);
    const auto groundMaterial=groundMaterialBegin!=std::string::npos &&
        groundMaterialEnd!=std::string::npos ?
        shader.substr(groundMaterialBegin,groundMaterialEnd-groundMaterialBegin) :
        std::string{};
    // Ground texture detail must select mips from pixel derivatives. This
    // scope deliberately excludes the foliage proxy helper: it samples the
    // leaf atlas terminal mip as a representative material statistic, not as
    // a spatial ground texture.
    CHECK(shader.find("windowSourceLuma=dot(assetTexture.rgb")!=std::string::npos &&
        shader.find("smoothstep(.003f,.022f,windowSourceLuma)")!=std::string::npos &&
        shader.find("(input.roadFlags & 0x80000000U) != 0U || parcelGroundSurface")!=
            std::string::npos &&
        shader.find("groundWorldFootprint")!=std::string::npos &&
        shader.find("smoothstep(12.0f,58.0f,groundWorldFootprint)")!=std::string::npos &&
        shader.find("pavingMacroFade")!=std::string::npos &&
        shader.find("groundFamily==41U ? .94f")!=std::string::npos &&
        groundMaterial.find("SampleLevel(roadTextureSampler") == std::string::npos);
    CHECK(shader.find("roadMoonSpec")!=std::string::npos);
    CHECK(shader.find("streetLampPool(input, activityProfile)")!=std::string::npos);
    const auto roadLightingBegin = shader.find("const bool ordinaryRoadMaterial");
    const auto roadLightingEnd = shader.find("const bool signalLamp", roadLightingBegin);
    CHECK(roadLightingBegin != std::string::npos && roadLightingEnd != std::string::npos);
    const auto roadLighting = shader.substr(
        roadLightingBegin, roadLightingEnd - roadLightingBegin);
    // Source contract only: same-time captures own visual acceptance. The
    // cinematic override is restricted to undecorated ordinary road material,
    // shares the production shadow value, and fades in without replacing the
    // established night/lamp baseline.
    CHECK(roadLighting.find("input.roadProfile != 0U && input.traffic == 0U") !=
            std::string::npos &&
        roadLighting.find("roadFurnitureMask") != std::string::npos &&
        roadLighting.find("cinemaAmbient(materialNormal, daylight, nightFactor * nightAmbientScale(),") !=
            std::string::npos &&
        roadLighting.find("cinemaDirect(roadAlbedo") != std::string::npos &&
        roadLighting.find("daylight * shadow") != std::string::npos &&
        roadLighting.find("smoothstep(0.08f, 0.72f, daylight)") != std::string::npos &&
        roadLighting.find("lit = lerp(lit, cinematicRoad, cinematicDaylightBlend)") !=
            std::string::npos);
    const auto authoredBegin = shader.find("if (authoredAssetMaterial)");
    const auto authoredEnd = shader.find("const bool railSurface", authoredBegin);
    CHECK(authoredBegin != std::string::npos && authoredEnd != std::string::npos &&
        shader.substr(authoredBegin, authoredEnd - authoredBegin).find(
            "directionalShadowFactor(input.worldPosition, normal)") != std::string::npos &&
        shader.substr(authoredBegin, authoredEnd - authoredBegin).find(
            "daylight * shadow") != std::string::npos);
    const auto buildingShader=read_text(source_root/"shaders"/"building.hlsl");
    const auto cinematicShader=read_text(source_root/"shaders"/"cinematic.hlsli");
    const auto populationFixtureSource=read_text(
        source_root/"engine"/"app"/"population_city_fixture.cpp");
    // 3cb07945 deliberately reduced broad-sky mixing to 34% while raising
    // the grazing response. Preserve that appearance choice, independent of
    // source formatting; the reflected environment must retain 66% at max.
    const auto glazingBroadSkyMix=metroplex::test_shader_contract::scalar_after(
        cinematicShader,"smoothstep(.18f,.72f,r)*");
    CHECK(glazingBroadSkyMix && std::abs(*glazingBroadSkyMix-.34F)<1.0e-6F);
    CHECK(std::abs((1.0F-*glazingBroadSkyMix)-.66F)<1.0e-6F);
    CHECK(cinematicShader.find("float3 cinemaArchitecturalGlazing")!=std::string::npos &&
        buildingShader.find("cinemaArchitecturalGlazing(reflected")!=std::string::npos &&
        buildingShader.find("sampleMaterialTextureBias(")!=std::string::npos &&
        buildingShader.find("input.surface == SurfaceWall ? lerp(0.95f, wallFloor")!=
            std::string::npos &&
        buildingShader.find("#include \"scene_lighting.hlsli\"")!=std::string::npos &&
        shader.find("#include \"scene_lighting.hlsli\"")!=std::string::npos &&
        postShader.find("atmosphere_optical_depth(")!=std::string::npos &&
        buildingShader.find("weatherBroad=cinemaNoise")!=std::string::npos);
    // Source routing contract only; GPU captures remain responsible for
    // legibility. Sign faces must keep authored 0..1 UVs (no facade-width
    // repeat), and the generalized building path must use business identities
    // rather than entrance/parking wayfinding art.
    const auto signSliceBegin=buildingShader.find(
        "else if (surface == SurfaceSignage)");
    const auto signSliceEnd=buildingShader.find("} else {",signSliceBegin);
    const auto signUvBegin=buildingShader.find(
        "output.uv = input.surface == SurfaceSignage");
    const auto signUvEnd=buildingShader.find("output.surface",signUvBegin);
    const auto signSlice=signSliceBegin!=std::string::npos&&
        signSliceEnd!=std::string::npos ?
        buildingShader.substr(signSliceBegin,signSliceEnd-signSliceBegin) :
        std::string{};
    const auto signUv=signUvBegin!=std::string::npos&&signUvEnd!=std::string::npos ?
        buildingShader.substr(signUvBegin,signUvEnd-signUvBegin) : std::string{};
    CHECK(signSlice.find("57U + ((materialVariant + assetId) % 12U)")!=
            std::string::npos &&
        signUv.find("input.surface == SurfaceSignage ? input.uv")!=
            std::string::npos &&
        signUv.find("input.uv * max(1.0f, input.instanceSize.x * 0.16f)")!=
            std::string::npos &&
        shader.find("encodedTexture >= 58U && encodedTexture <= 73U")!=
            std::string::npos);
    CHECK(shader.find("encodedTexture >= 88U && encodedTexture <= 91U")!=
        std::string::npos &&
        shader.find("smoothstep(260.0f,1200.0f,cameraWorldHeight)")!=
            std::string::npos &&
        shader.find("lerp(0.90f, 0.08f, aerialWindowStabilization)")!=
            std::string::npos);
    // Source routing contract only. Captures still own perceived brightness
    // and scale: paved lots and the station forecourt must enter the same
    // explicit concrete/asphalt material families as other parcel ground.
    CHECK(shader.find("float3(0.32f, 0.33f, 0.31f)")!=std::string::npos &&
        shader.find("const float materialMeso=water_hash01")!=std::string::npos &&
        shader.find("groundSeed^0x4d45534fU,5.5f")!=std::string::npos &&
        shader.find("groundSeed^0x50415443U,13.0f")!=std::string::npos &&
        populationFixtureSource.find(
            "pedestrian_paver{{0.40F, 0.405F, 0.38F, 1.0F}}")!=
            std::string::npos &&
        populationFixtureSource.find("} else if (paved) {")!=std::string::npos &&
        populationFixtureSource.find(
            "textured_ground(graphics::parcel_life_ground_concrete_texture)")!=
            std::string::npos);
    // Opt-in source-routing diagnostic only; the raw-linear post diagnostic
    // owns capture visibility, while debugMode zero keeps production shading
    // byte-for-byte on its normal path.
    CHECK(shader.find("if (debugMode == 18U)")!=std::string::npos &&
        shader.find("diagnosticWindowGraphic")!=std::string::npos &&
        shader.find("diagnosticAnalyticPane")!=std::string::npos &&
        shader.find("diagnosticPaneMask")!=std::string::npos &&
        buildingShader.find("cbuffer TerrainMaterialConstants : register(b2)")!=
            std::string::npos &&
        buildingShader.find("input.surface == SurfaceWindow ? float3(.03f,.82f,.12f)")!=
            std::string::npos);
    CHECK(shader.find("normalize(cameraEyeRelative-input.cameraRelativePosition)")!=
            std::string::npos &&
        shader.find("if (debugMode == 19U)")!=std::string::npos &&
        shader.find("diagnosticGlazingRadiance")!=std::string::npos &&
        buildingShader.find("cameraRelativeWorld.xz-=cameraOriginXZ")!=std::string::npos &&
        buildingShader.find("normalize(cameraEyeRelative-cameraRelativeWorld)")!=
            std::string::npos &&
        buildingShader.find("if(debugMode==19U) return chosen")!=std::string::npos);
    const auto attachmentBegin=buildingShader.find(
        "else if (surface == SurfaceAttachment)");
    const auto attachmentEnd=buildingShader.find("else if",attachmentBegin+1U);
    CHECK(buildingShader.find("static const uint SurfaceTileRoof = 6U;")!=
            std::string::npos &&
        buildingShader.find("static const uint SurfaceMetalRoof = 7U;")!=
            std::string::npos &&
        buildingShader.find("static const uint SurfaceSolarPanel = 8U;")!=
            std::string::npos &&
        attachmentBegin!=std::string::npos && attachmentEnd!=std::string::npos &&
        buildingShader.substr(attachmentBegin,attachmentEnd-attachmentBegin).find(
            "slice = 29U")!=std::string::npos &&
        buildingShader.substr(attachmentBegin,attachmentEnd-attachmentBegin).find(
            "28U")==std::string::npos);
    const auto rendererSource = read_text(source_root/"engine"/"graphics"/"dx12"/"dx12_renderer.cpp");
    const auto texturePoolSource = read_text(source_root/"engine"/"graphics"/"dx12"/"texture_pool_runtime.cpp");
    // Every fixture must preserve resident earthwork ownership at Block.
    // A Japan-only Close gate lets the uncut overview bury constructed roads.
    const auto terrainGateBegin=rendererSource.find("const bool draw_detailed_terrain =");
    const auto terrainGateEnd=rendererSource.find("const bool draw_detailed_water",terrainGateBegin);
    CHECK(terrainGateBegin!=std::string::npos && terrainGateEnd!=std::string::npos);
    const auto terrainGate=rendererSource.substr(terrainGateBegin,terrainGateEnd-terrainGateBegin);
    CHECK(terrainGate.find("metro_draw_detailed_terrain(zoom_band) || !landscape_ready")!=std::string::npos);
    CHECK(terrainGate.find("terrain_fixture_is_japan")==std::string::npos);
    const auto terrainVegetationSource = read_text(
        source_root/"engine"/"graphics"/"terrain_vegetation.cpp");
    const auto terrainVegetationHeader = read_text(
        source_root/"engine"/"graphics"/"terrain_vegetation.h");
    const auto shaderBuild = read_text(source_root/"cmake"/"MetroplexShaders.cmake");
    const auto standaloneShaderBuild = read_text(
        source_root/"scripts"/"compile_shaders.py");
    const auto packageValidation = read_text(
        source_root/"scripts"/"validate_package.ps1");
    // Source wiring only; captures still own density, transition and shadow QA.
    CHECK(shader.find("PixelInput foliageInstancedVS")!=std::string::npos &&
        shader.find("INSTANCE_POSITION")!=std::string::npos &&
        rendererSource.find("counted_draw_indexed(DrawPass::Vegetation, foliage_prototype_index_counts_")!=
            std::string::npos &&
        rendererSource.find("foliage_instance_shadow_pipeline_state_")!=std::string::npos &&
        shaderBuild.find("foliage_instanced_vs.cso")!=std::string::npos &&
        shaderBuild.find("foliage_transition_ps.cso")!=std::string::npos);
    const auto foliageTransitionHelper=shader.find("void clipFoliageLodTransition");
    const auto foliageDepthEntry=shader.find("void foliageDepthPS(PixelInput input)");
    const auto foliageColorEntry=shader.find("float4 foliageTransitionPS");
    CHECK(foliageTransitionHelper!=std::string::npos &&
        foliageDepthEntry!=std::string::npos && foliageColorEntry!=std::string::npos &&
        shader.find("(readyMask & 3U) == 3U",foliageTransitionHelper)!=std::string::npos &&
        shader.find("(readyMask & 6U) == 6U",foliageTransitionHelper)!=std::string::npos &&
        shader.find("threshold >= nearToMid ? 1.0f : -1.0f",
            foliageTransitionHelper)!=std::string::npos &&
        shader.find("threshold >= midToFar ? 1.0f : -1.0f",
            foliageTransitionHelper)!=std::string::npos &&
        shader.find("clipFoliageLodTransition(input, float2(clipMinX, clipMinZ));",
            foliageDepthEntry)<foliageColorEntry &&
        shader.find("clipFoliageLodTransition(input, cameraOriginXZ);",
            foliageColorEntry)!=std::string::npos &&
        // The encoding now uses the shared CPU/HLSL contract, whose mask and
        // shadow behavior is exercised by forest_lod_tests.
        shader.find("#include \"vegetation_lod.h\"")!=std::string::npos &&
        shader.find("vegetation_lod_transition_data(clipPad, instance.landCover)")!=
            std::string::npos &&
        rendererSource.find("forest_lod_instance_buffers_")!=std::string::npos &&
        rendererSource.find("terrain_vegetation_ready_draw_mask(\n                    distance / vegetation_lod_scale, found->second)")!=
            std::string::npos &&
        terrainVegetationHeader.find("terrain_vegetation_lod_rings")!=std::string::npos &&
        terrainVegetationHeader.find("terrain_vegetation_ready_lod")!=std::string::npos);
    CHECK(rendererSource.find("shadow_terrain_constants[6U]")!=std::string::npos &&
        rendererSource.find("shadow_terrain_constants[7U]")!=std::string::npos &&
        rendererSource.find("static_cast<float>(camera_.center_x)")!=std::string::npos &&
        rendererSource.find("static_cast<float>(camera_.center_y)")!=std::string::npos);
    const auto cascadeShadowKeysBegin=rendererSource.find(
        "for(UINT cascade=0;cascade<active_cascades;++cascade) {");
    const auto foliageShadowKeyBegin=rendererSource.find(
        "const bool has_shadow_foliage=std::any_of(",cascadeShadowKeysBegin);
    const auto foliageShadowKeyEnd=rendererSource.find(
        "buffer(authored_building_vertex_buffer_)",foliageShadowKeyBegin);
    CHECK(cascadeShadowKeysBegin!=std::string::npos &&
        foliageShadowKeyBegin!=std::string::npos && foliageShadowKeyEnd!=std::string::npos &&
        rendererSource.find("auto& shadow_key=shadow_key_scratch_[cascade]",
            cascadeShadowKeysBegin)<foliageShadowKeyBegin &&
        rendererSource.find("for(float value:cascade_constants[cascade])",
            cascadeShadowKeysBegin)<foliageShadowKeyBegin);
    const auto foliageShadowKey=rendererSource.substr(
        foliageShadowKeyBegin,foliageShadowKeyEnd-foliageShadowKeyBegin);
    CHECK(foliageShadowKey.find("shadow_key.push_back(std::bit_cast<std::uint32_t>(")!=
            std::string::npos &&
        foliageShadowKey.find("static_cast<float>(camera_.center_x)")!=std::string::npos &&
        foliageShadowKey.find("static_cast<float>(camera_.center_y)")!=std::string::npos);
    CHECK(terrainVegetationSource.find("constexpr double authored_step = 8.0")!=
            std::string::npos &&
        terrainVegetationSource.find("right.terrain_height-left.terrain_height")!=
            std::string::npos &&
        terrainVegetationSource.find("front.terrain_height-back.terrain_height")!=
            std::string::npos);
    CHECK(rendererSource.find("buffer(foliage_shadow_instance_buffers_[variant])")!=
            std::string::npos &&
        rendererSource.find("buffer(forest_mid_shadow_instance_buffers_[variant])")!=
            std::string::npos &&
        rendererSource.find("descriptor_table_start(road_texture_heap_.Get())")!=std::string::npos);
    // Mixed overlay buffers use mutually-exclusive shader clips: opaque
    // surfaces retain HDR alpha as SSR metadata under a non-blended PSO,
    // while true fades/smoke expose only saturated physical opacity.
    CHECK(shader.find("bool trueOverlayTransparency(PixelInput input)")!=std::string::npos &&
        shader.find("void opaqueOverlayDepthPS(PixelInput input)")!=std::string::npos &&
        shader.find("clip(trueOverlayTransparency(input) ? -1.0f : 1.0f);")!=
            std::string::npos &&
        shader.find("float4 opaqueOverlayPS(PixelInput input)")!=std::string::npos &&
        shader.find("float4 transparentOverlayPS(PixelInput input)")!=std::string::npos &&
        shader.find("result.a=saturate(result.a)")!=std::string::npos &&
        rendererSource.find("opaque_overlay_ps.cso")!=std::string::npos &&
        rendererSource.find("opaque_overlay_depth_ps.cso")!=std::string::npos &&
        rendererSource.find("transparent_overlay_ps.cso")!=std::string::npos &&
        rendererSource.find("opaque_overlay_pipeline_state_.Get()")!=std::string::npos &&
        rendererSource.find("opaque_overlay_shadow_pipeline_state_.Get()")!=
            std::string::npos &&
        rendererSource.find("pipeline_description.PS = {pixel_shader.data(), pixel_shader.size()};")!=
            std::string::npos &&
        shaderBuild.find("-E opaqueOverlayPS")!=std::string::npos &&
        shaderBuild.find("-E opaqueOverlayDepthPS")!=std::string::npos &&
        shaderBuild.find("-E transparentOverlayPS")!=std::string::npos &&
        standaloneShaderBuild.find("metroplex_runtime_shaders")!=std::string::npos &&
        standaloneShaderBuild.find("web-ui-release")!=std::string::npos &&
        packageValidation.find("shaders\\opaque_overlay_depth_ps.cso")!=
            std::string::npos);
    const auto materialConstantsBind=rendererSource.find("bind_terrain_constants(0U);");
    const auto buildingColorPass=rendererSource.find(
        "building_pipeline_state_.Get()");
    CHECK(materialConstantsBind!=std::string::npos &&
        buildingColorPass!=std::string::npos && materialConstantsBind<buildingColorPass);
    // Terrain visualization added a scalar at the end of b2 (9016e363).
    // Compare the actual shader layout, root capacity and upload count rather
    // than freezing the former ten-DWORD layout in a renderer source string.
    const auto terrainWords=metroplex::test_shader_contract::scalar_cbuffer_words(
        terrainShader,"TerrainMaterialConstants");
    const auto rootWords=metroplex::test_shader_contract::scalar_after(
        rendererSource,"parameters[3].Constants.Num32BitValues=");
    const auto uploadedWords=metroplex::test_shader_contract::scalar_after(
        rendererSource,"SetGraphicsRoot32BitConstants(3,");
    CHECK(terrainWords && rootWords && uploadedWords &&
        *terrainWords==*rootWords && *rootWords==*uploadedWords);
    CHECK(metroplex::test_shader_contract::tokens(terrainShader).find(
        "uintterrainVisualizationMode;")!=std::string::npos);
    CHECK(rendererSource.find("set_riparian_dressing_mesh")!=std::string::npos &&
        rendererSource.find("buffer(riparian_vertex_buffer_)")!=std::string::npos &&
        rendererSource.find("zoom_band <= MetroZoomBand::Block && riparian_vertex_buffer_")!=
            std::string::npos);
    const auto mainSource=read_app_source(source_root);
    const auto captureDetailFocus=mainSource.find(
        "growable_detail_focus.enabled && playable_city_capture");
    CHECK(captureDetailFocus!=std::string::npos &&
        mainSource.find("growable_detail_focus.x = camera.center_x",captureDetailFocus)!=
            std::string::npos &&
        mainSource.find("growable_detail_focus.z = camera.center_y",captureDetailFocus)!=
            std::string::npos);
    const auto vegetationWorkerSource=read_text(source_root/"engine"/"graphics"/
        "async_terrain_vegetation.cpp");
    CHECK(mainSource.find("camera.target_height, true")!=std::string::npos &&
        mainSource.find("next_vegetation_bounds")!=std::string::npos &&
        mainSource.find("vegetation_priority_changed")!=std::string::npos &&
        mainSource.find("view.center = {camera.center_x, camera.center_y}")!=
            std::string::npos &&
        vegetationWorkerSource.find("request.priority_center = view.center")!=std::string::npos &&
        mainSource.find("terrain_vegetation_worker.request")!=std::string::npos &&
        mainSource.find("terrain_vegetation_worker.poll()")!=std::string::npos &&
        mainSource.find("vegetation_tile_bounds = next_vegetation_bounds")!=std::string::npos);
    // Spatial tile rings bound work; the instance quota is explicitly
    // unlimited so it cannot empty a visible outer tile.
    CHECK(vegetationWorkerSource.find("request.base_instances_per_tile = 4096U")!=std::string::npos &&
        vegetationWorkerSource.find("terrain_vegetation_lod_rings")!=std::string::npos &&
        terrainVegetationHeader.find("{0.0,1100.0,800.0,49U,std::numeric_limits<std::size_t>::max()}")!=
            std::string::npos &&
        terrainVegetationHeader.find("{500.0,3200.0,2600.0,225U,std::numeric_limits<std::size_t>::max()}")!=
            std::string::npos &&
        terrainVegetationHeader.find("{1900.0,12128.0,12128.0,2500U,std::numeric_limits<std::size_t>::max()}")!=
            std::string::npos);
    CHECK(vegetationWorkerSource.find("cache.select_lod")!=std::string::npos &&
        rendererSource.find("terrain_vegetation_species_mask")!=std::string::npos &&
        rendererSource.find("build_terrain_tree_mid_prototype")!=std::string::npos &&
        rendererSource.find("build_terrain_tree_far_prototype")!=std::string::npos);
    CHECK(rendererSource.find("update_terrain_vegetation_visibility")!=std::string::npos &&
        rendererSource.find("foliage_shadow_instance_buffers_")!=std::string::npos &&
        rendererSource.find("MeshVisibilityFrustum frustum(camera_constants)")!=std::string::npos &&
        rendererSource.find("append_visible_vegetation_instances(source[variant],chunks[variant],frustum")!=
            std::string::npos &&
        rendererSource.find("terrain_vegetation_culling_radius,")!=std::string::npos &&
        rendererSource.find("vegetation_visibility_chunks(")!=std::string::npos &&
        mainSource.find("renderer.update_terrain_vegetation_visibility()")!=
            std::string::npos);
    CHECK(rendererSource.find("forest_mid_shadow_instance_buffers_")!=std::string::npos &&
        rendererSource.find("MeshVisibilityFrustum light_frustum")!=std::string::npos &&
        rendererSource.find("forest_lod_visibility_chunks_[0U][variant],light_frustum")!=std::string::npos &&
        rendererSource.find("shadow_key!=vegetation_shadow_visibility_key_")!=std::string::npos &&
        rendererSource.find("vegetation_shadow_visibility_dirty_ = true")!=std::string::npos &&
        rendererSource.find("forest_mid_shadow_visible_instances_[variant]")!=std::string::npos &&
        rendererSource.find("forest_mid_shadow_instance_counts_[variant]")!=std::string::npos);
    CHECK(rendererSource.find("vegetation_ready_lods_[variant]")!=std::string::npos &&
        rendererSource.find("ready[instance.stable_id]")!=std::string::npos);
    // This is a source-routing contract, not visual acceptance: GPU captures
    // must still prove scale, mip stability and material response. Keep the
    // compact 15-slice road heap distinct from manifest id routing, and keep
    // parcel ground from being sampled again through roadFlags below.
    const auto parcelGroundBegin=shader.find("if (parcelGroundSurface)");
    const auto parcelGroundEnd=shader.find("const bool waterSurface",parcelGroundBegin);
    CHECK(parcelGroundBegin!=std::string::npos &&
        parcelGroundEnd!=std::string::npos);
    const auto parcelGround=parcelGroundBegin!=std::string::npos &&
        parcelGroundEnd!=std::string::npos ?
        shader.substr(parcelGroundBegin,parcelGroundEnd-parcelGroundBegin) :
        std::string{};
    CHECK(rendererSource.find("texture_root / \"station_equipment_atlas_01.png\"")!=
            std::string::npos &&
        rendererSource.find("texture_root / \"asphalt_fine_japan_02.png\"")!=
            std::string::npos &&
        rendererSource.find("texture_root / \"pavement_concrete_japan_02.png\"")!=
            std::string::npos &&
        parcelGround.find("const bool manifestGroundHeap=roadTextureSliceCount>=54U;")!=
            std::string::npos &&
        parcelGround.find("encodedGroundTexture==3U ? 3U")!=std::string::npos &&
        parcelGround.find("encodedGroundTexture==41U ? 8U")!=std::string::npos &&
        parcelGround.find("encodedGroundTexture==41U ? 53U")!=std::string::npos &&
        parcelGround.find("encodedGroundTexture-1U")!=std::string::npos);
    CHECK(shader.find(
        "if (!roomAtlas && !photographicInterior && !parcelGroundSurface && input.traffic == 254U && encodedTexture != 0U")!=
        std::string::npos);
    // Source-level wiring contract only: real GPU captures still own visual
    // approval. The compact road heap stores leaf/bark at slices 13/14, while
    // the manifest heap omits fallback id 0 and therefore maps ids 56/57 to
    // slices 55/56. Both colour and depth must call the same alpha mask.
    const auto textureManifest=read_text(source_root/"assets_source"/"textures"/
        "buildings"/"textures.manifest");
    CHECK(textureManifest.find(
            "texture|16|window01_light|window_residential_curtain_light_01.png|Emissive")!=
            std::string::npos &&
        textureManifest.find(
            "texture|18|window02_light|window_office_dim_light_01.png|Emissive")!=
            std::string::npos &&
        textureManifest.find(
            "texture|20|window03_light|window_residential_curtain_light_01.png|Emissive")!=
            std::string::npos &&
        textureManifest.find(
            "texture|22|window04_light|window_office_dim_light_01.png|Emissive")!=
            std::string::npos &&
        std::filesystem::exists(source_root/"assets_source"/"textures"/"buildings"/
            "window_residential_curtain_light_01.png") &&
        std::filesystem::exists(source_root/"assets_source"/"textures"/"buildings"/
            "window_office_dim_light_01.png"));
    CHECK(shader.find("if (windowGraphic && emission > 0.0f && nightFactor > 0.001f")!=std::string::npos &&
        shader.find("authoredEmissionMask=lerp(.70f,opening,detail)*")!=std::string::npos &&
        shader.find("nightRoomRadiance(input.roadCoordinates,input.worldPosition,roomHash,use)")!=std::string::npos &&
        nightWindowShader.find("float sampleNightRoom(float2 uv,uint room,uint use)")!=std::string::npos);
    CHECK(rendererSource.find("texture_root / \"foliage_broadleaf_spray_02.png\", texture_root / \"bark_zelkova_01.png\"")!=
            std::string::npos &&
        rendererSource.find("if ((slice==13U || slice==25U) && chain.back().size()==4U)")!=std::string::npos &&
        rendererSource.find("texture_root / \"foliage_black_pine_spray_01.png\"")!=std::string::npos &&
        rendererSource.find("alpha_weighted_terminal_mip(")!=std::string::npos);
    // The actual instanced forest draws must bind the array that contains
    // the pine card; staging that asset alone is not enough. Shadow and
    // colour need the same heap so their leaf silhouettes agree.
    const auto pineShadow=rendererSource.find("if (zoom_band <= MetroZoomBand::Block && foliage_instance_shadow_pipeline_state_)");
    const auto pineColor=rendererSource.find("if (metro_draw_vegetation(zoom_band) && foliage_instance_pipeline_state_)");
    CHECK(pineShadow!=std::string::npos && pineColor!=std::string::npos &&
        rendererSource.find("descriptor_table_start(road_texture_heap_.Get())",pineShadow)<
            rendererSource.find("for (std::size_t variant",pineShadow) &&
        rendererSource.find("descriptor_table_start(road_texture_heap_.Get())",pineColor)<
            rendererSource.find("for (std::size_t variant",pineColor) &&
        shader.find("return vegetationCompactTextureHeap() && roadTextureSliceCount>=26U")!=std::string::npos &&
        shader.find("return vegetationUsesPineCard(input) ? 25.0f : vegetationLeafSlice()")!=std::string::npos);
    // The building fallback now decodes through the bounded material pool;
    // both heaps must retain the leaf atlas's alpha-weighted terminal colour.
    CHECK(texturePoolSource.find("if (id == 56U && image.mips.back().size() == 4U)")!=
            std::string::npos &&
        texturePoolSource.find("alpha_weighted_terminal_mip(image.mips.front())")!=
            std::string::npos);
    CHECK(textureManifest.find("texture|56|foliage_broadleaf_spray_02|../roads/foliage_broadleaf_spray_02.png|BaseColor")!=
            std::string::npos &&
        textureManifest.find("texture|57|bark_zelkova_01|../roads/bark_zelkova_01.png|BaseColor")!=
            std::string::npos);
    CHECK(shader.find("roadTextureSliceCount == 15U || roadTextureSliceCount == 17U")!=
            std::string::npos &&
        shader.find("vegetationCompactTextureHeap() || roadTextureSliceCount >= 57U")!=
            std::string::npos &&
        shader.find("vegetationCompactTextureHeap() ? 13.0f : 55.0f")!=
            std::string::npos &&
        shader.find("vegetationCompactTextureHeap() ? 14.0f : 56.0f")!=
            std::string::npos &&
        shader.find("float3 vegetationLeafRepresentativeColor(float slice)")!=
            std::string::npos &&
        shader.find("float3(.5f,.5f,slice),20.0f")!=
            std::string::npos &&
        shader.find("atlasMean.rgb/max(atlasMean.a,.015f)")!=
            std::string::npos &&
        shader.find("const bool opaqueForestProxy=input.traffic==254U")!=
            std::string::npos &&
        shader.find("(input.assetMaterial&0x0e000000U)==0x0a000000U")!=
            std::string::npos &&
        shader.find("vegetationLeafRepresentativeColor(vegetationLeafSliceForInput(input))*(")!=
            std::string::npos);
    const auto depthBegin=shader.find("void foliageDepthPS(PixelInput input)");
    const auto foliageLightingBegin=shader.find("float3 shadeVegetationSurface(");
    const auto colorBegin=shader.find("float4 shadeSurface(PixelInput input)");
    const auto opaqueEntry=shader.find("float4 mainPS(PixelInput input) : SV_TARGET");
    const auto transparentEntry=shader.find("float4 transparentOverlayPS(PixelInput input) : SV_TARGET");
    constexpr std::string_view sharedLeafClip=
        "clip(leafSprayMask(input))";
    CHECK(depthBegin!=std::string::npos && colorBegin!=std::string::npos &&
        depthBegin<foliageLightingBegin && foliageLightingBegin<colorBegin &&
        opaqueEntry!=std::string::npos && colorBegin<opaqueEntry &&
        shader.substr(depthBegin,foliageLightingBegin-depthBegin).find(sharedLeafClip)!=std::string::npos &&
        shader.substr(colorBegin,opaqueEntry-colorBegin).find("clip(leafSprayMask(input,leafCardSample))")!=std::string::npos &&
        shader.substr(colorBegin,opaqueEntry-colorBegin).find("shadeVegetationSurface(input,leafCardSample,")!=std::string::npos &&
        shader.substr(foliageLightingBegin,colorBegin-foliageLightingBegin).find("albedo=leafCardSample.rgb*pineBalance")!=std::string::npos &&
        shader.find("float3(uv,vegetationLeafSliceForInput(input))")!=std::string::npos);
    CHECK(transparentEntry!=std::string::npos && opaqueEntry<transparentEntry &&
        shader.substr(opaqueEntry,shader.find('}',opaqueEntry)-opaqueEntry).find("shadeSurface(input)")!=std::string::npos &&
        shader.substr(transparentEntry,shader.find('}',transparentEntry)-transparentEntry).find("shadeSurface(input)")!=std::string::npos);
    // Quality tree specimens use the production authored-building path. Keep
    // semantic-surface specimens on their dedicated rail uploader; the static
    // rail shadow contract below must cover that path independently.
    const auto appSource=read_app_source(source_root);
    const auto qualityUploadBegin=appSource.find(
        "if (asset_utility_capture && quality_index>=0 &&");
    const auto qualityUploadEnd=appSource.find(
        "authored_building_upload_required = false;",qualityUploadBegin);
    CHECK(qualityUploadBegin!=std::string::npos &&
        qualityUploadEnd!=std::string::npos);
    const auto qualityUpload=appSource.substr(
        qualityUploadBegin,qualityUploadEnd-qualityUploadBegin);
    CHECK(qualityUpload.find("quality_kind==L\"station\"")!=std::string::npos &&
        qualityUpload.find("quality_kind==L\"train-car\"")!=std::string::npos &&
        qualityUpload.find("quality_kind==L\"road-vehicle\"")!=std::string::npos &&
        qualityUpload.find("quality_kind==L\"vehicle-style\"")!=std::string::npos &&
        qualityUpload.find("quality_kind==L\"pedestrian\"")!=std::string::npos &&
        qualityUpload.find("quality_kind==L\"tree\"")==std::string::npos &&
        qualityUpload.find("renderer.set_rail_mesh(authored_building_mesh)")!=std::string::npos &&
        qualityUpload.find("else renderer.set_authored_building_mesh(authored_building_mesh)")!=std::string::npos);
    // Source routing is not visual acceptance. It does ensure actor QA uses a
    // quiet rough receiver rather than judging contact against macro meadow,
    // and that the capture terrain cannot tilt through that receiver.
    CHECK(appSource.find("quality_actor_ground_pad(")!=std::string::npos &&
        appSource.find("parcel_life_ground_material_marker|")!=std::string::npos &&
        appSource.find("parcel_life_ground_concrete_texture")!=std::string::npos &&
        appSource.find("mesh.structural_values.push_back(254U)")!=std::string::npos &&
        appSource.find("quality_kind==L\"road-vehicle\" || quality_kind==L\"pedestrian\"")!=
            std::string::npos);
    const auto sequenceBegin=appSource.find(
        "const bool g0_scene_sequence = perf_ui_soak &&");
    const auto sequenceEnd=appSource.find(
        "if (benchmark_capture_path",sequenceBegin);
    CHECK(sequenceBegin!=std::string::npos && sequenceEnd!=std::string::npos);
    const auto sequenceGate=appSource.substr(
        sequenceBegin,sequenceEnd-sequenceBegin);
    // The zoom sequence measures the completed scene, not the temporary
    // loading island. A separate startup diagnostic remains free to capture
    // that state; this gate changes no ordinary play path.
    CHECK(sequenceGate.find("metro_overview_hash != 0U")!=std::string::npos &&
        sequenceGate.find("g0_sequence_overview_ready_frame")!=std::string::npos &&
        sequenceGate.find("g0_sequence_overview_ready_frame + 30U")!=std::string::npos &&
        sequenceGate.find("g0_sequence_index < 72U")!=std::string::npos);
    return 0;
    };
    const auto utility_case=[&]() -> int {
    auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(source_root/"shaders"/"basic.hlsl"))
        source_root=std::filesystem::current_path().parent_path().parent_path();
    const auto packaged_assets=std::filesystem::current_path()/"bin"/"assets";
    std::string error;
    const auto utility_projects = packaged_assets/"projects"/"utilities";
    std::size_t utility_count=0U, masked_utility_count=0U;
    std::size_t replayed_utility_count=0U, upgraded_utility_count=0U;
    for (const auto& entry:std::filesystem::directory_iterator(utility_projects)) {
        if (!entry.is_regular_file() || entry.path().extension()!=".massetproj") continue;
        metroplex::assets::AssetDocument utility;
        CHECK(metroplex::assets::load_document(entry.path(),utility,&error));
        RoadRenderMesh utility_mesh;
        CHECK(metroplex::graphics::build_asset_preview_mesh(
            packaged_assets,utility,utility_mesh,&error));
        CHECK(!utility_mesh.vertices.empty() && !utility_mesh.indices.empty());
        if (std::any_of(utility_mesh.vertices.begin(),utility_mesh.vertices.end(),
            [](const auto& vertex){return (vertex.asset_material&1U)!=0U;}))
            ++masked_utility_count;
        const auto slug=entry.path().stem().string();

        // Every checked-in command batch must reproduce its packaged project,
        // including all eleven rebuilt assemblies and the preserved solar site.
        const auto command_path=source_root/"examples"/"asset_builder"/
            "utilities"/(slug+".commands.json");
        CHECK(std::filesystem::exists(command_path));
        metroplex::assets::AssetDocument replayed;
        metroplex::assets::AssetCommandReport command_report;
        CHECK(metroplex::assets::apply_asset_command_json(
            read_text(command_path),replayed,&command_report,&error));
        CHECK(metroplex::assets::deterministic_hash(replayed)==
            metroplex::assets::deterministic_hash(utility));
        CHECK(command_report.commands_applied==utility.materials.size()+
            utility.objects.size()+2U);
        ++replayed_utility_count;

        std::size_t expanded_instances=0U;
        std::array<bool,64U> used_materials{};
        for (const auto& object:utility.objects) {
            expanded_instances+=static_cast<std::size_t>(object.array_count[0])*
                object.array_count[1]*object.array_count[2];
            for(const auto slot:object.face_materials) {
                CHECK(slot<used_materials.size());
                used_materials[slot]=true;
            }
        }
        std::array<float,3U> minimum{
            std::numeric_limits<float>::infinity(),
            std::numeric_limits<float>::infinity(),
            std::numeric_limits<float>::infinity()};
        std::array<float,3U> maximum{
            -std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity()};
        for (const auto& vertex:utility_mesh.vertices)
            for (std::size_t axis=0U;axis<3U;++axis) {
                CHECK(std::isfinite(vertex.position[axis]));
                minimum[axis]=std::min(minimum[axis],vertex.position[axis]);
                maximum[axis]=std::max(maximum[axis],vertex.position[axis]);
            }
        const auto span_x=maximum[0]-minimum[0];
        const auto span_z=maximum[2]-minimum[2];
        const auto has_part=[&](const std::string& name) {
            return std::any_of(utility.objects.begin(),utility.objects.end(),
                [&](const auto& object){return object.name==name;});
        };
        CHECK(std::count(used_materials.begin(),used_materials.end(),true)>=5);
        CHECK(utility_mesh.indices.size()/3U>=500U);
        if (slug=="mega_solar") {
            // Approved solar remains the exact legacy editable assembly.
            CHECK(utility.objects.size()>=12U && utility.objects.size()<=24U);
            CHECK(has_part("North Panel Tables") && has_part("South Panel Tables") &&
                has_part("Inverter Skids") && has_part("Main Transformer") &&
                has_part("Substation Bus"));
            CHECK(has_part("Fence North") && has_part("Fence South") &&
                has_part("Fence West") && has_part("Fence East"));
            CHECK(expanded_instances>=140U && span_x>=62.0F &&
                span_z>=50.0F && maximum[1]>=5.0F);
        } else {
            // Authored assemblies replace the former 12--24-object primitives:
            // assert bounded real meshes, site envelopes and process components.
            struct UtilityAssemblyContract {
                std::string_view slug;
                float width,depth,min_height;
                std::array<std::string_view,3> parts;
            };
            constexpr std::array<UtilityAssemblyContract,11> assembly_contracts{{
                {"coal_power_plant",50,42,30,{"Boiler house walls","Conveyor truss","Flue scrubber"}},
                {"oil_power_plant",40,34,24,{"Fuel storage","Fuel transfer","Grid transformer"}},
                {"nuclear_power_plant",60,54,24,{"Reactor containment","Containment dome course","Seawater cooling cell"}},
                {"water_tower",26,24,20,{"Tower load column","Load distribution ring","Full-height access"}},
                {"water_pump_station",42,36,7.5F,{"Vertical intake pump","Pump service bridge","Pump discharge rack"}},
                {"sewage_pump_station",36,30,10,{"Sealed wet well","Odour scrubber","Crane support"}},
                {"sewage_treatment_plant",48,44,7.5F,{"Clarifier","Aeration service deck","Sludge digester"}},
                {"landfill",48,40,5,{"Compacted landfill terrace","Leachate collection","Weighbridge deck"}},
                {"waste_incinerator",40,34,34,{"Tipping bay recess","Flue gas scrubber","Incinerator stack"}},
                {"wind_turbine",24,70,43,{"Tapered tubular tower","Rotor hub","Turbine transformer"}},
                {"large_wind_turbine",72,70,123,{"Tapered tubular tower","Rotor hub","Turbine transformer"}}
            }};
            const auto contract=std::find_if(assembly_contracts.begin(),assembly_contracts.end(),
                [&](const auto& item){return item.slug==slug;});
            CHECK(contract!=assembly_contracts.end());
            CHECK(utility.objects.size()>=100U && utility.objects.size()<=512U);
            CHECK(expanded_instances>=150U && expanded_instances<=2000U);
            CHECK(utility_mesh.vertices.size()<=60'000U && utility_mesh.indices.size()<=180'000U);
            CHECK(minimum[0]>=-contract->width*.5F-.025F &&
                maximum[0]<=contract->width*.5F+.025F &&
                minimum[2]>=-contract->depth*.5F-.025F &&
                maximum[2]<=contract->depth*.5F+.025F);
            CHECK(minimum[1]>=-.025F && maximum[1]>=contract->min_height);
            for(const auto part:contract->parts)
                CHECK(std::any_of(utility.objects.begin(),utility.objects.end(),
                    [&](const auto& object){return object.name.find(part)!=std::string::npos;}));
            if(slug=="wind_turbine" || slug=="large_wind_turbine") {
                std::array<unsigned,3> blade_sections{};
                for(const auto& object:utility.objects)if(object.name.find("Airfoil ")!=std::string::npos) {
                    for(unsigned blade=0;blade<3;++blade)
                        if(object.name.find("Airfoil "+std::to_string(blade)+" section ")!=std::string::npos) {
                            CHECK(std::abs(object.rotation_degrees[2]-120.0F*blade)<.01F);
                            ++blade_sections[blade];
                        }
                }
                CHECK((blade_sections==std::array<unsigned,3>{20,20,20}));
                CHECK(minimum[2]<=-34.0F); // actual service track, not an empty site plane
            }
            if(slug=="water_tower") {
                const auto ring=std::find_if(utility.objects.begin(),utility.objects.end(),
                    [](const auto& object){return object.name.find("Load distribution ring")!=std::string::npos;});
                CHECK(ring!=utility.objects.end());
                unsigned columns=0;
                for(const auto& object:utility.objects)if(object.name.find("Tower load column")!=std::string::npos) {
                    columns+=object.array_count[0]*object.array_count[1]*object.array_count[2];
                    CHECK((object.rotation_degrees==std::array<float,3>{0,0,0}));
                    CHECK(object.position[1]+object.dimensions[1]*.5F>=ring->position[1]);
                    const float far_x=std::max(std::abs(object.position[0]),std::abs(object.position[0]+
                        (object.array_count[0]-1U)*object.array_spacing[0]));
                    const float far_z=std::max(std::abs(object.position[2]),std::abs(object.position[2]+
                        (object.array_count[2]-1U)*object.array_spacing[2]));
                    CHECK(std::hypot(far_x,far_z)+object.dimensions[0]*.5F<
                        ring->dimensions[0]*.5F);
                }
                CHECK(columns==4U);
            }
            ++upgraded_utility_count;
        }
        ++utility_count;
    }
    CHECK(utility_count==12U && replayed_utility_count==utility_count &&
        masked_utility_count==1U && // preserved solar fence; rebuilt railings are real geometry
        upgraded_utility_count==11U);
    return 0;
    };
    const auto run_case=[](const char* name,const auto& test) {
        try {return test();}
        catch(const std::exception& error) {std::cerr<<name<<": "<<error.what()<<'\n';return 1;}
    };
    const auto utility_result=(source_only || geometry_only) ? 0 : run_case("utilities",utility_case);
    const auto source_result=(utilities_only || geometry_only) ? 0 : run_case("source",source_case);
    const auto geometry_result=(source_only || utilities_only) ? 0 : run_case("geometry",geometry_case);
    if(!source_only && !utilities_only && !geometry_only) {
        std::cout << "utility geometry and material contracts: " << (utility_result ? "failed" : "passed") << '\n';
        std::cout << "asset source contracts: " << (source_result ? "failed" : "passed") << '\n';
        std::cout << "asset geometry contracts: " << ((sky_result || geometry_result) ? "failed" : "passed") << '\n';
    }
    return sky_result || utility_result || source_result || geometry_result ? 1 : 0;
}
