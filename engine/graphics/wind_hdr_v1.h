#pragma once
#include "engine/graphics/asset_preview.h"
#include <cstdint>
#include <vector>
#include "engine/graphics/utility_facility_render.h"

namespace metroplex::graphics {
// A NEW render-only ABI. Never pass this stream to a legacy PSO, serialize it
// into an old asset, or merge this mesh without keeping its second stream.
// Existing RoadRenderMesh, flags, vertex alpha and material schema are unchanged.
struct WindHdrV1Mesh {
    static constexpr std::uint32_t layout_version = 1U;
    RoadRenderMesh legacy_geometry;
    // Bind as R32_FLOAT / EMISSION_HDR_V1, per vertex, input slot2.
    // -1 denotes another material. Nonnegative0..1000 marks the explicitly
    // selected beacon; <=1 STILL decodes the old byte/255 quantization.
    std::vector<float> emission_hdr_v1;
    assets::AssetUuid source_id{};
    double placement_ground=0;
    std::uint16_t material_slot = 19U;
    std::size_t hdr_vertices = 0U;
};

// Separate opt-in API, restricted to the two authored wind UUIDs. The old
// build_asset_preview_mesh API and all existing callers are untouched.
// Conflicting packed keys, unresolved appearances and special geometry fail
// closed rather than guessing material ownership from a saturated byte.
[[nodiscard]] bool build_wind_hdr_v1(const std::filesystem::path& asset_root,
    const assets::AssetDocument& document, WindHdrV1Mesh& output,
    std::string* error = nullptr, AssetPreviewLimits limits = {});

// CPU equivalent of the VERSION1 PS decode, useful to test the wire contract.
// A legacy PSO never reads an auxiliary stream at all.
[[nodiscard]] float decode_wind_hdr_v1(float auxiliary,
    std::uint32_t legacy_road_flags) noexcept;
[[nodiscard]] float encode_wind_hdr_v1(float emission) noexcept;
}

namespace metroplex::graphics {
[[nodiscard]] bool validate_wind_hdr_v1(const WindHdrV1Mesh& mesh,
    std::string* error = nullptr);
[[nodiscard]] bool place_wind_hdr_v1(const WindHdrV1Mesh& local,
    ui::UtilityFacilityKind kind, double x, double z, double rotation,
    const terrain::TerrainHeightfield* terrain, WindHdrV1Mesh& output,
    std::string* error = nullptr);
// Explicit versioned-only append; never goes through a generic mesh merge.
[[nodiscard]] bool append_wind_hdr_v1(WindHdrV1Mesh& destination,
    const WindHdrV1Mesh& source, std::string* error = nullptr);
}
