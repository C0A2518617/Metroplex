#include "tools/benchmark/terrain_blueprint_report.h"

#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace metroplex::benchmark {
namespace {

using Pixel = std::array<std::uint8_t, 3U>;

std::string hash_text(std::uint64_t hash) {
    return std::format("{:016x}", hash);
}

void write_u16(std::ofstream& output, std::uint16_t value) {
    output.put(static_cast<char>(value & 0xFFU));
    output.put(static_cast<char>((value >> 8U) & 0xFFU));
}

void write_u32(std::ofstream& output, std::uint32_t value) {
    output.put(static_cast<char>(value & 0xFFU));
    output.put(static_cast<char>((value >> 8U) & 0xFFU));
    output.put(static_cast<char>((value >> 16U) & 0xFFU));
    output.put(static_cast<char>((value >> 24U) & 0xFFU));
}

void write_bmp(const std::filesystem::path& path, std::uint32_t width,
    std::uint32_t height, const std::vector<Pixel>& pixels) {
    if (pixels.size() != static_cast<std::size_t>(width) * height) {
        throw std::invalid_argument("terrain blueprint BMP pixel count mismatch");
    }
    const std::uint32_t row_bytes = width * 3U;
    const std::uint32_t stride = (row_bytes + 3U) & ~3U;
    const std::uint32_t pixel_bytes = stride * height;
    constexpr std::uint32_t header_bytes = 54U;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("failed to open terrain blueprint BMP: " + path.string());
    output.put('B');
    output.put('M');
    write_u32(output, header_bytes + pixel_bytes);
    write_u32(output, 0U);
    write_u32(output, header_bytes);
    write_u32(output, 40U);
    write_u32(output, width);
    write_u32(output, height);
    write_u16(output, 1U);
    write_u16(output, 24U);
    write_u32(output, 0U);
    write_u32(output, pixel_bytes);
    write_u32(output, 2'835U);
    write_u32(output, 2'835U);
    write_u32(output, 0U);
    write_u32(output, 0U);
    const std::array<char, 3U> padding{};
    for (std::uint32_t row = 0U; row < height; ++row) {
        const std::uint32_t y = height - 1U - row;
        for (std::uint32_t x = 0U; x < width; ++x) {
            const auto& pixel = pixels[static_cast<std::size_t>(y) * width + x];
            output.put(static_cast<char>(pixel[2]));
            output.put(static_cast<char>(pixel[1]));
            output.put(static_cast<char>(pixel[0]));
        }
        output.write(padding.data(), static_cast<std::streamsize>(stride - row_bytes));
    }
    if (!output) throw std::runtime_error("failed to write terrain blueprint BMP: " + path.string());
}

std::uint8_t channel(double value) noexcept {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

Pixel blend(Pixel low, Pixel high, double amount) noexcept {
    const double t = std::clamp(amount, 0.0, 1.0);
    return {channel(static_cast<double>(low[0]) + (static_cast<double>(high[0]) - low[0]) * t),
        channel(static_cast<double>(low[1]) + (static_cast<double>(high[1]) - low[1]) * t),
        channel(static_cast<double>(low[2]) + (static_cast<double>(high[2]) - low[2]) * t)};
}

Pixel height_color(const terrain::TerrainBlueprintSample& sample, double minimum,
    double maximum) noexcept {
    if (sample.water) return {42U, 118U, 190U};
    const double range = std::max(1.0, maximum - minimum);
    const double normalized = std::clamp((sample.design_height - minimum) / range, 0.0, 1.0);
    if (normalized < 0.32) return blend({72U, 132U, 72U}, {154U, 166U, 91U}, normalized / 0.32);
    if (normalized < 0.68) return blend({154U, 166U, 91U}, {135U, 109U, 76U},
        (normalized - 0.32) / 0.36);
    return blend({135U, 109U, 76U}, {224U, 226U, 220U}, (normalized - 0.68) / 0.32);
}

Pixel slope_color(double slope, bool water) noexcept {
    if (water) return {42U, 118U, 190U};
    if (slope <= 0.08) return blend({54U, 142U, 75U}, {155U, 188U, 78U}, slope / 0.08);
    if (slope <= 0.15) return blend({221U, 177U, 61U}, {218U, 113U, 45U}, (slope - 0.08) / 0.07);
    return blend({195U, 63U, 49U}, {83U, 35U, 33U}, std::min(1.0, (slope - 0.15) / 0.35));
}

Pixel landform_color(terrain::TerrainLandform landform) noexcept {
    switch (landform) {
        case terrain::TerrainLandform::River: return {38U, 116U, 192U};
        case terrain::TerrainLandform::Floodplain: return {136U, 175U, 92U};
        case terrain::TerrainLandform::Terrace: return {198U, 190U, 120U};
        case terrain::TerrainLandform::TerraceScarp: return {157U, 119U, 72U};
        case terrain::TerrainLandform::Foothill: return {91U, 133U, 68U};
        case terrain::TerrainLandform::Ridge: return {92U, 76U, 58U};
        case terrain::TerrainLandform::Mountain: return {107U, 105U, 91U};
    }
    return {255U, 0U, 255U};
}

Pixel buildability_color(const terrain::TerrainBlueprintSample& sample, double slope) noexcept {
    if (sample.water) return {42U, 118U, 190U};
    if (slope <= 0.08) return {57U, 161U, 83U};
    if (slope <= 0.15) return {230U, 176U, 54U};
    return {177U, 66U, 55U};
}

void set_pixel(std::vector<Pixel>& pixels, std::uint32_t width, std::uint32_t x,
    std::uint32_t y, Pixel color) {
    pixels[static_cast<std::size_t>(y) * width + x] = color;
}

std::vector<Pixel> compose_diagnostic_map(const terrain::TerrainBlueprint& blueprint,
    const terrain::TerrainBlueprintRaster& raster) {
    const std::uint32_t panel = raster.resolution;
    const std::uint32_t width = panel * 2U;
    const std::uint32_t height = panel * 2U;
    std::vector<Pixel> pixels(static_cast<std::size_t>(width) * height, Pixel{24U, 30U, 32U});
    for (std::uint32_t z = 0U; z < panel; ++z) {
        for (std::uint32_t x = 0U; x < panel; ++x) {
            const std::size_t index = static_cast<std::size_t>(z) * panel + x;
            const auto& sample = raster.samples[index];
            const double slope = raster.slopes[index];
            set_pixel(pixels, width, x, z, height_color(sample,
                raster.diagnostics.minimum_height, raster.diagnostics.maximum_height));
            set_pixel(pixels, width, x + panel, z, slope_color(slope, sample.water));
            set_pixel(pixels, width, x, z + panel, landform_color(sample.landform));
            set_pixel(pixels, width, x + panel, z + panel, buildability_color(sample, slope));
        }
    }
    const double half = raster.extent * 0.5;
    const double normalized_x = (blueprint.start_site().center.x + half) / raster.extent;
    const double normalized_z = (blueprint.start_site().center.z + half) / raster.extent;
    const auto start_x = static_cast<std::int32_t>(std::lround(normalized_x * static_cast<double>(panel - 1U)));
    const auto start_z = static_cast<std::int32_t>(std::lround(normalized_z * static_cast<double>(panel - 1U)));
    for (std::int32_t offset = -5; offset <= 5; ++offset) {
        for (const auto [dx, dz] : std::array<std::array<std::int32_t, 2U>, 4U>{
            std::array<std::int32_t, 2U>{offset, 0}, {0, offset},
            {offset, offset}, {offset, -offset}}) {
            const std::int32_t px = start_x + dx;
            const std::int32_t pz = start_z + dz;
            if (px < 0 || pz < 0 || px >= static_cast<std::int32_t>(panel) ||
                pz >= static_cast<std::int32_t>(panel)) continue;
            for (const auto [ox, oy] : std::array<std::array<std::uint32_t, 2U>, 4U>{
                std::array<std::uint32_t, 2U>{0U, 0U}, {panel, 0U}, {0U, panel}, {panel, panel}}) {
                set_pixel(pixels, width, static_cast<std::uint32_t>(px) + ox,
                    static_cast<std::uint32_t>(pz) + oy, {255U, 250U, 239U});
            }
        }
    }
    return pixels;
}

bool hard_pass(const terrain::TerrainBlueprintDiagnostics& diagnostics) noexcept {
    return diagnostics.samples != 0U && diagnostics.river_uphill_segments == 0U &&
        diagnostics.river_self_intersections == 0U && diagnostics.start_has_roadable_escape &&
        std::isfinite(diagnostics.relief) && diagnostics.relief > 0.0 &&
        diagnostics.buildable_le_8_fraction > 0.0 && diagnostics.water_fraction > 0.0;
}

void write_csv(const TerrainBlueprintBatchReport& report) {
    std::ofstream output(report.csv_path, std::ios::trunc);
    if (!output) throw std::runtime_error("failed to open terrain blueprint CSV");
    output << "seed,hard_pass,generation_ms,raster_ms,buildable_le_8,challenging_8_15,steep_gt_15,water,relief,minimum_height,maximum_height,maximum_slope,mean_slope,largest_connected_buildable,start_escape,river_uphill,river_self_intersections,state_hash\n";
    output << std::fixed << std::setprecision(6);
    for (const auto& seed : report.seeds) {
        const auto& d = seed.diagnostics;
        output << seed.seed << ',' << (seed.hard_pass ? "true" : "false") << ',' <<
            seed.generation_ms << ',' << seed.raster_ms << ',' << d.buildable_le_8_fraction << ',' <<
            d.challenging_8_15_fraction << ',' << d.steep_gt_15_fraction << ',' << d.water_fraction << ',' <<
            d.relief << ',' << d.minimum_height << ',' << d.maximum_height << ',' << d.maximum_slope << ',' <<
            d.mean_slope << ',' << d.largest_connected_buildable_fraction << ',' <<
            (d.start_has_roadable_escape ? "true" : "false") << ',' << d.river_uphill_segments << ',' <<
            d.river_self_intersections << ',' << hash_text(d.state_hash) << '\n';
    }
}

void write_json(const TerrainBlueprintBatchReport& report) {
    std::ofstream output(report.json_path, std::ios::trunc);
    if (!output) throw std::runtime_error("failed to open terrain blueprint JSON");
    output << std::fixed << std::setprecision(9);
    output << "{\n  \"workload\": \"terrain_blueprint\",\n  \"preset\": \"" << report.options.preset <<
        "\",\n  \"seed_count\": " << report.seeds.size() << ",\n  \"first_seed\": " << report.options.first_seed <<
        ",\n  \"extent\": " << report.options.extent << ",\n  \"map_resolution\": " <<
        report.options.map_resolution << ",\n  \"hard_pass\": " << (report.hard_pass ? "true" : "false") <<
        ",\n  \"seeds\": [\n";
    for (std::size_t index = 0U; index < report.seeds.size(); ++index) {
        const auto& seed = report.seeds[index];
        const auto& d = seed.diagnostics;
        output << "    {\"seed\": " << seed.seed << ", \"hard_pass\": " <<
            (seed.hard_pass ? "true" : "false") << ", \"generation_ms\": " << seed.generation_ms <<
            ", \"raster_ms\": " << seed.raster_ms << ", \"buildable_le_8\": " <<
            d.buildable_le_8_fraction << ", \"challenging_8_15\": " << d.challenging_8_15_fraction <<
            ", \"steep_gt_15\": " << d.steep_gt_15_fraction << ", \"water\": " << d.water_fraction <<
            ", \"relief\": " << d.relief << ", \"maximum_slope\": " << d.maximum_slope <<
            ", \"largest_connected_buildable\": " << d.largest_connected_buildable_fraction <<
            ", \"start_escape\": " << (d.start_has_roadable_escape ? "true" : "false") <<
            ", \"river_uphill\": " << d.river_uphill_segments << ", \"river_self_intersections\": " <<
            d.river_self_intersections << ", \"state_hash\": \"" << hash_text(d.state_hash) << "\"}";
        if (index + 1U != report.seeds.size()) output << ',';
        output << '\n';
    }
    output << "  ]\n}\n";
}

void write_html(const TerrainBlueprintBatchReport& report) {
    std::ofstream output(report.html_path, std::ios::trunc);
    if (!output) throw std::runtime_error("failed to open terrain blueprint HTML atlas");
    output << R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>Metroplex Terrain Blueprint V4A</title>
<style>
body{font-family:system-ui,sans-serif;background:#141b1e;color:#e8eeee;margin:24px}h1{margin-bottom:4px}
.meta{color:#aebdc2;margin-bottom:18px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(520px,1fr));gap:18px}
.card{background:#202b2f;border:1px solid #405158;border-radius:8px;padding:12px}.bad{border-color:#b94d43}
img{width:100%;image-rendering:auto;background:#182023}.metrics{font:13px ui-monospace,monospace;line-height:1.55;margin-top:8px}
.legend{display:flex;gap:16px;flex-wrap:wrap;color:#bdd0d5;font-size:13px;margin:12px 0 20px}
</style></head><body>)HTML";
    output << "<h1>Terrain Blueprint V4A — " << report.options.preset <<
        "</h1><div class=\"meta\">" <<
        report.seeds.size() << " seeds · " << report.options.extent << " m · " <<
        report.options.map_resolution << " samples per panel · hard checks: " <<
        (report.hard_pass ? "PASS" : "FAIL") << "</div>\n";
    output << "<div class=\"legend\">Panels: upper-left elevation · upper-right slope · lower-left landform · lower-right buildability. White mark = start site.</div><div class=\"grid\">\n";
    for (const auto& seed : report.seeds) {
        const auto& d = seed.diagnostics;
        output << "<section class=\"card" << (seed.hard_pass ? "" : " bad") << "\"><h2>Seed " <<
            seed.seed << " — " << (seed.hard_pass ? "PASS" : "FAIL") << "</h2><img src=\"" <<
            seed.map_path.filename().generic_string() << "\" alt=\"Terrain diagnostic map for seed " << seed.seed <<
            "\"><div class=\"metrics\">buildable ≤8% " << std::fixed << std::setprecision(1) <<
            d.buildable_le_8_fraction * 100.0 << "% · 8–15% " << d.challenging_8_15_fraction * 100.0 <<
            "% · &gt;15% " << d.steep_gt_15_fraction * 100.0 << "% · water " << d.water_fraction * 100.0 <<
            "%<br>relief " << d.relief << " m · largest roadable component " <<
            d.largest_connected_buildable_fraction * 100.0 << "% · escape " <<
            (d.start_has_roadable_escape ? "yes" : "no") << "<br>hash " << hash_text(d.state_hash) <<
            " · generation " << std::setprecision(2) << seed.generation_ms << " ms · raster " <<
            seed.raster_ms << " ms</div></section>\n";
    }
    output << "</div></body></html>\n";
}

} // namespace

TerrainBlueprintBatchReport run_terrain_blueprint_batch(const TerrainBlueprintBatchOptions& options) {
    if (options.seed_count == 0U || options.seed_count > 256U) {
        throw std::invalid_argument("terrain blueprint seed count must be in [1, 256]");
    }
    const bool mountain_basin = options.preset == "mountain-basin" ||
        options.preset == "mountain_basin";
    const bool lakeside_basin = options.preset == "lakeside-basin" ||
        options.preset == "lakeside_basin";
    if (!mountain_basin && !lakeside_basin && options.preset != "river-terrace" &&
        options.preset != "river_terrace") {
        throw std::invalid_argument(
            "terrain blueprint preset must be river-terrace, mountain-basin, or lakeside-basin");
    }
    std::error_code error;
    std::filesystem::create_directories(options.output_directory, error);
    if (error) throw std::runtime_error("failed to create terrain blueprint output directory: " + error.message());

    TerrainBlueprintBatchReport report{};
    report.options = options;
    report.html_path = options.output_directory / "atlas.html";
    report.json_path = options.output_directory / "summary.json";
    report.csv_path = options.output_directory / "summary.csv";
    report.hard_pass = true;
    report.seeds.reserve(options.seed_count);
    for (std::uint32_t index = 0U; index < options.seed_count; ++index) {
        TerrainBlueprintSeedReport seed_report{};
        seed_report.seed = options.first_seed + index;
        terrain::TerrainBlueprintConfig config{};
        config.seed = seed_report.seed;
        config.preset = lakeside_basin ? terrain::TerrainBlueprintPreset::LakesideBasin :
            mountain_basin ? terrain::TerrainBlueprintPreset::MountainBasin :
                terrain::TerrainBlueprintPreset::RiverTerrace;
        const auto generation_start = std::chrono::steady_clock::now();
        const auto blueprint = terrain::TerrainBlueprint::generate(config);
        seed_report.generation_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - generation_start).count();
        const auto raster_start = std::chrono::steady_clock::now();
        const auto raster = terrain::rasterize_terrain_blueprint(blueprint, options.extent,
            options.map_resolution);
        seed_report.raster_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - raster_start).count();
        seed_report.diagnostics = raster.diagnostics;
        seed_report.hard_pass = hard_pass(seed_report.diagnostics);
        seed_report.map_path = options.output_directory /
            ("seed_" + std::to_string(seed_report.seed) + ".bmp");
        write_bmp(seed_report.map_path, options.map_resolution * 2U,
            options.map_resolution * 2U, compose_diagnostic_map(blueprint, raster));
        report.hard_pass = report.hard_pass && seed_report.hard_pass;
        report.seeds.push_back(std::move(seed_report));
    }
    write_csv(report);
    write_json(report);
    write_html(report);
    return report;
}

void print_terrain_blueprint_batch(const TerrainBlueprintBatchReport& report, bool json) {
    double minimum_buildable = std::numeric_limits<double>::infinity();
    double maximum_buildable = 0.0;
    double minimum_relief = std::numeric_limits<double>::infinity();
    double maximum_relief = 0.0;
    for (const auto& seed : report.seeds) {
        minimum_buildable = std::min(minimum_buildable, seed.diagnostics.buildable_le_8_fraction);
        maximum_buildable = std::max(maximum_buildable, seed.diagnostics.buildable_le_8_fraction);
        minimum_relief = std::min(minimum_relief, seed.diagnostics.relief);
        maximum_relief = std::max(maximum_relief, seed.diagnostics.relief);
    }
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"terrain_blueprint\",\"preset\":\"{}\",\"seed_count\":{},\"hard_pass\":{},\"buildable_min\":{:.6f},\"buildable_max\":{:.6f},\"relief_min\":{:.3f},\"relief_max\":{:.3f},\"atlas\":\"{}\"}}\n",
            report.options.preset, report.seeds.size(), report.hard_pass ? "true" : "false",
            minimum_buildable, maximum_buildable, minimum_relief, maximum_relief,
            report.html_path.generic_string());
    } else {
        std::cout << "workload: terrain_blueprint\npreset: " << report.options.preset <<
            "\nseeds: " << report.seeds.size() << "\nhard checks: " <<
            (report.hard_pass ? "PASS" : "FAIL") << "\nbuildable <=8% min/max: " <<
            minimum_buildable << '/' << maximum_buildable << "\nrelief min/max: " <<
            minimum_relief << '/' << maximum_relief << " m\natlas: " <<
            report.html_path << '\n';
    }
}

TerrainBlueprintHeightfieldReport run_terrain_blueprint_heightfield(
    std::uint64_t sample_count, std::uint64_t seed) {
    if (sample_count == 0U || sample_count > 10'000'000U) {
        throw std::invalid_argument("terrain blueprint heightfield sample count must be in [1, 10000000]");
    }
    TerrainBlueprintHeightfieldReport report{};
    report.seed = seed;
    report.sample_count = sample_count;

    terrain::TerrainBlueprintConfig blueprint_config{};
    blueprint_config.seed = seed;
    const auto blueprint_start = std::chrono::steady_clock::now();
    const auto blueprint = terrain::TerrainBlueprint::generate(blueprint_config);
    const auto blueprint_finished = std::chrono::steady_clock::now();
    report.blueprint_generation_ms = std::chrono::duration<double, std::milli>(
        blueprint_finished - blueprint_start).count();

    terrain::TerrainConfig config{};
    config.resolution = 33U;
    config.sample_spacing = 16.0;
    config.fixture = terrain::TerrainFixture::RiverValley;
    config.seed = seed;
    config.generator_version = terrain::terrain_generator_blueprint_version;
    terrain::TerrainHeightfield heightfield(config);

    volatile float sample_sink = 0.0F;
    const auto sample_start = std::chrono::steady_clock::now();
    for (std::uint64_t index = 0U; index < sample_count; ++index) {
        const auto mixed_x = index * 0x9E3779B97F4A7C15ULL + seed;
        const auto mixed_z = index * 0xBF58476D1CE4E5B9ULL + (seed ^ 0x94D049BB133111EBULL);
        const double x = (static_cast<double>(mixed_x % 1'000'001ULL) / 1'000'000.0 - 0.5) * 16'000.0;
        const double z = (static_cast<double>(mixed_z % 1'000'001ULL) / 1'000'000.0 - 0.5) * 16'000.0;
        sample_sink = sample_sink + heightfield.sample_generated_height(x, z);
    }
    const auto sample_finished = std::chrono::steady_clock::now();
    (void)sample_sink;
    report.sample_ms = std::chrono::duration<double, std::milli>(sample_finished - sample_start).count();
    report.nanoseconds_per_sample = report.sample_ms * 1'000'000.0 /
        static_cast<double>(sample_count);

    constexpr std::int32_t page_radius = 2;
    const auto page_start = std::chrono::steady_clock::now();
    for (std::int32_t z = -page_radius; z <= page_radius; ++z) {
        for (std::int32_t x = -page_radius; x <= page_radius; ++x) {
            heightfield.ensure_resident({x, z});
            ++report.generated_pages;
        }
    }
    const auto page_finished = std::chrono::steady_clock::now();
    report.page_generation_ms = std::chrono::duration<double, std::milli>(page_finished - page_start).count();
    report.milliseconds_per_page = report.page_generation_ms /
        static_cast<double>(report.generated_pages);

    for (std::int32_t z = -page_radius; z <= page_radius; ++z) {
        for (std::int32_t x = -page_radius; x <= page_radius; ++x) {
            const auto* page = heightfield.find_page({x, z});
            if (page == nullptr) continue;
            const auto& origin = blueprint.start_site().center;
            const double page_extent = static_cast<double>(config.resolution - 1U) *
                config.sample_spacing;
            for (std::uint32_t row = 0U; row < config.resolution; ++row) {
                for (std::uint32_t column = 0U; column < config.resolution; ++column) {
                    const double world_x = static_cast<double>(x) * page_extent +
                        static_cast<double>(column) * config.sample_spacing;
                    const double world_z = static_cast<double>(z) * page_extent +
                        static_cast<double>(row) * config.sample_spacing;
                    const double expected = static_cast<float>(blueprint.sample_preview(
                        world_x + origin.x, world_z + origin.z).design_height);
                    report.maximum_generated_page_delta = std::max(
                        report.maximum_generated_page_delta,
                        std::abs(static_cast<double>(page->heights[
                            static_cast<std::size_t>(row) * config.resolution + column]) - expected));
                }
            }
            if (x < page_radius) {
                const auto* right = heightfield.find_page({x + 1, z});
                for (std::uint32_t row = 0U; right != nullptr && row < config.resolution; ++row) {
                    report.maximum_page_seam_delta = std::max(report.maximum_page_seam_delta,
                        std::abs(static_cast<double>(page->heights[static_cast<std::size_t>(row) * config.resolution + config.resolution - 1U]) -
                            right->heights[static_cast<std::size_t>(row) * config.resolution]));
                }
            }
            if (z < page_radius) {
                const auto* bottom = heightfield.find_page({x, z + 1});
                for (std::uint32_t column = 0U; bottom != nullptr && column < config.resolution; ++column) {
                    report.maximum_page_seam_delta = std::max(report.maximum_page_seam_delta,
                        std::abs(static_cast<double>(page->heights[static_cast<std::size_t>(config.resolution - 1U) * config.resolution + column]) -
                            bottom->heights[column]));
                }
            }
        }
    }
    for (std::int32_t z = -64; z <= 64; z += 8) {
        for (std::int32_t x = -64; x <= 64; x += 8) {
            const double world_x = static_cast<double>(x) * config.sample_spacing;
            const double world_z = static_cast<double>(z) * config.sample_spacing;
            const auto& origin = blueprint.start_site().center;
            const double expected = static_cast<float>(blueprint.sample_preview(
                world_x + origin.x, world_z + origin.z).design_height);
            report.maximum_blueprint_delta = std::max(report.maximum_blueprint_delta,
                std::abs(static_cast<double>(heightfield.sample_generated_height(world_x, world_z)) - expected));
        }
    }
    report.state_hash = heightfield.state_hash();
    report.hard_pass = report.maximum_page_seam_delta == 0.0 &&
        report.maximum_blueprint_delta == 0.0 && report.maximum_generated_page_delta <= 0.55 &&
        std::isfinite(report.nanoseconds_per_sample) &&
        std::isfinite(report.milliseconds_per_page);
    return report;
}

void print_terrain_blueprint_heightfield(const TerrainBlueprintHeightfieldReport& report,
    bool json) {
    if (json) {
        std::cout << std::format(
            "{{\"workload\":\"terrain_blueprint_heightfield\",\"seed\":{},\"samples\":{},\"pages\":{},\"blueprint_generation_ms\":{:.6f},\"sample_ms\":{:.6f},\"nanoseconds_per_sample\":{:.3f},\"page_generation_ms\":{:.6f},\"milliseconds_per_page\":{:.6f},\"maximum_page_seam_delta\":{:.9f},\"maximum_blueprint_delta\":{:.9f},\"maximum_generated_page_delta\":{:.9f},\"state_hash\":\"{:016x}\",\"hard_pass\":{}}}\n",
            report.seed, report.sample_count, report.generated_pages,
            report.blueprint_generation_ms, report.sample_ms, report.nanoseconds_per_sample,
            report.page_generation_ms, report.milliseconds_per_page,
            report.maximum_page_seam_delta, report.maximum_blueprint_delta,
            report.maximum_generated_page_delta,
            report.state_hash, report.hard_pass ? "true" : "false");
    } else {
        std::cout << "workload: terrain_blueprint_heightfield\nseed/samples/pages: " <<
            report.seed << '/' << report.sample_count << '/' << report.generated_pages <<
            "\nblueprint generation ms: " << report.blueprint_generation_ms <<
            "\nsampling ms/ns per sample: " << report.sample_ms << '/' <<
            report.nanoseconds_per_sample << "\npage generation ms/ms per page: " <<
            report.page_generation_ms << '/' << report.milliseconds_per_page <<
            "\nmax page seam/blueprint/generated-page delta: " << report.maximum_page_seam_delta << '/' <<
            report.maximum_blueprint_delta << '/' << report.maximum_generated_page_delta <<
            "\nstate hash: " << hash_text(report.state_hash) <<
            "\nhard checks: " << (report.hard_pass ? "PASS" : "FAIL") << '\n';
    }
}

} // namespace metroplex::benchmark
