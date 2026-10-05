#include "engine/graphics/rail_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

using namespace metroplex;

namespace {
constexpr double tolerance = .002;
// The public rear stairs have been replaced by one paid hall exit. Keep the
// old openings in the contract explicitly: both must now have real enclosure.
constexpr double former_access_begin = 4.75;
constexpr double former_access_end = 7.55;
constexpr double paid_exit_begin = -3.60;
constexpr double paid_exit_end = -1.40;
constexpr std::uint32_t boundary_marker = graphics::rail_station_boundary_marker;
std::string context;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(context + ": " + message);
}

terrain::TerrainHeightfield flat_terrain() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    config.amplitude = 0.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(24.0, 16.0, 8U);
    return terrain;
}

void restore(rail::RailNetwork& network, const rail::RailPersistentState& state) {
    std::string error;
    require(network.restore_persistent_state(state, &error), "restore failed: " + error);
}

using Point = std::array<double, 3>;

Point local(const graphics::RoadRenderVertex& vertex,
    const rail::RailStation& station, double heading) {
    const double dx = vertex.position[0] - station.x;
    const double dz = vertex.position[2] - station.z;
    return {dx * std::cos(heading) + dz * std::sin(heading),
        double(vertex.position[1]) - station.elevation,
        -dx * std::sin(heading) + dz * std::cos(heading)};
}

struct Bounds {
    Point low{1e9, 1e9, 1e9};
    Point high{-1e9, -1e9, -1e9};
    void add(const Point& point) {
        for (std::size_t axis = 0; axis < 3U; ++axis) {
            low[axis] = std::min(low[axis], point[axis]);
            high[axis] = std::max(high[axis], point[axis]);
        }
    }
    double span(std::size_t axis) const { return high[axis] - low[axis]; }
    bool overlaps(std::size_t axis, double first, double last) const {
        return high[axis] > first + tolerance && low[axis] < last - tolerance;
    }
};

struct Counts {
    std::size_t vertices = 0U;
    std::size_t indices = 0U;
    std::size_t grounded_posts = 0U;
    std::array<std::size_t, 2> rising_wires{};
    std::array<std::size_t, 2> falling_wires{};
    std::array<std::size_t, 2> rear_faces{};
    std::array<std::size_t, 2> end_faces{};
    std::size_t wall_vertices = 0U;
    Bounds wall;
};

// Thin diagonal triangles are real open mesh wires. A broad opaque panel,
// horizontal rail, or vertical post cannot satisfy both the span and the
// altitude checks, even though its triangulation contains diagonal edges.
int diagonal_wire(const std::array<Point, 3>& points) {
    const auto subtract = [](const Point& a, const Point& b) {
        return Point{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    };
    const auto squared = [](const Point& p) {
        return p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
    };
    Point longest{};
    double longest_squared = 0.0;
    for (unsigned i = 0; i < 3U; ++i) {
        const auto edge = subtract(points[(i + 1U) % 3U], points[i]);
        if (squared(edge) > longest_squared) {
            longest = edge;
            longest_squared = squared(edge);
        }
    }
    const auto a = subtract(points[1], points[0]);
    const auto b = subtract(points[2], points[0]);
    const Point cross{a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    if (longest_squared <= 0.0) return 0;
    const double altitude = std::sqrt(squared(cross) / longest_squared);
    const double horizontal = std::abs(longest[0]) >= std::abs(longest[2]) ?
        longest[0] : longest[2];
    if (std::abs(horizontal) < .12 || std::abs(longest[1]) < .12 ||
        altitude > .035 || altitude < .00001) return 0;
    return horizontal * longest[1] > 0.0 ? 1 : -1;
}

Counts check_geometry(const graphics::RoadRenderMesh& mesh,
    const rail::RailStation& station, double heading, graphics::CorridorRenderLod lod) {
    require(!mesh.vertices.empty(), "empty station mesh");
    require(mesh.structural_values.size() == mesh.vertices.size(), "semantic count mismatch");
    require(mesh.indices.size() % 3U == 0U, "incomplete triangle");
    for (const auto index : mesh.indices)
        require(index < mesh.vertices.size(), "out-of-range mesh index");

    const bool local_side_platform = station.layout == rail::RailStationLayout::LocalThreeCar &&
        !rail::rail_station_has_civic_concourse(station);
    const auto spec = rail::rail_station_layout_spec(station.layout);
    const auto site = rail::rail_station_site_layout(station, heading);
    const double deck = graphics::rail_station_boarding_surface_height(station.layout);
    const double half_width = rail::rail_station_platform_half_width(station.layout);
    const double half_length = spec.platform_length * .5;
    const double hall_side = (station.id & 1U) ? 1.0 : -1.0;
    const double hall_lateral = -(site.hall.center_x - station.x) * std::sin(heading) +
        (site.hall.center_z - station.z) * std::cos(heading);
    const double hall_inner = std::abs(hall_lateral) - site.hall.depth * .5;
    const double rear_edge = std::abs(rail::rail_station_platform_offset(station.layout, 0U)) + half_width;
    Counts counts;
    std::vector<Point> points(mesh.vertices.size());
    std::vector<std::size_t> parents(mesh.vertices.size());
    std::iota(parents.begin(), parents.end(), 0U);
    const auto root = [&parents](std::size_t index) {
        while (parents[index] != index) {
            parents[index] = parents[parents[index]];
            index = parents[index];
        }
        return index;
    };
    constexpr auto unrelated_markers = graphics::rail_station_equipment_marker |
        graphics::rail_station_sign_structure_marker | graphics::rail_station_access_marker |
        graphics::rail_station_platform_furniture_marker | graphics::rail_station_boarding_deck_marker;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& vertex = mesh.vertices[i];
        if (!(vertex.asset_material & boundary_marker)) continue;
        ++counts.vertices;
        require(mesh.structural_values[i] == graphics::rail_station_visual_code,
            "boundary marker escaped station semantics");
        require(!(vertex.asset_material & unrelated_markers),
            "boundary consumed another station feature's marker/budget");
        for (const auto value : vertex.position) require(std::isfinite(value), "nonfinite boundary position");
        for (const auto value : vertex.color) require(std::isfinite(value), "nonfinite boundary color");
        require(rail::rail_station_site_contains_point(site, vertex.position[0], vertex.position[2], tolerance),
            "boundary escaped the topology-owned reservation");
        points[i] = local(vertex, station, heading);
        const auto& p = points[i];
        const auto surface = (vertex.road_flags >> graphics::road_render_surface_shift) & 255U;
        const bool hall_contact_vertex = local_side_platform &&
            surface == graphics::rail_station_concrete_surface &&
            std::abs(p[0]) <= site.hall.width * .5 + tolerance &&
            p[2] * hall_side >= rear_edge - .20 - tolerance;
        if (hall_contact_vertex) {
            ++counts.wall_vertices;
            counts.wall.add(p);
            require(p[2] * hall_side >= rear_edge - .20 - tolerance &&
                p[2] * hall_side <= hall_inner + .10 + tolerance,
                "solid boundary wall is not in the real hall/platform contact strip");
            require(std::abs(p[0]) <= site.hall.width * .5 + tolerance,
                "hall contact wall extends beyond the building");
            require(p[1] >= -.05 - tolerance, "wall foundation extends below its supported datum");
        } else {
            // Wire, frames, and their feet must stay on the slab, including
            // both terminal returns. The hall-contact masonry is the sole
            // deliberately supported extension outside the platform itself.
            const unsigned platform = p[2] < 0.0 ? 0U : 1U;
            const double offset = rail::rail_station_platform_offset(station.layout, platform);
            require(std::abs(p[0]) <= half_length + tolerance &&
                std::abs(p[2] - offset) <= half_width + tolerance,
                "fence or post extends beyond the supporting platform slab");
            require(p[1] >= deck - tolerance, "fence base is below the 1.24 m boarding deck");
        }
        if (!local_side_platform) {
            // CentralTenCar is two island platforms. Zero boundary geometry
            // is safe; a future end guard is permitted only at the terminals.
            require(std::abs(p[0]) >= half_length - .40 - tolerance,
                "island platform gained a longitudinal boarding-edge barrier");
        }
    }

    for (std::size_t t = 0; t < mesh.indices.size(); t += 3U) {
        const std::array indices{mesh.indices[t], mesh.indices[t + 1U], mesh.indices[t + 2U]};
        unsigned marked = 0U;
        for (const auto index : indices) marked += (mesh.vertices[index].asset_material & boundary_marker) != 0U;
        if(local_side_platform && mesh.structural_values[indices[0]]==graphics::rail_station_visual_code &&
            (mesh.vertices[indices[0]].asset_material & graphics::rail_station_platform_furniture_marker)) {
            Bounds furniture;
            for(const auto index:indices)furniture.add(local(mesh.vertices[index],station,heading));
            if(furniture.overlaps(0U,paid_exit_begin,paid_exit_end) &&
                furniture.overlaps(1U,deck+.02,deck+2.20)) {
                for(unsigned platform=0;platform<spec.platforms;++platform) {
                    const double offset=rail::rail_station_platform_offset(station.layout,platform);
                    const double side=offset<0?-1.:1.;
                    if(side!=hall_side)continue;
                    const double a=offset+side*.60,b=offset+side*half_width;
                    require(!furniture.overlaps(2U,std::min(a,b),std::max(a,b)),
                        "station furniture/sign panel blocks the paid hall exit");
                }
            }
        }
        if (marked == 0U) continue;
        require(marked == 3U, "triangle mixes boundary and unrelated geometry");
        counts.indices += 3U;
        parents[root(indices[1])] = root(indices[0]);
        parents[root(indices[2])] = root(indices[0]);
        const std::array triangle{points[indices[0]], points[indices[1]], points[indices[2]]};
        Bounds bounds;
        for (const auto& point : triangle) bounds.add(point);
        // Vertex-only checks miss a fence stretching straight over an open
        // route, or a triangle spanning a train envelope between platforms.
        if (bounds.overlaps(0U, -half_length, half_length) && bounds.overlaps(1U, .23, 5.08)) {
            for (unsigned track = 0U; track < spec.tracks; ++track) {
                const double track_center = rail::rail_station_track_offset(station.layout, track);
                require(!bounds.overlaps(2U, track_center - 1.499, track_center + 1.499),
                    "boundary triangle intersects the train envelope");
            }
        }
        if (local_side_platform && bounds.overlaps(1U, deck + .02, deck + 2.20)) {
            const double portal_v0 = hall_side * (rear_edge - .20);
            const double portal_v1 = hall_side * (hall_inner + .10);
            if (bounds.overlaps(2U, std::min(portal_v0, portal_v1),
                    std::max(portal_v0, portal_v1)))
                require(!bounds.overlaps(0U, paid_exit_begin, paid_exit_end),
                    "boundary blocks the sole paid hall-to-platform portal");
        }
        for (unsigned platform = 0U; platform < spec.platforms; ++platform) {
            const double offset = rail::rail_station_platform_offset(station.layout, platform);
            if (bounds.overlaps(0U, -half_length + .40, half_length - .40) &&
                bounds.overlaps(1U, deck, deck + 2.10)) {
                require(!bounds.overlaps(2U, offset - .60, offset + .60),
                    "boundary narrows the 1.20 m central pedestrian aisle");
                if (local_side_platform) {
                    const double side = offset < 0.0 ? -1.0 : 1.0;
                    for (const auto& point : triangle)
                        require((point[2] - offset) * side >= .60 - tolerance ||
                            std::abs(point[2] - offset) > half_width + tolerance,
                            "local track-facing boarding edge has a longitudinal barrier");
                }
            }
            // The tactile paving ends 0.40 m before each slab end. Terminal
            // returns may cross its lateral coordinate only beyond that end.
            const double tactile_offset = std::max(.45, half_width - .45);
            if (bounds.overlaps(0U, -half_length + .40, half_length - .40) &&
                bounds.overlaps(1U, deck - .01, deck + 1.45)) {
                for (const double side : {-1.0, 1.0}) {
                    const double band = offset + side * tactile_offset;
                    require(!bounds.overlaps(2U, band - .15, band + .15),
                        "fence/post intersects tactile paving clearance");
                }
            }
        }
        const unsigned side_index = (bounds.low[2] + bounds.high[2]) < 0.0 ? 0U : 1U;
        if (bounds.span(0U) > .50 && bounds.span(2U) < .15 && bounds.low[1] >= deck - tolerance)
            ++counts.rear_faces[side_index];
        if (bounds.span(2U) > .50 && bounds.span(0U) < .15 &&
            std::abs(bounds.low[0]) > half_length - .40)
            ++counts.end_faces[bounds.low[0] < 0.0 ? 0U : 1U];
        const int slope = diagonal_wire(triangle);
        if (slope > 0) ++counts.rising_wires[side_index];
        if (slope < 0) ++counts.falling_wires[side_index];
    }

    // Mesh connectivity identifies complete individual prism posts, rather
    // than accepting one grounded vertex elsewhere in a floating enclosure.
    std::map<std::size_t, Bounds> components;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
        if (mesh.vertices[i].asset_material & boundary_marker) components[root(i)].add(points[i]);
    std::array<std::vector<std::array<double, 2>>, 2> rear_top_rails;
    for (const auto& [index, bounds] : components) {
        (void)index;
        // The continuous top rail is physical at every LOD. Checking its
        // union catches a remaining unpaid opening without mistaking sparse
        // diamond wires or isolated fence posts for a complete closure.
        const unsigned platform = bounds.low[2] + bounds.high[2] < 0.0 ? 0U : 1U;
        const double rear = rail::rail_station_platform_offset(station.layout, platform) +
            (platform == 0U ? -1.0 : 1.0) * (half_width - .06);
        if (bounds.span(0U) > .15 && bounds.span(2U) < .15 &&
            std::abs((bounds.low[2] + bounds.high[2]) * .5 - rear) < tolerance &&
            bounds.low[1] >= deck + 1.75 - tolerance && bounds.high[1] <= deck + 1.83 + tolerance)
            rear_top_rails[platform].push_back({bounds.low[0], bounds.high[0]});
        if (bounds.span(0U) < .25 && bounds.span(2U) < .25 && bounds.span(1U) > .50) {
            if (bounds.span(0U)<.05 && bounds.span(2U)<.05 && bounds.low[1]>deck+.10) {
                // Thin gate/bench infill is welded to lower and upper rails;
                // it is not a primary post requiring its own deck footplate.
                bool lower_supported=false,upper_supported=false;
                for (const auto& [support_index,support] : components) {
                    (void)support_index;
                    if (support.span(1U)>.20 || std::max(support.span(0U),support.span(2U))<.50) continue;
                    const bool covered=support.low[0]<=bounds.low[0]+tolerance &&
                        support.high[0]>=bounds.high[0]-tolerance &&
                        support.low[2]<=bounds.low[2]+tolerance &&
                        support.high[2]>=bounds.high[2]-tolerance;
                    if (!covered) continue;
                    lower_supported|=support.low[1]<=bounds.low[1]+tolerance &&
                        support.high[1]>=bounds.low[1]-tolerance;
                    upper_supported|=support.low[1]<=bounds.high[1]+tolerance &&
                        support.high[1]>=bounds.high[1]-tolerance;
                }
                require(lower_supported && upper_supported,
                    "thin fence infill lacks physical lower/upper rail attachment");
                continue;
            }
            bool grounded = std::abs(bounds.low[1] - deck) <= tolerance;
            // A separate, bolted footplate is a legitimate support even
            // though it has its own indices. It must itself touch the deck
            // and fully support the shaft's horizontal cross-section.
            for (const auto& [support_index, support] : components) {
                (void)support_index;
                if (std::abs(support.low[1] - deck) > tolerance ||
                    std::abs(support.high[1] - bounds.low[1]) > tolerance) continue;
                grounded |= support.low[0] <= bounds.low[0] + tolerance &&
                    support.high[0] >= bounds.high[0] - tolerance &&
                    support.low[2] <= bounds.low[2] + tolerance &&
                    support.high[2] >= bounds.high[2] - tolerance;
            }
            require(grounded, "individual fence post lacks a deck-grounded footplate");
            ++counts.grounded_posts;
        }
    }
    const std::size_t vertex_budget = lod == graphics::CorridorRenderLod::Near ? 12'000U :
        lod == graphics::CorridorRenderLod::Medium ? 6'000U : 2'000U;
    require(counts.vertices <= vertex_budget && counts.indices <= vertex_budget * 6U,
        "boundary exceeds its bounded LOD geometry budget");
    if (local_side_platform) {
        require(counts.vertices > 0U && counts.indices > 0U, "local platform boundary is missing");
        require(counts.grounded_posts >= 8U, "grounded rear/end fence posts are missing");
        require(counts.rear_faces[0] > 0U && counts.rear_faces[1] > 0U,
            "rear fence missing on one side platform");
        require(counts.end_faces[0] > 0U && counts.end_faces[1] > 0U,
            "terminal fence return is missing");
        require(counts.wall_vertices > 0U, "hall-adjoining supported wall is missing");
        require(counts.wall.low[1] <= tolerance && counts.wall.high[1] >= deck + 1.50,
            "hall wall lacks a grounded foundation or full-height enclosure");
        require(counts.wall.low[0] <= -site.hall.width * .5 + tolerance &&
            counts.wall.high[0] >= site.hall.width * .5 - tolerance,
            "paid hall boundary is missing its enclosure on either side of the portal");
        for (auto& spans : rear_top_rails) {
            std::sort(spans.begin(), spans.end());
            double enclosed_until = former_access_begin;
            for (const auto& span : spans) {
                if (span[0] > enclosed_until + tolerance) break;
                enclosed_until = std::max(enclosed_until, span[1]);
            }
            require(enclosed_until >= former_access_end - tolerance,
                "former public rear opening still bypasses the hall ticket gates");
        }
        const double wall_inner = hall_side > 0.0 ? counts.wall.low[2] : -counts.wall.high[2];
        const double wall_outer = hall_side > 0.0 ? counts.wall.high[2] : -counts.wall.low[2];
        require(wall_inner <= rear_edge + tolerance && wall_outer >= hall_inner - tolerance,
            "wall does not physically join the platform to the actual hall face");
        if (lod != graphics::CorridorRenderLod::Far) {
            const std::size_t minimum_wires = lod == graphics::CorridorRenderLod::Near ? 32U : 4U;
            for (unsigned side = 0U; side < 2U; ++side)
                require(counts.rising_wires[side] >= minimum_wires && counts.falling_wires[side] >= minimum_wires,
                    "open crossed wire mesh is missing or replaced by an opaque panel");
        }
    }
    return counts;
}

std::vector<std::array<float, 3>> boundary_positions(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::array<float, 3>> positions;
    for (const auto& vertex : mesh.vertices)
        if (vertex.asset_material & boundary_marker)
            positions.push_back({vertex.position[0], vertex.position[1], vertex.position[2]});
    return positions;
}

void geometry_cases(const terrain::TerrainHeightfield& terrain) {
    for (const auto layout : {rail::RailStationLayout::LocalThreeCar, rail::RailStationLayout::CentralTenCar}) {
        for (const double heading : {0.0, .63, std::numbers::pi * .5}) {
            for (const auto id : {1U, 2U}) {
                rail::RailNetwork network;
                auto state = network.capture_persistent_state();
                state.next_station_id = id;
                restore(network, state);
                require(network.add_station(24.0, 16.0, "Plain", terrain, 2U,
                    rail::RailElevationMode::Surface, {}, layout, heading) == id, "station creation failed");
                const double effective_heading = network.station_heading_radians(id);
                std::array<Counts, 3> counts{};
                std::size_t lod_index = 0U;
                for (const auto lod : {graphics::CorridorRenderLod::Near,
                        graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
                    context = "layout=" + std::to_string(static_cast<int>(layout)) +
                        " heading=" + std::to_string(heading) + " id=" + std::to_string(id) +
                        " lod=" + std::to_string(static_cast<int>(lod));
                    const auto hash = network.state_hash();
                    const auto mesh = graphics::build_rail_mesh(network, 0.0, &terrain, nullptr, nullptr, lod);
                    counts[lod_index++] = check_geometry(mesh, network.stations().front(), effective_heading, lod);
                    const auto repeated = graphics::build_rail_mesh(network, 86'401.25, &terrain, nullptr, nullptr, lod);
                    require(boundary_positions(mesh) == boundary_positions(repeated), "visual time moved static boundary");
                    require(hash == network.state_hash(), "rendering mutated the rail network");
                    state = network.capture_persistent_state();
                    state.stations.front().name = "Renamed Central";
                    restore(network, state);
                    const auto renamed = graphics::build_rail_mesh(network, 0.0, &terrain, nullptr, nullptr, lod);
                    require(boundary_positions(mesh) == boundary_positions(renamed), "station rename changed its enclosure");
                    state.stations.front().name = "Plain";
                    restore(network, state);
                }
                if (layout == rail::RailStationLayout::LocalThreeCar)
                    require(counts[0].vertices > counts[1].vertices && counts[1].vertices > counts[2].vertices,
                        "Near/Medium/Far boundary detail is not reduced monotonically");
                std::cout << "layout=" << static_cast<int>(layout) << " heading=" << heading << " id=" << id
                    << " boundary vertices near/medium/far=" << counts[0].vertices << '/'
                    << counts[1].vertices << '/' << counts[2].vertices << '\n';
            }
        }
    }
}

void exclusion_cases(const terrain::TerrainHeightfield& terrain) {
    struct Case {
        rail::RailStationLayout layout;
        bool civic;
        bool bound;
        rail::RailElevationMode mode;
        const char* name;
    };
    const std::array cases{
        Case{rail::RailStationLayout::LocalThreeCar, true, false,
            rail::RailElevationMode::Surface, "civic Local"},
        Case{rail::RailStationLayout::LegacyCompact, false, false,
            rail::RailElevationMode::Surface, "Legacy"},
        Case{rail::RailStationLayout::CorridorThreeCar, false, false,
            rail::RailElevationMode::Surface, "Corridor"},
        Case{rail::RailStationLayout::LocalThreeCar, false, true,
            rail::RailElevationMode::Surface, "authored bound Local"},
        Case{rail::RailStationLayout::LocalThreeCar, false, false,
            rail::RailElevationMode::Underground, "underground Local"}};
    for (const auto& test : cases) {
        context = test.name;
        rail::RailNetwork network;
        rail::StationDocumentRevision document{};
        if (test.bound) {
            document.kind = rail::StationDocumentKind::SurfaceSidePlatform;
            document.recipe_revision = rail::rail_surface_side_platform_recipe_revision;
            document.source_asset = {assets::make_test_asset_uuid(42U), 1U};
            document.layout_hash = 1U;
        }
        require(network.add_station(24.0, 16.0, "Plain", terrain, 2U,
            test.mode, document, test.layout, .63) != 0U, "excluded station creation failed");
        auto state = network.capture_persistent_state();
        state.stations.front().civic_concourse = test.civic;
        restore(network, state);
        for (const auto lod : {graphics::CorridorRenderLod::Near,
                graphics::CorridorRenderLod::Medium, graphics::CorridorRenderLod::Far}) {
            const auto mesh = graphics::build_rail_mesh(network, 0.0, &terrain, nullptr, nullptr, lod);
            require(boundary_positions(mesh).empty(), "excluded station inherited the ordinary Local enclosure");
        }
    }
}
} // namespace

int main() {
    try {
        const auto terrain = flat_terrain();
        geometry_cases(terrain);
        exclusion_cases(terrain);
        std::cout << "Station boundary geometry tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
