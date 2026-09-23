#include "engine/graphics/metro_view.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/terrain_material.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace metroplex;
using Interval = std::pair<double, double>;
using Sections = std::vector<std::vector<Interval>>;
constexpr std::array<double, 3> section_z{704.25, 3001.25, 4960.25};
// Shared-edge fans may approximate a curved shoreline with different chords.
// Bound that geometric error in world metres, independently of zoom scale.
constexpr double maximum_lod_shift = 0.25;
constexpr double maximum_authority_error = 0.30;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool water_vertex(std::uint8_t visual) {
    bool near = false;
    terrain::WaterBodyType type{};
    float proximity = 1.0F, curvature = 0.0F;
    terrain::unpack_terrain_visual(visual, near, type, proximity, curvature);
    return near && proximity == 0.0F;
}

// Intersect actual rendered water triangles, not another sampler or an
// implementation-equivalent reconstruction of the tessellation algorithm.
std::vector<Interval> wet_intervals(const graphics::MetroOverviewMesh& mesh,
    double z, double minimum_x, double maximum_x) {
    std::vector<Interval> result;
    const auto& vertices = mesh.terrain.vertices;
    require(mesh.terrain_visual.size() == vertices.size(), "missing terrain material identity");
    require(mesh.core_index_count <= mesh.terrain.indices.size(), "invalid core range");
    for (std::size_t i = 0; i + 2U < mesh.core_index_count; i += 3U) {
        std::array<std::uint32_t, 3> ids{
            mesh.terrain.indices[i], mesh.terrain.indices[i + 1U], mesh.terrain.indices[i + 2U]};
        if (!std::all_of(ids.begin(), ids.end(), [&](auto id) {
                return id < vertices.size() && water_vertex(mesh.terrain_visual[id]);
            })) continue;
        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();
        for (std::size_t edge = 0; edge < ids.size(); ++edge) {
            const auto& a = vertices[ids[edge]].position;
            const auto& b = vertices[ids[(edge + 1U) % ids.size()]].position;
            if (z < std::min(a[2], b[2]) || z > std::max(a[2], b[2])) continue;
            if (a[2] == b[2]) {
                if (z == a[2]) { low = std::min({low, double(a[0]), double(b[0])});
                    high = std::max({high, double(a[0]), double(b[0])}); }
                continue;
            }
            const double t = (z - a[2]) / (double(b[2]) - a[2]);
            const double x = a[0] + t * (double(b[0]) - a[0]);
            low = std::min(low, x); high = std::max(high, x);
        }
        low = std::max(low, minimum_x); high = std::min(high, maximum_x);
        if (high - low > 1e-6) result.emplace_back(low, high);
    }
    std::sort(result.begin(), result.end());
    std::vector<Interval> united;
    for (const auto& interval : result) {
        if (united.empty() || interval.first > united.back().second + 0.001)
            united.push_back(interval);
        else united.back().second = std::max(united.back().second, interval.second);
    }
    return united;
}

Sections sections(const graphics::MetroOverviewMesh& mesh) {
    Sections result;
    for (const double z : section_z) {
        const double river = terrain::hachiyo_river_x(z);
        result.push_back(wet_intervals(mesh, z, river - 180.0, river + 180.0));
        const double coast = terrain::hachiyo_coast_x(z);
        result.push_back(wet_intervals(mesh, z, coast - 180.0, coast + 180.0));
    }
    return result;
}

void same_sections(const Sections& actual, const Sections& expected) {
    require(actual.size() == expected.size(), "cross-section count changed");
    for (std::size_t section = 0; section < actual.size(); ++section) {
        if (actual[section].size() != expected[section].size()) {
            std::cerr << "section=" << section << " intervals=" << actual[section].size()
                << " expected=" << expected[section].size() << '\n';
            throw std::runtime_error("zoom/focus changed water connectivity");
        }
        for (std::size_t i = 0; i < actual[section].size(); ++i) {
            const auto& a = actual[section][i]; const auto& b = expected[section][i];
            if (std::abs(a.first - b.first) > maximum_lod_shift ||
                std::abs(a.second - b.second) > maximum_lod_shift) {
                std::cerr << "section=" << section << " actual=" << a.first << ',' << a.second
                    << " expected=" << b.first << ',' << b.second << '\n';
                throw std::runtime_error("zoom/focus moved rendered shoreline");
            }
        }
    }
}

Sections all_views(const terrain::TerrainHeightfield& field, bool edited) {
    Sections baseline;
    const auto content = field.render_content_hash();
    std::array<std::array<double, 3>, section_z.size()> authoritative_shores{};
    const auto shore = [&](double first, double last, double z) {
        const auto wet = [&](double x) {
            return field.sample_render_height(x, z) <= terrain::hachiyo_water_level + 0.02;
        };
        const bool first_wet = wet(first);
        require(first_wet != wet(last), "authority root is not bracketed");
        for (unsigned iteration = 0; iteration < 40U; ++iteration) {
            const double middle = (first + last) * 0.5;
            if (wet(middle) == first_wet) first = middle; else last = middle;
        }
        return (first + last) * 0.5;
    };
    for (std::size_t i = 0; i < section_z.size(); ++i) {
        const double z = section_z[i], river = terrain::hachiyo_river_x(z);
        const double coast = terrain::hachiyo_coast_x(z);
        // Keep brackets outside the intentionally edited central island.
        authoritative_shores[i] = {shore(river - 180.0, river - 25.0, z),
            shore(river + 25.0, river + 180.0, z), shore(coast - 180.0, coast + 180.0, z)};
    }
    for (const auto band : {graphics::MetroZoomBand::Close, graphics::MetroZoomBand::Block,
        graphics::MetroZoomBand::District, graphics::MetroZoomBand::City,
        graphics::MetroZoomBand::Metropolitan}) {
        for (const bool coarse : {false, true}) for (const bool moved : {false, true}) {
            const transport::RoadWorldPosition focus{5500.0 + (moved ? 13.0 : 0.0),
                3000.0 + (moved ? 17.0 : 0.0)};
            const auto mesh = graphics::build_metro_overview(field, nullptr, nullptr,
                band, nullptr, focus, false, {}, coarse);
            const auto current = sections(mesh);
            std::cout << "band=" << graphics::metro_zoom_band_name(band) << " coarse=" << coarse
                << " moved=" << moved << " edited=" << edited << '\n';
            for (std::size_t i = 0; i < current.size(); ++i) {
                const std::size_t expected_count = edited && i == 2U ? 2U : 1U;
                require(current[i].size() == expected_count, "river/coast or edited dry island missing");
            }
            for (std::size_t i = 0; i < section_z.size(); ++i) {
                require(std::abs(current[i * 2U].front().first - authoritative_shores[i][0]) <= maximum_authority_error &&
                    std::abs(current[i * 2U].back().second - authoritative_shores[i][1]) <= maximum_authority_error &&
                    std::abs(current[i * 2U + 1U].front().first - authoritative_shores[i][2]) <= maximum_authority_error,
                    "rendered shoreline departed from authoritative terrain contour");
            }
            if (edited) {
                const double center = terrain::hachiyo_river_x(section_z[1]);
                require(current[2][0].second < center - 4.0 && current[2][1].first > center + 4.0,
                    "raised island is covered by distant water");
            }
            if (baseline.empty()) baseline = current;
            else same_sections(current, baseline);
        }
    }
    require(field.render_content_hash() == content, "view generation mutated terrain authority");
    return baseline;
}

void resident_views(terrain::TerrainHeightfield& field, const Sections& far, bool edited) {
    const auto content = field.render_content_hash();
    // Only narrow cross-section strips need residency. Include neighbouring
    // rows so normals and shoreline intersections have their real halo.
    for (const double z : section_z) for (const double center : {
        terrain::hachiyo_river_x(z), terrain::hachiyo_coast_x(z)}) {
        const auto first = field.page_coord(center - 192.0, z);
        const auto last = field.page_coord(center + 192.0, z);
        for (auto pz = first.z - 1; pz <= first.z + 1; ++pz)
            for (auto px = first.x; px <= last.x; ++px)
                field.ensure_resident({px, pz});
    }
    Sections finest;
    constexpr double surface_y = terrain::hachiyo_water_level + 0.02;
    for (const auto step : {1U, 4U, 8U}) {
        graphics::TerrainRenderPageCache cache;
        (void)cache.synchronize(field, nullptr, step, 1U, 0U);
        require(!cache.has_pending_layout() && !cache.pages().empty(), "resident terrain layout incomplete");
        graphics::MetroOverviewMesh near;
        std::size_t wet_vertices = 0U, dry_vertices = 0U;
        for (const auto* page : cache.pages()) {
            require(page->visual_values.size() == page->mesh.vertices.size(), "resident material identity missing");
            const auto base = static_cast<std::uint32_t>(near.terrain.vertices.size());
            for (std::size_t i = 0; i < page->mesh.vertices.size(); ++i) {
                const auto& vertex = page->mesh.vertices[i];
                const bool wet = water_vertex(page->visual_values[i]);
                // terrain.hlsl owns water only when depth > -1.5 and the
                // packed material is water. A uniform material per triangle
                // makes that classification independent of interpolation.
                if (wet) {
                    ++wet_vertices;
                    require(vertex.water_depth >= 0.0F &&
                        std::abs(vertex.position[1] - surface_y) < .0001 &&
                        vertex.normal[0] == 0.0F && vertex.normal[1] == 1.0F && vertex.normal[2] == 0.0F,
                        "resident shader water ownership/height differs from far surface");
                    const double expected_depth = std::max(0.0, surface_y -
                        field.sample_render_height(vertex.position[0], vertex.position[2]));
                    require(std::abs(vertex.water_depth - expected_depth) < .002,
                        "resident water depth ignored edited authority");
                } else {
                    ++dry_vertices;
                    bool near_water = false; terrain::WaterBodyType type{};
                    float proximity = 0.0F, curvature = 0.0F;
                    terrain::unpack_terrain_visual(page->visual_values[i], near_water, type, proximity, curvature);
                    require(!near_water && vertex.water_depth < 0.0F,
                        "resident dry vertex can enter shader water branch");
                }
            }
            for (std::size_t i = 0; i + 2U < page->mesh.indices.size(); i += 3U) {
                const auto a = page->mesh.indices[i], b = page->mesh.indices[i + 1U], c = page->mesh.indices[i + 2U];
                require(a < page->visual_values.size() && b < page->visual_values.size() && c < page->visual_values.size(),
                    "resident triangle index outside page");
                require(water_vertex(page->visual_values[a]) == water_vertex(page->visual_values[b]) &&
                    water_vertex(page->visual_values[a]) == water_vertex(page->visual_values[c]),
                    "resident triangle interpolates across wet/dry ownership");
            }
            near.terrain.vertices.insert(near.terrain.vertices.end(), page->mesh.vertices.begin(), page->mesh.vertices.end());
            near.terrain_visual.insert(near.terrain_visual.end(), page->visual_values.begin(), page->visual_values.end());
            for (const auto index : page->mesh.indices) near.terrain.indices.push_back(base + index);
        }
        require(wet_vertices > 0U && dry_vertices > 0U, "resident fixture omitted wet or dry surface");
        near.core_index_count = near.terrain.indices.size();
        const auto current = sections(near);
        std::cout << "resident step=" << step << " edited=" << edited << '\n';
        same_sections(current, far);
        if (finest.empty()) finest = current; else same_sections(current, finest);
        // Probe actual triangle coverage against the authoritative predicate,
        // excluding only the explicit 0.30 m curved-edge approximation band.
        for (std::size_t section = 0; section < current.size(); ++section) {
            const double z = section_z[section / 2U];
            const double center = section % 2U == 0U ? terrain::hachiyo_river_x(z) : terrain::hachiyo_coast_x(z);
            for (unsigned sample = 1U; sample < 1440U; ++sample) {
                const double x = center - 180.0 + sample * .25;
                bool boundary = false, rendered_wet = false;
                for (const auto& interval : current[section]) {
                    boundary |= std::abs(x - interval.first) <= maximum_authority_error ||
                        std::abs(x - interval.second) <= maximum_authority_error;
                    rendered_wet |= x >= interval.first && x <= interval.second;
                }
                if (!boundary) require(rendered_wet == (field.sample_render_height(x, z) <= surface_y),
                    "resident triangle coverage disagrees with authoritative water predicate");
            }
        }
    }
    require(field.render_content_hash() == content, "resident LOD changed saved terrain authority");
}
}

int main() {
    try {
        terrain::TerrainConfig config;
        config.generator_version = terrain::terrain_generator_hachiyo_version;
        config.fixture = terrain::TerrainFixture::RiverValley;
        config.water_level = terrain::hachiyo_water_level;
        terrain::TerrainHeightfield field(config);
        require(field.edited_page_coords().empty(), "unedited terrain reports edited pages");
        const auto unedited = all_views(field, false);
        resident_views(field, unedited, false);
        const double x = terrain::hachiyo_river_x(section_z[1]), z = section_z[1];
        field.update_residency(x, z, 1U);
        require(field.edited_page_coords().empty(), "residency was mistaken for an edit");
        const auto edit = terrain::apply_terrain_brush(field,
            {terrain::TerrainEditOperation::Flatten, x, z, 8.0, 1.0, 8.0,
                terrain::TerrainBrushFalloff::Constant});
        require(edit.success, "island terrain edit failed");
        const auto coords = field.edited_page_coords();
        require(!coords.empty() && std::adjacent_find(coords.begin(), coords.end()) == coords.end(),
            "edited coordinate enumeration missing or duplicated");
        require(std::is_sorted(coords.begin(), coords.end(), [](const auto& a, const auto& b) {
            return a.z != b.z ? a.z < b.z : a.x < b.x;
        }), "edited coordinates are not deterministic");
        const auto edited = all_views(field, true);
        resident_views(field, edited, true);
        const auto saved = field.capture_persistent_state();
        require(saved.edited_pages.size() == coords.size(), "coordinate API lost saved edits");
        for (std::size_t i = 0; i < coords.size(); ++i) {
            require(saved.edited_pages[i].coord == coords[i], "saved coordinate order differs");
            require(field.release(coords[i]), "edited page eviction failed");
        }
        require(field.edited_page_coords() == coords, "eviction lost edited coordinates");
        const auto stored = graphics::build_metro_overview(field, nullptr, nullptr,
            graphics::MetroZoomBand::Metropolitan, nullptr, {5513.0, 3017.0}, false, {}, true);
        same_sections(sections(stored), edited);
        terrain::TerrainHeightfield restored(config);
        std::string error;
        require(restored.restore_persistent_state(saved, &error), "terrain persistence roundtrip failed");
        require(restored.config() == config && restored.edited_page_coords() == coords,
            "restore changed V5 authority or edited coordinates");
        const auto roundtrip = graphics::build_metro_overview(restored, nullptr, nullptr,
            graphics::MetroZoomBand::Close, nullptr, {5500.0, 3000.0}, false, {}, false);
        same_sections(sections(roundtrip), edited);
        std::cout << "V5 rendered river/coast continuity and persistent edited islands passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
