#pragma once
#include "engine/assets/asset_builder.h"
#include <array>
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::industrial_interiors {
inline constexpr std::array<std::size_t,13> indices{16,17,18,19,20,21,84,85,86,87,88,89,90};
inline constexpr std::array<const char*,13> slugs{"fabrication","warehouse","assembly","freight",
    "foundry","automation","textile","food","coldstore","timber","printing","coatings","recovery"};
inline int ordinal(std::size_t slot) {
    const auto it=std::find(indices.begin(),indices.end(),slot);
    return it==indices.end()?-1:static_cast<int>(it-indices.begin());
}
inline bool active(const AssetDocument& d) {return d.provenance.find("industrial photographic interiors v1")!=std::string::npos;}
inline int document_ordinal(const AssetDocument& d) {
    if(!active(d) || !d.growable.enabled || d.growable.use!=GrowableBuildingUse::Industrial)return -1;
    for(std::size_t i=0;i<indices.size();++i)
        if(d.id==make_test_asset_uuid(0x47524F5741424C45ULL+indices[i]))return static_cast<int>(i);
    return -1;
}
inline std::string texture(std::size_t slot) {
    const int n=ordinal(slot);if(n<0)throw std::invalid_argument("industrial room slot");
    return std::string("industrial_rooms_")+slugs[static_cast<std::size_t>(n)]+"_v01";
}
struct Materials {std::uint16_t office,production,rear,lamp;};
inline Materials add_materials(AssetDocument& d,std::size_t slot) {
    d.provenance+="; industrial photographic interiors v1; purpose-specific day/night rooms";
    const auto room=[&](const char* name,float emission,float roughness,float reflection) {
        const auto i=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture(slot),reflection,roughness,emission,{1,1,1,1},1});return i;
    };
    Materials m{room("Photographic interior: office",.60F,.23F,.28F),
        room("Photographic interior: workshop",.62F,.23F,.28F),
        room("Photographic interior: workshop rear wall",.52F,.83F,.03F),0};
    m.lamp=static_cast<std::uint16_t>(d.materials.size());
    d.materials.push_back({"Metropolitan continuous emission: industrial task light","",
        .03F,.6F,.50F,{.90F,.93F,.88F,1},1});
    return m;
}
inline AssetObject& box(AssetDocument& d,const char* name,std::array<float,3> position,
    std::array<float,3> dimensions,std::uint16_t material) {
    AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=name;
    o.position=position;o.dimensions=dimensions;o.face_materials.fill(material);
    d.objects.push_back(o);return d.objects.back();
}
// The preview compiler emits only the local +Z face for this exact prefix.
// Rotate the object for another facade. Put plates beyond all swept routes.
inline AssetObject& rear(AssetDocument& d,std::array<float,3> position,
    std::array<float,3> dimensions,const Materials& m) {
    return box(d,"Industrial photographic rear wall [face +Z]",position,dimensions,m.rear);
}
} // namespace metroplex::assets::industrial_interiors
