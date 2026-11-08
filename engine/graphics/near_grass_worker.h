#pragma once
#include "engine/graphics/near_grass.h"
#include "engine/graphics/near_grass_surface_mask.h"
#include <array>
#include <memory>
#include <optional>
#include <unordered_map>

namespace metroplex::graphics {
struct NearGrassJob {
    std::shared_ptr<const terrain::TerrainHeightfield> terrain;
    std::shared_ptr<const transport::RoadNetworkSource> roads;
    std::vector<building::ParcelFootprint> occupied;
    NearGrassRequest request;
    NearGrassSurfaceMask surfaces;
    NearGrassSurfaceMask crevice_surfaces;
    std::unordered_map<transport::RoadSegmentId,double> road_widths;
    std::unordered_map<transport::RoadSegmentId,std::vector<NearGrassSeam>> road_seams;
    std::uint64_t seed{};
    std::int64_t x{}, z{};
    std::array<std::uint64_t,13U> key{};
};
struct NearGrassCompleted {
    NearGrassResult grass;
    NearGrassMetrics metrics;
    std::int64_t x{}, z{};
    std::array<std::uint64_t,13U> key{};
    double generation_ms{};
    [[nodiscard]] bool matches(std::int64_t tile_x, std::int64_t tile_z,
        const std::array<std::uint64_t,13U>& content_key) const noexcept {
        return x == tile_x && z == tile_z && key == content_key;
    }
};
// One immutable job at a time. No worker borrows app state; destruction joins
// the worker. The caller rejects results whose camera/content key is stale.
class NearGrassWorker {
public:
    NearGrassWorker();
    ~NearGrassWorker();
    NearGrassWorker(const NearGrassWorker&) = delete;
    NearGrassWorker& operator=(const NearGrassWorker&) = delete;
    [[nodiscard]] bool busy() const noexcept;
    void submit(NearGrassJob job);
    [[nodiscard]] std::optional<NearGrassCompleted> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
