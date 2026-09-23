#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace metroplex::assets {
// These are fictional business identities printed by generate_japanese_signs.
// Read the active authored faces, not unused material slots: the same identity
// then supplies the inspection title, frontage and optional street dressing.
struct BusinessSignIdentity { std::string_view texture, name; std::uint32_t id; };
inline constexpr auto business_sign_identities = std::to_array<BusinessSignIdentity>({
    {"sign_shop", "さくら商店", 46}, {"sign_factory", "中央工業", 47},
    {"sign_office", "東都事務所", 48},
    {"sign_grocery_aoba", "青葉青果", 58}, {"sign_diner_minato", "お食事処 みなと", 59},
    {"sign_barber_nakamura", "理容 ナカムラ", 60}, {"sign_cafe_komorebi", "喫茶 こもれび", 61},
    {"sign_pharmacy_hikari", "ひかり薬局", 62}, {"sign_bakery_mugi", "ベーカリー 麦", 63},
    {"sign_realtor_machi", "まち不動産", 64}, {"sign_clinic_sakura", "さくらクリニック", 65},
    {"sign_tenant_yamate", "山手ビル", 66}, {"sign_izakaya_yoi", "居酒屋 宵", 67},
    {"sign_ramen_hachiban", "中華そば 八番", 68}, {"sign_laundry_sora", "コインランドリー 空", 69},
    {"sign_department_mitsuba", "三葉百貨店", 78}, {"sign_family_hoshino", "ほしの", 79},
    {"sign_electronics_hikari", "ヒカリカメラ", 80},
    {"sign_office_design", "青葉設計", 96}, {"sign_office_software", "新川ソフト", 97},
    {"sign_office_business", "港ビジネスセンター", 98},
    {"sign_industry_workshop", "旭製作所", 99}, {"sign_industry_logistics", "港倉庫", 100},
    {"sign_industry_foundry", "中央鋳造", 101},
});

inline bool uses_business_texture(const AssetDocument& doc, std::string_view texture) {
    for (const auto& object : doc.objects)
        for (const auto slot : object.face_materials)
            if (slot < doc.materials.size() && doc.materials[slot].texture == texture) return true;
    return false;
}

inline const BusinessSignIdentity* primary_business_identity(const AssetDocument& doc) {
    // A named landlord or anchor identifies the whole property; its tenants
    // can keep their individual shop signs instead of becoming unrelated ads.
    for (const auto id : {78U, 79U, 80U, 66U})
        for (const auto& sign : business_sign_identities)
            if (sign.id == id && uses_business_texture(doc, sign.texture)) return &sign;
    for (const auto& sign : business_sign_identities)
        if (uses_business_texture(doc, sign.texture)) return &sign;
    return nullptr;
}

inline std::string signed_building_name(const AssetDocument& doc) {
    if(doc.provenance.starts_with("Metroplex metropolitan architecture")) return doc.name;
    const auto* primary = primary_business_identity(doc);
    if (!primary) return {};
    if (primary->id == 66 || (primary->id >= 78 && primary->id <= 80))
        return std::string(primary->name);
    std::string name;
    for (const auto& sign : business_sign_identities) {
        if (!uses_business_texture(doc, sign.texture)) continue;
        if (!name.empty()) name += "・";
        name += sign.name;
    }
    return name;
}

inline void apply_business_identity(AssetDocument& doc, std::size_t index) {
    if (doc.growable.use == GrowableBuildingUse::Residential) return;
    for (auto& material : doc.materials) {
        if (material.texture == "sign_shop") {
            constexpr const char* shops[]{"sign_grocery_aoba", "sign_cafe_komorebi",
                "sign_bakery_mugi", "sign_pharmacy_hikari", "sign_laundry_sora"};
            material.texture = doc.growable.density == GrowableBuildingDensity::Low ?
                shops[index % std::size(shops)] : "sign_tenant_yamate";
        } else if (material.texture == "sign_office") {
            constexpr const char* offices[]{"sign_office_design", "sign_office_software", "sign_office_business"};
            material.texture = doc.name.find("Clinic") != std::string::npos ?
                "sign_clinic_sakura" : offices[index % std::size(offices)];
        } else if (material.texture == "sign_factory") {
            material.texture = doc.name.find("Warehouse") != std::string::npos ||
                doc.name.find("Freight") != std::string::npos ? "sign_industry_logistics" :
                doc.name.find("Foundry") != std::string::npos ? "sign_industry_foundry" : "sign_industry_workshop";
        }
    }
    // A generic vertical landlord sign cannot advertise Yamate on a cafe.
    // Keep an authored sleeve only when that business is present in the building.
    const bool tenant = uses_business_texture(doc, "sign_tenant_yamate");
    for (auto& material : doc.materials)
        if (material.texture == "sign_vertical_tenant" && !tenant) {
            if (uses_business_texture(doc, "sign_cafe_komorebi")) material.texture = "sign_vertical_cafe";
            else material.texture.clear(); // neutral architectural board; never invented tenant text
        }
}
} // namespace metroplex::assets
