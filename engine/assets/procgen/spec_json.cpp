#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/procgen/signs_kit.h"
#include "engine/assets/json_value.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <map>
#include <limits>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace metroplex::assets::procgen {
namespace {
using json::JsonValue;
using json::JsonParser;

const JsonValue* field(const JsonValue::Object& object, std::string_view key) {
    const auto it = std::find_if(object.begin(), object.end(), [&](const auto& p) { return p.first == key; });
    return it == object.end() ? nullptr : &it->second;
}
struct ArchetypeEntry { const char* id; const char* text; };
constexpr ArchetypeEntry archetypes[] = {
#include "procgen_archetypes.inc"
    {nullptr, nullptr}
};
using Origins = std::map<std::string, std::string>;
void merge_json(JsonValue& destination, const JsonValue& source, const std::string& path,
                const std::string& origin, Origins& origins) {
    auto* target = std::get_if<JsonValue::Object>(&destination.value);
    const auto* incoming = source.object();
    // Width expressions are values, not partial objects.
    const bool expression = incoming && (field(*incoming,"any") || field(*incoming,"min") || field(*incoming,"max") || field(*incoming,"chance"));
    const bool target_expression = target && (field(*target,"any") || field(*target,"min") || field(*target,"max") || field(*target,"chance"));
    if(target && incoming && !expression && !target_expression) {
        for(const auto& [key, value] : *incoming) {
            if(key=="extends") continue;
            auto it=std::find_if(target->begin(),target->end(),[&](const auto& item){return item.first==key;});
            if(it==target->end()) { target->emplace_back(key,JsonValue{}); it=std::prev(target->end()); }
            merge_json(it->second,value,path+"."+key,origin,origins);
        }
    } else {
        destination=source;
        for(auto it=origins.begin();it!=origins.end();) {
            if(it->first==path || (it->first.size()>path.size() && it->first.compare(0,path.size(),path)==0 && (it->first[path.size()]=='.' || it->first[path.size()]=='['))) it=origins.erase(it); else ++it;
        }
        origins[path]=origin;
    }
}
std::filesystem::path archetype_override() {
#ifdef _MSC_VER
    wchar_t* value=nullptr; std::size_t count=0;
    if(_wdupenv_s(&value,&count,L"METROPLEX_BUILDING_SPECS_DIR")!=0 || !value) return {};
    std::filesystem::path dir(value); std::free(value); return dir.parent_path()/"archetypes";
#else
    const char* value=std::getenv("METROPLEX_BUILDING_SPECS_DIR");
    return value && *value ? std::filesystem::path(value).parent_path()/"archetypes" : std::filesystem::path{};
#endif
}
bool resolve_inheritance(const JsonValue& input, JsonValue& output, Origins& origins,
                         std::vector<std::string>& stack, std::vector<ValidationIssue>& issues,
                         const std::string& origin) {
    const auto* object=input.object();
    if(!object) { issues.push_back({"$",origin+": expected an object"}); return false; }
    output.value=JsonValue::Object{};
    if(const auto* parent=field(*object,"extends")) {
        std::vector<std::string> names;
        if(const auto* name=parent->string()) names.push_back(*name);
        else if(const auto* array=parent->array()) {
            for(const auto& item:*array) { if(!item.string()) { issues.push_back({"$.extends",origin+": expected archetype id strings"}); return false; } names.push_back(*item.string()); }
        } else { issues.push_back({"$.extends",origin+": expected a string or array"}); return false; }
        for(const auto& name:names) {
            if(name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=std::string::npos) { issues.push_back({"$.extends",origin+": invalid archetype id: "+name}); return false; }
            if(std::find(stack.begin(),stack.end(),name)!=stack.end()) { issues.push_back({"$.extends",origin+": archetype cycle at "+name}); return false; }
            std::string text; const auto dir=archetype_override();
            if(!dir.empty()) {
                std::error_code ec; const auto path=dir/(name+".json"); const auto size=std::filesystem::file_size(path,ec);
                if(!ec && size<=json::maximum_json_bytes) { std::ifstream file(path,std::ios::binary); if(file) text.assign(std::istreambuf_iterator<char>(file),{}); }
            } else for(const auto& entry:archetypes) { if(!entry.id) break; if(name==entry.id) { text=entry.text; break; } }
            if(text.empty()) { issues.push_back({"$.extends",origin+": cannot read archetype "+name}); return false; }
            JsonValue parent_json; std::string error; JsonParser parser(text);
            if(!parser.parse(parent_json,&error)) { issues.push_back({"$.extends","archetype "+name+": "+error}); return false; }
            stack.push_back(name); JsonValue resolved; Origins parent_origins;
            if(!resolve_inheritance(parent_json,resolved,parent_origins,stack,issues,"archetype "+name)) return false;
            stack.pop_back();
            // Preserve the true origin of fields inherited through another archetype.
            merge_json(output,resolved,"$","archetype "+name,origins);
            for(const auto& [path,source]:parent_origins) origins[path]=source;
        }
    }
    merge_json(output,input,"$",origin,origins); return true;
}
void annotate_origins(std::vector<ValidationIssue>& issues, std::size_t first, const Origins& origins) {
    for(std::size_t i=first;i<issues.size();++i) {
        const auto& path=issues[i].path; const std::string* source=nullptr; std::size_t length=0;
        for(const auto& [key,value]:origins) if(key.size()>=length && path.compare(0,key.size(),key)==0 && (path.size()==key.size() || path[key.size()]=='.' || path[key.size()]=='[')) { source=&value; length=key.size(); }
        if(source && source->starts_with("archetype ")) issues[i].message+=" (from "+*source+", field "+path+")";
    }
}
struct Reader {
    std::vector<ValidationIssue>& issues;
    void error(const std::string& path, const std::string& message) { issues.push_back({path, message}); }
    const JsonValue::Object* object(const JsonValue& value, const std::string& path) {
        const auto* p = value.object();
        if (!p) error(path, "expected an object");
        return p;
    }
    void keys(const JsonValue::Object& obj, const std::string& path,
        std::initializer_list<std::string_view> allowed) {
        for (const auto& [key, value] : obj) {
            (void)value;
            if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
                error(path + "." + key, "unknown key; remove it or check its spelling");
        }
    }
    void string(const JsonValue::Object& obj, const char* key, const std::string& path,
        std::string& out, bool required = false) {
        const auto* v = field(obj, key);
        if (!v) { if (required) error(path + "." + key, "required string is missing"); return; }
        if (const auto* s = v->string()) out = *s;
        else error(path + "." + key, "expected a string");
    }
    void number(const JsonValue::Object& obj, const char* key, const std::string& path, float& out) {
        const auto* v = field(obj, key); if (!v) return;
        const auto* n = v->number();
        if (!n || std::abs(*n) > std::numeric_limits<float>::max())
            error(path + "." + key, "expected a finite number");
        else out = static_cast<float>(*n);
    }
    template<class T> void integer(const JsonValue::Object& obj, const char* key, const std::string& path, T& out) {
        const auto* v = field(obj, key); if (!v) return;
        const auto* n = v->number();
        std::uint64_t exact = 0;
        const auto& token = v->number_token;
        const auto result = std::from_chars(token.data(), token.data() + token.size(), exact);
        if (n && !token.empty() && result.ec == std::errc{} && result.ptr == token.data() + token.size() &&
            exact <= static_cast<std::uint64_t>(std::numeric_limits<T>::max())) {
            out = static_cast<T>(exact);
        } else if (n && *n >= 0 && *n <= 9007199254740991.0 && std::floor(*n) == *n &&
            *n <= static_cast<double>(std::numeric_limits<T>::max())) {
            out = static_cast<T>(*n);
        } else error(path + "." + key, "expected a non-negative integer in range");
    }
    void boolean(const JsonValue::Object& obj, const char* key, const std::string& path, bool& out) {
        const auto* v = field(obj, key); if (!v) return;
        const auto* b = std::get_if<bool>(&v->value);
        if (!b) error(path + "." + key, "expected true or false"); else out = *b;
    }
    template<class E> void enumeration(const JsonValue::Object& obj, const char* key,
        const std::string& path, E& out, std::initializer_list<std::pair<std::string_view,E>> options) {
        const auto* v = field(obj, key); if (!v) return;
        const auto* s = v->string();
        if (s) for (const auto& [name, value] : options) if (*s == name) { out = value; return; }
        std::string message = "expected one of: ";
        for (const auto& [name, value] : options) { (void)value; if (message.back() != ' ') message += ", "; message += name; }
        error(path + "." + key, message);
    }
};

void read_storey(Reader& r, const JsonValue& value, const std::string& path, StoreySpec& s) {
    const auto* o = r.object(value, path); if (!o) return;
    r.keys(*o,path,{"count","height","finish","color","window","window_width","window_height","sill","balcony","balcony_depth","balcony_rear","opposite_balcony","cornice","pilasters","emphasized_mullions","side_tall_windows","gallery_solid","highside_ribbon","gallery_front","gallery_pillar_spacing","gallery_pillar_width","gallery_pillar_color","gallery_guard_color","rail_frame_color","window_sill_rail","siding_seams","window_sill_wall","window_frame","window_surround","window_grille","window_shutter","window_header","divider_color","divider_pitch","divider_height","balcony_side","standing_seam_width","balcony_boxes","guard_material","spandrel_color","tenant_window_text","tenant_projecting_text","tenant_style","tower_facade","tower_balcony","tower_balcony_long_faces","slab_color","guard_color","fin_spacing","spandrel_every"});
    r.boolean(*o,"balcony_rear",path,s.balcony_rear);
    r.boolean(*o,"opposite_balcony",path,s.opposite_balcony);
    r.integer(*o,"count",path,s.count); r.number(*o,"height",path,s.height);
    r.enumeration(*o,"finish",path,s.finish,{{"mortar",WallFinish::Mortar},{"sprayed-plaster",WallFinish::SprayedPlaster},{"fibre-siding",WallFinish::FibreSiding},{"metal-siding",WallFinish::MetalSiding},{"board",WallFinish::Board},{"ceramic-tile",WallFinish::CeramicTile},{"brick",WallFinish::Brick},{"exposed-concrete",WallFinish::ExposedConcrete},{"precast",WallFinish::Precast},{"curtain",WallFinish::Curtain},{"standing-seam",WallFinish::StandingSeam},{"cedar",WallFinish::Cedar}});
    r.string(*o,"color",path,s.color);
    r.enumeration(*o,"window",path,s.window,{{"sliding",WindowKind::Sliding},{"sliding-grille",WindowKind::SlidingGrille},{"fixed",WindowKind::Fixed},{"ribbon",WindowKind::Ribbon},{"tall",WindowKind::Tall},{"small",WindowKind::Small},{"louvre",WindowKind::Louvre}});
    r.number(*o,"window_width",path,s.window_width); r.number(*o,"window_height",path,s.window_height); r.number(*o,"sill",path,s.sill);
    const auto read_window_option=[&](const char* key, bool& enabled, std::initializer_list<std::string_view> keys, auto read) {
        if(const auto* v=field(*o,key)) if(const auto* obj=r.object(*v,path+"."+key)) {
            enabled=true; const auto p=path+"."+key; r.keys(*obj,p,keys); read(*obj,p);
        }
    };
    read_window_option("window_frame",s.window_frame,{"width","color","depth"},[&](const auto& a,const auto& p){r.number(a,"width",p,s.frame_width); r.string(a,"color",p,s.frame_color); r.number(a,"depth",p,s.frame_depth);});
    read_window_option("window_sill_wall",s.window_sill_wall,{"width_extra","depth","color"},[&](const auto& a,const auto& p){r.number(a,"width_extra",p,s.sill_wall_width_extra); r.number(a,"depth",p,s.sill_wall_depth); r.string(a,"color",p,s.sill_wall_color);});
    read_window_option("window_surround",s.window_surround,{"width","color"},[&](const auto& a,const auto& p){r.number(a,"width",p,s.surround_width); r.string(a,"color",p,s.surround_color);});
    read_window_option("window_grille",s.window_grille,{"kind","spacing","color","width"},[&](const auto& a,const auto& p){r.string(a,"kind",p,s.grille_kind); r.number(a,"spacing",p,s.grille_spacing); r.string(a,"color",p,s.grille_color); r.number(a,"width",p,s.grille_width);});
    read_window_option("window_shutter",s.window_shutter,{"kind","color","open"},[&](const auto& a,const auto& p){r.string(a,"kind",p,s.shutter_kind); r.string(a,"color",p,s.shutter_color); r.number(a,"open",p,s.shutter_open);});
    read_window_option("window_header",s.window_header,{"depth","color"},[&](const auto& a,const auto& p){r.number(a,"depth",p,s.header_depth); r.string(a,"color",p,s.header_color);});
    r.enumeration(*o,"balcony",path,s.balcony,{{"none",BalconyKind::None},{"railing",BalconyKind::Railing},{"solid-parapet",BalconyKind::SolidParapet},{"perforated-panel",BalconyKind::PerforatedPanel},{"continuous",BalconyKind::Continuous}});
    r.boolean(*o,"tower_facade",path,s.tower_facade); r.boolean(*o,"tower_balcony",path,s.tower_balcony);
    r.boolean(*o,"tower_balcony_long_faces",path,s.tower_balcony_long_faces);
    r.string(*o,"slab_color",path,s.slab_color); r.string(*o,"guard_color",path,s.guard_color);
    r.number(*o,"fin_spacing",path,s.fin_spacing); r.integer(*o,"spandrel_every",path,s.spandrel_every);
    r.number(*o,"balcony_depth",path,s.balcony_depth); r.boolean(*o,"cornice",path,s.cornice);
    r.boolean(*o,"pilasters",path,s.pilasters); r.boolean(*o,"emphasized_mullions",path,s.emphasized_mullions);
    r.boolean(*o,"side_tall_windows",path,s.side_tall_windows); r.boolean(*o,"gallery_solid",path,s.gallery_solid);
    r.boolean(*o,"gallery_front",path,s.gallery_front); r.boolean(*o,"window_sill_rail",path,s.window_sill_rail); r.boolean(*o,"siding_seams",path,s.siding_seams);
    r.string(*o,"rail_frame_color",path,s.rail_frame_color);
    r.string(*o,"gallery_pillar_color",path,s.gallery_pillar_color); r.string(*o,"gallery_guard_color",path,s.gallery_guard_color);
    r.string(*o,"divider_color",path,s.divider_color); r.number(*o,"divider_pitch",path,s.divider_pitch); r.number(*o,"standing_seam_width",path,s.standing_seam_width);
    r.number(*o,"gallery_pillar_spacing",path,s.gallery_pillar_spacing); r.number(*o,"gallery_pillar_width",path,s.gallery_pillar_width);
    r.number(*o,"divider_height",path,s.divider_height);
    if (const auto* v=field(*o,"balcony_side")) {
        if (const auto* side=r.object(*v,path+".balcony_side")) {
            r.keys(*side,path+".balcony_side",{"kind","height","color"});
            r.string(*side,"kind",path+".balcony_side",s.balcony_side_kind);
            r.number(*side,"height",path+".balcony_side",s.balcony_side_height);
            r.string(*side,"color",path+".balcony_side",s.balcony_side_color);
        }
    }
    if (const auto* v=field(*o,"balcony_boxes")) {
        if (const auto* box=r.object(*v,path+".balcony_boxes")) {
            s.balcony_boxes=true;
            std::string slab="individual"; r.string(*box,"slab",path+".balcony_boxes",slab);
            if (slab!="individual" && slab!="none") r.error(path+".balcony_boxes.slab","expected individual or none");
            s.box_slab=slab!="none";
            r.keys(*box,path+".balcony_boxes",{"pitch","width","depth","ac_units","laundry_pole","divider_color","slab","rail_kind"});
            r.number(*box,"pitch",path+".balcony_boxes",s.box_pitch);
            r.number(*box,"width",path+".balcony_boxes",s.box_width);
            r.number(*box,"depth",path+".balcony_boxes",s.box_depth);
            r.number(*box,"ac_units",path+".balcony_boxes",s.box_ac_probability); r.number(*box,"laundry_pole",path+".balcony_boxes",s.box_laundry_probability);
            r.string(*box,"divider_color",path+".balcony_boxes",s.box_divider_color);
            r.string(*box,"rail_kind",path+".balcony_boxes",s.box_rail_kind);
        }
    }
    r.boolean(*o,"highside_ribbon",path,s.highside_ribbon); r.string(*o,"spandrel_color",path,s.spandrel_color);
    r.string(*o,"tenant_window_text",path,s.tenant_window_text); r.string(*o,"tenant_projecting_text",path,s.tenant_projecting_text); r.string(*o,"tenant_style",path,s.tenant_style);
    r.enumeration(*o,"guard_material",path,s.guard_material,{{"default",GuardMaterial::Default},{"glass",GuardMaterial::Glass},{"perforated",GuardMaterial::Perforated},{"lattice",GuardMaterial::Lattice},{"solid",GuardMaterial::Solid}});
}
void read_tower_textures(Reader& r,const JsonValue& value,const std::string& path,TowerTextures& t) {
    const auto* o=r.object(value,path); if(!o) return;
    r.keys(*o,path,{"wall","slab","spandrel","balcony_floor","balcony_ceiling","louver","interior","podium"});
    const auto read=[&](const char* key,TowerTexture& v) {
        const auto* item=field(*o,key); if(!item) return; const auto p=path+"."+key;
        const auto* obj=r.object(*item,p); if(!obj) return;
        r.keys(*obj,p,{"id","tint","scale_m"}); r.string(*obj,"id",p,v.id,true); if(v.id.empty()) r.error(p+".id","texture id must be nonempty");
        r.string(*obj,"tint",p,v.tint); r.number(*obj,"scale_m",p,v.scale_m);
    };
    read("wall",t.wall); read("slab",t.slab); read("spandrel",t.spandrel); read("balcony_floor",t.balcony_floor);
    read("balcony_ceiling",t.balcony_ceiling); read("louver",t.louver); read("interior",t.interior); read("podium",t.podium);
}
void read_mass(Reader& r, const JsonValue& value, const std::string& path, MassSpec& m) {
    const auto* o = r.object(value,path); if (!o) return;
    r.keys(*o,path,{"width","depth","x","z","base","storeys","roof","roof_material","roof_pitch_deg","roof_ridge","roof_edge_band","wall_sign","eave","eave_gable","span","podium_finish","podium_color","podium_storeys","crown","corner_cut","corner_windows","terrace_rail","loading_entrances","gallery_units","gallery_stairs","apartment_entries","windowless_sides","tower_textures","front_recess","roof_follow_footprint","terrace_planters","service_side","soffit"});
    if(const auto* v=field(*o,"tower_textures")) read_tower_textures(r,*v,path+".tower_textures",m.tower_textures);
    r.number(*o,"width",path,m.width); r.number(*o,"depth",path,m.depth); r.number(*o,"x",path,m.x); r.number(*o,"z",path,m.z); r.number(*o,"base",path,m.base);
    r.enumeration(*o,"roof",path,m.roof,{{"gable",RoofKind::Gable},{"hip",RoofKind::Hip},{"shed",RoofKind::Shed},{"flat",RoofKind::Flat},{"flat-parapet",RoofKind::FlatParapet},{"sawtooth",RoofKind::Sawtooth},{"mansard",RoofKind::Mansard},{"butterfly",RoofKind::Butterfly},{"rear-shed",RoofKind::RearShed}});
    r.enumeration(*o,"roof_material",path,m.roof_material,{{"kawara",RoofMaterial::Kawara},{"slate",RoofMaterial::Slate},{"folded-metal",RoofMaterial::FoldedMetal},{"corrugated",RoofMaterial::Corrugated},{"membrane",RoofMaterial::Membrane},{"metal-dark",RoofMaterial::MetalDark}});
    if (field(*o,"eave_gable")) { float overhang=0.F; r.number(*o,"eave_gable",path,overhang); m.eave_gable=overhang; }
    r.number(*o,"roof_pitch_deg",path,m.roof_pitch_deg); r.number(*o,"eave",path,m.eave); r.number(*o,"span",path,m.span);
    r.string(*o,"roof_ridge",path,m.roof_ridge);
    if(const auto* v=field(*o,"roof_edge_band")) if(const auto* a=r.object(*v,path+".roof_edge_band")) { r.keys(*a,path+".roof_edge_band",{"color","depth"}); r.string(*a,"color",path+".roof_edge_band",m.roof_edge_color,true); r.number(*a,"depth",path+".roof_edge_band",m.roof_edge_depth); }
    if(const auto* v=field(*o,"wall_sign")) if(const auto* a=r.object(*v,path+".wall_sign")) { r.keys(*a,path+".wall_sign",{"side","width","height","color"}); r.string(*a,"side",path+".wall_sign",m.wall_sign_side,true); r.number(*a,"width",path+".wall_sign",m.wall_sign_width); r.number(*a,"height",path+".wall_sign",m.wall_sign_height); r.string(*a,"color",path+".wall_sign",m.wall_sign_color,true); }
    if (field(*o,"podium_finish")) {
        WallFinish finish=WallFinish::Mortar;
        r.enumeration(*o,"podium_finish",path,finish,{{"mortar",WallFinish::Mortar},{"sprayed-plaster",WallFinish::SprayedPlaster},{"fibre-siding",WallFinish::FibreSiding},{"metal-siding",WallFinish::MetalSiding},{"board",WallFinish::Board},{"ceramic-tile",WallFinish::CeramicTile},{"brick",WallFinish::Brick},{"exposed-concrete",WallFinish::ExposedConcrete},{"precast",WallFinish::Precast},{"curtain",WallFinish::Curtain},{"standing-seam",WallFinish::StandingSeam},{"cedar",WallFinish::Cedar}});
        m.podium_finish=finish;
    }
    r.string(*o,"podium_color",path,m.podium_color); r.integer(*o,"podium_storeys",path,m.podium_storeys);
    r.enumeration(*o,"crown",path,m.crown,{{"default",CrownKind::Default},{"parapet",CrownKind::Parapet},{"louvres",CrownKind::Louvres},{"penthouse",CrownKind::Penthouse}});
    r.number(*o,"corner_cut",path,m.corner_cut); r.boolean(*o,"corner_windows",path,m.corner_windows); r.boolean(*o,"terrace_rail",path,m.terrace_rail);
    r.boolean(*o,"roof_follow_footprint",path,m.roof_follow_footprint);
    r.boolean(*o,"terrace_planters",path,m.terrace_planters);
    r.boolean(*o,"soffit",path,m.soffit);
    if (field(*o,"service_side")) {
        int side=3;
        r.enumeration(*o,"service_side",path,side,{{"left",2},{"right",3}});
        m.service_side=side;
    }
    if (const auto* v=field(*o,"front_recess")) if (const auto* recess=r.object(*v,path+".front_recess")) {
        const auto p=path+".front_recess";
        r.keys(*recess,p,{"width","depth"});
        auto& profile=m.front_recess.emplace();
        r.number(*recess,"width",p,profile.width);
        r.number(*recess,"depth",p,profile.depth);
    }
    r.integer(*o,"gallery_units",path,m.gallery_units);
    r.enumeration(*o,"gallery_stairs",path,m.gallery_stairs,{{"left",std::uint8_t{1}},{"right",std::uint8_t{2}},{"both",std::uint8_t{3}}});
    if (const auto* sides=field(*o,"windowless_sides")) {
        const auto p=path+".windowless_sides";
        constexpr std::array<std::string_view,4> names{"front","back","left","right"};
        if (const auto* list=sides->array()) {
            for (const auto& face:*list) {
                const auto* name=face.string();
                const auto it=name?std::find(names.begin(),names.end(),*name):names.end();
                if (it==names.end()) r.error(p,"use front, back, left or right");
                else m.windowless_sides|=static_cast<std::uint8_t>(1U<<(it-names.begin()));
            }
        } else r.error(p,"expected an array");
    }
    if (const auto* entry_list=field(*o,"apartment_entries")) {
        const auto p=path+".apartment_entries";
        if (const auto* entries=entry_list->array()) {
            m.apartment_entries.emplace();
            for (const auto& entry_value:*entries) if (const auto* item=r.object(entry_value,p)) {
                auto& entry=m.apartment_entries->emplace_back();
                r.keys(*item,p,{"x","width","rear"});
                r.number(*item,"x",p,entry.x);
                r.number(*item,"width",p,entry.width);
                r.boolean(*item,"rear",p,entry.rear);
            }
        } else r.error(p,"expected an array");
    }
    if (const auto* v=field(*o,"loading_entrances")) {
        if (const auto* a=v->array()) for (std::size_t i=0;i<a->size();++i) {
            const auto p=path+".loading_entrances["+std::to_string(i)+"]";
            const auto* item=r.object((*a)[i],p); if(!item) continue;
            m.loading_entrances.emplace_back(); auto& entry=m.loading_entrances.back();
            r.keys(*item,p,{"side","position","count","width","height","personnel"});
            r.enumeration(*item,"side",p,entry.side,{{"front",std::uint8_t{0}},{"back",std::uint8_t{1}},{"left",std::uint8_t{2}},{"right",std::uint8_t{3}}});
            r.number(*item,"position",p,entry.position); r.integer(*item,"count",p,entry.count); r.number(*item,"width",p,entry.width);
            if (field(*item,"height")) r.number(*item,"height",p,entry.height.emplace());
            r.boolean(*item,"personnel",p,entry.personnel);
        } else r.error(path+".loading_entrances","expected an array");
    }
    const auto* v=field(*o,"storeys");
    if (!v) { r.error(path+".storeys","required array is missing"); return; }
    const auto* a=v->array(); if (!a) { r.error(path+".storeys","expected an array"); return; }
    for (std::size_t i=0;i<a->size();++i) { m.storeys.emplace_back(); read_storey(r,(*a)[i],path+".storeys["+std::to_string(i)+"]",m.storeys.back()); }
}
void read_storefront(Reader& r, const JsonValue& value, const std::string& path, StorefrontSpec& s) {
    const auto* o=r.object(value,path); if (!o) return;
    r.keys(*o,path,{"type","bays","signs"}); r.string(*o,"type",path,s.type); r.integer(*o,"bays",path,s.bays);
    if (const auto* v=field(*o,"signs")) {
        const auto* a=v->array(); if (!a) { r.error(path+".signs","expected an array"); return; }
        for (std::size_t i=0;i<a->size();++i) {
            const auto p=path+".signs["+std::to_string(i)+"]"; const auto* item=r.object((*a)[i],p); if (!item) continue;
            s.signs.emplace_back(); auto& sign=s.signs.back(); r.keys(*item,p,{"kind","text","style","roof_mass"});
            r.enumeration(*item,"kind",p,sign.kind,{{"none",SignKind::None},{"fascia",SignKind::Fascia},{"projecting",SignKind::Projecting},{"rooftop",SignKind::Rooftop},{"noren",SignKind::Noren},{"awning",SignKind::Awning},{"standing",SignKind::Standing},{"enamel",SignKind::Enamel},{"wall-lettering",SignKind::WallLettering},{"lit-box",SignKind::LitBox}});
            r.string(*item,"text",p,sign.text); r.string(*item,"style",p,sign.style);
            if(field(*item,"roof_mass")) { std::uint8_t mass=0; r.integer(*item,"roof_mass",p,mass); sign.roof_mass=mass; }
        }
    }
}
void read_attachments(Reader& r,const JsonValue& value,const std::string& path,AttachmentSpec& a) {
    const auto* o=r.object(value,path); if (!o) return;
    r.keys(*o,path,{"ac_units","water_heaters","meters","downpipes","laundry_poles","rooftop_tank","rooftop_cooling","ducts","ladder","antenna","satellite_dish","planters","bicycle","vending_machine","loading_shutters","garden_trees","truck_yard","external_stair","tank","silo","cooling_tower","pipe_rack","garden_shed","bicycle_shelter","entrance_canopy","entrance_arch","porch_column","house_details","outer_stair","water_tanks","perforated_screen","roof_sign_box","roof_fence"});
    a.auto_ac_units=!field(*o,"ac_units"); a.auto_water_heaters=!field(*o,"water_heaters"); a.auto_meters=!field(*o,"meters");
    r.integer(*o,"ac_units",path,a.ac_units); r.integer(*o,"water_heaters",path,a.water_heaters); r.integer(*o,"meters",path,a.meters); r.integer(*o,"downpipes",path,a.downpipes);
    r.integer(*o,"water_tanks",path,a.water_tanks); r.boolean(*o,"perforated_screen",path,a.perforated_screen); r.boolean(*o,"roof_sign_box",path,a.roof_sign_box);
    if (const auto* v=field(*o,"roof_fence")) if (const auto* fence=r.object(*v,path+".roof_fence")) {
        r.keys(*fence,path+".roof_fence",{"kind","height"});
        a.roof_fence_kind="mesh"; r.string(*fence,"kind",path+".roof_fence",a.roof_fence_kind);
        r.number(*fence,"height",path+".roof_fence",a.roof_fence_height);
    }
    if (const auto* v=field(*o,"outer_stair")) if (const auto* stair=r.object(*v,path+".outer_stair")) {
        a.outer_stair.emplace(); auto& st=*a.outer_stair;
        r.keys(*stair,path+".outer_stair",{"side","width","floors","material","rail_height"});
        std::string side="left", material="steel";
        r.string(*stair,"side",path+".outer_stair",side); r.string(*stair,"material",path+".outer_stair",material);
        if (side=="front") st.side=0; else if (side=="back") st.side=1; else if (side=="left") st.side=2; else if (side=="right") st.side=3; else r.error(path+".outer_stair.side","expected front, back, left or right");
        if (material!="steel") r.error(path+".outer_stair.material","expected steel");
        r.number(*stair,"width",path+".outer_stair",st.width); r.number(*stair,"rail_height",path+".outer_stair",st.rail_height); r.integer(*stair,"floors",path+".outer_stair",st.floors);
    }
    r.boolean(*o,"laundry_poles",path,a.laundry_poles); r.boolean(*o,"rooftop_tank",path,a.rooftop_tank); r.boolean(*o,"rooftop_cooling",path,a.rooftop_cooling); r.boolean(*o,"ducts",path,a.ducts); r.boolean(*o,"ladder",path,a.ladder); r.boolean(*o,"antenna",path,a.antenna); r.boolean(*o,"satellite_dish",path,a.satellite_dish); r.boolean(*o,"planters",path,a.planters); r.boolean(*o,"bicycle",path,a.bicycle); r.boolean(*o,"vending_machine",path,a.vending_machine);
    r.integer(*o,"loading_shutters",path,a.loading_shutters); r.integer(*o,"garden_trees",path,a.garden_trees);
    r.boolean(*o,"truck_yard",path,a.truck_yard); r.boolean(*o,"external_stair",path,a.external_stair); r.boolean(*o,"tank",path,a.tank); r.boolean(*o,"silo",path,a.silo); r.boolean(*o,"cooling_tower",path,a.cooling_tower); r.boolean(*o,"pipe_rack",path,a.pipe_rack); r.boolean(*o,"garden_shed",path,a.garden_shed); r.boolean(*o,"bicycle_shelter",path,a.bicycle_shelter); r.boolean(*o,"entrance_canopy",path,a.entrance_canopy); r.boolean(*o,"entrance_arch",path,a.entrance_arch); r.boolean(*o,"porch_column",path,a.porch_column); r.boolean(*o,"house_details",path,a.house_details);
}
void read_site(Reader& r, const JsonValue::Object& root, BuildingSpec& spec) {
    const auto* value=field(root,"site"); if (!value) return;
    if (value->string()) {
        r.enumeration(root,"site","$",spec.site,{{"default",SiteKind::Default},{"landscaped",SiteKind::Landscaped},{"danchi-court",SiteKind::DanchiCourt}});
        return;
    }
    const auto* o=r.object(*value,"$.site"); if (!o) return;
    r.keys(*o,"$.site",{"kind","boundary","gate","life","carport","street_wall","wall_height","yard","paving","grass_ratio","bicycles","shelter","slide","raised_forecourt","park_forecourt","forecourt_benches","entrance_planting_left","planting_beds"});
    r.enumeration(*o,"kind","$.site",spec.site,{{"default",SiteKind::Default},{"landscaped",SiteKind::Landscaped},{"danchi-court",SiteKind::DanchiCourt}});
    r.string(*o,"paving","$.site",spec.court_paving); r.number(*o,"grass_ratio","$.site",spec.court_grass_ratio);
    r.integer(*o,"bicycles","$.site",spec.court_bicycles); r.boolean(*o,"shelter","$.site",spec.court_shelter); r.boolean(*o,"slide","$.site",spec.court_slide);
    r.enumeration(*o,"boundary","$.site",spec.site_boundary,{{"auto",SiteBoundary::Auto},{"none",SiteBoundary::None},{"cb-decorative",SiteBoundary::CbDecorative},{"slat-aluminium",SiteBoundary::SlatAluminium},{"hedge",SiteBoundary::Hedge},{"welded-mesh",SiteBoundary::WeldedMesh}});
    r.enumeration(*o,"gate","$.site",spec.site_gate,{{"auto",SiteGate::Auto},{"left",SiteGate::Left},{"centre",SiteGate::Centre},{"right",SiteGate::Right}});
    r.enumeration(*o,"life","$.site",spec.site_life,{{"none",SiteLife::None},{"light",SiteLife::Light},{"normal",SiteLife::Normal},{"rich",SiteLife::Rich}});
    r.string(*o,"yard","$.site",spec.site_yard);
    if (!spec.site_yard.empty() && spec.site_yard!="detached") r.error("$.site.yard","expected detached");
    if (const auto* height=field(*o,"wall_height")) {
        if (const auto* name=height->string(); name && *name=="auto") spec.site_wall_height.reset();
        else if (const auto* metres=height->number(); metres && (*metres==0.9 || *metres==1.0 || *metres==1.2 || *metres==1.4 || *metres==1.6)) spec.site_wall_height=static_cast<float>(*metres);
        else r.error("$.site.wall_height","expected auto, 0.9, 1.0, 1.2, 1.4 or 1.6");
    }
    if (field(*o,"carport")) { bool carport=false; r.boolean(*o,"carport","$.site",carport); spec.site_carport=carport; }
    r.boolean(*o,"street_wall","$.site",spec.street_wall);
    r.boolean(*o,"raised_forecourt","$.site",spec.raised_forecourt);
    r.boolean(*o,"park_forecourt","$.site",spec.park_forecourt);
    r.boolean(*o,"forecourt_benches","$.site",spec.forecourt_benches);
    r.boolean(*o,"entrance_planting_left","$.site",spec.entrance_planting_left);
    if (const auto* beds=field(*o,"planting_beds")) {
        constexpr auto p="$.site.planting_beds";
        if (const auto* list=beds->array()) {
            for (const auto& bed_value:*list) if (const auto* item=r.object(bed_value,p)) {
                auto& bed=spec.planting_beds.emplace_back();
                r.keys(*item,p,{"x","z","width","depth"});
                r.number(*item,"x",p,bed.x);
                r.number(*item,"z",p,bed.z);
                r.number(*item,"width",p,bed.width);
                r.number(*item,"depth",p,bed.depth);
            }
        } else r.error(p,"expected an array");
    }
}

// Resolve only explicitly supported fields. Each field has its own salted stream,
// so adding an unrelated field does not perturb existing choices.
std::uint64_t variant_random(std::uint64_t seed, unsigned index, std::string_view path) {
    std::uint64_t v=seed ^ (0x9e3779b97f4a7c15ULL * (static_cast<std::uint64_t>(index)+1U));
    for(unsigned char c:path) { v^=c; v*=1099511628211ULL; }
    v^=v>>30U; v*=0xbf58476d1ce4e5b9ULL; v^=v>>27U; v*=0x94d049bb133111ebULL; return v^(v>>31U);
}
bool one_of(std::string_view key, std::initializer_list<std::string_view> names) {
    return std::find(names.begin(),names.end(),key)!=names.end();
}
bool valid_choice(std::string_view key, std::string_view value) {
    if(key=="roof") return one_of(value,{"gable","hip","shed","flat","flat-parapet","sawtooth","mansard","butterfly","rear-shed"});
    if(key=="roof_material") return one_of(value,{"kawara","slate","folded-metal","corrugated","membrane","metal-dark"});
    if(key=="finish" || key=="podium_finish") return one_of(value,{"mortar","sprayed-plaster","fibre-siding","metal-siding","board","ceramic-tile","brick","exposed-concrete","precast","curtain","standing-seam","cedar"});
    if(key=="window") return one_of(value,{"sliding","sliding-grille","fixed","ribbon","tall","small","louvre"});
    if(key=="balcony") return one_of(value,{"none","railing","solid-parapet","perforated-panel","continuous"});
    if(key=="guard_material") return one_of(value,{"default","glass","perforated","lattice","solid"});
    if(key=="crown") return one_of(value,{"default","parapet","louvres","penthouse"});
    if(key=="kind") return one_of(value,{"none","fascia","projecting","rooftop","noren","awning","standing","enamel","wall-lettering","lit-box"});
    if(key=="color" || key=="spandrel_color" || key=="podium_color" || key=="slab_color" || key=="guard_color") {
        if(one_of(value,{"","ivory","cream","warm-gray","blue-gray","charcoal","brick","white","sand"})) return true;
        return value.size()==7 && value[0]=='#' && std::all_of(value.begin()+1,value.end(),[](unsigned char c){return (c>='0' && c<='9') || (c>='a' && c<='f') || (c>='A' && c<='F');});
    }
    return value.size()<=256 && std::none_of(value.begin(),value.end(),[](unsigned char c){return c<32 || c==127;});
}
void resolve_widths(JsonValue& node, const std::string& path, std::uint64_t seed, unsigned index,
    std::vector<ValidationIssue>& issues) {
    if(auto* a=std::get_if<JsonValue::Array>(&node.value)) {
        for(std::size_t i=0;i<a->size();++i) resolve_widths((*a)[i],path+"["+std::to_string(i)+"]",seed,index,issues);
        return;
    }
    auto* obj=std::get_if<JsonValue::Object>(&node.value); if(!obj) return;
    for(auto& [key,v]:*obj) {
        const auto p=path+"."+key;
        const bool mass=path.starts_with("$.masses[") && path.find(".storeys[")==std::string::npos && path.find(".loading_entrances[")==std::string::npos;
        const bool storey=path.find(".storeys[")!=std::string::npos;
        const bool attachment=path=="$.attachments", sign=path.starts_with("$.storefront.signs[");
        const bool site=path=="$.site";
        const bool integer=(storey && one_of(key,{"count","spandrel_every"})) || (attachment && one_of(key,{"ac_units","water_heaters","meters","downpipes","loading_shutters","garden_trees"})) || (path=="$.storefront" && key=="bays") || (mass && one_of(key,{"podium_storeys","gallery_units"}));
        const bool numeric=integer || (mass && one_of(key,{"width","depth","x","z","base","roof_pitch_deg","eave","eave_gable","span","corner_cut"})) || (storey && one_of(key,{"height","window_width","window_height","sill","balcony_depth","fin_spacing"}));
        const bool color=(storey && one_of(key,{"color","spandrel_color","slab_color","guard_color"})) || (mass && key=="podium_color");
        const bool choice=color || (mass && one_of(key,{"roof","roof_material","podium_finish","crown"})) || (storey && one_of(key,{"finish","window","balcony","guard_material","tenant_style"})) || (sign && one_of(key,{"kind","style"})) || (path=="$.storefront" && key=="type") || (site && one_of(key,{"kind","boundary","gate","life"}));
        auto fail=[&](const char* msg){issues.push_back({p,msg});};
        const auto random=variant_random(seed,index,p);
        if (site && one_of(key,{"carport","street_wall"}) && v.object()) {
            const auto& o=*v.object(); const auto* chance=field(o,"chance");
            if (o.size()!=1 || !chance || !chance->number() || *chance->number()<0 || *chance->number()>1) { fail("expected {chance: 0..1}"); continue; }
            v.value=static_cast<double>(random>>11U)*(1.0/9007199254740992.0)<*chance->number();
        } else if(numeric && v.object()) {
            const auto& o=*v.object(); const auto* lo=field(o,"min"); const auto* hi=field(o,"max");
            if(o.size()!=2 || !lo || !hi || !lo->number() || !hi->number() || *lo->number()>*hi->number() ||
                (integer && (std::floor(*lo->number())!=*lo->number() || std::floor(*hi->number())!=*hi->number() || *lo->number()<0 || *hi->number()>255))) { fail("expected {min,max} with ordered valid endpoints"); continue; }
            const double low=*lo->number(), high=*hi->number();
            const double value=integer ? low+static_cast<double>(random % (static_cast<std::uint64_t>(high-low)+1U)) : low+(high-low)*static_cast<double>(random>>11U)*(1.0/9007199254740992.0);
            v.value=value; v.number_token.clear();
        } else if(choice && (v.object() || (color && v.array()))) {
            const JsonValue::Array* choices=v.array();
            if(const auto* o=v.object()) {
                if(const auto* chance=field(*o,"chance")) {
                    const auto* val=field(*o,"value");
                    if(!(storey && key=="balcony") || o->size()!=2 || !chance->number() || *chance->number()<0 || *chance->number()>1 || !val || !val->string()) { fail("expected balcony {chance: 0..1, value: string}"); continue; }
                    if(!valid_choice(key,*val->string())) { fail("invalid choice value"); continue; }
                    const double probability=*chance->number(); const std::string chosen=*val->string();
                    v.value=(static_cast<double>(random>>11U)*(1.0/9007199254740992.0)<probability)?chosen:std::string("none"); continue;
                }
                const auto* any=field(*o,"any"); if(o->size()!=1 || !any || !(choices=any->array())) { fail("expected {any: [choices]}"); continue; }
            }
            if(!choices || choices->empty() || choices->size()>256) { fail("provide 1 to 256 choices"); continue; }
            std::vector<std::pair<std::string,double>> options; double total=0;
            for(const auto& item:*choices) {
                const std::string* name=item.string(); double weight=1;
                if(const auto* pair=item.array()) { if(pair->size()==2) { name=(*pair)[0].string(); if(const auto* n=(*pair)[1].number()) weight=*n; else weight=0; } else name=nullptr; }
                const bool site_valid=name && (key=="kind"?one_of(*name,{"default","landscaped","danchi-court"}):key=="boundary"?one_of(*name,{"auto","none","cb-decorative","slat-aluminium","hedge","welded-mesh"}):key=="life"?one_of(*name,{"none","light","normal","rich"}):one_of(*name,{"auto","left","centre","right"}));
                if(!name || !(site?site_valid:valid_choice(key,*name)) || !std::isfinite(weight) || weight<=0 || weight>1000000) { fail("choices must be strings or [string, positive weight]"); options.clear(); break; }
                total+=weight; options.emplace_back(*name,weight);
            }
            if(options.empty()) continue;
            double ticket=static_cast<double>(random>>11U)*(1.0/9007199254740992.0)*total;
            std::string selected=options.back().first;
            for(const auto& [name,weight]:options) { if(ticket<weight) { selected=name; break; } ticket-=weight; }
            v.value=std::move(selected);
        } else resolve_widths(v,p,seed,index,issues);
    }
}
} // namespace

static void read_tower_palettes(Reader& r, const JsonValue& value, BuildingSpec& spec) {
    constexpr auto field_path = "$.tower_palettes";
    const auto* list = value.array();
    if (!list || list->empty() || list->size() > 16U) {
        r.error(field_path,"provide 1 to 16 palettes");
        return;
    }
    for (std::size_t i=0; i<list->size(); ++i) {
        const auto path = std::string(field_path)+"["+std::to_string(i)+"]";
        const auto* object = r.object((*list)[i],path);
        if (!object) continue;
        r.keys(*object,path,{"id","name","main","accent","podium","glass","roof","weight","glass_reflectivity"});
        auto& palette = spec.tower_palettes.emplace_back();
        r.string(*object,"id",path,palette.id,true);
        r.string(*object,"name",path,palette.name,true);
        r.string(*object,"main",path,palette.main,true);
        r.string(*object,"accent",path,palette.accent,true);
        r.string(*object,"podium",path,palette.podium,true);
        r.string(*object,"glass",path,palette.glass,true);
        r.string(*object,"roof",path,palette.roof,true);
        r.number(*object,"weight",path,palette.weight);
        r.number(*object,"glass_reflectivity",path,palette.glass_reflectivity);
    }
}

static bool read_resolved(const JsonValue& root, BuildingSpec& out, std::vector<ValidationIssue>& issues) {
    const auto initial=issues.size();
    Reader r{issues}; const auto* o=r.object(root,"$"); if (!o) return false;
    BuildingSpec spec;
    spec.attachments.auto_ac_units=true; spec.attachments.auto_water_heaters=true; spec.attachments.auto_meters=true;
    r.keys(*o,"$",{"id","revision","name","use","density","level","lot_width","lot_depth","frontage","seed","masses","ground","storefront","attachments","variants","site","variants_count","budget","tower_palettes","office_curtain_wall"});
    std::string budget="standard"; r.string(*o,"budget","$",budget);
    if (budget!="standard" && budget!="tower") r.error("$.budget","expected standard or tower");
    spec.tower_budget=budget=="tower";
    r.string(*o,"id","$",spec.id,true); r.integer(*o,"revision","$",spec.revision); r.string(*o,"name","$",spec.name,true);
    r.enumeration(*o,"use","$",spec.use,{{"residential",Use::Residential},{"commercial",Use::Commercial},{"office",Use::Office},{"industrial",Use::Industrial}});
    r.boolean(*o,"office_curtain_wall","$",spec.office_curtain_wall);
    r.enumeration(*o,"density","$",spec.density,{{"low",Density::Low},{"medium",Density::Medium},{"high",Density::High}});
    r.integer(*o,"level","$",spec.level); r.number(*o,"lot_width","$",spec.lot_width); r.number(*o,"lot_depth","$",spec.lot_depth); r.number(*o,"frontage","$",spec.frontage); r.integer(*o,"seed","$",spec.seed);
    r.enumeration(*o,"ground","$",spec.ground,{{"residential",GroundFloorKind::Residential},{"shop",GroundFloorKind::Shop},{"shop-house",GroundFloorKind::ShopHouse},{"lobby",GroundFloorKind::Lobby},{"pilotis",GroundFloorKind::Pilotis},{"loading",GroundFloorKind::Loading},{"open-gallery",GroundFloorKind::OpenGallery}});
    if (const auto* palettes=field(*o,"tower_palettes")) {
        spec.variants=0;
        read_tower_palettes(r,*palettes,spec);
    }
    r.integer(*o,"variants","$",spec.variants);
    read_site(r,*o,spec);
    if (const auto* v=field(*o,"storefront")) read_storefront(r,*v,"$.storefront",spec.storefront);
    if (const auto* v=field(*o,"attachments")) read_attachments(r,*v,"$.attachments",spec.attachments);
    if (const auto* v=field(*o,"masses")) {
        if (const auto* a=v->array()) for (std::size_t i=0;i<a->size();++i) { spec.masses.emplace_back(); read_mass(r,(*a)[i],"$.masses["+std::to_string(i)+"]",spec.masses.back()); }
        else r.error("$.masses","expected an array");
    } else r.error("$.masses","required array is missing");
    if (issues.size()!=initial) return false;
    if (!validate_building_spec(spec,issues)) return false;
    out=std::move(spec); return true;
}

bool parse_building_spec(std::string_view json, BuildingSpec& out, std::vector<ValidationIssue>& issues) {
    const auto initial=issues.size(); JsonValue root; std::string error; JsonParser parser(json);
    if(!parser.parse(root,&error)) { issues.push_back({"$",error}); return false; }
    Origins origins; std::vector<std::string> stack; JsonValue merged;
    if(!resolve_inheritance(root,merged,origins,stack,issues,"spec")) return false;
    root=std::move(merged);
    const auto* obj=root.object(); if(!obj) { issues.push_back({"$","expected an object"}); return false; }
    Reader r{issues}; std::uint16_t count=1; std::uint64_t seed=1;
    r.integer(*obj,"variants_count","$",count); r.integer(*obj,"seed","$",seed);
    if(count<1 || count>64) issues.push_back({"$.variants_count","use 1 to 64 shape variants"});
    const JsonValue* shapes_value=field(*obj,"shapes");
    JsonValue::Array shapes;
    if(shapes_value) {
        if(!shapes_value->array() || shapes_value->array()->size()!=count) issues.push_back({"$.shapes","provide one object per shape variant"});
        else {
            shapes=*shapes_value->array();
            for(const auto& shape:shapes) {
                if(!shape.object()) { issues.push_back({"$.shapes","each shape must be an object"}); continue; }
                for(const auto& [key,value]:*shape.object()) {
                    (void)value;
                    if(!one_of(key,{"lot_width","lot_depth","frontage","masses","site"})) issues.push_back({"$.shapes","only lot dimensions, frontage, masses and site may be overridden"});
                }
            }
        }
    }
    if(issues.size()!=initial) { annotate_origins(issues,initial,origins); return false; }
    BuildingSpec result;
    for(unsigned i=0;i<count;++i) {
        JsonValue resolved=root;
        auto& fields=std::get<JsonValue::Object>(resolved.value);
        fields.erase(std::remove_if(fields.begin(),fields.end(),[](const auto& p){return p.first=="shapes";}),fields.end());
        if(!shapes.empty()) merge_json(resolved,shapes[i],"$","shape",origins);
        resolve_widths(resolved,"$",seed,i,issues);
        if(issues.size()!=initial) { annotate_origins(issues,initial,origins); return false; }
        BuildingSpec variant;
        if(!read_resolved(resolved,variant,issues)) { for(std::size_t j=initial;j<issues.size();++j) issues[j].message+=" (variant "+std::to_string(i)+")"; annotate_origins(issues,initial,origins); return false; }
        variant.variant_index=static_cast<std::uint16_t>(i);
        try { (void)generate_building(variant); }
        catch(const std::exception& e) { issues.push_back({"$.variants_count", "variant "+std::to_string(i)+": "+e.what()}); return false; }
        if(i==0) result=std::move(variant); else result.resolved_variants.push_back(std::move(variant));
    }
    result.variants_count=count;
    out=std::move(result); return true;
}
bool validate_building_spec(const BuildingSpec& spec, std::vector<ValidationIssue>& issues) {
    const auto initial=issues.size();
    const auto issue=[&](std::string path,std::string message) { issues.push_back({std::move(path),std::move(message)}); };
    const auto range=[&](const std::string& path,float value,float low,float high) {
        if (!std::isfinite(value) || value<low || value>high)
            issue(path,"must be between "+std::to_string(low)+" and "+std::to_string(high));
    };
    if (spec.id.empty() || spec.id.size()>64U || !std::all_of(spec.id.begin(),spec.id.end(),[](unsigned char c) {
        return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-'; }))
        issue("$.id","use 1 to 64 lowercase ASCII letters, digits or hyphens");
    if (spec.name.empty() || spec.name.size()>96U || std::any_of(spec.name.begin(),spec.name.end(),[](unsigned char c){return c<32U || c==127U;}))
        issue("$.name","provide a nonempty name of at most 96 bytes without control characters");
    if (spec.site_wall_height && *spec.site_wall_height!=.9F && *spec.site_wall_height!=1.F && *spec.site_wall_height!=1.2F && *spec.site_wall_height!=1.4F && *spec.site_wall_height!=1.6F)
        issue("$.site.wall_height","expected 0.9, 1.0, 1.2, 1.4 or 1.6");
    if (spec.revision==0) issue("$.revision","revision must be at least 1");
    if (static_cast<unsigned>(spec.use)>static_cast<unsigned>(Use::Industrial)) issue("$.use","invalid use");
    if (static_cast<unsigned>(spec.density)>static_cast<unsigned>(Density::High)) issue("$.density","invalid density");
    if (spec.level<1 || spec.level>3) issue("$.level","level must be 1, 2 or 3");
    if (spec.tower_budget && (spec.density!=Density::High || spec.level!=3 ||
        (spec.use!=Use::Residential && spec.use!=Use::Office) ||
        !std::any_of(spec.masses.begin(),spec.masses.end(),[](const auto& m) {
            return std::any_of(m.storeys.begin(),m.storeys.end(),[](const auto& floor) { return floor.tower_facade; });
        }))) issue("$.budget","tower requires a high-density level 3 residential or office tower facade");
    range("$.lot_width",spec.lot_width,2.F,256.F); range("$.lot_depth",spec.lot_depth,2.F,256.F);
    range("$.frontage",spec.frontage,.1F,spec.lot_width);
    if (spec.variants_count<1 || spec.variants_count>64) issue("$.variants_count","use 1 to 64 shape variants");
    if (spec.resolved_variants.size()+1U!=spec.variants_count) issue("$.variants_count","shape variant count does not match resolved variants");
    for (const auto& variant:spec.resolved_variants) {
        std::vector<ValidationIssue> found;
        if(!validate_building_spec(variant,found)) for(auto& v:found) { v.message+=" (variant "+std::to_string(variant.variant_index)+")"; issues.push_back(std::move(v)); }
    }
    if (spec.variants>16) issue("$.variants","use at most 16 appearance variants");
    if (spec.attachments.water_tanks>3) issue("$.attachments.water_tanks","must be 0 to 3");
    if (!spec.attachments.roof_fence_kind.empty() && spec.attachments.roof_fence_kind!="mesh" && spec.attachments.roof_fence_kind!="rail" && spec.attachments.roof_fence_kind!="parapet") issue("$.attachments.roof_fence.kind","expected mesh, rail or parapet");
    if (spec.attachments.roof_fence_height<.5F || spec.attachments.roof_fence_height>3.F) issue("$.attachments.roof_fence.height","must be between 0.5 and 3 m");
    if (spec.attachments.outer_stair) {
        const auto& st=*spec.attachments.outer_stair;
        if (st.width<.6F || st.width>2.F) issue("$.attachments.outer_stair.width","must be between 0.6 and 2 m");
        if (st.rail_height<.7F || st.rail_height>1.5F) issue("$.attachments.outer_stair.rail_height","must be between 0.7 and 1.5 m");
        if (st.floors!=2) issue("$.attachments.outer_stair.floors","must be 2");
    }
    if (static_cast<unsigned>(spec.ground)>static_cast<unsigned>(GroundFloorKind::OpenGallery)) issue("$.ground","invalid ground floor kind");
    if (spec.storefront.bays<1 || spec.storefront.bays>32) issue("$.storefront.bays","use 1 to 32 bays");
    if (spec.storefront.signs.size()>32) issue("$.storefront.signs","use at most 32 signs");
    const auto safe_text=[](const std::string& text) {
        return text.size() <= 256U && std::none_of(text.begin(),text.end(),[](unsigned char c){return c < 32U || c == 127U;});
    };
    const auto valid_color=[](const std::string& c) {
        if (c.empty() || c=="ivory" || c=="cream" || c=="warm-gray" || c=="blue-gray" || c=="charcoal" || c=="brick" || c=="white" || c=="sand") return true;
        return c.size()==7U && c[0]=='#' && std::all_of(c.begin()+1,c.end(),[](unsigned char v){return (v>='0'&&v<='9')||(v>='a'&&v<='f')||(v>='A'&&v<='F');});
    };
    if (!spec.tower_palettes.empty() && (!spec.tower_budget || spec.variants!=0 || spec.tower_palettes.size()>16U))
        issue("$.tower_palettes","requires a tower budget and replaces generated appearance variants");
    for (std::size_t i=0; i<spec.tower_palettes.size(); ++i) {
        const auto& palette=spec.tower_palettes[i];
        const auto path="$.tower_palettes["+std::to_string(i)+"]";
        if (palette.id.empty() || palette.id.size()>48U ||
            palette.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_")!=std::string::npos ||
            std::any_of(spec.tower_palettes.begin(),spec.tower_palettes.begin()+i,
                [&](const auto& previous) { return previous.id==palette.id; }))
            issue(path+".id","use a unique appearance id");
        if (palette.name.empty() || palette.name.size()>96U || !safe_text(palette.name))
            issue(path+".name","provide an appearance name of at most 96 bytes");
        for (const auto& [key,color] : std::array{
                std::pair{"main",&palette.main}, std::pair{"accent",&palette.accent},
                std::pair{"podium",&palette.podium}, std::pair{"glass",&palette.glass},
                std::pair{"roof",&palette.roof}}) {
            if (color->size()!=7U || color->front()!='#' || !valid_color(*color))
                issue(path+"."+key,"use #rrggbb");
        }
        range(path+".weight",palette.weight,.01F,1000.F);
        range(path+".glass_reflectivity",palette.glass_reflectivity,0.F,1.F);
    }
    if (!safe_text(spec.storefront.type)) issue("$.storefront.type","use at most 256 bytes without control characters");
    for (std::size_t i=0;i<spec.storefront.signs.size();++i) {
        const auto& sign=spec.storefront.signs[i]; const auto p="$.storefront.signs["+std::to_string(i)+"]";
        if (static_cast<unsigned>(sign.kind)>static_cast<unsigned>(SignKind::LitBox)) issue(p+".kind","invalid sign kind");
        if (!safe_text(sign.text)) issue(p+".text","use at most 256 bytes without control characters");
        if (!safe_text(sign.style)) issue(p+".style","use at most 256 bytes without control characters");
        if (sign.roof_mass && (sign.kind!=SignKind::Rooftop || *sign.roof_mass>=spec.masses.size())) issue(p+".roof_mass","must reference an existing mass for a rooftop sign");
        if(sign.roof_mass && (spec.ground==GroundFloorKind::Residential || spec.ground==GroundFloorKind::Pilotis)) issue(p+".roof_mass","rooftop signs require a storefront, lobby or loading ground floor");
    }
    if (spec.attachments.ac_units>32) issue("$.attachments.ac_units","use at most 32 units");
    if (spec.attachments.water_heaters>32) issue("$.attachments.water_heaters","use at most 32 heaters");
    if (spec.attachments.meters>32) issue("$.attachments.meters","use at most 32 meters");
    if (spec.attachments.downpipes>32) issue("$.attachments.downpipes","use at most 32 downpipes");
    if (spec.attachments.loading_shutters>8) issue("$.attachments.loading_shutters","use at most 8 shutters");
    if (spec.attachments.garden_trees>2) issue("$.attachments.garden_trees","use at most 2 trees");
    if(spec.site==SiteKind::DanchiCourt) {
        if(spec.court_paving!="brick-red" && spec.court_paving!="asphalt" && spec.court_paving!="paving-grey") issue("$.site.paving","expected brick-red, asphalt or paving-grey");
        if(spec.court_grass_ratio<0.F || spec.court_grass_ratio>1.F) issue("$.site.grass_ratio","must be between 0 and 1");
        if(spec.court_bicycles>20U) issue("$.site.bicycles","must be between 0 and 20");
    }
    if (static_cast<unsigned>(spec.site)>static_cast<unsigned>(SiteKind::DanchiCourt)) issue("$.site","invalid site kind");
    if (spec.planting_beds.size()>8U) issue("$.site.planting_beds","use at most eight planting beds");
    for (const auto& bed:spec.planting_beds) {
        constexpr auto p="$.site.planting_beds";
        range(p,bed.width,.8F,64.F);
        range(p,bed.depth,.8F,64.F);
        if (!std::isfinite(bed.x) || !std::isfinite(bed.z) ||
            std::abs(bed.x)+bed.width*.5F>spec.lot_width*.5F-.05F ||
            std::abs(bed.z)+bed.depth*.5F>spec.lot_depth*.5F-.05F)
            issue(p,"planting bed must fit inside the lot");
        for (const auto& mass:spec.masses) {
            if (std::abs(bed.x-mass.x)*2.F < bed.width+mass.width &&
                std::abs(bed.z-mass.z)*2.F < bed.depth+mass.depth)
                issue(p,"planting bed overlaps a building mass");
            if (!mass.apartment_entries) continue;
            for (const auto& entry:*mass.apartment_entries) {
                const float sign=entry.rear?-1.F:1.F;
                const float front=sign*mass.z+mass.depth*.5F;
                if (std::abs(bed.x-mass.x-entry.x)*2.F < bed.width+entry.width+.40F &&
                    sign*bed.z+bed.depth*.5F>front &&
                    (!entry.rear || sign*bed.z-bed.depth*.5F<front+1.1F))
                    issue(p,"planting bed overlaps an entrance approach");
            }
        }
    }
    if (spec.masses.empty() || spec.masses.size()>8) issue("$.masses","provide 1 to 8 masses");
    if (spec.office_curtain_wall && spec.use!=Use::Office)
        issue("$.office_curtain_wall","requires office use");
    if (spec.park_forecourt && !spec.raised_forecourt)
        issue("$.site.park_forecourt","requires a raised lobby forecourt");
    if (spec.forecourt_benches && !spec.raised_forecourt)
        issue("$.site.forecourt_benches","requires a raised lobby forecourt");
    if (spec.raised_forecourt && !spec.masses.empty()) {
        const auto front = [](const MassSpec& mass) { return mass.z + mass.depth * .5F; };
        const auto podium = std::max_element(spec.masses.begin(), spec.masses.end(),
            [&](const MassSpec& a, const MassSpec& b) { return front(a) < front(b); });
        const auto ground_masses = std::count_if(spec.masses.begin(), spec.masses.end(),
            [](const MassSpec& mass) { return mass.base == 0.F; });
        if (spec.ground != GroundFloorKind::Lobby || spec.street_wall || spec.site != SiteKind::Default ||
            spec.site_boundary != SiteBoundary::None || spec.site_life != SiteLife::None ||
            ground_masses != 1 || podium->base != 0.F || podium->corner_cut != 0.F ||
            spec.lot_depth * .5F - front(*podium) < 4.F ||
            podium->width < 32.F || podium->depth < 4.F || podium->storeys.empty() ||
            podium->storeys.front().height < 2.8F || podium->storeys.front().tower_facade)
            issue("$.site.raised_forecourt",
                "requires an unfenced lobby with a rectangular ground mass at least 32 m wide and 4 m deep, a 2.8 m ground floor and a 4 m forecourt");
        if (spec.park_forecourt && (podium->width < 42.F || spec.lot_depth * .5F - front(*podium) < 10.F))
            issue("$.site.park_forecourt","requires at least 42 m of frontage and 10 m of clear forecourt");
    }

    for (std::size_t i=0;i<spec.masses.size();++i) {
        const auto& m=spec.masses[i]; const auto p="$.masses["+std::to_string(i)+"]";
        const auto check_texture=[&](const char* name,const TowerTexture& t) {
            const auto q=p+".tower_textures."+name;
            static constexpr std::string_view ids[]={"jp_tower_tile_beige_v01","jp_tower_tile_greige_v01","jp_tower_tile_charcoal_v01","jp_tower_concrete_v01","jp_tower_cement_panel_v01","jp_tower_spandrel_v01","jp_tower_balcony_coating_v01","jp_tower_louver_v01","jp_tower_interior_v01","jp_tower_podium_granite_v01"};
            if(!t.id.empty() && std::find(std::begin(ids),std::end(ids),t.id)==std::end(ids)) issue(q+".id","unknown tower texture id");
            if(!valid_color(t.tint)) issue(q+".tint","use #rrggbb or a documented palette id");
            range(q+".scale_m",t.scale_m,.05F,100.F);
        };
        check_texture("wall",m.tower_textures.wall); check_texture("slab",m.tower_textures.slab); check_texture("spandrel",m.tower_textures.spandrel); check_texture("balcony_floor",m.tower_textures.balcony_floor); check_texture("balcony_ceiling",m.tower_textures.balcony_ceiling); check_texture("louver",m.tower_textures.louver); check_texture("interior",m.tower_textures.interior); check_texture("podium",m.tower_textures.podium);
        range(p+".width",m.width,2.F,256.F); range(p+".depth",m.depth,2.F,256.F);
        range(p+".x",m.x,-256.F,256.F); range(p+".z",m.z,-256.F,256.F); range(p+".base",m.base,0.F,256.F);
        if(!m.roof_ridge.empty() && m.roof_ridge!="long" && m.roof_ridge!="short") issue(p+".roof_ridge","expected long or short");
        if(!m.roof_ridge.empty() && m.roof!=RoofKind::Gable && m.roof!=RoofKind::Hip) issue(p+".roof_ridge","requires gable or hip roof");
        if(m.roof==RoofKind::Hip && m.roof_ridge=="short" && m.width!=m.depth) issue(p+".roof_ridge","short ridge is not supported for hip roofs");
        if(!m.roof_edge_color.empty()) range(p+".roof_edge_band.depth",m.roof_edge_depth,.05F,1.F);
        if(!m.wall_sign_side.empty()) { if(m.wall_sign_side!="front" && m.wall_sign_side!="back" && m.wall_sign_side!="left" && m.wall_sign_side!="right") issue(p+".wall_sign.side","expected front, back, left or right"); range(p+".wall_sign.width",m.wall_sign_width,.1F,10.F); range(p+".wall_sign.height",m.wall_sign_height,.1F,30.F); }
        range(p+".eave",m.eave,0.F,2.5F); if (m.eave_gable) { range(p+".eave_gable",*m.eave_gable,0.F,2.5F); if (m.roof!=RoofKind::Gable || m.roof_ridge.empty()) issue(p+".eave_gable","requires gable roof with roof_ridge"); } range(p+".roof_pitch_deg",m.roof_pitch_deg,0.F,60.F); range(p+".span",m.span,0.F,20.F);
        range(p+".corner_cut",m.corner_cut,0.F,std::min(m.width,m.depth)*.24F);
        if (m.corner_cut>0.F && m.corner_cut<.2F) issue(p+".corner_cut","use 0 or at least 0.2 metres");
        if (m.corner_windows && m.corner_cut<.4F) issue(p+".corner_windows","corner windows require corner_cut of at least 0.4 metres");
        const bool flat_roof=m.roof==RoofKind::Flat || m.roof==RoofKind::FlatParapet;
        if (m.front_recess) {
            range(p+".front_recess.width",m.front_recess->width,1.F,m.width-4.F);
            range(p+".front_recess.depth",m.front_recess->depth,.5F,m.depth*.4F);
            if (m.base<=0.F || m.corner_cut!=0.F)
                issue(p+".front_recess","requires a rectangular upper mass");
        }
        if (m.roof_follow_footprint && m.corner_cut==0.F)
            issue(p+".roof_follow_footprint","requires chamfered corners");
        if (m.front_recess || m.roof_follow_footprint) {
            if (!flat_roof || m.eave!=0.F || !m.roof_edge_color.empty() ||
                (m.crown!=CrownKind::Default && m.crown!=CrownKind::Penthouse))
                issue(p+".roof","footprint-shaped roof requires a flat roof without overhang or edge band, with optional penthouse");
        }
        if (m.terrace_planters && (!m.terrace_rail || !flat_roof || m.corner_cut!=0.F || m.front_recess))
            issue(p+".terrace_planters","requires a rectangular flat roof with a terrace guard");
        if (m.soffit && (m.base<=0.F || m.corner_cut!=0.F || m.front_recess))
            issue(p+".soffit","requires a rectangular upper mass");
        if (m.service_side && (*m.service_side<2 || *m.service_side>3 || m.corner_cut!=0.F || m.front_recess))
            issue(p+".service_side","requires the left or right facade of a rectangular mass");
        if (m.roof==RoofKind::RearShed && (m.eave!=0.F || m.corner_cut!=0.F || m.roof_pitch_deg<1.F))
            issue(p+".roof","rear-shed requires at least a 1 degree pitch and a rectangular mass without overhang");
        if (m.podium_storeys>5U) issue(p+".podium_storeys","use 0 to 5 storeys");
        if (m.podium_finish && static_cast<unsigned>(*m.podium_finish)>static_cast<unsigned>(WallFinish::Cedar)) issue(p+".podium_finish","invalid finish");
        if (!valid_color(m.podium_color)) issue(p+".podium_color","use #rrggbb or a documented palette id");
        if (static_cast<unsigned>(m.crown)>static_cast<unsigned>(CrownKind::Penthouse)) issue(p+".crown","invalid crown kind");
        if (m.crown!=CrownKind::Default && m.roof!=RoofKind::Flat && m.roof!=RoofKind::FlatParapet) issue(p+".crown","crown requires a flat roof");
        if (m.crown==CrownKind::Penthouse && (m.width<3.F || m.depth<3.F)) issue(p+".crown","penthouse needs at least 3 metres width and depth");
        if (m.span>0.F && m.span<1.F) issue(p+".span","use 0 for automatic spacing or at least 1 metre");
        if(m.gallery_units>16U || (m.gallery_units && (m.width-2.F*m.corner_cut-.7F)/static_cast<float>(m.gallery_units)<1.2F)) issue(p+".gallery_units","use at most 16 units with at least 1.2 metres per unit between corners");
        if(m.gallery_units && std::none_of(m.storeys.begin(),m.storeys.end(),[](const auto& s){return s.balcony==BalconyKind::Continuous;})) issue(p+".gallery_units","requires a continuous gallery storey");
        if (m.apartment_entries) {
            if (spec.use!=Use::Residential || spec.density!=Density::Medium || spec.ground!=GroundFloorKind::Residential ||
                (m.base!=0.F && !m.apartment_entries->empty()))
                issue(p+".apartment_entries","requires medium-density residential use; raised masses cannot have ground entries");
            if (m.apartment_entries->size()>8U) issue(p+".apartment_entries","use at most eight entries per mass");
            for (std::size_t j=0; j<m.apartment_entries->size(); ++j) {
                const auto& entry=(*m.apartment_entries)[j];
                range(p+".apartment_entries.width",entry.width,.85F,2.8F);
                if (!std::isfinite(entry.x) || std::abs(entry.x)+entry.width*.5F+.25F>m.width*.5F-m.corner_cut)
                    issue(p+".apartment_entries.x","entry and fittings must fit between the corners");
                for (std::size_t k=0;k<j;++k) {
                    const auto& other=(*m.apartment_entries)[k];
                    if (entry.rear==other.rear && std::abs(entry.x-other.x)<(entry.width+other.width)*.5F+.45F)
                        issue(p+".apartment_entries","entries on the same face must have separate landings");
                }
            }
        }
        if (m.gallery_stairs && !m.storeys.empty()) {
            const float clearance=spec.lot_width*.5F-m.width*.5F;
            const bool side_fits=(!(m.gallery_stairs&1U) || clearance+m.x>=2.08F) &&
                (!(m.gallery_stairs&2U) || clearance-m.x>=2.08F);
            const auto& first=m.storeys.front();
            const auto& gallery=first.count>1U || m.storeys.size()==1U ? first : m.storeys[1];
            const bool open_gallery=std::all_of(m.storeys.begin(),m.storeys.end(),[&](const auto& s){
                return (&s==&first && first.count==1U) ||
                    (s.balcony==BalconyKind::Continuous && s.gallery_front==gallery.gallery_front && s.balcony_depth>=.92F);
            });
            if (!m.apartment_entries || m.corner_cut!=0.F || !side_fits || !open_gallery ||
                (m.windowless_sides & (gallery.gallery_front?1U:2U)) ||
                m.depth<5.F || m.storeys.size()>2U ||
                first.height>3.6F || gallery.height>3.6F || (m.storeys.size()==1U && first.count<2U))
                issue(p+".gallery_stairs","requires an apartment gallery on one face, standard floor heights and a clear 2.08 m side yard");
        }
        if(m.loading_entrances.size()>8U) issue(p+".loading_entrances","use at most eight groups");
        for(std::size_t j=0;j<m.loading_entrances.size();++j) {
            const auto& v=m.loading_entrances[j]; const auto q=p+".loading_entrances["+std::to_string(j)+"]";
            if(v.side>3U || v.count<1U || v.count>8U) issue(q,"invalid side or count (1 to 8)");
            const bool shop = spec.ground==GroundFloorKind::Shop || spec.ground==GroundFloorKind::ShopHouse;
            const bool lobby = spec.ground==GroundFloorKind::Lobby;
            if (spec.ground!=GroundFloorKind::Loading && (!(shop || lobby) || v.side==0U))
                issue(q,"requires a loading ground floor or a side/back entrance on a shop or lobby");
            if (spec.street_wall && v.side>=2U && (shop || lobby || v.height || v.personnel))
                issue(q,"cannot open onto a street-wall party wall");
            if (m.front_recess && v.side==0U && (v.height || v.personnel)) issue(q,"cannot intersect a front recess");
            if (v.personnel && (v.count!=1U || v.width>2.8F)) issue(q,"personnel entry requires a single door up to 2.8 m wide");
            if (v.height) {
                range(q+".height",*v.height,1.8F,v.personnel ? 3.F : 6.F);
                if (!m.storeys.empty() && *v.height+.19F > m.storeys.front().height)
                    issue(q+".height","opening must fit beneath the ground-storey lintel");
            }
            range(q+".width",v.width,.8F,6.F); range(q+".position",v.position,-256.F,256.F);
            const float extent=v.side<2U?m.width:m.depth;
            const float total=v.width*static_cast<float>(v.count)+.25F*static_cast<float>(v.count>0?v.count-1U:0U);
            if(std::abs(v.position)+total*.5F>extent*.5F-m.corner_cut-.15F) issue(q,"loading entrances must fit the face between corners");
            if(m.base!=0.F) issue(q,"loading entrances require a ground-level mass");
            for(std::size_t k=0;k<j;++k) if(m.loading_entrances[k].side==v.side) {
                const auto& prev=m.loading_entrances[k];
                const float prev_total=prev.width*static_cast<float>(prev.count)+.25F*static_cast<float>(prev.count>0?prev.count-1U:0U);
                if(std::abs(v.position-prev.position)<(total+prev_total)*.5F+.1F) issue(q,"loading entrance groups overlap");
            }
        }
        if (static_cast<unsigned>(m.roof)>static_cast<unsigned>(RoofKind::RearShed)) issue(p+".roof","invalid roof kind");
        if (static_cast<unsigned>(m.roof_material)>static_cast<unsigned>(RoofMaterial::MetalDark)) issue(p+".roof_material","invalid roof material");
        if (std::isfinite(m.width) && std::isfinite(m.x) && std::isfinite(spec.lot_width) && std::abs(m.x)+m.width*.5F>spec.lot_width*.5F+.0001F)
            issue(p+".width","mass extends beyond the lot in X; reduce width or move x toward zero");
        if (std::isfinite(m.depth) && std::isfinite(m.z) && std::isfinite(spec.lot_depth) && std::abs(m.z)+m.depth*.5F>spec.lot_depth*.5F+.0001F)
            issue(p+".depth","mass extends beyond the lot in Z; reduce depth or move z toward zero");
        const bool ridge_x=m.roof==RoofKind::Gable && !m.roof_ridge.empty() && ((m.roof_ridge=="long") == (m.width>m.depth));
        const float ex=ridge_x?m.eave_gable.value_or(m.eave):m.eave, ez=!m.roof_ridge.empty() && !ridge_x?m.eave_gable.value_or(m.eave):m.eave;
        if (std::isfinite(ex) && ex>=0.F && std::isfinite(m.width) && std::isfinite(m.x) && std::isfinite(spec.lot_width) &&
            std::abs(m.x)+m.width*.5F+ex>spec.lot_width*.5F+.0001F)
            issue(p+".eave","roof overhang extends beyond the lot in X; reduce eave or mass width");
        if (std::isfinite(ez) && ez>=0.F && std::isfinite(m.depth) && std::isfinite(m.z) && std::isfinite(spec.lot_depth) &&
            std::abs(m.z)+m.depth*.5F+ez>spec.lot_depth*.5F+.0001F)
            issue(p+".eave","roof overhang extends beyond the lot in Z; reduce eave or move the mass");
        if (m.storeys.empty() || m.storeys.size()>16) issue(p+".storeys","provide 1 to 16 storey groups");
        float top=m.base;
        for (std::size_t j=0;j<m.storeys.size();++j) {
            const auto& s=m.storeys[j]; const auto q=p+".storeys["+std::to_string(j)+"]";
            if (s.count<1 || s.count>32) issue(q+".count","use 1 to 32 storeys");
            range(q+".height",s.height,2.F,8.F); range(q+".window_width",s.window_width,.2F,20.F); range(q+".window_height",s.window_height,.2F,7.F); range(q+".sill",s.sill,0.F,7.F); range(q+".balcony_depth",s.balcony_depth,.2F,3.F);
            if (s.sill+s.window_height>s.height-.1F) issue(q+".window_height","window and sill exceed the storey; reduce height or sill");
            if (s.window_width>m.width-.4F || s.window_width>m.depth-.4F) issue(q+".window_width","window is too wide for the mass; leave room at both corners");
            if (static_cast<unsigned>(s.finish)>static_cast<unsigned>(WallFinish::Cedar)) issue(q+".finish","invalid wall finish");
            if (static_cast<unsigned>(s.window)>static_cast<unsigned>(WindowKind::Louvre)) issue(q+".window","invalid window kind");
            if (static_cast<unsigned>(s.balcony)>static_cast<unsigned>(BalconyKind::Continuous)) issue(q+".balcony","invalid balcony kind");
            if (static_cast<unsigned>(s.guard_material)>static_cast<unsigned>(GuardMaterial::Solid)) issue(q+".guard_material","invalid guard material");
            if (!valid_color(s.slab_color) || !valid_color(s.guard_color)) issue(q,"invalid tower facade color");
            if (s.fin_spacing != 0.F && (s.fin_spacing < 3.F || s.fin_spacing > 7.F)) issue(q+".fin_spacing","use 0 or 3 to 7 metres");
            if (s.spandrel_every < 1 || s.spandrel_every > 16) issue(q+".spandrel_every","use 1 to 16");
            if (s.tower_balcony && (!s.tower_facade || std::abs(m.z)+m.depth*.5F+s.balcony_depth>spec.lot_depth*.5F)) issue(q+".tower_balcony","requires tower_facade and space on both long faces");
            if (s.tower_balcony_long_faces && !s.tower_balcony)
                issue(q+".tower_balcony_long_faces","requires tower balconies");
            if (m.front_recess && (!s.tower_facade || s.balcony!=BalconyKind::None))
                issue(q,"front recess requires tower facade geometry");
            if (m.service_side && !s.tower_facade)
                issue(q,"solid service side requires tower facade geometry");
            if (!valid_color(s.spandrel_color)) issue(q+".spandrel_color","use #rrggbb or a documented palette id");
            if (!safe_text(s.color)) issue(q+".color","use at most 256 bytes without control characters");
            if(!safe_text(s.tenant_window_text) || !safe_text(s.tenant_projecting_text) || !safe_text(s.tenant_style)) issue(q,"tenant text and style must contain at most 256 bytes without control characters");
            if((!s.tenant_window_text.empty() || !s.tenant_projecting_text.empty()) && j==0 && m.base==0.F) issue(q,"tenant signs require an upper-storey group");
            if(!s.tenant_projecting_text.empty() && spec.lot_depth*.5F-(m.z+m.depth*.5F)<.53F) issue(q+".tenant_projecting_text","projecting sign needs at least 0.53 metres of front setback");
            if (!s.color.empty() && s.color[0]!='#' && s.color!="ivory" && s.color!="cream" && s.color!="warm-gray" && s.color!="blue-gray" && s.color!="charcoal" && s.color!="brick" && s.color!="white" && s.color!="sand")
                issue(q+".color","use #rrggbb or a documented palette id");
            if (!s.color.empty() && s.color[0]=='#' && (s.color.size()!=7U ||
                !std::all_of(s.color.begin()+1,s.color.end(),[](unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');})))
                issue(q+".color","hex colors must use #rrggbb");
            range(q+".gallery_pillar_spacing",s.gallery_pillar_spacing,0.F,20.F);
            range(q+".gallery_pillar_width",s.gallery_pillar_width,.04F,.5F);
            if(s.window_frame) { range(q+".window_frame.width",s.frame_width,.05F,.14F); range(q+".window_frame.depth",s.frame_depth,.08F,.2F); }
            if(s.window_sill_wall) { range(q+".window_sill_wall.width_extra",s.sill_wall_width_extra,0.F,1.F); range(q+".window_sill_wall.depth",s.sill_wall_depth,.05F,.5F); }
            if(s.window_surround) range(q+".window_surround.width",s.surround_width,.02F,.3F);
            if(s.window_grille) { range(q+".window_grille.spacing",s.grille_spacing,.1F,1.F); range(q+".window_grille.width",s.grille_width,.03F,.05F); if(s.grille_kind!="bars" && s.grille_kind!="lattice") issue(q+".window_grille.kind","use bars or lattice"); }
            if(s.window_shutter) { range(q+".window_shutter.open",s.shutter_open,0.F,1.F); if(s.shutter_kind!="louver" && s.shutter_kind!="storm") issue(q+".window_shutter.kind","use louver or storm"); }
            if(s.window_header) range(q+".window_header.depth",s.header_depth,.05F,.5F);
            if(!valid_color(s.frame_color) || !valid_color(s.surround_color) || !valid_color(s.grille_color) || !valid_color(s.shutter_color) || !valid_color(s.header_color)) issue(q,"invalid window detail color");
            if(!valid_color(s.gallery_pillar_color) || !valid_color(s.gallery_guard_color) || !valid_color(s.divider_color) || !valid_color(s.rail_frame_color)) issue(q,"invalid gallery, rail frame or divider color");
            if(s.standing_seam_width!=0.F) range(q+".standing_seam_width",s.standing_seam_width,.025F,.1F);
            if(s.balcony_side_kind!="none" && s.balcony_side_kind!="wall" && s.balcony_side_kind!="rail") issue(q+".balcony_side.kind","expected wall, rail or none");
            range(q+".balcony_side.height",s.balcony_side_height,1.1F,2.4F);
            if(!valid_color(s.balcony_side_color)) issue(q+".balcony_side.color","invalid color");
            if(s.balcony_side_kind!="none" && s.balcony==BalconyKind::None && !s.tower_balcony) issue(q+".balcony_side","requires a balcony");
            range(q+".divider_height",s.divider_height,1.1F,2.2F);
            if(!s.box_rail_kind.empty() && s.box_rail_kind!="solid" && s.box_rail_kind!="lattice" && s.box_rail_kind!="glass") issue(q+".balcony_boxes.rail_kind","expected solid, lattice or glass");
            if(s.divider_pitch!=0.F) range(q+".divider_pitch",s.divider_pitch,1.6F,4.F);
            if((s.divider_pitch>0.F || !s.divider_color.empty()) && (s.balcony!=BalconyKind::Continuous || s.divider_pitch==0.F || s.divider_color.empty())) issue(q,"continuous divider requires divider_pitch and divider_color");
            if(s.gallery_pillar_spacing>0.F && (s.gallery_pillar_spacing<1.F || s.balcony!=BalconyKind::Continuous)) issue(q+".gallery_pillar_spacing","requires a continuous gallery and spacing of at least 1 metre");
            if(s.balcony_boxes) {
                range(q+".balcony_boxes.pitch",s.box_pitch,1.6F,4.F);
                if(s.box_width!=0.F) range(q+".balcony_boxes.width",s.box_width,1.6F,3.4F);
                if(s.box_width>s.box_pitch) issue(q+".balcony_boxes.width","must not exceed pitch");
                range(q+".balcony_boxes.depth",s.box_depth,.2F,2.F);
                range(q+".balcony_boxes.ac_units",s.box_ac_probability,0.F,1.F); range(q+".balcony_boxes.laundry_pole",s.box_laundry_probability,0.F,1.F);
                if(!valid_color(s.box_divider_color)) issue(q+".balcony_boxes.divider_color","use #rrggbb or a documented palette id");
                if(s.balcony==BalconyKind::None || s.balcony==BalconyKind::Continuous) issue(q+".balcony_boxes","requires a non-continuous balcony");
            }
            if (s.balcony!=BalconyKind::None && std::isfinite(m.z) && std::isfinite(m.depth) && std::isfinite(s.balcony_depth)) {
                const bool corridor=s.balcony_rear || (s.balcony==BalconyKind::Continuous && !s.gallery_front);
                const float projection=s.balcony_boxes?s.box_depth:s.balcony_depth;
                const float outer=corridor?m.z-m.depth*.5F-projection:m.z+m.depth*.5F+projection;
                if(outer < -spec.lot_depth*.5F-.0001F || outer > spec.lot_depth*.5F+.0001F)
                    issue(q+".balcony_depth","balcony or rear gallery extends beyond the lot; move the mass or reduce its depth");
                if (s.opposite_balcony && std::abs(m.z+(corridor?1.F:-1.F)*(m.depth*.5F+projection))>spec.lot_depth*.5F+.0001F)
                    issue(q+".opposite_balcony","opposite balcony extends beyond the lot");
            }
            if (s.balcony_rear && (!m.apartment_entries || s.balcony==BalconyKind::None || s.balcony==BalconyKind::Continuous))
                issue(q+".balcony_rear","requires an apartment balcony other than a continuous gallery");
            if (s.opposite_balcony && (!m.apartment_entries || s.balcony!=BalconyKind::Continuous || s.balcony_depth<.92F))
                issue(q+".opposite_balcony","requires a continuous apartment gallery");
            top+=s.height*static_cast<float>(s.count);

        }
        const float foundation=m.base==0.F?ground_foundation_height(spec):0.F;
        const bool rotated_gable=m.roof==RoofKind::Gable && !m.roof_ridge.empty() && ((m.roof_ridge=="long") == (m.width>m.depth));
        const float run=m.roof==RoofKind::RearShed ? m.depth : (rotated_gable?m.depth:m.width)*.5F;
        const float rise=flat_roof ? (m.roof==RoofKind::FlatParapet?.6F:.15F) : std::tan(m.roof_pitch_deg*.01745329252F)*run;
        if (!std::isfinite(top) || !std::isfinite(rise) || top+foundation+rise>256.F)
            issue(p+".storeys","total height including foundation and roof exceeds 256 metres");
    }
    // Count the actual facade rather than guessing from floor count: repeated
    // floors and rails use arrays, while distinct openings need separate parts.
    // Reserve capacity for the independently integrated storefront/roof kits.
    if (issues.size()==initial) {
        try {
            AssetDocument trial; DocumentBuilder builder(trial,spec.seed,spec.tower_budget ? kTowerObjectLimit : kStandardObjectLimit); BuildingFrame frame;
            append_massing_and_facade(builder,spec,frame);
            signs::append_tenant_signs(builder,spec);
            std::uint64_t instances=0;
            for(const auto& object:trial.objects)
                instances+=static_cast<std::uint64_t>(object.array_count[0])*object.array_count[1]*object.array_count[2];
            if(trial.objects.size()>(spec.tower_budget ? kTowerObjectLimit : kStandardObjectLimit)-128U || instances>3584U)
                issue("$.masses","facade exceeds the object or instance budget after reserving 128 objects and 512 instances for kits; reduce masses, openings or storey groups");
        } catch(const std::exception&) {
            issue("$.masses","facade exceeds the object or material limit; reduce masses, openings or storey groups");
        }
    }
    return issues.size()==initial;
}
} // namespace metroplex::assets::procgen
