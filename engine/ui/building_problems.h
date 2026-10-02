#pragma once
#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/ui/player_ui.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>
#include <vector>

namespace metroplex::ui {
struct BuildingProblemMarker {
    building::BuildingReference building;
    double x = 0, y = 0, distance = 0;
    unsigned kind = 0, count = 1;
    double world_x = 0, world_y = 0, world_z = 0;
};
inline unsigned building_problem_kind(const building::BuildingEntity& entity,
    const building::ParcelRecord& parcel, const building::ParcelDevelopmentInput* input, std::uint8_t access = 7,
    std::array<double,3> rates = {-1,-1,-1}) {
    if (parcel.road_access < .10) return 1;
    if (input) {
        if (rates[0]<0) rates={input->utility_service[0],input->utility_service[1],input->utility_service[2]};
        if (!(access & 1) || rates[0] < .35) return 2;
        if (!(access & 2) || rates[1] < .35) return 3;
        if (!(access & 4) || rates[2] < .35) return 4;
    }
    return entity.lifecycle == building::BuildingLifecycleState::Declining ||
        entity.lifecycle == building::BuildingLifecycleState::Abandoned ? 5 : 0;
}
inline UiControlId building_problem_view(unsigned kind) {
    switch (kind) {
    case 1: return UiControlId::DataTransportation;
    case 2: return UiControlId::DataPower;
    case 3: return UiControlId::DataWater;
    case 4: return UiControlId::DataSewage;
    default: return UiControlId::DataEconomy;
    }
}
inline std::string_view building_problem_text(unsigned kind) {
    switch (kind) {
    case 1: return "道路未接続：敷地の前面に道路を接続してください";
    case 2: return "電力不足：電源・送電網と供給能力を確認してください";
    case 3: return "水道不足：水源・水道管と供給能力を確認してください";
    case 4: return "下水不足：下水管と処理施設を確認してください";
    case 5: return "経営悪化：入居率・仕事・交通アクセスを確認してください";
    default: return "";
    }
}
// Bounded screen output, authoritative causes. Aggregate nearby markers rather
// than emitting thousands of DOM elements in a large city. No new sim state.
inline std::vector<BuildingProblemMarker> building_problem_markers(
    const building::ParcelBuildingSystem& system,
    std::span<const building::ParcelDevelopmentInput> inputs,
    const graphics::RoadCamera& camera, const terrain::TerrainHeightfield& terrain,
    double aspect) {
    std::vector<BuildingProblemMarker> candidates;
    std::array<int, 160> bins;
    bins.fill(-1);
    const auto rows = camera.clip_rows(aspect);
    for (const auto& entity : system.buildings()) {
        if (entity.lifecycle == building::BuildingLifecycleState::Demolished ||
            entity.lifecycle == building::BuildingLifecycleState::UnderConstruction) continue;
        const auto* parcel = system.find(entity.parcel);
        if (!parcel || parcel->chunk_index >= inputs.size()) continue;
        const auto& input = inputs[parcel->chunk_index];
        const unsigned kind = building_problem_kind(entity, *parcel, &input, system.road_utility_access(parcel->road_id),
            system.road_utility_service(parcel->road_id,input.utility_service));
        if (!kind) continue;
        const double dx = parcel->footprint.center_x - camera.center_x;
        const double dz = parcel->footprint.center_z - camera.center_y;
        const double height = terrain.sample_render_height(parcel->footprint.center_x, parcel->footprint.center_z) + entity.floor_count * 3.2 + 3;
        const std::array<double, 4> value{dx, height, dz, 1};
        std::array<double, 4> clip{};
        for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) clip[r] += rows[r * 4 + c] * value[c];
        if (clip[3] <= 0 || clip[2] < 0 || clip[2] > clip[3]) continue;
        const double x = .5 + .5 * clip[0] / clip[3], y = .5 - .5 * clip[1] / clip[3];
        if (x < .02 || x > .98 || y < .14 || y > .83) continue;
        BuildingProblemMarker marker{{entity.id, entity.generation}, x, y, dx * dx + dz * dz, kind};
        marker.world_x = parcel->footprint.center_x;
        marker.world_y = height;
        marker.world_z = parcel->footprint.center_z;
        // Fixed screen bins also bound scratch memory to at most 160 records.
        auto& index = bins[static_cast<unsigned>(y * 10) * 16 + static_cast<unsigned>(x * 16)];
        if (index < 0) { index = static_cast<int>(candidates.size()); candidates.push_back(marker); }
        else { auto& same = candidates[index]; const auto count = same.count + 1; if (marker.distance < same.distance) same = marker; same.count = count; }
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.building.id < b.building.id;
    });
    if (candidates.size() > 32) candidates.resize(32);
    return candidates;
}
} // namespace metroplex::ui
