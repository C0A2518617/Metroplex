#include "engine/graphics/utility_facility_render.h"
#include "engine/assets/asset_builder.h"
#include "engine/graphics/asset_preview.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <string_view>

namespace {

bool require(bool condition, std::string_view message) {
    if (!condition) std::cerr << "utility facility render test failed: "
        << message << '\n';
    return condition;
}

bool equal_mesh(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t i = 0U; i < left.vertices.size(); ++i) {
        const auto& a = left.vertices[i];
        const auto& b = right.vertices[i];
        for (std::size_t c = 0U; c < 3U; ++c)
            if (a.position[c] != b.position[c]) return false;
        for (std::size_t c = 0U; c < 4U; ++c)
            if (a.color[c] != b.color[c]) return false;
        for (std::size_t c = 0U; c < 2U; ++c)
            if (a.road_coordinates[c] != b.road_coordinates[c]) return false;
        if (a.road_profile != b.road_profile || a.road_flags != b.road_flags ||
            a.asset_material != b.asset_material) return false;
    }
    return true;
}

std::uint64_t mesh_hash(const metroplex::graphics::RoadRenderMesh& mesh) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint32_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    for (const auto& vertex : mesh.vertices) {
        for (const auto value : vertex.position)
            mix(static_cast<std::uint32_t>(std::lround(value * 1000.0F)));
        mix(vertex.road_flags);
    }
    for (const auto index : mesh.indices) mix(index);
    return hash;
}

bool bounds_ok(const metroplex::graphics::RoadRenderMesh& mesh,
    double x, double z, double rotation, double width, double depth) {
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    double min_x = 1.0e9, max_x = -1.0e9;
    double min_z = 1.0e9, max_z = -1.0e9;
    for (const auto& vertex : mesh.vertices) {
        const double dx = static_cast<double>(vertex.position[0]) - x;
        const double dz = static_cast<double>(vertex.position[2]) - z;
        const double local_x = dx * c + dz * s;
        const double local_z = -dx * s + dz * c;
        min_x = std::min(min_x, local_x);
        max_x = std::max(max_x, local_x);
        min_z = std::min(min_z, local_z);
        max_z = std::max(max_z, local_z);
    }
    const bool inside = min_x >= -width * 0.5 - 0.20 &&
        max_x <= width * 0.5 + 0.20 &&
        min_z >= -depth * 0.5 - 0.20 && max_z <= depth * 0.5 + 0.20;
    if (!inside) {
        std::cerr << "facility bounds x=[" << min_x << ',' << max_x
            << "] z=[" << min_z << ',' << max_z << "] footprint="
            << width << 'x' << depth << '\n';
    }
    return inside;
}

void install_planar_slope(metroplex::terrain::TerrainHeightfield& terrain,
    double slope_x, double slope_z, double offset) {
    auto& page = terrain.ensure_resident({0, 0});
    for (std::uint32_t zi = 0U; zi < page.resolution; ++zi) {
        for (std::uint32_t xi = 0U; xi < page.resolution; ++xi) {
            const double world_x = static_cast<double>(xi) * page.sample_spacing;
            const double world_z = static_cast<double>(zi) * page.sample_spacing;
            page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] =
                static_cast<float>(offset + slope_x * world_x + slope_z * world_z);
        }
    }
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

void set_lattice_height(metroplex::terrain::TerrainHeightfield& terrain,
    double world_x, double world_z, float height) {
    const auto coord = terrain.page_coord(world_x, world_z);
    auto& page = terrain.ensure_resident(coord);
    const double extent = static_cast<double>(page.resolution - 1U) *
        page.sample_spacing;
    const double origin_x = static_cast<double>(coord.x) * extent;
    const double origin_z = static_cast<double>(coord.z) * extent;
    const auto xi = static_cast<std::uint32_t>(std::llround(
        (world_x - origin_x) / page.sample_spacing));
    const auto zi = static_cast<std::uint32_t>(std::llround(
        (world_z - origin_z) / page.sample_spacing));
    if (xi >= page.resolution || zi >= page.resolution) return;
    page.heights[static_cast<std::size_t>(zi) * page.resolution + xi] = height;
    page.edited = true;
    page.dirty = true;
    ++page.version;
}

std::pair<double, double> terrain_extrema(
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    const auto x_steps = static_cast<std::uint32_t>(std::ceil(width * 4.0));
    const auto z_steps = static_cast<std::uint32_t>(std::ceil(depth * 4.0));
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();
    for (std::uint32_t zi = 0U; zi <= z_steps; ++zi) {
        const double local_z = -depth * 0.5 + depth *
            static_cast<double>(zi) / static_cast<double>(z_steps);
        for (std::uint32_t xi = 0U; xi <= x_steps; ++xi) {
            const double local_x = -width * 0.5 + width *
                static_cast<double>(xi) / static_cast<double>(x_steps);
            const double world_x = x + local_x * c - local_z * s;
            const double world_z = z + local_x * s + local_z * c;
            const double height = terrain.sample_render_height(world_x, world_z);
            minimum = std::min(minimum, height);
            maximum = std::max(maximum, height);
        }
    }
    return {minimum, maximum};
}

bool slope_grounding_ok(const metroplex::graphics::RoadRenderMesh& mesh,
    const metroplex::terrain::TerrainHeightfield& terrain,
    double x, double z, double rotation, double width, double depth) {
    if (mesh.vertices.size() < 24U) return false;
    const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
        terrain, x, z, rotation, width, depth);
    double foundation_minimum = std::numeric_limits<double>::infinity();
    double foundation_maximum = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0U; index < 24U; ++index) {
        foundation_minimum = std::min(foundation_minimum,
            static_cast<double>(mesh.vertices[index].position[1]));
        foundation_maximum = std::max(foundation_maximum,
            static_cast<double>(mesh.vertices[index].position[1]));
    }
    if (foundation_minimum > terrain_minimum + 1.0e-4 ||
        foundation_maximum + 1.0e-4 < terrain_maximum) return false;
    for (std::size_t index = 24U; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        const double terrain_y = terrain.sample_render_height(
            vertex.position[0], vertex.position[2]);
        if (static_cast<double>(vertex.position[1]) + 1.0e-4 < terrain_y)
            return false;
    }
    return true;
}

bool same_positions(const metroplex::graphics::RoadRenderMesh& left,
    const metroplex::graphics::RoadRenderMesh& right) {
    if (left.indices != right.indices || left.vertices.size() != right.vertices.size())
        return false;
    for (std::size_t index = 0U; index < left.vertices.size(); ++index) {
        for (std::size_t component = 0U; component < 3U; ++component) {
            if (left.vertices[index].position[component] !=
                right.vertices[index].position[component]) return false;
        }
    }
    return true;
}

} // namespace

int main() {
    using metroplex::graphics::build_utility_facility_mesh;
    using metroplex::graphics::build_utility_facility_preview_mesh;
    using metroplex::graphics::utility_facility_render_dimensions;
    using Kind = metroplex::ui::UtilityFacilityKind;

    const auto packaged_assets = std::filesystem::current_path() / "bin" / "assets";
    metroplex::graphics::RoadRenderMesh solar_model;
    metroplex::graphics::RoadRenderMesh wind_model;
    metroplex::graphics::RoadRenderMesh large_wind_model;
    const auto load_model = [&](std::string_view slug,
        metroplex::graphics::RoadRenderMesh& model) {
        metroplex::assets::AssetDocument document;
        std::string error;
        return require(metroplex::assets::load_document(packaged_assets / "projects" /
                    "utilities" / (std::string(slug) + ".massetproj"), document, &error),
                "authored utility project did not load") &&
            require(metroplex::graphics::build_asset_preview_mesh(packaged_assets,
                    document, model, &error),
                "authored utility project did not compile");
    };
    if (!load_model("mega_solar", solar_model) ||
        !load_model("wind_turbine", wind_model) ||
        !load_model("large_wind_turbine", large_wind_model)) return 1;
    const auto authored_model = [&](Kind kind)
        -> const metroplex::graphics::RoadRenderMesh* {
        switch (kind) {
        case Kind::MegaSolar: return &solar_model;
        case Kind::WindTurbine: return &wind_model;
        case Kind::LargeWindTurbine: return &large_wind_model;
        default: return nullptr;
        }
    };

    constexpr std::array kinds{Kind::WaterPlant, Kind::SewagePlant,
        Kind::OilPowerPlant, Kind::Landfill, Kind::WasteIncinerator,
        Kind::PocketPark, Kind::StationPlaza, Kind::MegaSolar,
        Kind::WindTurbine, Kind::LargeWindTurbine};
    constexpr std::array<std::pair<double, double>, 10U> expected_dimensions{{
        std::pair{26.0,24.0}, std::pair{48.0,44.0}, std::pair{40.0,34.0},
        std::pair{48.0,40.0}, std::pair{40.0,34.0}, std::pair{18.0,18.0},
        std::pair{24.0,16.0}, std::pair{64.0,52.0}, std::pair{24.0,70.0},
        std::pair{72.0,70.0}}};
    std::set<std::uint64_t> visual_hashes;
    std::array<std::size_t, kinds.size()> vertex_counts{};
    std::array<double, kinds.size()> heights{};
    constexpr double x = 125.0;
    constexpr double z = -80.0;
    constexpr double rotation = 0.37;

    for (std::size_t i = 0U; i < kinds.size(); ++i) {
        const auto kind = kinds[i];
        const auto [width, depth] = utility_facility_render_dimensions(kind);
        if (!require(width == expected_dimensions[i].first &&
                depth == expected_dimensions[i].second,
                "facility footprint changed from the placement contract")) return 1;
        const auto mesh = build_utility_facility_mesh(kind, x, z, rotation,
            nullptr, false, true, authored_model(kind));
        if (!require(!mesh.vertices.empty() && !mesh.indices.empty(),
                "facility produced empty geometry") ||
            !require(mesh.indices.size() % 3U == 0U,
                "facility is not a triangle list") ||
            !require(mesh.vertices.size() <= ((kind == Kind::MegaSolar ||
                        kind == Kind::LargeWindTurbine) ? 6'000U : 4'000U) &&
                    mesh.indices.size() <= 12'000U,
                "facility exceeded the bounded low-poly budget") ||
            !require(bounds_ok(mesh, x, z, rotation, width, depth),
                "facility escaped its authoritative footprint")) return 1;
        std::set<std::uint32_t> textures;
        std::size_t authored = 0U;
        double max_y = -1.0e9;
        for (const auto& vertex : mesh.vertices) {
            for (const auto value : vertex.position)
                if (!require(std::isfinite(value), "non-finite facility position")) return 1;
            if ((vertex.road_flags & 0x80000000U) != 0U) {
                ++authored;
                textures.insert((vertex.road_flags >> 24U) & 0x7fU);
            }
            max_y = std::max(max_y, static_cast<double>(vertex.position[1]));
        }
        if (!require(authored * 100U / mesh.vertices.size() >= 95U,
                "facility is not primarily authored-material geometry") ||
            !require(textures.size() >= 3U,
                "facility material vocabulary collapsed") ||
            !require(mesh_hash(mesh) != 0U && visual_hashes.insert(mesh_hash(mesh)).second,
                "facility silhouette is not distinct or deterministic")) return 1;
        vertex_counts[i] = mesh.vertices.size();
        heights[i] = max_y;

        const auto repeated = build_utility_facility_mesh(kind, x, z, rotation,
            nullptr, false, true, authored_model(kind));
        if (!require(equal_mesh(mesh, repeated),
                "facility mesh is not deterministic")) return 1;
        const auto preview = build_utility_facility_preview_mesh(
            kind, x, z, rotation, nullptr, true, authored_model(kind));
        if (!require(preview.indices == mesh.indices &&
                preview.vertices.size() == mesh.vertices.size(),
                "preview topology differs from committed facility") ||
            !require(equal_mesh(preview, build_utility_facility_preview_mesh(
                kind, x, z, rotation, nullptr, true, authored_model(kind))),
                "preview mesh is not deterministic")) return 1;
        for (std::size_t vertex = 0U; vertex < mesh.vertices.size(); ++vertex) {
            if (!require(preview.vertices[vertex].position[0] == mesh.vertices[vertex].position[0] &&
                    preview.vertices[vertex].position[1] == mesh.vertices[vertex].position[1] &&
                    preview.vertices[vertex].position[2] == mesh.vertices[vertex].position[2],
                    "preview changed the facility pose") ||
                !require(std::abs(preview.vertices[vertex].color[3] - 0.48F) < 1.0e-6F,
                    "valid preview transparency is incorrect") ||
                !require(preview.vertices[vertex].road_flags == mesh.vertices[vertex].road_flags,
                    "preview dropped authored material flags")) return 1;
        }
        const auto invalid = build_utility_facility_preview_mesh(
            kind, x, z, rotation, nullptr, false, authored_model(kind));
        if (!require(invalid.vertices.size() == mesh.vertices.size() &&
                invalid.indices == mesh.indices,
                "invalid preview changed topology") ||
            !require(std::abs(invalid.vertices.front().color[3] - 0.58F) < 1.0e-6F &&
                invalid.vertices.front().color[0] >= 0.92F &&
                invalid.vertices.front().color[1] < preview.vertices.front().color[1],
                "invalid preview warning tint is incorrect")) return 1;
    }

    const auto landfill=build_utility_facility_mesh(Kind::Landfill,0,0,0);
    bool active_surface=false, lower_well=false, drain=false;
    for (const auto& v:landfill.vertices) {
        const auto texture=(v.road_flags>>24U)&0x7fU;
        active_surface |= texture==42U && v.position[1]>2.0F;
        lower_well |= texture==30U && std::abs(v.position[1]-2.06F)<.001F;
        drain |= std::abs(v.position[0]-3.49F)<.001F && v.position[1]>.22F;
        if (!require(!(texture==30U && v.position[2]>19.7F &&
                std::abs(v.position[0]-8.0F)<3.5F),
                "landfill perimeter blocks the truck gate")) return 1;
    }
    if (!require(active_surface && lower_well && drain,
            "landfill working surface, grounded wells or drainage missing")) return 1;

    // Broad silhouette guardrails: water towers and stacks must read taller
    // than treatment/landfill yards, while the treatment plant remains a
    // substantial low-rise process campus.
    if (!require(heights[0] > 18.0 && heights[2] > 20.0 &&
            heights[1] > heights[3] && heights[1] < 12.0 && heights[3] < 5.0,
            "utility silhouettes lost their expected height hierarchy")) return 1;

    // Exercise the full 48 x 44 m case on a legal rotated slope.  The former
    // centre-only placement put the uphill side through the yard/buildings and
    // left the downhill side floating by nearly a metre.
    metroplex::terrain::TerrainConfig slope_config{};
    slope_config.resolution = 129U;
    slope_config.sample_spacing = 1.0;
    slope_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    slope_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield slope_terrain(slope_config);
    install_planar_slope(slope_terrain, 0.025, 0.018, -1.0);
    constexpr double slope_x = 64.0;
    constexpr double slope_z = 64.0;
    constexpr double slope_rotation = 0.61;
    for (std::size_t index = 0U; index < kinds.size(); ++index) {
        const auto kind = kinds[index];
        const auto [width, depth] = utility_facility_render_dimensions(kind);
        const auto [terrain_minimum, terrain_maximum] = terrain_extrema(
            slope_terrain, slope_x, slope_z, slope_rotation, width, depth);
        const double centre_height = slope_terrain.sample_render_height(
            slope_x, slope_z);
        const auto grounded = build_utility_facility_mesh(kind, slope_x,
            slope_z, slope_rotation, &slope_terrain, false, true,
            authored_model(kind));
        if (!require(terrain_maximum - centre_height > 0.15,
                "slope fixture no longer exercises the centre-sample failure") ||
            !require(terrain_maximum - terrain_minimum < 2.5,
                "slope fixture exceeds the legal facility placement relief") ||
            !require(slope_grounding_ok(grounded, slope_terrain, slope_x,
                slope_z, slope_rotation, width, depth),
                "utility foundation does not safely cover rotated slope"))
            return 1;
        const auto slope_preview = build_utility_facility_preview_mesh(kind,
            slope_x, slope_z, slope_rotation, &slope_terrain, true,
            authored_model(kind));
        if (!require(same_positions(grounded, slope_preview),
                "utility preview and committed grounding diverged")) return 1;
    }


    // Exercise extrema at exact terrain lattice vertices which are not points
    // on the facility's rotated sampling lattice.  The former implementation
    // saw only about 29% of this peak and left it visibly through the yard.
    metroplex::terrain::TerrainConfig isolated_config{};
    isolated_config.resolution = 257U;
    isolated_config.sample_spacing = 0.5;
    isolated_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    isolated_config.amplitude = 0.0;
    metroplex::terrain::TerrainHeightfield isolated_terrain(isolated_config);
    constexpr float peak_height = 2.4F;
    constexpr float pit_height = -2.3F;
    set_lattice_height(isolated_terrain, 68.5, 65.0, peak_height);
    set_lattice_height(isolated_terrain, 59.5, 63.0, pit_height);
    for (const auto kind : kinds) {
        const auto isolated = build_utility_facility_mesh(kind, slope_x,
            slope_z, slope_rotation, &isolated_terrain, false, true,
            authored_model(kind));
        if (!require(isolated.vertices.size() >= 24U,
                "isolated-extrema utility lost its foundation")) return 1;
        double foundation_minimum = std::numeric_limits<double>::infinity();
        double foundation_maximum = -std::numeric_limits<double>::infinity();
        for (std::size_t vertex = 0U; vertex < 24U; ++vertex) {
            foundation_minimum = std::min(foundation_minimum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
            foundation_maximum = std::max(foundation_maximum,
                static_cast<double>(isolated.vertices[vertex].position[1]));
        }
        if (!require(foundation_maximum >=
                static_cast<double>(peak_height) + 0.04 - 1.0e-4,
                "utility facility missed an interior terrain spike") ||
            !require(foundation_minimum <=
                static_cast<double>(pit_height) - 0.08 + 1.0e-4,
                "utility facility missed an interior terrain pit")) return 1;
    }

    metroplex::terrain::TerrainConfig flat_config{};
    flat_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    flat_config.amplitude = 0.0;
    flat_config.sample_spacing = 0.5;
    metroplex::terrain::TerrainHeightfield flat_terrain(flat_config);
    if (!require(equal_mesh(build_utility_facility_mesh(kinds.front(), x, z,
                rotation),
            build_utility_facility_mesh(kinds.front(), x, z, rotation,
                &flat_terrain)),
            "flat terrain changed the established utility facility mesh")) return 1;

    std::cout << "utility facility render vertices=";
    for (const auto count : vertex_counts) std::cout << count << ' ';
    std::cout << "\n";
    return 0;
}
