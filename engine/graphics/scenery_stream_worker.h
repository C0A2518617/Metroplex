#pragma once
#include "engine/graphics/near_grass.h"
#include "engine/graphics/riparian_dressing.h"
#include "engine/graphics/terrain_render.h"
#include "engine/land_use/area.h"
#include <array>
#include <memory>
#include <optional>

namespace metroplex::graphics {
struct RiparianStreamJob {
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::shared_ptr<const transport::RoadNetworkSource> roads;
    std::vector<building::ParcelFootprint> parcels;
    std::vector<land_use::PlacedArea> areas;
    std::array<std::uint64_t,5> key{}; // world epoch, terrain, roads, buildings, facilities
    std::int32_t x{}, z{};
};
struct RiparianStreamResult {
    std::array<std::uint64_t,5> key{};
    std::int32_t x{}, z{};
    std::shared_ptr<const RoadRenderMesh> mesh;
    double generation_ms{};
};
class RiparianStreamWorker {
public:
    RiparianStreamWorker();
    ~RiparianStreamWorker();
    bool busy() const noexcept;
    void submit(RiparianStreamJob job);
    std::optional<RiparianStreamResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};

struct WaterStreamJob {
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::vector<terrain::TerrainPageCoord> coords;
    std::uint64_t epoch{}, content{};
};
struct WaterStreamResult {
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::vector<WaterRenderPage> pages;
    std::uint64_t epoch{}, content{};
};
class WaterStreamWorker {
public:
    WaterStreamWorker();
    ~WaterStreamWorker();
    bool busy() const noexcept;
    void submit(WaterStreamJob job);
    std::optional<WaterStreamResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
