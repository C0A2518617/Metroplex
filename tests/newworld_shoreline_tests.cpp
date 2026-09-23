#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
    using namespace metroplex;
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::RiverValley;
    config.generator_version = terrain::terrain_generator_confluence_blueprint_version;
    config.blueprint_preset = terrain::TerrainBlueprintPreset::RiverTerrace;
    config.sample_spacing = 0.5;
    config.seed = 1000U;
    terrain::TerrainHeightfield field(config);
    const auto waterways = field.authored_waterways();
    double closest = std::numeric_limits<double>::infinity();
    transport::RoadWorldPosition focus{};
    for (const auto& waterway : waterways) {
        if (waterway.main_channel || waterway.centerline.empty()) continue;
        const auto& mouth = waterway.centerline.back();
        const double distance = std::hypot(mouth.world_x, mouth.world_z);
        if (distance >= closest) continue;
        closest = distance;
        focus = {mouth.world_x, mouth.world_z};
    }
    if (!std::isfinite(closest)) return 1;
    double mouth_bend = 0.0;
    double mouth_drop = std::numeric_limits<double>::infinity();
    for (const auto& waterway : waterways) {
        if (waterway.main_channel || waterway.centerline.size() < 12U) continue;
        const auto& points = waterway.centerline;
        if (std::hypot(points.back().world_x-focus.x,
                points.back().world_z-focus.y) > 1.0) continue;
        const auto& first = points.front();
        const auto& last = points.back();
        const double dx = last.world_x-first.world_x;
        const double dz = last.world_z-first.world_z;
        const double chord = std::hypot(dx,dz);
        for (std::size_t i = points.size()*2U/3U; i < points.size(); ++i) {
            const auto& p = points[i];
            mouth_bend = std::max(mouth_bend,std::abs(
                dx*(p.world_z-first.world_z)-dz*(p.world_x-first.world_x))/chord);
        }
        mouth_drop = points[points.size()-11U].water_surface-last.water_surface;
        break;
    }
    const auto mesh = graphics::build_metro_resident_landscape(field,
        {focus.x - 512.0, focus.y - 512.0, focus.x + 512.0, focus.y + 512.0},
        focus, true);
    graphics::MetroOverviewSurfaceSampler sampler;
    sampler.activate(mesh);
    double maximum_error = 0.0;
    double worst_x = 0.0, worst_z = 0.0, worst_bank = 0.0;
    unsigned sampled = 0U, large_error = 0U;
    const double page = field.page_extent();
    const auto aligned = [page](double value) {
        return std::abs(value / page - std::round(value / page)) < 1e-7;
    };
    for (int iz = -160; iz <= 160; ++iz) for (int ix = -160; ix <= 160; ++ix) {
        const double x = std::round(focus.x / 2.0) * 2.0 + ix * 2.0;
        const double z = std::round(focus.y / 2.0) * 2.0 + iz * 2.0;
        if (!aligned(x) && !aligned(z)) continue;
        const auto bank = field.sample_authored_surface(x, z);
        if (!bank.available || std::abs(bank.river_bank_distance) > 48.0) continue;
        const double expected = field.sample_render_height(x, z);
        const double actual = sampler.sample(x, z);
        const double error = std::abs(actual - expected);
        if (error > maximum_error) {
            maximum_error = error;
            worst_x = x;
            worst_z = z;
            worst_bank = bank.river_bank_distance;
        }
        large_error += error > 0.5;
        ++sampled;
    }
    std::cout << "focus=" << focus.x << ',' << focus.y << " bank_samples=" << sampled
        << " maximum_fallback_error_m=" << maximum_error
        << " worst=" << worst_x << ',' << worst_z << " bank=" << worst_bank
        << " error_above_half_m=" << large_error
        << " ground_vertices=" << mesh.core_vertex_count << '\n';
    double largest_rise = 0.0, rise_bank = 0.0, rise_x = 0.0, rise_z = 0.0;
    for (const auto& waterway : waterways) {
        if (waterway.main_channel || waterway.centerline.size() < 3U ||
            std::hypot(waterway.centerline.back().world_x-focus.x,
                waterway.centerline.back().world_z-focus.y) > 1.0) continue;
        for (std::size_t i = 1U; i + 1U < waterway.centerline.size(); ++i) {
            const auto& p = waterway.centerline[i];
            if (std::hypot(p.world_x-focus.x,p.world_z-focus.y) > 350.0) continue;
            const auto& a = waterway.centerline[i-1U];
            const auto& b = waterway.centerline[i+1U];
            const double length = std::hypot(b.world_x-a.world_x,b.world_z-a.world_z);
            const double nx = -(b.world_z-a.world_z)/length;
            const double nz = (b.world_x-a.world_x)/length;
            for (int side : {-1,1}) for (int offset = 1; offset <= 40; ++offset) {
                const double x = p.world_x + nx * side * offset * 2.0;
                const double z = p.world_z + nz * side * offset * 2.0;
                const double prior_x = x - nx * side * 2.0;
                const double prior_z = z - nz * side * 2.0;
                const auto bank = field.sample_authored_surface(x,z);
                if (!bank.available || bank.river_bank_distance < -16.0 ||
                    bank.river_bank_distance > 56.0) continue;
                const double rise = std::abs(field.sample_render_height(x,z)-
                    field.sample_render_height(prior_x,prior_z));
                if (rise <= largest_rise) continue;
                largest_rise = rise; rise_x = x; rise_z = z;
                rise_bank = bank.river_bank_distance;
            }
        }
    }
    std::cout << "largest_two_metre_crossbank_rise=" << largest_rise << " at="
        << rise_x << ',' << rise_z << " bank=" << rise_bank << '\n';
    std::cout << "mouth_bend_m=" << mouth_bend << " final_ten_segment_drop_m="
        << mouth_drop << '\n';
    return sampled > 0U && maximum_error < 0.1 && large_error == 0U &&
        largest_rise < 0.5 && mouth_bend > 100.0 &&
        mouth_drop >= 0.0 && mouth_drop < 3.0 ? 0 : 2;
}
