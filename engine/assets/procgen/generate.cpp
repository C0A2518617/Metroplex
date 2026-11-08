#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/procgen/signs_kit.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace metroplex::assets::procgen {
namespace {
constexpr const char* embedded_specs[] = {
#include "procgen_specs.inc"
    nullptr
};
std::filesystem::path spec_override() {
#ifdef _MSC_VER
    wchar_t* value=nullptr; std::size_t count=0;
    if(_wdupenv_s(&value,&count,L"METROPLEX_BUILDING_SPECS_DIR")!=0 || !value) return {};
    std::filesystem::path result(value); std::free(value); return result;
#else
    const char* value=std::getenv("METROPLEX_BUILDING_SPECS_DIR");
    return value?std::filesystem::path(value):std::filesystem::path{};
#endif
}
std::string utf8_path(const std::filesystem::path& path) {
    const auto value=path.u8string();
    std::string result; result.reserve(value.size());
    for(const auto c:value) result.push_back(static_cast<char>(c));
    return result;
}
std::uint64_t hash_id(std::string_view id,std::uint64_t value) {
    for(unsigned char c:id) { value^=c; value*=1099511628211ULL; }
    value ^= value>>30U; value*=0xbf58476d1ce4e5b9ULL; value^=value>>27U; value*=0x94d049bb133111ebULL; return value^(value>>31U);
}
AssetUuid identity(std::string_view id) {
    const auto a=hash_id(id,14695981039346656037ULL), b=hash_id(id,0x8fa3d8427b179143ULL);
    return {{{0x50474231U,static_cast<std::uint32_t>(a),static_cast<std::uint32_t>(a>>32U),static_cast<std::uint32_t>(b)}}};
}
GrowableBuildingUse use(Use v) {
    switch(v) {case Use::Residential:return GrowableBuildingUse::Residential; case Use::Commercial:return GrowableBuildingUse::Commercial; case Use::Office:return GrowableBuildingUse::Office; case Use::Industrial:return GrowableBuildingUse::Industrial;} return GrowableBuildingUse::None;
}
GrowableBuildingDensity density(Density v) {
    switch(v) {case Density::Low:return GrowableBuildingDensity::Low; case Density::Medium:return GrowableBuildingDensity::Medium; case Density::High:return GrowableBuildingDensity::High;} return GrowableBuildingDensity::Unspecified;
}
void appearance_variants(AssetDocument& doc,unsigned count) {
    for(unsigned i=0;i<count;++i) {
        AssetAppearanceVariant variant; variant.id="palette-"+std::to_string(i+1U); variant.name="Palette "+std::to_string(i+1U);
        for(std::size_t slot=0;slot<doc.materials.size();++slot) {
            const auto& original=doc.materials[slot];
            if(!(original.name.starts_with("[pg:wall-") || original.name.starts_with("[pg:trim]") || original.name.starts_with("[pg:roof-"))) continue;
            auto changed=original;
            constexpr std::array<std::array<float,3>,4> palette{{{{1.F,1.F,1.F}},{{1.03F,.98F,.92F}},{{.91F,.96F,1.02F}},{{1.02F,1.00F,.94F}}}};
            const auto& tint=palette[i%palette.size()];
            const float shade=1.F-.035F*static_cast<float>(i/4U);
            for(unsigned c=0;c<3;++c) changed.base_color[c]=std::clamp(original.base_color[c]*tint[c]*shade,0.F,1.F);
            variant.overrides.push_back({static_cast<std::uint16_t>(slot),std::move(changed)});
        }
        if(!variant.overrides.empty()) doc.appearances.push_back(std::move(variant));
    }
}
} // namespace
AssetDocument generate_building(const BuildingSpec& spec) {
    std::vector<ValidationIssue> issues;
    if(!validate_building_spec(spec,issues)) throw std::invalid_argument(issues.front().path+": "+issues.front().message);
    AssetDocument doc; doc.id=identity(spec.variant_index==0 ? spec.id : spec.id+"/variant/"+std::to_string(spec.variant_index)); doc.name=spec.name; doc.provenance="Metroplex procedural building: "+spec.id;
    doc.growable={true,use(spec.use),density(spec.density),spec.level,spec.lot_width,spec.lot_depth,spec.frontage,.85F,1.15F,"japan"};
    const auto generation_seed=spec.variant_index==0 ? spec.seed : hash_id(std::to_string(spec.variant_index),spec.seed);
    DocumentBuilder builder(doc,generation_seed); BuildingFrame frame; append_massing_and_facade(builder,spec,frame);
    if(spec.ground==GroundFloorKind::Shop || spec.ground==GroundFloorKind::ShopHouse || spec.ground==GroundFloorKind::Lobby || spec.ground==GroundFloorKind::Loading) append_storefront(builder,spec,frame);
    for(const auto& mass:spec.masses) {
        BuildingFrame roof_frame=frame; roof_frame.mass=&mass;
        roof_frame.eave_height=mass.base+(mass.base==0.F?(spec.use==Use::Residential && spec.density==Density::Low?.4F:.15F):0.F);
        for(const auto& storey:mass.storeys) roof_frame.eave_height+=storey.height*static_cast<float>(storey.count);
        roof_frame.roof_top=roof_frame.eave_height+((mass.roof==RoofKind::Flat || mass.roof==RoofKind::FlatParapet)?(mass.roof==RoofKind::FlatParapet?.6F:.15F):std::tan(mass.roof_pitch_deg*.01745329252F)*mass.width*.5F);
        roof_frame.sides={{{0,mass.x-mass.width*.5F,mass.x+mass.width*.5F,mass.z+mass.depth*.5F},{1,mass.x-mass.width*.5F,mass.x+mass.width*.5F,mass.z-mass.depth*.5F},{2,mass.z-mass.depth*.5F,mass.z+mass.depth*.5F,mass.x-mass.width*.5F},{3,mass.z-mass.depth*.5F,mass.z+mass.depth*.5F,mass.x+mass.width*.5F}}};
        append_roof(builder,spec,mass,roof_frame);
    }
    signs::append_tenant_signs(builder,spec);
    append_attachments(builder,spec,frame); append_decay_overlays(builder,spec,frame); appearance_variants(doc,spec.variants);
    std::string error; if(!validate(doc,&error)) throw std::runtime_error("generated building "+spec.id+": "+error);
    return doc;
}
std::vector<BuildingSpec> load_builtin_specs(std::vector<ValidationIssue>* output_issues) {
    std::vector<BuildingSpec> result; std::vector<ValidationIssue> local; auto& issues=output_issues?*output_issues:local; std::set<std::string> ids;
    const auto parse=[&](std::string_view content,const std::string& source) {
        BuildingSpec spec; std::vector<ValidationIssue> found;
        if(!parse_building_spec(content,spec,found)) { for(auto& issue:found) { issue.path=source+":"+issue.path; issues.push_back(std::move(issue)); } return; }
        if(!ids.insert(spec.id).second) { issues.push_back({source+":$.id","duplicate id; use a unique stable slug"}); return; }
        result.push_back(std::move(spec));
    };
    const auto override_dir=spec_override();
    if(!override_dir.empty()) {
        std::error_code ec; std::filesystem::directory_iterator it(override_dir,ec), end;
        if(ec) { issues.push_back({"METROPLEX_BUILDING_SPECS_DIR","cannot read directory: "+ec.message()}); return result; }
        std::vector<std::filesystem::path> paths;
        for(;it!=end;it.increment(ec)) { if(ec) break; if(it->is_regular_file(ec) && it->path().extension()==".json") paths.push_back(it->path()); if(ec) break; }
        if(ec) { issues.push_back({"METROPLEX_BUILDING_SPECS_DIR","cannot enumerate directory: "+ec.message()}); return {}; }
        std::sort(paths.begin(),paths.end());
        for(const auto& path:paths) {
            std::error_code size_error; const auto size=std::filesystem::file_size(path,size_error);
            if(size_error || size>1024U*1024U) { issues.push_back({utf8_path(path),"cannot read file or JSON exceeds 1 MiB"}); continue; }
            std::ifstream input(path,std::ios::binary);
            if(!input) { issues.push_back({utf8_path(path),"cannot read file"}); continue; }
            std::string content((std::istreambuf_iterator<char>(input)),{});
            if(input.bad()) { issues.push_back({utf8_path(path),"failed while reading file"}); continue; }
            parse(content,utf8_path(path.filename()));
        }
    } else for(std::size_t i=0;embedded_specs[i];++i) parse(embedded_specs[i],"embedded["+std::to_string(i)+"]");
    return result;
}
} // namespace metroplex::assets::procgen
