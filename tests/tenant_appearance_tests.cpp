#include "engine/graphics/tenant_storefront.h"
#include "engine/app/tenant_appearance.h"
#include <array>
#include <string>
int main() {
    using namespace metroplex;
    using A=building::TenantAppearance;
    economy::BuildingTenantState tenants{};
    if(app::tenant_appearance(nullptr)!=A::Unspecified || app::tenant_appearance(&tenants)!=A::Unspecified)return 16;
    tenants.floor_area[static_cast<std::size_t>(economy::FirmIndustry::PrivateHealthcare)]=80;
    tenants.floor_area[static_cast<std::size_t>(economy::FirmIndustry::PrivateEducation)]=40;
    if(app::tenant_appearance(&tenants)!=A::Medical)return 17;
    tenants.floor_area[static_cast<std::size_t>(economy::FirmIndustry::PrivateEducation)]=100;
    if(app::tenant_appearance(&tenants)!=A::Education)return 18;
    building::ParcelBuildingConfig config{};config.maximum_parcels_per_chunk=1;
    config.maximum_starts=1;config.maximum_building_evaluations=1;config.construction_duration_low=1;
    building::ParcelBuildingSystem system(1,config);
    const building::ParcelFormationInput formation{1,1.,1,1.,0.,building::BuildingUse::Mixed,1.};
    if(system.rebuild_dirty(std::span{&formation,1})!=1||system.parcels().empty())return 1;
    building::ParcelDevelopmentInput input{};
    input.demand[static_cast<std::size_t>(building::BuildingUse::Mixed)]=1;
    input.demand[static_cast<std::size_t>(building::BuildingUse::Residential)]=4;
    input.land_value=.6;input.accessibility=.8;input.utility_service={1,1,1,1,1};
    const auto parcel=system.parcels().front();
    const auto id=system.force_develop({parcel.id,parcel.generation},input,0).id;
    if(id==0)return 2;
    const auto saved=system.capture_persistent_state();
    const auto authoritative_hash=system.metrics().state_hash;
    if(!system.set_tenant_appearance(id,A::Retail)||system.tenant_appearance(id)!=A::Retail)return 3;
    const auto snapshot=system;
    const auto revision=system.tenant_appearance_revision();
    if(system.set_tenant_appearance(id,A::Retail)||system.tenant_appearance_revision()!=revision)return 4;
    if(!system.set_tenant_appearance(id,A::Medical)||snapshot.tenant_appearance(id)!=A::Retail)return 5;
    if(system.metrics().state_hash!=authoritative_hash||system.set_tenant_appearance(0,A::Medical))return 6;
    std::string error;
    if(!system.restore_persistent_state(saved,&error)||system.tenant_appearance(id)!=A::Unspecified)return 7;
    graphics::RoadRenderMesh mesh;
    graphics::append_japanese_sign_face(mesh,0,3,0,4,1,0,58);
    graphics::append_japanese_sign_face(mesh,8,3,0,4,1,0,49); // Parking wayfinding is independent.
    const auto before=mesh;
    if(!graphics::apply_tenant_signage(mesh,0,A::Medical,id))return 8;
    if(mesh.vertices.size()!=before.vertices.size()||mesh.indices!=before.indices)return 9;
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto& a=mesh.vertices[i];const auto& b=before.vertices[i];
        if(!std::equal(std::begin(a.position),std::end(a.position),std::begin(b.position)) ||
           !std::equal(std::begin(a.road_coordinates),std::end(a.road_coordinates),std::begin(b.road_coordinates)))return 10;
        if(((a.road_flags>>24)&127U)!=(i<4?65U:49U))return 11;
    }
    if(!graphics::apply_tenant_signage(mesh,0,A::Education,id)||((mesh.vertices[0].road_flags>>24)&127U)!=120U)return 12;
    const std::array appearances{A::Retail,A::Dining,A::Medical,A::Education};
    for(std::size_t i=0;i<appearances.size();++i)for(std::size_t j=i+1;j<appearances.size();++j)
        if(graphics::tenant_sign_texture(appearances[i],id)==graphics::tenant_sign_texture(appearances[j],id))return 13;
    graphics::RoadRenderMesh plaque;
    graphics::append_tenant_identity_plaque(plaque,{0,0,8,10,0},8,10,2.8F,A::Education,id);
    if(plaque.vertices.size()!=4||plaque.indices.size()!=6||plaque.vertices.front().position[2]<=5)return 14;
    if(!graphics::is_japanese_sign_texture(120))return 15;
    return 0;
}
