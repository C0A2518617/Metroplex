#pragma once

#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_boarding_marks.h"
#include "engine/graphics/rail_station_approach_indicator.h"

#include <array>
#include <cstdint>
#include <span>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::graphics {

// All vertical measurements share the canopy's base (rail datum + boarding
// height - .08). The housing leaves 2.23 m above the deck on hall exits.
// The opaque live inset covers the static service-guide face.
inline constexpr double station_information_body_bottom = 2.31;
inline constexpr double station_information_body_top = 3.00;
inline constexpr double station_information_panel_bottom = 2.35;
inline constexpr double station_information_panel_top = 2.96;
inline constexpr double station_information_face_depth = .190;
inline constexpr double station_information_text_depth = .194;
inline constexpr std::size_t maximum_station_information_boards = 16U;
inline constexpr std::size_t maximum_station_information_vehicles = 4096U;
inline constexpr std::size_t maximum_station_information_glyph_runs = 65536U;
inline constexpr std::uint64_t station_information_refresh_ticks = 20U;

struct RailStationInformationAnchor {
    rail::RailStationId station_id = 0U;
    unsigned platform = 0U;
    double x = 0.0, z = 0.0, elevation = 0.0, heading = 0.0;
    double along = 0.0, lateral = 0.0, width = 3.70;
    // -1 keeps the existing platform-wide Local board contract.
    int track_index = -1;
    rail::RailStationLayout layout = rail::RailStationLayout::LocalThreeCar;
};

enum class RailStationInformationStatus : std::uint8_t {
    Live, NoService, Suspended, Unavailable, NoUpcomingTrain
};
enum class RailStationInformationTime : std::uint8_t { ArrivalEstimate, DepartureEstimate, Unknown };

struct RailStationInformationRow {
    rail::RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U;
    unsigned track_index = 0U;
    RailStationInformationTime time_kind = RailStationInformationTime::Unknown;
    // Relative authoritative simulation seconds, never a solar/wall-clock time.
    // -1 means that a signal or unavailable runtime prevents prediction.
    int estimated_seconds = -1;
    std::string type, train_id, time, destination, track, remarks;
    std::array<float,3> color{.45F,.84F,.57F};
    bool dwelling = false;
};

enum class RailStationApproachStatus : std::uint8_t { Quiet, Stopping, Through };

struct RailStationApproachIndicator {
    RailStationInformationAnchor anchor;
    bool enabled = false, lit = false;
    RailStationApproachStatus status = RailStationApproachStatus::Quiet;
    rail::RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U, track_index = 0U;
    double distance_metres = 0.0;
    std::string label; // Blank while quiet/unavailable, never a no-trains claim.
};

struct RailStationInformationBoard {
    RailStationInformationAnchor anchor;
    StationBoardingMarks boarding_marks;
    RailStationApproachIndicator approach;
    RailStationInformationStatus status = RailStationInformationStatus::NoService;
    std::string line_name, direction, status_label;
    std::array<float,3> line_color{.25F,.52F,.60F};
    std::array<RailStationInformationRow,2U> rows{};
    std::size_t row_count = 0U;
};

struct RailStationInformationSnapshot {
    std::vector<RailStationInformationBoard> boards;
    std::size_t vehicles_examined = 0U;
    std::size_t approach_queries = 0U;
    bool truncated = false;
};

// A single timeline lookup per relevant vehicle, shared by all requested
// boards. Caller inputs and returned text are bounded; no network state changes.
[[nodiscard]] RailStationInformationSnapshot build_rail_station_information(
    const rail::RailNetwork&, std::span<const rail::RailVehicleRuntime* const>,
    std::span<const RailStationInformationAnchor>, std::uint64_t simulation_tick = 0U);
[[nodiscard]] double rail_station_information_formation_elevation(
    const rail::RailNetwork&, const rail::RailStation&, const terrain::TerrainHeightfield*);
[[nodiscard]] std::vector<RailStationInformationAnchor> rail_station_information_anchors(
    const rail::RailNetwork&, const terrain::TerrainHeightfield* = nullptr,
    const RoadRenderBounds* = nullptr, CorridorRenderLod = CorridorRenderLod::Near);
[[nodiscard]] RoadRenderMesh build_rail_station_information_mesh(
    const RailStationInformationSnapshot&);

// The caller supplies its existing static-rail/terrain/asset revision and the
// authoritative 20 Hz simulation tick. Invalidate on replacing a world at the
// same tick/revision. Pause and solar-clock edits cannot advance this display.
// An optional monotonic presentation clock caps ordinary simulated-time
// refreshes at4Hz even at100x speed. Content/binding/coverage/LOD changes,
// invalidation and backwards simulation time bypass that cap. Presentation
// time never enters a prediction. Omit the clock for deterministic callers.
// refresh_count() is instrumentation for tests/performance, not a world epoch.
class RailStationInformationCache {
public:
    bool update(const rail::RailNetwork&, std::span<const rail::RailVehicleRuntime* const>,
        std::uint64_t simulation_tick, std::uint64_t content_revision,
        const terrain::TerrainHeightfield* = nullptr, const RoadRenderBounds* = nullptr,
        CorridorRenderLod = CorridorRenderLod::Near,
        std::optional<std::uint64_t> presentation_milliseconds = std::nullopt);
    void invalidate() noexcept { valid_ = false; }
    [[nodiscard]] const RailStationInformationSnapshot& snapshot() const noexcept { return snapshot_; }
    [[nodiscard]] const RoadRenderMesh& mesh() const noexcept { return mesh_; }
    [[nodiscard]] std::uint64_t refresh_count() const noexcept { return refresh_count_; }
private:
    bool valid_ = false;
    std::uint64_t key_ = 0U, content_key_ = 0U, refresh_count_ = 0U;
    std::uint64_t last_observed_simulation_tick_ = 0U;
    std::optional<std::uint64_t> last_presentation_milliseconds_;
    RailStationInformationSnapshot snapshot_;
    RoadRenderMesh mesh_;
};

} // namespace metroplex::graphics
