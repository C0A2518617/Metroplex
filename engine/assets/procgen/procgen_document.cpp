#include "engine/assets/procgen/procgen_contract.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <utility>

namespace metroplex::assets::procgen {

DocumentBuilder::DocumentBuilder(AssetDocument& document) : document_(document) {}
DocumentBuilder::DocumentBuilder(AssetDocument& document, std::uint64_t seed, std::size_t object_limit) : document_(document), seed_(seed), object_limit_(object_limit) {}

std::uint16_t DocumentBuilder::material(Semantic semantic, std::string_view name,
    std::string_view texture, std::array<float, 4> color, float roughness,
    float reflectivity, float emission, float texture_scale_m) {
    const auto index = static_cast<std::size_t>(semantic);
    if (index >= static_cast<std::size_t>(Semantic::Count)) throw std::invalid_argument("invalid semantic");
    const std::string base = std::string(kSemanticTag[index]) + " " + std::string(name);
    for (std::size_t i = 0; i < document_.materials.size(); ++i) {
        const auto& m = document_.materials[i];
        const bool matching_name = m.name == base ||
            (m.name.size() > base.size() && m.name.compare(0, base.size(), base) == 0 &&
             m.name.compare(base.size(), 2, " #") == 0);
        if (matching_name && m.texture == texture && m.base_color == color &&
            m.roughness == roughness && m.reflectivity == reflectivity &&
            m.emission == emission && m.texture_scale_m == texture_scale_m)
            return static_cast<std::uint16_t>(i);
    }
    if (document_.materials.size() >= 256U) throw std::length_error("material limit exceeded");
    std::string unique = base;
    for (unsigned suffix = 2; std::any_of(document_.materials.begin(), document_.materials.end(),
        [&](const auto& m) { return m.name == unique; }); ++suffix)
        unique = base + " #" + std::to_string(suffix);
    document_.materials.push_back({unique, std::string(texture), reflectivity, roughness,
        emission, color, texture_scale_m});
    return static_cast<std::uint16_t>(document_.materials.size() - 1U);
}

AssetObject& DocumentBuilder::box(std::string name, std::array<float, 3> centre,
    std::array<float, 3> size, std::uint16_t material_slot) {
    if (document_.objects.size() >= object_limit_) throw std::length_error("object limit exceeded");
    std::uint32_t id = 1;
    for (const auto& object : document_.objects) {
        if (object.id == std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("object id exhausted");
        id = std::max(id, object.id + 1U);
    }
    AssetObject object;
    object.id = id; object.name = std::move(name); object.position = centre;
    object.dimensions = size; object.face_materials.fill(material_slot);
    document_.objects.push_back(std::move(object));
    return document_.objects.back();
}
AssetObject& DocumentBuilder::pane(std::string name, std::array<float, 3> centre,
    float width, float height, float yaw, std::uint16_t slot) {
    auto& object = box(std::move(name), centre, {width, .01F, height}, slot);
    object.kind = AssetObjectKind::Plane; object.rotation_degrees = {90.F, yaw, 0.F};
    return object;
}
AssetObject& DocumentBuilder::cylinder(std::string name, std::array<float, 3> centre,
    float radius, float height, std::uint16_t slot, std::uint32_t segments) {
    auto& object = box(std::move(name), centre, {radius * 2.F, height, radius * 2.F}, slot);
    object.kind = AssetObjectKind::Cylinder; object.segments = segments;
    return object;
}
AssetObject& DocumentBuilder::oriented_box(std::string name, std::array<float, 3> centre,
    std::array<float, 3> size, std::array<float, 3> rotation, std::uint16_t slot) {
    auto& object = box(std::move(name), centre, size, slot);
    object.rotation_degrees = rotation;
    return object;
}
std::uint64_t DocumentBuilder::random(std::uint64_t salt) const noexcept {
    auto value = seed_ + salt + 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}
} // namespace metroplex::assets::procgen
