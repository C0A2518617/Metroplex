#pragma once
// Versioned derived-data package. It never substitutes for city state.
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/geometry_checksum.h"
#include "engine/core/atomic_file.h"
#include <array>
#include <bit>
#include <cstddef>
#include <limits>
#include <cstring>
#include <fstream>
#include <span>
#include <type_traits>
#include <unordered_map>

namespace metroplex::graphics {
struct BuildingPackageEntry {
    std::uint64_t semantic_revision=0;
    std::shared_ptr<const BuildingBaseTile> tile;
};
namespace building_package_detail {
constexpr std::uint64_t format=0x4d5058424c440001ULL;
constexpr std::uint64_t max_items=100000000ULL;
template<class T,std::size_t Extent> bool put(std::ostream& out,std::span<const T,Extent> values) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto bytes=std::as_bytes(values);const auto size=std::uint64_t(values.size());
    const auto hash=geometry_checksum(bytes);
    out.write(reinterpret_cast<const char*>(&size),sizeof size);
    out.write(reinterpret_cast<const char*>(&hash),sizeof hash);
    if (!bytes.empty()) out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    return bool(out);
}
template<class T> bool get(std::istream& in,std::vector<T>& values,std::uint64_t limit=max_items) {
    static_assert(std::is_trivially_copyable_v<T>);
    std::uint64_t size=0,hash=0;
    if (!in.read(reinterpret_cast<char*>(&size),sizeof size) || !in.read(reinterpret_cast<char*>(&hash),sizeof hash) ||
        size>limit || size>std::numeric_limits<std::size_t>::max()/sizeof(T)) return false;
    const auto position=in.tellg();if(position<0)return false;
    in.seekg(0,std::ios::end);const auto end=in.tellg();in.seekg(position);
    if(end<position || size>static_cast<std::uint64_t>(end-position)/sizeof(T))return false;
    values.resize(static_cast<std::size_t>(size));auto bytes=std::as_writable_bytes(std::span(values));
    if (!bytes.empty() && !in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()))) return false;
    return geometry_checksum(bytes)==hash;
}
template<class T> bool scalar_put(std::ostream& out,const T& value) {return put(out,std::span<const T>{&value,1});}
template<class T> bool scalar_get(std::istream& in,T& value) {
    std::vector<T> values;if(!get(in,values,1)||values.size()!=1)return false;value=values[0];return true;
}
// The vector is the final field. Encode only the plain counter prefix, never
// the vector object itself; the format/build fingerprint guards the ABI.
constexpr std::size_t metrics_prefix=offsetof(GrowableBuildingMeshMetrics,rendered_building_ids);
static_assert(std::is_standard_layout_v<GrowableBuildingMeshMetrics>);
inline bool write_tile(std::ostream& out,const BuildingPackageEntry& e) {
    const auto& t=*e.tile;
    if (!t.mesh.utility_anchors.empty()) return false;
    const std::array<std::uint64_t,6> meta{e.semantic_revision,t.tile.key(),static_cast<std::uint64_t>(t.lod),
        t.packed_vertices,t.packed_indices,t.packed_structural};
    const auto prefix=std::span(reinterpret_cast<const std::byte*>(&t.metrics),metrics_prefix);
    return put(out,std::span(meta)) && scalar_put(out,t.geometry_checksum) && scalar_put(out,t.bounds) &&
        put(out,prefix) && put(out,std::span(t.metrics.rendered_building_ids)) &&
        put(out,std::span(t.compressed_geometry)) && put(out,std::span(t.mesh.vertices)) &&
        put(out,std::span(t.mesh.indices)) && put(out,std::span(t.mesh.structural_values)) &&
        put(out,std::span(t.mesh.rigid_height_groups)) && put(out,std::span(t.surface_tags)) && put(out,std::span(t.smoke_ranges));
}
inline bool read_tile(std::istream& in,BuildingPackageEntry& e) {
    std::vector<std::uint64_t> meta;std::vector<std::byte> prefix;
    auto t=std::make_shared<BuildingBaseTile>();
    if(!get(in,meta,6)||meta.size()!=6||meta[2]>static_cast<unsigned>(BuildingBaseLod::District) ||
        !scalar_get(in,t->geometry_checksum)||!scalar_get(in,t->bounds)||
        !get(in,prefix,metrics_prefix)||prefix.size()!=metrics_prefix ||
        !get(in,t->metrics.rendered_building_ids)||!get(in,t->compressed_geometry,1024ULL*1024*1024)||
        !get(in,t->mesh.vertices)||!get(in,t->mesh.indices)||!get(in,t->mesh.structural_values)||
        !get(in,t->mesh.rigid_height_groups)||!get(in,t->surface_tags)||!get(in,t->smoke_ranges))return false;
    std::memcpy(&t->metrics,prefix.data(),metrics_prefix);
    e.semantic_revision=meta[0];t->tile.x=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(meta[1]>>32U));
    t->tile.z=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(meta[1]));
    t->lod=static_cast<BuildingBaseLod>(meta[2]);
    t->packed_vertices=static_cast<std::size_t>(meta[3]);t->packed_indices=static_cast<std::size_t>(meta[4]);
    t->packed_structural=static_cast<std::size_t>(meta[5]);
    if(t->vertex_count()>max_items || t->index_count()>max_items || t->surface_tags.size()!=t->vertex_count() ||
        (!t->compressed_geometry.empty() && (!t->mesh.vertices.empty() || !t->mesh.indices.empty())))return false;
    e.tile=std::move(t);return true;
}
}
inline bool write_building_package(const std::filesystem::path& path,std::uint64_t fingerprint,
    std::span<const BuildingPackageEntry> entries) {
    std::error_code error;std::filesystem::create_directories(path.parent_path(),error);if(error)return false;
    auto staging=path;staging+=".tmp";std::ofstream out(staging,std::ios::binary|std::ios::trunc);
    const auto count=std::uint64_t(entries.size());
    bool ok=building_package_detail::scalar_put(out,building_package_detail::format) &&
        building_package_detail::scalar_put(out,fingerprint) && building_package_detail::scalar_put(out,count);
    for(const auto& e:entries) if(!ok || !e.tile || !building_package_detail::write_tile(out,e)){ok=false;break;}
    out.close();if(ok && out && core::replace_file_atomically(staging,path))return true;
    std::filesystem::remove(staging,error);return false;
}
inline std::unordered_map<std::uint64_t,BuildingPackageEntry> read_building_package(
    const std::filesystem::path& path,std::uint64_t fingerprint) {
    std::ifstream in(path,std::ios::binary);std::uint64_t version=0,stored=0,count=0;
    if(!building_package_detail::scalar_get(in,version)||version!=building_package_detail::format ||
       !building_package_detail::scalar_get(in,stored)||stored!=fingerprint ||
       !building_package_detail::scalar_get(in,count)||count>1000000U)return {};
    std::unordered_map<std::uint64_t,BuildingPackageEntry> entries;entries.reserve(static_cast<std::size_t>(count));
    for(std::uint64_t i=0;i<count;++i) {
        BuildingPackageEntry entry;if(!building_package_detail::read_tile(in,entry))return {};
        if(!entries.emplace(entry.tile->tile.key(),std::move(entry)).second)return {};
    }
    if(in.peek()!=std::char_traits<char>::eof())return {};
    return entries;
}
}
