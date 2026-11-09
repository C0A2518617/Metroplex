#include "engine/assets/high_office_rebuilds.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/opaque_hedge.h"
#include "engine/assets/urban_building_details.h"
#include "engine/assets/medium_office_rebuilds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using metroplex::building::BuildingEntity;
using metroplex::building::BuildingUse;
using metroplex::building::ParcelRecord;
using metroplex::graphics::ParcelLifeDressingBudget;
using metroplex::graphics::ParcelLifeDressingMetrics;
using metroplex::graphics::ParcelLifePropFamily;
using metroplex::graphics::ParcelLifePropFamilyCount;
using metroplex::graphics::RoadRenderMesh;
using metroplex::graphics::RoadRenderVertex;
using metroplex::graphics::optional_city_prop_material_marker;

constexpr std::uint32_t authored_material_marker = 0x80000000U;

constexpr std::array<std::string_view, ParcelLifePropFamilyCount> family_names{{
    "P01 BlockWall", "P02 MeshFence", "P03 Carport", "P04 Bicycle",
    "P05 Scooter", "P06 Mailbox", "P07 GarbageNet", "P08 VendingMachine",
    "P09 BannerFlag", "P10 SandwichBoard", "P11 TrafficCone",
    "P12 BikeParking", "P13 SmallBin", "P14 Pallet", "P15 Container",
    "P16 Drum", "P17 YardFence", "P18 Bollard", "P19 Planter",
    "P20 BikeRack", "P21 ParkedKei", "P22 ParkedSedan", "P23 ParkedVan",
    "P24 ParkedTruck", "P25 Pedestrian", "P26 Cyclist",
    "P27 ResidentialGravel", "P28 ResidentialDriveway",
    "P29 PavedForecourt", "P30 IndustrialYard", "P31 Tree", "P32 Shrub",
    "P33 AirConditioner",
    "P34 SideCycleCourt",
}};

constexpr std::array<BuildingUse, ParcelLifePropFamilyCount> family_uses{{
    BuildingUse::Residential, BuildingUse::Residential, BuildingUse::Residential,
    BuildingUse::Residential, BuildingUse::Residential, BuildingUse::Residential,
    BuildingUse::Residential, BuildingUse::Commercial, BuildingUse::Commercial,
    BuildingUse::Commercial, BuildingUse::Commercial, BuildingUse::Commercial,
    BuildingUse::Commercial, BuildingUse::Industrial, BuildingUse::Industrial,
    BuildingUse::Industrial, BuildingUse::Industrial, BuildingUse::Office,
    BuildingUse::Office, BuildingUse::Office, BuildingUse::Residential,
    BuildingUse::Office, BuildingUse::Commercial, BuildingUse::Industrial,
    BuildingUse::Commercial, BuildingUse::Commercial, BuildingUse::Residential,
    BuildingUse::Residential, BuildingUse::Commercial, BuildingUse::Industrial,
    BuildingUse::Residential, BuildingUse::Residential, BuildingUse::Residential,
    BuildingUse::Commercial,
}};

// Minimum real geometry per logical instance. These thresholds deliberately
// reject the previous one-box/one-stick fallbacks while allowing a tree's two
// crown variants and grouped rows such as bollards to remain deterministic.
constexpr std::array<std::size_t, ParcelLifePropFamilyCount> minimum_vertices{{
    120U, 152U, 56U, 92U, 76U, 48U, 3500U, 1000U, 160U, 350U, 62U,
    350U, 40U, 64U, 96U, 72U, 200U, 44U, 500U, 88U, 2500U, 2500U,
    2500U, 2500U, 1000U, 1000U, 28U, 28U, 28U, 36U, 52U, 1200U, 1300U, 300U,
}};

ParcelRecord parcel_for(BuildingUse use, double rotation = 0.21) {
    ParcelRecord parcel{};
    parcel.id = 18U;
    parcel.area = 720.0;
    parcel.road_access = 0.85;
    parcel.land_use = use;
    parcel.footprint.center_x = 12.0;
    parcel.footprint.center_z = -6.0;
    parcel.footprint.width = 18.0;
    parcel.footprint.depth = 22.0;
    parcel.footprint.rotation = rotation;
    return parcel;
}

BuildingEntity building_for(BuildingUse use) {
    BuildingEntity building{};
    building.id = 22U;
    building.land_use = use;
    building.development_level = metroplex::building::DevelopmentDensity::Medium;
    building.floor_count = 3U;
    building.lifecycle = metroplex::building::BuildingLifecycleState::Active;
    switch (use) {
    case BuildingUse::Residential:
        building.residential_capacity = building.residential_occupancy = 80.0;
        break;
    case BuildingUse::Commercial:
        building.commercial_capacity = building.commercial_occupancy = 80.0;
        break;
    case BuildingUse::Industrial:
        building.industrial_capacity = building.industrial_occupancy = 80.0;
        break;
    case BuildingUse::Office:
        building.office_capacity = building.office_occupancy = 80.0;
        break;
    case BuildingUse::Mixed:
        building.residential_capacity = building.residential_occupancy = 40.0;
        building.commercial_capacity = building.commercial_occupancy = 40.0;
        break;
    }
    return building;
}

struct LocalBounds {
    double minimum_x = std::numeric_limits<double>::infinity();
    double minimum_y = std::numeric_limits<double>::infinity();
    double minimum_z = std::numeric_limits<double>::infinity();
    double maximum_x = -std::numeric_limits<double>::infinity();
    double maximum_y = -std::numeric_limits<double>::infinity();
    double maximum_z = -std::numeric_limits<double>::infinity();
};

std::array<double, 2U> local_xz(const RoadRenderVertex& vertex,
    const ParcelRecord& parcel) {
    const double dx = static_cast<double>(vertex.position[0]) -
        parcel.footprint.center_x;
    const double dz = static_cast<double>(vertex.position[2]) -
        parcel.footprint.center_z;
    const double c = std::cos(parcel.footprint.rotation);
    const double s = std::sin(parcel.footprint.rotation);
    return {dx * c + dz * s, -dx * s + dz * c};
}

LocalBounds local_bounds(const RoadRenderMesh& mesh, const ParcelRecord& parcel) {
    LocalBounds bounds{};
    for (const auto& vertex : mesh.vertices) {
        const auto local = local_xz(vertex, parcel);
        bounds.minimum_x = std::min(bounds.minimum_x, local[0]);
        bounds.maximum_x = std::max(bounds.maximum_x, local[0]);
        bounds.minimum_y = std::min(bounds.minimum_y,
            static_cast<double>(vertex.position[1]));
        bounds.maximum_y = std::max(bounds.maximum_y,
            static_cast<double>(vertex.position[1]));
        bounds.minimum_z = std::min(bounds.minimum_z, local[1]);
        bounds.maximum_z = std::max(bounds.maximum_z, local[1]);
    }
    return bounds;
}

bool metrics_match_mesh(const ParcelLifeDressingMetrics& metrics,
    const RoadRenderMesh& mesh) {
    return metrics.vertices == mesh.vertices.size() &&
        metrics.indices == mesh.indices.size() &&
        metrics.props == std::accumulate(metrics.family_counts.begin(),
            metrics.family_counts.end(), std::size_t{0U}) &&
        metrics.vertices == std::accumulate(metrics.family_vertices.begin(),
            metrics.family_vertices.end(), std::size_t{0U}) &&
        metrics.indices == std::accumulate(metrics.family_indices.begin(),
            metrics.family_indices.end(), std::size_t{0U});
}

bool validate_mesh(const RoadRenderMesh& mesh, const ParcelRecord& parcel,
    float ground_y) {
    if (mesh.vertices.size() != mesh.structural_values.size() ||
        mesh.indices.size() % 3U != 0U) return false;
    for (const auto index : mesh.indices)
        if (index >= mesh.vertices.size()) return false;
    for (std::size_t vertex_index=0; vertex_index<mesh.vertices.size(); ++vertex_index) {
        const auto& vertex=mesh.vertices[vertex_index];
        for (const float component : vertex.position)
            if (!std::isfinite(component)) return false;
        for (const float component : vertex.color)
            if (!std::isfinite(component) || component < 0.0F || component > 1.0F)
                return false;
        for (const float component : vertex.road_coordinates)
            if (!std::isfinite(component)) return false;
        const bool actor=mesh.structural_values[vertex_index]==30U ||
            mesh.structural_values[vertex_index]==50U || mesh.structural_values[vertex_index]==52U;
        if ((!actor && vertex.road_profile != 0U) || vertex.position[1] < ground_y - 0.001F)
            return false;

        const bool ground_surface =
            (vertex.asset_material &
                metroplex::graphics::parcel_life_ground_material_marker) != 0U;
        if (actor) {
            // Production actors carry packed smooth normals, not road profile IDs.
            const bool smooth=(vertex.road_flags & (1U<<15U))!=0U;
            if ((smooth && vertex.road_profile==0U) || (!smooth && vertex.road_profile!=0U))
                return false;
        } else if (ground_surface) {
            if ((vertex.road_flags & authored_material_marker) == 0U ||
                (vertex.asset_material &
                    metroplex::graphics::parcel_life_ground_patch_uv_marker) == 0U ||
                (vertex.asset_material &
                    metroplex::graphics::parcel_life_ground_texture_mask) == 0U ||
                vertex.road_coordinates[0] < 0.0F ||
                vertex.road_coordinates[0] > 1.0F ||
                vertex.road_coordinates[1] < 0.0F ||
                vertex.road_coordinates[1] > 1.0F) return false;
        } else if ((vertex.asset_material & 0x0c000000U) == 0x0c000000U) {
            // The colour and shadow passes share the same masked leaf cards.
            if (vertex.road_flags != 0U ||
                std::abs(vertex.road_coordinates[0]) != 1.0F ||
                std::abs(vertex.road_coordinates[1]) != 1.0F) return false;
        } else if ((vertex.asset_material != 0U && vertex.asset_material != optional_city_prop_material_marker) ||
            (vertex.road_flags & authored_material_marker) == 0U) {
            return false;
        }

        const auto local = local_xz(vertex, parcel);
        if (local[0] < -parcel.footprint.width * 0.5 - 0.02 ||
            local[0] > parcel.footprint.width * 0.5 + 0.02 ||
            local[1] < -parcel.footprint.depth * 0.5 - 0.02 ||
            local[1] > parcel.footprint.depth * 0.5 + 0.02) return false;
    }
    return true;
}

bool meshes_equal(const RoadRenderMesh& first, const RoadRenderMesh& second) {
    if (first.indices != second.indices ||
        first.structural_values != second.structural_values ||
        first.vertices.size() != second.vertices.size()) return false;
    for (std::size_t i = 0U; i < first.vertices.size(); ++i) {
        const auto& a = first.vertices[i];
        const auto& b = second.vertices[i];
        for (std::size_t component = 0U; component < 3U; ++component)
            if (a.position[component] != b.position[component]) return false;
        for (std::size_t component = 0U; component < 4U; ++component)
            if (a.color[component] != b.color[component]) return false;
        for (std::size_t component = 0U; component < 2U; ++component)
            if (a.road_coordinates[component] != b.road_coordinates[component])
                return false;
        if (a.road_profile != b.road_profile || a.road_flags != b.road_flags ||
            a.asset_material != b.asset_material) return false;
    }
    return true;
}

bool rotation_preserves_local_geometry(const RoadRenderMesh& first,
    const ParcelRecord& first_parcel, const RoadRenderMesh& second,
    const ParcelRecord& second_parcel) {
    if (first.vertices.size() != second.vertices.size() ||
        first.indices != second.indices) return false;
    const auto local_leaf_normal=[](std::uint32_t material,double rotation) {
        const double x=((material>>16U)&31U)*2.0/31.0-1.0;
        const double z=((material>>21U)&31U)*2.0/31.0-1.0;
        const double y=1-std::abs(x)-std::abs(z);
        const double length=std::sqrt(x*x+y*y+z*z);
        return std::array<double,3>{(x*std::cos(rotation)+z*std::sin(rotation))/length,
            y/length,(-x*std::sin(rotation)+z*std::cos(rotation))/length};
    };
    for (std::size_t i = 0U; i < first.vertices.size(); ++i) {
        const auto a = local_xz(first.vertices[i], first_parcel);
        const auto b = local_xz(second.vertices[i], second_parcel);
        if (std::abs(a[0] - b[0]) > 0.00002 ||
            std::abs(a[1] - b[1]) > 0.00002 ||
            std::abs(first.vertices[i].position[1] -
                second.vertices[i].position[1]) > 0.00002F ||
            first.vertices[i].road_flags != second.vertices[i].road_flags ||
            (first.vertices[i].asset_material &
                ((first.vertices[i].asset_material&0x0c000000U)==0x0c000000U ? ~0x03ff0000U : ~0U)) !=
            (second.vertices[i].asset_material &
                ((second.vertices[i].asset_material&0x0c000000U)==0x0c000000U ? ~0x03ff0000U : ~0U)))
            return false;
        if((first.vertices[i].asset_material&0x0c000000U)==0x0c000000U) {
            const auto na=local_leaf_normal(first.vertices[i].asset_material,first_parcel.footprint.rotation);
            const auto nb=local_leaf_normal(second.vertices[i].asset_material,second_parcel.footprint.rotation);
            if(na[0]*nb[0]+na[1]*nb[1]+na[2]*nb[2]<.98) return false;
        }
    }
    return true;
}

std::size_t palette_size(const RoadRenderMesh& mesh) {
    std::set<std::uint32_t> palette;
    for (const auto& vertex : mesh.vertices) {
        const auto channel = [&](std::size_t index) {
            return static_cast<std::uint32_t>(std::lround(
                std::clamp(vertex.color[index], 0.0F, 1.0F) * 255.0F));
        };
        palette.insert(channel(0U) | (channel(1U) << 8U) | (channel(2U) << 16U));
    }
    return palette.size();
}

struct FamilySample {
    RoadRenderMesh mesh;
    ParcelLifeDressingMetrics metrics;
    std::uint64_t seed = 0U;
    BuildingUse use = BuildingUse::Residential;
};

BuildingEntity isolated_building_for(ParcelLifePropFamily family) {
    auto building=building_for(family_uses[static_cast<std::size_t>(family)]);
    // Full-size cars and freight need a parking/loading yard; the normal
    // 55%-covered lot has only 2.075 m of usable side clearance. Match the
    // production isolated specimen's 40% lot, keeping collision gates intact.
    if(family==ParcelLifePropFamily::ParkedSedan || family==ParcelLifePropFamily::ParkedVan ||
        family==ParcelLifePropFamily::ParkedTruck)
        building.floor_area=18.0*22.0*.40*building.floor_count;
    return building;
}

bool find_family_sample(ParcelLifePropFamily family, FamilySample& sample,bool detached=false) {
    const auto family_index = static_cast<std::size_t>(family);
    const auto use = family_uses[family_index];
    const auto parcel = parcel_for(use);
    auto building = isolated_building_for(family);
    if(detached) {building.floor_count=2U;building.development_level=metroplex::building::DevelopmentDensity::Low;}
    ParcelLifeDressingBudget budget{};
    budget.family_filter = family;
    for (std::uint64_t seed = 1U; seed <= 8'192U; ++seed) {
        RoadRenderMesh mesh{};
        const auto metrics = metroplex::graphics::append_parcel_life_dressing(
            mesh, parcel, building, seed, budget);
        if (metrics.family_count(family) == 0U) continue;
        if (family == ParcelLifePropFamily::Tree &&
            metrics.family_vertex_count(family) < 70U) continue;
        sample.mesh = std::move(mesh);
        sample.metrics = metrics;
        sample.seed = seed;
        sample.use = use;
        return true;
    }
    return false;
}

struct ProjectedVertex {
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
};

ProjectedVertex project(const RoadRenderVertex& vertex) {
    const double x = vertex.position[0];
    const double y = vertex.position[1];
    const double z = vertex.position[2];
    // Look from the street/front (negative parcel Z) and above.  The negative
    // ground-plane term makes this a coherent axonometric projection instead
    // of exposing the underside of broad vehicle and yard surfaces.
    return {x - z * 0.68, -y - (x + z) * 0.30, x + z + y * 0.04};
}

std::string color_hex(const RoadRenderVertex& a, const RoadRenderVertex& b,
    const RoadRenderVertex& c) {
    const double ux = static_cast<double>(b.position[0] - a.position[0]);
    const double uy = static_cast<double>(b.position[1] - a.position[1]);
    const double uz = static_cast<double>(b.position[2] - a.position[2]);
    const double vx = static_cast<double>(c.position[0] - a.position[0]);
    const double vy = static_cast<double>(c.position[1] - a.position[1]);
    const double vz = static_cast<double>(c.position[2] - a.position[2]);
    const double nx = uy * vz - uz * vy;
    const double ny = uz * vx - ux * vz;
    const double nz = ux * vy - uy * vx;
    const double normal_length = std::max(0.000001,
        std::sqrt(nx * nx + ny * ny + nz * nz));
    const double shade = 0.66 + 0.26 * std::abs(ny) / normal_length +
        0.08 * std::abs(nx) / normal_length;
    const auto channel = [&](std::size_t index) {
        const double average = (static_cast<double>(a.color[index]) +
            static_cast<double>(b.color[index]) +
            static_cast<double>(c.color[index])) / 3.0;
        return static_cast<unsigned>(std::lround(
            std::clamp(average * shade, 0.0, 1.0) * 255.0));
    };
    std::ostringstream result;
    result << '#' << std::hex << std::setfill('0') << std::setw(2) << channel(0U)
        << std::setw(2) << channel(1U) << std::setw(2) << channel(2U);
    return result.str();
}

std::string_view family_group(std::size_t family) {
    if (family <= 6U) return "RESIDENTIAL EDGE";
    if (family <= 12U) return "COMMERCIAL STREET";
    if (family <= 16U) return "INDUSTRIAL";
    if (family <= 19U) return "OFFICE STREETSCAPE";
    if (family <= 25U) return "MOBILITY + PEOPLE";
    if (family <= 29U) return "GROUND SURFACES";
    return "PLANTING + EQUIPMENT";
}

std::string_view family_accent(std::size_t family) {
    if (family <= 6U) return "#5f9d72";
    if (family <= 12U) return "#df9d45";
    if (family <= 16U) return "#6f8290";
    if (family <= 19U) return "#648bb2";
    if (family <= 25U) return "#d16b63";
    if (family <= 29U) return "#9b8664";
    return "#5d8b69";
}

bool write_gallery(const std::filesystem::path& path,
    const std::array<FamilySample, ParcelLifePropFamilyCount>& samples) {
    if (!path.parent_path().empty()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) return false;
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;

    constexpr double tile_width = 300.0;
    constexpr double tile_height = 244.0;
    constexpr std::size_t columns = 6U;
    constexpr std::size_t rows = 6U;
    constexpr double header_height = 78.0;
    const double canvas_width = tile_width * static_cast<double>(columns);
    const double canvas_height = header_height + tile_height * static_cast<double>(rows);
    output << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << canvas_width
        << "\" height=\"" << canvas_height << "\" viewBox=\"0 0 "
        << canvas_width << ' ' << canvas_height << "\">\n"
        << "<rect width=\"100%\" height=\"100%\" fill=\"#10171d\"/>\n"
        << "<text x=\"28\" y=\"35\" fill=\"#f4f0e7\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"25\" font-weight=\"700\">ParcelLifePropFamily - all 34 production meshes</text>\n"
        << "<text x=\"28\" y=\"60\" fill=\"#9eb0bc\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\">Deterministic seed, real rotation, authored material palette; bbox values are metres. Maximum preview scale is shared.</text>\n";

    struct SvgTriangle {
        std::array<ProjectedVertex, 3U> points{};
        std::string fill;
        double depth = 0.0;
    };

    for (std::size_t family = 0U; family < samples.size(); ++family) {
        const auto& sample = samples[family];
        const auto column = family % columns;
        const auto row = family / columns;
        const double tile_x = static_cast<double>(column) * tile_width;
        const double tile_y = header_height + static_cast<double>(row) * tile_height;
        output << "<g><rect x=\"" << tile_x + 6.0 << "\" y=\"" << tile_y + 6.0
            << "\" width=\"" << tile_width - 12.0 << "\" height=\""
            << tile_height - 12.0 << "\" rx=\"10\" fill=\"#182229\" stroke=\"#2b3b45\"/>\n"
            << "<rect x=\"" << tile_x + 6.0 << "\" y=\"" << tile_y + 6.0
            << "\" width=\"5\" height=\"" << tile_height - 12.0
            << "\" rx=\"2\" fill=\"" << family_accent(family) << "\"/>\n";

        std::vector<ProjectedVertex> projected;
        projected.reserve(sample.mesh.vertices.size());
        double minimum_x = std::numeric_limits<double>::infinity();
        double minimum_y = std::numeric_limits<double>::infinity();
        double maximum_x = -std::numeric_limits<double>::infinity();
        double maximum_y = -std::numeric_limits<double>::infinity();
        for (const auto& vertex : sample.mesh.vertices) {
            const auto p = project(vertex);
            projected.push_back(p);
            minimum_x = std::min(minimum_x, p.x);
            minimum_y = std::min(minimum_y, p.y);
            maximum_x = std::max(maximum_x, p.x);
            maximum_y = std::max(maximum_y, p.y);
        }
        const double range_x = std::max(0.001, maximum_x - minimum_x);
        const double range_y = std::max(0.001, maximum_y - minimum_y);
        const double scale = std::min({52.0, (tile_width - 34.0) / range_x,
            (tile_height - 90.0) / range_y});
        const double model_center_x = tile_x + tile_width * 0.5;
        const double model_center_y = tile_y + 48.0 + (tile_height - 94.0) * 0.5;
        const double projected_center_x = (minimum_x + maximum_x) * 0.5;
        const double projected_center_y = (minimum_y + maximum_y) * 0.5;

        std::vector<SvgTriangle> triangles;
        triangles.reserve(sample.mesh.indices.size() / 3U);
        const bool closed_solid_showcase = family == 14U ||
            (family >= 20U && family <= 23U);
        for (std::size_t index = 0U; index < sample.mesh.indices.size(); index += 3U) {
            const auto& a = sample.mesh.vertices[sample.mesh.indices[index]];
            const auto& b = sample.mesh.vertices[sample.mesh.indices[index + 1U]];
            const auto& c = sample.mesh.vertices[sample.mesh.indices[index + 2U]];
            if (closed_solid_showcase) {
                const double ux = b.position[0] - a.position[0];
                const double uy = b.position[1] - a.position[1];
                const double uz = b.position[2] - a.position[2];
                const double vx = c.position[0] - a.position[0];
                const double vy = c.position[1] - a.position[1];
                const double vz = c.position[2] - a.position[2];
                const double nx = uy * vz - uz * vy;
                const double ny = uz * vx - ux * vz;
                const double nz = ux * vy - uy * vx;
                // Camera-to-model direction for project(): only outward faces
                // aimed toward the camera are needed for these closed meshes.
                if (nx * 0.68 - ny * 0.504 + nz >= -0.000001) continue;
            }
            SvgTriangle triangle{};
            for (std::size_t corner = 0U; corner < 3U; ++corner) {
                triangle.points[corner] = projected[sample.mesh.indices[index + corner]];
                triangle.depth += triangle.points[corner].depth / 3.0;
            }
            triangle.fill = color_hex(a, b, c);
            triangles.push_back(std::move(triangle));
        }
        std::stable_sort(triangles.begin(), triangles.end(),
            [](const SvgTriangle& a, const SvgTriangle& b) {
                // The isometric camera looks from the negative X/Z quadrant;
                // larger X+Z is farther away and must be painted first.
                return a.depth > b.depth;
            });
        output << "<ellipse cx=\"" << model_center_x << "\" cy=\""
            << tile_y + tile_height - 45.0 << "\" rx=\"72\" ry=\"8\" fill=\"#080c0f\" opacity=\"0.40\"/>\n";
        for (const auto& triangle : triangles) {
            output << "<polygon points=\"";
            for (const auto& point : triangle.points)
                output << model_center_x + (point.x - projected_center_x) * scale
                    << ',' << model_center_y + (point.y - projected_center_y) * scale << ' ';
            output << "\" fill=\"" << triangle.fill
                << "\" stroke=\"#091015\" stroke-opacity=\"0.32\" stroke-width=\"0.45\" stroke-linejoin=\"round\"/>\n";
        }

        const auto parcel = parcel_for(sample.use);
        const auto bounds = local_bounds(sample.mesh, parcel);
        output << "<text x=\"" << tile_x + 20.0 << "\" y=\"" << tile_y + 27.0
            << "\" fill=\"#f7f4ec\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"15\" font-weight=\"700\">"
            << family_names[family] << "</text>\n"
            << "<text x=\"" << tile_x + 20.0 << "\" y=\"" << tile_y + 43.0
            << "\" fill=\"" << family_accent(family)
            << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"9.5\" font-weight=\"700\" letter-spacing=\"0.7\">"
            << family_group(family) << "</text>\n"
            << std::fixed << std::setprecision(2)
            << "<text x=\"" << tile_x + 20.0 << "\" y=\"" << tile_y + tile_height - 22.0
            << "\" fill=\"#9eb0bc\" font-family=\"Consolas,monospace\" font-size=\"10\">bbox "
            << bounds.maximum_x - bounds.minimum_x << " x "
            << bounds.maximum_z - bounds.minimum_z << " x "
            << bounds.maximum_y - bounds.minimum_y << " m  |  v"
            << sample.mesh.vertices.size() << " i" << sample.mesh.indices.size()
            << " s" << sample.seed << "</text></g>\n";
    }
    output << "</svg>\n";
    return static_cast<bool>(output);
}

int fail(int code, std::string_view message) {
    std::cerr << "parcel_life_dressing_tests[" << code << "]: " << message << '\n';
    return code;
}

} // namespace

// Release-safe determinism, production-budget, geometry-quality and visual
// evidence coverage for every ParcelLifePropFamily entry in the model catalog.
int main(int argc, char** argv) {
    using namespace metroplex;
    using namespace graphics;

    std::optional<std::filesystem::path> gallery_path;
    for (int argument = 1; argument < argc; ++argument) {
        const std::string_view value{argv[argument]};
        if (value == "--gallery" && argument + 1 < argc) {
            gallery_path = std::filesystem::path{argv[++argument]};
        } else if (value.starts_with("--gallery=")) {
            gallery_path = std::filesystem::path{value.substr(10U)};
        } else {
            return fail(1, "unknown command-line argument");
        }
    }

    const auto parcel = parcel_for(building::BuildingUse::Residential);
    const auto building = building_for(building::BuildingUse::Residential);
    {
        std::array<ParcelRecord,3> corner_sites{};
        corner_sites[0].footprint={-8,-5,8.86,4.04,.306};
        corner_sites[1].footprint={8,-5,8.19,6.04,-.345};
        corner_sites[2].footprint={0,9,9.74,6.02,-.407};
        for(std::size_t i=0;i<corner_sites.size();++i)corner_sites[i].id=i+1;
        parcel_ground::Plan corner_plan;
        corner_plan.corridors={{{-40,-22},{40,-22},2},{{-40,22},{40,22},2},
            {{-22,-40},{-22,40},2},{{22,-40},{22,40},2}};
        corner_plan.prepare(corner_sites);
        std::array<parcel_ground::Polygon,3> properties;
        double covered_area=0;
        for(std::size_t i=0;i<corner_sites.size();++i) {
            properties[i]=corner_plan.property(corner_sites[i],corner_sites);
            covered_area+=parcel_ground::area(properties[i]);
            for(const auto point:parcel_ground::corners(corner_sites[i].footprint))
                if(!parcel_ground::contains(properties[i],point))return fail(85,"property bisector cuts a foundation");
        }
        if(std::abs(covered_area-39.93*39.93)>.01)return fail(86,"three-way property corner leaves terrain gap");
        for(std::size_t i=0;i<properties.size();++i)for(std::size_t j=i+1;j<properties.size();++j)
            if(parcel_ground::area(parcel_ground::intersect(properties[i],properties[j]))>.001)
                return fail(87,"three-way property corner has overlapping ownership");
    }
    {
        std::array<ParcelRecord,1> endpoint_sites{};
        endpoint_sites[0].id=1;endpoint_sites[0].footprint={0,0,6,8,0};
        parcel_ground::Plan endpoint_plan;
        endpoint_plan.corridors={{{-30,10},{30,10},2},{{-30,-10},{30,-10},2},
            {{-10,-30},{-10,30},2},{{10,-30},{10,30},2}};
        endpoint_plan.prepare(endpoint_sites);
        const auto unsplit=endpoint_plan.property(endpoint_sites[0],endpoint_sites);
        endpoint_plan.corridors[0]={{-30,10},{2,10},2};
        endpoint_plan.corridors.push_back({{2,10},{30,10},2});
        endpoint_plan.prepare(endpoint_sites);
        const auto split=endpoint_plan.property(endpoint_sites[0],endpoint_sites);
        std::reverse(endpoint_plan.corridors.begin(),endpoint_plan.corridors.end());
        endpoint_plan.prepare(endpoint_sites);
        const auto reversed=endpoint_plan.property(endpoint_sites[0],endpoint_sites);
        const double expected_area=15.93*15.93;
        if(std::abs(parcel_ground::area(unsplit)-expected_area)>.001 ||
            std::abs(parcel_ground::area(split)-expected_area)>.001 ||
            std::abs(parcel_ground::area(reversed)-expected_area)>.001 ||
            std::abs(parcel_ground::area(parcel_ground::intersect(unsplit,split))-expected_area)>.001)
            return fail(88,"road chord subdivision carved a spurious property triangle");
        endpoint_plan.corridors.push_back({{6,0},{14,0},2});
        endpoint_plan.prepare(endpoint_sites);
        const auto dead_end=endpoint_plan.property(endpoint_sites[0],endpoint_sites);
        if(parcel_ground::area(dead_end)>=expected_area-1.)
            return fail(89,"physical road end cap did not exclude private ground");
        for(const auto point:dead_end)if(point[0]>3.966)
            return fail(90,"private ground crossed physical road end cap");
        for(const auto point:parcel_ground::corners(endpoint_sites[0].footprint))
            if(!parcel_ground::contains(dead_end,point))return fail(91,"road endpoint clipping cut foundation");
    }
    {
        std::array<ParcelRecord,2> sites{};
        sites[0].id=1;sites[0].footprint={0,0,6,8,0};
        sites[1].id=2;sites[1].footprint={12,0,6,8,0};
        parcel_ground::Plan plan;
        plan.corridors={{{-30,10},{30,10},2},{{-30,-12},{30,-12},2},
            {{-8,-30},{-8,30},2},{{20,-30},{20,30},2}};
        plan.prepare(sites);
        const auto first=plan.property(sites[0],sites),second=plan.property(sites[1],sites);
        if(parcel_ground::area(first)<200 || parcel_ground::area(second)<200 ||
            parcel_ground::area(parcel_ground::intersect(first,second))>.001)
            return fail(43,"street-bound property subdivision has a gap or shared ownership");
        for(auto p:first)if(p[0]>6.001 || p[0]<-5.966 || p[1]>7.966 || p[1]<-9.966)
            return fail(43,"property escaped actual road buffer or neighbour bisector");
        const auto bounded=plan.property(sites[0],sites,3.0);
        if(parcel_ground::area(bounded)>=parcel_ground::area(first)-1.)
            return fail(94,"bounded hardscape still covers vacant backland");
        for(auto p:bounded)if(p[0]<-6.001||p[0]>6.001||p[1]<-7.001||p[1]>7.001)
            return fail(95,"bounded hardscape escaped its recorded lot margin");
        for(auto p:parcel_ground::corners(sites[0].footprint))
            if(!parcel_ground::contains(bounded,p))return fail(96,"bounded hardscape cut a foundation");
        auto rotated_sites=sites;
        for(auto& site:rotated_sites)site.footprint.rotation=.61;
        parcel_ground::Plan rotated_plan;rotated_plan.prepare(rotated_sites);
        const auto rotated=rotated_plan.property(rotated_sites[0],rotated_sites,3.0);
        auto rotated_extent=rotated_sites[0].footprint;rotated_extent.width+=6;rotated_extent.depth+=6;
        const auto rotated_boundary=parcel_ground::corners(rotated_extent);
        for(auto p:rotated)if(!parcel_ground::contains(rotated_boundary,p))
            return fail(97,"rotated hardscape cap uses world-axis bounds");
        auto urban_sites=sites;urban_sites[1].footprint.center_x=18;
        parcel_ground::Plan urban_plan;
        urban_plan.corridors={{{-30,10},{40,10},2},{{-30,-12},{40,-12},2},
            {{-8,-30},{-8,30},2},{{27,-30},{27,30},2}};
        urban_plan.prepare(urban_sites);
        auto urban_entity=building_for(BuildingUse::Office);urban_entity.floor_count=6;
        const auto extension=parcel_ground::terrace_property_extension(urban_entity);
        const auto urban_first=urban_plan.property(urban_sites[0],urban_sites,extension);
        const auto urban_second=urban_plan.property(urban_sites[1],urban_sites,extension);
        for(double z:{-3.,0.,3.})
            if(!parcel_ground::contains(urban_first,{9,z})||!parcel_ground::contains(urban_second,{9,z}))
                return fail(103,"adjoining urban forecourts leave an artificial grass sliver");
        if(parcel_ground::area(parcel_ground::intersect(urban_first,urban_second))>.001)
            return fail(104,"adjoining urban forecourts overlap");
        plan.reserve(parcel_ground::corners({-2,-7,4,4,0}));
        plan.corridors.push_back({{3,12},{24,-9},1});
        plan.prepare(sites);
        const auto clipped=plan.property(sites[0],sites);
        if(parcel_ground::area(parcel_ground::intersect(clipped,
            parcel_ground::corners({-2,-7,4,4,0})))>.001)
            return fail(43,"private ground overlaps public court");
        auto site=sites[0];site.land_use=BuildingUse::Residential;site.road_access=1;site.area=48;
        auto entity=building_for(BuildingUse::Residential);
        ParcelLifeDressingContext context;context.building_occupancy=site.footprint;
        context.ground_boundary=clipped;context.entrance_local=std::array<float,2>{-1.4F,4.2F};
        ParcelLifeDressingBudget access;access.family_filter=ParcelLifePropFamily::ResidentialDriveway;
        bool generated=false;
        for(std::uint64_t seed=1;seed<16&&!generated;++seed) {
            RoadRenderMesh mesh;
            const auto metric=append_parcel_life_dressing(mesh,site,entity,seed,access,0,context);
            if(metric.props==0)continue;
            double max_z=-1e30;
            for(const auto& v:mesh.vertices)if(v.asset_material&parcel_life_ground_material_marker) {
                if(!parcel_ground::contains(clipped,{v.position[0],v.position[2]}))
                    return fail(43,"clipped functional surface escaped property polygon");
                max_z=std::max(max_z,static_cast<double>(v.position[2]));
            }
            if(max_z<7 || metric.vertices>90 || metric.budget_rejected)
                return fail(43,"extended property failed street connection or bounded mesh budget");
            generated=true;
        }
        if(!generated)return fail(43,"missing bounded property ground sample");
        auto narrow=site;narrow.footprint.width=6;narrow.footprint.depth=10;
        context.building_occupancy=narrow.footprint;
        context.building_occupancy->depth=8;
        context.ground_boundary=parcel_ground::corners({0,0,24,28,0});
        // Adjacent authoritative properties meet exactly; no artificial grass ribbon.
        access.family_filter=ParcelLifePropFamily::ResidentialDriveway;
        context.sample_ground_height=[](double x,double z){return static_cast<float>(.08*x+.03*z);};
        bool boundary_checked=false;
        for(std::uint64_t ground_seed=1;ground_seed<64&&!boundary_checked;++ground_seed) {
            RoadRenderMesh property_mesh;
            const auto property_metric=append_parcel_life_dressing(property_mesh,narrow,entity,
                ground_seed,access,0,context);
            if(!property_metric.props)continue;
            float property_min_x=1e9F,property_max_z=-1e9F;
            for(const auto& vertex:property_mesh.vertices) {
                property_min_x=std::min(property_min_x,vertex.position[0]);
                property_max_z=std::max(property_max_z,vertex.position[2]);
                if(vertex.position[1]<context.sample_ground_height(vertex.position[0],vertex.position[2])+.017F)
                    return fail(43,"sloped durable ground surface buried below terrain");
            }
            if(std::abs(property_min_x+12.F)>.002F || std::abs(property_max_z-14.F)>.002F)
                return fail(43,"property surface leaves an artificial boundary gap");
            boundary_checked=true;
        }
        if(!boundary_checked)return fail(43,"no property boundary regression sample");
        context.sample_ground_height={};
        context.surface_override=metroplex::building::ParcelSurfaceOverride::Asphalt;
        bool override_checked=false;
        for(std::uint64_t paint_seed=1;paint_seed<64&&!override_checked;++paint_seed) {
            RoadRenderMesh painted;
            const auto painted_metric=append_parcel_life_dressing(painted,narrow,entity,
                paint_seed,access,0,context);
            if(!painted_metric.props)continue;
            std::size_t painted_vertices=0;
            for(const auto& vertex:painted.vertices)if(vertex.asset_material&parcel_life_ground_material_marker) {
                ++painted_vertices;
                if((vertex.asset_material&parcel_life_ground_texture_mask)!=parcel_life_ground_asphalt_texture)
                    return fail(43,"saved surface override failed to recolor permanent ground");
                if((vertex.asset_material&0x80000000U)!=0U)
                    return fail(43,"permanent painted ground acquired optional-prop fade");
            }
            if(painted_vertices<4)return fail(43,"surface override erased durable ground");
            override_checked=true;
        }
        if(!override_checked)return fail(43,"no painted property regression sample");
        context.surface_override=metroplex::building::ParcelSurfaceOverride::Auto;
        for(auto family:{ParcelLifePropFamily::ParkedKei,ParcelLifePropFamily::ParkedSedan,
            ParcelLifePropFamily::ParkedVan,ParcelLifePropFamily::ParkedTruck}) {
            access.family_filter=family;
            for(std::uint64_t seed=1;seed<64;++seed) {
                RoadRenderMesh expanded;
                const auto metric=append_parcel_life_dressing(expanded,narrow,entity,seed,access,0,context);
                if(metric.props || !expanded.vertices.empty())
                    return fail(43,"property expansion invented a new parked vehicle");
            }
        }
        // Sparse/rural sites cannot claim every unbounded side of the map.
        parcel_ground::Plan isolated;isolated.prepare(std::span(sites).first(1));
        if(std::abs(parcel_ground::area(isolated.property(sites[0],std::span(sites).first(1)))-48)>.001)
            return fail(43,"isolated parcel invented unbounded land ownership");
    }
    // New flat-roof and small-mosaic routing is restricted to the urban stock.
    // Approved low residential materials remain byte-for-byte named as before.
    std::size_t membrane_count=0,tile_count=0,sidewall_assets=0,sidewall_boxes=0;
    std::set<std::string> sidewall_grammars;
    assets::GrowableBuildingCatalog urban_revisions;urban_revisions.reset_to_builtins();
    for(const auto& published:urban_revisions.assets()) {
        // This fixture pins the original urban material/sidewall routing.
        // Rebuilt offices have individually authored finishes and production
        // coverage in medium_office_review and high_office_review; old saves retain this exact route.
        // Every assertion in this block describes the original generic urban
        // routing, not individually reviewed versioned successors. Resolve the
        // first published revision explicitly and keep all original tolerances.
        const auto* source=urban_revisions.resolve({published.revision.id,1U});
        if(!source)return fail(40,"original office material route unavailable");
        const auto& doc=*source;
        std::string validation_error;
        if(!assets::validate(doc,&validation_error))return fail(44,"invalid urban catalogue: "+validation_error);
        std::size_t detail_boxes=0;
        for(const auto& object:doc.objects)if(object.name.starts_with("Sidewall ")) {
            if(doc.growable.density!=assets::GrowableBuildingDensity::Medium ||
               doc.growable.use==assets::GrowableBuildingUse::Industrial)
                return fail(44,"sidewall treatment changed protected density or industrial stock");
            detail_boxes+=object.array_count[0]*object.array_count[1]*object.array_count[2];
            sidewall_grammars.insert(object.name);
            for(auto material:object.face_materials)if(material>=doc.materials.size())
                return fail(44,"sidewall material index is invalid");
        }
        if(detail_boxes>24)return fail(44,"sidewall geometry exceeds bounded per-asset allowance");
        sidewall_boxes+=detail_boxes;sidewall_assets+=detail_boxes>0;
        const bool detached=doc.growable.use==assets::GrowableBuildingUse::Residential &&
            doc.growable.density==assets::GrowableBuildingDensity::Low;
        for(const auto& material:doc.materials) {
            if(material.texture=="roof_waterproof_japan_02") {
                ++membrane_count;
                if(detached || material.texture_scale_m!=4.F)
                    return fail(40,"urban waterproof roof affected approved house or lost metre scale");
            }
            if(material.texture=="wall_small_tile_japan_02") {
                ++tile_count;
                if(detached || std::abs(material.texture_scale_m-.90F)>.001F)
                    return fail(40,"small mosaic no longer represents 95x45 mm units");
            }
            if(!detached && material.texture=="roof_waterproof_concrete_01")
                return fail(40,"urban flat roof missed the waterproof material route");
        }
    }
    if(membrane_count<12 || tile_count<8)return fail(40,"urban material routing absent");
    if(sidewall_assets<10 || sidewall_grammars.size()<7)
        return fail(44,"medium-density sidewall grammars absent");
    // The authoring helper preserves every original object, including roof and
    // windows; only medium-density additions may alter the deterministic hash.
    {
        assets::AssetDocument specimen;specimen.materials.resize(8);
        specimen.growable.density=assets::GrowableBuildingDensity::Medium;
        specimen.growable.use=assets::GrowableBuildingUse::Residential;
        assets::AssetObject body;body.id=80;body.name="Body";body.dimensions={8,12,10};body.position={0,6,0};
        specimen.objects.push_back(body);
        assets::AssetObject roof;roof.id=101;roof.name="Roof";roof.position={0,12.2F,0};roof.dimensions={8,.4F,10};
        specimen.objects.push_back(roof);
        const auto original=specimen;
        assets::detail_urban_sidewalls(specimen,4);
        for(std::size_t i=2;i<specimen.objects.size();++i)
            if(specimen.objects[i].id<=101)return fail(44,"sidewall identity reused an existing sparse object ID");
        auto repeated=original;assets::detail_urban_sidewalls(repeated,4);
        if(assets::deterministic_hash(specimen)!=assets::deterministic_hash(repeated))
            return fail(44,"sidewall treatment is not deterministic");
        specimen.objects.resize(original.objects.size());specimen.materials.resize(original.materials.size());
        if(assets::deterministic_hash(specimen)!=assets::deterministic_hash(original))
            return fail(44,"sidewall treatment modified original body or roof");
        for(const auto density:{assets::GrowableBuildingDensity::Low,assets::GrowableBuildingDensity::High}) {
            auto protected_doc=original;protected_doc.growable.density=density;
            const auto hash=assets::deterministic_hash(protected_doc);
            assets::detail_urban_sidewalls(protected_doc,4);
            if(hash!=assets::deterministic_hash(protected_doc))return fail(44,"approved density geometry changed");
        }
    }
    {
        RoadRenderMesh hedge,repeat,other;
        append_opaque_hedge(hedge,0,2,0,6,.6,.7,0,12345);
        append_opaque_hedge(repeat,0,2,0,6,.6,.7,0,12345);
        append_opaque_hedge(other,0,2,0,6,.6,.7,0,98765);
        if(hedge.vertices.size()!=20 || hedge.indices.size()!=30 || hedge.structural_values.size()!=20)
            return fail(45,"opaque hedge exceeded five-face vertex budget");
        bool varied=false;
        for(std::size_t i=0;i<hedge.vertices.size();++i) {
            const auto& v=hedge.vertices[i];
            for(unsigned axis=0;axis<3;++axis) {
                if(v.position[axis]!=repeat.vertices[i].position[axis])return fail(45,"hedge is not deterministic");
                varied|=v.position[axis]!=other.vertices[i].position[axis];
            }
            if(std::abs(v.position[0])>3.001F || std::abs(v.position[2])>.351F ||
               v.position[1]<1.999F || v.position[1]>2.601F || v.road_flags!=0 ||
               (v.asset_material&0x2e000000U)!=opaque_hedge_material ||
               !std::isfinite(v.road_coordinates[0]) || !std::isfinite(v.road_coordinates[1]))
                return fail(45,"hedge bounds/opaque material/normal contract broken");
        }
        if(!varied)return fail(45,"hedge ridge has no deterministic variation");
        for(std::size_t i=0;i<hedge.indices.size();i+=3) {
            const auto& a0=hedge.vertices[hedge.indices[i]].position;
            const auto& b0=hedge.vertices[hedge.indices[i+1]].position;
            const auto& c0=hedge.vertices[hedge.indices[i+2]].position;
            const float nx=(b0[1]-a0[1])*(c0[2]-a0[2])-(b0[2]-a0[2])*(c0[1]-a0[1]);
            const float ny=(b0[2]-a0[2])*(c0[0]-a0[0])-(b0[0]-a0[0])*(c0[2]-a0[2]);
            const float nz=(b0[0]-a0[0])*(c0[1]-a0[1])-(b0[1]-a0[1])*(c0[0]-a0[0]);
            if(nx*a0[0]+ny*(a0[1]-2.3F)+nz*a0[2]<=0)
                return fail(45,"opaque hedge triangle faces inward");
        }
    }
    std::cout<<"urban sidewall assets="<<sidewall_assets<<" added_boxes="<<sidewall_boxes<<'\n';
    RoadRenderMesh first{};
    const auto a = append_parcel_life_dressing(first, parcel, building, 99U);
    RoadRenderMesh second{};
    const auto b = append_parcel_life_dressing(second, parcel, building, 99U);
    if (a.props != b.props || a.vertices != b.vertices || a.indices != b.indices ||
        a.budget_rejected != b.budget_rejected ||
        a.family_counts != b.family_counts ||
        a.family_vertices != b.family_vertices ||
        a.family_indices != b.family_indices || !meshes_equal(first, second))
        return fail(2, "same seed did not produce the same mesh and metrics");
    if (!metrics_match_mesh(a, first) || !validate_mesh(first, parcel, 0.0F))
        return fail(3, "baseline mesh contract is invalid");
    const auto default_budget = ParcelLifeDressingBudget{};
    if (default_budget.max_vertices != std::numeric_limits<std::size_t>::max() ||
        default_budget.max_indices != std::numeric_limits<std::size_t>::max() ||
        default_budget.max_props != std::numeric_limits<std::size_t>::max())
        return fail(4, "default parcel dressing budget is not unlimited");
    if (a.vertices > default_budget.max_vertices ||
        a.indices > default_budget.max_indices || a.props > default_budget.max_props)
        return fail(4, "default budget was exceeded");

    ParcelLifeDressingContext surface_only_context{};
    surface_only_context.surface_only = true;
    RoadRenderMesh surface_only_mesh{};
    const auto surface_only = append_parcel_life_dressing(surface_only_mesh,
        parcel, building, 99U, default_budget, 0.0F, surface_only_context);
    const auto surface_count =
        surface_only.family_count(ParcelLifePropFamily::ResidentialGravel) +
        surface_only.family_count(ParcelLifePropFamily::ResidentialDriveway);
    const auto marked_surface_vertices = static_cast<std::size_t>(std::count_if(
        surface_only_mesh.vertices.begin(), surface_only_mesh.vertices.end(),
        [](const auto& vertex) {
            return (vertex.asset_material & parcel_life_ground_material_marker) != 0U;
        }));
    if (surface_count != 1U || surface_only.props != 1U ||
        marked_surface_vertices == 0U ||
        marked_surface_vertices >= surface_only_mesh.vertices.size() ||
        surface_only.indices == 0U)
        return fail(4, "surface-only residency dropped parcel ground/boundary or emitted detail props");

    RoadRenderMesh raised{};
    constexpr float raised_ground = 17.5F;
    const auto raised_metrics = append_parcel_life_dressing(raised, parcel, building,
        99U, default_budget, raised_ground);
    if (!metrics_match_mesh(raised_metrics, raised) ||
        !validate_mesh(raised, parcel, raised_ground))
        return fail(5, "raised-terrain grounding contract is invalid");

    auto inactive = building;
    inactive.lifecycle = metroplex::building::BuildingLifecycleState::UnderConstruction;
    RoadRenderMesh inactive_mesh{};
    if (append_parcel_life_dressing(inactive_mesh, parcel, inactive, 99U).props != 0U ||
        !inactive_mesh.vertices.empty())
        return fail(6, "unfinished building received occupied parcel dressing");
    ParcelLifeDressingContext hidden_context{};
    hidden_context.building_mesh_present = false;
    RoadRenderMesh hidden_mesh{};
    if (append_parcel_life_dressing(hidden_mesh, parcel, building, 99U,
            default_budget, 0.0F, hidden_context).props != 0U ||
        !hidden_mesh.vertices.empty())
        return fail(7, "dressing survived a rejected building mesh");

    // A generated lot is levelled only above the slope threshold. Walls
    // remain within the parcel, bounded in depth, and stable for a seed.
    {
        auto site=parcel_for(BuildingUse::Residential,0.0);
        auto entity=building_for(BuildingUse::Residential);
        auto context=ParcelLifeDressingContext{};
        context.authored_complete_site=true;
        auto lot=site.footprint; lot.width=8.; lot.depth=8.;
        context.building_occupancy=lot;
        context.ground_boundary=metroplex::graphics::parcel_ground::corners(site.footprint);
        context.sample_ground_height=[lot](double x,double) { return static_cast<float>((x-lot.center_x)*.01); };
        RoadRenderMesh flat,legacy;
        (void)append_parcel_life_dressing(flat,site,entity,7U,{},0.F,context);
        auto old=context; old.building_occupancy.reset();
        (void)append_parcel_life_dressing(legacy,site,entity,7U,{},0.F,old);
        if(!meshes_equal(flat,legacy)) return fail(7,"gentle generated lot changed");
        context.sample_ground_height=[lot](double x,double) { return static_cast<float>((x-lot.center_x)*.5); };
        RoadRenderMesh slope,repeated;
        const auto result=append_parcel_life_dressing(slope,site,entity,7U,{},0.F,context);
        (void)append_parcel_life_dressing(repeated,site,entity,7U,{},0.F,context);
        if(!meshes_equal(slope,repeated) || result.props<1U || result.props>9U)
            return fail(7,"generated retaining walls missing or unstable");
        std::size_t wall_vertices=0,level_vertices=0;
        for(const auto& v:slope.vertices) {
            const auto p=local_xz(v,site);
            if(std::abs(p[0])>site.footprint.width*.5+.001 || std::abs(p[1])>site.footprint.depth*.5+.001)
                return fail(7,"retaining geometry exceeded parcel");
            if(metroplex::graphics::authored_building_material(v.authored_texture_id)==metroplex::graphics::AuthoredBuildingMaterial::Concrete &&
                (v.authored_texture_id & metroplex::graphics::authored_texture_id_mask)!=1315U) {
                ++wall_vertices;
                if(v.position[1]>2.021F || v.position[1]<2.02F-2.501F || p[0]>4.001F)
                    return fail(7,"retaining wall depth or downhill side is invalid");
            } else if(std::abs(v.position[1]-2.02F)<.001F) ++level_vertices;
        }
        if(!wall_vertices || !level_vertices) return fail(7,"level lot or walls absent");

        // The same edge base applies to every wall segment and its cap, even
        // when the terrain is translated vertically or the wall is capped.
        entity.lifecycle=metroplex::building::BuildingLifecycleState::Abandoned;
        entity.condition=.01;
        std::array<bool,3> observed_bands{};
        for(const float elevation : {-10.F, 0.F, 12.F}) {
            context.sample_ground_height=[lot,elevation](double x,double) {
                return elevation+static_cast<float>((x-lot.center_x)*.5);
            };
            for(std::uint64_t wall_seed=0U;wall_seed<100U;++wall_seed) {
                RoadRenderMesh walls,again;
                (void)append_parcel_life_dressing(walls,site,entity,wall_seed,{},0.F,context);
                (void)append_parcel_life_dressing(again,site,entity,wall_seed,{},0.F,context);
                if(!meshes_equal(walls,again)) return fail(7,"wall weathering is not deterministic");
                bool found_bottom=false,found_top=false;
                for(const auto& vertex:walls.vertices) {
                    const auto texture_id=vertex.authored_texture_id & metroplex::graphics::authored_texture_id_mask;
                    if(texture_id!=42U && texture_id!=1300U && texture_id!=1320U && texture_id!=1321U) continue;
                    if(metroplex::graphics::authored_building_material(vertex.authored_texture_id)!=
                        metroplex::graphics::AuthoredBuildingMaterial::Concrete) continue;
                    const auto wall_band=metroplex::graphics::authored_building_band(vertex.authored_texture_id);
                    if(wall_band>2U) return fail(7,"retaining wall band out of range");
                    observed_bands[wall_band]=true;
                    const float base=elevation+2.02F-2.5F;
                    if(std::abs(vertex.road_coordinates[1]-(vertex.position[1]-base))>.001F)
                        return fail(7,"retaining wall height is not relative to its base");
                    if(std::abs(vertex.position[1]-base)<.001F)
                        found_bottom=found_bottom || std::abs(vertex.road_coordinates[1])<.001F;
                    if(std::abs(vertex.position[1]-(elevation+2.02F))<.001F)
                        found_top=found_top || std::abs(vertex.road_coordinates[1]-2.5F)<.001F;
                }
                if(!found_bottom || !found_top) return fail(7,"wall base or top height missing");
            }
        }
        if(!std::all_of(observed_bands.begin(),observed_bands.end(),[](bool seen) { return seen; }))
            return fail(7,"wall weathering did not cover all bands");
        for(const double condition : {.9, .5}) {
            entity.lifecycle=metroplex::building::BuildingLifecycleState::Active;
            entity.condition=condition;
            const std::uint32_t upper_band=condition<.55 ? 1U : 0U;
            for(std::uint64_t wall_seed=0U;wall_seed<100U;++wall_seed) {
                RoadRenderMesh walls;
                (void)append_parcel_life_dressing(walls,site,entity,wall_seed,{},0.F,context);
                for(const auto& vertex:walls.vertices) {
                    const auto texture_id=vertex.authored_texture_id & metroplex::graphics::authored_texture_id_mask;
                    if((texture_id==42U || texture_id==1300U || texture_id==1320U || texture_id==1321U) &&
                        metroplex::graphics::authored_building_material(vertex.authored_texture_id)==
                            metroplex::graphics::AuthoredBuildingMaterial::Concrete &&
                        metroplex::graphics::authored_building_band(vertex.authored_texture_id)>upper_band)
                        return fail(7,"wall band exceeded building condition");
                }
            }
        }
    }

    // Entrance steps are bounded, deterministic and omitted outside the height range.
    {
        auto site=parcel_for(BuildingUse::Residential,0.0);
        auto entity=building_for(BuildingUse::Residential);
        ParcelLifeDressingContext context{};
        context.authored_complete_site=true;
        auto lot=site.footprint; lot.width=8.; lot.depth=8.;
        context.building_occupancy=lot;
        context.entrance_local=std::array<float,2>{0.F,-2.F};
        context.ground_boundary=metroplex::graphics::parcel_ground::corners(site.footprint);
        for(const float requested : {.10F,.50F,.90F,1.30F,1.39F,1.50F}) {
            context.sample_ground_height=[lot,requested](double,double z) {
                return static_cast<float>(-(z-lot.center_z)*(requested-.02F)/8.F);
            };
            RoadRenderMesh mesh,again;
            (void)append_parcel_life_dressing(mesh,site,entity,4U,{},0.F,context);
            (void)append_parcel_life_dressing(again,site,entity,4U,{},0.F,context);
            if(!meshes_equal(mesh,again)) return fail(7,"slope details changed for the same seed");
            std::size_t step_vertices=0;
            for(const auto& v:mesh.vertices) {
                const auto p=local_xz(v,site);
                if(std::abs(p[0])>site.footprint.width*.5+.001 ||
                   std::abs(p[1])>site.footprint.depth*.5+.001)
                    return fail(7,"slope detail exceeded parcel");
                if(metroplex::graphics::authored_building_material(v.authored_texture_id)==
                    metroplex::graphics::AuthoredBuildingMaterial::Concrete &&
                   (v.authored_texture_id & metroplex::graphics::authored_texture_id_mask)==3U)
                    ++step_vertices;
            }
            const auto max_steps=static_cast<std::size_t>(std::ceil(requested/.17F));
            if((requested>=.45F && requested<=1.4F && (step_vertices==0 || step_vertices/8U>max_steps || step_vertices/8U>10U)) ||
               ((requested<.45F || requested>1.4F) && step_vertices!=0))
                return fail(7,"slope stair height or count invalid");
        }
    }

    // Rejections remain observable independently of logging, and compact treads
    // fit a frontage too shallow for the standard run.
    {
        auto site=parcel_for(BuildingUse::Residential,0.0);
        auto entity=building_for(BuildingUse::Residential);
        ParcelLifeDressingContext context{};
        context.authored_complete_site=true;
        auto lot=site.footprint; lot.width=8.; lot.depth=8.;
        context.building_occupancy=lot;
        context.ground_boundary=metroplex::graphics::parcel_ground::corners(site.footprint);
        context.sample_ground_height=[lot](double,double z) {
            return static_cast<float>(-(z-lot.center_z)*1.125/8.);
        };
        context.entrance_local=std::array<float,2>{0.F,2.1F};
        RoadRenderMesh compact,repeat;
        const auto accepted=append_parcel_life_dressing(compact,site,entity,4U,{},0.F,context);
        (void)append_parcel_life_dressing(repeat,site,entity,4U,{},0.F,context);
        if(!accepted.slope_front_stairs || !meshes_equal(compact,repeat) ||
            accepted.slope_stair_need_depth>accepted.slope_stair_have_depth ||
            accepted.slope_stair_have_depth>=2.1F)
            return fail(7,"compact slope stairs missing or unstable");
        for(const auto& v:compact.vertices) {
            const auto pos=local_xz(v,site);
            if(std::abs(pos[0])>site.footprint.width*.5+.001 ||
                std::abs(pos[1])>site.footprint.depth*.5+.001)
                return fail(7,"compact slope geometry exceeded parcel");
        }
        context.entrance_local=std::array<float,2>{0.F,3.5F};
        RoadRenderMesh shallow;
        const auto denied=append_parcel_life_dressing(shallow,site,entity,4U,{},0.F,context);
        if(denied.slope_front_stairs || denied.slope_stair_rejection!=
            metroplex::graphics::SlopeStairRejection::Depth)
            return fail(7,"shallow stairs rejection not recorded");
        context.entrance_local=std::array<float,2>{0.F,-2.F};
        ParcelLifeDressingBudget budget{}; budget.max_vertices=0;
        RoadRenderMesh capped;
        const auto no_budget=append_parcel_life_dressing(capped,site,entity,4U,budget,0.F,context);
        if(no_budget.slope_stair_rejection!=metroplex::graphics::SlopeStairRejection::Budget)
            return fail(7,"stairs budget rejection not recorded");
    }

    // Generated sites retain only a stable, use-aware terrain-following base.
    {
        using metroplex::building::DevelopmentDensity;
        auto context = ParcelLifeDressingContext{};
        context.authored_complete_site = true;
        context.ground_boundary = metroplex::graphics::parcel_ground::corners(parcel.footprint);
        context.sample_ground_height = [](double x, double z) { return static_cast<float>(x * .01 + z * .02); };
        for (const auto use : {BuildingUse::Residential, BuildingUse::Commercial,
                BuildingUse::Office, BuildingUse::Industrial, BuildingUse::Mixed}) {
            for (const auto level : {DevelopmentDensity::Low, DevelopmentDensity::Medium, DevelopmentDensity::High}) {
                auto entity = building;
                entity.land_use = use;
                entity.development_level = level;
                std::array<std::size_t, 66> counts{};
                std::size_t no_base_count = 0U;
                for (std::uint64_t seed = 0; seed < 1024; ++seed) {
                    RoadRenderMesh base, repeated;
                    const auto result = append_parcel_life_dressing(base, parcel, entity, seed, {}, 0.F, context);
                    auto far_context = context;
                    far_context.surface_only = true;
                    far_context.surface_override = metroplex::building::ParcelSurfaceOverride::Grass;
                    (void)append_parcel_life_dressing(repeated, parcel, entity, seed, {}, 0.F, far_context);
                    if (!meshes_equal(base, repeated))
                        return fail(7, "generated site base is unstable or affected by LOD/override");
                    if (base.vertices.empty()) {
                        if (use == BuildingUse::Residential || use == BuildingUse::Industrial ||
                            result.props != 0U || !base.indices.empty())
                            return fail(7, "generated site unexpectedly omitted its base");
                        ++no_base_count;
                        continue;
                    }
                    if (result.props != 1U || base.indices.empty())
                        return fail(7, "generated site base is incomplete");
                    const auto selected_texture = base.vertices.front().asset_material & parcel_life_ground_texture_mask;
                    if (selected_texture >= counts.size()) return fail(7, "invalid ground code");
                    ++counts[selected_texture];
                    for (const auto& vertex : base.vertices) {
                        const auto local = local_xz(vertex, parcel);
                        if (std::abs(local[0]) > parcel.footprint.width * .5 + .001 ||
                            std::abs(local[1]) > parcel.footprint.depth * .5 + .001 ||
                            std::abs(vertex.position[1] - (context.sample_ground_height(vertex.position[0], vertex.position[2]) + .018F)) > .001F)
                            return fail(7, "generated site base exceeds its boundary or does not follow terrain");
                        const auto texture = vertex.asset_material & parcel_life_ground_texture_mask;
                        const bool valid = use == BuildingUse::Residential ?
                            (level == DevelopmentDensity::Low ? texture >= 60U && texture <= 63U :
                                texture == 61U || texture == 62U || texture == 64U || texture == 65U) :
                            use == BuildingUse::Industrial ? texture == 1U || texture == 42U || texture == 43U || texture == 65U :
                                texture == 61U || texture == 64U;
                        if (texture >= 60U && texture <= 65U && vertex.authored_texture_id != 1310U + texture - 60U)
                            return fail(7, "generated ground manifest ID mismatch");
                        if (!valid) return fail(7, "generated site base has the wrong material");
                    }
                }
                const auto near = [&](std::size_t count, float fraction) {
                    return std::abs(static_cast<float>(count) / 1024.F - fraction) < .055F;
                };
                if (use == BuildingUse::Residential && level == DevelopmentDensity::Low &&
                    (!near(counts[60],.50F) || !near(counts[61],.30F) || !near(counts[62],.12F) || !near(counts[63],.08F)))
                    return fail(7, "detached ground proportions are unexpected");
                if (use == BuildingUse::Residential && level != DevelopmentDensity::Low &&
                    (!near(counts[62],.40F) || !near(counts[61],.25F) || !near(counts[65],.20F) || !near(counts[64],.15F)))
                    return fail(7, "apartment ground proportions are unexpected");
                if (use == BuildingUse::Industrial && !near(counts[65],.25F))
                    return fail(7, "industrial ground proportions are unexpected");
                if ((use == BuildingUse::Commercial || use == BuildingUse::Office || use == BuildingUse::Mixed) &&
                    (!near(no_base_count,.25F) || !near(counts[64],.55F) || !near(counts[61],.20F)))
                    return fail(7, "business ground proportions are unexpected");
            }
        }
        // Decline must increase the share of patchy or gravel-soil residential ground.
        for (const auto level : {DevelopmentDensity::Low, DevelopmentDensity::Medium}) {
            auto healthy=building; healthy.land_use=BuildingUse::Residential; healthy.development_level=level;
            auto worn=healthy; worn.lifecycle=metroplex::building::BuildingLifecycleState::Abandoned; worn.condition=.1;
            std::size_t healthy_rough=0, worn_rough=0;
            for (std::uint64_t seed=0; seed<1024; ++seed) {
                RoadRenderMesh a, b;
                (void)append_parcel_life_dressing(a, parcel, healthy, seed, {}, 0.F, context);
                (void)append_parcel_life_dressing(b, parcel, worn, seed, {}, 0.F, context);
                const auto rough=[](const RoadRenderMesh& m) {
                    const auto t=m.vertices.front().asset_material & parcel_life_ground_texture_mask;
                    return t==61U || t==62U;
                };
                healthy_rough+=rough(a); worn_rough+=rough(b);
            }
            if (worn_rough <= healthy_rough) return fail(7, "decline did not increase rough ground");
        }
        RoadRenderMesh hidden, unfinished;
        context.building_mesh_present = false;
        (void)append_parcel_life_dressing(hidden, parcel, building, 99U, {}, 0.F, context);
        context.building_mesh_present = true;
        (void)append_parcel_life_dressing(unfinished, parcel, inactive, 99U, {}, 0.F, context);
        if (!hidden.vertices.empty() || !unfinished.vertices.empty())
            return fail(7, "generated site base survived missing mesh or construction");
    }

    // Business plots retain a complete base and six bounded, flush use bands;
    // some blocks add a planted frontage edge alongside the access route.
    // Rotation must not turn the street threshold into a diagonal parking slab.
    for (double rotation : {0.0,0.63,1.5707963267948966}) {
        auto business_parcel=parcel_for(BuildingUse::Commercial);
        business_parcel.footprint.rotation=rotation;
        auto business_entity=building;
        business_entity.land_use=BuildingUse::Commercial;
        ParcelLifeDressingBudget surface_budget{};
        surface_budget.family_filter=ParcelLifePropFamily::PavedForecourt;
        RoadRenderMesh surface_mesh;
        const auto surface_metrics=append_parcel_life_dressing(surface_mesh,
            business_parcel,business_entity,99U,surface_budget);
        if (surface_metrics.family_count(ParcelLifePropFamily::PavedForecourt)!=1U ||
            !validate_mesh(surface_mesh,business_parcel,0.0F))
            return fail(38,"business surface zoning missing or escaped the property");
        RoadRenderMesh ground;
        for (const auto& v:surface_mesh.vertices)
            if ((v.asset_material & metroplex::graphics::parcel_life_ground_material_marker)!=0U)
                ground.vertices.push_back(v);
        if (ground.vertices.size()!=32U && ground.vertices.size()!=36U)
            return fail(38,"business ground lost its six access/service/drain bands");
        RoadRenderMesh apron,rear;
        apron.vertices.assign(ground.vertices.begin()+4,ground.vertices.begin()+8);
        rear.vertices.assign(ground.vertices.begin()+8,ground.vertices.begin()+12);
        if (local_bounds(apron,business_parcel).minimum_z<=0 ||
            local_bounds(rear,business_parcel).maximum_z>=0)
            return fail(38,"business frontage and rear service zone were reversed");
        // Distant depth precision must not collapse the full-lot slab and its
        // use bands onto one plane. Four centimetres remains resolvable across
        // the normal city camera range while being visually flush at street level.
        const float base_y=ground.vertices.front().position[1];
        const float band_y=ground.vertices[4].position[1];
        const float access_y=ground.vertices[ground.vertices.size()-4U].position[1];
        if (band_y-base_y<.039F || access_y-band_y<.039F)
            return fail(38,"business ground layers lost depth separation");
    }

    // A shifted/rotated apartment receives one connected 1.65 m door approach,
    // with the same five ground quads as before, not a larger polygon budget.
    for(double rotation:{0.,.63,1.5707963267948966}) {
        auto urban_parcel=parcel_for(BuildingUse::Residential,rotation);
        auto urban_entity=building_for(BuildingUse::Residential);
        ParcelLifeDressingContext occupied;
        auto footprint=urban_parcel.footprint;
        footprint.center_x+=1.5*std::cos(rotation)-.4*std::sin(rotation);
        footprint.center_z+=1.5*std::sin(rotation)+.4*std::cos(rotation);
        footprint.width=8;footprint.depth=11;occupied.building_occupancy=footprint;
        bool checked=false;
        for(std::uint64_t seed=1;seed<16&&!checked;++seed) {
            ParcelLifeDressingBudget filtered;
            filtered.family_filter=ParcelLifePropFamily::ResidentialDriveway;
            RoadRenderMesh urban_mesh;
            const auto metrics=append_parcel_life_dressing(urban_mesh,urban_parcel,urban_entity,seed,filtered,0,occupied);
            if(metrics.props==0)continue;
            RoadRenderMesh ground;
            for(const auto& v:urban_mesh.vertices)if(v.asset_material&parcel_life_ground_material_marker)ground.vertices.push_back(v);
            if(ground.vertices.size()!=20 || metrics.vertices!=44)
                return fail(41,"apartment site plan exceeded previous surface/detail budget");
            if(std::abs(ground.vertices.front().position[1]-.018F)>.001F ||
                std::abs(ground.vertices[16].position[1]-.098F)>.001F)
                return fail(41,"private ground regained compensating city lift");
            constexpr std::array<std::uint32_t,5> textures{parcel_life_ground_concrete_texture,
                parcel_life_ground_gravel_02_texture,parcel_life_ground_asphalt_texture,
                parcel_life_ground_weedy_soil_texture,parcel_life_ground_concrete_texture};
            for(unsigned quad=0;quad<5;++quad)if((ground.vertices[quad*4].asset_material&parcel_life_ground_texture_mask)!=textures[quad])
                return fail(41,"apartment access/service/planting surfaces lost use mapping");
            RoadRenderMesh approach;
            approach.vertices.assign(ground.vertices.begin()+16,ground.vertices.end());
            const auto bounds=local_bounds(approach,urban_parcel);
            if(std::abs((bounds.minimum_x+bounds.maximum_x)*.5-1.5)>.001 ||
                std::abs(bounds.maximum_x-bounds.minimum_x-1.65)>.001 ||
                std::abs(bounds.minimum_z-5.8)>.001 || std::abs(bounds.maximum_z-10.9)>.001)
                return fail(41,"door approach no longer connects fitted building and street");
            checked=true;
        }
        if(!checked)return fail(41,"missing apartment access sample");
        // Authored GardenCourt-style doors sit left of the body centre and
        // their projecting threshold, not the body AABB, is the walk target.
        auto doorway=occupied;
        doorway.entrance_local=std::array<float,2>{-1.4F,6.2F};
        ParcelLifeDressingBudget access_only;
        access_only.family_filter=ParcelLifePropFamily::ResidentialDriveway;
        bool checked_door=false;
        for(std::uint64_t seed=1;seed<16&&!checked_door;++seed) {
            RoadRenderMesh mesh;
            const auto metrics=append_parcel_life_dressing(mesh,urban_parcel,urban_entity,seed,access_only,0,doorway);
            if(metrics.props==0)continue;
            RoadRenderMesh ground;
            for(const auto& v:mesh.vertices)if(v.asset_material&parcel_life_ground_material_marker)ground.vertices.push_back(v);
            RoadRenderMesh approach;
            approach.vertices.assign(ground.vertices.begin()+16,ground.vertices.end());
            const auto bounds=local_bounds(approach,urban_parcel);
            if(std::abs((bounds.minimum_x+bounds.maximum_x)*.5+1.4)>.001 ||
                std::abs(bounds.minimum_z-6.15)>.001 || std::abs(bounds.maximum_z-10.9)>.001)
                return fail(41,"off-centre authored doorway lost connected approach");
            ParcelLifeDressingCache entrance_cache;
            entrance_cache.begin_update();
            (void)entrance_cache.get(urban_parcel,urban_entity,seed,access_only,0,occupied,0);
            const auto& anchored=entrance_cache.get(urban_parcel,urban_entity,seed,access_only,0,doorway,0);
            if(entrance_cache.rebuilt()!=2 || !meshes_equal(mesh,anchored.mesh))
                return fail(41,"authored doorway update reused stale approach cache");
            checked_door=true;
        }
        if(!checked_door)return fail(41,"missing authored doorway access sample");
        for(auto family:{ParcelLifePropFamily::SideCycleCourt,ParcelLifePropFamily::ParkedVan}) {
            bool placed=false;
            for(std::uint64_t seed=1;seed<256&&!placed;++seed) {
                ParcelLifeDressingBudget filtered;filtered.family_filter=family;
                RoadRenderMesh obstacle;
                const auto metrics=append_parcel_life_dressing(obstacle,urban_parcel,urban_entity,seed,filtered,0,occupied);
                if(metrics.props==0)continue;
                for(const auto& vertex:obstacle.vertices) {
                    const double dx=vertex.position[0]-urban_parcel.footprint.center_x;
                    const double dz=vertex.position[2]-urban_parcel.footprint.center_z;
                    const double x=dx*std::cos(rotation)+dz*std::sin(rotation);
                    const double z=-dx*std::sin(rotation)+dz*std::cos(rotation);
                    if(x>.675 && x<2.325 && z>5.8 && z<10.9 && vertex.position[1]>.10F)
                        return fail(42,"parked vehicle or cycle furniture blocks apartment approach");
                }
                placed=true;
            }
            if(!placed)return fail(42,"access exclusion removed all side parking alternatives");
        }
    }

    // Terrain sampling translates each complete logical prop rigidly. The
    // lowest block-wall vertices therefore sit on the sampled plane while the
    // wall retains its authored dimensions.
    ParcelLifeDressingBudget wall_budget{768U, 2'048U, 16U};
    wall_budget.family_filter = ParcelLifePropFamily::BlockWall;
    ParcelLifeDressingContext sloped_context{};
    sloped_context.sample_ground_height = [](double x, double z) {
        return static_cast<float>(4.0 + x * 0.0125 + z * 0.00625);
    };
    bool sampled_wall = false;
    for (std::uint64_t seed = 1U; seed <= 4'096U && !sampled_wall; ++seed) {
        RoadRenderMesh sampled{};
        const auto metrics = append_parcel_life_dressing(sampled, parcel,
            building, seed, wall_budget, 0.0F, sloped_context);
        if (metrics.family_count(ParcelLifePropFamily::BlockWall) == 0U) continue;
        double centroid_x = 0.0;
        double centroid_z = 0.0;
        double minimum_y = std::numeric_limits<double>::infinity();
        for (const auto& vertex : sampled.vertices) {
            centroid_x += vertex.position[0];
            centroid_z += vertex.position[2];
            minimum_y = std::min(minimum_y,
                static_cast<double>(vertex.position[1]));
        }
        centroid_x /= static_cast<double>(sampled.vertices.size());
        centroid_z /= static_cast<double>(sampled.vertices.size());
        const auto expected = sloped_context.sample_ground_height(
            centroid_x, centroid_z);
        if (std::abs(minimum_y - expected) > 0.002)
            return fail(8, "logical prop did not use its terrain sample rigidly");
        sampled_wall = true;
    }
    if (!sampled_wall) return fail(9, "could not produce terrain-grounded wall sample");

    // Regression: housing lots retain a deterministic Japanese backland mix,
    // while the entrance apron/service path remain paved and bounded.
    for (const auto family : {ParcelLifePropFamily::ResidentialGravel,
            ParcelLifePropFamily::ResidentialDriveway}) {
        FamilySample urban_lot{};
        if (!find_family_sample(family, urban_lot,true))
            return fail(36, "could not generate residential lot surface");
        const auto residential_parcel = parcel_for(BuildingUse::Residential);
        RoadRenderMesh ground_only{};
        for (std::size_t index = 0; index < urban_lot.mesh.vertices.size(); ++index) {
            if ((urban_lot.mesh.vertices[index].asset_material &
                    metroplex::graphics::parcel_life_ground_material_marker) != 0U)
                ground_only.vertices.push_back(urban_lot.mesh.vertices[index]);
        }
        const auto bounds = local_bounds(ground_only, residential_parcel);
        if (ground_only.vertices.size() != 20U ||
            bounds.maximum_x - bounds.minimum_x <
                residential_parcel.footprint.width - 0.22 ||
            bounds.maximum_z - bounds.minimum_z <
                residential_parcel.footprint.depth - 0.22)
            return fail(36, "residential lot still exposes terrain-sized gaps");
        // Full base + apron + service path + rear gravel + access patch.
        // The three composing quads stay inside the lot at any rotation and
        // the apron/path share concrete while the rear remains gravel.
        for (std::size_t quad = 1; quad <= 3; ++quad) {
            RoadRenderMesh section;
            section.vertices.assign(ground_only.vertices.begin() + quad * 4,
                ground_only.vertices.begin() + (quad + 1) * 4);
            const auto local = local_bounds(section, residential_parcel);
            if (local.minimum_x < -residential_parcel.footprint.width * .5 ||
                local.maximum_x > residential_parcel.footprint.width * .5 ||
                local.minimum_z < -residential_parcel.footprint.depth * .5 ||
                local.maximum_z > residential_parcel.footprint.depth * .5 ||
                (quad == 1 && local.minimum_z <= 0) ||
                (quad == 3 && local.maximum_z >= 0))
                return fail(37, "residential site divisions lost frontage or bounds");
            const auto texture = section.vertices.front().asset_material &
                metroplex::graphics::parcel_life_ground_texture_mask;
            if (texture != (quad == 3 ?
                    metroplex::graphics::parcel_life_ground_gravel_02_texture :
                    metroplex::graphics::parcel_life_ground_concrete_texture))
                return fail(37, "residential access and rear materials collapsed");
        }
        for (std::size_t index = 0; index < 4U; ++index) {
            const auto texture = ground_only.vertices[index].asset_material &
                metroplex::graphics::parcel_life_ground_texture_mask;
            if (texture != metroplex::graphics::parcel_life_ground_weedy_soil_texture &&
                texture != metroplex::graphics::parcel_life_ground_compacted_earth_texture &&
                texture != metroplex::graphics::parcel_life_ground_gravel_02_texture)
                return fail(36, "residential lot base lost soil/gravel material mix");
        }
    }

    std::array<FamilySample, ParcelLifePropFamilyCount> family_samples{};
    for (std::size_t family_index = 0U;
        family_index < ParcelLifePropFamilyCount; ++family_index) {
        const auto family = static_cast<ParcelLifePropFamily>(family_index);
        auto& sample = family_samples[family_index];
        if (!find_family_sample(family, sample)) {
            std::cerr << "Missing isolated sample: " << family_names[family_index] << '\n';
            return fail(10, "one of 34 families could not be generated");
        }
        const auto parcel_for_family = parcel_for(sample.use);
        if (!metrics_match_mesh(sample.metrics, sample.mesh) ||
            !validate_mesh(sample.mesh, parcel_for_family, 0.0F)) {
            std::cerr << "Invalid isolated sample: " << family_names[family_index] << '\n';
            return fail(11, "isolated family mesh contract is invalid");
        }
        const auto family_count = sample.metrics.family_count(family);
        if (sample.metrics.props != family_count || family_count == 0U ||
            sample.metrics.family_vertex_count(family) <
                minimum_vertices[family_index] * family_count ||
            sample.metrics.family_index_count(family) < family_count * 6U ||
            palette_size(sample.mesh) < 2U || sample.metrics.budget_rejected != 0U ||
            sample.metrics.vertices > metroplex::graphics::ParcelLifeProductionMaxVertices ||
            sample.metrics.indices > metroplex::graphics::ParcelLifeProductionMaxIndices ||
            sample.metrics.props > 16U) {
            std::cerr << "Quality/budget failure: " << family_names[family_index]
                << " count=" << family_count << " v=" << sample.metrics.vertices
                << " i=" << sample.metrics.indices << '\n';
            return fail(12, "isolated family failed complexity, palette, or budget gate");
        }
        for (std::size_t other = 0U; other < ParcelLifePropFamilyCount; ++other) {
            if (other != family_index &&
                (sample.metrics.family_counts[other] != 0U ||
                    sample.metrics.family_vertices[other] != 0U ||
                    sample.metrics.family_indices[other] != 0U))
                return fail(13, "family preview filter leaked another family");
        }
        const auto bounds = local_bounds(sample.mesh, parcel_for_family);
        const double height = bounds.maximum_y - bounds.minimum_y;
        if (family>=ParcelLifePropFamily::ParkedKei && family<=ParcelLifePropFamily::Cyclist) {
            const auto smooth_count=std::count_if(sample.mesh.vertices.begin(),sample.mesh.vertices.end(),
                [](const auto& v){return (v.road_flags&(1U<<15U))!=0U;});
            if (smooth_count<700 || (family==ParcelLifePropFamily::Pedestrian && (height<1.65 || height>1.95)) ||
                (family==ParcelLifePropFamily::Cyclist && (height<1.5 || height>1.85)))
                return fail(69,"production actor geometry/normal/scale contract regressed");
        }
        const double maximum_height=family==ParcelLifePropFamily::Tree?4.7:
            family==ParcelLifePropFamily::ParkedTruck?3.4:2.5;
        if (height < 0.015 || height > maximum_height ||
            bounds.maximum_x - bounds.minimum_x > parcel_for_family.footprint.width + 0.04 ||
            bounds.maximum_z - bounds.minimum_z > parcel_for_family.footprint.depth + 0.04)
            return fail(14, "family scale or footprint is implausible");

        RoadRenderMesh repeated{};
        ParcelLifeDressingBudget filtered_budget{};
        filtered_budget.family_filter = family;
        const auto repeated_metrics = append_parcel_life_dressing(repeated,
            parcel_for_family, isolated_building_for(family), sample.seed, filtered_budget);
        if (repeated_metrics.family_counts != sample.metrics.family_counts ||
            !meshes_equal(sample.mesh, repeated))
            return fail(15, "isolated family is not deterministic");

        const auto rotated_parcel = parcel_for(sample.use, 0.68);
        RoadRenderMesh rotated{};
        const auto rotated_metrics = append_parcel_life_dressing(rotated,
            rotated_parcel, isolated_building_for(family), sample.seed, filtered_budget);
        if (rotated_metrics.family_counts != sample.metrics.family_counts ||
            !validate_mesh(rotated, rotated_parcel, 0.0F) ||
            !rotation_preserves_local_geometry(sample.mesh, parcel_for_family,
                rotated, rotated_parcel)) {
            std::cerr << "Rotation failure: " << family_names[family_index] << '\n';
            return fail(16, "parcel rotation did not preserve local prop geometry");
        }
    }

    // The cycle court is a side-lot reservation, not furniture dropped into
    // the entrance. Later raised props must not consume its parking aisle.
    {
        const auto& sample=family_samples[static_cast<std::size_t>(ParcelLifePropFamily::SideCycleCourt)];
        const auto lot=parcel_for(sample.use);
        const auto court=local_bounds(sample.mesh,lot);
        if (court.minimum_x<0.0 && court.maximum_x>0.0)
            return fail(37,"cycle court occupies the centre entrance");
        if (court.maximum_z>lot.footprint.depth*.5-1.0)
            return fail(37,"cycle court consumes street access apron");
        RoadRenderMesh complete;
        const ParcelLifeDressingBudget production{
            metroplex::graphics::ParcelLifeProductionMaxVertices,
            metroplex::graphics::ParcelLifeProductionMaxIndices,
            metroplex::graphics::ParcelLifeProductionMaxProps};
        const auto complete_metrics=append_parcel_life_dressing(
            complete,lot,building_for(sample.use),sample.seed,production);
        if (complete_metrics.family_count(ParcelLifePropFamily::SideCycleCourt)!=1U)
            return fail(37,"production budget drops selected cycle court");
        for (std::size_t i=sample.mesh.vertices.size();i<complete.vertices.size();++i) {
            const auto& vertex=complete.vertices[i];
            const auto p=local_xz(vertex,lot);
            if (vertex.position[1]>.08F && p[0]>court.minimum_x && p[0]<court.maximum_x &&
                p[1]>court.minimum_z && p[1]<court.maximum_z)
                return fail(37,"later furniture overlaps reserved cycle court");
        }
        auto occupied=metroplex::graphics::ParcelLifeDressingContext{};
        occupied.building_occupancy=lot.footprint;
        auto filtered=production;
        filtered.family_filter=ParcelLifePropFamily::SideCycleCourt;
        RoadRenderMesh blocked;
        if (append_parcel_life_dressing(blocked,lot,building_for(sample.use),
                sample.seed,filtered,0,occupied).props!=0U || !blocked.vertices.empty())
            return fail(37,"cycle court intersects full-lot building");
        auto tiny=lot;tiny.footprint.width=2;tiny.footprint.depth=2;
        RoadRenderMesh tiny_mesh;
        if (append_parcel_life_dressing(tiny_mesh,tiny,building_for(sample.use),
                sample.seed,filtered).props!=0U)
            return fail(37,"cycle court squeezed onto undersized lot");
    }

    const auto frontage_bounds = local_bounds(
        family_samples[static_cast<std::size_t>(ParcelLifePropFamily::BlockWall)].mesh,
        parcel_for(BuildingUse::Residential));
    const auto rear_bounds = local_bounds(
        family_samples[static_cast<std::size_t>(ParcelLifePropFamily::Tree)].mesh,
        parcel_for(family_samples[static_cast<std::size_t>(
            ParcelLifePropFamily::Tree)].use));
    if (frontage_bounds.minimum_z <= 0.0 || rear_bounds.maximum_z >= 0.0)
        return fail(17, "street/rear props do not follow the local +Z frontage contract");
    if (frontage_bounds.minimum_x < .90)
        return fail(36, "block wall obstructs the reserved entrance opening");
    const auto fence_bounds = local_bounds(
        family_samples[static_cast<std::size_t>(ParcelLifePropFamily::MeshFence)].mesh,
        parcel_for(BuildingUse::Residential));
    if (fence_bounds.maximum_x - fence_bounds.minimum_x > .20 ||
        fence_bounds.maximum_z - fence_bounds.minimum_z < 1.35 ||
        fence_bounds.maximum_z > 0.0)
        return fail(37, "residential mesh fence must follow the rear side boundary, not the entrance");

    // A realistic fitted central footprint leaves a side driveway on a normal
    // lot, but a 4x10 m lot has no legal space for a car. Verify both the
    // positive placement case and the narrow-lot rejection directly.
    ParcelLifeDressingBudget car_budget{};
    ParcelLifeDressingContext exact_context{};
    exact_context.building_occupancy = parcel.footprint;
    exact_context.building_occupancy->width = 13.0;
    exact_context.building_occupancy->depth = 16.0;
    for(const auto family:{ParcelLifePropFamily::ParkedKei,ParcelLifePropFamily::ParkedSedan}) {
        car_budget.family_filter=family;
        bool car_found = false;
        for (std::uint64_t seed = 1U; seed <= 16'384U && !car_found; ++seed) {
            RoadRenderMesh car_mesh{};
            const auto car_metrics = append_parcel_life_dressing(car_mesh, parcel,
                building, seed, car_budget, 0.0F, exact_context);
            if (car_metrics.family_count(family) == 0U) continue;
            for (const auto& vertex : car_mesh.vertices) {
                const auto local = local_xz(vertex, parcel);
                if (std::abs(local[0]) < 6.5 + exact_context.building_clearance - 0.001 &&
                    std::abs(local[1]) < 8.0 + exact_context.building_clearance - 0.001)
                    return fail(18, "parked vehicle entered the building clearance");
            }
            car_found = true;
        }
        if (!car_found) return fail(18, "normal lot could not place a legal side-driveway car");
    }

    // Large private parking courts should have a canopy that actually covers
    // a kei car, while the ordinary infill specimen remains a compact bay.
    auto parking_parcel=parcel;
    parking_parcel.footprint.width=24.0;
    parking_parcel.footprint.depth=28.0;
    parking_parcel.area=672.0;
    ParcelLifeDressingContext parking_context{};
    parking_context.building_occupancy=parking_parcel.footprint;
    parking_context.building_occupancy->width=10.0;
    parking_context.building_occupancy->depth=11.0;
    ParcelLifeDressingBudget carport_budget{};
    carport_budget.family_filter=ParcelLifePropFamily::Carport;
    bool full_carport_found=false;
    for(std::uint64_t seed=1U;seed<=512U && !full_carport_found;++seed) {
        RoadRenderMesh canopy_mesh{};
        const auto canopy_metrics=append_parcel_life_dressing(canopy_mesh,
            parking_parcel,building,seed,carport_budget,0.F,parking_context);
        if(canopy_metrics.family_count(ParcelLifePropFamily::Carport)==0U)continue;
        const auto canopy_bounds=local_bounds(canopy_mesh,parking_parcel);
        if(canopy_bounds.maximum_z-canopy_bounds.minimum_z<3.95)
            return fail(18,"large parking court retained a short carport roof");
        full_carport_found=true;
    }
    if(!full_carport_found)return fail(18,"large parking court could not place a carport");

    auto narrow_parcel = parcel;
    narrow_parcel.area = 40.0;
    narrow_parcel.footprint.width = 4.0;
    narrow_parcel.footprint.depth = 10.0;
    for(const auto family:{ParcelLifePropFamily::ParkedKei,ParcelLifePropFamily::ParkedSedan}) {
        car_budget.family_filter=family;
        for (std::uint64_t seed = 1U; seed <= 16'384U; ++seed) {
            RoadRenderMesh narrow_mesh{};
            const auto narrow_metrics = append_parcel_life_dressing(narrow_mesh,
                narrow_parcel, building, seed, car_budget);
            if (narrow_metrics.family_count(family) != 0U || !narrow_mesh.vertices.empty())
                return fail(19, "4x10 m lot placed a vehicle through its building");
        }
    }

    const auto busy_revision = parcel_life_dressing_revision(parcel, building);
    auto quiet_building = building;
    quiet_building.residential_occupancy = 20.0;
    const auto quiet_revision = parcel_life_dressing_revision(parcel, quiet_building);
    auto same_quiet_band = quiet_building;
    same_quiet_band.residential_occupancy = 22.0;
    if (busy_revision == quiet_revision ||
        quiet_revision != parcel_life_dressing_revision(parcel, same_quiet_band))
        return fail(26, "occupancy activity bands and dressing revision diverged");
    auto changed_capacity = building;
    changed_capacity.residential_capacity *= 2.0;
    changed_capacity.residential_occupancy *= 2.0;
    if (parcel_life_dressing_revision(parcel, changed_capacity) == busy_revision)
        return fail(27, "capacity change was absent from dressing revision");
    auto changed_lifecycle = building;
    changed_lifecycle.lifecycle = metroplex::building::BuildingLifecycleState::Abandoned;
    if (parcel_life_dressing_revision(parcel, changed_lifecycle) == busy_revision)
        return fail(28, "lifecycle change was absent from dressing revision");

    // The authored mesh revision must also observe dressing on buildings with
    // no published asset binding; those are the normal procedural-fallback
    // route, not an exceptional gallery-only case.
    metroplex::building::ParcelBuildingConfig revision_config{};
    revision_config.minimum_area = 20.0;
    revision_config.minimum_frontage = 4.0;
    revision_config.maximum_frontage = 24.0;
    metroplex::building::ParcelBuildingSystem revision_system(1U,
        revision_config);
    std::array<metroplex::building::ParcelFormationInput, 1U> formation{};
    formation[0].use_explicit_candidates = true;
    formation[0].candidates.push_back({parcel.footprint, 1U,
        BuildingUse::Residential, 1U, 1.0, 1.0, 0.0});
    if (revision_system.rebuild_dirty(formation) != 1U ||
        revision_system.parcels().size() != 1U)
        return fail(29, "could not form fallback revision test parcel");
    auto revision_prototype = building;
    revision_prototype.asset_id = 1U;
    revision_prototype.floor_area = parcel.area * 0.55 *
        static_cast<double>(revision_prototype.floor_count);
    const auto revision_building = revision_system.create_building(
        {revision_system.parcels().front().id,
            revision_system.parcels().front().generation},
        revision_prototype);
    if (revision_building.id == 0U ||
        revision_system.asset_binding(revision_building.id) != nullptr)
        return fail(30, "fallback revision test unexpectedly acquired an authored binding");
    const auto fallback_busy_revision = growable_building_mesh_revision(
        revision_system, nullptr, 0U);
    auto* fallback_building = revision_system.find(revision_building);
    if (fallback_building == nullptr) return fail(31, "fallback test building disappeared");
    fallback_building->residential_occupancy = 0.0;
    if (growable_building_mesh_revision(revision_system, nullptr, 0U) ==
        fallback_busy_revision)
        return fail(32, "fallback dressing change did not invalidate authored mesh");

    ParcelLifeDressingCache cache;
    auto cached_building = building;
    ParcelLifeDressingContext cached_context;
    ParcelLifeDressingBudget cached_budget;
    for (unsigned mutation = 0; mutation < 5; ++mutation) {
        if (mutation == 1) cached_building.residential_occupancy = 0.0;
        if (mutation == 2) cached_context.building_occupancy = parcel.footprint;
        if (mutation == 3) cached_budget.max_vertices = 0;
        if (mutation == 4) cached_context.building_mesh_present = false;
        const auto ground = static_cast<float>(mutation);
        cache.begin_update();
        const auto& value = cache.get(parcel, cached_building, 1234U, cached_budget,
            ground, cached_context, mutation);
        RoadRenderMesh oracle;
        const auto oracle_metrics = append_parcel_life_dressing(oracle, parcel,
            cached_building, 1234U, cached_budget, ground, cached_context);
        if (!meshes_equal(value.mesh, oracle) || value.metrics.props != oracle_metrics.props ||
            value.metrics.budget_rejected != oracle_metrics.budget_rejected)
            return fail(33, "cached dressing differs from uncached generation");
        (void)cache.get(parcel, cached_building, 1234U, cached_budget,
            ground, cached_context, mutation);
        if (cache.rebuilt() != 1 || cache.reused() != 1)
            return fail(34, "dressing invalidation/reuse failed");
        cache.end_update();
    }
    cache.begin_update(); cache.end_update();
    if (cache.size() != 0) return fail(35, "removed parcel retained cached mesh");

    // Exercise the exact production cap without a family filter. Coverage is
    // accumulated from natural use/seed selection, proving all 34 families are
    // reachable in the gameplay path rather than only through the gallery API.
    constexpr std::array<BuildingUse, 5U> uses{{BuildingUse::Residential,
        BuildingUse::Commercial, BuildingUse::Industrial, BuildingUse::Mixed,
        BuildingUse::Office}};
    std::array<bool, ParcelLifePropFamilyCount> naturally_seen{};
    std::size_t total_props = 0U;
    std::size_t sample_count = 0U;
    std::size_t maximum_props = 0U;
    std::size_t maximum_vertices = 0U;
    std::size_t maximum_indices = 0U;
    std::size_t total_rejections = 0U;
    const ParcelLifeDressingBudget production_budget{};
    const ParcelLifeDressingBudget selection_oracle{
        std::numeric_limits<std::size_t>::max(),
        std::numeric_limits<std::size_t>::max(),
        std::numeric_limits<std::size_t>::max()};
    for (const auto use : uses) {
        const auto production_parcel = parcel_for(use);
        auto production_building = building_for(use);
        // Commercial/industrial deliveries are exercised on real yard lots;
        // residential and other uses retain the ordinary 55% coverage fixture.
        if(use==BuildingUse::Commercial || use==BuildingUse::Industrial)
            production_building.floor_area=18.0*22.0*.40*production_building.floor_count;
        for (std::uint64_t seed = 1U; seed <= 512U; ++seed) {
            RoadRenderMesh oracle_mesh{};
            const auto oracle_metrics = append_parcel_life_dressing(oracle_mesh,
                production_parcel, production_building, seed, selection_oracle);
            RoadRenderMesh mesh{};
            const auto metrics = append_parcel_life_dressing(mesh,
                production_parcel, production_building, seed, production_budget);
            if (oracle_metrics.budget_rejected != 0U ||
                !metrics_match_mesh(oracle_metrics, oracle_mesh) ||
                !validate_mesh(oracle_mesh, production_parcel, 0.0F) ||
                metrics.budget_rejected != 0U ||
                !metrics_match_mesh(metrics, mesh) ||
                !validate_mesh(mesh, production_parcel, 0.0F) ||
                metrics.vertices > production_budget.max_vertices ||
                metrics.indices > production_budget.max_indices ||
                metrics.props > production_budget.max_props ||
                metrics.props != oracle_metrics.props ||
                metrics.vertices != oracle_metrics.vertices ||
                metrics.indices != oracle_metrics.indices ||
                metrics.family_counts != oracle_metrics.family_counts ||
                metrics.family_vertices != oracle_metrics.family_vertices ||
                metrics.family_indices != oracle_metrics.family_indices ||
                !meshes_equal(mesh, oracle_mesh)) {
                std::cerr<<"Production failure use="<<static_cast<unsigned>(use)<<" seed="<<seed
                    <<" v/i="<<metrics.vertices<<'/'<<metrics.indices
                    <<" oracle v/i="<<oracle_metrics.vertices<<'/'<<oracle_metrics.indices
                    <<" rejected="<<metrics.budget_rejected<<'/'<<oracle_metrics.budget_rejected
                    <<" valid="<<validate_mesh(mesh,production_parcel,0)<<'/'
                    <<validate_mesh(oracle_mesh,production_parcel,0)<<'\n';
                return fail(20, "production budget dropped a selected prop or broke the mesh contract");
            }
            for (std::size_t family = 0U; family < naturally_seen.size(); ++family)
                naturally_seen[family] = naturally_seen[family] ||
                    metrics.family_counts[family] != 0U;
            total_props += metrics.props;
            maximum_props = std::max(maximum_props, metrics.props);
            maximum_vertices = std::max(maximum_vertices, metrics.vertices);
            maximum_indices = std::max(maximum_indices, metrics.indices);
            total_rejections += metrics.budget_rejected;
            ++sample_count;
        }
    }
    for (std::size_t family = 0U; family < naturally_seen.size(); ++family) {
        if (!naturally_seen[family]) {
            std::cerr << "Not naturally reached: " << family_names[family] << '\n';
            return fail(21, "a family is unreachable under the gameplay budget");
        }
    }
    const double average_props = static_cast<double>(total_props) /
        static_cast<double>(sample_count);
    if (average_props < 0.5 || average_props > 8.0 ||
        maximum_props > production_budget.max_props || total_rejections != 0U)
        return fail(22, "natural parcel dressing density is implausible");

    bool tiny_rejected = false;
    for (std::uint64_t seed = 1U; seed <= 64U && !tiny_rejected; ++seed) {
        const ParcelLifeDressingBudget tiny{16U, 36U, 1U};
        RoadRenderMesh limited{};
        const auto metrics = append_parcel_life_dressing(limited, parcel,
            building, seed, tiny);
        if (metrics.vertices > tiny.max_vertices || metrics.indices > tiny.max_indices ||
            metrics.props > tiny.max_props) return fail(23, "tiny budget was exceeded");
        tiny_rejected = metrics.budget_rejected != 0U;
    }
    if (!tiny_rejected) return fail(24, "tiny budget did not exercise rejection");

    // Manual props share production material/geometry, but must have an exact
    // pivot, preserve rotation and never mutate any procedurally dressed lot.
    std::vector<metroplex::world::PlacedProp> manual;
    for (unsigned kind=0; kind<=static_cast<unsigned>(metroplex::world::PropKind::Boardwalk); ++kind) {
        if (!metroplex::world::place_prop(manual, static_cast<metroplex::world::PropKind>(kind),
            kind*5.0, 20, .75)) return fail(50, "manual placement failed");
        const auto mesh = build_placed_prop_mesh(manual.back(), 3.0F);
        if (mesh.vertices.empty() || mesh.indices.empty() || mesh.vertices.size() > 2500 ||
            mesh.structural_values.size()!=mesh.vertices.size()) return fail(51, "invalid manual mesh budget");
        if (manual.back().kind==metroplex::world::PropKind::Driftwood && mesh.vertices.size()<60U)
            return fail(51,"manual driftwood must retain its rounded branching limbs");
        for (const auto index : mesh.indices) if (index>=mesh.vertices.size()) return fail(52,"manual index out of range");
        float bottom=100;
        for (const auto& v:mesh.vertices) {
            if (!std::isfinite(v.position[0]) || v.position[1]<2.999F) return fail(53,"manual prop floats below pivot");
            bottom=std::min(bottom,v.position[1]);
        }
        if (std::abs(bottom-3)>1e-4F) return fail(54,"manual prop is not grounded");
        const auto preview=build_placed_prop_mesh(manual.back(),3.0F,true,false);
        if (preview.indices!=mesh.indices || preview.vertices[0].color[0]==mesh.vertices[0].color[0])
            return fail(55,"manual invalid preview not tinted");
    }
    if (!metroplex::world::valid_props(manual) ||
        metroplex::world::place_prop(manual,metroplex::world::PropKind::Bench,0,20,0) ||
        metroplex::world::place_prop(manual,metroplex::world::PropKind::Bench,
            std::numeric_limits<double>::quiet_NaN(),0,0)) return fail(56,"manual validation failed");
    auto duplicate=manual; duplicate.push_back(manual.front());
    if (metroplex::world::valid_props(duplicate)) return fail(57,"duplicate prop ID accepted");
    const auto hit=metroplex::world::nearest_prop(manual,10,20);
    if (!hit || *hit!=2) return fail(58,"manual removal picking failed");
    manual.erase(manual.begin()+static_cast<std::ptrdiff_t>(*hit));
    if (metroplex::world::nearest_prop(manual,10,20)) return fail(59,"removed prop remains");
    std::vector<metroplex::world::PlacedProp> full(metroplex::world::maximum_placed_props);
    for (std::size_t i=0;i<full.size();++i) full[i]={i+1,metroplex::world::PropKind::Bench,
        static_cast<double>(i)*4,0,0};
    if (!metroplex::world::valid_props(full) || metroplex::world::place_prop(full,
        metroplex::world::PropKind::Bench,10000,0,0)) return fail(60,"prop count limit failed");
    full.push_back({10000,metroplex::world::PropKind::Bench,10000,0,0});
    if (metroplex::world::valid_props(full)) return fail(61,"oversize prop save accepted");

    using namespace metroplex::world;
    const auto row = plan_prop_row(PropKind::Bench,0,0,10,0,3,.5,false);
    if (row.size()!=4 || row.back().x!=9 || row.back().rotation!=.5)
        return fail(62,"row spacing or rotation stretched");
    const auto diagonal = plan_prop_row(PropKind::Tree,0,0,-6,8,2,0,true);
    if (diagonal.size()!=6 || std::abs(diagonal.back().rotation-std::atan2(8.,-6.))>1e-9)
        return fail(63,"aligned row heading failed");
    for (std::size_t i=1;i<diagonal.size();++i)
        if (std::abs(std::hypot(diagonal[i].x-diagonal[i-1].x,diagonal[i].z-diagonal[i-1].z)-2)>1e-9)
            return fail(64,"diagonal spacing failed");
    if (plan_prop_row(PropKind::Bench,1,1,1,1,3,0,true).size()!=1 ||
        plan_prop_row(PropKind::Bench,0,0,127,0,1,0,true).size()!=128 ||
        !plan_prop_row(PropKind::Bench,0,0,128,0,1,0,true).empty() ||
        !plan_prop_row(PropKind::Bench,0,0,10,0,0,0,true).empty() ||
        !plan_prop_row(PropKind::Bench,0,0,std::numeric_limits<double>::infinity(),0,1,0,true).empty())
        return fail(65,"row boundaries failed");
    std::vector<PlacedProp> batch;
    if (!place_prop_batch(batch,row) || batch.size()!=4 || !valid_props(batch))
        return fail(66,"row transaction failed");
    auto conflict=row; conflict[0].x=100; // First is clear; second collides.
    if (place_prop_batch(batch,conflict) || batch.size()!=4 || batch.front().x!=0)
        return fail(67,"failed row left partial objects");
    if (place_prop_batch(full,row)) return fail(68,"row exceeded total limit");

    // Inspector density changes invalidate geometry without removing durable
    // yard/entrance paving. Restoring defaults must restore deterministic props.
    {
        const auto tuning_parcel=parcel_for(BuildingUse::Residential);
        const auto tuning_building=building_for(BuildingUse::Residential);
        metroplex::graphics::ParcelLifeDressingCache tuning_cache;
        tuning_cache.begin_update();
        const auto baseline=tuning_cache.get(tuning_parcel,tuning_building,91,{},0,{},0).mesh;
        tuning_cache.end_update();
        const auto default_revision=metroplex::graphics::city_detail_tuning_revision();
        auto older=tuning_building;
        older.age_ticks=255;
        if(metroplex::graphics::parcel_life_dressing_revision(tuning_parcel,older)!=
            metroplex::graphics::parcel_life_dressing_revision(tuning_parcel,tuning_building))
            return fail(73,"age within one maturity band invalidated geometry");
        older.age_ticks=256;
        if(metroplex::graphics::parcel_life_dressing_revision(tuning_parcel,older)==
            metroplex::graphics::parcel_life_dressing_revision(tuning_parcel,tuning_building))
            return fail(74,"age maturity transition retained stale geometry");
        metroplex::graphics::set_city_detail_tuning({0,1,1,.14F});
        tuning_cache.begin_update();
        const auto& sparse=tuning_cache.get(tuning_parcel,tuning_building,91,{},0,{},0);
        if(tuning_cache.rebuilt()!=1) return fail(69,"Inspector density retained stale tuning_parcel cache");
        for(std::size_t family=0;family<ParcelLifePropFamilyCount;++family) {
            const auto f=static_cast<ParcelLifePropFamily>(family);
            const bool surface=f==ParcelLifePropFamily::ResidentialGravel || f==ParcelLifePropFamily::ResidentialDriveway ||
                f==ParcelLifePropFamily::PavedForecourt || f==ParcelLifePropFamily::IndustrialYard;
            if(!surface && sparse.metrics.family_counts[family]!=0)return fail(70,"zero density retains small props");
        }
        if(sparse.mesh.vertices.empty())return fail(71,"zero density removed permanent yard paving");
        tuning_cache.end_update();
        metroplex::graphics::set_city_detail_tuning({});
        tuning_cache.begin_update();
        const auto& restored=tuning_cache.get(tuning_parcel,tuning_building,91,{},0,{},0).mesh;
        if(restored.indices!=baseline.indices || restored.vertices.size()!=baseline.vertices.size() ||
            metroplex::graphics::city_detail_tuning_revision()!=default_revision)
            return fail(72,"restoring Inspector density changed deterministic geometry");
        tuning_cache.end_update();
    }

    // Distance-band density changes only optional objects. It must invalidate
    // cached lots while keeping permanent ground coverage/material identical.
    {
        const auto density_parcel=parcel_for(BuildingUse::Residential);
        const auto density_building=building_for(BuildingUse::Residential);
        metroplex::graphics::ParcelLifeDressingCache density_cache;
        metroplex::graphics::ParcelLifeDressingContext density_context{};
        density_context.detail_density=0.F;
        density_cache.begin_update();
        const auto ground_only=density_cache.get(density_parcel,density_building,91,{},0,density_context,0);
        density_cache.end_update();
        density_context.detail_density=2.F;
        density_cache.begin_update();
        const auto dense=density_cache.get(density_parcel,density_building,91,{},0,density_context,0);
        if(density_cache.rebuilt()!=1)return fail(75,"distance-band density did not invalidate lot cache");
        const auto ground_vertices=[](const RoadRenderMesh& mesh) {
            std::vector<RoadRenderVertex> result;
            for(const auto& vertex:mesh.vertices)
                if(metroplex::graphics::is_parcel_ground_surface(254,vertex.road_profile,vertex.asset_material))result.push_back(vertex);
            return result;
        };
        // Optional cycle courts carry their own paving, so comparing every
        // ground-tagged vertex would conflate an optional object with the
        // property's durable base. Isolate the four permanent surface families.
        RoadRenderMesh sparse_surfaces,dense_surfaces;
        for(const auto family:{ParcelLifePropFamily::ResidentialGravel,ParcelLifePropFamily::ResidentialDriveway,
            ParcelLifePropFamily::PavedForecourt,ParcelLifePropFamily::IndustrialYard}) {
            ParcelLifeDressingBudget surface_budget{};surface_budget.family_filter=family;
            density_context.detail_density=0;
            const auto sparse_surface_metrics=append_parcel_life_dressing(sparse_surfaces,density_parcel,density_building,91,surface_budget,0,density_context);
            density_context.detail_density=2;
            const auto dense_surface_metrics=append_parcel_life_dressing(dense_surfaces,density_parcel,density_building,91,surface_budget,0,density_context);
            if(sparse_surface_metrics.props!=dense_surface_metrics.props || sparse_surface_metrics.budget_rejected!=0 || dense_surface_metrics.budget_rejected!=0)
                return fail(76,"distance density changed permanent surface count/budget");
        }
        const auto sparse_ground=ground_vertices(sparse_surfaces),dense_ground=ground_vertices(dense_surfaces);
        if(sparse_ground.empty()||sparse_ground.size()!=dense_ground.size())return fail(76,"distance density changed ground coverage");
        for(std::size_t i=0;i<sparse_ground.size();++i)
            if(!std::equal(std::begin(sparse_ground[i].position),std::end(sparse_ground[i].position),std::begin(dense_ground[i].position)) || sparse_ground[i].asset_material!=dense_ground[i].asset_material)
                return fail(77,"distance density changed ground geometry or material");
        if(dense.mesh.vertices.size()<=ground_only.mesh.vertices.size())return fail(78,"distance density did not add optional props");
        density_cache.end_update();
    }

    {
        auto historical=building_for(BuildingUse::Residential);
        auto recent=historical;
        historical.construction_year=1950;recent.construction_year=2000;
        const auto era_parcel=parcel_for(BuildingUse::Residential);
        if(metroplex::graphics::parcel_life_dressing_revision(era_parcel,historical)==
           metroplex::graphics::parcel_life_dressing_revision(era_parcel,recent))
            return fail(82,"saved construction year did not invalidate dressing");
        ParcelLifeDressingBudget era_budget{};era_budget.family_filter=ParcelLifePropFamily::BlockWall;
        bool compared=false;
        for(std::uint64_t seed=1;seed<=128&&!compared;++seed) {
            RoadRenderMesh old_mesh,new_mesh;
            const auto old_metrics=append_parcel_life_dressing(old_mesh,era_parcel,historical,seed,era_budget);
            const auto new_metrics=append_parcel_life_dressing(new_mesh,era_parcel,recent,seed,era_budget);
            if(old_metrics.props==0||new_metrics.props==0)continue;
            compared=true;
            if(old_mesh.vertices.size()==new_mesh.vertices.size())return fail(83,"construction era kept identical boundary geometry");
        }
        if(!compared)return fail(84,"construction era fixture did not emit boundaries");
    }

    // Compact terrace backland must still retain a durable street entrance,
    // follow ground height and invalidate already cached hardscape geometry.
    for(const auto use:{BuildingUse::Residential,BuildingUse::Office}) {
        auto site=parcel_for(use);site.footprint={0,0,16,18,.37};
        auto entity=building_for(use);entity.floor_count=use==BuildingUse::Residential?2:5;
        ParcelLifeDressingContext context;
        context.building_occupancy=site.footprint;
        context.building_occupancy->width=8;context.building_occupancy->depth=8;
        context.ground_boundary=parcel_ground::corners(site.footprint);
        context.sample_ground_height=[](double,double){return 0.F;};
        ParcelLifeDressingBudget budget;budget.family_filter=use==BuildingUse::Residential ?
            ParcelLifePropFamily::ResidentialDriveway:ParcelLifePropFamily::PavedForecourt;
        bool checked=false;
        for(std::uint64_t seed=1;seed<32&&!checked;++seed) {
            ParcelLifeDressingCache backland_cache;backland_cache.begin_update();
            (void)backland_cache.get(site,entity,seed,budget,0,context,1);
            context.landscaped_backland=true;
            const auto planted=backland_cache.get(site,entity,seed,budget,0,context,1);
            if(backland_cache.rebuilt()!=2)return fail(98,"planted backland reused a hardscape cache entry");
            context.landscaped_backland=false;
            if(planted.metrics.props==0)continue;
            bool service_strip=false,entrance=false;
            for(const auto& vertex:planted.mesh.vertices) {
                if(!metroplex::graphics::is_parcel_ground_surface(254,vertex.road_profile,vertex.asset_material))continue;
                const auto material=vertex.asset_material&0x7fU;
                service_strip|=material==parcel_life_ground_gravel_02_texture ||
                    material==parcel_life_ground_compacted_earth_texture;
                if(use==BuildingUse::Residential&&material==parcel_life_ground_weedy_soil_texture)
                    return fail(103,"compact housing regained a uniform lawn backland");
                entrance|=(vertex.asset_material&0x7fU)==parcel_life_ground_concrete_texture;
                if(vertex.position[1]<0 || vertex.position[1]>.10F)
                    return fail(99,"planted ground became a raised platform");
                if(!parcel_ground::contains(context.ground_boundary,{vertex.position[0],vertex.position[2]}))
                    return fail(100,"planted surface escaped its rotated property");
            }
            if(!entrance || (use==BuildingUse::Residential&&!service_strip) ||
                (use==BuildingUse::Office&&(planted.mesh.vertices.front().asset_material&0x7fU)!=
                    parcel_life_ground_concrete_texture))
                return fail(101,"terrace site lost its rear service strip or urban paved forecourt");
            checked=true;
        }
        if(!checked)return fail(102,"planted terrace surface did not generate");
    }

    // Domestic/storefront pots are available beyond office planters and remain
    // a small bounded prop under the production family/entrance checks.
    for(const auto use:{BuildingUse::Residential,BuildingUse::Commercial}) {
        bool found_pot=false;
        ParcelLifeDressingBudget pot_budget{};
        pot_budget.family_filter=ParcelLifePropFamily::Planter;
        for(std::uint64_t seed=1;seed<=128 && !found_pot;++seed) {
            RoadRenderMesh pot_mesh;
            const auto pot_metrics=append_parcel_life_dressing(pot_mesh,parcel_for(use),building_for(use),seed,pot_budget);
            if(pot_metrics.props==0)continue;
            found_pot=true;
            if(pot_mesh.vertices.empty()||pot_mesh.vertices.size()>400||pot_mesh.indices.size()>1600)
                return fail(79,"domestic pot exceeds bounded geometry");
            for(const auto& vertex:pot_mesh.vertices)
                if(!metroplex::graphics::is_optional_city_prop(254,vertex.road_profile,vertex.asset_material))
                    return fail(80,"domestic pot lacks optional prop fade");
        }
        if(!found_pot)return fail(81,"domestic/storefront pot family unavailable");
    }

    // A narrow station-side shop must retain useful frontage details without
    // obstructing its door or stacking unrelated props at one random point.
    // Filtered families preserve the same layout reservations as the combined
    // mesh, so their bounds can verify that the selected objects remain apart.
    for(const double rotation:{0.,.43}) {
        auto shop=parcel_for(BuildingUse::Commercial);
        shop.footprint={0,0,7,12,rotation};shop.area=84;
        auto shop_building=building_for(BuildingUse::Commercial);
        ParcelLifeDressingContext shop_context;
        auto occupied=shop.footprint;
        occupied.center_x=.7*std::sin(rotation);
        occupied.center_z=-.7*std::cos(rotation);
        occupied.width=6;occupied.depth=9;
        shop_context.building_occupancy=occupied;
        shop_context.ground_boundary=parcel_ground::corners(shop.footprint);
        constexpr std::array families{ParcelLifePropFamily::VendingMachine,
            ParcelLifePropFamily::BannerFlag,ParcelLifePropFamily::SandwichBoard,
            ParcelLifePropFamily::SmallBin};
        std::array<bool,families.size()> reached{};
        for(std::uint64_t seed=1;seed<=64;++seed) {
            std::vector<LocalBounds> frontages;
            for(std::size_t family=0;family<families.size();++family) {
                ParcelLifeDressingBudget filter;filter.family_filter=families[family];
                RoadRenderMesh detail;
                const auto metrics=append_parcel_life_dressing(detail,shop,shop_building,
                    seed,filter,0,shop_context);
                if(metrics.props==0)continue;
                reached[family]=true;
                if(metrics.props!=1 || metrics.budget_rejected!=0 || !validate_mesh(detail,shop,0))
                    return fail(105,"compact shop frontage escaped its parcel or mesh budget");
                const auto bounds=local_bounds(detail,shop);
                if(bounds.minimum_z<4.05 ||
                    (bounds.minimum_x<.875 && bounds.maximum_x>-.875))
                    return fail(106,"compact shop frontage obstructs its building or doorway");
                for(const auto& previous:frontages)
                    if(bounds.minimum_x<previous.maximum_x-.001 && bounds.maximum_x>previous.minimum_x+.001 &&
                        bounds.minimum_z<previous.maximum_z-.001 && bounds.maximum_z>previous.minimum_z+.001)
                        return fail(107,"compact shop details overlap one another");
                frontages.push_back(bounds);
            }
        }
        if(std::any_of(reached.begin(),reached.end(),[](bool value){return !value;}))
            return fail(108,"compact shop lost a common street-life family");
    }

    // Dense detached-house gaps use gravel/earth while retaining the same
    // bounded five-quad access plan. Explicit user grass overrides still win.
    {
        auto home=parcel_for(BuildingUse::Residential);
        home.footprint={0,0,7,12,.31};home.area=84;
        auto resident=building_for(BuildingUse::Residential);resident.floor_count=2;
        ParcelLifeDressingBudget filter;filter.family_filter=ParcelLifePropFamily::ResidentialDriveway;
        bool checked=false;
        for(std::uint64_t seed=1;seed<=32;++seed) {
            RoadRenderMesh ground;
            const auto metrics=append_parcel_life_dressing(ground,home,resident,seed,filter);
            if(metrics.props==0)continue;
            checked=true;
            const auto texture=ground.vertices.front().asset_material&parcel_life_ground_texture_mask;
            if((texture!=parcel_life_ground_gravel_02_texture &&
                    texture!=parcel_life_ground_compacted_earth_texture) || metrics.vertices>44 ||
                !validate_mesh(ground,home,0))
                return fail(109,"compact house backland regained lawn or exceeded existing geometry");
            ParcelLifeDressingContext grass;grass.surface_override=metroplex::building::ParcelSurfaceOverride::Grass;
            RoadRenderMesh explicit_grass;
            (void)append_parcel_life_dressing(explicit_grass,home,resident,seed,filter,0,grass);
            if(explicit_grass.vertices.empty() ||
                (explicit_grass.vertices.front().asset_material&parcel_life_ground_texture_mask)!=parcel_life_ground_weedy_soil_texture)
                return fail(110,"compact house ignored an explicit grass surface override");
        }
        if(!checked)return fail(111,"compact house ground regression did not exercise a surface");
    }

    if (gallery_path.has_value() && !write_gallery(*gallery_path, family_samples))
        return fail(25, "could not write deterministic SVG gallery");

    std::cout << "Parcel-life families=34 natural_samples=" << sample_count
        << " average_props=" << std::fixed << std::setprecision(2) << average_props
        << " max_props=" << maximum_props << " max_vertices=" << maximum_vertices
        << " max_indices=" << maximum_indices << " budget_rejections=" <<
        total_rejections;
    if (gallery_path.has_value()) std::cout << " gallery=" << gallery_path->string();
    std::cout << '\n';
    return 0;
}
