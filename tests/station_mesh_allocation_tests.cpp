#include "engine/graphics/rail_render.h"
#include "engine/ui/font.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace metroplex;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::size_t capacity_bytes(const graphics::RoadRenderMesh& mesh) {
    return mesh.vertices.capacity() * sizeof(graphics::RoadRenderVertex) +
        mesh.indices.capacity() * sizeof(std::uint32_t) + mesh.structural_values.capacity();
}
void identical_geometry(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    require(a.vertices.size() == b.vertices.size() && a.indices == b.indices &&
        a.structural_values == b.structural_values, "mesh streams changed after warming");
    require(a.rigid_height_groups.empty() && b.rigid_height_groups.empty() &&
        a.utility_anchors.empty() && b.utility_anchors.empty(), "unexpected station auxiliary geometry");
    // Compare every initialized field, never unspecified C++ struct padding.
    for (std::size_t i = 0; i < a.vertices.size(); ++i) {
        const auto& x = a.vertices[i]; const auto& y = b.vertices[i];
        require(std::memcmp(x.position, y.position, sizeof(x.position)) == 0 &&
            std::memcmp(x.color, y.color, sizeof(x.color)) == 0 &&
            std::memcmp(x.road_coordinates, y.road_coordinates, sizeof(x.road_coordinates)) == 0 &&
            x.road_profile == y.road_profile && x.road_flags == y.road_flags &&
            x.asset_material == y.asset_material, "initialized vertex field changed after warming");
    }
}
void identical_capacity(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    require(a.vertices.capacity() == b.vertices.capacity() &&
        a.indices.capacity() == b.indices.capacity() &&
        a.structural_values.capacity() == b.structural_values.capacity(),
        "unsupported/fallback chunk changed capacity after warming");
}
terrain::TerrainHeightfield flat() {
    terrain::TerrainConfig c{}; c.fixture = terrain::TerrainFixture::Flat;
    c.water_level = -100; c.amplitude = 0;
    terrain::TerrainHeightfield t(c); (void)t.update_residency(24, 16, 12U); return t;
}
rail::RailStationId add(rail::RailNetwork& n, terrain::TerrainHeightfield& t,
    double x, double z, const std::string& name, double length = 165.0,
    rail::RailStationLayout layout = rail::RailStationLayout::LocalThreeCar) {
    if (!t.sample_height(x, z)) (void)t.update_residency(x, z, 1U);
    const auto id = n.add_station(x, z, name, t, 2U,
        rail::RailElevationMode::Surface, {}, layout, 0.0, length);
    require(id != 0U, "station fixture failed"); return id;
}
void check_cold_warm(rail::RailNetwork& n, terrain::TerrainHeightfield& t,
    const graphics::RoadRenderBounds& bounds, graphics::CorridorRenderLod lod,
    bool fallback, bool require_bounded_seed) {
    const auto state = n.state_hash();
    ui::UiFontSystem::thread_instance().reset();
    const auto cold = graphics::build_rail_mesh(n, 0, &t, &bounds, nullptr, lod);
    const auto warm = graphics::build_rail_mesh(n, 0, &t, &bounds, nullptr, lod);
    identical_geometry(cold, warm);
    require(n.state_hash() == state, "mesh construction mutated station state");
    if (fallback) identical_capacity(cold, warm);
    if (require_bounded_seed) {
        require(capacity_bytes(warm) <= 32U * 1024U * 1024U, "station reserve exceeded byte ceiling");
        require(capacity_bytes(warm) <= capacity_bytes(cold), "warm name reserve increased retained capacity");
        // Catch the old 131,072-vertex boundary without baking in font-specific
        // tessellation counts. Larger/different platform-font meshes remain valid.
        if (lod == graphics::CorridorRenderLod::Near &&
            warm.vertices.size() > 65536U && warm.vertices.size() < 90000U)
            require(warm.vertices.capacity() < 131072U, "ordinary warm station still doubles past capacity boundary");
    }
}
void names_and_lengths() {
    auto t = flat();
    for (double length : {65., 165., 205., 245., 305.}) {
        for (const std::string name : {std::string("南町駅"), std::string(""),
            std::string("鬱鬱鬱"), std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ012345")}) {
            rail::RailNetwork n; add(n, t, 24, 16, name, length);
            const double r = length * .5 + 40;
            const graphics::RoadRenderBounds b{24-r, 16-r, 24+r, 16+r};
            for (auto lod : {graphics::CorridorRenderLod::Near,
                graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far})
                check_cold_warm(n, t, b, lod, lod == graphics::CorridorRenderLod::Far,
                    lod != graphics::CorridorRenderLod::Far);
        }
    }
}
void culled_and_capped() {
    auto t = flat(); rail::RailNetwork culled;
    for (unsigned i = 0; i < 8U; ++i) add(culled, t, 2024+i*600., 2016, "南町駅");
    const graphics::RoadRenderBounds small{-100, -100, 150, 150};
    for (auto lod : {graphics::CorridorRenderLod::Near,
        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
        const auto mesh = graphics::build_rail_mesh(culled, 0, &t, &small, nullptr, lod);
        require(mesh.vertices.empty() && mesh.indices.empty() && mesh.structural_values.empty() &&
            capacity_bytes(mesh) == 0U, "culled stations allocated geometry capacity");
    }
    rail::RailNetwork crowded;
    for (unsigned i = 0; i < 8U; ++i) add(crowded, t, 24+i*600., 16, "南町駅");
    const graphics::RoadRenderBounds large{-100, -100, 4400, 150};
    // Eight eligible Near stations exceed the 32 MiB aggregate seed ceiling.
    check_cold_warm(crowded, t, large, graphics::CorridorRenderLod::Near, true, false);
}
void mixed_layouts() {
    auto t = flat(); const graphics::RoadRenderBounds b{-100, -100, 800, 150};
    for (auto layout : {rail::RailStationLayout::LegacyCompact,
        rail::RailStationLayout::CentralTenCar, rail::RailStationLayout::CorridorThreeCar}) {
        rail::RailNetwork n; add(n, t, 24, 16, "南町駅"); add(n, t, 624, 16, "中央駅", 165., layout);
        for (auto lod : {graphics::CorridorRenderLod::Near,
            graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far})
            check_cold_warm(n, t, b, lod, true, false);
    }
}
void served_labels() {
    auto t = flat(); rail::RailNetwork n;
    const std::string name = "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";
    const auto first = add(n, t, 24, 16, name), second = add(n, t, 624, 16, name);
    (void)t.update_residency(324, 16, 12U);
    const auto a = n.station_port(first, 0, 1), b = n.station_port(second, 0, 0);
    require(a.has_value() && b.has_value(), "service ports missing");
    const auto track = n.build_track({a->x, a->z, b->x, b->z}, t);
    require(track.success(), "service track failed");
    const auto depot = n.add_depot(b->x, b->z, t, 8);
    const auto sa = n.station_stop(first, 0), sb = n.station_stop(second, 0);
    require(depot && sa.has_value() && sb.has_value(), "service infrastructure failed");
    const std::vector<rail::RailServiceStop> stops{
        {sa->station_id, sa->node_id, 0, sa->track_index},
        {sb->station_id, sb->node_id, 0, sb->track_index}};
    const std::vector<rail::RailEdgeId> route{track.edge};
    const auto service = n.create_service("1234567890ABCDEFGHIJKLMNOPQRSTUV",
        rail::RailServiceType::Local, stops, route);
    require(service && n.assign_depot(service, depot) && n.assign_trainsets(service, 1U) &&
        n.set_service_state(service, rail::RailOperatingState::Active), "service activation failed");
    const auto guide = graphics::rail_station_service_guide(n, n.stations().front(), 0);
    require(guide.active && guide.line_name.size() == 32U &&
        guide.adjacent_stop.find(name) != std::string::npos, "long service labels not active");
    const graphics::RoadRenderBounds bounds{-100, -100, 150, 150};
    for (auto lod : {graphics::CorridorRenderLod::Near,
        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far})
        check_cold_warm(n, t, bounds, lod, true, false);
}
}
int main() {
    try {
        names_and_lengths(); culled_and_capped(); mixed_layouts(); served_labels();
        std::cout << "Station mesh allocation invariants passed\n"; return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n'; return 1;
    }
}
