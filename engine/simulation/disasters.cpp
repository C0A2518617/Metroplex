#include "engine/simulation/disasters.h"
#include "engine/game/game_session.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace metroplex::simulation {
namespace {
double distance(double x, double z, double a, double b) noexcept { return std::hypot(x - a, z - b); }
bool pending_later(const DisasterPendingTarget& left, const DisasterPendingTarget& right) noexcept {
    if (left.distance != right.distance) return left.distance > right.distance;
    if (left.kind != right.kind) return left.kind > right.kind;
    return left.id > right.id;
}
void defer_target(DisasterEvent& event, DisasterTargetKind kind, std::uint64_t id,
    std::uint32_t generation, double distance_value) {
    event.pending_targets.push_back({kind, id, generation, distance_value});
    std::push_heap(event.pending_targets.begin(), event.pending_targets.end(), pending_later);
}

void advance_epidemic(EpidemicAggregate& epidemic, double severity, double healthcare) noexcept {
    const double care = std::clamp(healthcare, 0.0, 1.0);
    const double new_exposed = std::min(epidemic.susceptible,
        epidemic.susceptible * epidemic.infectious * (0.04 + 0.035 * severity));
    const double new_infectious = std::min(epidemic.exposed, epidemic.exposed * 0.12);
    const double new_hospitalized = std::min(epidemic.infectious,
        epidemic.infectious * (0.006 + 0.010 * severity));
    const double recover_infectious = std::min(epidemic.infectious - new_hospitalized,
        (epidemic.infectious - new_hospitalized) * (0.018 + 0.008 * care));
    const double recover_hospitalized = std::min(epidemic.hospitalized,
        epidemic.hospitalized * (0.012 + 0.05 * care));
    epidemic.susceptible -= new_exposed;
    epidemic.exposed += new_exposed - new_infectious;
    epidemic.infectious += new_infectious - new_hospitalized - recover_infectious;
    epidemic.hospitalized += new_hospitalized - recover_hospitalized;
    epidemic.recovered += recover_infectious + recover_hospitalized;
    epidemic.cumulative_cases = std::min(1.0, epidemic.cumulative_cases + new_infectious);
}

struct CoastalChunkBounds {
    std::uint32_t x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    bool valid = false;
    [[nodiscard]] std::uint64_t width() const noexcept { return static_cast<std::uint64_t>(x1) - x0 + 1U; }
    [[nodiscard]] std::uint64_t count() const noexcept { return valid ? width() * (static_cast<std::uint64_t>(z1) - z0 + 1U) : 0U; }
};

CoastalChunkBounds coastal_chunk_bounds(const DisasterEvent& event,
    const building::ParcelBuildingSystem& buildings) noexcept {
    CoastalChunkBounds bounds;
    if (buildings.chunk_count() == 0 || !std::isfinite(buildings.config().chunk_world_size) ||
        buildings.config().chunk_world_size <= 0.0) return bounds;
    const double size = buildings.config().chunk_world_size;
    const auto lo_x = static_cast<std::int64_t>(std::floor((event.x - event.radius) / size));
    const auto hi_x = static_cast<std::int64_t>(std::floor((event.x + event.radius) / size));
    const auto lo_z = static_cast<std::int64_t>(std::floor((event.z - event.radius) / size));
    const auto hi_z = static_cast<std::int64_t>(std::floor((event.z + event.radius) / size));
    const auto max_z = static_cast<std::int64_t>((buildings.chunk_count() - 1U) / 1024U);
    if (hi_x < 0 || lo_x > 1023 || hi_z < 0 || lo_z > max_z) return bounds;
    bounds.x0 = static_cast<std::uint32_t>(std::clamp<std::int64_t>(lo_x, 0, 1023));
    bounds.x1 = static_cast<std::uint32_t>(std::clamp<std::int64_t>(hi_x, 0, 1023));
    bounds.z0 = static_cast<std::uint32_t>(std::clamp<std::int64_t>(lo_z, 0, max_z));
    bounds.z1 = static_cast<std::uint32_t>(std::clamp<std::int64_t>(hi_z, 0, max_z));
    bounds.valid = bounds.x0 <= bounds.x1 && bounds.z0 <= bounds.z1;
    return bounds;
}

bool ocean_near(const terrain::TerrainHeightfield& terrain, double x, double z, double radius) noexcept {
    const auto wet = [&](double px, double pz) {
        const auto sample = terrain.sample_authored_surface(px, pz);
        if (sample.available) return sample.water && sample.water_kind == terrain::TerrainWaterKind::Ocean;
        return terrain.config().fixture == terrain::TerrainFixture::Coastal &&
            terrain.sample_render_height(px, pz) <= terrain.config().water_level;
    };
    if (wet(x, z)) return true;
    constexpr std::array<std::array<double, 2>, 8> directions{{
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.70710678118, 0.70710678118},
        {-0.70710678118, 0.70710678118}, {0.70710678118, -0.70710678118},
        {-0.70710678118, -0.70710678118}}};
    for (int ring = 1; ring <= 4; ++ring) for (const auto& d : directions)
        if (wet(x + d[0] * radius * ring / 4.0, z + d[1] * radius * ring / 4.0)) return true;
    return false;
}

double exposure(const DisasterEvent& event, double x, double z,
    const terrain::TerrainHeightfield& terrain) noexcept {
    const double d = distance(x, z, event.x, event.z);
    if (d > event.radius) return 0.0;
    const double radial = std::max(0.0, 1.0 - d / event.radius);
    if (event.kind != DisasterKind::Tsunami) return radial;
    const double height = terrain.sample_render_height(x, z);
    const double runup = terrain.config().water_level + event.severity * 12.0;
    if (height > runup || !ocean_near(terrain, x, z, std::min(event.radius, 800.0))) return 0.0;
    return radial * std::clamp((runup - height) / std::max(1.0, event.severity * 12.0), 0.0, 1.0);
}

bool in_radius(const DisasterEvent& event, double x, double z) noexcept {
    return distance(x, z, event.x, event.z) <= event.radius;
}

bool valid_health_area(double x0, double z0, double x1, double z1) noexcept {
    return std::isfinite(x0) && std::isfinite(z0) && std::isfinite(x1) && std::isfinite(z1) &&
        x1 > x0 && z1 > z0 && std::isfinite((x1 - x0) * (z1 - z0)) &&
        (x1 - x0) * (z1 - z0) > 0.0;
}

// Analytic disk/rectangle intersection. Coordinates are relative to the
// reactor, in world metres. Clipping before integration avoids cancellation
// from the very large district extents used by the standard city grid.
double disk_rectangle_area(double radius, double x0, double z0, double x1, double z1) noexcept {
    x0 = std::max(x0, -radius); x1 = std::min(x1, radius);
    z0 = std::max(z0, -radius); z1 = std::min(z1, radius);
    if (x1 <= x0 || z1 <= z0) return 0.0;
    const double nearest_x = std::clamp(0.0, x0, x1);
    const double nearest_z = std::clamp(0.0, z0, z1);
    const double nearest = std::hypot(nearest_x, nearest_z);
    if (nearest >= radius) return 0.0;
    const auto quadrant = [radius](double x, double z) {
        const double u = std::min(1.0, std::abs(x) / radius);
        const double v = std::min(1.0, std::abs(z) / radius);
        double area = u * v;
        if (u * u + v * v > 1.0) {
            const double edge = std::sqrt(std::max(0.0, 1.0 - v * v));
            const auto integral = [](double t) {
                return 0.5 * (t * std::sqrt(std::max(0.0, 1.0 - t * t)) + std::asin(t));
            };
            area = edge * v + integral(u) - integral(edge);
        }
        return std::copysign(1.0, x) * std::copysign(1.0, z) * area * radius * radius;
    };
    const double area = quadrant(x1, z1) - quadrant(x0, z1) - quadrant(x1, z0) + quadrant(x0, z0);
    // Any positive overlap contains this small rectangle around its nearest
    // point. Its lower bound protects tiny edge slivers against subtraction
    // cancellation; tangencies were rejected above and remain exactly zero.
    const double inset = (radius - nearest) * 0.25;
    const double inner_width = std::min(x1 - x0, inset);
    const double inner_depth = std::min(z1 - z0, inset);
    return std::clamp(std::max(area, inner_width * inner_depth), 0.0, (x1 - x0) * (z1 - z0));
}

double nuclear_area_exposure(const DisasterEvent& event,
    double x0, double z0, double x1, double z1, std::uint64_t tick) noexcept {
    if (event.kind != DisasterKind::NuclearMeltdown || tick < event.started_tick ||
        tick - event.started_tick >= event.duration_ticks) return 0.0;
    const double district_area = (x1 - x0) * (z1 - z0);
    x0 -= event.x; x1 -= event.x; z0 -= event.z; z1 -= event.z;
    const double nearest = std::hypot(std::clamp(0.0, x0, x1), std::clamp(0.0, z0, z1));
    if (nearest >= event.radius) return 0.0;
    // The integral of the linear radial kernel equals the integral of disk
    // overlap areas over radius. Eight fixed Gauss points integrate that
    // one-dimensional quantity with bounded work. Starting at nearest distance
    // ensures even a tiny positive edge overlap is sampled, unlike grid points.
    constexpr std::array nodes{-0.9602898564975363, -0.7966664774136267,
        -0.5255324099163290, -0.1834346424956498, 0.1834346424956498,
        0.5255324099163290, 0.7966664774136267, 0.9602898564975363};
    constexpr std::array weights{0.1012285362903763, 0.2223810344533745,
        0.3137066458778873, 0.3626837833783620, 0.3626837833783620,
        0.3137066458778873, 0.2223810344533745, 0.1012285362903763};
    const double half_range = (event.radius - nearest) * 0.5;
    const double midpoint = nearest + half_range;
    double weighted_area = 0.0;
    for (std::size_t i = 0; i < nodes.size(); ++i)
        weighted_area += weights[i] * disk_rectangle_area(midpoint + half_range * nodes[i], x0, z0, x1, z1);
    const double mean_radial = std::clamp(weighted_area / district_area * half_range / event.radius,
        0.0, 1.0 - nearest / event.radius);
    const double remaining = 1.0 - static_cast<double>(tick - event.started_tick) /
        static_cast<double>(event.duration_ticks);
    return event.severity * remaining * mean_radial;
}
}

TsunamiWaveState tsunami_wave(const DisasterEvent& event, std::uint64_t tick) noexcept {
    if (event.kind != DisasterKind::Tsunami || event.duration_ticks == 0 || tick < event.started_tick)
        return {};
    const double age = static_cast<double>(tick - event.started_tick);
    const double progress = std::clamp(age / static_cast<double>(event.duration_ticks), 0.0, 1.0);
    return {event.radius * progress, std::max(5.0, event.radius * 0.06),
        event.severity * (1.0 - progress), age * 0.3};
}

bool DisasterSystem::trigger(DisasterKind kind, double x, double z, double radius,
    double severity, std::uint64_t tick, const terrain::TerrainHeightfield* terrain) {
    if (kind > DisasterKind::FireExplosion || !std::isfinite(x) || !std::isfinite(z) ||
        !std::isfinite(radius) || radius < 1.0 || radius > 50'000.0 ||
        !std::isfinite(severity) || severity <= 0.0 || severity > 1.0 ||
        state_.next_event_id == 0 || state_.next_event_id == std::numeric_limits<std::uint64_t>::max() ||
        (kind == DisasterKind::Tsunami && (terrain == nullptr ||
            !terrain::terrain_has_standing_water(terrain->config().fixture) ||
            !ocean_near(*terrain, x, z, radius)))) return false;
    const std::uint64_t duration = kind == DisasterKind::Epidemic ?
        static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 3ULL :
        kind == DisasterKind::Tsunami ? game::realtime_ticks_per_city_month / 6ULL :
        game::realtime_ticks_per_city_month / 12ULL;
    DisasterEvent event{};
    event.id = state_.next_event_id++;
    event.kind = kind;
    event.x = x; event.z = z; event.radius = radius; event.severity = severity;
    event.started_tick = tick; event.duration_ticks = duration;
    if (kind == DisasterKind::Epidemic) {
        event.epidemic.exposed = 0.015 * severity;
        event.epidemic.infectious = 0.005 * severity;
        event.epidemic.susceptible = 1.0 - event.epidemic.exposed - event.epidemic.infectious;
        event.epidemic.last_update_tick = tick;
    }
    state_.events.push_back(std::move(event));
    return true;
}

bool DisasterSystem::trigger_meltdown(std::uint64_t generator_id, double severity,
    std::uint64_t tick, power::PowerNetwork& power) {
    if (!std::isfinite(severity) || severity <= 0.0 || severity > 1.0 ||
        state_.next_event_id == 0 || state_.next_event_id == std::numeric_limits<std::uint64_t>::max() ||
        std::any_of(state_.disabled_generators.begin(), state_.disabled_generators.end(),
            [generator_id](const auto& outage) { return outage.id == generator_id; })) return false;
    const auto generator = std::find_if(power.generators().begin(), power.generators().end(),
        [generator_id](const auto& value) { return value.id == generator_id; });
    if (generator == power.generators().end() || generator->type != power::PowerGeneratorType::Nuclear ||
        !generator->enabled || generator->failed || generator->capacity <= 0.0) return false;
    const auto node = std::find_if(power.nodes().begin(), power.nodes().end(),
        [&](const auto& value) { return value.id == generator->node; });
    if (node == power.nodes().end()) return false;
    // Gameplay-scale fallout, not a physical radiation model. Its duration and
    // radial decay are deterministic; the ordinary damage scan remains bounded.
    DisasterEvent event{};
    event.id = state_.next_event_id++;
    event.kind = DisasterKind::NuclearMeltdown;
    event.x = node->x; event.z = node->z;
    event.radius = 250.0 + severity * 750.0; event.severity = severity;
    event.started_tick = tick;
    event.duration_ticks = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 6ULL;
    event.source_generator_id = generator_id;
    state_.events.push_back(std::move(event));
    state_.disabled_generators.push_back({generator_id, true});
    (void)power.set_generator_enabled(generator_id, false);
    (void)power.fail_generator(generator_id);
    return true;
}

DisasterAdvanceReport DisasterSystem::advance(std::uint64_t tick,
    building::ParcelBuildingSystem& buildings, transport::RoadNetworkSource& roads,
    rail::RailNetwork& rail, power::PowerNetwork& power,
    const terrain::TerrainHeightfield& terrain,
    const std::function<void(building::BuildingReference, double)>& before_damage,
    const std::function<double(double, double)>& healthcare_service_ratio) {
    DisasterAdvanceReport report;
    // Fully developed industrial fires can explode once. Fire state is persistent,
    // so the trigger identity must also be persistent across save/load.
    const auto fires = buildings.fires();
    if (!fires.empty()) {
        const auto count = std::min<std::size_t>(fires.size(), 32U);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& fire = fires[(state_.fire_cursor + i) % fires.size()];
            if (fire.phase != building::BuildingFirePhase::FullyDeveloped ||
                fire.intensity < 0.9F ||
                exploded_ids_.contains(fire.building.id)) continue;
            const auto* source = static_cast<const building::ParcelBuildingSystem&>(buildings).find(fire.building);
            if (source == nullptr || source->land_use != building::BuildingUse::Industrial) continue;
            const auto* parcel = static_cast<const building::ParcelBuildingSystem&>(buildings).find(source->parcel);
            if (parcel == nullptr) continue;
            const double radius = std::clamp(25.0 + 2.0 * std::sqrt(std::max(0.0, source->floor_area)), 30.0, 120.0);
            if (trigger(DisasterKind::FireExplosion, parcel->footprint.center_x,
                parcel->footprint.center_z, radius, 0.65, tick, &terrain)) {
                state_.exploded_buildings.push_back(fire.building);
                exploded_ids_.insert(fire.building.id);
            }
        }
        state_.fire_cursor = (state_.fire_cursor + count) % fires.size();
    } else state_.fire_cursor = 0;
    // Round-robin events and cap the total mutation work in one simulation tick.
    const auto event_count = state_.events.size();
    const auto event_budget = std::min<std::size_t>(event_count, 4U);
    bool retire_due = false;
    for (std::size_t event_step = 0; event_step < event_budget; ++event_step) {
        auto& event = state_.events[(state_.next_event_cursor + event_step) % event_count];
        if (tick < event.started_tick) continue;
        if (event.kind == DisasterKind::Epidemic) {
            const double coverage = healthcare_service_ratio ?
                healthcare_service_ratio(event.x, event.z) : 0.5;
            const auto step = static_cast<std::uint64_t>(game::realtime_simulation_ticks_per_second);
            for (std::uint32_t substep = 0; substep < 4U &&
                tick >= event.epidemic.last_update_tick &&
                tick - event.epidemic.last_update_tick >= step; ++substep) {
                advance_epidemic(event.epidemic, event.severity,
                    std::isfinite(coverage) ? coverage : 0.0);
                event.epidemic.last_update_tick += step;
            }
            event.building_cursor = buildings.buildings().size();
            event.road_cursor = roads.segments().size();
            event.rail_cursor = rail.services().size();
            event.power_cursor = power.generators().size();
            retire_due |= tick - event.started_tick >= event.duration_ticks &&
                event.epidemic.exposed + event.epidemic.infectious + event.epidemic.hospitalized < 1.0e-4;
            continue;
        }
        const auto wave = tsunami_wave(event, tick);
        const auto apply_building = [&](const building::BuildingEntity& building, bool allow_defer) {
            if (building.lifecycle == building::BuildingLifecycleState::Demolished ||
                building.lifecycle == building::BuildingLifecycleState::UnderConstruction) return;
            const auto* parcel = static_cast<const building::ParcelBuildingSystem&>(buildings).find(building.parcel);
            if (parcel == nullptr) return;
            const double x = parcel->footprint.center_x, z = parcel->footprint.center_z;
            const double d = distance(x, z, event.x, event.z);
            if (event.kind == DisasterKind::Tsunami && d > wave.front_radius) {
                if (allow_defer && d <= event.radius)
                    defer_target(event, DisasterTargetKind::Building, building.id, building.generation, d);
                return;
            }
            const double force = event.kind == DisasterKind::NuclearMeltdown ?
                std::max(0.0, 1.0 - d / 120.0) : exposure(event, x, z, terrain);
            if (force <= 0.0) return;
            const building::BuildingReference ref{building.id, building.generation};
            if (event.kind == DisasterKind::Arson) {
                if (buildings.ignite(ref, tick)) ++report.buildings_ignited;
                return;
            }
            const double damage = std::clamp(event.severity * force *
                (event.kind == DisasterKind::Missile ? 1.7 : event.kind == DisasterKind::FireExplosion ? 1.4 :
                    event.kind == DisasterKind::Tsunami ? 1.1 :
                    event.kind == DisasterKind::NuclearMeltdown ? 0.65 : 0.9), 0.0, 1.0);
            if (damage <= 0.0) return;
            if (before_damage) before_damage(ref, damage);
            const bool destroyed = building.condition <= damage;
            if (buildings.damage(ref, damage)) {
                ++report.buildings_damaged;
                if (destroyed && !is_rubble(ref)) {
                    state_.rubble.push_back(ref);
                    rubble_ids_.insert(ref.id);
                    ++report.buildings_destroyed;
                }
            }
            if ((event.kind == DisasterKind::Earthquake || event.kind == DisasterKind::FireExplosion ||
                event.kind == DisasterKind::NuclearMeltdown) &&
                force * event.severity > 0.45 &&
                buildings.ignite(ref, tick)) ++report.buildings_ignited;
        };
        if (event.kind == DisasterKind::Tsunami && event.radius <= 4096.0 && !event.legacy_spatial_scan &&
            buildings.chunk_count() == 1024U * 1024U) {
            if (!event.coastal_buildings_done) {
                const auto bounds = coastal_chunk_bounds(event, buildings);
                std::uint32_t chunks_visited = 0, parcels_visited = 0;
                while (event.coastal_chunk_cursor < bounds.count() &&
                    chunks_visited < 64U && parcels_visited < 64U) {
                    const auto x = bounds.x0 + static_cast<std::uint32_t>(event.coastal_chunk_cursor % bounds.width());
                    const auto z = bounds.z0 + static_cast<std::uint32_t>(event.coastal_chunk_cursor / bounds.width());
                    const auto chunk = static_cast<std::uint64_t>(z) * 1024U + x;
                    const auto parcels = buildings.parcels_for_chunk(static_cast<std::uint32_t>(chunk));
                    while (event.coastal_parcel_cursor < parcels.size() && parcels_visited < 64U) {
                        const auto& parcel = parcels[event.coastal_parcel_cursor++];
                        ++parcels_visited;
                        if (parcel.building.id == 0) continue;
                        if (const auto* value = static_cast<const building::ParcelBuildingSystem&>(buildings).find(parcel.building))
                            apply_building(*value, true);
                    }
                    if (event.coastal_parcel_cursor >= parcels.size()) {
                        event.coastal_parcel_cursor = 0;
                        ++event.coastal_chunk_cursor;
                        ++chunks_visited;
                    }
                }
                if (event.coastal_chunk_cursor >= bounds.count()) event.coastal_buildings_done = true;
            }
            if (event.coastal_buildings_done) event.building_cursor = buildings.buildings().size();
        } else {
            const auto all_buildings = buildings.buildings();
            const auto building_end = std::min<std::uint64_t>(all_buildings.size(), event.building_cursor + 32U);
            while (event.building_cursor < building_end) {
                const auto& building = all_buildings[static_cast<std::size_t>(event.building_cursor++)];
                apply_building(building, true);
            }
        }
        if (event.kind == DisasterKind::Arson) {
            event.road_cursor = roads.segments().size();
            event.rail_cursor = rail.services().size();
            event.power_cursor = power.generators().size();
            retire_due |= tick >= event.started_tick &&
                tick - event.started_tick >= event.duration_ticks &&
                event.building_cursor >= buildings.buildings().size() &&
                event.pending_targets.empty();
            continue;
        }
        const auto apply_road = [&](const transport::RoadSourceSegment& segment, bool allow_defer) {
            if (segment.capacity <= 0.0) return;
            double midpoint_x = 0.0, midpoint_z = 0.0;
            if (!segment.geometry.empty()) {
                const auto& midpoint = segment.geometry[segment.geometry.size() / 2U];
                midpoint_x = midpoint.x; midpoint_z = midpoint.y;
            } else {
                const auto* from = roads.find_node(segment.from_node);
                const auto* to = roads.find_node(segment.to_node);
                if (from == nullptr || to == nullptr) return;
                midpoint_x = (from->position.x + to->position.x) / 2.0;
                midpoint_z = (from->position.y + to->position.y) / 2.0;
            }
            const double d = distance(midpoint_x, midpoint_z, event.x, event.z);
            if (event.kind == DisasterKind::Tsunami && d > wave.front_radius) {
                if (allow_defer && d <= event.radius)
                    defer_target(event, DisasterTargetKind::Road, segment.id, 0, d);
                return;
            }
            if (exposure(event, midpoint_x, midpoint_z, terrain) * event.severity < 0.45) return;
            if (!closed_road_ids_.contains(segment.id)) {
                state_.closed_roads.push_back({segment.id, segment.capacity, segment.free_flow_cost});
                closed_road_ids_.insert(segment.id);
                const double disrupted_capacity = std::max(0.001, segment.capacity * 0.01);
                const double disrupted_cost = std::min(1.0e12, segment.free_flow_cost * 100.0);
                if (roads.update_segment_capacity(segment.id, disrupted_capacity) &&
                    roads.update_segment_free_flow_cost(segment.id, disrupted_cost)) ++report.roads_closed;
            }
        };
        if (event.kind == DisasterKind::Tsunami && event.radius <= 4096.0 && !event.legacy_spatial_scan) {
            if (!event.coastal_roads_initialized) {
                event.coastal_road_candidates = roads.segments_in_bounds(
                    {event.x - event.radius, event.z - event.radius},
                    {event.x + event.radius, event.z + event.radius});
                std::sort(event.coastal_road_candidates.begin(), event.coastal_road_candidates.end());
                event.coastal_road_candidates.erase(std::unique(event.coastal_road_candidates.begin(),
                    event.coastal_road_candidates.end()), event.coastal_road_candidates.end());
                event.road_cursor = 0;
                event.coastal_roads_initialized = true;
            }
            const auto end = std::min<std::uint64_t>(event.coastal_road_candidates.size(), event.road_cursor + 64U);
            while (event.road_cursor < end) {
                if (const auto* value = roads.find_segment(event.coastal_road_candidates[
                        static_cast<std::size_t>(event.road_cursor++)])) apply_road(*value, true);
            }
        } else {
            const auto segments = roads.segments();
            const auto road_end = std::min<std::uint64_t>(segments.size(), event.road_cursor + 32U);
            while (event.road_cursor < road_end) {
                const auto& segment = segments[static_cast<std::size_t>(event.road_cursor++)];
                apply_road(segment, true);
            }
        }
        const auto apply_rail = [&](const rail::RailService& service, bool allow_defer) {
            if (service.state != rail::RailOperatingState::Active) return;
            bool exposed = false;
            double deferred_distance = std::numeric_limits<double>::infinity();
            for (const auto edge_id : service.route_edges) {
                const auto edge = std::find_if(rail.edges().begin(), rail.edges().end(),
                    [edge_id](const auto& e) { return e.id == edge_id; });
                if (edge == rail.edges().end()) continue;
                const auto from = std::find_if(rail.nodes().begin(), rail.nodes().end(),
                    [&](const auto& n) { return n.id == edge->from; });
                const auto to = std::find_if(rail.nodes().begin(), rail.nodes().end(),
                    [&](const auto& n) { return n.id == edge->to; });
                if (from != rail.nodes().end() && to != rail.nodes().end()) {
                    const double x = (from->x + to->x) / 2.0, z = (from->z + to->z) / 2.0;
                    const double d = distance(x, z, event.x, event.z);
                    if (d > event.radius || exposure(event, x, z, terrain) * event.severity <= 0.4) continue;
                    if (event.kind == DisasterKind::Tsunami && d > wave.front_radius) {
                        deferred_distance = std::min(deferred_distance, d);
                        continue;
                    }
                    exposed = true; break;
                }
            }
            if (!exposed && allow_defer && std::isfinite(deferred_distance))
                defer_target(event, DisasterTargetKind::RailService, service.id, 0, deferred_distance);
            if (exposed && std::none_of(state_.stopped_services.begin(), state_.stopped_services.end(),
                [&](const auto& item) { return item.id == service.id; })) {
                state_.stopped_services.push_back({service.id, service.state});
                if (rail.set_service_state(service.id, rail::RailOperatingState::Suspended)) ++report.rail_services_stopped;
            }
        };
        const auto services = rail.services();
        const auto rail_end = std::min<std::uint64_t>(services.size(), event.rail_cursor + 2U);
        while (event.rail_cursor < rail_end) {
            const auto& service = services[static_cast<std::size_t>(event.rail_cursor++)];
            apply_rail(service, true);
        }
        const auto apply_power = [&](const power::PowerGenerator& generator, bool allow_defer) {
            if (!generator.enabled) return;
            const auto node = std::find_if(power.nodes().begin(), power.nodes().end(),
                [&](const auto& n) { return n.id == generator.node; });
            if (node == power.nodes().end()) return;
            const double d = distance(node->x, node->z, event.x, event.z);
            if (event.kind == DisasterKind::Tsunami && d > wave.front_radius) {
                if (allow_defer && d <= event.radius)
                    defer_target(event, DisasterTargetKind::Generator, generator.id, 0, d);
                return;
            }
            if (exposure(event, node->x, node->z, terrain) * event.severity < 0.6) return;
            if (std::none_of(state_.disabled_generators.begin(), state_.disabled_generators.end(),
                [&](const auto& item) { return item.id == generator.id; })) {
                state_.disabled_generators.push_back({generator.id, generator.enabled});
                if (power.set_generator_enabled(generator.id, false)) ++report.generators_disabled;
            }
        };
        const auto generators = power.generators();
        const auto power_end = std::min<std::uint64_t>(generators.size(), event.power_cursor + 8U);
        while (event.power_cursor < power_end) {
            const auto& generator = generators[static_cast<std::size_t>(event.power_cursor++)];
            apply_power(generator, true);
        }
        // A tsunami may scan an object before the wave arrives. Keep its ID in
        // a distance heap and apply it when the same front shown by the renderer
        // reaches it. The heap is saved, so loading mid-wave cannot skip damage.
        for (std::uint32_t applied = 0; applied < 128U && !event.pending_targets.empty(); ++applied) {
            if (event.pending_targets.front().distance > wave.front_radius) break;
            std::pop_heap(event.pending_targets.begin(), event.pending_targets.end(), pending_later);
            const auto target = event.pending_targets.back();
            event.pending_targets.pop_back();
            switch (target.kind) {
            case DisasterTargetKind::Building:
                if (const auto* value = static_cast<const building::ParcelBuildingSystem&>(buildings).find(
                        building::BuildingReference{target.id, target.generation})) apply_building(*value, false);
                break;
            case DisasterTargetKind::Road:
                if (const auto* value = roads.find_segment(target.id)) apply_road(*value, false);
                break;
            case DisasterTargetKind::RailService:
                if (const auto value = std::find_if(rail.services().begin(), rail.services().end(),
                        [&](const auto& item) { return item.id == target.id; }); value != rail.services().end())
                    apply_rail(*value, true);
                break;
            case DisasterTargetKind::Generator:
                if (const auto value = std::find_if(power.generators().begin(), power.generators().end(),
                        [&](const auto& item) { return item.id == target.id; }); value != power.generators().end())
                    apply_power(*value, false);
                break;
            }
        }
        const bool roads_done = event.kind == DisasterKind::Tsunami && event.radius <= 4096.0 && !event.legacy_spatial_scan ?
            event.coastal_roads_initialized && event.road_cursor >= event.coastal_road_candidates.size() :
            event.road_cursor >= roads.segments().size();
        retire_due |= tick - event.started_tick >= event.duration_ticks &&
            event.building_cursor >= buildings.buildings().size() &&
            roads_done &&
            event.rail_cursor >= rail.services().size() &&
            event.power_cursor >= power.generators().size() && event.pending_targets.empty();
    }
    if (event_count) state_.next_event_cursor = (state_.next_event_cursor + event_budget) % event_count;
    if (retire_due) std::erase_if(state_.events, [&](const DisasterEvent& event) {
            const bool roads_done = event.kind == DisasterKind::Tsunami && event.radius <= 4096.0 && !event.legacy_spatial_scan ?
                event.coastal_roads_initialized && event.road_cursor >= event.coastal_road_candidates.size() :
                event.road_cursor >= roads.segments().size();
            return tick >= event.started_tick && tick - event.started_tick >= event.duration_ticks &&
                (event.kind != DisasterKind::Epidemic ||
                    event.epidemic.exposed + event.epidemic.infectious + event.epidemic.hospitalized < 1.0e-4) &&
                event.building_cursor >= buildings.buildings().size() &&
                roads_done &&
                event.rail_cursor >= rail.services().size() &&
                event.power_cursor >= power.generators().size() && event.pending_targets.empty();
        });
    if (!state_.events.empty()) state_.next_event_cursor %= state_.events.size();
    else state_.next_event_cursor = 0;
    return report;
}

std::uint32_t DisasterSystem::respond_to_fires(std::uint64_t tick,
    building::ParcelBuildingSystem& buildings,
    const std::function<double(std::uint32_t chunk_index)>& fire_service_ratio) {
    if (!fire_service_ratio || tick % game::realtime_simulation_ticks_per_second != 0U) return 0;
    const auto fires = buildings.fires();
    if (fires.empty()) { state_.response_cursor = 0; return 0; }
    const auto count = std::min<std::size_t>(fires.size(), 128U);
    std::uint32_t extinguished = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& fire = fires[(state_.response_cursor + i) % fires.size()];
        if (fire.phase == building::BuildingFirePhase::Dying ||
            fire.phase == building::BuildingFirePhase::Burned) continue;
        const auto* source = static_cast<const building::ParcelBuildingSystem&>(buildings).find(fire.building);
        if (source == nullptr) continue;
        const auto* parcel = static_cast<const building::ParcelBuildingSystem&>(buildings).find(source->parcel);
        if (parcel == nullptr) continue;
        const double coverage = fire_service_ratio(parcel->chunk_index);
        if (!std::isfinite(coverage) || coverage <= 0.0) continue;
        const std::uint64_t key = fire.building.id * 0x9E3779B97F4A7C15ULL + tick / game::realtime_simulation_ticks_per_second;
        const std::uint64_t hash = (key ^ (key >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        const auto threshold = static_cast<std::uint64_t>(std::clamp(coverage, 0.0, 1.0) * 200.0);
        if (hash % 1000U < threshold && buildings.extinguish(fire.building)) ++extinguished;
    }
    state_.response_cursor = (state_.response_cursor + count) % fires.size();
    return extinguished;
}

double DisasterSystem::health_stress_at(double x, double z, std::uint64_t tick) const noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return 0.0;
    double stress = 0.0;
    for (const auto& event : state_.events) if (event.kind == DisasterKind::Epidemic &&
        tick >= event.started_tick &&
        in_radius(event, x, z)) {
        const double burden = std::clamp(event.epidemic.infectious * 4.0 +
            event.epidemic.hospitalized * 10.0, 0.0, 1.0);
        stress = std::max(stress, event.severity * burden *
            (1.0 - distance(x, z, event.x, event.z) / event.radius));
    }
    for (const auto& event : state_.events) if (event.kind == DisasterKind::NuclearMeltdown &&
        tick >= event.started_tick && tick - event.started_tick < event.duration_ticks &&
        in_radius(event, x, z)) {
        const double remaining = 1.0 - static_cast<double>(tick - event.started_tick) /
            static_cast<double>(event.duration_ticks);
        stress = std::max(stress, event.severity * remaining *
            (1.0 - distance(x, z, event.x, event.z) / event.radius));
    }
    return std::clamp(stress, 0.0, 1.0);
}

double DisasterSystem::healthcare_load_at(double x, double z, std::uint64_t tick) const noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return 0.0;
    double load = 0.0;
    for (const auto& event : state_.events) if (event.kind == DisasterKind::Epidemic &&
        tick >= event.started_tick && in_radius(event, x, z))
        load = std::max(load, std::clamp(event.epidemic.hospitalized * 12.0, 0.0, 1.0) *
            (1.0 - distance(x, z, event.x, event.z) / event.radius));
    for (const auto& event : state_.events) if (event.kind == DisasterKind::NuclearMeltdown &&
        tick >= event.started_tick && tick - event.started_tick < event.duration_ticks &&
        in_radius(event, x, z)) {
        const double remaining = 1.0 - static_cast<double>(tick - event.started_tick) /
            static_cast<double>(event.duration_ticks);
        load = std::max(load, 0.65 * event.severity * remaining *
            (1.0 - distance(x, z, event.x, event.z) / event.radius));
    }
    return load;
}

double DisasterSystem::health_stress_in_area(double x0, double z0, double x1, double z1,
    std::uint64_t tick) const noexcept {
    if (!valid_health_area(x0, z0, x1, z1)) return 0.0;
    const double center_x = x0 + (x1 - x0) * 0.5, center_z = z0 + (z1 - z0) * 0.5;
    double stress = 0.0;
    for (const auto& event : state_.events) {
        if (event.kind == DisasterKind::NuclearMeltdown)
            stress = std::max(stress, nuclear_area_exposure(event, x0, z0, x1, z1, tick));
        else if (event.kind == DisasterKind::Epidemic && tick >= event.started_tick &&
            in_radius(event, center_x, center_z)) {
            const double burden = std::clamp(event.epidemic.infectious * 4.0 +
                event.epidemic.hospitalized * 10.0, 0.0, 1.0);
            stress = std::max(stress, event.severity * burden *
                (1.0 - distance(center_x, center_z, event.x, event.z) / event.radius));
        }
    }
    return std::clamp(stress, 0.0, 1.0);
}

double DisasterSystem::healthcare_load_in_area(double x0, double z0, double x1, double z1,
    std::uint64_t tick) const noexcept {
    if (!valid_health_area(x0, z0, x1, z1)) return 0.0;
    const double center_x = x0 + (x1 - x0) * 0.5, center_z = z0 + (z1 - z0) * 0.5;
    double load = 0.0;
    for (const auto& event : state_.events) {
        if (event.kind == DisasterKind::NuclearMeltdown)
            load = std::max(load, 0.65 * nuclear_area_exposure(event, x0, z0, x1, z1, tick));
        else if (event.kind == DisasterKind::Epidemic && tick >= event.started_tick &&
            in_radius(event, center_x, center_z))
            load = std::max(load, std::clamp(event.epidemic.hospitalized * 12.0, 0.0, 1.0) *
                (1.0 - distance(center_x, center_z, event.x, event.z) / event.radius));
    }
    return std::clamp(load, 0.0, 1.0);
}

bool DisasterSystem::is_rubble(building::BuildingReference ref) const noexcept {
    if (!rubble_ids_.contains(ref.id)) return false;
    return std::any_of(state_.rubble.begin(), state_.rubble.end(), [&](const auto& value) {
        return value.id == ref.id && value.generation == ref.generation;
    });
}

bool DisasterSystem::clear_rubble(building::BuildingReference ref, building::ParcelBuildingSystem& buildings) {
    if (!is_rubble(ref) || !buildings.demolish(ref)) return false;
    std::erase_if(state_.rubble, [&](const auto& value) { return value.id == ref.id && value.generation == ref.generation; });
    rubble_ids_.erase(ref.id);
    return true;
}

bool DisasterSystem::repair_road(std::uint64_t id, transport::RoadNetworkSource& roads) {
    const auto it = std::find_if(state_.closed_roads.begin(), state_.closed_roads.end(),
        [&](const auto& item) { return item.id == id; });
    if (it == state_.closed_roads.end()) return false;
    if (roads.find_segment(id) == nullptr) {
        state_.closed_roads.erase(it);
        closed_road_ids_.erase(id);
        return true;
    }
    if (!roads.update_segment_capacity(id, it->former_capacity) ||
        !roads.update_segment_free_flow_cost(id, it->former_cost)) return false;
    state_.closed_roads.erase(it);
    closed_road_ids_.erase(id);
    return true;
}

void DisasterSystem::on_road_removed(std::uint64_t id) noexcept {
    if (closed_road_ids_.erase(id) == 0U) return;
    std::erase_if(state_.closed_roads, [&](const auto& item) { return item.id == id; });
}

bool DisasterSystem::resume_rail(std::uint64_t id, rail::RailNetwork& rail) {
    const auto it = std::find_if(state_.stopped_services.begin(), state_.stopped_services.end(),
        [&](const auto& item) { return item.id == id; });
    if (it == state_.stopped_services.end() || !rail.set_service_state(id, it->former_state)) return false;
    state_.stopped_services.erase(it); return true;
}

bool DisasterSystem::repair_power(std::uint64_t id, power::PowerNetwork& power) {
    if (power_repair_blocked(id)) return false;
    const auto it = std::find_if(state_.disabled_generators.begin(), state_.disabled_generators.end(),
        [&](const auto& item) { return item.id == id; });
    if (it == state_.disabled_generators.end()) return false;
    const auto generator = std::find_if(power.generators().begin(), power.generators().end(),
        [id](const auto& value) { return value.id == id; });
    if (generator == power.generators().end()) return false;
    if (generator->type == power::PowerGeneratorType::Nuclear && generator->failed)
        (void)power.repair_generator(id);
    if (!power.set_generator_enabled(id, it->formerly_enabled)) return false;
    state_.disabled_generators.erase(it); return true;
}

bool DisasterSystem::power_repair_blocked(std::uint64_t id) const noexcept {
    return std::any_of(state_.events.begin(), state_.events.end(), [id](const auto& event) {
        return event.kind == DisasterKind::NuclearMeltdown && event.source_generator_id == id;
    });
}

bool DisasterSystem::restore_persistent_state(const DisasterPersistentState& state, std::string* error) {
    const auto fail = [&] { if (error) *error = "invalid disaster state"; return false; };
    if (state.next_event_id == 0 || state.events.size() > 1'000'000U ||
        state.fire_cursor > 10'000'000U || state.response_cursor > 10'000'000U ||
        (state.events.empty() ? state.next_event_cursor != 0 : state.next_event_cursor >= state.events.size()) ||
        state.exploded_buildings.size() > 10'000'000U ||
        state.rubble.size() > 10'000'000U ||
        state.closed_roads.size() > 10'000'000U || state.stopped_services.size() > 1'000'000U ||
        state.disabled_generators.size() > 1'000'000U) return fail();
    std::unordered_set<std::uint64_t> ids;
    std::unordered_set<std::uint64_t> meltdown_sources;
    for (const auto& event : state.events) {
        if (event.id == 0 || event.id >= state.next_event_id ||
            !ids.insert(event.id).second || event.kind > DisasterKind::NuclearMeltdown ||
            (event.kind == DisasterKind::NuclearMeltdown ? event.source_generator_id == 0 : event.source_generator_id != 0) ||
            !std::isfinite(event.x) || !std::isfinite(event.z) || !std::isfinite(event.radius) ||
            !std::isfinite(event.severity) || event.radius < 1.0 || event.radius > 50'000.0 ||
            event.severity <= 0.0 || event.severity > 1.0 || event.duration_ticks == 0 ||
            event.pending_targets.size() > 10'000'000U ||
            event.coastal_road_candidates.size() > 10'000'000U ||
            event.coastal_chunk_cursor > 10'000'000U || event.coastal_parcel_cursor > 10'000'000U ||
            (event.coastal_roads_initialized && event.road_cursor > event.coastal_road_candidates.size()) ||
            (!event.coastal_roads_initialized && !event.coastal_road_candidates.empty()) ||
            !std::is_sorted(event.coastal_road_candidates.begin(), event.coastal_road_candidates.end()) ||
            std::adjacent_find(event.coastal_road_candidates.begin(), event.coastal_road_candidates.end()) !=
                event.coastal_road_candidates.end() ||
            !std::is_heap(event.pending_targets.begin(), event.pending_targets.end(), pending_later)) return fail();
        if (event.kind == DisasterKind::NuclearMeltdown &&
            (!meltdown_sources.insert(event.source_generator_id).second || event.radius > 1000.0 ||
                event.duration_ticks != static_cast<std::uint64_t>(game::realtime_ticks_per_city_month) * 6ULL)) return fail();
        for (const auto id : event.coastal_road_candidates) if (id == 0) return fail();
        const auto& p = event.epidemic;
        const double sum = p.susceptible + p.exposed + p.infectious + p.recovered + p.hospitalized;
        if (!std::isfinite(sum) || std::abs(sum - 1.0) > 1.0e-5 ||
            !std::isfinite(p.cumulative_cases) || p.cumulative_cases < 0.0 || p.cumulative_cases > 1.0 ||
            p.susceptible < 0.0 || p.exposed < 0.0 || p.infectious < 0.0 ||
            p.recovered < 0.0 || p.hospitalized < 0.0 ||
            (event.kind == DisasterKind::Epidemic && p.last_update_tick < event.started_tick)) return fail();
        for (const auto& pending : event.pending_targets)
            if (event.kind != DisasterKind::Tsunami || pending.kind > DisasterTargetKind::Generator ||
                pending.id == 0 || (pending.kind == DisasterTargetKind::Building && pending.generation == 0) ||
                !std::isfinite(pending.distance) || pending.distance < 0.0 || pending.distance > event.radius)
                return fail();
    }
    ids.clear();
    for (const auto& item : state.closed_roads) if (item.id == 0 || !ids.insert(item.id).second ||
        !std::isfinite(item.former_capacity) || item.former_capacity <= 0.0 ||
        !std::isfinite(item.former_cost) || item.former_cost <= 0.0) return fail();
    ids.clear();
    for (const auto& item : state.stopped_services) if (item.id == 0 || !ids.insert(item.id).second ||
        item.former_state > rail::RailOperatingState::DepotUnavailable) return fail();
    ids.clear();
    for (const auto& item : state.disabled_generators) if (item.id == 0 || !ids.insert(item.id).second) return fail();
    for (const auto id : meltdown_sources) if (!ids.contains(id)) return fail();
    ids.clear();
    for (const auto& item : state.rubble) if (item.id == 0 || item.generation == 0 || !ids.insert(item.id).second) return fail();
    ids.clear();
    for (const auto& item : state.exploded_buildings) if (item.id == 0 || item.generation == 0 || !ids.insert(item.id).second) return fail();
    state_ = state;
    rubble_ids_.clear();
    rubble_ids_.reserve(state.rubble.size());
    for (const auto& item : state.rubble) rubble_ids_.insert(item.id);
    exploded_ids_.clear();
    exploded_ids_.reserve(state.exploded_buildings.size());
    for (const auto& item : state.exploded_buildings) exploded_ids_.insert(item.id);
    closed_road_ids_.clear();
    closed_road_ids_.reserve(state.closed_roads.size());
    for (const auto& item : state.closed_roads) closed_road_ids_.insert(item.id);
    return true;
}
} // namespace metroplex::simulation
