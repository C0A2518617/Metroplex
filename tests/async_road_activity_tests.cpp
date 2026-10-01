#include "engine/graphics/async_road_activity.h"
#include "engine/terrain/terrain_heightfield.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <bit>
#include <limits>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::uint64_t byte_digest(std::span<const std::byte> bytes) {
    std::uint64_t hash = 0x6A09E667F3BCC909ULL ^ bytes.size();
    std::size_t offset = 0U;
    while (offset + sizeof(std::uint64_t) <= bytes.size()) {
        std::uint64_t word;
        std::memcpy(&word, bytes.data() + offset, sizeof(word));
        hash = std::rotl(hash ^ word, 27) * 0x9E3779B97F4A7C15ULL;
        offset += sizeof(word);
    }
    std::uint64_t tail = 0U;
    if (offset != bytes.size()) std::memcpy(&tail, bytes.data() + offset, bytes.size() - offset);
    return std::rotl(hash ^ tail, 27) * 0x9E3779B97F4A7C15ULL;
}
std::array<std::uint64_t, 3> mesh_digest(const graphics::RoadRenderMesh& mesh) {
    return {byte_digest(std::as_bytes(std::span(mesh.vertices))),
        byte_digest(std::as_bytes(std::span(mesh.indices))),
        byte_digest(std::as_bytes(std::span(mesh.structural_values)))};
}
void require_packed_normal_flags(const graphics::RoadRenderMesh& mesh,
    const char* stage, std::uint32_t version, int pass) {
    std::size_t invalid = 0U;
    for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        if (vertex.road_profile == 0U || (vertex.road_flags & (1U << 15U)) != 0U) continue;
        if (++invalid <= 8U) {
            std::cerr << "packed-normal invariant V" << version << " pass=" << pass
                << " stage=" << stage << " vertex=" << index << std::hex
                << " profile=0x" << vertex.road_profile << " flags=0x" << vertex.road_flags
                << " position_bits=" << std::bit_cast<std::uint32_t>(vertex.position[0]) << ','
                << std::bit_cast<std::uint32_t>(vertex.position[1]) << ','
                << std::bit_cast<std::uint32_t>(vertex.position[2]) << std::dec << '\n';
        }
    }
    if (invalid != 0U) {
        std::cerr << "packed-normal invariant failures=" << invalid << '/' << mesh.vertices.size() << '\n';
        throw std::runtime_error("packed actor normal lost its required smooth-normal flag");
    }
}
void require_closed_actor(const graphics::RoadRenderMesh& mesh) {
    // Weld position duplicates introduced by hard normals/material seams.
    // Every geometric edge of these solid LOD components must have two faces.
    using Position = std::array<long long, 3>;
    std::map<std::pair<Position, Position>, unsigned> edges;
    const auto position = [&](std::uint32_t index) {
        require(index < mesh.vertices.size(), "LOD index outside vertex stream");
        Position result{};
        for (unsigned axis = 0; axis < 3; ++axis)
            result[axis] = std::llround(mesh.vertices[index].position[axis] * 10000.0);
        return result;
    };
    for (std::size_t triangle = 0; triangle < mesh.indices.size(); triangle += 3) {
        for (unsigned corner = 0; corner < 3; ++corner) {
            auto a = position(mesh.indices[triangle + corner]);
            auto b = position(mesh.indices[triangle + (corner + 1) % 3]);
            require(a != b, "degenerate compact actor edge");
            if (b < a) std::swap(a, b);
            ++edges[{a,b}];
        }
    }
    for (const auto& [edge, count] : edges)
        require(count == 2U, "compact actor LOD has an open or nonmanifold edge");
}
void japanese_left_hand_vehicle_lanes() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U, {0.0, 0.0}, {}}) &&
        roads.add_node({2U, {120.0, 0.0}, {}}) &&
        roads.add_node({3U, {120.0, 20.0}, {}}) &&
        roads.add_node({4U, {0.0, 20.0}, {}}), "left-traffic nodes");
    require(roads.add_segment({3U, 1U, 2U, transport::RoadProfile::Collector,
        transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}) &&
        roads.add_segment({4U, 3U, 4U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}),
        "opposing left-traffic roads");
    // A two-way cul-de-sac's deterministic visual phases can sample only one
    // leg at a given instant. Independent one-way straights guarantee that
    // both travel headings are exercised without changing traffic rules.
    const std::array statistics{
        transport::RoadSegmentTrafficStats{3U, 1U, 120.0, 0.0, 120.0, 0.5, 0.0, 0.5},
        transport::RoadSegmentTrafficStats{4U, 1U, 120.0, 0.0, 120.0, 0.5, 0.0, 0.5}};
    const graphics::RoadRenderBounds bounds{-10.0, -20.0, 130.0, 40.0};
    graphics::RoadActivityConfig config;
    config.minimum_vehicles_per_origin = 6U;
    config.maximum_vehicles = 64U;
    config.maximum_route_legs = 2U;
    config.minimum_pedestrians_per_origin = 0U;
    config.flow_visibility = 0.0;
    config.boundary_fade_distance = 0.0;
    graphics::RoadActivityMetrics baked_metrics, instance_metrics;
    const auto baked = graphics::build_representative_road_activity(
        roads, statistics, 0.0, nullptr, &bounds, config, &baked_metrics);
    config.compact_instances = true;
    graphics::RoadActorInstanceScene scene;
    static_cast<void>(graphics::build_representative_road_activity(
        roads, statistics, 0.0, nullptr, &bounds, config,
        &instance_metrics, nullptr, &scene));
    require(baked_metrics.vehicle_count > 0U &&
        baked_metrics.vehicle_count == instance_metrics.vehicle_count &&
        baked_metrics.actor_identity_signature == instance_metrics.actor_identity_signature,
        "baked and instanced left-traffic actors differ");
    std::array<std::size_t, 2U> directions{};
    for (const auto& group : scene.groups) {
        if (!graphics::road_actor_instance_template_is_vehicle(group.template_key))
            continue;
        for (const auto& actor : group.instances) {
            if (std::abs(std::sin(actor.yaw)) > 0.01) continue;
            const auto forward = std::cos(actor.yaw) > 0.0;
            ++directions[forward ? 0U : 1U];
            const auto centerline_z = forward ? 0.0F : 20.0F;
            require((actor.position[2] - centerline_z) *
                std::cos(actor.yaw) > 0.5,
                "vehicle is not left of its travel direction");
            const auto matching_body = std::any_of(baked.vertices.begin(),
                baked.vertices.end(), [&](const auto& vertex) {
                    return (vertex.road_flags & (1U << 8U)) != 0U &&
                        std::abs(vertex.position[0] - actor.position[0]) < 3.0F &&
                        std::abs(vertex.position[2] - actor.position[2]) < 1.2F;
                });
            require(matching_body, "baked and instanced vehicle lanes disagree");
        }
    }
    require(directions[0] > 0U && directions[1] > 0U,
        "left-traffic fixture did not exercise both directions");
    for (const auto& vertex : baked.vertices) {
        if ((vertex.road_flags & (1U << 8U)) == 0U) continue;
        const auto eastbound = vertex.position[2] < 10.0F;
        const auto centerline_z = eastbound ? 0.0F : 20.0F;
        require((vertex.position[2] - centerline_z) *
                (eastbound ? 1.0F : -1.0F) > 0.0F &&
            vertex.road_coordinates[0] > 0.0F,
            "baked vehicle lane metadata disagrees with left-side placement");
    }
    transport::RoadNetworkSource two_way;
    require(two_way.add_node({11U, {0.0, 0.0}, {}}) &&
        two_way.add_node({12U, {120.0, 0.0}, {}}) &&
        two_way.add_segment({13U, 11U, 12U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::TwoWay, 224.0, 1.0, {}}),
        "two-way reverse-branch road");
    const std::array two_way_stats{transport::RoadSegmentTrafficStats{
        13U, 2U, 120.0, 120.0, 240.0, 0.5, 0.5, 0.5}};
    const graphics::RoadRenderBounds two_way_bounds{-10.0, -20.0, 130.0, 20.0};
    std::array<std::size_t, 2U> two_way_directions{};
    for (const double time : {0.0, 7.0, 19.0, 37.0}) {
        auto baked_config = config;
        baked_config.compact_instances = false;
        const auto two_way_mesh = graphics::build_representative_road_activity(
            two_way, two_way_stats, time, nullptr, &two_way_bounds, baked_config);
        graphics::RoadActorInstanceScene two_way_scene;
        static_cast<void>(graphics::build_representative_road_activity(
            two_way, two_way_stats, time, nullptr, &two_way_bounds,
            config, nullptr, nullptr, &two_way_scene));
        for (const auto& group : two_way_scene.groups) {
            if (!graphics::road_actor_instance_template_is_vehicle(group.template_key))
                continue;
            for (const auto& actor : group.instances) {
                if (actor.position[0] < 20.0F || actor.position[0] > 100.0F ||
                    std::abs(std::sin(actor.yaw)) > 0.01) continue;
                const auto heading = std::cos(actor.yaw);
                ++two_way_directions[heading > 0.0 ? 0U : 1U];
                require(actor.position[2] * heading > 0.5,
                    "two-way reverse actor is not in its left lane");
                const auto matching_body = std::any_of(two_way_mesh.vertices.begin(),
                    two_way_mesh.vertices.end(), [&](const auto& vertex) {
                        return (vertex.road_flags & (1U << 8U)) != 0U &&
                            std::abs(vertex.position[0] - actor.position[0]) < 3.0F &&
                            std::abs(vertex.position[2] - actor.position[2]) < 1.2F &&
                            vertex.road_coordinates[0] * heading > 0.0F;
                    });
                require(matching_body,
                    "two-way reverse mesh or source-side metadata disagrees");
            }
        }
    }
    require(two_way_directions[0] > 0U && two_way_directions[1] > 0U,
        "two-way fixture did not exercise the reverse route branch");
    const auto parked = graphics::build_parked_road_vehicle_visual(
        0U, 200.0, 12.0, 0.0, 0.0, {1.0F, 0.0F, 0.0F, 1.0F});
    require(!parked.vertices.empty(), "parked vehicle fixture is empty");
    float min_z = std::numeric_limits<float>::max();
    float max_z = std::numeric_limits<float>::lowest();
    for (const auto& vertex : parked.vertices) {
        min_z = std::min(min_z, vertex.position[2]);
        max_z = std::max(max_z, vertex.position[2]);
    }
    require(std::abs((min_z + max_z) * 0.5F - 12.0F) < 0.20F,
        "parked vehicle lost its requested world position");
}
void japanese_vehicle_silhouettes() {
    const auto kei_truck = graphics::build_road_vehicle_style_specimen(6U);
    const auto box_truck = graphics::build_road_vehicle_style_specimen(5U);
    require(!kei_truck.vertices.empty() && !box_truck.vertices.empty(),
        "commercial style specimen missing");
    const auto measure = [](const graphics::RoadRenderMesh& mesh) {
        std::array<float,6> bounds{
            std::numeric_limits<float>::max(),std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::max(),std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::max(),std::numeric_limits<float>::lowest()};
        for(const auto& vertex:mesh.vertices) {
            bounds[0]=std::min(bounds[0],vertex.position[0]);
            bounds[1]=std::max(bounds[1],vertex.position[0]);
            bounds[2]=std::min(bounds[2],vertex.position[1]);
            bounds[3]=std::max(bounds[3],vertex.position[1]);
            bounds[4]=std::min(bounds[4],vertex.position[2]);
            bounds[5]=std::max(bounds[5],vertex.position[2]);
        }
        return bounds;
    };
    const auto kei=measure(kei_truck), box=measure(box_truck);
    require(kei[1]-kei[0] < box[1]-box[0]-.8F &&
        kei[3]-kei[2] < box[3]-box[2]-.4F &&
        kei[5]-kei[4] < box[5]-box[4]-.3F,
        "kei truck must be visibly narrower, lower and shorter than box truck");
    std::size_t rear_lamp_vertices=0U,front_lamp_vertices=0U;
    for(std::size_t i=0;i<kei_truck.vertices.size();++i) {
        if(kei_truck.structural_values[i]!=graphics::road_activity_lamp_visual_code) continue;
        const auto& vertex=kei_truck.vertices[i];
        if(vertex.position[0]<0.0F) {
            ++rear_lamp_vertices;
            require(vertex.position[1]>=.54F && vertex.position[1]<=.66F &&
                vertex.position[0]<-1.69F,
                "kei truck tail lamp floats above or inside its tailgate");
        } else {
            ++front_lamp_vertices;
            require(vertex.position[1]>=.61F && vertex.position[1]<=.73F &&
                vertex.position[0]>1.69F,
                "kei truck headlamp is detached from cab face");
        }
    }
    require(rear_lamp_vertices>0U && front_lamp_vertices>0U,
        "kei truck front or rear lamps missing");
}
std::optional<graphics::RoadActivityResult> drain(graphics::AsyncRoadActivity& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    std::optional<graphics::RoadActivityResult> result;
    while (worker.metrics().running || worker.metrics().queued) {
        if (auto ready = worker.poll()) result = std::move(ready);
        require(worker.metrics().running <= 1 && worker.metrics().queued <= 1, "queue exceeded bound");
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return result;
}
void equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    if (a.vertices.size() != b.vertices.size() || a.indices != b.indices ||
        a.structural_values != b.structural_values) {
        std::cerr << "mesh structure: vertices=" << a.vertices.size() << '/' << b.vertices.size()
            << " indices=" << a.indices.size() << '/' << b.indices.size()
            << " semantics=" << a.structural_values.size() << '/' << b.structural_values.size() << '\n';
        const auto count = std::min(a.indices.size(), b.indices.size());
        for (std::size_t index = 0; index < count; ++index) {
            if (a.indices[index] == b.indices[index]) continue;
            std::cerr << "first index mismatch offset=" << index << " value="
                << a.indices[index] << '/' << b.indices[index] << '\n';
            break;
        }
        throw std::runtime_error("mesh structure differs");
    }
    if (!a.vertices.empty() && std::memcmp(a.vertices.data(), b.vertices.data(),
            a.vertices.size() * sizeof(graphics::RoadRenderVertex)) != 0) {
        std::size_t differing_vertices = 0U;
        for (std::size_t index = 0; index < a.vertices.size(); ++index) {
            if (std::memcmp(&a.vertices[index], &b.vertices[index], sizeof(a.vertices[index])) == 0)
                continue;
            if (++differing_vertices > 8U) continue;
            const auto& left = a.vertices[index];
            const auto& right = b.vertices[index];
            std::cerr << "vertex mismatch index=" << index
                << " position=" << left.position[0] << ',' << left.position[1] << ',' << left.position[2]
                << " vs " << right.position[0] << ',' << right.position[1] << ',' << right.position[2]
                << " color=" << left.color[0] << ',' << left.color[1] << ',' << left.color[2] << ',' << left.color[3]
                << " vs " << right.color[0] << ',' << right.color[1] << ',' << right.color[2] << ',' << right.color[3]
                << " profile=" << left.road_profile << " vs " << right.road_profile
                << " flags=" << left.road_flags << " vs " << right.road_flags
                << " road=" << left.road_coordinates[0] << ',' << left.road_coordinates[1]
                << " vs " << right.road_coordinates[0] << ',' << right.road_coordinates[1]
                << " material=" << left.asset_material << " vs " << right.asset_material << '\n';
            std::cerr << std::hex << "  position bits="
                << std::bit_cast<std::uint32_t>(left.position[0]) << ','
                << std::bit_cast<std::uint32_t>(left.position[1]) << ','
                << std::bit_cast<std::uint32_t>(left.position[2]) << " vs "
                << std::bit_cast<std::uint32_t>(right.position[0]) << ','
                << std::bit_cast<std::uint32_t>(right.position[1]) << ','
                << std::bit_cast<std::uint32_t>(right.position[2]) << std::dec << '\n';
        }
        std::cerr << "differing vertices=" << differing_vertices << '/' << a.vertices.size() << '\n';
        throw std::runtime_error("mesh vertex bytes differ");
    }
}
void terrain_sampling_parity(std::uint32_t generator_version) {
    terrain::TerrainConfig terrain_config;
    terrain_config.fixture = terrain::TerrainFixture::RiverValley;
    terrain_config.generator_version = generator_version;
    terrain::TerrainHeightfield heightfield(terrain_config);
    auto roads = transport::RoadNetworkSource::make_grid(18, 18, 92,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    auto scaled = roads.capture_persistent_state();
    for (auto& node : scaled.nodes) { node.position.x *= 64; node.position.y *= 64; }
    for (auto& segment : scaled.segments)
        for (auto& point : segment.geometry) { point.x *= 64; point.y *= 64; }
    require(roads.restore_persistent_state(scaled), "scaled terrain parity roads");
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (const auto& segment : roads.segments())
        statistics.push_back({segment.id, 2, 50, 50, 100, .5, .5, .5});
    graphics::RoadActivityCache cache;
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 2) {
            auto& edited = heightfield.ensure_resident({0, 0});
            std::fill(edited.heights.begin(), edited.heights.end(), 19.0F);
            edited.edited = true;
            ++edited.version;
            heightfield.release({0, 0}); // stored edits, not resident samples
        }
        graphics::RoadActivityConfig config;
        config.individual_visibility = pass == 0 ? 0.0 : 1.0;
        config.flow_visibility = 1.0;
        graphics::RoadActivityMetrics cached_metrics, reference_metrics;
        const auto started = std::chrono::steady_clock::now();
        const auto cached = graphics::build_representative_road_activity(roads,
            statistics, 12.0, &heightfield, nullptr, config, &cached_metrics, &cache);
        const auto middle = std::chrono::steady_clock::now();
        require_packed_normal_flags(cached, "cached-before-reference", generator_version, pass);
        const auto digest_before = mesh_digest(cached);
        config.cache_centerlines = false;
        const auto reference_started = std::chrono::steady_clock::now();
        const auto reference = graphics::build_representative_road_activity(roads,
            statistics, 12.0, &heightfield, nullptr, config, &reference_metrics);
        const auto ended = std::chrono::steady_clock::now();
        const auto digest_after = mesh_digest(cached);
        std::cerr << "retained-mesh digest V" << generator_version << " pass=" << pass << std::hex
            << " before=" << digest_before[0] << ',' << digest_before[1] << ',' << digest_before[2]
            << " after=" << digest_after[0] << ',' << digest_after[1] << ',' << digest_after[2]
            << std::dec << " changed=" << (digest_before != digest_after) << '\n';
        require_packed_normal_flags(cached, "cached-after-reference", generator_version, pass);
        require_packed_normal_flags(reference, "reference-completed", generator_version, pass);
        std::cerr << "parity V" << generator_version << " pass=" << pass
                << " cars=" << cached_metrics.vehicle_count << '/' << reference_metrics.vehicle_count
                << " people=" << cached_metrics.pedestrian_count << '/' << reference_metrics.pedestrian_count
                << " rejected=" << cached_metrics.collision_rejected_vehicle_count << '/'
                << reference_metrics.collision_rejected_vehicle_count << " identities="
                << cached_metrics.actor_identity_signature << '/' << reference_metrics.actor_identity_signature
                << " vertices=" << cached.vertices.size() << '/' << reference.vertices.size() << '\n';
        equal(cached, reference);
        require(digest_before == digest_after, "reference build mutated retained cached mesh bytes");
        require(pass == 0 || cached_metrics.vehicle_count + cached_metrics.pedestrian_count >= 64,
            "parallel geometry path not exercised");
        require(cached_metrics.flow_ribbon_count > 0 &&
            cached_metrics.vehicle_count == reference_metrics.vehicle_count &&
            cached_metrics.pedestrian_count == reference_metrics.pedestrian_count &&
            cached_metrics.flow_ribbon_count == reference_metrics.flow_ribbon_count,
            "terrain sampling changed activity density");
        std::cout << "V" << generator_version << " activity parity pass=" << pass << " cached_ms="
            << std::chrono::duration<double, std::milli>(middle-started).count()
            << " reference_ms="
            << std::chrono::duration<double, std::milli>(ended-reference_started).count()
            << " candidate_ms=" << cached_metrics.candidate_ms
            << " separation_ms=" << cached_metrics.separation_ms
            << " geometry_ms=" << cached_metrics.geometry_ms << '\n';
        std::cout << "  cars=" << cached_metrics.vehicle_count << " people="
            << cached_metrics.pedestrian_count << " vertices=" << cached.vertices.size() << '\n';
    }
}
void large_scene_cache_reuse() {
    auto roads = transport::RoadNetworkSource::make_grid(56, 56, 92,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    auto scaled = roads.capture_persistent_state();
    for (auto& node : scaled.nodes) { node.position.x *= 64; node.position.y *= 64; }
    for (auto& segment : scaled.segments)
        for (auto& point : segment.geometry) { point.x *= 64; point.y *= 64; }
    // Curves reserve much larger tessellation scratch buffers than their
    // finished geometry. A straight-only grid misses this cache-thrashing case.
    std::map<transport::RoadSourceNodeId, transport::RoadWorldPosition> positions;
    for (const auto& node : scaled.nodes) positions.emplace(node.id, node.position);
    for (auto& segment : scaled.segments) {
        if (segment.id % 4U != 0U) continue;
        const auto from = positions.at(segment.from_node), to = positions.at(segment.to_node);
        const auto dx = to.x - from.x, dz = to.y - from.y;
        segment.curve = transport::RoadCubicBezier{{from.x, from.y},
            {from.x + dx / 3.0 - dz * .05, from.y + dz / 3.0 + dx * .05},
            {from.x + dx * 2.0 / 3.0 - dz * .05, from.y + dz * 2.0 / 3.0 + dx * .05},
            {to.x, to.y}};
    }
    require(roads.restore_persistent_state(scaled), "large cache fixture restore");
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (const auto& segment : roads.segments())
        statistics.push_back({segment.id, 2, 50, 50, 100, .5, .5, .5});
    graphics::RoadActivityCache cache;
    graphics::RoadActivityConfig config;
    config.compact_instances = true;
    graphics::RoadActivityMetrics cold, warm;
    graphics::RoadActorInstanceScene first, second;
    static_cast<void>(graphics::build_representative_road_activity(roads, statistics,
        12.0, nullptr, nullptr, config, &cold, &cache, &first));
    static_cast<void>(graphics::build_representative_road_activity(roads, statistics,
        12.0, nullptr, nullptr, config, &warm, &cache, &second));
    require(cold.route_builds > 16'384U && cold.centerline_builds > 4096U,
        "large scene did not exceed old cache working set");
    require(warm.route_builds == 0U && warm.centerline_builds == 0U,
        "stationary large scene thrashed route or centerline cache");
    require(warm.route_cache_hits == cold.route_builds &&
        warm.resident_routes <= 262'144U && warm.centerline_bytes <= 32U * 1024U * 1024U,
        "large scene cache exceeded memory ceiling or lost routes");
    require(first.actor_count > 0U && first.actor_count == second.actor_count &&
        cold.actor_identity_signature == warm.actor_identity_signature &&
        first.groups.size() == second.groups.size(), "cache reuse changed actor population");
    for (std::size_t group = 0; group < first.groups.size(); ++group) {
        const auto& a = first.groups[group];
        const auto& b = second.groups[group];
        require(a.template_key == b.template_key && a.instances.size() == b.instances.size(),
            "cache reuse changed actor groups");
        for (std::size_t actor = 0; actor < a.instances.size(); ++actor)
            require(a.instances[actor].stable_id == b.instances[actor].stable_id &&
                a.instances[actor].position == b.instances[actor].position &&
                a.instances[actor].yaw == b.instances[actor].yaw,
                "cache reuse changed actor pose");
    }
    std::cout << "large scene actors=" << first.actor_count << " cold_candidate_ms="
        << cold.candidate_ms << " warm_candidate_ms=" << warm.candidate_ms
        << " warm_separation_ms=" << warm.separation_ms << " warm_geometry_ms="
        << warm.geometry_ms << " resident_routes=" << warm.resident_routes << '\n';
}
}
void bounded_baked_camera_activity() {
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (std::uint64_t cluster=0;cluster<3;++cluster) {
        const double x=cluster==0?0.0:cluster==1?600.0:4000.0;
        const auto a=100U+cluster*2U,b=a+1U,segment=200U+cluster;
        require(roads.add_node({a,{x,0},{}}) && roads.add_node({b,{x+60.0,0},{}}),"baked budget nodes");
        require(roads.add_segment({segment,a,b,transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay,224.0,1.0,{}}),"baked budget segment");
        statistics.push_back({segment,1U,62.0,0.0,62.0,.62,0.0,.62});
    }
    // A long shallow guard rectangle used to bake every distant actor as a
    // detailed body. Keep near, middle and beyond-horizon origins independent.
    const graphics::RoadRenderBounds bounds{-100,-100,5000,100};
    graphics::RoadActivityConfig config;
    config.camera_lod_reference_valid=true;
    config.camera_lod_x=30;config.camera_lod_z=0;
    config.maximum_route_legs=1;
    config.boundary_fade_distance=0;config.origin_query_margin=0;
    graphics::RoadActivityMetrics full_metrics,near_metrics,budget_metrics;
    const auto full=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config,&full_metrics);
    require(full_metrics.instance_lod_counts[0]>0U && full_metrics.instance_lod_counts[2]>0U,
        "baked camera path must retain detailed near actors and simplify distant actors");
    require(full_metrics.baked_distance_culled_actor_count>0U,
        "baked shallow view retained actors beyond the individual visibility horizon");
    const auto near=graphics::build_representative_road_activity(roads,
        std::span<const transport::RoadSegmentTrafficStats>(statistics.data(),1U),0,
        nullptr,&bounds,config,&near_metrics);
    const auto bytes=[](const graphics::RoadRenderMesh& mesh) {
        return mesh.vertices.size()*sizeof(graphics::RoadRenderVertex)+
            mesh.indices.size()*sizeof(std::uint32_t)+mesh.structural_values.size();
    };
    require(!near.vertices.empty() && bytes(full)>bytes(near),"baked budget fixture lacks competing actors");
    config.maximum_baked_geometry_bytes=bytes(near);
    const auto bounded=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config,&budget_metrics);
    require(bytes(bounded)<=config.maximum_baked_geometry_bytes &&
        budget_metrics.baked_budget_rejected_actor_count>0U,"baked actor byte budget was not enforced");
    equal(near,bounded);
    require(near_metrics.actor_identity_signature==budget_metrics.actor_identity_signature,
        "distant actor pressure replaced or reordered near actors");
    const auto repeat=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config);
    equal(bounded,repeat);
    for (const auto index:bounded.indices) require(index<bounded.vertices.size(),"bounded actor index overflow");
}

int main() {
    try {
        japanese_left_hand_vehicle_lanes();
        japanese_vehicle_silhouettes();
        bounded_baked_camera_activity();
        terrain_sampling_parity(terrain::terrain_generator_blueprint_version);
        terrain_sampling_parity(terrain::terrain_generator_hachiyo_version);
        large_scene_cache_reuse();
        transport::RoadNetworkSource source;
        require(source.add_node({61U, {0.0, 0.0}, {}}), "node");
        require(source.add_node({62U, {60.0, 0.0}, {}}), "node");
        require(source.add_node({63U, {60.0, 60.0}, {}}), "node");
        require(source.add_segment({71U, 61U, 62U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        require(source.add_segment({72U, 62U, 63U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        auto& page = terrain.ensure_resident({0, 0});
        std::fill(page.heights.begin(), page.heights.end(), 3.0F);
        page.edited = true;
        graphics::RoadRenderBounds bounds{-20, -20, 80, 80};
        graphics::RoadActivityConfig config;
        config.boundary_fade_distance = 0;
        config.origin_query_margin = 0;
        std::vector statistics{transport::RoadSegmentTrafficStats{
            71U, 1U, 62.0, 0.0, 62.0, 0.62, 0.0, 0.62}};
        const auto reference = [&](std::uint64_t tick) {
            return graphics::build_representative_road_activity(source, statistics,
                static_cast<double>(tick) * 0.05, &terrain, &bounds, config);
        };
        {
            auto lod_config = config;
            lod_config.compact_instances = true;
            lod_config.minimum_pedestrians_per_origin = 3;
            std::array<bool,3> seen_lods{};
            for (const double extent : {200.0,400.0,1000.0}) {
                const graphics::RoadRenderBounds lod_bounds{-20,-20,extent,extent};
                graphics::RoadActorInstanceScene scene;
                static_cast<void>(graphics::build_representative_road_activity(source, statistics, 0,
                    &terrain, &lod_bounds, lod_config, nullptr, nullptr, &scene));
                for (const auto& group : scene.groups) {
                    require(group.geometry != nullptr, "compact actor template missing geometry");
                    const auto lod = group.template_key / graphics::road_actor_templates_per_lod;
                    if (lod == 0U) continue;
                    seen_lods[lod] = true;
                    require_closed_actor(*group.geometry);
                    require(group.geometry->indices.size()/3U <= (lod == 1U ? 650U : 260U),
                        "compact actor LOD exceeded solid geometry budget");
                }
            }
            require(seen_lods[1] && seen_lods[2], "solid LOD regression did not exercise both levels");
            const graphics::RoadRenderBounds shallow_bounds{-20,-20,1000,1000};
            auto shallow_config=lod_config;
            shallow_config.camera_lod_reference_valid=true;
            shallow_config.camera_lod_x=30.0;
            shallow_config.camera_lod_z=30.0;
            graphics::RoadActorInstanceScene near_camera;
            static_cast<void>(graphics::build_representative_road_activity(source,statistics,0,
                &terrain,&shallow_bounds,shallow_config,nullptr,nullptr,&near_camera));
            require(near_camera.actor_count>0U &&
                std::all_of(near_camera.groups.begin(),near_camera.groups.end(),
                    [](const auto& group){return group.template_key/graphics::road_actor_templates_per_lod==0U;}),
                "shallow perspective guard bounds demoted nearby actor templates");
        }
        graphics::AsyncRoadActivity worker;
        require(worker.prepare(source, terrain, bounds, config), "initial scene");
        for (const auto tick : {0U, 31U, 97U}) {
            require(!worker.prepare(source, terrain, bounds, config), "unchanged scene invalidated");
            worker.request(statistics, tick);
            auto result = drain(worker);
            require(result && result->tick == tick, "result missing");
            equal(result->mesh, reference(tick));
            require(result->activity.vehicle_count > 0, "empty actor output");
        }
        require(worker.metrics().scene_snapshots == 1, "unchanged scene copied repeatedly");
        require(worker.metrics().actor_completed == 3 && worker.metrics().max_published_vehicles > 0,
            "actor publication accounting");

        // The main loop polls before submitting its current simulation tick.
        // Do not immediately launch the previous queued tick on completion.
        graphics::AsyncRoadActivity refreshed_worker;
        refreshed_worker.prepare(source, terrain, bounds, config);
        refreshed_worker.request(statistics, 200);
        refreshed_worker.request(statistics, 201);
        const auto refresh_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        std::optional<graphics::RoadActivityResult> refreshed_first;
        while (!(refreshed_first = refreshed_worker.poll())) {
            require(std::chrono::steady_clock::now() < refresh_deadline,
                "queued refresh test timed out");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        require(refreshed_first->tick == 200 && refreshed_worker.metrics().running == 0 &&
            refreshed_worker.metrics().queued == 1 && refreshed_worker.needs_request(),
            "completion launched stale queued input before caller could refresh");
        refreshed_worker.request(statistics, 203);
        auto refreshed_latest = drain(refreshed_worker);
        require(refreshed_latest && refreshed_latest->tick == 203 &&
            refreshed_worker.metrics().submitted == 2 && refreshed_worker.metrics().coalesced == 1,
            "current frame tick did not replace pending input");

        // A ready pose must survive small camera/fade changes. Previously
        // prepare() incremented epoch every frame and discarded ALL poses.
        graphics::AsyncRoadActivity camera_worker;
        camera_worker.prepare(source, terrain, bounds, config);
        for (unsigned tick=0; tick<12; ++tick) {
            camera_worker.request(statistics,tick);
            auto moving_bounds=bounds; moving_bounds.minimum_x+=tick*.01;
            auto moving_config=config;
            moving_config.individual_visibility=1.0-tick*.001;
            moving_config.boundary_fade_distance=tick*.001;
            moving_config.origin_query_margin=tick*.01;
            moving_config.camera_lod_eye_height=100.0+tick*.5;
            camera_worker.prepare(source,terrain,moving_bounds,moving_config);
            require(drain(camera_worker).has_value(), "camera motion starved publication");
        }
        require(camera_worker.metrics().completed==12 && camera_worker.metrics().scene_snapshots==1,
            "camera motion copied world or lost output");
        camera_worker.request(statistics,12);
        camera_worker.prepare(source,terrain,{10000,10000,10100,10100},config);
        require(!drain(camera_worker) && camera_worker.metrics().view_discarded==1,
            "disjoint teleport published old view");

        // A statistics refresh at the same presentation timestamp may change
        // speed, but it must not recompute distance as time*new_speed.  That
        // used to jump every representative backwards or forwards at once.
        graphics::AsyncRoadActivity motion_worker;
        require(motion_worker.prepare(source, terrain, bounds, config),
            "motion worker initial scene");
        motion_worker.request(statistics, 100);
        auto before_speed_change = drain(motion_worker);
        require(before_speed_change.has_value(), "baseline motion result missing");
        auto congested = statistics;
        congested.front().combined_vc = 0.63;
        motion_worker.request(congested, 100);
        auto paused_speed_change = drain(motion_worker);
        require(paused_speed_change.has_value(), "paused speed refresh missing");
        equal(paused_speed_change->mesh, before_speed_change->mesh);
        motion_worker.request(congested, 101);
        auto advanced_after_speed_change = drain(motion_worker);
        require(advanced_after_speed_change.has_value(), "updated-speed motion result missing");
        require(!advanced_after_speed_change->mesh.vertices.empty() &&
            advanced_after_speed_change->mesh.vertices.size() ==
                paused_speed_change->mesh.vertices.size(),
            "motion comparison mesh structure changed");
        require(std::memcmp(advanced_after_speed_change->mesh.vertices.data(),
            paused_speed_change->mesh.vertices.data(),
            advanced_after_speed_change->mesh.vertices.size() *
                sizeof(graphics::RoadRenderVertex)) != 0,
            "motion did not advance after timestamp increased");

        // An out-of-order async result must not replace a newer published pose.
        const auto discarded_before_rewind = motion_worker.metrics().discarded;
        motion_worker.request(congested, 99);
        require(!drain(motion_worker), "older timestamp rewound published motion");
        require(motion_worker.metrics().published_tick == 101 &&
            motion_worker.metrics().discarded == discarded_before_rewind + 1,
            "older timestamp publication accounting");

        // Publication ordering belongs to one world. Loading/replacing the
        // scene commonly restarts simulation ticks at zero.
        graphics::AsyncRoadActivity reset_worker;
        require(reset_worker.prepare(source, terrain, bounds, config),
            "reset worker initial scene");
        reset_worker.request(statistics, 500);
        require(drain(reset_worker).has_value(), "high-tick baseline missing");
        auto reset_source = source;
        require(reset_source.update_segment_profile(71,
            transport::RoadProfile::Arterial), "reset scene mutation");
        require(reset_worker.prepare(reset_source, terrain, bounds, config),
            "replacement scene not detected");
        reset_worker.request(statistics, 0);
        auto reset_result = drain(reset_worker);
        require(reset_result && reset_result->tick == 0 &&
            reset_worker.metrics().published_tick == 0,
            "new-world tick reset rejected");

        // Source mutation cannot leak into an already-owned job. Then prepare
        // rejects the old epoch, including same-ID source replacement.
        const auto old_reference = reference(120);
        worker.request(statistics, 120);
        require(source.update_segment_profile(71, transport::RoadProfile::Arterial), "edit");
        auto isolated = drain(worker);
        require(isolated.has_value(), "owned snapshot result");
        equal(isolated->mesh, old_reference);
        require(worker.prepare(source, terrain, bounds, config), "edit did not invalidate");
        worker.request(statistics, 121);
        auto replacement = source;
        source = replacement;
        require(worker.prepare(source, terrain, bounds, config), "same-ID replacement");
        const auto rejected_before = worker.metrics().discarded;
        worker.request(statistics, 122);
        worker.request(statistics, 123);
        auto latest = drain(worker);
        require(latest && latest->tick == 123, "latest request not retained");
        require(worker.metrics().discarded == rejected_before + 1 && worker.metrics().coalesced > 0,
            "stale result or queue coalescing");
        equal(latest->mesh, reference(123));

        // Terrain snapshots include edits, not mutable resident page pointers.
        worker.request(statistics, 130);
        std::fill(page.heights.begin(), page.heights.end(), 9.0F);
        ++page.version;
        require(worker.prepare(source, terrain, bounds, config), "terrain edit did not invalidate");
        worker.request(statistics, 131);
        auto edited = drain(worker);
        require(edited && edited->tick == 131, "terrain result");
        equal(edited->mesh, reference(131));

        worker.request(statistics, 140);
        bounds.maximum_x = 40;
        require(!worker.prepare(source, terrain, bounds, config), "view recopied scene");
        config.maximum_vehicles = 1;
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 141);
        auto view = drain(worker);
        require(view && view->tick == 141, "view result");
        const auto interpolation_candidates_before = worker.metrics().interpolation_candidates;
        const auto interpolation_eligible_before = worker.metrics().interpolation_eligible;
        worker.request(statistics, 142);
        auto next_view = drain(worker);
        require(next_view && next_view->interpolation_seconds >= 1.0 / 240.0 &&
            next_view->interpolation_seconds <= 0.25,
            "publication timestamp did not bound interpolation duration");
        require(worker.metrics().interpolation_candidates == interpolation_candidates_before + 1U &&
            worker.metrics().interpolation_eligible == interpolation_eligible_before + 1U,
            "stable actor publication was not interpolation eligible");
        config.compact_instances = true;
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 143);
        auto compact_first = drain(worker);
        require(compact_first && compact_first->instances.actor_count > 0U &&
            compact_first->instances.groups.size() <= graphics::road_actor_template_count,
            "compact actor templates were not produced");
        require(compact_first->activity.instance_lod_counts[0] +
            compact_first->activity.instance_lod_counts[1] +
            compact_first->activity.instance_lod_counts[2] ==
            compact_first->instances.actor_count,
            "compact actor LOD metrics lost actors");
        for (const auto& group : compact_first->instances.groups)
            for (const auto& actor : group.instances)
                require(actor.previous_position == actor.position,
                    "new compact actor did not snap to its current transform");
        // Hold simulation time fixed so this tiny one-vehicle fixture uses
        // the same wheel/gait template bin on both publications.
        worker.request(statistics, 143);
        auto compact_next = drain(worker);
        require(compact_next && compact_next->instances.actor_count > 0U,
            "compact actor follow-up was not published");
        std::size_t reused_templates = 0U;
        for (const auto& first_group : compact_first->instances.groups) {
            const auto next_group = std::find_if(compact_next->instances.groups.begin(),
                compact_next->instances.groups.end(), [&](const auto& candidate) {
                    return candidate.template_key == first_group.template_key;
                });
            if (next_group == compact_next->instances.groups.end()) continue;
            require(first_group.geometry && next_group->geometry &&
                first_group.geometry.get() == next_group->geometry.get(),
                "cached compact actor template was deep-copied");
            ++reused_templates;
        }
        require(reused_templates > 0U, "compact actor template reuse was not exercised");
        const auto retained_template = compact_first->instances.groups.front().geometry;
        equal(view->mesh, reference(141));

        worker.request(statistics, 150);
        worker.invalidate();
        require(!drain(worker), "invalidated world result published");
        require(retained_template && !retained_template->vertices.empty(),
            "in-flight compact template did not survive worker invalidation");
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "worker did not recover after invalidate");
        worker.request(statistics, 151);
        std::this_thread::sleep_for(std::chrono::milliseconds{275});
        require(!drain(worker) && worker.needs_request() && worker.metrics().expired > 0,
            "expired pose published or paused retry lost");
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "same-tick expired request did not recover");
        // Destruction during pending work joins safely without borrowing source.
        { graphics::AsyncRoadActivity closing;
          closing.prepare(source, terrain, bounds, config);
          closing.request(statistics, 200);
          closing.request(statistics, 201);
          closing.shutdown();
          closing.shutdown(); }
        graphics::RoadRenderMesh pose_a, pose_b;
        pose_a.vertices.resize(2); pose_b.vertices.resize(2);
        pose_a.indices = pose_b.indices = {0,1,0};
        pose_a.structural_values = pose_b.structural_values = {50,50};
        require(graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "matching actor topology did not interpolate");
        require(graphics::road_activity_topology_hash(pose_a) ==
            graphics::road_activity_topology_hash(pose_b), "matching topology hash");
        pose_b.indices[1] = 0;
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor topology interpolated");
        require(graphics::road_activity_topology_hash(pose_a) !=
            graphics::road_activity_topology_hash(pose_b), "index topology hash collision");
        const std::array<std::uint64_t, 2> identities_a{11U, 22U};
        const std::array<std::uint64_t, 2> identities_b{11U, 33U};
        const std::array<std::uint64_t, 2> identities_reordered{22U, 11U};
        require(graphics::road_activity_actor_identity_signature(identities_a) !=
            graphics::road_activity_actor_identity_signature(identities_b),
            "same-topology actor replacement retained identity signature");
        require(graphics::road_activity_actor_identity_signature(identities_a) !=
            graphics::road_activity_actor_identity_signature(identities_reordered),
            "actor ordering lost from identity signature");
        require(graphics::road_actor_instance_lod(50.0, true) == 0U &&
            graphics::road_actor_instance_lod(50.01, true) == 1U &&
            graphics::road_actor_instance_lod(140.01, true) == 2U &&
            graphics::road_actor_instance_lod(100.0, false) == 0U &&
            graphics::road_actor_instance_lod(100.01, false) == 1U &&
            graphics::road_actor_instance_lod(300.01, false) == 2U,
            "compact actor distance LOD thresholds changed");
        // A shallow camera sees near-edge actors far from the asymmetric
        // guard-bounds centre. The actual camera ground position must keep
        // those actors on the detailed shared template.
        require(graphics::road_actor_instance_lod_near_camera(280.0, 24.0, false)==0U &&
            graphics::road_actor_instance_lod_near_camera(280.0, 24.0, true)==0U &&
            graphics::road_actor_instance_lod_near_camera(280.0, 320.0, false)==1U &&
            graphics::road_actor_instance_lod_near_camera(80.0, 320.0, false)==0U,
            "shallow camera demoted a nearby actor or steep camera lost detail");
        require(graphics::road_actor_instance_template_is_vehicle(0U) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_vehicle_templates_per_lod-1U) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod-1U) &&
            graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod) &&
            graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod-1U) &&
            !graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(graphics::road_actor_template_count),
            "vehicle template classification lost a distance LOD tier");
        pose_b.indices = pose_a.indices; pose_b.structural_values[0] = 51;
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor semantics interpolated");
        pose_b = pose_a; pose_b.vertices.pop_back();
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor vertex layout interpolated");
        std::cout << "Async road activity ownership, equivalence, epochs and bounds passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
