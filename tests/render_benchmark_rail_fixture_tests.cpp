#include "engine/app/render_benchmark_rail_fixture.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/train_builder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "render benchmark rail fixture check failed: " << #expression << '\n'; return 1; \
} } while (false)

const metroplex::rail::RailService* find_service(const metroplex::rail::RailNetwork& network,
    metroplex::rail::RailServiceId id) {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const auto& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

} // namespace

int main() {
    using namespace metroplex;

    terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = terrain::TerrainFixture::RiverValley;
    terrain_config.seed = 0x4D4554524F504C58ULL;
    const auto fixture = app::make_render_benchmark_rail_fixture(terrain_config);
    std::string error;
    CHECK(assets::validate(fixture.vehicle_asset, &error));
    CHECK(fixture.service_id != 0U && fixture.depot_id != 0U &&
        fixture.active_trainsets == 1U);

    rail::RailNetwork network;
    CHECK(network.restore_persistent_state(fixture.persistent_state, &error));
    CHECK(network.validate_invariants());
    CHECK(network.depot_has_physical_connection(fixture.depot_id));
    const auto* service = find_service(network, fixture.service_id);
    CHECK(service != nullptr && service->state == rail::RailOperatingState::Active &&
        service->depot_id == fixture.depot_id &&
        service->assigned_trainsets == fixture.active_trainsets &&
        service->route_edges.size() == 2U && service->stops.size() == 2U);

    const assets::AssetRevision vehicle_asset{fixture.vehicle_asset.id, 1U};
    const auto train = rail::make_orange_line_commuter_preset(vehicle_asset,
        fixture.service_id, fixture.active_trainsets);
    rail::TrainRuntimeSpec runtime_spec{};
    CHECK(rail::compile_train(train, network, runtime_spec, &error));
    CHECK(runtime_spec.trainsets == fixture.active_trainsets &&
        runtime_spec.service_id == fixture.service_id);

    rail::RailVehicleRuntime runtime;
    CHECK(runtime.bind_train(network, runtime_spec).success());
    CHECK(runtime.poses().size() == fixture.active_trainsets &&
        runtime.poses().front().valid && runtime.poses().front().dwelling);
    const auto first_pose = runtime.poses().front();
    double maximum_displacement = 0.0;
    bool saw_running = false;
    for (std::uint64_t tick = 1U; tick <= 120U; ++tick) {
        network.tick(tick);
        const auto result = runtime.tick(network);
        CHECK(result.invalid_vehicles == 0U && result.inactive_vehicles == 0U &&
            runtime.poses().size() == fixture.active_trainsets && runtime.poses().front().valid);
        const auto& pose = runtime.poses().front();
        maximum_displacement = std::max(maximum_displacement,
            std::hypot(pose.x - first_pose.x, pose.z - first_pose.z));
        saw_running = saw_running || !pose.dwelling;
    }
    CHECK(runtime.states().front().fixed_ticks_elapsed == 120U);
    CHECK(saw_running && maximum_displacement > 0.25);
    return 0;
}
