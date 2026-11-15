#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/procgen/signs_kit.h"
#include "engine/assets/procgen/night_signage.h"
#include "engine/assets/procgen/c_detail.h"
#include <algorithm>
#include <charconv>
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
#include "procgen_large_specs.inc"
constexpr const char* embedded_specs[] = {
#include "procgen_specs.inc"
    nullptr
};
constexpr std::string_view embedded_archived_specs[] = {
#include "procgen_specs_archive.inc"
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
void fit_street_objects(AssetDocument& doc,std::size_t first,const BuildingSpec& spec) {
    for(std::size_t i=first;i<doc.objects.size();++i) {
        auto& o=doc.objects[i];
        for(unsigned axis:{0U,2U}) {
            const float limit=(axis==0U?spec.lot_width:spec.lot_depth)*.5F-.001F;
            const float available=2.F*limit;
            float spread=static_cast<float>(o.array_count[axis]-1U)*o.array_spacing[axis];
            if(std::abs(spread)>available-.002F && o.array_count[axis]>1U) {
                o.array_spacing[axis]=std::copysign((available-.002F)/static_cast<float>(o.array_count[axis]-1U),spread);
                spread=static_cast<float>(o.array_count[axis]-1U)*o.array_spacing[axis];
            }
            float half=0.F;
            for(unsigned j=0;j<3;++j) { c_detail::P v{}; v[j]=o.dimensions[j]*.5F; half+=std::abs(c_detail::rotate(v,o.rotation_degrees)[axis]); }
            if(2.F*half+std::abs(spread)>available && half>0.F) {
                const float factor=std::max(.001F,(available-std::abs(spread))/(2.F*half));
                for(auto& d:o.dimensions) d*=factor;
                half*=factor;
            }
            o.position[axis]=std::clamp(o.position[axis],-limit+half-std::min(0.F,spread),limit-half-std::max(0.F,spread));
        }
    }
}
void appearance_variants(AssetDocument& doc,unsigned count) {
    for(unsigned i=0;i<count;++i) {
        AssetAppearanceVariant variant; variant.id="palette-"+std::to_string(i+1U); variant.name="Palette "+std::to_string(i+1U);
        for(std::size_t slot=0;slot<doc.materials.size();++slot) {
            const auto& original=doc.materials[slot];
            const bool tower_frame=original.name.find("tower frame")!=std::string::npos;
            const bool tower_guard=original.name.find("tower guard glass")!=std::string::npos;
            if(!(original.name.starts_with("[pg:wall-") || original.name.starts_with("[pg:trim]") || original.name.starts_with("[pg:roof-") || tower_guard)) continue;
            auto changed=original;
            constexpr std::array<std::array<float,3>,4> palette{{{{1.F,1.F,1.F}},{{1.03F,.98F,.92F}},{{.91F,.96F,1.02F}},{{1.02F,1.00F,.94F}}}};
            const auto& tint=palette[i%palette.size()];
            const float shade=1.F-.035F*static_cast<float>(i/4U);
            for(unsigned c=0;c<3;++c) changed.base_color[c]=std::clamp(original.base_color[c]*tint[c]*shade,0.F,1.F);
            if (tower_frame || tower_guard) {
                constexpr std::array<std::array<float,3>,3> frames{{{{.62F,.57F,.48F}},{{.11F,.12F,.13F}},{{.72F,.76F,.78F}}}};
                constexpr std::array<std::array<float,3>,3> guards{{{{.25F,.22F,.18F}},{{.055F,.065F,.075F}},{{.10F,.16F,.20F}}}};
                const auto& chosen=tower_frame?frames[i%3U]:guards[i%3U];
                for (unsigned c=0;c<3;++c) changed.base_color[c]=chosen[c];
            }
            variant.overrides.push_back({static_cast<std::uint16_t>(slot),std::move(changed)});
        }
        if(!variant.overrides.empty()) doc.appearances.push_back(std::move(variant));
    }
}

void tower_appearances(AssetDocument& doc, const std::vector<TowerPalette>& palettes) {
    const auto rgb=[](const std::string& hex) {
        unsigned value=0;
        std::from_chars(hex.data()+1,hex.data()+hex.size(),value,16);
        return std::array{float((value>>16U)&255U)/255.F,float((value>>8U)&255U)/255.F,
            float(value&255U)/255.F};
    };
    for (const auto& palette : palettes) {
        AssetAppearanceVariant appearance{palette.id,palette.name,palette.weight,{}};
        const auto main=rgb(palette.main), accent=rgb(palette.accent), podium=rgb(palette.podium);
        const auto glass=rgb(palette.glass), roof=rgb(palette.roof);
        for (std::size_t slot=0; slot<doc.materials.size(); ++slot) {
            auto material=doc.materials[slot];
            std::string_view name=material.name;
            name.remove_prefix(name.find(' ')+1U);
            if (const auto suffix=name.find(" #"); suffix!=std::string_view::npos) name=name.substr(0,suffix);
            std::array<float,3> tint;
            if (name=="tower facade wall" || name=="tower exterior" || name=="tower frame") {
                tint=main;
            } else if (name=="champagne tower verticals" || name=="bronze balcony cap" ||
                name=="champagne crown blade" || name=="satin bronze entrance fittings" ||
                name=="Champagne bronze" || name=="sash and trim") {
                tint=accent;
            } else if (name=="tower recessed bronze reveals") {
                for (unsigned c=0; c<3; ++c) tint[c]=.60F*accent[c];
            } else if (name=="tower guard glass") {
                for (unsigned c=0; c<3; ++c) tint[c]=.75F*std::lerp(glass[c],accent[c],.24F);
            } else if (name=="tower glazing") {
                tint=glass;
                material.reflectivity=palette.glass_reflectivity;
            } else if (material.texture=="jp_tower_podium_granite_v01" &&
                (name=="precast" || name=="tower podium cap")) {
                tint=podium;
            } else if (name=="waterproof membrane" || name=="tower crown louver" || name=="crown concrete") {
                tint=roof;
            } else continue;
            std::copy(tint.begin(),tint.end(),material.base_color.begin());
            appearance.overrides.push_back({static_cast<std::uint16_t>(slot),std::move(material)});
        }
        doc.appearances.push_back(std::move(appearance));
    }
    for (const auto& entry : doc.appearances.front().overrides)
        doc.materials[entry.slot]=entry.material;
}
} // namespace
std::uint8_t presentation_storey_bucket(std::uint16_t floors) noexcept {
    if (floors <= 2U || floors >= 40U) return 0U;
    if (floors <= 8U) return static_cast<std::uint8_t>(floors);
    if (floors <= 10U) return 9U;
    if (floors <= 13U) return 12U;
    if (floors <= 20U) return 17U;
    if (floors <= 30U) return 25U;
    return 35U;
}

BuildingSpec presentation_storeys(const BuildingSpec& source, std::uint16_t floors) {
    auto result = source;
    const auto bucket = presentation_storey_bucket(floors);
    if (!bucket || result.masses.empty()) return result;
    // Select the tallest mass in the unmodified, fitted site. Other masses are
    // left intact: changing their base would move setbacks and site geometry.
    const auto fitted = prepare_building_site(source);
    const auto top = [](const MassSpec& mass) {
        float height = mass.base;
        for (const auto& s : mass.storeys) height += s.height * s.count;
        return height;
    };
    const auto tallest = std::max_element(fitted.masses.begin(), fitted.masses.end(),
        [&](const auto& a, const auto& b) { return top(a) < top(b); });
    const auto index = static_cast<std::size_t>(tallest - fitted.masses.begin());
    auto& mass = result.masses[index];
    if (mass.storeys.empty()) return result;
    // A single group includes the ground floor. Split it before changing the
    // repeating upper floors, retaining the original ground-floor treatment.
    if (mass.storeys.size() == 1U || mass.storeys.front().count > 1U) {
        auto upper = mass.storeys.front();
        mass.storeys.front().count = 1U;
        upper.count = std::max<std::uint8_t>(1U, static_cast<std::uint8_t>(upper.count - 1U));
        mass.storeys.insert(mass.storeys.begin() + 1, std::move(upper));
    }
    // A separate last group can be a crown or roof floor. Prefer interior
    // groups where available; two-group specs use the upper group as usual.
    const auto repeat_end = mass.storeys.size() > 2U ? mass.storeys.end() - 1 : mass.storeys.end();
    auto repeat = std::max_element(mass.storeys.begin() + 1, repeat_end,
        [](const auto& a, const auto& b) { return a.count < b.count; });
    unsigned fixed = 0U;
    float fixed_height = mass.base;
    for (auto it = mass.storeys.begin(); it != mass.storeys.end(); ++it) {
        if (it == repeat) continue;
        fixed += it->count;
        fixed_height += it->height * it->count;
    }
    repeat->height = std::max(3.0F, repeat->height);
    const float roof_rise = c_detail::flat(mass) ? (mass.roof == RoofKind::FlatParapet ? .6F : .15F)
        : mass.roof == RoofKind::RearShed ? c_detail::rear_shed_rise(*tallest)
        : std::tan(mass.roof_pitch_deg * .01745329252F) * tallest->width * .5F;
    const float foundation = mass.base == 0.F ? ground_foundation_height(source) : 0.F;
    const float height_limit = 8.F * std::min(tallest->width, tallest->depth) - roof_rise - foundation;
    const auto allowed = static_cast<unsigned>(std::max(1.F,
        std::floor((height_limit - fixed_height) / repeat->height)));
    const auto wanted = bucket > fixed ? static_cast<unsigned>(bucket) - fixed : 1U;
    repeat->count = static_cast<std::uint8_t>(std::min({wanted, allowed, 32U}));
    return result;
}

BuildingSpec prepare_building_site(const BuildingSpec& source) {
    BuildingSpec spec=source;
    if(spec.masses.empty()) return spec;
    if (spec.street_wall && (spec.use==Use::Commercial || spec.use==Use::Office)) {
        float left=spec.lot_width*.5F, right=-left, front=-spec.lot_depth*.5F;
        for(const auto& m:spec.masses) {
            left=std::min(left,m.x-m.width*.5F); right=std::max(right,m.x+m.width*.5F);
            front=std::max(front,m.z+m.depth*.5F);
        }
        const float scale=spec.lot_width/(right-left), middle=(right+left)*.5F;
        const float dz=spec.lot_depth*.5F-front;
        for(auto& m:spec.masses) {
            m.x=(m.x-middle)*scale; m.width*=scale; m.z+=dz; m.eave=0.F;
            for(auto& floor:m.storeys) if(floor.balcony!=BalconyKind::Continuous &&
                m.z+m.depth*.5F+floor.balcony_depth>spec.lot_depth*.5F)
                floor.balcony=BalconyKind::None;
        }
    } else if (!spec.attachments.house_details && spec.use==Use::Residential && spec.density==Density::Low && spec.lot_width>=5.F && spec.lot_depth>=7.F) {
        float left=spec.lot_width*.5F, right=-left, side=.65F;
        if(spec.attachments.outer_stair && spec.attachments.outer_stair->side>=2) side=std::max(side,spec.attachments.outer_stair->width+.18F);
        for(const auto& m:spec.masses) {
            left=std::min(left,m.x-m.width*.5F); right=std::max(right,m.x+m.width*.5F);
            side=std::max(side,m.eave+.05F);
        }
        const float available=spec.lot_width-2.F*side, span=right-left;
        if(available>0.F && span>0.F) {
            const float scale=available/span, middle=(right+left)*.5F;
            bool fits=true;
            for(const auto& m:spec.masses) {
                const float width=m.width*scale;
                if(width<2.F || m.corner_cut>width*.24F ||
                    (m.gallery_units && (width-2.F*m.corner_cut-.7F)/static_cast<float>(m.gallery_units)<1.2F)) fits=false;
                for(const auto& floor:m.storeys) if(floor.window_width>width-.4F) fits=false;
                for(const auto& entry:m.loading_entrances) if(entry.side<2U) {
                    const float total=entry.width*static_cast<float>(entry.count)+.25F*static_cast<float>(entry.count-1U);
                    if(std::abs(entry.position)+total*.5F>width*.5F-m.corner_cut-.15F) fits=false;
                }
            }
            if(fits) for(auto& m:spec.masses) {m.x=(m.x-middle)*scale; m.width*=scale;}
        }
        if(spec.masses.size()==1U && spec.masses.front().base==0.F) {
            auto& m=spec.masses.front();
            float back=std::max(.65F,m.eave+.05F);
            if(spec.attachments.outer_stair && spec.attachments.outer_stair->side==1) back=std::max(back,spec.attachments.outer_stair->width+.18F);
            for(const auto& floor:m.storeys) if(floor.balcony==BalconyKind::Continuous && !floor.gallery_front) back=std::max(back,floor.balcony_depth+.10F);
            float front=std::max(1.5F,m.eave+.1F);
            if(spec.attachments.outer_stair && spec.attachments.outer_stair->side==0) front=std::max(front,spec.attachments.outer_stair->width+.18F);
            for(const auto& floor:m.storeys) if(floor.balcony!=BalconyKind::None && (floor.balcony!=BalconyKind::Continuous || floor.gallery_front))
                front=std::max(front,(floor.balcony_boxes?floor.box_depth:floor.balcony_depth)+.10F);
            if(spec.lot_depth>=m.depth+back+3.2F && (spec.site_carport.value_or(spec.seed%2U==0U))) front=std::max(front,3.2F);
            const float available_depth=spec.lot_depth-front-back;
            if (available_depth>m.depth) m.depth=std::min(available_depth,m.depth*1.25F);
            if(m.depth+front+back<=spec.lot_depth) m.z=spec.lot_depth*.5F-front-m.depth*.5F;
        }
    }
    return spec;
}
AssetDocument generate_building(const BuildingSpec& source, SiteDiagnostics* diagnostics) {
    if (diagnostics) *diagnostics = SiteDiagnostics{};
    std::vector<ValidationIssue> issues;
    if(!validate_building_spec(source,issues)) throw std::invalid_argument(issues.front().path+": "+issues.front().message);
    const BuildingSpec spec=prepare_building_site(source);
    AssetDocument doc; doc.id=identity(spec.variant_index==0 ? spec.id : spec.id+"/variant/"+std::to_string(spec.variant_index)); doc.name=spec.name; doc.provenance="Metroplex procedural building: "+spec.id;
    // The shrine bypasses procedural meshes. Carry its renderer version in the
    // provenance while retaining revision zero for the editable document.
    if (spec.id=="arch-ka-shrine" && spec.revision>=2U) doc.provenance+="@courtyard";
    doc.growable={true,use(spec.use),density(spec.density),spec.level,spec.lot_width,spec.lot_depth,spec.frontage,.85F,1.15F,"japan"};
    const auto generation_seed=spec.variant_index==0 ? spec.seed : hash_id(std::to_string(spec.variant_index),spec.seed);
    DocumentBuilder builder(doc,generation_seed,spec.tower_budget ? kTowerObjectLimit : kStandardObjectLimit); BuildingFrame frame; append_massing_and_facade(builder,spec,frame,diagnostics);
    if(spec.ground==GroundFloorKind::Shop || spec.ground==GroundFloorKind::ShopHouse || spec.ground==GroundFloorKind::Lobby || spec.ground==GroundFloorKind::Loading) {
        const auto first=doc.objects.size(); append_storefront(builder,spec,frame);
        if(spec.street_wall) fit_street_objects(doc,first,spec);
    }
    for(const auto& mass:spec.masses) {
        BuildingFrame roof_frame=frame; roof_frame.mass=&mass;
        roof_frame.eave_height=mass.base+(mass.base==0.F?ground_foundation_height(spec):0.F);
        for(const auto& storey:mass.storeys) roof_frame.eave_height+=storey.height*static_cast<float>(storey.count);
        const bool rotated_gable=mass.roof==RoofKind::Gable && !mass.roof_ridge.empty() &&
            ((mass.roof_ridge=="long") == (mass.width>mass.depth));
        const float rise=c_detail::flat(mass)?(mass.roof==RoofKind::FlatParapet?.6F:.15F)
            : mass.roof==RoofKind::RearShed?c_detail::rear_shed_rise(mass)
            : std::tan(mass.roof_pitch_deg*.01745329252F)*(rotated_gable?mass.depth:mass.width)*.5F;
        roof_frame.roof_top=roof_frame.eave_height+rise;
        roof_frame.sides={{{0,mass.x-mass.width*.5F,mass.x+mass.width*.5F,mass.z+mass.depth*.5F},{1,mass.x-mass.width*.5F,mass.x+mass.width*.5F,mass.z-mass.depth*.5F},{2,mass.z-mass.depth*.5F,mass.z+mass.depth*.5F,mass.x-mass.width*.5F},{3,mass.z-mass.depth*.5F,mass.z+mass.depth*.5F,mass.x+mass.width*.5F}}};
        append_roof(builder,spec,mass,roof_frame);
    }
    author_dining_tower_signage(builder,spec,frame);
    const auto first_tenant_sign=doc.objects.size(); signs::append_tenant_signs(builder,spec);
    if(spec.street_wall) fit_street_objects(doc,first_tenant_sign,spec);
    append_gallery_stairs(builder,spec);
    append_attachments(builder,spec,frame,diagnostics); append_decay_overlays(builder,spec,frame);
    append_site_life(builder,spec,frame,diagnostics); append_hedge_cards(builder);
    if (spec.tower_palettes.empty()) appearance_variants(doc,spec.variants);
    else tower_appearances(doc,spec.tower_palettes);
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
std::vector<BuildingSpec> load_archived_specs() {
    std::vector<BuildingSpec> result;
    result.reserve(std::size(embedded_archived_specs));
    for (const auto json : embedded_archived_specs) {
        BuildingSpec spec;
        std::vector<ValidationIssue> issues;
        if (!parse_building_spec(json, spec, issues))
            throw std::runtime_error("Invalid archived building spec: " + issues.front().path +
                ": " + issues.front().message);
        result.push_back(std::move(spec));
    }
    return result;
}
} // namespace metroplex::assets::procgen
