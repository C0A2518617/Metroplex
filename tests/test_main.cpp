#include "engine/assets/runtime_asset.h"
#include "engine/jobs/job_system.h"
#include "engine/math/vector2.h"
#include "engine/simulation/simulation_utils.h"
#include "engine/world/chunk_coords.h"

#include <atomic>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
int failures = 0;
void check(bool condition, const char* expression) {
    if (!condition) { std::cerr << "FAIL: " << expression << '\n'; ++failures; }
}
#define CHECK(expression) check((expression), #expression)

void math_tests() {
    const metroplex::math::Vector2<float> a{1.0f, 2.0f};
    const metroplex::math::Vector2<float> b{3.0f, 4.0f};
    CHECK((a + b).x == 4.0f);
    CHECK((a - b).y == -2.0f);
    CHECK(a.dot(b) == 11.0f);
}

void utility_tests() {
    std::unordered_set<metroplex::world::ChunkCoord, metroplex::world::ChunkCoordHash> chunks;
    chunks.insert({-2, 4});
    CHECK(chunks.contains({-2, 4}));
    CHECK(metroplex::simulation::should_update(0, metroplex::simulation::SimulationLod::Cold));
    CHECK(!metroplex::simulation::should_update(1, metroplex::simulation::SimulationLod::Cold));
}

void asset_tests() {
    const auto path = std::filesystem::temp_directory_path() / "metroplex_test_asset.masset";
    const std::vector<std::byte> payload{std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    metroplex::assets::write_runtime_asset(path, metroplex::assets::AssetType::Generic, payload);
    const auto loaded = metroplex::assets::read_runtime_asset(path);
    CHECK(loaded.header.magic == metroplex::assets::runtime_asset_magic);
    CHECK(loaded.header.version == metroplex::assets::runtime_asset_version);
    CHECK(loaded.payload == payload);
    std::error_code error;
    std::filesystem::remove(path, error);
}

void job_tests() {
    metroplex::jobs::JobSystem jobs(2);
    std::atomic<int> counter = 0;
    for (int i = 0; i < 32; ++i) jobs.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    jobs.wait_idle();
    CHECK(counter == 32);
}
}

int main() {
    math_tests();
    utility_tests();
    asset_tests();
    job_tests();
    if (failures == 0) std::cout << "metroplex_tests: all checks passed\n";
    else std::cout << "metroplex_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
