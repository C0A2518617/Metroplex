#include "engine/graphics/metro_view.h"
#include "engine/terrain/terrain_edit.h"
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
    // The V12 water union is a separate geometry contract: tributary faces
    // stop at the main channel, while the main sheet covers the junction.
    // Check triangle centroids rather than unused clipped source vertices.
    auto union_config = config;
    union_config.generator_version = terrain::terrain_generator_erosion_blueprint_version;
    terrain::TerrainHeightfield union_field(union_config);
    const auto union_waterways = union_field.authored_waterways();
    const auto mouth = std::find_if(union_waterways.begin(), union_waterways.end(),
        [](const auto& waterway) { return !waterway.main_channel &&
            !waterway.centerline.empty(); });
    if (union_waterways.empty() || mouth == union_waterways.end()) return 3;
    const auto mouth_position = mouth->centerline.back();
    double shoulder_width = 0.0;
    double fan_width = 0.0;
    unsigned shoulder_samples = 0U, fan_samples = 0U;
    for (const auto& p : mouth->centerline) {
        const double distance = std::hypot(p.world_x - mouth_position.world_x,
            p.world_z - mouth_position.world_z);
        if (distance >= 300.0 && distance <= 450.0) {
            shoulder_width = std::max(shoulder_width, p.width);
            ++shoulder_samples;
        }
        if (distance >= 80.0 && distance <= 130.0) {
            fan_width = std::max(fan_width, p.width);
            ++fan_samples;
        }
    }
    std::cout << "v12_mouth_width_m=" << mouth_position.width
        << " fan_width_m=" << fan_width
        << " upstream_width_m=" << shoulder_width << '\n';
    const transport::RoadWorldPosition union_focus{
        mouth_position.world_x, mouth_position.world_z};
    const auto union_mesh = graphics::build_metro_resident_landscape(union_field,
        {union_focus.x - 512.0, union_focus.y - 512.0,
            union_focus.x + 512.0, union_focus.y + 512.0}, union_focus, true);
    const auto main_segments = union_mesh.authored_river_segments -
        union_mesh.authored_tributary_segments;
    const std::size_t tributary_first_index = union_mesh.core_index_count +
        union_mesh.horizon_skirt_index_count + main_segments * 8U * 6U;
    if (union_mesh.authored_tributary_segments == 0U ||
        tributary_first_index >= union_mesh.terrain.indices.size()) return 4;
    const auto& main_channel = union_waterways.front().centerline;
    const auto main_bank_distance = [&](double x, double z) {
        double closest = std::numeric_limits<double>::infinity();
        for (std::size_t i = 1U; i < main_channel.size(); ++i) {
            const auto& a = main_channel[i - 1U];
            const auto& b = main_channel[i];
            const double dx = b.world_x - a.world_x;
            const double dz = b.world_z - a.world_z;
            const double length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-12) continue;
            const double t = std::clamp(((x - a.world_x) * dx +
                (z - a.world_z) * dz) / length_squared, 0.0, 1.0);
            closest = std::min(closest, std::hypot(
                x - std::lerp(a.world_x, b.world_x, t),
                z - std::lerp(a.world_z, b.world_z, t)) -
                std::lerp(a.width, b.width, t) * 0.5);
        }
        return closest;
    };
    std::size_t checked_mouth_faces = 0U;
    double deepest_overlap = 0.0;
    for (std::size_t i = tributary_first_index;
        i + 2U < union_mesh.terrain.indices.size(); i += 3U) {
        double x = 0.0, z = 0.0;
        for (std::size_t vertex = 0U; vertex < 3U; ++vertex) {
            const auto& p = union_mesh.terrain.vertices[
                union_mesh.terrain.indices[i + vertex]].position;
            x += p[0] / 3.0; z += p[2] / 3.0;
        }
        if (std::hypot(x - union_focus.x, z - union_focus.y) > 150.0) continue;
        deepest_overlap = std::min(deepest_overlap, main_bank_distance(x, z));
        ++checked_mouth_faces;
    }
    std::cout << "v12_confluence_faces=" << checked_mouth_faces
        << " deepest_main_overlap_m=" << deepest_overlap << '\n';
    // Raising one bank must move the resident ribbon edge to the edited
    // height/water intersection, or the detailed page will change river
    // width when it replaces the fallback during a zoom transition.
    std::size_t edit_index = 1U;
    double edit_distance = std::numeric_limits<double>::infinity();
    for (std::size_t i = 1U; i + 1U < main_channel.size(); ++i) {
        const double candidate = std::abs(std::hypot(
            main_channel[i].world_x - union_focus.x,
            main_channel[i].world_z - union_focus.y) - 180.0);
        if (candidate < edit_distance) { edit_distance = candidate; edit_index = i; }
    }
    const auto& edit_point = main_channel[edit_index];
    const auto& before = main_channel[edit_index - 1U];
    const auto& after = main_channel[edit_index + 1U];
    const double tangent_x = after.world_x - before.world_x;
    const double tangent_z = after.world_z - before.world_z;
    const double tangent_length = std::hypot(tangent_x, tangent_z);
    const double edit_x = edit_point.world_x - tangent_z / tangent_length *
        (edit_point.width * 0.5 - 2.0);
    const double edit_z = edit_point.world_z + tangent_x / tangent_length *
        (edit_point.width * 0.5 - 2.0);
    union_field.update_residency(edit_x, edit_z, 2U);
    const auto raised = terrain::apply_terrain_brush(union_field,
        {terrain::TerrainEditOperation::Raise, edit_x, edit_z, 18.0,
            8.0, 0.0, terrain::TerrainBrushFalloff::Smooth});
    if (!raised.success) return 5;
    const transport::RoadWorldPosition edit_focus{edit_point.world_x,
        edit_point.world_z};
    const auto edited_mesh = graphics::build_metro_resident_landscape(union_field,
        {edit_focus.x - 256.0, edit_focus.y - 256.0,
            edit_focus.x + 256.0, edit_focus.y + 256.0}, edit_focus, true);
    const auto first_water_vertex = edited_mesh.core_vertex_count +
        edited_mesh.horizon_skirt_vertex_count;
    const auto edited_main_segments = edited_mesh.authored_river_segments -
        edited_mesh.authored_tributary_segments;
    std::size_t edited_bank_samples = 0U;
    double edited_bank_error = 0.0;
    double nearest_edited_bank = std::numeric_limits<double>::infinity();
    for (std::size_t row = 0U; row <= edited_main_segments; ++row) {
        for (std::size_t side : {0U, 8U}) {
            const auto index = first_water_vertex + row * 9U + side;
            if (index >= edited_mesh.terrain.vertices.size()) continue;
            const auto& vertex = edited_mesh.terrain.vertices[index];
            const double x = vertex.position[0], z = vertex.position[2];
            const double distance = std::hypot(x - edit_x, z - edit_z);
            nearest_edited_bank = std::min(nearest_edited_bank, distance);
            if (distance > 32.0) continue;
            edited_bank_error = std::max(edited_bank_error, std::abs(
                static_cast<double>(vertex.position[1]) -
                union_field.sample_render_height(x, z)));
            ++edited_bank_samples;
        }
    }
    std::cout << "edited_bank_samples=" << edited_bank_samples
        << " nearest_edited_bank_m=" << nearest_edited_bank
        << " edited_bank_intersection_error_m=" << edited_bank_error << '\n';
    return sampled > 0U && maximum_error < 0.1 && large_error == 0U &&
        largest_rise < 0.5 && mouth_bend > 100.0 &&
        mouth_drop >= 0.0 && mouth_drop < 3.0 &&
        checked_mouth_faces > 0U && deepest_overlap > -1.0 &&
        edited_bank_samples > 0U && edited_bank_error < 0.35 &&
        mouth_position.width > 54.0 && fan_samples > 0U && fan_width > 30.0 &&
        shoulder_samples > 0U && shoulder_width < 22.0 ? 0 : 2;
}
