#include "engine/terrain/terrain_footprint.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_edit.h"

#include <cmath>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>

namespace {

bool require(bool condition, std::string_view message) {
    if (!condition)
        std::cerr << "terrain footprint test failed: " << message << '\n';
    return condition;
}

bool nearly_equal(double left, double right) noexcept {
    return std::abs(left - right) <= 1.0e-9;
}

void set_lattice_height(metroplex::terrain::TerrainPage& page,
    std::uint32_t x, std::uint32_t z, float height) {
    page.heights[static_cast<std::size_t>(z) * page.resolution + x] = height;
}

} // namespace

int main() {
    using metroplex::terrain::RotatedTerrainFootprint;
    using metroplex::terrain::TerrainConfig;
    using metroplex::terrain::TerrainFixture;
    using metroplex::terrain::TerrainHeightfield;
    using metroplex::terrain::sample_footprint_render_height_extrema;
    using metroplex::terrain::terrain_supports_facility;

    TerrainConfig flat_config{};
    flat_config.resolution = 65U;
    flat_config.sample_spacing = 1.0;
    flat_config.fixture = TerrainFixture::Flat;
    flat_config.amplitude = 0.0;
    TerrainHeightfield flat(flat_config);

    const auto flat_extrema = sample_footprint_render_height_extrema(
        flat, {13.25, 21.75, 24.0, 18.0, 0.61});
    if (!require(flat_extrema.has_value(),
            "valid rotated footprint was rejected") ||
        !require(nearly_equal(flat_extrema->minimum, 0.0) &&
            nearly_equal(flat_extrema->maximum, 0.0) &&
            nearly_equal(flat_extrema->relief(), 0.0),
            "flat terrain did not produce zero extrema")) {
        return 1;
    }
    if (!require(terrain_supports_facility(
            flat, {13.25, 21.75, 24.0, 18.0, 0.61}),
            "flat facility footprint was rejected")) {
        return 1;
    }

    // Large facilities (such as the 300x240 m power plant) on the standard
    // 0.5 m terrain lattice exceed 262,144 samples, yet must succeed on flat ground.
    TerrainConfig fine_flat_config = flat_config;
    fine_flat_config.sample_spacing = 0.5;
    TerrainHeightfield fine_flat(fine_flat_config);
    if (!require(terrain_supports_facility(
            fine_flat, {0.0, 0.0, 300.0, 240.0, 0.0}),
            "300x240 m flat facility at 0.5 m spacing was rejected") ||
        !require(terrain_supports_facility(
            fine_flat, {0.0, 0.0, 300.0, 240.0, 0.78539816339744830962}),
            "rotated 300x240 m flat facility at 0.5 m spacing was rejected")) {
        return 1;
    }

    // These isolated edits lie inside a thin footprint rotated 45 degrees,
    // but not at its centre or corners.  A five-point probe misses both.  The
    // outliers farther along the perpendicular axis must not contaminate it.
    TerrainHeightfield edited(flat_config);
    auto& page = edited.ensure_resident({0, 0});
    set_lattice_height(page, 20U, 19U, 11.0F);
    set_lattice_height(page, 13U, 14U, -7.0F);
    set_lattice_height(page, 24U, 24U, 100.0F);
    set_lattice_height(page, 8U, 24U, -100.0F);
    page.edited = true;
    page.dirty = true;
    ++page.version;
    if (!require(edited.release({0, 0}),
            "edited page could not be evicted for stored-page coverage")) {
        return 1;
    }
    constexpr double quarter_turn = 0.78539816339744830962;
    const auto edited_extrema = sample_footprint_render_height_extrema(
        edited, {16.0, 16.0, 10.0, 4.0, quarter_turn});
    if (!require(edited_extrema.has_value(),
            "rotated footprint over an edited stored page was rejected") ||
        !require(nearly_equal(edited_extrema->minimum, -7.0),
            "isolated edited pit was missed") ||
        !require(nearly_equal(edited_extrema->maximum, 11.0),
            "isolated edited peak was missed") ||
        !require(nearly_equal(edited_extrema->relief(), 18.0),
            "edited terrain relief is incorrect") ||
        !require(terrain_supports_facility(
            edited, {16.0, 16.0, 10.0, 4.0, quarter_turn}, 18.0),
            "rotated facility at the relief limit was rejected") ||
        !require(!terrain_supports_facility(
            edited, {16.0, 16.0, 10.0, 4.0, quarter_turn}, 17.99),
            "rotated uneven facility above the relief limit was accepted")) {
        return 1;
    }

    // The product limit is inclusive. A footprint with exactly 2.5 metres of
    // relief remains legal, while both a lower caller limit and terrain just
    // above the product limit reject it.
    TerrainHeightfield boundary(flat_config);
    auto& boundary_page = boundary.ensure_resident({0, 0});
    set_lattice_height(boundary_page, 10U, 10U, 2.5F);
    boundary_page.edited = true;
    boundary_page.dirty = true;
    ++boundary_page.version;
    constexpr RotatedTerrainFootprint boundary_footprint{
        10.0, 10.0, 2.0, 2.0, 0.0};
    if (!require(terrain_supports_facility(boundary, boundary_footprint),
            "facility at the exact 2.5 metre relief boundary was rejected") ||
        !require(!terrain_supports_facility(
            boundary, boundary_footprint, 2.499),
            "facility above a caller-supplied relief limit was accepted")) {
        return 1;
    }
    set_lattice_height(boundary_page, 10U, 10U, 2.5001F);
    ++boundary_page.version;
    if (!require(!terrain_supports_facility(boundary, boundary_footprint),
            "facility above the 2.5 metre relief boundary was accepted")) {
        return 1;
    }

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const double maximum = std::numeric_limits<double>::max();
    constexpr RotatedTerrainFootprint zero_width{0.0, 0.0, 0.0, 2.0, 0.0};
    constexpr RotatedTerrainFootprint negative_depth{0.0, 0.0, 2.0, -1.0, 0.0};
    const RotatedTerrainFootprint nonfinite_center{nan, 0.0, 2.0, 2.0, 0.0};
    const RotatedTerrainFootprint nonfinite_rotation{0.0, 0.0, 2.0, 2.0, infinity};
    const RotatedTerrainFootprint overflowing_bounds{maximum, 0.0, 2.0, 2.0, 0.0};
    constexpr RotatedTerrainFootprint outside_world_bounds{
        1.0e12, 0.0, 2.0, 2.0, 0.0};
    constexpr RotatedTerrainFootprint unbounded_work{0.0, 0.0,
        1'000'000.0, 1'000'000.0, 0.0};
    if (!require(!sample_footprint_render_height_extrema(flat, zero_width),
            "zero-width footprint was accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, negative_depth),
            "negative-depth footprint was accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, nonfinite_center),
            "non-finite footprint centre was accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, nonfinite_rotation),
            "non-finite footprint rotation was accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, overflowing_bounds),
            "overflowing footprint bounds were accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, outside_world_bounds),
            "footprint outside the heightfield world bounds was accepted") ||
        !require(!sample_footprint_render_height_extrema(flat, unbounded_work),
            "pathologically large lattice walk was accepted") ||
        !require(!terrain_supports_facility(flat, zero_width),
            "invalid facility footprint was accepted") ||
        !require(!terrain_supports_facility(flat, outside_world_bounds),
            "facility footprint outside the terrain was accepted") ||
        !require(!terrain_supports_facility(flat,
            {0.0, 0.0, 2.0, 2.0, 0.0}, -1.0),
            "negative facility relief limit was accepted") ||
        !require(!terrain_supports_facility(flat,
            {0.0, 0.0, 2.0, 2.0, 0.0}, nan),
            "non-finite facility relief limit was accepted")) {
        return 1;
    }

    // Cache identity must survive streaming, but invalidate on edits and loads.
    TerrainHeightfield cache_terrain;
    const auto initial_content = cache_terrain.render_content_hash();
    cache_terrain.ensure_resident({0, 0});
    cache_terrain.update_residency(200, 200, 1);
    if (!require(cache_terrain.render_content_hash() == initial_content,
            "camera residency invalidates landscape content")) return 1;
    auto& edited_page = cache_terrain.ensure_resident({0, 0});
    edited_page.heights[0] += 3.0F;
    edited_page.edited = true;
    ++edited_page.version;
    const auto edited_content = cache_terrain.render_content_hash();
    if (!require(edited_content != initial_content, "edit did not invalidate content")) return 1;
    cache_terrain.release({0, 0});
    if (!require(cache_terrain.render_content_hash() == edited_content,
            "evicting an edited page changed content identity")) return 1;
    TerrainHeightfield loaded;
    if (!require(loaded.restore_persistent_state(cache_terrain.capture_persistent_state()),
            "cache regression restore failed") ||
        !require(loaded.render_content_hash() == edited_content,
            "loading identical terrain changed content identity")) return 1;
    TerrainConfig other_config;
    ++other_config.seed;
    TerrainHeightfield other(other_config);
    if (!require(other.render_content_hash() != initial_content,
            "different generator reused content identity")) return 1;

    // Cache reuse must be equivalent to a fresh full-footprint grounding after
    // edits, streaming, undo/redo and persistence. The local edit is away from
    // the centre so a centre-only key would incorrectly reuse the old result.
    {
        using namespace metroplex::terrain;
        TerrainHeightfield field(flat_config);
        const RotatedTerrainFootprint site{16.0, 16.0, 10.0, 4.0, quarter_turn};
        const auto dependency = [&] { return footprint_render_height_dependency_hash(field, site); };
        const auto initial = dependency();
        const auto initial_ground = sample_footprint_render_height_extrema(field, site);
        TerrainBrush far_brush{TerrainEditOperation::Level, 400.0, 400.0, 2.0, 1.0, 7.0, TerrainBrushFalloff::Constant};
        const auto far_edit = apply_terrain_brush(field, far_brush);
        if (!require(far_edit.success && dependency() == initial,
                "distant terrain edit invalidated facility grounding")) return 1;

        TerrainBrush local_brush{TerrainEditOperation::Level, 20.0, 19.0, 0.6, 1.0, 5.0, TerrainBrushFalloff::Constant};
        const auto local_edit = apply_terrain_brush(field, local_brush);
        const auto local = dependency();
        const auto local_ground = sample_footprint_render_height_extrema(field, site);
        if (!require(local_edit.success && local != initial,
                "interior edit failed to invalidate facility grounding") ||
            !require(initial_ground && local_ground && local_ground->maximum > initial_ground->maximum,
                "interior edit did not affect the full-footprint grounding")) return 1;

        const auto saved = field.capture_persistent_state();
        TerrainHeightfield restored;
        if (!require(restored.restore_persistent_state(saved), "terrain restore failed") ||
            !require(footprint_render_height_dependency_hash(restored, site) == local,
                "saved terrain changed facility grounding identity")) return 1;
        const auto restored_ground = sample_footprint_render_height_extrema(restored, site);
        if (!require(restored_ground && restored_ground->minimum == local_ground->minimum &&
                restored_ground->maximum == local_ground->maximum,
                "saved terrain changed facility grounding")) return 1;
        if (!require(field.release({0, 0}) && dependency() == local,
                "eviction changed facility grounding identity")) return 1;
        if (!require(apply_terrain_delta(field, local_edit.delta, false).success && dependency() == initial,
                "undo did not restore facility grounding identity") ||
            !require(apply_terrain_delta(field, local_edit.delta, true).success && dependency() == local,
                "redo did not restore facility grounding identity")) return 1;

        // Edits through a retained mutable reference use the same notification
        // contract as the existing whole-world hash, even if a version repeats.
        auto& changed = field.ensure_resident({0, 0});
        changed.heights[19U * changed.resolution + 20U] = 8.0F;
        field.notify_render_content_changed();
        if (!require(dependency() != local, "direct notified edit reused a stale facility identity")) return 1;

        TerrainConfig different = flat_config;
        ++different.seed;
        TerrainHeightfield other_field(different);
        if (!require(footprint_render_height_dependency_hash(other_field, site) != initial,
                "different terrain generator reused a facility identity")) return 1;

        // A footprint straddling the origin samples negative and positive pages.
        TerrainHeightfield boundary_field(flat_config);
        const RotatedTerrainFootprint boundary_site{0.0, 0.0, 6.0, 6.0, quarter_turn};
        const auto boundary_before = footprint_render_height_dependency_hash(boundary_field, boundary_site);
        TerrainBrush boundary_brush{TerrainEditOperation::Level, -2.0, -2.0, 0.6, 1.0, 3.0, TerrainBrushFalloff::Constant};
        const auto boundary_edit = apply_terrain_brush(boundary_field, boundary_brush);
        if (!require(boundary_edit.success &&
                footprint_render_height_dependency_hash(boundary_field, boundary_site) != boundary_before,
                "negative neighbouring page edit was missed")) return 1;
    }

    for (auto fixture : {TerrainFixture::Flat, TerrainFixture::Rolling, TerrainFixture::RiverValley}) {
        TerrainConfig config; config.fixture=fixture;
        TerrainHeightfield field(config);
        auto& batch_page=field.ensure_resident({0,0});
        batch_page.heights[5]=10; batch_page.edited=true;
        for (int phase=0; phase<3; ++phase) {
            if (phase==1) field.release({0,0});
            if (phase==2) field.ensure_resident({0,0});
            TerrainHeightfield::RenderSampler sampler(field);
            for (int i=0; i<3000; ++i) {
                const double x=(i%90)-45.0+.055, z=(i%73)-36.0-.055;
                if (!require(std::bit_cast<std::uint32_t>(sampler.sample(x,z)) ==
                    std::bit_cast<std::uint32_t>(field.sample_render_height(x,z)), "batch terrain differs from scalar")) return 1;
            }
        }
    }

    std::cout << "terrain footprint extrema tests passed\n";
    return 0;
}
