#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/residential_props.h"

// A second, deliberately small authored building. This is a runnable example,
// not a new builtin or an automatic dressing rule for every residential parcel.
namespace metroplex::examples::courtyard_home {
namespace props = graphics::residential_props;
inline assets::AssetDocument document() {
    assets::AssetDocument doc;
    doc.id=assets::make_test_asset_uuid(0x434F555254594152ULL);
    doc.name="Courtyard home residential props example";
    doc.growable.enabled=true;
    doc.growable.use=assets::GrowableBuildingUse::Residential;
    doc.growable.density=assets::GrowableBuildingDensity::Low;
    doc.growable.level=1;
    doc.growable.footprint_width=6;doc.growable.footprint_depth=5;
    doc.growable.road_frontage=6;
    doc.growable.minimum_scale=doc.growable.maximum_scale=1;
    assets::AssetMaterialSlot wall;wall.name="plaster";wall.base_color={.72F,.70F,.62F,1};
    assets::AssetMaterialSlot trim;trim.name="trim";trim.base_color={.18F,.23F,.25F,1};
    doc.materials={wall,trim};
    const auto box=[&](const char* name,std::array<float,3> position,
        std::array<float,3> dimensions,std::uint16_t material) {
        assets::AssetObject object;
        object.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        object.name=name;object.position=position;object.dimensions=dimensions;
        object.face_materials.fill(material);doc.objects.push_back(object);
    };
    box("courtyard slab",{0,.04F,.4F},{7.8F,.08F,7.4F},0);
    box("single storey body",{0,1.5F,0},{6,3,5},0);
    box("flat roof",{0,3.06F,0},{6.2F,.12F,5.2F},1);
    box("entry",{0,1.1F,2.51F},{1.1F,2.04F,.02F},1);
    for(float x:{-1.8F,1.8F})box("front window",{x,1.75F,2.51F},{1.1F,.9F,.02F},1);
    return doc;
}
struct Item { props::Kind kind;props::P origin;double heading=0; };
// +Z entrance aisle x=[-.65,.65] remains empty. Side fittings attach to x=3.
inline constexpr std::array<Item,8> layout{{
    {props::Kind::Bicycle,{1.6,.08,3.05}},
    {props::Kind::Delivery,{-1.4,.08,3.05}},
    {props::Kind::Umbrella,{-2.2,.08,3.05}},
    {props::Kind::Water,{3,0,-.7}},
    {props::Kind::Laundry,{3,0,-.7}},
    {props::Kind::Outlet,{3,.68,.3}},
    {props::Kind::Pot,{-3.4,.08,-1.8}},
    {props::Kind::Can,{-3.4,.08,-1.1},1.5707963267948966},
}};
// Preconditions: caller has reserved the 9 x 9 m flat lot, placed this unscaled
// building and verified the slab/wall supports. No terrain or parcel guessing.
inline std::size_t append_props(graphics::RoadRenderMesh& mesh,
    const building::ParcelFootprint& frame,double ground_height,
    std::uint64_t saved_seed,float detail_density=1.F,bool surface_only=false) {
    if(surface_only||!std::isfinite(detail_density)||detail_density<=0)return 0;
    props::Builder b{mesh,frame,ground_height,{},0,detail_density>=.75F};
    for(const auto& item:layout) {
        b.origin=item.origin;b.heading=item.heading;
        props::append(b,item.kind,ground_height+.08,saved_seed%3==1);
    }
    return b.parts;
}
inline bool build(const std::filesystem::path& asset_root,
    const building::ParcelFootprint& frame,double ground_height,std::uint64_t saved_seed,
    float detail_density,graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    if(!graphics::build_asset_preview_mesh(asset_root,document(),mesh,error))return false;
    // Asset preview bodies do not populate the optional structural stream.
    // Align it before appending props, whose stream is one byte per vertex.
    mesh.structural_values.resize(mesh.vertices.size(),0);
    graphics::transform_asset_preview_mesh(mesh,frame.center_x,ground_height,frame.center_z,frame.rotation);
    append_props(mesh,frame,ground_height,saved_seed,detail_density);
    return true;
}
} // namespace metroplex::examples::courtyard_home
