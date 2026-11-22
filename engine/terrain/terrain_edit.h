#pragma once

#include "engine/terrain/terrain_heightfield.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <span>
#include <vector>

namespace metroplex::terrain {

// RaiseLower/Flatten remain for save/test compatibility. The explicit names
// are used by the player tool so an operation never relies on an implicit
// strength sign.
enum class TerrainEditOperation : std::uint8_t {
    RaiseLower,
    Flatten,
    Smooth,
    Slope,
    Raise,
    Lower,
    Level,
};
enum class TerrainBrushFalloff : std::uint8_t { Constant, Linear, Smooth };

struct TerrainBrush {
    TerrainEditOperation operation = TerrainEditOperation::RaiseLower;
    double center_x = 0.0;
    double center_z = 0.0;
    double radius = 1.0;
    double strength = 1.0;
    double target_height = 0.0;
    TerrainBrushFalloff falloff = TerrainBrushFalloff::Smooth;
    // Slope uses center/target_height as endpoint A and these values as B.
    // Radius is the half-width of the graded corridor and strength blends the
    // current terrain toward the requested vertical alignment.
    double end_x = 0.0;
    double end_z = 0.0;
    double end_height = 0.0;
    // Optional fully levelled core. Falloff begins outside this radius, which
    // lets road earthworks keep the carriageway clear while blending their
    // outer shoulder into untouched terrain.
    double inner_radius = 0.0;
    // Slope brushes normally have round end caps. Infrastructure approaches
    // use square ends so grading stops at a tunnel portal instead of carving
    // farther into the mountain and moving the portal behind untouched cover.
    bool clamp_to_segment_ends = false;
    bool operator==(const TerrainBrush&) const = default;
};

struct TerrainSampleDelta {
    std::uint32_t index = 0;
    float before = 0.0F;
    float after = 0.0F;
};

struct TerrainPageDelta {
    TerrainPageCoord coord{};
    std::uint64_t before_version = 0;
    std::uint64_t after_version = 0;
    bool before_dirty = false;
    bool after_dirty = true;
    bool before_edited = false;
    bool after_edited = true;
    std::vector<TerrainSampleDelta> samples;
};

struct TerrainEditDelta {
    std::vector<TerrainPageDelta> pages;
    [[nodiscard]] bool empty() const noexcept { return pages.empty(); }
    [[nodiscard]] std::size_t byte_size() const noexcept;
};

struct TerrainBrushPreview {
    bool valid = false;
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
    double center_height = 0.0;
    double target_height = 0.0;
    double cut_volume = 0.0;
    double fill_volume = 0.0;
    std::size_t affected_samples = 0;
    std::string error;
};

struct TerrainBrushDiagnostics {
    TerrainPageLoadTimings residency;
    double sampling_ms = 0.0;
    double write_ms = 0.0;
};

struct TerrainEditResult {
    bool success = false;
    std::vector<TerrainPageCoord> changed_pages;
    std::size_t changed_samples = 0;
    std::size_t rollback_bytes = 0;
    double mutation_ms = 0.0;
    double validation_ms = 0.0;
    double cut_volume = 0.0;
    double fill_volume = 0.0;
    TerrainEditDelta delta;
    std::string error;
};

[[nodiscard]] TerrainBrushPreview preview_terrain_brush(
    const TerrainHeightfield& terrain, const TerrainBrush& brush);

// The UI asks for this potentially large calculation every frame. Reuse it
// only while the entire brush and the terrain surface are unchanged.
class TerrainBrushPreviewCache {
public:
    [[nodiscard]] const TerrainBrushPreview& evaluate(
        const TerrainHeightfield& terrain, const TerrainBrush& brush);
    void clear() noexcept { terrain_ = nullptr; }

private:
    const TerrainHeightfield* terrain_ = nullptr;
    std::uint64_t render_revision_ = 0U;
    TerrainBrush brush_{};
    TerrainBrushPreview preview_{};
};

[[nodiscard]] TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush);
[[nodiscard]] TerrainEditResult apply_terrain_brush(TerrainHeightfield& terrain, const TerrainBrush& brush,
    TerrainBrushDiagnostics* diagnostics);
// Resolve overlapping slope brushes against one unchanged terrain surface.
[[nodiscard]] TerrainEditResult apply_terrain_slope_brushes_batch(
    TerrainHeightfield& terrain, std::span<const TerrainBrush> brushes);
[[nodiscard]] TerrainEditResult apply_terrain_delta(
    TerrainHeightfield& terrain, const TerrainEditDelta& delta, bool forward);
// Combines consecutive dabs into one reversible player stroke. The earliest
// before-value and latest after-value are retained for every touched sample.
void merge_terrain_deltas(TerrainEditDelta& stroke, const TerrainEditDelta& dab);
[[nodiscard]] bool validate_terrain_seams(const TerrainHeightfield& terrain) noexcept;

class TerrainEditHistory {
public:
    explicit TerrainEditHistory(std::size_t capacity = 64U) : capacity_(capacity) {}
    void clear() noexcept;
    void push(TerrainEditDelta delta);
    [[nodiscard]] TerrainEditResult undo(TerrainHeightfield& terrain);
    [[nodiscard]] TerrainEditResult redo(TerrainHeightfield& terrain);
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }
    [[nodiscard]] std::size_t retained_bytes() const noexcept;

private:
    std::size_t capacity_ = 64U;
    std::vector<TerrainEditDelta> undo_;
    std::vector<TerrainEditDelta> redo_;
};

} // namespace metroplex::terrain
