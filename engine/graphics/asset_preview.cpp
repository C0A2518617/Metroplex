#include "engine/graphics/asset_preview.h"
#include "engine/graphics/reference_batch/shrine.h"
#include "engine/graphics/building_surface_texture.h"
#include "engine/graphics/asset_sky_visibility.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/core/log.h"

#include "engine/assets/material_runtime.h"
#include "engine/assets/procgen/night_signage.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/industrial_interiors.h"
#include "engine/assets/grocery_hybrid_materials.h"
#include "engine/assets/grocery_market_lettering.h"
#include "shaders/retail_operations.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "shaders/retail_surface_wear.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <limits>
#include <optional>
#include <sstream>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
struct PreviewTextureContext {
    std::filesystem::path root;
    assets::TextureRegistry registry;
    std::unordered_map<std::string, std::size_t> aliases;
    bool ready = false;
};
namespace { thread_local PreviewTextureContext* active_preview_textures = nullptr; }

AssetPreviewTextureScope::AssetPreviewTextureScope()
    : context_(std::make_unique<PreviewTextureContext>()), previous_(active_preview_textures) {
    active_preview_textures = context_.get();
}
AssetPreviewTextureScope::~AssetPreviewTextureScope() { active_preview_textures = previous_; }

namespace {
bool reference_lettering(std::string_view path){
    return path=="models/high_commercial/45_letters_v3.obj" ||
        path=="models/high_commercial/45_letters_polish_v4.obj" ||
        (path.starts_with("models/high_commercial/") && path.ends_with("_letters_flash_v3.obj")) ||
        path=="models/high_commercial/46_letters_polish_v4.obj" ||
        (path.starts_with("models/medium_commercial/") && path.ends_with("_letters_v3.obj")) ||
        (path.starts_with("models/daily_shops/reference_") && path.ends_with(".obj"));
}

constexpr float radians_per_degree = 0.01745329251994329577F;
struct Point { float x=0, y=0, z=0; };
struct ObjVertex { Point p{}; };
struct ObjNormal { Point n{}; };
struct ObjUv { float u=0, v=0; };
struct ObjFace {
    std::array<int, 3> vertex{};
    std::array<int, 3> normal{};
    std::array<int, 3> uv{};
};

void fail(std::string* error, const char* message) { if (error != nullptr) *error = message; }
bool finite(Point point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

bool safe_relative(const std::filesystem::path& path) {
    return !path.empty() && !path.is_absolute() &&
        std::find(path.begin(), path.end(), "..") == path.end();
}
bool contained(const std::filesystem::path& root, const std::filesystem::path& path) {
    auto root_it = root.begin(), path_it = path.begin();
    for (; root_it != root.end() && path_it != path.end(); ++root_it, ++path_it)
        if (*root_it != *path_it) return false;
    return root_it == root.end();
}

std::optional<std::uint32_t> storefront_glazing_family(
    const assets::AssetMaterialSlot& material) noexcept {
    constexpr std::array<std::string_view,4U> names{
        "Storefront glazing: grocery","Storefront glazing: cafe",
        "Storefront glazing: laundry","Storefront glazing: retail"};
    if (!material.texture.empty() ||
        material.alpha_mode!=assets::AssetAlphaMode::Opaque) return {};
    const auto found=std::find(names.begin(),names.end(),std::string_view{material.name});
    if (found==names.end()) return {};
    return static_cast<std::uint32_t>(found-names.begin());
}

std::optional<std::uint32_t> photographic_interior_family(
    const assets::AssetMaterialSlot& material) noexcept {
    if((material.texture!="industrial_workshop_interior_daynight_v01" &&
        material.texture!="industrial_workshop_rooms_a_v02" &&
        material.texture!="industrial_workshop_rooms_b_v02" &&
        material.texture!="industrial_workshop_rooms_c_v02" &&
        !std::any_of(assets::industrial_interiors::indices.begin(),assets::industrial_interiors::indices.end(),
            [&](const auto slot){return material.texture==assets::industrial_interiors::texture(slot);})) ||
        material.alpha_mode!=assets::AssetAlphaMode::Opaque)return {};
    if(material.name=="Photographic interior: workshop rear wall")return 2U;
    if(material.name.starts_with("Photographic interior: office"))return 0U;
    if(material.name.starts_with("Photographic interior: workshop"))return 1U;
    return {};
}

bool commercial_photograph(const assets::AssetMaterialSlot& material) noexcept {
    return (material.name.starts_with("Commercial photograph: ") || material.name.starts_with("Commercial graphic: ")) && !material.texture.empty() &&
        (material.alpha_mode==assets::AssetAlphaMode::Opaque || material.alpha_mode==assets::AssetAlphaMode::Mask);
}
bool commercial_repeating_texture(const assets::AssetMaterialSlot& material) noexcept {
    return material.name.starts_with("Commercial repeating texture: ") && !material.texture.empty() && material.alpha_mode==assets::AssetAlphaMode::Opaque;
}

Point rotate_xyz(Point point, const std::array<float, 3>& degrees) noexcept {
    const float cx=std::cos(degrees[0]*radians_per_degree), sx=std::sin(degrees[0]*radians_per_degree);
    const float cy=std::cos(degrees[1]*radians_per_degree), sy=std::sin(degrees[1]*radians_per_degree);
    const float cz=std::cos(degrees[2]*radians_per_degree), sz=std::sin(degrees[2]*radians_per_degree);
    Point x{point.x, point.y*cx-point.z*sx, point.y*sx+point.z*cx};
    Point y{x.x*cy+x.z*sy, x.y, -x.x*sy+x.z*cy};
    return {y.x*cz-y.y*sz, y.x*sz+y.y*cz, y.z};
}

Point document_transform(Point point, const assets::AssetDocument& document) noexcept {
    const float angle=document.transform.orientation_degrees*radians_per_degree;
    const float c=std::cos(angle), s=std::sin(angle), scale=document.transform.size;
    const float x=point.x*scale, z=point.z*scale;
    return {x*c-z*s, point.y*scale+document.transform.ground_offset, x*s+z*c};
}

std::uint32_t material_flags(const assets::AssetMaterialSlot* material,
    std::uint32_t encoded_texture) noexcept {
    const auto quantize=[](float value,float maximum){return static_cast<std::uint32_t>(
        std::lround(std::clamp(value,0.0F,maximum)*255.0F/maximum));};
    const auto reflectivity=quantize(material==nullptr?0.2F:material->reflectivity,1.0F);
    const auto roughness=quantize(material==nullptr?0.65F:material->roughness,1.0F);
    const auto emission=quantize(material==nullptr?0.0F:material->emission,1.0F);
    return 0x80000000U | reflectivity | (roughness<<8U) | (emission<<16U) |
        ((encoded_texture&0x7fU)<<24U);
}

std::uint32_t asset_material_flags(const assets::AssetMaterialSlot* material, bool grocery_bag=false) noexcept {
    if (material == nullptr) return 0U;
    const auto cutoff = static_cast<std::uint32_t>(std::lround(
        std::clamp(material->alpha_cutoff, 0.0F, 1.0F) * 255.0F));
    std::uint32_t flags=(material->alpha_mode == assets::AssetAlphaMode::Mask ? 1U : 0U) |
        (material->double_sided ? 2U : 0U) | (cutoff << 8U);
    if (const auto storefront=storefront_glazing_family(*material)) {
        flags|=storefront_glazing_material_marker|
            (*storefront<<storefront_glazing_family_shift);
    }
    // Same family bits, disjoint texture domain: storefronts are untextured;
    // photographic interiors require the dedicated atlas at encoded slice 127.
    if(const auto room=photographic_interior_family(*material))
        flags|=storefront_glazing_material_marker|(*room<<storefront_glazing_family_shift);
    if(assets::grocery_hybrid::produce_cell(*material))
        flags|=storefront_glazing_material_marker|(3U<<storefront_glazing_family_shift);
    if(const auto column=assets::grocery_hybrid::interior_column(*material))
        flags|=storefront_glazing_material_marker|(*column<<storefront_glazing_family_shift);
    if(commercial_photograph(*material)||commercial_repeating_texture(*material))flags|=storefront_glazing_material_marker;
    if ((material->name=="Architectural clear glazing" || material->name=="Reference clear glazing" ||
        material->name=="[pg:shop-glass] recessed lobby clear glazing" ||
        (grocery_bag && material->name=="Protected merchandising clear plastic bag")) && material->texture.empty() &&
        material->alpha_mode==assets::AssetAlphaMode::Opaque)
        flags|=clear_glazing_material_marker;
    if (material->texture.empty() && material->alpha_mode==assets::AssetAlphaMode::Opaque) {
        if (material->name.starts_with("Metropolitan public glazing"))
            flags |= architectural_lighting_material_marker | public_glazing_material_marker;
        else if (material->name.starts_with("Metropolitan continuous emission"))
            flags |= architectural_lighting_material_marker;
        else if (material->name.starts_with(assets::procgen::building_sign_light_material))
            flags |= authored_sign_light_marker;
    }
    // Explicit authoring semantic: paint remains a dielectric material.
    if(material->name.starts_with("Architectural bare metal: ") && material->texture.empty() &&
        material->alpha_mode==assets::AssetAlphaMode::Opaque)
        flags|=authored_bare_metal_marker;
    return flags;
}

AuthoredBuildingMaterial procgen_material(const assets::AssetMaterialSlot* material) noexcept {
    if (!material) return AuthoredBuildingMaterial::Unknown;
    using M=AuthoredBuildingMaterial;
    // Roof metal is paintable roof; ordinary metal stays equipment. The
    // original roughness/reflectivity are encoded independently.
    constexpr std::array classes{M::Plaster,M::Siding,M::Tile,M::Concrete,M::Wood,
        M::Trim,M::WindowGlass,M::ShopGlass,M::Trim,M::RoofTile,M::Roof,M::Roof,
        M::Roof,M::Metal,M::Sign,M::Trim,M::Sign,M::Ground,M::Vegetation,M::Boards};
    for (std::size_t i=0;i<classes.size();++i)
        if (material->name.starts_with(assets::procgen::kSemanticTag[i])) return classes[i];
    return M::Unknown;
}

unsigned default_material_image(const assets::AssetMaterialSlot& material) {
    std::string name = material.name;
    for (auto& c : name) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto has = [&](std::initializer_list<std::string_view> words) {
        return std::any_of(words.begin(), words.end(), [&](auto word) { return name.find(word) != std::string::npos; });
    };
    if (has({"glass", "glazing", "polycarbonate", "pane"})) return surface_glass;
    if (has({"brick"})) return surface_brick;
    if (has({"asphalt", "tarmac"})) return surface_asphalt;
    if (has({"lawn", "grass", "leaf", "shrub", "hedge", "foliage"})) return surface_lawn;
    if (has({"gravel", "pebble", "ballast"})) return surface_gravel;
    if (has({"soil", "earth", "sand", "mulch"})) return surface_earth;
    if (has({"slate", "shingle"})) return surface_slate;
    if (has({"corrugated", "standing seam", "roof-metal", "metal roof"})) return surface_metal_roof;
    if (has({"cardboard", "carton"})) return surface_cardboard;
    if (has({"timber", "wood", "cedar", "plywood", "boarded"})) return surface_wood;
    if (has({"plaster", "mortar", "stucco", "rendered wall"})) return surface_plaster;
    if (has({"tile", "ceramic", "siding"})) return surface_tile;
    if (has({"stainless", "bare metal", "aluminum", "aluminium", "galvanized"})) return surface_steel;
    if (has({"metal", "steel", "sash", "trim", "louver"})) return surface_painted_metal;
    if (has({"plastic", "rubber", "vinyl", "sealant", "upholstery"})) return surface_plastic;
    if (has({"sign", "emission", "label", "letter", "white", "stripe"})) return surface_paint;
    switch (procgen_material(&material)) {
    case AuthoredBuildingMaterial::WindowGlass: case AuthoredBuildingMaterial::ShopGlass: return surface_glass;
    case AuthoredBuildingMaterial::Plaster: return surface_plaster;
    case AuthoredBuildingMaterial::Siding: case AuthoredBuildingMaterial::Tile:
    case AuthoredBuildingMaterial::RoofTile: return surface_tile;
    case AuthoredBuildingMaterial::Wood: case AuthoredBuildingMaterial::Boards: return surface_wood;
    case AuthoredBuildingMaterial::Vegetation: return surface_lawn;
    case AuthoredBuildingMaterial::Metal: return surface_steel;
    case AuthoredBuildingMaterial::Trim: case AuthoredBuildingMaterial::Sign: return surface_paint;
    default: return surface_concrete;
    }
}

bool resolve_texture_slots(const std::filesystem::path& root,
    const assets::AssetDocument& document, std::vector<std::uint32_t>& slots,
    std::string* error) {
    slots.assign(document.materials.size(),0U);
    for (std::size_t i=0; i<document.materials.size(); ++i)
        if (document.materials[i].texture.empty() || document.objects.empty())
            slots[i]=default_material_image(document.materials[i]);
    if (std::none_of(document.materials.begin(),document.materials.end(),
        [](const auto& material){return !material.texture.empty();})) return true;
    assets::TextureRegistry local_registry;
    auto* registry = &local_registry;
    std::string manifest_error;
    auto* context = active_preview_textures;
    bool loaded = false;
    if (context != nullptr) {
        if (!context->ready || context->root != root) {
            context->ready = false;
            context->aliases.clear();
            if (context->registry.load_manifest(root/"textures/buildings/textures.manifest",&manifest_error)) {
                context->root = root;
                const auto& definitions = context->registry.definitions();
                for (std::size_t i=0; i<definitions.size(); ++i) {
                    const auto& texture = definitions[i];
                    if (texture.id == assets::fallback_texture_id) continue;
                    // try_emplace preserves the original lowest-ID match when aliases collide.
                    context->aliases.try_emplace(texture.name, i);
                    context->aliases.try_emplace(texture.source_path.filename().string(), i);
                    context->aliases.try_emplace(texture.source_path.stem().string(), i);
                }
                context->ready = true;
            }
        }
        loaded = context->ready;
        registry = &context->registry;
    } else loaded = local_registry.load_manifest(root/"textures/buildings/textures.manifest",&manifest_error);
    if (!loaded) {
        // Version-2 OBJ assets stored texture metadata without requiring a
        // texture registry. Keep those published revisions renderable.
        if (document.objects.empty()) return true;
        if (error != nullptr) *error="building texture manifest unavailable: "+manifest_error;
        return false;
    }
    for (std::size_t material_index=0;material_index<document.materials.size();++material_index) {
        const auto& requested=document.materials[material_index].texture;
        if (requested.empty()) continue;
        bool found=false;
        const auto& definitions = registry->definitions();
        const auto alias = context != nullptr ? context->aliases.find(requested) :
            std::unordered_map<std::string, std::size_t>::const_iterator{};
        const std::size_t first = context != nullptr && alias != context->aliases.end() ? alias->second : 0U;
        const std::size_t last = context != nullptr ?
            (alias != context->aliases.end() ? first+1U : 0U) : definitions.size();
        for (std::size_t texture_index=first; texture_index<last; ++texture_index) {
            const auto& texture=definitions[texture_index];
            if (texture.id==assets::fallback_texture_id) continue;
            const bool match=texture.name==requested || texture.source_path.filename().string()==requested ||
                texture.source_path.stem().string()==requested;
            if (match) {
                std::error_code ec;
                if (!std::filesystem::is_regular_file(texture.source_path,ec) || ec) {
                    if (document.objects.empty()) { found=true; break; }
                    if (error != nullptr) *error="missing texture: "+requested;
                    return false;
                }
                if (texture.id>authored_texture_id_mask) {
                    fail(error,"building texture ID exceeds the 20-bit render range");return false;
                }
                const auto& grocery_material=document.materials[material_index];
                // These two legacy IDs select dedicated UV crops/day-night
                // shading. Their opaque, named-family contract is independent
                // of the old seven-bit packing limit and must remain explicit.
                const bool produce_atlas=texture.id==assets::grocery_hybrid::produce_encoded_texture ||
                    texture.name==assets::grocery_hybrid::produce_texture ||
                    requested==assets::grocery_hybrid::produce_texture;
                const bool interior_atlas=texture.id==assets::grocery_hybrid::interior_encoded_texture ||
                    texture.name==assets::grocery_hybrid::interior_texture ||
                    requested==assets::grocery_hybrid::interior_texture;
                const bool procedural_material = grocery_material.name.starts_with("[pg:");
                if(!procedural_material && ((produce_atlas && (texture.id!=assets::grocery_hybrid::produce_encoded_texture ||
                    !assets::grocery_hybrid::produce_cell(grocery_material))) ||
                   (interior_atlas && (texture.id!=assets::grocery_hybrid::interior_encoded_texture ||
                    !assets::grocery_hybrid::interior_column(grocery_material))))) {
                    fail(error,"grocery photographic material contract mismatch");return false;
                }
                // IDs 128..176 retain the pre-extension authoring contract.
                // New generic materials use their stable IDs beyond that
                // reserved range, independently of manifest row ordering.
                if(!procedural_material && texture.id>=128U && texture.id<=authored_texture_legacy_count &&
                    !photographic_interior_family(grocery_material) &&
                    !assets::grocery_hybrid::photographic(grocery_material) &&
                    !commercial_photograph(grocery_material) &&
                    !commercial_repeating_texture(grocery_material)) {
                    fail(error,"legacy building photographic material contract mismatch");return false;
                }
                slots[material_index]=static_cast<std::uint32_t>(texture.id);
                found=true;
                break;
            }
        }
        if (!found) {
            if (document.objects.empty()) continue;
            if (error != nullptr) *error="unknown building texture: "+requested;
            return false;
        }
    }
    return true;
}

bool append_quad(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const std::vector<std::uint32_t>& texture_slots, std::uint16_t material_index,
    const std::array<Point,4>& local, float repeat_u, float repeat_v,
    AssetPreviewLimits limits, std::string* error) {
    if (mesh.vertices.size()+4U>limits.max_vertices || mesh.indices.size()+6U>limits.max_indices) {
        fail(error,"preview geometry limit exceeded"); return false;
    }
    const auto* material=material_index<document.materials.size()?&document.materials[material_index]:nullptr;
    const auto encoded=material_index<texture_slots.size()?texture_slots[material_index]:0U;
    auto flags=material_flags(material,encoded);
    auto asset_flags=asset_material_flags(material,
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;")));
    const auto explicit_texture=authored_texture_needs_explicit_id(encoded,asset_flags)?encoded:0U;
    if(explicit_texture!=0U)flags&=0x80ffffffU;
    else if(encoded>127U)asset_flags|=photographic_texture_high_bit_marker;
    if ((encoded >= 15U && encoded <= 22U) || procgen_material(material)==AuthoredBuildingMaterial::WindowGlass ||
        procgen_material(material)==AuthoredBuildingMaterial::ShopGlass) {
        // Window quads reset UVs to zero. Give each authored opening a stable
        // identity instead of synchronizing every room on the same facade.
        // Bits 2..7 are reserved here only for authored window materials;
        // alpha mode (0..1) and cutoff (8..15) remain untouched.
        Point center{};
        for (const auto& p : local) {
            center.x += p.x * .25F;
            center.y += p.y * .25F;
            center.z += p.z * .25F;
        }
        std::uint32_t seed = 2166136261U;
        for (const auto coordinate : {center.x, center.y, center.z}) {
            seed ^= std::bit_cast<std::uint32_t>(coordinate);
            seed *= 16777619U;
            seed ^= seed >> 16U;
        }
        asset_flags |= (seed & 63U) << 2U;
    }
    std::array<std::array<float,2>,4> uv{{{0,repeat_v},{repeat_u,repeat_v},{repeat_u,0},{0,0}}};
    // A tagged wall's V origin is the document ground plane. This preserves
    // the existing texture repeat while making height above ground recoverable
    // from UV/world derivatives after placement on elevated terrain.
    const auto pg_class=procgen_material(material);
    if (material && pg_class>=AuthoredBuildingMaterial::Plaster && pg_class<=AuthoredBuildingMaterial::Wood) {
        float min_y=local[0].y,max_y=local[0].y;
        for (const auto& point:local) { min_y=std::min(min_y,point.y); max_y=std::max(max_y,point.y); }
        if (max_y-min_y>.001F) for (std::size_t i=0;i<4U;++i)
            uv[i][1]=-local[i].y/material->texture_scale_m;
    }
    if(material && commercial_photograph(*material))uv={{{1,1},{0,1},{0,0},{1,0}}};
    if(material && commercial_photograph(*material)){
        const auto tag=material->name.find("[atlas:");
        if(tag!=std::string::npos){unsigned columns=0,rows=0,cell=0;char first=0,second=0;
            std::istringstream input(material->name.substr(tag+7));input>>columns>>first>>rows>>second>>cell;
            if(input && first==':' && second==':' && columns>0 && rows>0 && columns<=16 && rows<=16 && cell<columns*rows)
                for(auto& coordinate:uv){coordinate[0]=(float(cell%columns)+coordinate[0])/float(columns);coordinate[1]=(float(cell/columns)+coordinate[1])/float(rows);}
        }
    }
    // The runtime frontage basis reads +X right-to-left from outside +Z.
    // Photographic repeats hid that convention; lettering must face readers.
    if (material && (material->texture.starts_with("sign_") ||
        material->texture.starts_with("pg_sign_") ||
        material->texture.starts_with("industrial_rooms_") ||
        assets::grocery_hybrid::interior_column(*material).has_value()))
        for (auto& coordinate:uv) coordinate[0]=1.0F-coordinate[0];
    if(material)if(const auto cell=assets::grocery_hybrid::produce_cell(*material))
        for(auto& coordinate:uv)coordinate=assets::grocery_hybrid::produce_uv(*cell,coordinate[0],coordinate[1]);
    unsigned surface_wear=0U;
    if(material && (document.mesh_path=="models/high_commercial/45_letters_v3.obj" ||
        document.mesh_path=="models/high_commercial/45_letters_polish_v4.obj") &&
       (material->name.starts_with("Protected Ekimae fired ceramic") ||
        material->name=="Protected Ekimae weathered tank coating" ||
        material->name=="Architectural accent" || material->name=="Protected grounded concrete" ||
        material->name=="Protected sash and reveal" || material->name=="Protected interior timber" ||
        material->name=="Protected waterproof roof" || material->name=="Protected equipment metal" ||
        material->name=="Protected Ekimae rusted seams" ||
        (material->name.starts_with("Metropolitan continuous emission tenant colour ") && material_index>=15U && material_index<=19U)))surface_wear=6U;
    if(material && ((document.provenance.find("Gemini successor v3;")!=std::string::npos &&
                     (material->name=="Gemini medium aged finish v3" || material->name=="Gemini medium aged roof v3")) ||
                    (document.provenance.find("Commercial Gemini reference v1;")!=std::string::npos &&
                     ((material->name.starts_with("Protected Flash reference ") &&
                       (material->name.find("tile")!=std::string::npos || material->name.find("concrete")!=std::string::npos || material->name.find("panels")!=std::string::npos)) ||
                      material->name.starts_with("Commercial reference weathered ")))))surface_wear=7U;
    if(material && material->alpha_mode==assets::AssetAlphaMode::Opaque &&
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery wear v4;") ||
         document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;"))) {
        if(material->name=="Grocery restrained floor wear v4")surface_wear=1U;
        if(material->name=="Grocery beige tiled floor wear v6" &&
            document.provenance.starts_with("Metroplex grocery market finish v6;"))surface_wear=3U;
        if(material->name=="Grocery restrained wall wear v4")surface_wear=2U;
    }
    if(material && document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9) &&
        document.provenance.starts_with("Metroplex Komorebi cafe v2;")) {
        if(material->name=="Cafe restrained threshold wear v2")surface_wear=4U;
        if(material->name=="Cafe restrained plaster wear v2")surface_wear=5U;
    }
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::size_t corner=0;corner<4U;++corner) {
        const auto point=document_transform(local[corner],document);
        const auto color=material==nullptr?std::array<float,4>{0.75F,0.78F,0.82F,1.0F}:material->base_color;
        mesh.vertices.push_back({{point.x,point.y,point.z},{color[0],color[1],color[2],color[3]},
            {uv[corner][0],uv[corner][1]},surface_wear==0U?0U:0x30000000U|(surface_wear<<23U),flags,asset_flags,pack_authored_building_metadata(explicit_texture,0U,procgen_material(material),0U)});
    }
    mesh.indices.insert(mesh.indices.end(),{base,base+1U,base+2U,base,base+2U,base+3U});
    return true;
}

Point object_point(Point point, const assets::AssetObject& object, Point offset) noexcept {
    point=rotate_xyz(point,object.rotation_degrees);
    return {point.x+object.position[0]+offset.x,point.y+object.position[1]+offset.y,
        point.z+object.position[2]+offset.z};
}

bool metropolitan_letter_volume(std::string_view name) noexcept {
    return name=="Raised sidewall metal letter" ||
        name=="Extruded channel letter body" ||
        name=="Pin mounted entrance letter" ||
        name=="Channel letter face" ||
        name=="Letter mounting pin";
}

bool authored_life_detail_part(std::string_view name) noexcept {
    // Service fittings and domestic furniture belong to streamed detail, not
    // the city-wide building body. Adding these to every compact template can
    // exhaust the body ceiling and replace entire later streets with fallback
    // boxes, losing their windows, material palette and authored roof shapes.
    return name.starts_with("Domestic ") ||
        name.starts_with("Grocery loose ") ||
        name.starts_with("Japanese wall condenser") ||
        name.starts_with("Japanese condenser") ||
        name.starts_with("Japanese roof ") ||
        name.starts_with("Japanese cubicle ") ||
        name.starts_with("Japanese lightning ") ||
        name.starts_with("Japanese balcony ") ||
        name.starts_with("Japanese occupied balcony");
}

// Scoped to cafe revision2: these small interior/servicing parts belong to
// streamed NearDetails. Full Near output and all earlier revisions are unchanged.
bool cafe_life_detail_part(const assets::AssetDocument& d,std::string_view n) noexcept {
    if(d.id!=assets::make_test_asset_uuid(0x47524F5741424C45ULL+9) ||
       !d.provenance.starts_with("Metroplex Komorebi cafe v2;"))return false;
    return n.starts_with("Cafe chair ") || n.starts_with("Cafe round ") ||
        n.starts_with("Cafe counter stool") || n.starts_with("Cafe sample case") ||
        n.find("food model")!=n.npos || n=="Cafe pudding sample plate" ||
        n=="Cafe white saucer" || n=="Cafe coffee cup" || n=="Cafe white cup display" ||
        n.find("guard")!=n.npos || n=="Cafe chalk menu strokes" ||
        n=="Cafe crockery shelf bracket" || n=="Cafe counter walnut face stile";
}

bool append_box(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const assets::AssetObject& object, Point offset, const std::vector<std::uint32_t>& texture_slots,
    AssetPreviewLimits limits, std::string* error, unsigned buried_faces = 0U) {
    const float x=object.dimensions[0]*0.5F,y=object.dimensions[1]*0.5F,z=object.dimensions[2]*0.5F;
    std::array<std::array<Point,4>,6> faces{{
        {{{-x,-y,z},{x,-y,z},{x,y,z},{-x,y,z}}},
        {{{x,-y,-z},{-x,-y,-z},{-x,y,-z},{x,y,-z}}},
        {{{-x,-y,-z},{-x,-y,z},{-x,y,z},{-x,y,-z}}},
        {{{x,-y,z},{x,-y,-z},{x,y,-z},{x,y,z}}},
        {{{-x,y,z},{x,y,z},{x,y,-z},{-x,y,-z}}},
        {{{-x,-y,-z},{x,-y,-z},{x,-y,z},{-x,-y,z}}}
    }};
    std::array<std::array<float,2>,6> dimensions{{
        {{object.dimensions[0],object.dimensions[1]}},{{object.dimensions[0],object.dimensions[1]}},
        {{object.dimensions[2],object.dimensions[1]}},{{object.dimensions[2],object.dimensions[1]}},
        {{object.dimensions[0],object.dimensions[2]}},{{object.dimensions[0],object.dimensions[2]}}
    }};
    // Folded sheet-metal coping has a small planar break along its upper
    // edge. The mid-detail version stays square; the near version replaces
    // its top with an inset cap, retaining the original broad side planes.
    const bool folded_coping = !limits.mid_detail_only &&
        document.provenance.starts_with("Metroplex procedural building: ") &&
        object.name == "[lod:mid] C roof overhanging metal coping";
    std::array<std::array<Point,4>,4> bevel_faces{};
    float bevel = 0.F;
    if (folded_coping) {
        bevel = std::min(.018F, std::min({x,y,z}) * .65F);
        for (auto& corner : faces[4]) {
            corner.x += corner.x < 0.F ? bevel : -bevel;
            corner.z += corner.z < 0.F ? bevel : -bevel;
        }
        dimensions[4][0] -= 2.F * bevel;
        dimensions[4][1] -= 2.F * bevel;
        for (std::size_t side=0; side<bevel_faces.size(); ++side) {
            auto& wall=faces[side];
            wall[2].y -= bevel;
            wall[3].y -= bevel;
            auto inset=[](Point p, float radius) {
                p.x += p.x < 0.F ? radius : -radius;
                p.y += radius;
                p.z += p.z < 0.F ? radius : -radius;
                return p;
            };
            bevel_faces[side]={wall[3],wall[2],inset(wall[2],bevel),inset(wall[3],bevel)};
            dimensions[side][1] -= bevel;
        }
    }
    // Authored narrow-lot homes have real wall apertures. Their partition
    // boxes are construction volumes, not six visible surfaces: internal
    // backs and seams would otherwise multiply the city mesh for no detail.
    // Keep the exact exterior and aperture-facing reveal geometry in every
    // compile mode, including the compact/detail complementary pair.
    unsigned visible_faces=63U;
    const bool minamo_apertures=assets::high_commercial::index(document)==46 &&
        object.name=="Fashion wing open sales volume [interior aperture +Z]";

    if(object.name=="Workshop rear photographic feature wall [face +Z]" &&
        photographic_interior_family(document.materials[object.face_materials[0]])==2U)
        visible_faces=1U;
    if(object.name.starts_with("Industrial photographic rear wall [face +Z]") &&
        photographic_interior_family(document.materials[object.face_materials[0]]).has_value())
        visible_faces=1U;
    if(document.growable.theme=="japan" &&
        document.growable.use==assets::GrowableBuildingUse::Residential &&
        document.growable.density==assets::GrowableBuildingDensity::Low &&
        std::any_of(document.objects.begin(),document.objects.end(),[](const auto& part) {
            // Explicit aperture construction marker. A user-authored Japanese
            // home with ordinary glazing/surround names is still a solid box
            // model and must not inherit this generation-specific topology.
            return part.name=="Residential aperture wall";
        })) {
        const bool side=object.name.starts_with("Side window") ||
            object.name=="Residential aperture wall side" ||
            object.name=="Two tone lower side cladding";
        const float center=side?object.position[0]+offset.x:object.position[2]+offset.z+.25F;
        const unsigned outward=side?(center<0?2U:3U):(center<0?1U:0U);
        if(object.name.starts_with("Residential aperture wall") || object.name.starts_with("Two tone lower ") ||
            object.name.find("glazing")!=std::string::npos || object.name=="Timber entrance door" ||
            object.name=="Reference entrance door") visible_faces=1U<<outward;
        else if(object.name.find("surround")!=std::string::npos) {
            unsigned inward=0U;
            if(object.name.ends_with("jambs")) inward=side?(offset.z<.01F?0U:1U):(offset.x<.01F?3U:2U);
            else inward=side?(object.position[1]<1.5F?4U:5U):(offset.y<.01F?4U:5U);
            visible_faces=(1U<<outward)|(1U<<inward);
        } else if(object.name.find("meeting rail")!=std::string::npos)
            visible_faces=(1U<<outward)|(side?3U:12U);
    }
    const bool rigid_sign_housing=std::any_of(object.face_materials.begin(),
        object.face_materials.end(),[&](const auto material_index) {
            return material_index<document.materials.size() &&
                document.materials[material_index].texture.starts_with("sign_");
        });
    // This open shop exposes both sides of its structural partitions. Keep
    // those existing volumes in Compact; NearDetails must not repeat them.
    // Exact revision provenance and UUID isolate the rule from old shops.
    const bool grocery_wall_volume =
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery rebuild v2;") ||
         document.provenance.starts_with("Metroplex grocery operations v3;") ||
         document.provenance.starts_with("Metroplex grocery wear v4;") ||
         document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;")) &&
        (object.name=="Grocery side wall below window" ||
         object.name=="Grocery side wall above window" ||
         object.name=="Grocery side rear window pier" ||
         object.name=="Grocery side front window pier" ||
         object.name=="Grocery rear wall left of service opening" ||
         object.name=="Grocery rear wall right of service opening" ||
         object.name=="Grocery rear service opening lintel" ||
         object.name=="Grocery storefront open lintel");
    // Stored crates carry the next tier on their rim top faces. Keeping only
    // an outward face would remove the actual bearing surface in Compact.
    const bool grocery_storage_volume =
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery operations v3;") ||
         document.provenance.starts_with("Metroplex grocery wear v4;") ||
         document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;")) &&
        (object.name=="Grocery operations stored crate side [retail:stored]" ||
         object.name=="Grocery operations stored crate end [retail:stored]");
    // Revision6 trolley baskets stack on real rim tops, just like stored crates.
    // Preserve these basket wall/rim volumes in Compact and omit their Detail copy.
    const bool grocery_market_basket_volume =
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        document.provenance.starts_with("Metroplex grocery market finish v6;") &&
        (object.name=="Grocery market stacked basket side [retail:trading]" ||
         object.name=="Grocery market stacked basket end [retail:trading]" ||
         object.name=="Grocery market basket exterior side rim [retail:trading]" ||
         object.name=="Grocery market basket exterior end rim [retail:trading]");
    const bool daily_volume=assets::high_commercial::owns_lot(document) || assets::medium_commercial::owns_lot(document) || (assets::daily_shops::owns_lot(document) && (assets::daily_shops::index(document)!=82 || object.name.starts_with("Teal ")));
    const bool cafe_volume=document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9) &&
        document.provenance.starts_with("Metroplex Komorebi cafe v2;") &&
        (object.name.find("wall")!=std::string::npos || object.name.find("pier")!=std::string::npos ||
         object.name.find("curtain")!=std::string::npos || object.name.find("door")!=std::string::npos ||
         object.name.find("glazing")!=std::string::npos || object.name.find("canopy")!=std::string::npos ||
         object.name.find("apron")!=std::string::npos || object.name.find("landing")!=std::string::npos ||
         object.name.find("approach")!=std::string::npos || object.name.find("floor")!=std::string::npos);
    const bool flat_medium=assets::high_commercial::flat_compact_window(document,object.name) || assets::medium_commercial::flat_compact_window(document,object.name);
    const auto rigid_first=mesh.vertices.size();
    for (std::size_t face=0;face<faces.size();++face) {
        if(((visible_faces & ~buried_faces)&(1U<<face))==0U) continue;
        if(flat_medium && ((limits.compact_facade_panels && face!=0U) || (limits.facade_detail_only && face==0U)))continue;
        if ((limits.compact_facade_panels || limits.facade_detail_only) && object.name.find("[lod:")==std::string::npos && !flat_medium && !assets::medium_commercial::near_only(document,object.name) && !assets::high_commercial::near_only(document,object.name) &&
            !metropolitan_letter_volume(object.name) && !authored_life_detail_part(object.name) && !cafe_life_detail_part(document,object.name) && !((assets::daily_shops::owns_lot(document) || assets::medium_commercial::owns_lot(document) || assets::high_commercial::owns_lot(document)) && object.name.starts_with("Detail "))) {
            const int axis = (grocery_wall_volume || grocery_storage_volume || grocery_market_basket_volume || cafe_volume || daily_volume) ? -1 : object.dimensions[0] <= .20F ? 0 :
                object.dimensions[2] <= .20F ? 2 : -1;
            if (axis >= 0) {
                const std::size_t positive = axis == 0 ? 3U : 0U;
                const std::size_t negative = axis == 0 ? 2U : 1U;
                const auto face_distance = [&](std::size_t side) {
                    Point middle{};
                    for (const auto& corner : faces[side]) {
                        const auto point = object_point(corner, object, offset);
                        middle.x += point.x * .25F; middle.z += point.z * .25F;
                    }
                    return middle.x * middle.x + middle.z * middle.z;
                };
                // Thin pitched roof courses explicitly retain their top face.
                // Inner court elevations face the void, not away from the
                // asset origin. Authored local-face tags survive wing rotation.
                const auto outward = object.name.ends_with(" [face +Y]") ? 4U :
                    object.name.ends_with(" [face -Y]") ? 5U :
                    object.name.ends_with(" [face +Z]") ? 0U :
                    object.name.ends_with(" [face -Z]") ? 1U :
                    object.name.ends_with(" [face +X]") ? 3U :
                    object.name.ends_with(" [face -X]") ? 2U :
                    face_distance(positive) >= face_distance(negative) ? positive : negative;
                if (limits.facade_detail_only ? face == outward : face != outward) continue;
            } else if (limits.facade_detail_only) continue;
        }
        if(minamo_apertures && face==0U) {
            // Keep the original front infill around actual bay openings.
            // Map every retained vertex to the original full-face UV plane.
            std::vector<float> xs{-x,x},ys{-y,y};
            for(int bay=-1;bay<=1;++bay){xs.push_back(float(bay)*4.333F-1.775F);xs.push_back(float(bay)*4.333F+1.775F);}
            const unsigned floors=object.position[0]>0?3U:4U;
            for(unsigned level=0;level<floors;++level){const float cy=7.25F+4.4F*float(level)-object.position[1];ys.push_back(cy-1.47F);ys.push_back(cy+1.47F);}
            std::sort(xs.begin(),xs.end());std::sort(ys.begin(),ys.end());
            const auto material=object.face_materials[face];const float scale=document.materials[material].texture_scale_m;
            for(std::size_t ix=1;ix<xs.size();++ix)for(std::size_t iy=1;iy<ys.size();++iy){
                const float mx=(xs[ix-1]+xs[ix])*.5F,my=(ys[iy-1]+ys[iy])*.5F;
                bool opening=false;
                for(int bay=-1;bay<=1;++bay)for(unsigned level=0;level<floors;++level)
                    opening|=std::abs(mx-float(bay)*4.333F)<1.775F && std::abs(my+object.position[1]-(7.25F+4.4F*float(level)))<1.47F;
                if(opening)continue;
                const std::array<Point,4> local{{{xs[ix-1],ys[iy-1],z},{xs[ix],ys[iy-1],z},{xs[ix],ys[iy],z},{xs[ix-1],ys[iy],z}}};
                auto points=local;for(auto& p:points)p=object_point(p,object,offset);
                const auto first=mesh.vertices.size();
                if(!append_quad(mesh,document,texture_slots,material,points,(xs[ix]-xs[ix-1])/scale,(ys[iy]-ys[iy-1])/scale,limits,error))return false;
                for(unsigned corner=0;corner<4;++corner){mesh.vertices[first+corner].road_coordinates[0]=(local[corner].x+x)/scale;mesh.vertices[first+corner].road_coordinates[1]=(y-local[corner].y)/scale;}
            }
            continue;
        }
        std::array<Point,4> transformed{};
        for (std::size_t corner=0;corner<4U;++corner)
            transformed[corner]=object_point(faces[face][corner],object,offset);
        const auto material_index=object.face_materials[face];
        const auto scale=document.materials[material_index].texture_scale_m;
        const auto& face_material=document.materials[material_index];
        const bool sign=face_material.texture.starts_with("sign_") || face_material.name.starts_with("[pg:sign]");
        const bool storefront=storefront_glazing_family(face_material).has_value() ||
            photographic_interior_family(face_material).has_value() ||
            assets::grocery_hybrid::photographic(face_material);
        if (!append_quad(mesh,document,texture_slots,material_index,transformed,
            sign||storefront ? 1.0F : dimensions[face][0]/scale,
            sign||storefront ? 1.0F : dimensions[face][1]/scale,limits,error)) return false;
        if (folded_coping && face<bevel_faces.size()) {
            auto strip=bevel_faces[face];
            for (auto& p:strip) p=object_point(p,object,offset);
            if (!append_quad(mesh,document,texture_slots,material_index,strip,
                dimensions[face][0]/scale,bevel*1.41421356F/scale,limits,error)) return false;
        }
        // Opposing sides of a masked box must describe the same openings.
        // Their vertex winding runs in opposite directions, so align the back
        // face with the front in object space rather than mirroring the mask.
        if (face_material.alpha_mode==assets::AssetAlphaMode::Mask && !sign && !storefront &&
            (face==1U || face==3U)) {
            const auto first=mesh.vertices.size()-4U;
            for (std::size_t corner=0;corner<4U;++corner)
                mesh.vertices[first+corner].road_coordinates[0]=dimensions[face][0]/scale-
                    mesh.vertices[first+corner].road_coordinates[0];
        }
    }
    const auto rigid_count=mesh.vertices.size()-rigid_first;
    if (rigid_sign_housing && rigid_count>0U) {
        const auto center=document_transform(object_point({},object,offset),document);
        mesh.rigid_height_groups.push_back({static_cast<std::uint32_t>(rigid_first),
            static_cast<std::uint32_t>(rigid_count),center.y});
    }
    return true;
}

bool append_plane(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const assets::AssetObject& object, Point offset, const std::vector<std::uint32_t>& texture_slots,
    AssetPreviewLimits limits, std::string* error) {
    const float x=object.dimensions[0]*0.5F,z=object.dimensions[2]*0.5F;
    std::array<Point,4> points{{{-x,0,z},{x,0,z},{x,0,-z},{-x,0,-z}}};
    for (auto& point:points) point=object_point(point,object,offset);
    const auto material_index=object.face_materials[0];
    const auto& material=document.materials[material_index];
    const auto scale=material.texture_scale_m;
    const bool pane=material.name.starts_with("[pg:window-glass]") || material.name.starts_with("[pg:shop-glass]") ||
        material.name.starts_with("[pg:sign]") || material.texture=="foliage_hedge_leaf";
    return append_quad(mesh,document,texture_slots,material_index,points,
        pane ? 1.0F : object.dimensions[0]/scale,pane ? 1.0F : object.dimensions[2]/scale,limits,error);
}

bool append_triangle(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const std::vector<std::uint32_t>& texture_slots, std::uint16_t material_index,
    std::array<Point,3> points, std::array<ObjUv,3> uv, AssetPreviewLimits limits,
    std::string* error) {
    if (mesh.vertices.size()+3U>limits.max_vertices || mesh.indices.size()+3U>limits.max_indices) {
        fail(error,"preview geometry limit exceeded"); return false;
    }
    const auto& material=document.materials[material_index];
    auto flags=material_flags(&material,texture_slots[material_index]);
    auto asset_flags=asset_material_flags(&material,
        document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;")));
    const auto encoded=texture_slots[material_index];
    const auto explicit_texture=authored_texture_needs_explicit_id(encoded,asset_flags)?encoded:0U;
    if(explicit_texture!=0U)flags&=0x80ffffffU;
    else if(encoded>127U)asset_flags|=photographic_texture_high_bit_marker;
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::size_t corner=0;corner<3U;++corner) {
        const auto point=document_transform(points[corner],document);
        mesh.vertices.push_back({{point.x,point.y,point.z},
            {material.base_color[0],material.base_color[1],material.base_color[2],material.base_color[3]},
            {uv[corner].u,uv[corner].v},0U,flags,asset_flags,pack_authored_building_metadata(explicit_texture,0U,procgen_material(&material),0U)});
    }
    mesh.indices.insert(mesh.indices.end(),{base,base+1U,base+2U});
    return true;
}

bool append_cylinder(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const assets::AssetObject& object, Point offset, const std::vector<std::uint32_t>& texture_slots,
    AssetPreviewLimits limits, std::string* error) {
    const float rx=object.dimensions[0]*0.5F, rz=object.dimensions[2]*0.5F;
    const float y=object.dimensions[1]*0.5F;
    const float side_scale=document.materials[object.face_materials[0]].texture_scale_m;
    for (std::uint32_t segment=0;segment<object.segments;++segment) {
        const float a0=6.2831853071795864769F*segment/object.segments;
        const float a1=6.2831853071795864769F*(segment+1U)/object.segments;
        const Point b0{std::sin(a0)*rx,-y,std::cos(a0)*rz};
        const Point b1{std::sin(a1)*rx,-y,std::cos(a1)*rz};
        const Point t1{b1.x,y,b1.z},t0{b0.x,y,b0.z};
        std::array<Point,4> side{{b0,b1,t1,t0}};
        for (auto& point:side) point=object_point(point,object,offset);
        const float circumference=3.14159265358979323846F*(rx+rz);
        if (!append_quad(mesh,document,texture_slots,object.face_materials[0],side,
            circumference/object.segments/side_scale,object.dimensions[1]/side_scale,limits,error)) return false;
        std::array<Point,3> top{{{0,y,0},t0,t1}};
        std::array<Point,3> bottom{{{0,-y,0},b1,b0}};
        for (auto& point:top) point=object_point(point,object,offset);
        for (auto& point:bottom) point=object_point(point,object,offset);
        const std::array<ObjUv,3> radial_uv{{{.5F,.5F},{0,0},{1,0}}};
        if (!append_triangle(mesh,document,texture_slots,object.face_materials[4],top,radial_uv,limits,error) ||
            !append_triangle(mesh,document,texture_slots,object.face_materials[5],bottom,radial_uv,limits,error)) return false;
    }
    return true;
}

bool append_sphere(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const assets::AssetObject& object, Point offset,
    const std::vector<std::uint32_t>& texture_slots,
    AssetPreviewLimits limits, std::string* error) {
    const float rx=object.dimensions[0]*.5F;
    const float ry=object.dimensions[1]*.5F;
    const float rz=object.dimensions[2]*.5F;
    const auto stacks=std::max(4U,object.segments/2U);
    constexpr float pi=3.14159265358979323846F;
    const auto point=[&](float latitude,float longitude) {
        const Point local{std::cos(latitude)*std::sin(longitude)*rx,
            std::sin(latitude)*ry,
            std::cos(latitude)*std::cos(longitude)*rz};
        return object_point(local,object,offset);
    };
    const auto triangle=[&](std::array<Point,3> corners) {
        return append_triangle(mesh,document,texture_slots,object.face_materials[0],
            corners,{{{0,0},{1,0},{.5F,1}}},limits,error);
    };
    for(std::uint32_t stack=0;stack<stacks;++stack) {
        const float lower=-pi*.5F+pi*static_cast<float>(stack)/stacks;
        const float upper=-pi*.5F+pi*static_cast<float>(stack+1U)/stacks;
        for(std::uint32_t segment=0;segment<object.segments;++segment) {
            const float a0=2.F*pi*static_cast<float>(segment)/object.segments;
            const float a1=2.F*pi*static_cast<float>(segment+1U)/object.segments;
            if(stack==0U) {
                if(!triangle({point(-pi*.5F,a0),point(upper,a1),point(upper,a0)})) return false;
            } else if(stack+1U==stacks) {
                if(!triangle({point(lower,a0),point(lower,a1),point(pi*.5F,a0)})) return false;
            } else {
                const auto p00=point(lower,a0),p01=point(lower,a1);
                const auto p10=point(upper,a0),p11=point(upper,a1);
                if(!triangle({p00,p01,p11}) || !triangle({p00,p11,p10})) return false;
            }
        }
    }
    return true;
}

bool cafe_operational_document(const assets::AssetDocument& document) noexcept {
    return document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9) &&
        document.provenance.starts_with("Metroplex Komorebi cafe v2;");
}
bool grocery_operational_document(const assets::AssetDocument& document) noexcept {
    return document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
        (document.provenance.starts_with("Metroplex grocery operations v3;") ||
         document.provenance.starts_with("Metroplex grocery wear v4;") ||
         document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
         document.provenance.starts_with("Metroplex grocery market finish v6;"));
}
unsigned retail_object_role(std::string_view name) noexcept {
    if(name.find("[retail:sales]")!=std::string_view::npos)return 7U;
    constexpr std::array<std::string_view,7> tags{"[retail:open]","[retail:trading]",
        "[retail:closed]","[retail:stored]","[retail:task]","[retail:security]","[retail:sign]"};
    for(unsigned i=0;i<tags.size();++i)if(name.find(tags[i])!=std::string_view::npos)return i+1;
    return 0U;
}

bool hidden_box_faces_enabled() {
    static const bool enabled = [] {
#ifdef _WIN32
        char value[2]{};
        std::size_t size = 0;
        return getenv_s(&size, value, sizeof(value), "METROPLEX_EXPERIMENTAL_HIDDEN_BOX_FACES") == 0 &&
            size == 2U && value[0] == '1';
#else
        const auto* value = std::getenv("METROPLEX_EXPERIMENTAL_HIDDEN_BOX_FACES");
        return value && std::string_view(value) == "1";
#endif
    }();
    return enabled;
}

struct SolidBox {
    const assets::AssetObject* object;
    Point offset;
    std::array<float, 3> low, high;
};

bool is_solid_body_box(const assets::AssetDocument& document, const assets::AssetObject& object) {
    const std::string_view name = object.name;
    if (object.kind != assets::AssetObjectKind::Box || !name.starts_with("[lod:body] ") ||
        name.find('[', assets::procgen::kLodBody.size()) != name.npos ||
        object.rotation_degrees != std::array<float, 3>{}) return false;
    return std::all_of(object.face_materials.begin(), object.face_materials.end(), [&](auto index) {
        if (index >= document.materials.size()) return false;
        const auto& material = document.materials[index];
        const std::string_view name = material.name;
        return material.alpha_mode == assets::AssetAlphaMode::Opaque && material.base_color[3] == 1.F &&
            material.emission == 0.F && !material.double_sided &&
            (name.starts_with("[pg:wall-") || name.starts_with("[pg:trim]") ||
             name.starts_with("[pg:roof-") || name.starts_with("[pg:ground]") || name.starts_with("[pg:metal]"));
    });
}

SolidBox solid_box(const assets::AssetObject& object, Point offset) {
    const Point half{object.dimensions[0] * .5F, object.dimensions[1] * .5F, object.dimensions[2] * .5F};
    const auto low = object_point({-half.x, -half.y, -half.z}, object, offset);
    const auto high = object_point(half, object, offset);
    return {&object, offset, {low.x, low.y, low.z}, {high.x, high.y, high.z}};
}

unsigned covered_box_faces(const SolidBox& box, std::span<const SolidBox> solids) {
    // Same face order as append_box. Require a single box to cover the entire
    // face and extend outward from it. Do not bridge gaps with an epsilon.
    constexpr unsigned axes[]{2, 2, 0, 0, 1, 1};
    constexpr bool positive[]{true, false, false, true, true, false};
    unsigned covered = 0U;
    for (unsigned face = 0; face < 6U; ++face) {
        const unsigned axis = axes[face], u = (axis + 1U) % 3U, v = (axis + 2U) % 3U;
        const float plane = positive[face] ? box.high[axis] : box.low[axis];
        for (const auto& other : solids) {
            if (other.object == box.object && other.offset.x == box.offset.x &&
                other.offset.y == box.offset.y && other.offset.z == box.offset.z) continue;
            const bool beyond = positive[face] ? other.low[axis] <= plane && plane < other.high[axis] :
                other.low[axis] < plane && plane <= other.high[axis];
            if (beyond && other.low[u] <= box.low[u] && other.high[u] >= box.high[u] &&
                other.low[v] <= box.low[v] && other.high[v] >= box.high[v]) {
                covered |= 1U << face;
                break;
            }
        }
    }
    return covered;
}

bool append_objects(RoadRenderMesh& mesh, const assets::AssetDocument& document,
    const std::vector<std::uint32_t>& texture_slots, AssetPreviewLimits limits,
    std::string* error) {
    const bool cafe=cafe_operational_document(document);
    const bool high=assets::high_commercial::owns_lot(document);
    const bool medium=assets::medium_commercial::owns_lot(document);
    const bool daily=assets::daily_shops::owns_lot(document);
    const bool retail=grocery_operational_document(document)||cafe||daily||medium||high;
    const bool automatic_signs=assets::procgen::automatic_building_signage_enabled();
    std::vector<SolidBox> solids;
    if (limits.compact_facade_panels && hidden_box_faces_enabled() &&
        document.provenance.starts_with("Metroplex procedural building: ")) {
        constexpr std::size_t max_solids = 1024U;
        for (const auto& object : document.objects) {
            if (!is_solid_body_box(document, object)) continue;
            const auto& count = object.array_count;
            const auto copies = std::uint64_t{count[0]} * count[1] * count[2];
            if (copies > max_solids - solids.size()) { solids.clear(); break; }
            for (unsigned x = 0; x < count[0]; ++x)
                for (unsigned y = 0; y < count[1]; ++y)
                    for (unsigned z = 0; z < count[2]; ++z)
                        solids.push_back(solid_box(object, {x * object.array_spacing[0],
                            y * object.array_spacing[1], z * object.array_spacing[2]}));
        }
    }
    unsigned removed_faces = 0U;
    for (const auto& object:document.objects) {
        // Keep the parts in revisioned documents and omit them from presentation.
        if (!automatic_signs &&
            assets::procgen::is_automatic_rooftop_sign(object.name)) continue;
        const auto first_vertex=mesh.vertices.size();
        const auto first_index=mesh.indices.size();
        if (limits.condition_band >= 0) {
            bool visible=true;
            for (int band=0; band<4; ++band) {
                if (object.name.find(assets::procgen::kCondAtLeast[band])!=std::string::npos && limits.condition_band<band) visible=false;
                if (object.name.find(assets::procgen::kCondBelow[band])!=std::string::npos && limits.condition_band>=band) visible=false;
            }
            if (!visible) continue;
        }
        const bool lod_body=object.name.find(assets::procgen::kLodBody)!=std::string::npos;
        const bool lod_mid=object.name.find(assets::procgen::kLodMid)!=std::string::npos;
        const bool lod_near=object.name.find(assets::procgen::kLodNear)!=std::string::npos;
        const bool tagged_lod=lod_body || lod_mid || lod_near;
        if (assets::is_building_component(object.kind)) {
            const auto parts = assets::building_component_parts(object);
            for (std::size_t i=0; i<parts.count; ++i) {
                const auto& part = parts.parts[i];
                if ((limits.compact_facade_panels && part.near_only) ||
                    (limits.facade_detail_only && (!part.near_only || limits.mid_detail_only))) continue;
                assets::AssetObject primitive = object;
                primitive.kind = part.kind;
                primitive.name = part.near_only ? "[lod:near] component detail" : "[lod:body] component body";
                primitive.segments = 8;
                primitive.dimensions = part.size;
                primitive.face_materials.fill(object.face_materials[part.material]);
                const auto center=object_point({part.center[0],part.center[1],part.center[2]},object,{});
                primitive.position={center.x,center.y,center.z};
                for (std::uint32_t ix=0; ix<object.array_count[0]; ++ix)
                    for (std::uint32_t iy=0; iy<object.array_count[1]; ++iy)
                        for (std::uint32_t iz=0; iz<object.array_count[2]; ++iz) {
                            const Point offset{ix*object.array_spacing[0],iy*object.array_spacing[1],iz*object.array_spacing[2]};
                            if (part.foliage) {
                                RoadRenderMesh foliage;
                                const auto& tint=document.materials[primitive.face_materials[0]].base_color;
                                append_compact_foliage_crown(foliage,0,0,0,.7,1,tint,object.id+ix+iy+iz,6);
                                if (mesh.vertices.size()+foliage.vertices.size()>limits.max_vertices ||
                                    mesh.indices.size()+foliage.indices.size()>limits.max_indices) {
                                    fail(error,"component foliage preview limit exceeded"); return false;
                                }
                                const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                                for (auto vertex : foliage.vertices) {
                                    const Point local{vertex.position[0]*part.size[0],
                                        (vertex.position[1]-.5F)*part.size[1],vertex.position[2]*part.size[2]};
                                    const auto p=document_transform(object_point(local,primitive,offset),document);
                                    vertex.position[0]=p.x; vertex.position[1]=p.y; vertex.position[2]=p.z;
                                    mesh.vertices.push_back(vertex);
                                }
                                for (const auto index : foliage.indices) mesh.indices.push_back(base+index);
                            } else if (part.kind==assets::AssetObjectKind::Cylinder) {
                                if (!append_cylinder(mesh,document,primitive,offset,texture_slots,limits,error)) return false;
                            } else if (!append_box(mesh,document,primitive,offset,texture_slots,limits,error)) return false;
                        }
            }
            continue;
        }
        if (tagged_lod && ((limits.compact_facade_panels && !lod_body) ||
            (limits.facade_detail_only && (lod_body || (limits.mid_detail_only && lod_near))))) continue;
        const bool shared_foliage=object.name.find("[shared:foliage]")!=std::string::npos;
        const bool shared_bicycle=object.name.find("[shared:bicycle]")!=std::string::npos;
        if (object.kind==assets::AssetObjectKind::ImportedMesh) continue;
        const bool life_detail=assets::high_commercial::near_only(document,object.name)||assets::medium_commercial::near_only(document,object.name)||authored_life_detail_part(object.name)||cafe_life_detail_part(document,object.name)||((daily||medium||high) && object.name.starts_with("Detail "));
        if(!tagged_lod && limits.compact_facade_panels && life_detail)continue;
        if (!tagged_lod && limits.facade_detail_only && object.kind != assets::AssetObjectKind::Box && !life_detail) continue;
        // These tiny, genuinely extruded letter parts belong wholly to the
        // compact silhouette. Splitting away five sides leaves a flat glyph.
        if (limits.facade_detail_only && metropolitan_letter_volume(object.name)) continue;
        for (std::uint32_t ix=0;ix<object.array_count[0];++ix)
            for (std::uint32_t iy=0;iy<object.array_count[1];++iy)
                for (std::uint32_t iz=0;iz<object.array_count[2];++iz) {
                    const Point offset{ix*object.array_spacing[0],iy*object.array_spacing[1],iz*object.array_spacing[2]};
                    bool success=false;
                    if(shared_foliage || shared_bicycle){
                        RoadRenderMesh plant;
                        const auto& tint=document.materials[object.face_materials[0]].base_color;
                        if(shared_foliage)append_compact_foliage_crown(plant,0,0,0,.7,1,tint,object.id,6);
                        else append_reviewed_bicycle_geometry(plant,0,0,0,0);
                        if(mesh.vertices.size()+plant.vertices.size()>limits.max_vertices || mesh.indices.size()+plant.indices.size()>limits.max_indices){fail(error,"shared foliage preview limit exceeded");return false;}
                        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
                        for(auto vertex:plant.vertices){
                            const Point local=shared_foliage?Point{vertex.position[0]*object.dimensions[0],(vertex.position[1]-.5F)*object.dimensions[1],vertex.position[2]*object.dimensions[2]}:Point{vertex.position[0],vertex.position[1],vertex.position[2]};
                            const auto p=document_transform(object_point(local,object,offset),document);
                            vertex.position[0]=p.x;vertex.position[1]=p.y;vertex.position[2]=p.z;mesh.vertices.push_back(vertex);
                        }
                        for(const auto index:plant.indices)mesh.indices.push_back(base+index);
                        success=true;
                    }else if (object.kind==assets::AssetObjectKind::Box) {
                        const unsigned buried = !solids.empty() && is_solid_body_box(document, object) ?
                            covered_box_faces(solid_box(object, offset), solids) : 0U;
                        removed_faces += static_cast<unsigned>(std::popcount(buried));
                        success=append_box(mesh,document,object,offset,texture_slots,limits,error,buried);
                    }
                    else if (object.kind==assets::AssetObjectKind::Plane)
                        success=append_plane(mesh,document,object,offset,texture_slots,limits,error);
                    else if (object.kind==assets::AssetObjectKind::Cylinder)
                        success=append_cylinder(mesh,document,object,offset,texture_slots,limits,error);
                    else if (object.kind==assets::AssetObjectKind::Sphere)
                        success=append_sphere(mesh,document,object,offset,texture_slots,limits,error);
                    if (!success) return false;
                }
        // Semantic horizontal interior floors only. Never infer a room from
        // screen position or darken advertisements/lettering/whole facades.
        if(high || medium) {
            auto name=object.name;
            std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
            const bool interior_floor=name.find("floor")!=std::string::npos &&
                (name.find("interior")!=std::string::npos || name.find("display")!=std::string::npos || name.find("showroom")!=std::string::npos) &&
                name.find("directory")==std::string::npos;
            if(interior_floor) for(std::size_t i=first_index;i+2<mesh.indices.size();i+=3) {
                const auto& a=mesh.vertices[mesh.indices[i]];
                const auto& b=mesh.vertices[mesh.indices[i+1]];
                const auto& c=mesh.vertices[mesh.indices[i+2]];
                const std::array<float,3> e1{b.position[0]-a.position[0],b.position[1]-a.position[1],b.position[2]-a.position[2]},
                    e2{c.position[0]-a.position[0],c.position[1]-a.position[1],c.position[2]-a.position[2]};
                const auto n=asset_sky_detail::cross(e1,e2);
                if(n[1]*n[1] < .95F*.95F*asset_sky_detail::dot(n,n))continue;
                for(unsigned j=0;j<3;++j) {
                    auto& v=mesh.vertices[mesh.indices[i+j]];
                    if(v.color[3]>=.999F && ((v.road_flags>>16U)&255U)==0U) v.color[3]=2.F;
                }
            }
        }
        if(retail && !shared_foliage && !shared_bicycle) {
            const auto role=retail_object_role(object.name);
            const float angle=document.transform.orientation_degrees*radians_per_degree;
            const float c=std::cos(angle),sn=std::sin(angle);
            for(std::size_t i=first_vertex;i<mesh.vertices.size();++i) {
                auto& v=mesh.vertices[i];
                const float x=v.position[0]/document.transform.size,z=v.position[2]/document.transform.size;
                const auto quant=[](float value,float offset,float range,float maximum){
                    return static_cast<std::uint32_t>(std::lround(std::clamp((value+offset)/range,0.F,1.F)*maximum));
                };
                // Explicit authored grocery schedule0, independent of palette/visual seed.
                const bool tall=assets::high_commercial::minamo_operational(document);
                const auto surface_profile=tall ? (0x50000000U|(role<<23U)) : (v.road_profile&0xf0000000U)==0x30000000U?
                    v.road_profile:(0x10000000U|(role<<23U));
                const bool broad_wear=!tall && ((surface_profile>>23U)&7U)==7U;
                // Per-object circuits preserve mixed tenant and common-entry operation.
                v.road_profile=surface_profile|((high?assets::high_commercial::object_schedule(document,object.name):medium?assets::medium_commercial::object_schedule(document,object.name):daily?assets::daily_shops::schedule(document):cafe?2U:0U)<<26U)|
                    quant(x*c+z*sn,(broad_wear||tall)?32.F:8.F,(broad_wear||tall)?64.F:16.F,255.F)|
                    (quant((v.position[1]-document.transform.ground_offset)/document.transform.size,0.F,
                        tall?64.F:broad_wear?128.F:((surface_profile>>23U)&7U)==6U?32.F:8.F,127.F)<<8U)|
                    (quant(-x*sn+z*c,(broad_wear||tall)?32.F:8.F,(broad_wear||tall)?64.F:16.F,255.F)<<15U);
                v.asset_material|=architectural_lighting_material_marker;
                if(tall)v.asset_material|=0x02000004U; // Tall retail tag; disjoint from workshop coordinates.
                // Retail-only low bits: bit2 identifies daily shops; bits3..6 hold the authored room ordinal.
                if(daily)v.asset_material|=4U|(assets::daily_shops::ordinal(document)<<3U);
                if(high)v.asset_material|=4U|(assets::high_commercial::lighting_region(document)<<3U);
                if(medium)v.asset_material|=4U|(assets::medium_commercial::lighting_region(document)<<3U);
            }
        }
    }
    if (removed_faces) core::log_format(core::LogLevel::Info,
        "Hidden box faces: {} removed={} retained_triangles={}", document.name, removed_faces, mesh.indices.size() / 3U);
    return true;
}

bool append_obj(const std::filesystem::path& asset_root, const assets::AssetDocument& document,
    const std::vector<std::uint32_t>& texture_slots, RoadRenderMesh& mesh,
    std::string* error, AssetPreviewLimits limits) {
    auto extension=std::filesystem::path(document.mesh_path).extension().string();
    std::transform(extension.begin(),extension.end(),extension.begin(),
        [](unsigned char character){return static_cast<char>(std::tolower(character));});
    if (extension!=".obj" || !safe_relative(document.mesh_path)) {
        fail(error,"preview supports safe relative OBJ imports only"); return false;
    }
    std::error_code ec;
    const auto root=std::filesystem::weakly_canonical(asset_root,ec);
    const auto source=std::filesystem::weakly_canonical(root/document.mesh_path,ec);
    if (ec || !contained(root,source)) { fail(error,"OBJ escapes asset root"); return false; }
    const auto file_size=std::filesystem::file_size(source,ec);
    if (ec || file_size>limits.max_input_bytes) { fail(error,"OBJ input limit exceeded"); return false; }
    std::ifstream input(source);
    if (!input) { fail(error,"OBJ open failed"); return false; }
    std::vector<ObjVertex> positions;
    std::vector<ObjNormal> normals;
    std::vector<ObjUv> uvs;
    std::vector<ObjFace> faces;
    std::vector<bool> compact_faces;bool compact_group=false;
    std::vector<unsigned> face_materials;
    unsigned obj_material=(assets::medium_commercial::owns_lot(document) || assets::high_commercial::owns_lot(document)) && document.materials.size()>7U?7U:0U;
    std::string line;
    while (std::getline(input,line)) {
        std::istringstream stream(line); std::string tag; stream>>tag;
        if(tag=="g"){std::string group;stream>>group;compact_group=group=="compact";}
        else if (tag=="usemtl" && reference_lettering(document.mesh_path)) {
            std::string name;stream>>name;
            if(!name.starts_with("asset-slot-")){fail(error,"unknown reference lettering material");return false;}
            try{std::size_t used=0;const auto value=std::stoul(name.substr(11),&used);
                if(used!=name.size()-11 || value>=document.materials.size())throw std::invalid_argument("slot");
                obj_material=static_cast<unsigned>(value);
            }catch(...){fail(error,"invalid reference lettering material");return false;}
        }
        else if (tag=="v") {
            ObjVertex vertex; if (!(stream>>vertex.p.x>>vertex.p.y>>vertex.p.z) || !finite(vertex.p)) { fail(error,"invalid OBJ vertex"); return false; }
            positions.push_back(vertex);
        } else if (tag=="vn") {
            ObjNormal normal; if (!(stream>>normal.n.x>>normal.n.y>>normal.n.z) || !finite(normal.n)) { fail(error,"invalid OBJ normal"); return false; }
            normals.push_back(normal);
        } else if (tag=="vt") {
            ObjUv uv; if (!(stream>>uv.u>>uv.v) || !std::isfinite(uv.u) || !std::isfinite(uv.v)) { fail(error,"invalid OBJ uv"); return false; }
            uvs.push_back(uv);
        } else if (tag=="f") {
            struct Corner{int v=-1,uv=-1,n=-1;};
            std::vector<Corner> polygon; std::string token;
            while (stream>>token) {
                if (token.size()>128U) { fail(error,"OBJ face token too long"); return false; }
                std::stringstream part(token); std::string vtext,uvtext,ntext;
                std::getline(part,vtext,'/'); std::getline(part,uvtext,'/'); std::getline(part,ntext,'/');
                Corner corner;
                const auto parse_index=[](const std::string& text,std::size_t size,int& output){
                    if (text.empty()) { output=-1; return true; }
                    try { std::size_t used=0; int index=std::stoi(text,&used); if (used!=text.size() || index==0) return false;
                        if (index<0) index=static_cast<int>(size)+index+1; if (index<=0 || static_cast<std::size_t>(index)>size) return false;
                        output=index-1; return true; } catch (...) { return false; }
                };
                if (!parse_index(vtext,positions.size(),corner.v) || corner.v<0 ||
                    !parse_index(uvtext,uvs.size(),corner.uv) || !parse_index(ntext,normals.size(),corner.n)) {
                    fail(error,"invalid OBJ face"); return false;
                }
                polygon.push_back(corner);
            }
            if (polygon.size()<3U) { fail(error,"OBJ face has fewer than three vertices"); return false; }
            for (std::size_t index=1;index+1<polygon.size();++index){
                compact_faces.push_back(compact_group);
                face_materials.push_back(obj_material);
                faces.push_back({{polygon[0].v,polygon[index].v,polygon[index+1].v},
                    {polygon[0].n,polygon[index].n,polygon[index+1].n},
                    {polygon[0].uv,polygon[index].uv,polygon[index+1].uv}});
            }
        }
        if (positions.size()>limits.max_vertices || faces.size()*3U>limits.max_indices) {
            fail(error,"OBJ geometry limit exceeded"); return false;
        }
    }
    if (positions.empty() || faces.empty()) { fail(error,"OBJ has no drawable geometry"); return false; }
    // The planar rev3 lettering uses shared OBJ corners. Retain all triangle
    // order/material attributes while avoiding three new vertices per glyph face.
    // Earlier published imports retain their original vertex layout.
    const bool indexed_lettering=reference_lettering(document.mesh_path);
    std::map<std::tuple<int,int,unsigned>,std::uint32_t> lettering_vertices;
    for (const auto& face:faces) {
        const auto lettering_material=face_materials[std::size_t(&face-faces.data())];
        const auto* material=document.materials.empty()?nullptr:&document.materials[lettering_material];
        const auto encoded=texture_slots.size()>lettering_material?texture_slots[lettering_material]:0U;
        auto flags=material_flags(material,encoded);
        auto asset_flags=asset_material_flags(material,
            document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) &&
            (document.provenance.starts_with("Metroplex grocery merchandising v5;") ||
             document.provenance.starts_with("Metroplex grocery market finish v6;")));
        const auto explicit_texture=authored_texture_needs_explicit_id(encoded,asset_flags)?encoded:0U;
        if(explicit_texture!=0U)flags&=0x80ffffffU;
        else if(encoded>127U)asset_flags|=photographic_texture_high_bit_marker;
        if (mesh.vertices.size()+3U>limits.max_vertices || mesh.indices.size()+3U>limits.max_indices) {
            fail(error,"preview geometry limit exceeded"); return false;
        }
        const auto& a=positions[face.vertex[0]].p;
        const auto& b=positions[face.vertex[1]].p;
        const auto& c=positions[face.vertex[2]].p;
        if(reference_lettering(document.mesh_path) || assets::medium_commercial::refined_lod(document) || assets::high_commercial::owns_lot(document)) {
            const int slot=assets::medium_commercial::index(document);
            // Published dining OBJ remains byte-identical: retain its roof title and blade signs.
            // New retail lettering explicitly tags primary identity faces as g compact.
            const bool keep=slot==73?(a.y>16.5F || a.z>5.1F):compact_faces[std::size_t(&face-faces.data())];
            if((limits.compact_facade_panels && !keep) || (limits.facade_detail_only && keep))continue;
        }
        const Point ab{b.x-a.x,b.y-a.y,b.z-a.z};
        const Point ac{c.x-a.x,c.y-a.y,c.z-a.z};
        const Point normal{ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x};
        const float normal_length=std::sqrt(normal.x*normal.x+normal.y*normal.y+normal.z*normal.z);
        if (!(normal_length>1.0e-7F) || !std::isfinite(normal_length)) {
            fail(error,"degenerate OBJ face"); return false;
        }
        for (std::size_t corner=0;corner<3U;++corner) {
            const auto key=std::tuple{face.vertex[corner],face.uv[corner],lettering_material};
            if(indexed_lettering)if(const auto existing=lettering_vertices.find(key);existing!=lettering_vertices.end()){
                mesh.indices.push_back(existing->second);continue;
            }
            const auto vertex_index=static_cast<std::uint32_t>(mesh.vertices.size());
            const auto point=document_transform(positions[face.vertex[corner]].p,document);
            const auto uv=face.uv[corner]>=0?uvs[face.uv[corner]]:ObjUv{};
            const auto color=material==nullptr?std::array<float,4>{0.75F,0.78F,0.82F,1.0F}:material->base_color;
            const bool low_reference=document.mesh_path.starts_with("models/daily_shops/reference_");
            const unsigned letter_schedule=document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9)?2U:
                assets::daily_shops::owns_lot(document)?assets::daily_shops::schedule(document):0U;
            const auto letter_profile=low_reference?0x10000000U|(7U<<23U)|(letter_schedule<<26U):0U;
            mesh.vertices.push_back({{point.x,point.y,point.z},{color[0],color[1],color[2],color[3]},
                {uv.u,1.0F-uv.v},letter_profile,flags,asset_flags|(low_reference?architectural_lighting_material_marker:0U),
                pack_authored_building_metadata(explicit_texture,0U,procgen_material(material),0U)});
            mesh.indices.push_back(vertex_index);
            if(indexed_lettering)lettering_vertices.emplace(key,vertex_index);
        }
    }
    return true;
}

} // namespace

bool is_authored_life_detail_part(std::string_view name) noexcept {
    return authored_life_detail_part(name);
}

void transform_asset_preview_mesh(RoadRenderMesh& mesh, double world_x,
    double world_y, double world_z, double rotation_radians) noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_y) || !std::isfinite(world_z) ||
        !std::isfinite(rotation_radians)) return;
    const auto c = static_cast<float>(std::cos(rotation_radians));
    const auto s = static_cast<float>(std::sin(rotation_radians));
    const auto translation_x = static_cast<float>(world_x);
    const auto translation_y = static_cast<float>(world_y);
    const auto translation_z = static_cast<float>(world_z);
    for (auto& vertex : mesh.vertices) {
        const auto local_x = vertex.position[0];
        const auto local_z = vertex.position[2];
        vertex.position[0] = local_x * c - local_z * s + translation_x;
        vertex.position[1] += translation_y;
        vertex.position[2] = local_x * s + local_z * c + translation_z;
    }
    // The group centre lives in the same coordinate space as its vertices.
    // Yaw does not change it, while placed-preview translation must.
    for (auto& group : mesh.rigid_height_groups) group.center_y += translation_y;
}

bool build_asset_preview_mesh(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, RoadRenderMesh& output,
    std::string* error, AssetPreviewLimits limits) {
    if (limits.max_input_bytes==0U || limits.max_vertices==0U || limits.max_indices==0U) {
        fail(error,"invalid preview limits"); return false;
    }
    if (!assets::validate(document,error)) return false;
    if (shrine::owns(document)) {
        if (!shrine::build(document,output,error,limits)) return false;
        fill_building_surface_images(output);
        return true;
    }
    std::vector<std::uint32_t> texture_slots;
    if (!resolve_texture_slots(asset_root,document,texture_slots,error)) return false;
    RoadRenderMesh generated;
    if ((!limits.facade_detail_only || reference_lettering(document.mesh_path) || assets::medium_commercial::refined_lod(document) || assets::high_commercial::owns_lot(document)) && !document.mesh_path.empty() && !append_obj(asset_root,document,texture_slots,generated,error,limits)) return false;
    if (!append_objects(generated,document,texture_slots,limits,error)) return false;
    if (!assets::grocery_market_lettering::append(document,generated,limits,error)) return false;
    if (!limits.facade_detail_only && (generated.vertices.empty() || generated.indices.empty())) { fail(error,"asset has no drawable geometry"); return false; }
    // This authored house has bounded local illumination. Retain its metre
    // coordinates in the unused profile word; the VS decodes then clears it.
    // No per-house light buffers, extra vertices or scene-wide point lights.
    const bool cafe=document.provenance.starts_with("Metroplex Komorebi retro kissaten v5;");
    const bool workshop=document.provenance.starts_with("Metroplex industrial small v2; Repair Workshop;") &&
        document.provenance.find("photographic room proof v1")!=std::string::npos;
    if (document.mesh_path=="models/houses/two_tone_attic_refined.obj" || cafe || workshop) {
        const float angle=document.transform.orientation_degrees*radians_per_degree;
        const float c=std::cos(angle), sn=std::sin(angle);
        for (auto& v:generated.vertices) {
            const float x=v.position[0]/document.transform.size;
            const float z=v.position[2]/document.transform.size;
            const std::array<float,3> local{x*c+z*sn,
                (v.position[1]-document.transform.ground_offset)/document.transform.size,-x*sn+z*c};
            v.road_profile=workshop?0x40000000U:cafe?0x80000000U:0xc0000000U;
            for(unsigned axis=0;axis<3;++axis) {
                const auto q=static_cast<std::uint32_t>(std::lround(std::clamp((local[axis]+8.F)/16.F,0.F,1.F)*1023.F));
                v.road_profile|=q<<(axis*10U);
            }
            v.asset_material|=workshop?architectural_lighting_material_marker:reference_house_lighting_marker;
        }
    }
    const int industrial=assets::industrial_interiors::document_ordinal(document);
    if(industrial>=0) {
        const float angle=document.transform.orientation_degrees*radians_per_degree;
        const float c=std::cos(angle),sn=std::sin(angle);
        for(auto& v:generated.vertices) {
            const float x=v.position[0]/document.transform.size,z=v.position[2]/document.transform.size;
            const std::array<float,3> local{x*c+z*sn,
                (v.position[1]-document.transform.ground_offset)/document.transform.size,-x*sn+z*c};
            v.road_profile=0x20000000U|(static_cast<std::uint32_t>(industrial)<<24U);
            for(unsigned axis=0;axis<3;++axis) {
                const auto q=static_cast<std::uint32_t>(std::lround(std::clamp((local[axis]+32.F)/64.F,0.F,1.F)*255.F));
                v.road_profile|=q<<(axis*8U);
            }
            v.asset_material|=architectural_lighting_material_marker;
        }
    }
    const bool sky_receivers=std::any_of(generated.vertices.begin(),generated.vertices.end(),
        [](const auto& v){return v.color[3]>=1.99F;});
    if(sky_receivers && (limits.compact_facade_panels || limits.facade_detail_only)) {
        // Detail and compact meshes omit complementary walls/ceilings. Sky
        // visibility belongs to the complete document, independent of LOD.
        RoadRenderMesh complete;
        auto complete_limits=limits;
        complete_limits.compact_facade_panels=false;
        complete_limits.facade_detail_only=false;
        if(!build_asset_preview_mesh(asset_root,document,complete,error,complete_limits))return false;
        (void)bake_asset_sky_visibility(generated,&complete);
    } else if(sky_receivers) (void)bake_asset_sky_visibility(generated);
    if(assets::high_commercial::minamo_operational(document))for(auto& v:generated.vertices)
        if(v.road_profile==0U && (v.road_flags&0x80000000U)!=0U){
            const auto q=[](float x,float offset,float span,float maximum){return std::uint32_t(std::lround(std::clamp((x+offset)/span,0.F,1.F)*maximum));};
            // Imported lettering on the movable A-frame follows its stand.
            const bool movable=v.position[0]>8.15F && v.position[0]<9.45F &&
                v.position[1]>.1F && v.position[1]<2.3F && v.position[2]>9.65F && v.position[2]<10.35F;
            v.road_profile=0x50000000U|((movable?2U:7U)<<23U)|q(v.position[0],32,64,255)|
                (q(v.position[1],0,64,127)<<8U)|(q(v.position[2],32,64,255)<<15U);
            v.asset_material|=architectural_lighting_material_marker|0x02000004U|(14U<<3U);
        }
    fill_building_surface_images(generated);
    output=std::move(generated);
    if (error != nullptr) error->clear();
    return true;
}

bool load_asset_preview_obj(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, RoadRenderMesh& output,
    std::string* error, AssetPreviewLimits limits) {
    if (document.mesh_path.empty()) { fail(error,"preview requires an OBJ path"); return false; }
    return build_asset_preview_mesh(asset_root,document,output,error,limits);
}

} // namespace metroplex::graphics
