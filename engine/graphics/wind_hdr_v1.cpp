#include "engine/graphics/wind_hdr_v1.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>
#include <limits>
#include <cstring>

namespace metroplex::graphics {
namespace {
bool fail_hdr(std::string* error, const char* message) {
    if (error) *error = message;
    return false;
}
std::uint32_t material_key(const assets::AssetMaterialSlot& m) noexcept {
    const auto q=[](float x){return static_cast<std::uint32_t>(
        std::lround(std::clamp(x,0.0F,1.0F)*255.0F));};
    return q(m.reflectivity)|(q(m.roughness)<<8U)|(q(m.emission)<<16U);
}
}
float encode_wind_hdr_v1(float emission) noexcept {
    return std::isfinite(emission) && emission>=0.0F && emission<=1000.0F ?
        emission : -1.0F;
}
float decode_wind_hdr_v1(float auxiliary, std::uint32_t legacy_flags) noexcept {
    const float legacy=float((legacy_flags>>16U)&255U)/255.0F;
    return std::isfinite(auxiliary) && auxiliary>1.0F && auxiliary<=1000.0F ?
        auxiliary : legacy;
}

bool build_wind_hdr_v1(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, WindHdrV1Mesh& output,
    std::string* error, AssetPreviewLimits limits) {
    if (!assets::validate(document,error)) return false;
    const auto uuid=assets::to_string(document.id);
    if(uuid!="a5510005-75000005-b1000005-c0000005" &&
       uuid!="a551000c-7500000c-b100000c-c000000c")
        return fail_hdr(error,"HDRv1 supports only explicit authored wind UUIDs");
    if(!document.appearances.empty())
        return fail_hdr(error,"HDRv1 requires resolved explicit appearance, no overrides");
    if(!document.mesh_path.empty() || document.growable.enabled ||
       document.provenance!="Metroplex procedural low-poly utility set")
        return fail_hdr(error,"HDRv1 unsupported imported/special/growable document");
    if(limits.compact_facade_panels || limits.facade_detail_only)
        return fail_hdr(error,"HDRv1 requires full wind geometry");
    constexpr std::uint16_t slot=19U;
    if(document.materials.size()<=slot)
        return fail_hdr(error,"HDRv1 wind beacon slot missing");
    const auto& beacon=document.materials[slot];
    if(beacon.name!="AviationBeacon" || beacon.alpha_mode!=assets::AssetAlphaMode::Opaque ||
       beacon.double_sided || beacon.base_color[3]!=1.0F)
        return fail_hdr(error,"HDRv1 requires opaque unit-alpha beacon");
    for(const auto& object:document.objects) {
        if(object.kind==assets::AssetObjectKind::ImportedMesh ||
           object.name.find("[shared:")!=std::string::npos)
            return fail_hdr(error,"HDRv1 unsupported generated shared/imported object");
    }
    const auto key=material_key(beacon);
    // Compare a deliberately COARSER key than the full packed material. If
    // even this key is unique, no distinct material can own a selected vertex
    // (texture/scheduling bits can only distinguish additional materials).
    // Appearance overrides are rejected above, not silently reinterpreted.
    for(std::size_t i=0;i<document.materials.size();++i)
        if(i!=slot && material_key(document.materials[i])==key)
            return fail_hdr(error,"HDRv1 ambiguous saturated material key");
    WindHdrV1Mesh result;
    result.source_id=document.id;
    if(!build_asset_preview_mesh(asset_root,document,result.legacy_geometry,error,limits))
        return false;
    result.emission_hdr_v1.assign(result.legacy_geometry.vertices.size(),-1.0F);
    bool found=false;
    for(std::size_t i=0;i<result.legacy_geometry.vertices.size();++i) {
        const auto& vertex=result.legacy_geometry.vertices[i];
        if(vertex.road_profile!=0U)
            return fail_hdr(error,"HDRv1 unexpected authored profile metadata");
        if((vertex.road_flags&0x80000000U)==0U)
            return fail_hdr(error,"HDRv1 unexpected non-authored geometry");
        if((vertex.road_flags&0x00ffffffU)!=key) continue;
        found=true;
        // Window texture identity hashes in bits2..7 are valid and retained.
        // Nothing is rewritten into alpha, flags, texture or coordinate bits.
        if((vertex.asset_material&~0x0000fffcU)!=0U)
            return fail_hdr(error,"HDRv1 unexpected beacon material semantics");
        result.emission_hdr_v1[i]=encode_wind_hdr_v1(beacon.emission);
        if(beacon.emission>1.0F) ++result.hdr_vertices;
    }
    if(!found) return fail_hdr(error,"HDRv1 explicit beacon material is not drawn");
    if(!validate_wind_hdr_v1(result,error)) return false;
    output=std::move(result);
    if(error)error->clear();
    return true;
}
}

namespace metroplex::graphics {
bool validate_wind_hdr_v1(const WindHdrV1Mesh& mesh,std::string* error) {
    const auto& old=mesh.legacy_geometry;
    if(mesh.emission_hdr_v1.size()!=old.vertices.size() || old.indices.size()%3U)
        return fail_hdr(error,"wind HDR stream/index size mismatch");
    if(old.vertices.empty()!=old.indices.empty())
        return fail_hdr(error,"wind HDR partial empty mesh");
    if(!old.structural_values.empty() &&
       (old.structural_values.size()!=old.vertices.size() ||
        std::any_of(old.structural_values.begin(),old.structural_values.end(),[](auto tag){return tag!=0U;})))
        return fail_hdr(error,"wind HDR unexpected structural actor tags");
    std::size_t hdr=0;
    for(std::size_t i=0;i<old.vertices.size();++i) {
        const auto& v=old.vertices[i];const float e=mesh.emission_hdr_v1[i];
        if(!std::isfinite(e) || !(e==-1.F || (e>=0.F && e<=1000.F)))
            return fail_hdr(error,"wind HDR invalid auxiliary value");
        if(v.road_profile!=0U || (v.road_flags&0x80000000U)==0U ||
           v.color[3]!=1.F || (v.asset_material&clear_glazing_material_marker)==clear_glazing_material_marker)
            return fail_hdr(error,"wind HDR requires ordinary opaque authored surfaces");
        for(float x:v.position)if(!std::isfinite(x))
            return fail_hdr(error,"wind HDR nonfinite world position");
        if(e>1.F)++hdr;
    }
    if(hdr!=mesh.hdr_vertices) return fail_hdr(error,"wind HDR count mismatch");
    for(std::size_t i=0;i<old.indices.size();i+=3U) {
        const auto a=old.indices[i],b=old.indices[i+1U],c=old.indices[i+2U];
        if(a>=old.vertices.size() || b>=old.vertices.size() || c>=old.vertices.size())
            return fail_hdr(error,"wind HDR index out of bounds");
        if(mesh.emission_hdr_v1[a]!=mesh.emission_hdr_v1[b] ||
           mesh.emission_hdr_v1[a]!=mesh.emission_hdr_v1[c])
            return fail_hdr(error,"wind HDR mixed-role primitive");
    }
    return true;
}
bool place_wind_hdr_v1(const WindHdrV1Mesh& local,ui::UtilityFacilityKind kind,
    double x,double z,double rotation,const terrain::TerrainHeightfield* terrain,
    WindHdrV1Mesh& output,std::string* error) {
    if(!validate_wind_hdr_v1(local,error))return false;
    const auto uuid=assets::to_string(local.source_id);
    if(!((kind==ui::UtilityFacilityKind::WindTurbine && uuid=="a5510005-75000005-b1000005-c0000005") ||
         (kind==ui::UtilityFacilityKind::LargeWindTurbine && uuid=="a551000c-7500000c-b100000c-c000000c")))
        return fail_hdr(error,"wind HDR model/kind mismatch");
    auto placed=local;
    placed.placement_ground=utility_facility_placement_height(kind,x,z,rotation,terrain);
    // Normal facilities ALWAYS prepend a terrain-closing foundation. Build the
    // identical prefix through the ordinary builder with a NONNULL empty
    // authored model, so no procedural wind fallback can be inserted.
    const RoadRenderMesh empty;
    const auto foundation=build_utility_facility_mesh(kind,x,z,rotation,terrain,false,true,&empty);
    const auto base=foundation.vertices.size();
    if(base==0)return fail_hdr(error,"wind HDR normal foundation unexpectedly empty");
    placed.legacy_geometry=build_utility_facility_mesh(kind,x,z,rotation,terrain,false,true,&local.legacy_geometry);
    if(placed.legacy_geometry.vertices.size()!=base+local.legacy_geometry.vertices.size() ||
       placed.legacy_geometry.indices.size()!=foundation.indices.size()+local.legacy_geometry.indices.size())
        return fail_hdr(error,"wind HDR unexpected normal foundation/body ownership");
    if(std::memcmp(foundation.vertices.data(),placed.legacy_geometry.vertices.data(),base*sizeof(RoadRenderVertex))!=0 ||
       !std::equal(foundation.indices.begin(),foundation.indices.end(),placed.legacy_geometry.indices.begin()))
        return fail_hdr(error,"wind HDR normal foundation prefix changed");
    for(std::size_t i=0;i<local.legacy_geometry.indices.size();++i)
        if(placed.legacy_geometry.indices[foundation.indices.size()+i]!=base+local.legacy_geometry.indices[i])
            return fail_hdr(error,"wind HDR normal body index offset changed");
    placed.emission_hdr_v1.assign(base,-1.F);
    placed.emission_hdr_v1.insert(placed.emission_hdr_v1.end(),local.emission_hdr_v1.begin(),local.emission_hdr_v1.end());
    if(!validate_wind_hdr_v1(placed,error))return false;
    for(std::size_t i=0;i<local.legacy_geometry.vertices.size();++i) {
        const auto& a=local.legacy_geometry.vertices[i];
        const auto& b=placed.legacy_geometry.vertices[base+i];
        if(a.road_flags!=b.road_flags || a.asset_material!=b.asset_material ||
           a.road_coordinates[0]!=b.road_coordinates[0] || a.road_coordinates[1]!=b.road_coordinates[1])
            return fail_hdr(error,"wind HDR placement changed material ordering");
    }
    output=std::move(placed);return true;
}
bool append_wind_hdr_v1(WindHdrV1Mesh& destination,const WindHdrV1Mesh& source,std::string* error) {
    if(!validate_wind_hdr_v1(destination,error) || !validate_wind_hdr_v1(source,error))return false;
    const auto base=destination.legacy_geometry.vertices.size();
    if(base>std::numeric_limits<std::uint32_t>::max() ||
       source.legacy_geometry.vertices.size()>std::numeric_limits<std::uint32_t>::max()-base)
        return fail_hdr(error,"wind HDR merged vertex index overflow");
    if(base+source.legacy_geometry.vertices.size()>300000U ||
       destination.legacy_geometry.indices.size()+source.legacy_geometry.indices.size()>900000U)
        return fail_hdr(error,"wind HDR explicit diagnostic batch budget exceeded");
    auto merged=destination;
    auto& old=merged.legacy_geometry;
    old.vertices.insert(old.vertices.end(),source.legacy_geometry.vertices.begin(),source.legacy_geometry.vertices.end());
    for(auto index:source.legacy_geometry.indices)old.indices.push_back(static_cast<std::uint32_t>(base)+index);
    if(old.structural_values.size()!=base)old.structural_values.resize(base,0U);
    if(source.legacy_geometry.structural_values.size()==source.legacy_geometry.vertices.size())
        old.structural_values.insert(old.structural_values.end(),source.legacy_geometry.structural_values.begin(),source.legacy_geometry.structural_values.end());
    else old.structural_values.resize(old.vertices.size(),0U);
    merged.emission_hdr_v1.insert(merged.emission_hdr_v1.end(),source.emission_hdr_v1.begin(),source.emission_hdr_v1.end());
    merged.hdr_vertices+=source.hdr_vertices;
    if(!validate_wind_hdr_v1(merged,error))return false;
    destination=std::move(merged);return true;
}
}
