#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/procgen/signs_kit.h"
#include "engine/assets/procgen/c_detail.h"
#include "engine/assets/procgen/night_signage.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/material_runtime.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

using namespace metroplex::assets;
using namespace metroplex::assets::procgen;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
bool has_issue(const std::vector<ValidationIssue>& issues, std::string_view path) {
    return std::any_of(issues.begin(), issues.end(), [path](const auto& i) { return i.path == path && !i.message.empty(); });
}
void gable_geometry_checks() {
    using namespace metroplex::assets::procgen::c_detail;
    for (const bool wide : {false,true}) for (const std::string ridge : {"long","short"}) {
        BuildingSpec spec; std::vector<ValidationIssue> issues;
        require(parse_building_spec(R"({"id":"gable-geometry","name":"Gable","density":"medium","lot_width":40,"lot_depth":40,"frontage":40,"masses":[{"width":12,"depth":6,"x":2,"z":-3,"roof":"gable","roof_ridge":"long","eave":0.5,"eave_gable":0.2,"roof_pitch_deg":22,"storeys":[{"count":2,"height":3}]}]})",spec,issues),"gable fixture rejected");
        auto& m=spec.masses[0]; if (!wide) std::swap(m.width,m.depth); m.roof_ridge=ridge;
        const bool rotated=(ridge=="long") == (m.width>m.depth);
        const float across=rotated?m.depth:m.width, along=rotated?m.width:m.depth;
        const float wall=6.15F, slope=std::tan(22.F*radians), peak=wall+across*.5F*slope;
        const auto doc=generate_building(spec); unsigned panels=0, infills=0;
        for (const auto& o:doc.objects) {
            if (o.name.find("thick pitched roof")!=std::string::npos) {
                ++panels;
                for (float a : {-1.F,1.F}) for (float b : {-1.F,1.F}) for (float c : {-1.F,1.F}) {
                    const P v=rotate({a*o.dimensions[0]*.5F,b*o.dimensions[1]*.5F,c*o.dimensions[2]*.5F},o.rotation_degrees);
                    const float x=o.position[0]+v[0]-m.x, z=o.position[2]+v[2]-m.z;
                    require(std::abs(rotated?z:x)<=across*.5F+m.eave+.08F && std::abs(rotated?x:z)<=along*.5F+*m.eave_gable+.08F,"gable roof vertex outside overhang");
                }
                const P end=rotate({o.dimensions[0]*.5F,0,0},o.rotation_degrees);
                const float h1=o.position[1]+end[1], h2=o.position[1]-end[1];
                require(std::abs(std::max(h1,h2)-peak)<.01F,"gable ridge height incorrect");
                require(std::abs(std::min(h1,h2)-(wall-m.eave*slope))<.01F,"gable does not meet wall top at pitch");
            }
            if (o.name.find("closed gable infill")!=std::string::npos) ++infills;
        }
        require(panels==2 && infills==12,"gable planes or infill missing");
    }
}
void parser_checks() {
    constexpr auto valid=R"({"id":"test-home","name":"Home","lot_width":10,"lot_depth":15,"frontage":10,"masses":[{"width":8,"depth":10,"storeys":[{"count":2,"window":"sliding-grille"}]}]})";
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(parse_building_spec(valid,spec,issues),"valid specification rejected");
    require(spec.masses[0].storeys[0].window==WindowKind::SlidingGrille,"enum parsing failed");
    issues.clear();
    require(parse_building_spec(R"({"id":"a","name":"A","seed":18446744073709551615,"masses":[{"storeys":[{}]}]})",spec,issues) && spec.seed==UINT64_MAX,"64-bit seed lost precision");
    const auto before=spec.id;
    issues.clear();
    require(!parse_building_spec("{\"id\":",spec,issues) && has_issue(issues,"$"),"malformed JSON must explain error");
    require(spec.id==before,"failed parse changed output");
    issues.clear();
    require(!parse_building_spec(R"({"id":"a","name":"A","typo":1,"masses":[]})",spec,issues) && has_issue(issues,"$.typo"),"unknown field must be reported");
    issues.clear();
    require(!parse_building_spec(R"({"id":"a","name":"A","masses":[{"width":12,"storeys":[{}]}]})",spec,issues) && has_issue(issues,"$.masses[0].width"),"out-of-lot mass must be reported");
    issues.clear();
    require(!parse_building_spec(R"({"id":"a","name":"A","masses":[{"storeys":[{"window":"sliding_grille"}]}]})",spec,issues) && has_issue(issues,"$.masses[0].storeys[0].window"),"invalid enum must be reported");
    issues.clear();
    require(!parse_building_spec(R"({"id":"a","name":"A","masses":[{"tower_textures":{"wall":{"id":"unknown"}},"storeys":[{}]}]})",spec,issues) && has_issue(issues,"$.masses[0].tower_textures.wall.id"),"unknown tower texture must be rejected");
    issues.clear();
    require(!parse_building_spec(R"({"id":"a","name":"A","masses":[{"tower_textures":{"wall":{"id":"jp_tower_concrete_v01","scale_m":0}},"storeys":[{}]}]})",spec,issues) && has_issue(issues,"$.masses[0].tower_textures.wall.scale_m"),"invalid texture scale must be rejected");
    issues.clear();
    require(parse_building_spec(R"({"id":"a","name":"A","masses":[{"tower_textures":{"wall":{"id":"jp_tower_concrete_v01","tint":"#808080","scale_m":1.2}},"storeys":[{}]}]})",spec,issues),"valid tower texture rejected");
    const auto textured=generate_building(spec);
    require(std::any_of(textured.materials.begin(),textured.materials.end(),[](const auto& m) { return m.texture=="jp_tower_concrete_v01" && std::abs(m.texture_scale_m-1.2F)<.001F && std::abs(m.base_color[0]-128.F/255.F)<.001F; }),"texture id, tint and scale must reach generated materials");
    BuildingSpec too_large; too_large.id="budget"; too_large.name="Budget";
    MassSpec mass; mass.storeys.push_back(StoreySpec{}); too_large.masses.assign(8,mass);
    issues.clear();
    require(!validate_building_spec(too_large,issues) && has_issue(issues,"$.masses"),"object budget must reject oversized specifications");
}
void apartment_extension_checks() {
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    constexpr auto json=R"({"id":"apartment-test","name":"Apartment","lot_width":18,"lot_depth":18,"frontage":18,"masses":[{"width":12,"depth":10,"roof":"flat","eave":2.5,"gallery_units":4,"storeys":[{"count":1},{"count":2,"balcony":"continuous","gallery_front":true,"gallery_pillar_spacing":3,"guard_material":"glass"}]}]})";
    require(parse_building_spec(json,spec,issues),"front gallery rejected");
    auto doc=generate_building(spec);
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("balcony slab")!=std::string::npos && o.position[2]>5.F;}),"front gallery slab missing");
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("gallery pillars")!=std::string::npos;}),"gallery pillars missing");
    require(doc.objects.size()<=512,"front gallery exceeds object budget");
    issues.clear();
    constexpr auto boxes=R"({"id":"boxes-test","name":"Boxes","lot_width":18,"lot_depth":18,"frontage":18,"masses":[{"width":12,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":1},{"count":2,"finish":"standing-seam","balcony":"railing","balcony_boxes":{"pitch":2.4,"depth":1,"ac_units":1,"laundry_pole":1,"divider_color":"blue-gray"}}]}]})";
    if(!parse_building_spec(boxes,spec,issues)) { for(const auto& issue:issues) std::cerr << issue.path << ": " << issue.message << "\n"; throw std::runtime_error("balcony boxes rejected"); }
    doc=generate_building(spec);
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("box balcony slab")!=std::string::npos && o.array_count[0]>1;}),"arrayed balcony boxes missing");
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("standing seam ribs")!=std::string::npos;}),"standing seam ribs missing");
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("balcony AC unit")!=std::string::npos;}),"balcony equipment missing");
    require(doc.objects.size()<=512,"balcony boxes exceed object budget");
    std::uint64_t instances=0;
    for(const auto& o:doc.objects) instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
    require(instances<=4096,"balcony boxes exceed instance budget");
    issues.clear();
    constexpr auto options=R"({"id":"gallery-options","name":"Gallery","lot_width":24,"lot_depth":20,"frontage":24,"ground":"open-gallery","masses":[{"width":12,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":1,"finish":"sprayed-plaster","color":"#e8e8e3"},{"count":1,"balcony":"railing","balcony_boxes":{"slab":"none"}}]}],"attachments":{"outer_stair":{"side":"left","width":1,"floors":2,"material":"steel","rail_height":1}}})";
    require(parse_building_spec(options,spec,issues),"apartment options rejected");
    require(spec.ground==GroundFloorKind::OpenGallery && spec.attachments.outer_stair && !spec.masses[0].storeys[1].box_slab,"apartment options not parsed");
    doc=generate_building(spec);
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("outer steel stair tread")!=std::string::npos;}),"residential outer stair not generated");
    require(std::any_of(doc.materials.begin(),doc.materials.end(),[](const auto& m){return m.name.find("sprayed plaster")!=std::string::npos && m.texture.empty() && std::abs(m.base_color[0]-232.F/255.F)<.001F;}),"explicit plaster color must be untextured");
    issues.clear();
    constexpr auto roof=R"({"id":"roof-options","name":"Roof","lot_width":24,"lot_depth":20,"frontage":24,"masses":[{"width":12,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":2}]}],"attachments":{"water_tanks":2,"perforated_screen":true,"roof_sign_box":true,"roof_fence":{"kind":"mesh","height":2}}})";
    require(parse_building_spec(roof,spec,issues),"roof options rejected");
    require(spec.attachments.water_tanks==2 && spec.attachments.roof_fence_kind=="mesh","roof options not parsed");
    doc=generate_building(spec);
    std::uint64_t roof_instances=0; for(const auto& o:doc.objects) roof_instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
    require(doc.objects.size()<=512 && roof_instances<=4096,"roof options exceed budget");
    issues.clear();
    require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{}]}],"attachments":{"water_tanks":4}})",spec,issues),"invalid tank count accepted");
    issues.clear();
    require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{}]}],"attachments":{"outer_stair":{"side":"up"}}})",spec,issues),"invalid stair side accepted");
    issues.clear();
    require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{"balcony":"railing","balcony_boxes":{"pitch":0}}]}]})",spec,issues),"invalid box pitch accepted");
    issues.clear();
    constexpr auto court=R"({"id":"court-test","name":"Court","density":"medium","lot_width":40,"lot_depth":40,"frontage":40,"site":{"kind":"danchi-court","paving":"brick-red","grass_ratio":0.3,"bicycles":10},"masses":[{"width":20,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":1},{"count":3,"balcony":"continuous","gallery_front":true,"guard_material":"lattice","divider_pitch":3.6,"divider_color":"#789c9a","gallery_pillar_color":"#4a3a32","gallery_guard_color":"#aab0ad"}]}],"attachments":{"entrance_arch":true}})";
    require(parse_building_spec(court,spec,issues),"court and gallery options rejected");
    doc=generate_building(spec);
    std::uint64_t court_instances=0; for(const auto& o:doc.objects) court_instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
    require(doc.objects.size()<=512 && court_instances<=4096,"court exceeds budget");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","site":{"kind":"danchi-court","grass_ratio":1.1},"masses":[{"storeys":[{}]}]})",spec,issues),"invalid court ratio accepted");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{"balcony":"railing","balcony_boxes":{"pitch":2,"width":3}}]}]})",spec,issues),"box wider than pitch accepted");

}
void balcony_side_geometry_checks() {
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    const auto fixture=R"({"id":"side-geometry","name":"Side","lot_width":20,"lot_depth":20,"frontage":20,"masses":[{"width":12,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":1},{"count":2,"balcony":"railing","balcony_side":{"kind":"wall","height":1.2,"color":"#cccccc"},"balcony_boxes":{"pitch":3,"width":2.4,"depth":1,"rail_kind":"lattice"}}]}]})";
    require(parse_building_spec(fixture,spec,issues),"box side fixture rejected");
    auto doc=generate_building(spec); unsigned walls=0;
    auto slab=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("box balcony slab")!=std::string::npos;});
    require(slab!=doc.objects.end(),"box slab missing");
    for(const auto& o:doc.objects) if(o.name.find("box balcony side wall")!=std::string::npos) {
        ++walls; require(o.array_count[0]>1 && o.array_count[1]==2,"box sides not repeated");
        require(o.position[2]-o.dimensions[2]*.5F>=slab->position[2]-slab->dimensions[2]*.5F-.001F && o.position[2]+o.dimensions[2]*.5F<=slab->position[2]+slab->dimensions[2]*.5F+.001F,"box side outside balcony depth");
        const float last=o.position[0]+(o.array_count[0]-1)*o.array_spacing[0];
        require(o.position[0]-o.dimensions[0]*.5F>=slab->position[0]-slab->dimensions[0]*.5F-.001F && last+o.dimensions[0]*.5F<=slab->position[0]+(slab->array_count[0]-1)*slab->array_spacing[0]+slab->dimensions[0]*.5F+.001F,"box side outside facade");
    }
    require(walls==2,"both box sides required");
    issues.clear();
    const auto gallery=R"({"id":"gallery-geometry","name":"Gallery","lot_width":20,"lot_depth":20,"frontage":20,"masses":[{"width":12,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":1},{"count":2,"balcony":"continuous","gallery_front":true,"balcony_depth":1.2,"balcony_side":{"kind":"wall","height":1.8},"divider_pitch":3,"divider_height":1.8,"divider_color":"#778899"}]}]})";
    require(parse_building_spec(gallery,spec,issues),"gallery side fixture rejected");
    doc=generate_building(spec); unsigned ends=0, dividers=0;
    slab=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("[lod:mid] balcony slab")!=std::string::npos;});
    require(slab!=doc.objects.end(),"gallery slab missing");
    for(const auto& o:doc.objects) {
        if(o.name.find("gallery end wall")!=std::string::npos || o.name.find("gallery dividers")!=std::string::npos) {
            if(o.name.find("gallery end wall")!=std::string::npos) ++ends; else ++dividers;
            require(std::abs(o.dimensions[1]-1.8F)<.001F && std::abs(o.position[1]-o.dimensions[1]*.5F-(slab->position[1]+slab->dimensions[1]*.5F))<.001F,"partition must rise from floor");
            require(o.position[2]-o.dimensions[2]*.5F>=slab->position[2]-slab->dimensions[2]*.5F-.001F && o.position[2]+o.dimensions[2]*.5F<=slab->position[2]+slab->dimensions[2]*.5F+.001F,"gallery partition outside balcony depth");
            const float last=o.position[0]+(o.array_count[0]-1)*o.array_spacing[0];
            require(o.position[0]-o.dimensions[0]*.5F>=slab->position[0]-slab->dimensions[0]*.5F-.001F && last+o.dimensions[0]*.5F<=slab->position[0]+slab->dimensions[0]*.5F+.001F,"gallery partition outside balcony width");
        }
    }
    require(ends==2 && dividers==1,"gallery ends or partitions missing");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{"balcony":"railing","balcony_side":{"kind":"invalid"}}]}]})",spec,issues),"invalid side kind accepted");
}
void builder_checks() {
    AssetDocument doc; DocumentBuilder b(doc,42);
    auto color=std::array<float,4>{.7F,.6F,.5F,1.F};
    const auto wall=b.material(Semantic::WallPlaster,"wall","",color);
    require(b.material(Semantic::WallPlaster,"wall","",color)==wall,"identical materials were not deduplicated");
    const auto another=b.material(Semantic::WallPlaster,"wall","",color,.5F);
    require(wall!=another && doc.materials[wall].name!=doc.materials[another].name,"different materials must have unique names");
    require(doc.materials[wall].name.starts_with("[pg:wall-plaster]"),"semantic prefix missing");
    b.box("wall",{0,1,0},{2,2,.2F},wall);
    const auto& pane=b.pane("glass",{0,1,0},1,1,90,another);
    require(pane.kind==AssetObjectKind::Plane && pane.rotation_degrees[1]==90 && pane.id!=doc.objects[0].id,"pane construction failed");
    require(b.random(3)==b.random(3) && b.random(3)!=b.random(4),"salted random is not deterministic");
    AssetDocument other; DocumentBuilder b2(other,43);
    require(b.random(3)!=b2.random(3),"seed does not affect random stream");
}
void presentation_storey_checks() {
    BuildingSpec spec; spec.id="presentation-height"; spec.name="Presentation height";
    spec.lot_width=12; spec.lot_depth=12; spec.frontage=12;
    MassSpec mass; mass.width=10; mass.depth=10; mass.eave=0;
    mass.roof=RoofKind::Flat; mass.storeys.push_back(StoreySpec{});
    spec.masses.push_back(mass);
    float previous=0.F;
    for (std::uint16_t floors=4; floors<=9; ++floors) {
        const auto adjusted=presentation_storeys(spec,floors);
        const auto doc=generate_building(adjusted);
        float height=0.F;
        for (const auto& object:doc.objects)
            height=std::max(height,object.position[1]+object.dimensions[1]*.5F+
                std::max(0.F,object.array_spacing[1]*static_cast<float>(object.array_count[1]-1U)));
        std::cout << spec.id << " floors=" << floors << " height=" << height << " m\n";
        require(height>previous,"presentation height must increase with floors 4 through 9");
        previous=height;
    }
    require(presentation_storeys(spec,2).masses[0].storeys.size()==1U,
        "low-rise presentation must retain its original storeys");
    require(presentation_storeys(spec,40).masses[0].storeys.size()==1U,
        "tower presentation must retain its original storeys");
}
void set_environment(const char* name,const std::string& value) {
#ifdef _MSC_VER
    if(_putenv_s(name,value.c_str())!=0) throw std::runtime_error("cannot set test environment");
#else
    if(value.empty()) unsetenv(name); else setenv(name,value.c_str(),1);
#endif
}
std::string get_environment(const char* name) {
#ifdef _MSC_VER
    char* raw=nullptr; std::size_t size=0;
    if(_dupenv_s(&raw,&size,name)!=0 || !raw) return {};
    std::string value(raw); std::free(raw); return value;
#else
    const auto* raw=std::getenv(name); return raw?raw:"";
#endif
}
struct EnvironmentGuard {
    std::string mode=get_environment("METROPLEX_GENERATED_BUILDINGS");
    std::string dir=get_environment("METROPLEX_BUILDING_SPECS_DIR");
    ~EnvironmentGuard() {
        try { set_environment("METROPLEX_GENERATED_BUILDINGS",mode); set_environment("METROPLEX_BUILDING_SPECS_DIR",dir); }
        catch (...) {}
    }
};
void archetype_checks() {
    EnvironmentGuard guard;
    const auto root=std::filesystem::temp_directory_path()/"metroplex-archetype-test";
    std::filesystem::create_directories(root/"specs");
    std::filesystem::create_directories(root/"archetypes");
    const auto write=[&](const char* id,const char* text) { std::ofstream(root/"archetypes"/(std::string(id)+".json")) << text; };
    write("base",R"({"site":{"boundary":"cb-decorative","gate":"left"},"masses":[{"width":6,"depth":7,"storeys":[{}]}]})");
    write("child",R"({"extends":"base","site":{"gate":"right"}})");
    write("later",R"({"site":{"boundary":"hedge"}})");
    write("cycle-a",R"({"extends":"cycle-b"})"); write("cycle-b",R"({"extends":"cycle-a"})");
    write("bad",R"({"site":{"boundary":"invalid"},"masses":[{"storeys":[{}]}]})");
    set_environment("METROPLEX_BUILDING_SPECS_DIR",(root/"specs").string());
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(parse_building_spec(R"({"id":"test","name":"Test","extends":["child","later"],"site":{"carport":false}})",spec,issues),"inherited specification rejected");
    require(spec.site_boundary==SiteBoundary::Hedge && spec.site_gate==SiteGate::Right && spec.masses[0].width==6.F,"deep merge or precedence failed");
    issues.clear(); require(parse_building_spec(R"({"id":"test","name":"Test","extends":"base","masses":[{"width":5,"depth":6,"storeys":[{}]}]})",spec,issues) && spec.masses.size()==1 && spec.masses[0].width==5.F,"array replacement failed");
    issues.clear(); require(!parse_building_spec(R"({"id":"test","name":"Test","extends":"missing"})",spec,issues) && has_issue(issues,"$.extends"),"missing archetype accepted");
    issues.clear(); require(!parse_building_spec(R"({"id":"test","name":"Test","extends":"cycle-a"})",spec,issues) && has_issue(issues,"$.extends"),"cycle not rejected");
    issues.clear(); require(!parse_building_spec(R"({"id":"test","name":"Test","extends":"bad"})",spec,issues) && has_issue(issues,"$.site.boundary") && issues.front().message.find("archetype bad")!=std::string::npos,"origin not reported");
    std::filesystem::remove_all(root);
}
void check_bounds(const AssetDocument& doc) {
    constexpr float rad=.0174532925199433F;
    for(const auto& o:doc.objects) {
        const float cx=std::cos(o.rotation_degrees[0]*rad),sx=std::sin(o.rotation_degrees[0]*rad);
        const float cy=std::cos(o.rotation_degrees[1]*rad),sy=std::sin(o.rotation_degrees[1]*rad);
        const float cz=std::cos(o.rotation_degrees[2]*rad),sz=std::sin(o.rotation_degrees[2]*rad);
        for(int ix:{-1,1}) for(int iy:{-1,1}) for(int iz:{-1,1}) {
            const float x=ix*o.dimensions[0]*.5F, y=iy*o.dimensions[1]*.5F, z=iz*o.dimensions[2]*.5F;
            const float y1=y*cx-z*sx, z1=y*sx+z*cx, x2=x*cy+z1*sy;
            const float rx=x2*cz-y1*sz, rz=-x*sy+z1*cy;
            for(int a:{0,1}) for(int c:{0,1}) {
                const float px=o.position[0]+rx+(a?static_cast<float>(o.array_count[0]-1U)*o.array_spacing[0]:0.F);
                const float pz=o.position[2]+rz+(c?static_cast<float>(o.array_count[2]-1U)*o.array_spacing[2]:0.F);
                if(std::abs(px)>doc.growable.footprint_width*.5F+.001F || std::abs(pz)>doc.growable.footprint_depth*.5F+.001F)
                    throw std::runtime_error(doc.name+": object outside lot: "+o.name);
            }
        }
    }
}
void check_wall_attachments(const BuildingSpec& spec,const AssetDocument& doc) {
    for (const auto& object:doc.objects) {
        const auto& name=object.name;
        if (name.find("rain downpipe")==std::string::npos && name.find("service riser")==std::string::npos &&
            name.find("service cable weather hood")==std::string::npos && name.find("water heater")==std::string::npos &&
            name.find("meter cabinet")==std::string::npos) continue;
        float closest=1.e6F;
        for (const auto& mass:spec.masses) {
            const float x=std::abs(object.position[0]-mass.x)-mass.width*.5F;
            const float z=std::abs(object.position[2]-mass.z)-mass.depth*.5F;
            closest=std::min(closest,std::hypot(std::max(0.F,x),std::max(0.F,z)));
        }
        if (closest>1.2F) throw std::runtime_error(doc.name+": wall attachment is detached: "+name);
    }
}
void apartment_access_checks() {
    constexpr auto json=R"({"id":"midrise-access","name":"Midrise access","density":"medium","lot_width":14,"lot_depth":14,"frontage":14,
        "masses":[{"width":8,"depth":8,"roof":"flat","eave":0,"gallery_stairs":"right","gallery_units":2,
            "apartment_entries":[{"x":-2,"width":1.1},{"x":2,"width":1.1}],
            "storeys":[{"height":2.8},{"count":3,"height":2.8,"balcony":"continuous","balcony_depth":1.0,"opposite_balcony":true}]}]})";
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(parse_building_spec(json,spec,issues),"midrise access fixture rejected");
    const auto doc=generate_building(spec);
    check_bounds(doc);
    const auto landing=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){
        return o.name=="[lod:body] gallery stair access landing";
    });
    require(landing!=doc.objects.end(),"gallery stairs must connect to an upper gallery");
    require(landing->position[0]-landing->dimensions[0]*.5F<=3.851F &&
        landing->position[0]+landing->dimensions[0]*.5F>=5.93F,
        "landing must reach the gallery and the next flight");
    const float level=landing->position[1]+landing->dimensions[1]*.5F;
    require(std::abs(level-2.95F)<.001F,"gallery stair landing must match the finished floor");
    require(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){
        return o.name=="[lod:body] apartment entry landing";
    })==2,"each street entrance needs its own landing");
    require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){
        return o.name=="[lod:mid] balcony slab" && o.position[2]>4.F;
    }),"balcony opposite rear gallery missing");
    spec.lot_width=11.F; spec.frontage=11.F;
    issues.clear();
    require(!validate_building_spec(spec,issues) && has_issue(issues,"$.masses[0].gallery_stairs"),
        "gallery stair must reserve enough side yard");
}
void facade_checks() {
    BuildingSpec spec; spec.id="fixture"; spec.name="Fixture";
    MassSpec mass; StoreySpec storey; storey.count=2; storey.balcony=BalconyKind::Railing;
    mass.storeys.push_back(storey); spec.masses.push_back(mass);
    AssetDocument document; DocumentBuilder builder(document,spec.seed); BuildingFrame frame;
    append_massing_and_facade(builder,spec,frame);
    require(frame.spec==&spec && frame.mass!=nullptr && frame.eave_height>0 && frame.roof_top>=frame.eave_height,"frame identity or heights are missing");
    require(!frame.bays.empty() && !frame.openings.empty() && !frame.balconies.empty() && !frame.free_wall_spots.empty(),"frame placement information is incomplete");
    const auto opening=std::find_if(frame.openings.begin(),frame.openings.end(),[](const auto& o){return o.side==0 && o.ground && o.y0>1.F;});
    require(opening!=frame.openings.end(),"front window opening missing");
    const float u=(opening->u0+opening->u1)*.5F, y=(opening->y0+opening->y1)*.5F, plane=frame.sides[0].plane;
    for(const auto& object:document.objects) if(object.name=="[lod:body] aperture wall") {
        const float dx=std::abs(u-object.position[0]),dy=std::abs(y-object.position[1]),dz=std::abs(plane-object.position[2]);
        require(!(dx<object.dimensions[0]*.5F-.001F && dy<object.dimensions[1]*.5F-.001F && dz<=object.dimensions[2]*.5F+.001F),"solid wall covers a window opening");
    }
    require(std::any_of(document.objects.begin(),document.objects.end(),[](const auto& o){return o.name.find("[cond>=2]")!=std::string::npos;}),"abandoned boarding is missing");
    require(std::any_of(document.objects.begin(),document.objects.end(),[](const auto& o){return o.kind==AssetObjectKind::Plane && o.name.find("[lod:body]")!=std::string::npos;}),"body LOD must retain glazing");
}
void vocabulary_checks() {
    const auto has=[](const AssetDocument& doc,std::string_view name) {
        return std::any_of(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return o.name.find(name)!=std::string::npos;});
    };
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    constexpr auto residential=R"({"id":"vocabulary-res","name":"Residential fixture","use":"residential","density":"high","lot_width":40,"lot_depth":40,"frontage":40,"site":"landscaped","ground":"lobby","attachments":{"garden_trees":2,"garden_shed":true,"bicycle_shelter":true,"entrance_canopy":true},"masses":[{"width":14,"depth":12,"span":7,"roof":"flat","eave":0,"corner_cut":0.8,"corner_windows":true,"terrace_rail":true,"podium_storeys":1,"podium_finish":"brick","podium_color":"brick","storeys":[{"count":2,"pilasters":true,"emphasized_mullions":true,"spandrel_color":"blue-gray","side_tall_windows":true,"balcony":"railing","guard_material":"glass"}]},{"width":8,"depth":6,"span":6,"base":5.8,"roof":"flat","eave":0,"crown":"louvres","storeys":[{"count":2,"window":"ribbon","emphasized_mullions":true,"balcony":"continuous","gallery_solid":true}]}]})";
    if(!parse_building_spec(residential,spec,issues)) {
        for(const auto& issue:issues) std::cerr<<issue.path<<": "<<issue.message<<'\n';
        throw std::runtime_error("residential vocabulary specification rejected");
    }
    auto doc=generate_building(spec); check_bounds(doc);
    for(const auto name:{"facade pilaster","colored spandrel","corner window","balcony glass guard","balcony parapet","setback terrace handrail","crown horizontal louvres","garden tree trunk","garden storage shed","bicycle shelter roof"})
        require(has(doc,name),"requested residential vocabulary is missing");
    for(const auto& [guard,label]:std::array{
        std::pair{GuardMaterial::Perforated,"perforated panel"},
        std::pair{GuardMaterial::Lattice,"balcony handrail"},
        std::pair{GuardMaterial::Solid,"balcony parapet"}}) {
        auto variant=spec; variant.masses[0].storeys[0].guard_material=guard;
        auto candidate=generate_building(variant); check_bounds(candidate);
        require(has(candidate,label),"requested balcony guard was not generated");
    }
    auto penthouse=spec; penthouse.masses[1].crown=CrownKind::Penthouse;
    auto roof_doc=generate_building(penthouse); check_bounds(roof_doc);
    require(has(roof_doc,"crown penthouse"),"requested roof penthouse was not generated");
    constexpr auto industrial=R"({"id":"vocabulary-ind","name":"Industrial fixture","use":"industrial","density":"medium","lot_width":50,"lot_depth":50,"frontage":50,"ground":"loading","site":"landscaped","attachments":{"loading_shutters":3,"truck_yard":true,"tank":true,"silo":true,"cooling_tower":true,"pipe_rack":true,"external_stair":true},"masses":[{"width":14,"depth":14,"z":-2,"roof":"flat","eave":0,"storeys":[{"count":1,"height":3.6,"finish":"metal-siding","color":"#859a94","highside_ribbon":true}]}]})";
    issues.clear(); if(!parse_building_spec(industrial,spec,issues)) {
        for(const auto& issue:issues) std::cerr<<issue.path<<": "<<issue.message<<'\n';
        throw std::runtime_error("industrial vocabulary specification rejected");
    }
    doc=generate_building(spec); check_bounds(doc);
    for(const auto name:{"loading shutter slats","process tank","industrial silo","industrial cooling tower","industrial pipe rack","requested external steel stair tread"})
        require(has(doc,name),"requested industrial vocabulary is missing");
    AssetDocument facade; DocumentBuilder builder(facade,spec.seed); BuildingFrame frame;
    append_massing_and_facade(builder,spec,frame);
    const auto loading=std::count_if(frame.openings.begin(),frame.openings.end(),[](const auto& o){return o.ground && o.side==0 && o.y0<.25F;});
    require(loading==3,"loading openings must match the requested count when space permits");
    require(std::any_of(frame.openings.begin(),frame.openings.end(),[](const auto& o){return o.side>=2 && o.y0>2.F;}),"factory highside opening is missing");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","attachments":{"garden_trees":3},"masses":[{"storeys":[{}]}]})",spec,issues) && has_issue(issues,"$.attachments.garden_trees"),"tree limit must be validated");
}
void extended_spec_checks() {
    constexpr auto json=R"({"id":"extended","name":"Extended","use":"industrial","density":"medium","lot_width":30,"lot_depth":30,"frontage":30,"ground":"loading","storefront":{"signs":[{"kind":"rooftop","text":"喫茶","roof_mass":0}]},"masses":[{"width":12,"depth":10,"eave":0,"roof":"flat","gallery_units":3,"loading_entrances":[{"side":"right","position":0,"count":2,"width":2.5}],"storeys":[{"height":3.4},{"count":2,"balcony":"continuous","tenant_window_text":"喫茶","tenant_projecting_text":"喫茶","tenant_style":"navy-white"}]}]})";
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    if(!parse_building_spec(json,spec,issues)) {
        for(const auto& issue:issues) std::cerr<<issue.path<<": "<<issue.message<<'\n';
        throw std::runtime_error("extended specification rejected");
    }
    AssetDocument facade; DocumentBuilder builder(facade,spec.seed); BuildingFrame frame;
    append_massing_and_facade(builder,spec,frame);
    require(std::count_if(frame.openings.begin(),frame.openings.end(),[](const auto& o){return o.side==3 && o.ground && o.y0<.3F;})==2,"explicit loading count or side ignored");
    require(std::count_if(frame.openings.begin(),frame.openings.end(),[](const auto& o){return o.side==1 && !o.ground && o.y0<5.F;})>=3,"gallery entrances missing");
    auto doc=generate_building(spec); check_bounds(doc);
    const auto count=[&](std::string_view name){return std::count_if(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return o.name.find(name)!=std::string::npos;});};
    require(count("gallery dwelling nameplate")==3 && count("gallery dwelling meter box")==3,"gallery equipment missing");
    require(count("Rooftop sign steel upright")>=2 && count("Sign printed front")>=4,"tenant or rooftop signs missing");
    for(const auto kind:{SignKind::WallLettering,SignKind::Projecting}) {
        const SignSpec sign{kind,"喫茶","navy-white"};
        const auto& entry=signs::lookup(sign,spec.storefront.type);
        require(std::any_of(doc.materials.begin(),doc.materials.end(),[&](const auto& material){return material.texture==entry.clean;}),"tenant catalog texture missing");
    }
    auto second=spec.masses.front(); second.width=4.F; second.depth=4.F; second.x=8.F; second.z=-5.F;
    second.gallery_units=0; second.loading_entrances.clear(); second.storeys.resize(1);
    spec.masses.push_back(second); spec.storefront.signs[0].roof_mass=std::uint8_t{1};
    auto second_roof=generate_building(spec); check_bounds(second_roof);
    require(std::any_of(second_roof.objects.begin(),second_roof.objects.end(),[](const auto& o){return o.name.find("Rooftop sign steel upright")!=std::string::npos && o.position[0]>6.F;}),"roof mass selection ignored");
    spec.masses[0].loading_entrances[0].position=9.F; issues.clear();
    require(!validate_building_spec(spec,issues),"out-of-face loading entrance accepted");
    spec.masses[0].loading_entrances[0].position=0.F; spec.storefront.signs[0].roof_mass=std::uint8_t{7}; issues.clear();
    require(!validate_building_spec(spec,issues),"invalid roof mass accepted");
}
void service_entrance_checks() {
    constexpr auto json=R"({"id":"service-entry","name":"Service entry","use":"commercial","density":"medium",
        "lot_width":20,"lot_depth":20,"frontage":20,"ground":"shop","masses":[{"width":12,"depth":10,
        "eave":0,"roof":"flat","storeys":[{"height":5}],"loading_entrances":[
            {"side":"back","position":-2,"width":3.5,"height":4.3},
            {"side":"back","position":2,"width":1.05,"height":2.15,"personnel":true}]}]})";
    BuildingSpec spec;
    std::vector<ValidationIssue> issues;
    require(parse_building_spec(json,spec,issues),"service entry fixture rejected");
    const auto doc=generate_building(spec);
    check_bounds(doc);
    const auto count=[&](std::string_view name) {
        return std::count_if(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return o.name.find(name)!=std::string::npos;});
    };
    require(count("Shop bay structural pier")>0 && count("loading shutter slats")==1 && count("personnel door pull")==1,
        "storefront, loading shutter and personnel entry must coexist");
    const auto back_dock=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
        return o.name=="[lod:body] entrance door" && o.rotation_degrees[1]==180.F && o.position[0]<0.F;
    });
    require(back_dock!=doc.objects.end() && std::abs(back_dock->dimensions[2]-4.25F)<.001F,
        "back dock did not receive the authored opening height");
    spec.masses[0].loading_entrances[0].height=5.F;
    require(!validate_building_spec(spec,issues),"overheight dock was accepted");
}
void house_side_parking_checks() {
    constexpr auto json=R"({"id":"house-side-test","name":"House","lot_width":11,"lot_depth":15,"frontage":11,"attachments":{"house_details":true},"site":{"carport":true},"masses":[{"width":7.2,"depth":7.2,"x":1.55,"z":-1,"eave":0.3,"storeys":[{"count":2}]}]})";
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(parse_building_spec(json,spec,issues),"side parking fixture rejected");
    SiteDiagnostics diag; const auto doc=generate_building(spec,&diag);
    require(diag.parking && diag.carport,"side parking not selected");
    const auto roof=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("carport polycarbonate roof")!=std::string::npos;});
    require(roof!=doc.objects.end(),"side carport omitted");
    require(std::abs(roof->dimensions[0]-2.5F)<.001F && std::abs(roof->dimensions[2]-5.4F)<.001F,"side carport dimensions wrong");
    require(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.find("carport aluminium post")!=std::string::npos;})==2,"side carport needs two posts");
    spec.site_carport=false; const auto no_carport=generate_building(spec);
    require(std::none_of(no_carport.objects.begin(),no_carport.objects.end(),[](const auto& o){return o.name.find("carport polycarbonate roof")!=std::string::npos;}),"disabled carport generated");
}
void site_checks() {
    constexpr auto json=R"({"id":"site-test","name":"Site","lot_width":12,"lot_depth":16,"frontage":12,"site":{"kind":"landscaped","boundary":"cb-decorative","gate":"right","carport":true},"masses":[{"width":7,"depth":8,"z":-2,"storeys":[{"count":2}]}]})";
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(parse_building_spec(json,spec,issues),"site object rejected");
    require(spec.site_boundary==SiteBoundary::CbDecorative && spec.site_gate==SiteGate::Right && spec.site_carport.value_or(false),"site options lost");
    for (auto boundary:{SiteBoundary::None,SiteBoundary::CbDecorative,SiteBoundary::SlatAluminium,SiteBoundary::Hedge,SiteBoundary::WeldedMesh}) {
        for (auto gate:{SiteGate::Left,SiteGate::Centre,SiteGate::Right}) {
            spec.site_boundary=boundary; spec.site_gate=gate;
            check_bounds(generate_building(spec));
        }
    }
    // Height overrides and automatic selection preserve courses, budget and repeatability.
    for (const auto* value:{"1.0","1.2","1.4","1.6","1.3","null","\"bad\""}) {
        const std::string text=std::string(R"({"id":"height","name":"Height","site":{"wall_height":)")+value+R"(},"masses":[{"storeys":[{}]}]})";
        BuildingSpec parsed; issues.clear();
        const bool valid=parse_building_spec(text,parsed,issues);
        require(valid==(std::string(value)=="1.0" || std::string(value)=="1.2" || std::string(value)=="1.4" || std::string(value)=="1.6"),"wall height validation failed");
    }
    { BuildingSpec parsed; issues.clear(); require(parse_building_spec(R"({"id":"height","name":"Height","site":{"wall_height":"auto"},"masses":[{"storeys":[{}]}]})",parsed,issues) && !parsed.site_wall_height,"auto wall height rejected"); }
    spec.site_boundary=SiteBoundary::CbDecorative; spec.site_life=SiteLife::None;
    const auto original_density=spec.density; spec.density=Density::Medium; // no parking obstruction in this fixture
    for (float height:{1.F,1.2F,1.4F,1.6F}) {
        spec.site_wall_height=height;
        const auto doc=generate_building(spec), again=generate_building(spec); check_bounds(doc);
        require(doc.objects.size()==again.objects.size() && doc.objects.size()<=512,"wall budget or determinism failed");
        bool wall_found=false, support_found=false;
        for (std::size_t i=0;i<doc.objects.size();++i) {
            const auto& o=doc.objects[i]; const auto& other=again.objects[i];
            require(o.name==other.name && o.position==other.position && o.dimensions==other.dimensions,"wall generation changed for same seed");
            if (o.name.ends_with("C detail site block wall") || o.name.ends_with("C detail side block wall")) {
                wall_found=true; require(std::abs(o.dimensions[1]-height)<.001F,"wall height incorrect");
            }
            if (o.name.find("block wall buttress")!=std::string::npos) {
                support_found=true; require(height>1.2F && std::abs(o.dimensions[1]-height)<.001F,"invalid buttress height");
                require(std::abs(o.position[0])+o.dimensions[0]*.5F<=spec.lot_width*.5F && std::abs(o.position[2])+o.dimensions[2]*.5F<=spec.lot_depth*.5F,"buttress outside lot");
            }
        }
        require(wall_found,"block wall missing");
        if (height>1.2F) require(support_found,"available buttress missing");
    }
    spec.site_wall_height.reset(); spec.density=original_density;
    // Hedge geometry stays deterministic and respects the gate and both budgets,
    // including when optional life details are enabled.
    spec.site_boundary=SiteBoundary::Hedge;
    for (auto gate:{SiteGate::Left,SiteGate::Centre,SiteGate::Right}) for (unsigned seed=1;seed<=12;++seed) {
        spec.site_gate=gate; spec.seed=seed; spec.site_life=SiteLife::None;
        const auto base=generate_building(spec), again=generate_building(spec);
        auto with_life=spec; with_life.site_life=SiteLife::Rich;
        const auto rich=generate_building(with_life);
        check_bounds(base); check_bounds(rich);
        require(base.objects.size()==again.objects.size() && rich.objects.size()<=512U,"hedge budget or determinism failed");
        const float gate_x=gate==SiteGate::Left?-spec.lot_width*.5F+.625F+.35F:
            gate==SiteGate::Right?spec.lot_width*.5F-.625F-.35F:0.F;
        const float gate_z=spec.lot_depth*.5F-.18F;
        std::uint64_t instances=0; std::size_t old_index=0; bool core_found=false;
        for (std::size_t i=0;i<base.objects.size();++i) {
            const auto& o=base.objects[i]; const auto& same=again.objects[i];
            require(o.name==same.name && o.position==same.position && o.dimensions==same.dimensions,"hedge generation changed for same seed");
            instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
            if (o.name.find("hedge")==std::string::npos) continue;
            require(std::abs(o.position[0])+o.dimensions[0]*.5F<=spec.lot_width*.5F+.001F &&
                std::abs(o.position[2])+o.dimensions[2]*.5F<=spec.lot_depth*.5F+.001F,"hedge crossed lot edge");
            require(o.position[0]+o.dimensions[0]*.5F<=gate_x-.9F+.001F ||
                o.position[0]-o.dimensions[0]*.5F>=gate_x+.9F-.001F ||
                o.position[2]+o.dimensions[2]*.5F<=gate_z-.9F+.001F ||
                o.position[2]-o.dimensions[2]*.5F>=gate_z+.9F-.001F,"hedge blocks gate clearance");
            if (o.name.find("hedge core")!=std::string::npos) {
                core_found=true; const float h=o.dimensions[1];
                // Core sits on a 0.3-0.6 m block base under a 0.12 m crown; total 1.5-1.9 m.
                require(h>=.77F && h<=1.49F,"invalid hedge height");
                require(o.position[1]+h*.5F+.12F<=1.9F+.001F,"hedge exceeds maximum total height");
            }
        }
        require(core_found && instances<=4096U,"hedge missing or instance budget exceeded");
        for (const auto& o:rich.objects) if (o.name.find("C detail life ")==std::string::npos) {
            require(old_index<base.objects.size(),"life added a base object");
            const auto& old=base.objects[old_index++];
            require(o.name==old.name && o.position==old.position && o.dimensions==old.dimensions,"life changed hedge baseline");
        }
        require(old_index==base.objects.size(),"life removed a base object");
    }
    // Life details must stay deterministic, within the lot and both document budgets.
    spec.site_boundary=SiteBoundary::None; spec.site_gate=SiteGate::Right;
    spec.site_life=SiteLife::None;
    const auto baseline=generate_building(spec);
    require(std::none_of(baseline.objects.begin(),baseline.objects.end(),[](const auto& o){return o.name.find("C detail life ")!=std::string::npos;}),"life none produced details");
    for (auto life:{SiteLife::Light,SiteLife::Normal,SiteLife::Rich}) for (unsigned seed=1;seed<=12;++seed) {
        spec.site_life=life; spec.seed=seed;
        const auto doc=generate_building(spec), again=generate_building(spec);
        check_bounds(doc);
        require(doc.objects.size()<=512 && doc.objects.size()==again.objects.size(),"life object budget or determinism failed");
        std::uint64_t instances=0;
        for (std::size_t i=0;i<doc.objects.size();++i) {
            const auto& o=doc.objects[i]; const auto& same=again.objects[i];
            instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
            require(o.name==same.name && o.position==same.position && o.dimensions==same.dimensions,"life generation changed for same seed");
            if (o.name.find("C detail life ")!=std::string::npos) {
                const float angle=o.rotation_degrees[1]*3.14159265359F/180.F;
                const float hx=(std::abs(std::cos(angle))*o.dimensions[0]+std::abs(std::sin(angle))*o.dimensions[2])*.5F;
                const float hz=(std::abs(std::sin(angle))*o.dimensions[0]+std::abs(std::cos(angle))*o.dimensions[2])*.5F;
                require(std::abs(o.position[0])+hx<=spec.lot_width*.5F-.2F+.001F &&
                    o.position[2]-hz>=-spec.lot_depth*.5F+.2F-.001F && o.position[2]+hz<=spec.lot_depth*.5F-(o.name.find("life shrub")!=std::string::npos?.2F:.3F)+.001F,"life crossed lot edge clearance");
                const float door=spec.masses[0].x+spec.masses[0].width*.5F-1.175F;
                const float wall=spec.masses[0].z+spec.masses[0].depth*.5F;
                const bool pot=o.name.find("life flower pot")!=std::string::npos || o.name.find("life pot foliage")!=std::string::npos;
                require(pot || o.position[0]+hx<=door-.7F+.001F || o.position[0]-hx>=door+.7F-.001F ||
                    o.position[2]+hz<=wall+.001F || o.position[2]-hz>=wall+1.2F-.001F,
                    "life blocks entrance corridor");
                require(pot || o.position[0]+hx<=door-.5F+.001F || o.position[0]-hx>=door+.5F-.001F ||
                    o.position[2]+hz<=wall+.001F || o.position[2]-hz>=wall+1.5F-.001F,
                    "life blocks door face");
            }
        }
        require(instances<=4096,"life instance budget exceeded");
        auto none=spec; none.site_life=SiteLife::None;
        const auto old=generate_building(none);
        std::size_t old_index=0;
        for (const auto& object:doc.objects) if (object.name.find("C detail life ")==std::string::npos) {
            require(old_index<old.objects.size(),"life added a base object");
            const auto& previous=old.objects[old_index++];
            require(object.name==previous.name && object.position==previous.position && object.dimensions==previous.dimensions,
                "life changed base object");
        }
        require(old_index==old.objects.size(),"life displaced existing objects");
    }
    issues.clear(); BuildingSpec life_choice;
    require(parse_building_spec(R"({"id":"life-choice","name":"Life","site":{"life":{"any":[["normal",3],["rich",1],["light",2]]}},"masses":[{"storeys":[{}]}]})",life_choice,issues),"life weighted choice rejected");
    issues.clear();
    require(!parse_building_spec(R"({"id":"life-bad","name":"Life","site":{"life":{"any":["normal","invalid"]}},"masses":[{"storeys":[{}]}]})",life_choice,issues),"invalid life choice accepted");
    spec.seed=1; spec.site_life=SiteLife::Normal;
    spec.site_boundary=SiteBoundary::CbDecorative; spec.site_gate=SiteGate::Right;
    const auto gate_doc=generate_building(spec);
    const float gate_centre=spec.lot_width*.5F-1.25F*.5F-.35F;
    for (const auto& object:gate_doc.objects) if (object.name.find("site block wall")!=std::string::npos) {
        require(object.position[0]+object.dimensions[0]*.5F<=gate_centre-1.25F*.5F+.001F ||
            object.position[0]-object.dimensions[0]*.5F>=gate_centre+1.25F*.5F-.001F,
            "site boundary blocks gate opening");
    }
    spec.street_wall=true;
    AssetDocument facade_doc; DocumentBuilder builder(facade_doc,spec.seed); BuildingFrame frame;
    append_massing_and_facade(builder,spec,frame);
    require(std::none_of(frame.openings.begin(),frame.openings.end(),[](const auto& opening){return opening.side>=2;}),"street wall has side openings");
    spec.street_wall=false;
    const auto fitted=prepare_building_site(spec);
    require(fitted.lot_width*.5F-(fitted.masses[0].x+fitted.masses[0].width*.5F)>=.5F &&
        fitted.lot_width*.5F-(fitted.masses[0].x+fitted.masses[0].width*.5F)<=1.F,"house side setback is not fitted");
    spec.use=Use::Commercial; spec.ground=GroundFloorKind::Shop; spec.street_wall=true;
    const auto street=prepare_building_site(spec);
    require(std::abs(street.masses[0].width-spec.lot_width)<.001F &&
        std::abs(street.masses[0].z+street.masses[0].depth*.5F-spec.lot_depth*.5F)<.001F,"street wall not on lot edge");
    check_bounds(generate_building(spec));
    auto compound=spec; auto upper=compound.masses.front();
    upper.base=5.8F; upper.width=4.F; upper.depth=4.F; upper.x=-.7F; upper.z=-2.F;
    upper.storeys.resize(1); upper.storeys[0].count=1;
    compound.masses.push_back(upper);
    check_bounds(generate_building(compound));
    spec.street_wall=false; spec.ground=GroundFloorKind::Residential;
    issues.clear(); BuildingSpec choices;
    require(parse_building_spec(R"({"id":"site-choice","name":"Choice","variants_count":3,"site":{"boundary":{"any":["cb-decorative","slat-aluminium","welded-mesh"]},"gate":{"any":["left","right"]},"carport":{"chance":1},"street_wall":{"chance":0}},"masses":[{"storeys":[{}]}]})",choices,issues),"site choices rejected");
    require(choices.site_carport.value_or(false) && !choices.street_wall && choices.attachments.auto_ac_units,"site chance or automatic equipment incorrect");
    issues.clear();
    { BuildingSpec yard; issues.clear();
      require(parse_building_spec(R"({"id":"yard","name":"Yard","site":{"yard":"detached"},"masses":[{"storeys":[{}]}]})",yard,issues) && yard.site_yard=="detached","detached yard rejected");
      issues.clear(); require(!parse_building_spec(R"({"id":"yard","name":"Yard","site":{"yard":"invalid"},"masses":[{"storeys":[{}]}]})",yard,issues) && has_issue(issues,"$.site.yard"),"invalid yard accepted"); }
    require(!parse_building_spec(R"({"id":"bad-site","name":"Bad","site":{"boundary":{"any":["cb-decorative","invalid"]}},"masses":[{"storeys":[{}]}]})",choices,issues),"invalid unselected site option accepted");
    issues.clear();
    require(parse_building_spec(R"({"id":"explicit-equipment","name":"Explicit","attachments":{"ac_units":0,"water_heaters":0,"meters":0},"masses":[{"storeys":[{}]}]})",choices,issues) && !choices.attachments.auto_ac_units && !choices.attachments.auto_water_heaters && !choices.attachments.auto_meters,"explicit zero equipment count lost");
    issues.clear();
    require(parse_building_spec(R"({"id":"equipment-auto","name":"Equipment","density":"medium","lot_width":20,"lot_depth":20,"frontage":20,"masses":[{"width":10,"depth":10,"roof":"flat","eave":0,"storeys":[{"count":4}]}]})",choices,issues),"automatic equipment fixture rejected");
    const auto automatic=generate_building(choices);
    const auto has_part=[&](std::string_view part) {return std::any_of(automatic.objects.begin(),automatic.objects.end(),[&](const auto& object){return object.name.find(part)!=std::string::npos;});};
    require(has_part("800mm condenser") && has_part("water heater") && has_part("meter cabinet"),"automatic residential equipment missing");
    auto disabled=choices; disabled.attachments.auto_ac_units=false; disabled.attachments.auto_water_heaters=false; disabled.attachments.auto_meters=false;
    disabled.attachments.ac_units=0; disabled.attachments.water_heaters=0; disabled.attachments.meters=0;
    const auto no_equipment=generate_building(disabled);
    require(std::none_of(no_equipment.objects.begin(),no_equipment.objects.end(),[](const auto& object){return object.name.find("800mm condenser")!=std::string::npos || object.name.find("water heater")!=std::string::npos || object.name.find("meter cabinet")!=std::string::npos;}),"explicit zero equipment ignored");
    choices.use=Use::Commercial; choices.ground=GroundFloorKind::Shop;
    const auto commercial=generate_building(choices);
    require(std::any_of(commercial.objects.begin(),commercial.objects.end(),
        [](const auto& object){return is_automatic_rooftop_sign(object.name);}),
        "automatic rooftop parts must still resolve in saved documents");
    require(!is_automatic_rooftop_sign("[lod:mid] C detail rooftop safety post"),
        "rooftop equipment must not be hidden with automatic signs");
    if (!automatic_building_signage_enabled())
        require(make_night_sign_layout(commercial,GrowableBuildingUse::Commercial,GrowableBuildingDensity::Medium,
            1U,1.F,1.F,{100.F,true}).panels.empty(),"automatic signage must remain off on commercial buildings");
    spec.use=Use::Industrial; spec.site_boundary=SiteBoundary::WeldedMesh;
    check_bounds(generate_building(spec));
    spec.use=Use::Residential; spec.density=Density::Medium;
    check_bounds(generate_building(spec));
    issues.clear();
    require(!parse_building_spec(R"({"id":"site-test","name":"Site","site":{"boundary":"brick"},"masses":[{"storeys":[{}]}]})",spec,issues) && has_issue(issues,"$.site.boundary"),"invalid site boundary accepted");
}
void shape_variant_checks() {
    constexpr auto text=R"({"id":"varied","name":"Varied","seed":42,"variants_count":12,"lot_width":12,"lot_depth":16,"frontage":10,"masses":[{"width":{"min":7,"max":8},"depth":9,"roof":{"any":[["gable",3],["hip",1]]},"roof_material":{"any":["kawara","slate"]},"storeys":[{"count":{"min":2,"max":3},"height":{"min":2.8,"max":3.1},"window":{"any":["sliding","sliding-grille","tall"]},"color":["ivory","sand"],"balcony":{"chance":0.6,"value":"railing"}}]}],"attachments":{"ac_units":{"min":1,"max":2}}})";
    BuildingSpec a,b; std::vector<ValidationIssue> issues;
    require(parse_building_spec(text,a,issues),"variant specification rejected");
    issues.clear(); require(parse_building_spec(text,b,issues),"repeated variant parse failed");
    require(a.variants_count==12 && a.resolved_variants.size()==11,"shape variant count incorrect");
    { BuildingSpec s; std::vector<ValidationIssue> errors;
      require(parse_building_spec(R"({"id":"lot-shapes","name":"Lot shapes","variants_count":2,"lot_width":8,"lot_depth":12,"frontage":8,"masses":[{"width":6,"depth":6,"storeys":[{}]}],"shapes":[{}, {"lot_width":11,"lot_depth":15,"frontage":11,"masses":[{"width":8,"depth":7,"storeys":[{}]}]}]})",s,errors),"explicit shapes rejected");
      require(s.lot_width==8.F && s.resolved_variants.size()==1 && s.resolved_variants[0].lot_width==11.F && s.resolved_variants[0].masses[0].width==8.F,"shape overrides lost");
      errors.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","variants_count":2,"masses":[{"storeys":[{}]}],"shapes":[{}]})",s,errors),"incorrect shape count accepted");
      errors.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{}]}],"shapes":[{"use":"office"}]})",s,errors),"shape identity override accepted"); }
    std::vector<AssetUuid> ids;
    for(unsigned i=0;i<a.variants_count;++i) {
        const auto& x=i==0?a:a.resolved_variants[i-1]; const auto& y=i==0?b:b.resolved_variants[i-1];
        issues.clear(); require(validate_building_spec(x,issues),"resolved variant invalid");
        const auto& floor=x.masses[0].storeys[0];
        require(floor.count>=2 && floor.count<=3 && floor.height>=2.8F && floor.height<=3.1F,"range outside endpoints");
        require(floor.color=="ivory" || floor.color=="sand","palette choice invalid");
        const auto doc=generate_building(x), same=generate_building(y);
        check_bounds(doc);
        require(doc.id==same.id && x.masses[0].width==y.masses[0].width && floor.window==y.masses[0].storeys[0].window,"variant resolution is not deterministic");
        require(std::find(ids.begin(),ids.end(),doc.id)==ids.end(),"variant UUID collision"); ids.push_back(doc.id);
        std::string error; require(validate(doc,&error),"variant document invalid");
    }
    issues.clear(); require(parse_building_spec(R"({"id":"chance","name":"Chance","variants_count":2,"masses":[{"storeys":[{"balcony":{"chance":0,"value":"railing"}},{"balcony":{"chance":1,"value":"railing"}}]}]})",b,issues),"chance endpoints rejected");
    for(unsigned i=0;i<b.variants_count;++i) {
        const auto& variant=i==0?b:b.resolved_variants[i-1];
        require(variant.masses[0].storeys[0].balcony==BalconyKind::None && variant.masses[0].storeys[1].balcony==BalconyKind::Railing,"chance endpoints resolved incorrectly");
    }
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","variants_count":64,"masses":[{"width":{"min":7,"max":12},"storeys":[{}]}]})",b,issues),"out-of-lot generated variant accepted");
    auto invalid=a; invalid.resolved_variants[3].masses[0].width=100;
    issues.clear(); require(!validate_building_spec(invalid,issues),"invalid resolved variant accepted");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{"balcony":{"chance":0,"value":"invalid"}}]}]})",b,issues),"unselected invalid chance value accepted");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"roof":{"any":["gable","invalid"]},"storeys":[{}]}]})",b,issues),"unselected invalid option accepted");
    issues.clear(); require(!parse_building_spec(R"({"id":"bad","name":"Bad","masses":[{"storeys":[{"count":{"min":3,"max":2}}]}]})",b,issues),"reversed range accepted");
}
void budget_class_checks() {
    BuildingSpec spec; std::vector<ValidationIssue> issues;
    require(!parse_building_spec(R"({"id":"bad","name":"Bad","budget":"tower","masses":[{"storeys":[{}]}]})",spec,issues),"ordinary building accepted tower budget");
    issues.clear();
    require(!parse_building_spec(R"({"id":"bad","name":"Bad","budget":"unknown","masses":[{"storeys":[{}]}]})",spec,issues),"unknown budget accepted");
    AssetDocument doc; DocumentBuilder standard(doc,1U);
    for (std::size_t i=0; i<kStandardObjectLimit; ++i) standard.box("budget",{0,0,0},{1,1,1},0);
    bool rejected=false; try { standard.box("overflow",{0,0,0},{1,1,1},0); } catch (const std::length_error&) { rejected=true; }
    require(rejected,"standard builder exceeded its limit");
    DocumentBuilder tower(doc,1U,kTowerObjectLimit);
    for (std::size_t i=kStandardObjectLimit; i<kTowerObjectLimit; ++i) tower.box("budget",{0,0,0},{1,1,1},0);
    rejected=false; try { tower.box("overflow",{0,0,0},{1,1,1},0); } catch (const std::length_error&) { rejected=true; }
    require(rejected,"tower builder exceeded its limit");
}
void rebuilt_tower_geometry_checks(const std::vector<BuildingSpec>& specs) {
    const auto tower=[&](std::string_view id) {
        const auto spec=std::find_if(specs.begin(),specs.end(),[&](const auto& entry) { return entry.id==id; });
        if (spec==specs.end()) throw std::runtime_error(std::string(id)+" missing from the game catalog");
        return generate_building(*spec);
    };
    const auto count=[](const AssetDocument& doc,std::string_view name) {
        return std::count_if(doc.objects.begin(),doc.objects.end(),
            [&](const auto& object) { return object.name==name; });
    };
    const auto slender=tower("res-high-jp-tower-compact-01");
    require(count(slender,"[lod:body] tower recess return")==2 &&
        count(slender,"[lod:body] C roof footprint deck")==3,
        "slender tower must retain the recess in the body and roof");
    const auto stepped=tower("res-high-jp-tower-compact-02");
    require(count(stepped,"[lod:body] setback terrace planter")==3 &&
        count(stepped,"[lod:body] terrace entrance threshold")==3,
        "stepped tower must retain all three planted terraces and entrances");
    const auto twin=tower("res-high-jp-tower-ref-01");
    require(std::count_if(twin.objects.begin(),twin.objects.end(),
        [](const auto& object) { return object.kind==AssetObjectKind::ParkBench; })==2,
        "shared forecourt must retain its two benches");
    const auto octagon=tower("res-high-jp-tower-ref-02");
    require(count(octagon,"[lod:body] C roof chamfer deck infill")==8 &&
        count(octagon,"[lod:body] chamfered corner window")>=4,
        "octagonal tower must retain its clipped roof and glazed corners");
    const auto compact=tower("off-high-jp-tower-compact-01");
    const auto roof=std::find_if(compact.objects.begin(),compact.objects.end(),
        [](const auto& object) { return object.name=="[lod:body] C roof rear shed roof panel"; });
    require(roof!=compact.objects.end() && roof->rotation_degrees[0]>7.F &&
        roof->rotation_degrees[0]<9.F,"office roof must rise gently toward the rear");
    require(count(compact,"[lod:body] service core metal spine")==1 &&
        count(compact,"[lod:body] service core intake panel")>=3,
        "office service elevation must retain its recessed spine and intake panels");
    const auto bridge=tower("off-high-jp-tower-ref-01");
    require(count(bridge,"[lod:body] raised mass soffit")==1,"office opening must have an overhead soffit");
    require(count(bridge,"[lod:body] bridge soffit fascia")==2,"office opening must retain its soffit framing");
    for (const auto* office:{&compact,&bridge}) {
        require(make_night_sign_layout(*office,GrowableBuildingUse::Office,GrowableBuildingDensity::High,
            1U,1.F,1.F,{100.F,true}).panels.empty(),"office must not receive automatic commercial signs");
        require(std::none_of(office->objects.begin(),office->objects.end(),[](const auto& object) {
            return object.name.find("rooftop sign")!=std::string::npos ||
                object.name.find("rooftop lettering")!=std::string::npos;
        }),"office must not generate an automatic rooftop sign");
    }
    for (const auto& object:bridge.objects) {
        // The whole centre of the opening stays clear at its mid-height,
        // including arrayed facade details and the less detailed body mesh.
        c_detail::P half{};
        for (unsigned axis=0;axis<3;++axis) {
            c_detail::P extent{};
            extent[axis]=object.dimensions[axis]*.5F;
            const auto rotated=c_detail::rotate(extent,object.rotation_degrees);
            for (unsigned i=0;i<3;++i) half[i]+=std::abs(rotated[i]);
        }
        for (unsigned y=0;y<object.array_count[1];++y) {
            const float level=object.position[1]+y*object.array_spacing[1];
            if (std::abs(level-123.F)>half[1]) continue;
            for (unsigned x=0;x<object.array_count[0];++x) {
                const float edge=object.position[0]+x*object.array_spacing[0];
                require(std::abs(edge)-half[0]>=8.F,"office opening is blocked at mid-height");
            }
        }
    }
}
void generated_checks() {
    budget_class_checks();
    EnvironmentGuard guard; set_environment("METROPLEX_BUILDING_SPECS_DIR","");
    std::vector<ValidationIssue> issues; const auto specs=load_builtin_specs(&issues);
    if (!issues.empty()) throw std::runtime_error(issues.front().path+": "+issues.front().message);
    require(specs.size()>=7U,"expected embedded specifications");
    rebuilt_tower_geometry_checks(specs);
    for (const auto& entry:specs) {
        std::vector<BuildingSpec> variants{entry};
        variants.insert(variants.end(),entry.resolved_variants.begin(),entry.resolved_variants.end());
        for (const auto& variant:variants) {
            SiteDiagnostics diagnostics;
            const auto doc=generate_building(variant,&diagnostics);
            if (variant.id=="off-high-jp-tower-compact-01") {
                const auto& body=variant.masses.at(1);
                float top=body.base;
                for (const auto& storey:body.storeys) top+=storey.count*storey.height;
                require(variant.lot_width==26.F && variant.lot_depth==26.F &&
                    top<=3.25F*std::min(body.width,body.depth),
                    "compact office tower is too slender for its 26 m site");
                check_bounds(doc);
            }
            if (!diagnostics.early_return && diagnostics.boundary==SiteBoundary::Hedge)
                require(diagnostics.fence,"resolved hedge has no boundary");
            require(doc.objects.size()<=(variant.tower_budget ? kTowerObjectLimit : kStandardObjectLimit),"built-in specification exceeds object budget");
            if (variant.id=="res-low-jp-wood-apt-01" || variant.id=="res-low-ka-steel-apt-01") {
                const auto tread=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                    return o.name.find("outer steel stair tread")!=std::string::npos;
                });
                require(tread!=doc.objects.end() && tread->position[1]+tread->dimensions[1]*.5F<=.331F,
                    "apartment stair must start at outdoor grade");
            }
        }
    }

    for (const std::string_view id:{"res-low-kawara-01","res-low-board-12","res-low-hip-03"}) {
        const auto it=std::find_if(specs.begin(),specs.end(),[&](const auto& item){return item.id==id;});
        require(it!=specs.end(),"life fixture missing");
        auto spec=*it; spec.site_life=SiteLife::Normal;
        const auto fitted=prepare_building_site(spec);
        const auto doc=generate_building(spec), again=generate_building(spec);
        auto none=spec; none.site_life=SiteLife::None;
        const auto baseline=generate_building(none);
        std::size_t old_index=0, props=0;
        std::vector<std::array<float,3>> shrubs;
        std::uint64_t instances=0;
        require(doc.objects.size()==again.objects.size() && doc.objects.size()<=512U,"fixture life budget or determinism failed");
        for (std::size_t i=0;i<doc.objects.size();++i) {
            const auto& o=doc.objects[i]; const auto& other=again.objects[i];
            require(o.name==other.name && o.position==other.position && o.dimensions==other.dimensions && o.rotation_degrees==other.rotation_degrees,"fixture life is not deterministic");
            instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
            if (o.name.find("C detail life ")==std::string::npos) {
                require(old_index<baseline.objects.size(),"life changed baseline objects");
                const auto& old=baseline.objects[old_index++];
                require(o.name==old.name && o.position==old.position && o.dimensions==old.dimensions,"life changed baseline objects");
                continue;
            }
            const bool pot=o.name.find("life flower pot")!=std::string::npos || o.name.find("life pot foliage")!=std::string::npos;
            const float front_wall=fitted.masses[0].z+fitted.masses[0].depth*.5F;
            const bool front_area=o.position[2]>=front_wall && o.position[2]<=spec.lot_depth*.5F;
            if (front_area && (o.name.find("life flower pot")!=std::string::npos || o.name.find("life umbrella stand")!=std::string::npos ||
                o.name.find("life bicycle frame")!=std::string::npos || o.name.find("life refuse bin")!=std::string::npos ||
                o.name.find("life laundry rail")!=std::string::npos || o.name.find("life gas cylinder")!=std::string::npos)) ++props;
            if (o.name.find("life shrub")!=std::string::npos && std::find(shrubs.begin(),shrubs.end(),o.position)==shrubs.end()) { shrubs.push_back(o.position); ++props; }
            const float angle=o.rotation_degrees[1]*3.14159265359F/180.F;
            const float hx=(std::abs(std::cos(angle))*o.dimensions[0]+std::abs(std::sin(angle))*o.dimensions[2])*.5F;
            const float hz=(std::abs(std::sin(angle))*o.dimensions[0]+std::abs(std::cos(angle))*o.dimensions[2])*.5F;
            require(std::abs(o.position[0])+hx<=spec.lot_width*.5F+.001F && std::abs(o.position[2])+hz<=spec.lot_depth*.5F+.001F,"fixture life crossed lot");
            const float door=fitted.masses[0].x+fitted.masses[0].width*.5F-1.175F;
            const float wall=fitted.masses[0].z+fitted.masses[0].depth*.5F;
            require(pot || o.position[0]+hx<=door-.5F+.001F || o.position[0]-hx>=door+.5F-.001F || o.position[2]+hz<=wall+.001F || o.position[2]-hz>=wall+1.5F-.001F,"fixture life blocks door face");
        }
        require(old_index==baseline.objects.size(),"life removed baseline objects");
        require(instances<=4096U,"fixture life instance budget exceeded");
        require(props>=3U,"fixture needs three life props");
    }

    auto root=std::filesystem::current_path();
    while (!root.empty() && !std::filesystem::exists(root/"assets_source/textures/buildings/textures.manifest")) {
        const auto parent=root.parent_path(); if(parent==root) break; root=parent;
    }
    TextureRegistry textures; std::string manifest_error;
    require(textures.load_manifest(root/"assets_source/textures/buildings/textures.manifest",&manifest_error),
        "building texture manifest cannot be loaded");
    for (std::uint32_t id=1310U; id<=1316U; ++id) {
        const auto found=std::find_if(textures.definitions().begin(),textures.definitions().end(),
            [id](const auto& texture) { return texture.id==id; });
        require(found!=textures.definitions().end() && std::filesystem::is_regular_file(found->source_path),
            "generated ground texture missing from manifest");
    }
    for(const auto& spec:specs) {
        auto a=generate_building(spec), b=generate_building(spec); std::string error;
        for(const auto& material:a.materials) if(!material.texture.empty()) {
            const auto found=std::find_if(textures.definitions().begin(),textures.definitions().end(),[&](const auto& texture) {
                return texture.id!=fallback_texture_id && (texture.name==material.texture ||
                    texture.source_path.filename().string()==material.texture || texture.source_path.stem().string()==material.texture);
            });
            if(found==textures.definitions().end() || !std::filesystem::is_regular_file(found->source_path))
                throw std::runtime_error(spec.id+": missing building texture "+material.texture);
        }
        require(validate(a,&error),"generated document is invalid");
        require(a.revision==0,"editable document revision must remain zero");
        require(a.appearances.size()==(spec.tower_palettes.empty() ? spec.variants : spec.tower_palettes.size()),
            "requested appearance variants are missing");
        auto changed=spec; ++changed.revision; ++changed.seed;
        require(generate_building(changed).id==a.id,"stable spec ID must not depend on seed or revision");
        try { check_bounds(a); } catch(const std::exception& e) { throw std::runtime_error(spec.id+": "+e.what()); }
        check_wall_attachments(prepare_building_site(spec),a);
        std::vector<std::byte> aa,bb;
        require(encode_runtime(a,{a.id,spec.revision},aa,&error) && encode_runtime(b,{b.id,spec.revision},bb,&error),"document encoding failed");
        require(aa==bb,"same specification produced different documents");
    }
    BuildingSpec edge; edge.id="edge"; edge.name="Edge"; edge.lot_width=8; edge.lot_depth=10; edge.frontage=8;
    MassSpec full; full.eave=0; StoreySpec edge_storey; edge_storey.window=WindowKind::SlidingGrille;
    full.storeys.push_back(edge_storey); edge.masses.push_back(full);
    const auto edge_doc=generate_building(edge); check_bounds(edge_doc);
    for(const auto roof:{RoofKind::Gable,RoofKind::Hip,RoofKind::Shed,RoofKind::Sawtooth,RoofKind::Mansard,RoofKind::Butterfly}) {
        auto snug=edge; snug.masses[0].roof=roof; snug.masses[0].roof_material=RoofMaterial::FoldedMetal;
        check_bounds(generate_building(snug));
    }
    edge.lot_width=2; edge.frontage=2; edge.masses[0].width=2; edge.masses[0].depth=5;
    edge.masses[0].storeys[0].window_width=1.5F;
    for(const auto ground:{GroundFloorKind::Residential,GroundFloorKind::Shop,GroundFloorKind::ShopHouse,GroundFloorKind::Lobby,GroundFloorKind::Pilotis,GroundFloorKind::Loading}) {
        edge.ground=ground; check_bounds(generate_building(edge));
    }
    set_environment("METROPLEX_BUILDING_SPECS_DIR",__FILE__);
    std::vector<ValidationIssue> bad_dir_issues;
    require(load_builtin_specs(&bad_dir_issues).empty() && !bad_dir_issues.empty(),"invalid override directory must report an issue and must not fall back");
    set_environment("METROPLEX_BUILDING_SPECS_DIR","");
    set_environment("METROPLEX_GENERATED_BUILDINGS","off"); GrowableBuildingCatalog old; old.reset_to_builtins();
    set_environment("METROPLEX_GENERATED_BUILDINGS","mix"); GrowableBuildingCatalog mixed; mixed.reset_to_builtins();
    set_environment("METROPLEX_GENERATED_BUILDINGS","only"); GrowableBuildingCatalog current; current.reset_to_builtins();
    for (const auto& previous : old.assets()) {
        if (!previous.document.growable.enabled) continue;
        require(current.resolve(previous.revision)!=nullptr,"legacy growable must resolve for saved cities");
        require(std::none_of(current.assets().begin(),current.assets().end(),
            [&](const auto& entry) { return entry.revision==previous.revision; }),
            "legacy growable must stay out of the active catalog");
    }
    for (const auto& archived : load_archived_specs()) {
        const auto check_revision = [&](const BuildingSpec& spec) {
            const auto archived_document = generate_building(spec);
            const AssetRevision revision{archived_document.id, spec.revision};
            require(old.resolve(revision) && mixed.resolve(revision) && current.resolve(revision),
                "saved procedural building revision must resolve in every catalog mode");
            require(std::none_of(current.assets().begin(), current.assets().end(),
                [&](const auto& entry) { return entry.revision == revision; }),
                "archived procedural building must be excluded from selection");
            const auto latest = std::find_if(current.assets().begin(), current.assets().end(),
                [&](const auto& entry) { return entry.revision.id == revision.id; });
            require(latest != current.assets().end() && latest->revision.revision > revision.revision,
                "current procedural building must have a newer revision with the same identity");
            const auto silhouette_part = spec.id=="off-high-jp-tower-compact-01"
                ? std::string_view{"rear shed roof"}
                : spec.id=="res-high-jp-tower-ref-01" ? std::string_view{"C roof parapet"}
                : std::string_view{"tower rooftop core"};
            if (spec.id.find("jp-tower")!=std::string::npos)
                require(std::any_of(latest->document.objects.begin(), latest->document.objects.end(),
                    [&](const auto& object) {
                        return object.name.starts_with("[lod:body]") &&
                            object.name.find(silhouette_part)!=std::string::npos;
                    }),"distant tower must retain its roof silhouette");
        };
        check_revision(archived);
        for (const auto& variant : archived.resolved_variants) check_revision(variant);
    }
    const auto mk2=std::find_if(specs.begin(),specs.end(),
        [](const auto& spec) { return spec.id=="res-high-jp-tower-mk2-01"; });
    require(mk2!=specs.end(),"MK2 tower missing");
    const auto tower=generate_building(*mk2);
    require(tower.appearances.size()==4U && tower.appearances.front().id=="ivory-bronze" &&
        tower.appearances.front().weight==5.F && tower.appearances.back().weight==1.F,
        "MK2 appearance order or weights changed");
    const auto former=current.resolve({tower.id,1U});
    require(former && former->appearances.empty(),"MK2 revision 1 must preserve the original finish");
    const auto find_slot=[&](std::string_view name) {
        const auto it=std::find_if(tower.materials.begin(),tower.materials.end(),
            [&](const auto& material) { return material.name==name; });
        require(it!=tower.materials.end(),"expected MK2 material is missing");
        return static_cast<std::size_t>(it-tower.materials.begin());
    };
    const auto wall=find_slot("[pg:trim] tower frame"), glass=find_slot("[pg:window-glass] tower glazing");
    const auto lobby=find_slot("[pg:shop-glass] recessed lobby clear glazing");
    require(tower.materials[lobby].base_color==former->materials[lobby].base_color &&
        tower.materials[lobby].reflectivity==former->materials[lobby].reflectivity,
        "MK2 lobby glass must keep its clear material");
    std::vector<std::string> seen;
    for (std::uint64_t seed=0; seed<128U; ++seed) {
        const auto* chosen=select_asset_appearance(tower,seed);
        require(chosen && select_asset_appearance(tower,seed)==chosen,"MK2 appearance must be site-stable");
        if (std::find(seen.begin(),seen.end(),chosen->id)!=seen.end()) continue;
        seen.push_back(chosen->id);
        const auto resolved=resolve_asset_appearance(tower,seed);
        require(resolved.document.objects.size()==tower.objects.size() &&
            resolved.document.materials[glass].texture==tower.materials[glass].texture &&
            resolved.document.materials[glass].reflectivity>former->materials[glass].reflectivity &&
            resolved.document.materials[lobby].base_color==tower.materials[lobby].base_color &&
            resolved.document.materials[lobby].reflectivity==tower.materials[lobby].reflectivity,
            "MK2 palettes must preserve geometry, interior mapping and lobby glass");
        require((resolved.document.materials[wall].base_color==tower.materials[wall].base_color)==
            (chosen->id=="ivory-bronze"),"MK2 facade colors must distinguish each alternate");
    }
    require(seen.size()==tower.appearances.size(),"all four MK2 palettes must be selectable");
    for(const auto& item:old.assets()) {
        for(std::uint64_t revision=1;revision<=item.revision.revision;++revision) {
            const AssetRevision reference{item.revision.id,revision};
            if(old.resolve(reference)) require(current.resolve(reference)!=nullptr,"only mode lost an existing historical revision");
        }
    }
    bool checked=false;
    for(const auto& spec:specs) {
        const auto generated=generate_building(spec); const auto& g=generated.growable;
        const auto previous=std::find_if(old.assets().begin(),old.assets().end(),[&](const auto& item){
            const auto& v=item.document.growable; return v.enabled && v.use==g.use && v.density==g.density && v.level==g.level;
        });
        if(previous==old.assets().end()) continue;
        require(mixed.resolve(previous->revision)!=nullptr && std::any_of(mixed.assets().begin(),mixed.assets().end(),[&](const auto& item){return item.revision==previous->revision;}),"mix mode must keep old revisions selectable");
        require(std::any_of(mixed.assets().begin(),mixed.assets().end(),[&](const auto& item){return item.revision.id==generated.id && item.revision.revision==spec.revision;}),"mix mode must contain generated revision");
        require(current.resolve(previous->revision)!=nullptr,"only mode must resolve previous built-in revision");
        require(std::none_of(current.assets().begin(),current.assets().end(),[&](const auto& item){return item.revision==previous->revision;}),"only mode must not select old revision");
        checked=true;
    }
    require(checked,"no shared catalog cell available for compatibility test");
}
}
int main() {
    try { gable_geometry_checks(); parser_checks(); apartment_extension_checks(); balcony_side_geometry_checks(); builder_checks(); presentation_storey_checks(); facade_checks(); apartment_access_checks(); vocabulary_checks(); extended_spec_checks(); service_entrance_checks(); house_side_parking_checks(); site_checks(); shape_variant_checks(); archetype_checks(); generated_checks(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
