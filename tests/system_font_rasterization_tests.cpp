#include "engine/ui/font.h"
#include "engine/ui/world_text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace metroplex::ui;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

bool covered(const WorldTextShape& shape, double x, double y) {
    return std::any_of(shape.runs.begin(), shape.runs.end(), [=](const auto& run) {
        return x >= run.x && x < run.x + run.width && y >= run.y && y < run.y + run.height;
    });
}

void world_text_raster_tests() {
    // An odd-sized glyph, nonzero atlas origin, a one-pixel counter, and
    // exactly half-covered source pixels exercise the near-sign extraction
    // without depending on any installed font or graphics API.
    UiFontAtlas atlas;
    atlas.width = atlas.height = 9U;
    atlas.pixels.assign(81U, 0U);
    constexpr std::array<unsigned char, 25> source{{
        255,255,255,255,255,
        255,  0,  0,  0,255,
        255,  0,127,  0,255,
        255,  0,128,  0,255,
        255,255,255,255,255}};
    for (unsigned y = 0; y < 5U; ++y)
        for (unsigned x = 0; x < 5U; ++x) atlas.pixels[(y + 1U) * 9U + x + 2U] = source[y * 5U + x];
    UiFontGlyph glyph;
    glyph.u0 = 2.0F / 9.0F;
    glyph.v0 = 1.0F / 9.0F;
    glyph.width = glyph.height = 5.0F;
    glyph.bearing_x = -1.25F;
    glyph.bearing_y = -8.0F;
    glyph.advance = 6.75F;
    glyph.drawable = true;
    const auto fine = world_text_glyph_shape(atlas, glyph, WorldTextDetail::Fine);
    const auto coarse = world_text_glyph_shape(atlas, glyph, WorldTextDetail::Coarse);
    require(fine.width == glyph.advance && coarse.width == glyph.advance,
        "world glyph extraction changed font advance");
    require(fine.runs.size() == 5U, "equal one-pixel rows were not merged into five rectangles");
    for (unsigned y = 0; y < 5U; ++y)
        for (unsigned x = 0; x < 5U; ++x)
            require(covered(fine, static_cast<double>(glyph.bearing_x) + x + .5, -static_cast<double>(glyph.bearing_y) - y - .5) ==
                (source[y * 5U + x] >= 128U), "fine geometry filled a hole or lost a source pixel");
    for (const auto& run : fine.runs)
        require(run.x >= glyph.bearing_x && run.x + run.width <= glyph.bearing_x + glyph.width &&
            run.y >= -glyph.bearing_y - glyph.height && run.y + run.height <= -glyph.bearing_y,
            "fine geometry grew beyond the odd-sized glyph bitmap");
    for (unsigned y = 0; y < 5U; y += 2U) for (unsigned x = 0; x < 5U; x += 2U) {
        unsigned coverage = 0U;
        for (unsigned dy = 0; dy < 2U && y + dy < 5U; ++dy)
            for (unsigned dx = 0; dx < 2U && x + dx < 5U; ++dx)
                coverage += source[(y + dy) * 5U + x + dx];
        require(covered(coarse, static_cast<double>(glyph.bearing_x) + x + 1., -static_cast<double>(glyph.bearing_y) - y - 1.) ==
            (coverage >= 220U), "medium-distance geometry changed its original 2x2 coverage");
    }
    glyph.drawable = false;
    const auto blank = world_text_glyph_shape(atlas, glyph, WorldTextDetail::Fine);
    require(blank.runs.empty() && blank.width == glyph.advance,
        "metric-only glyph became invented visible geometry");
}

void world_text_cache_tests() {
    auto& fonts = UiFontSystem::thread_instance();
    fonts.reset();
    WorldTextShapeCache cache;
    const auto first = cache.shape(fonts, "IC", WorldTextDetail::Fine);
    const auto initial = cache.diagnostics();
    const auto atlas_generation = fonts.atlas()->generation;
    (void)cache.shape(fonts, "IC", WorldTextDetail::Fine);
    require(cache.diagnostics().label_hits == initial.label_hits + 1U &&
        cache.diagnostics().glyph_misses == initial.glyph_misses &&
        fonts.atlas()->generation == atlas_generation, "repeated label re-extracted font geometry");
    const auto reordered = cache.shape(fonts, "CI", WorldTextDetail::Fine);
    require(reordered.width == first.width && reordered.runs.size() == first.runs.size() &&
        cache.diagnostics().glyph_hits == initial.glyph_hits + 2U &&
        cache.diagnostics().glyph_misses == initial.glyph_misses,
        "different labels did not reuse their common glyphs");
    const auto coarse = cache.shape(fonts, "IC", WorldTextDetail::Coarse);
    require(coarse.width == first.width && cache.diagnostics().glyph_misses == initial.glyph_misses + 2U,
        "fine and coarse geometry did not keep separate cache keys and equal metrics");
    // A frequently used reader label survives churn instead of the old
    // all-label clear at entry 129. Bounds apply to both detail levels together.
    for (unsigned i = 0; i < 300U; ++i) {
        (void)cache.shape(fonts, "Station " + std::to_string(i), WorldTextDetail::Fine);
        const auto before = cache.diagnostics();
        (void)cache.shape(fonts, "IC", WorldTextDetail::Fine);
        const auto after = cache.diagnostics();
        require(after.label_hits == before.label_hits + 1U, "LRU evicted the recently used reader label");
        require(after.labels <= WorldTextShapeCache::max_labels &&
            after.glyphs <= WorldTextShapeCache::max_glyphs &&
            after.label_runs <= WorldTextShapeCache::max_label_runs &&
            after.glyph_runs <= WorldTextShapeCache::max_glyph_runs, "world text cache exceeded its budget");
    }
    std::string long_label;
    for (unsigned i = 0; i < 40U; ++i) long_label += "駅";
    std::string shortened;
    for (unsigned i = 0; i < 31U; ++i) shortened += "駅";
    shortened += "…";
    const auto long_shape = cache.shape(fonts, long_label, WorldTextDetail::Fine);
    const auto before_short = cache.diagnostics();
    const auto& short_shape = cache.shape(fonts, shortened, WorldTextDetail::Fine);
    require(cache.diagnostics().label_hits == before_short.label_hits + 1U &&
        short_shape.width == long_shape.width && short_shape.runs.size() == long_shape.runs.size(),
        "32-scalar station label truncation split UTF-8 or lost its ellipsis");
    // Exercise the glyph-entry and geometry budgets rather than only the
    // label-entry cap: these long distinct CJK labels exhaust the run budget
    // before 128 labels on normal station fonts. Missing CJK stays metric-only.
    for (std::uint32_t i = 0; i < 300U; ++i) {
        std::array<std::uint32_t, 32> name;
        name.fill(0x99C5U);
        name.back() = 0x4E00U + i;
        (void)cache.shape(fonts, codepoints_to_utf8(name), WorldTextDetail::Fine);
        const auto stats = cache.diagnostics();
        require(stats.labels <= WorldTextShapeCache::max_labels &&
            stats.glyphs <= WorldTextShapeCache::max_glyphs &&
            stats.label_runs <= WorldTextShapeCache::max_label_runs &&
            stats.glyph_runs <= WorldTextShapeCache::max_glyph_runs,
            "dense Japanese labels exceeded the retained geometry budget");
    }
    const auto old_atlas = fonts.atlas();
    fonts.reset();
    const auto reset_shape = cache.shape(fonts, "IC", WorldTextDetail::Fine);
    require(old_atlas.get() != fonts.atlas().get() && cache.diagnostics().labels == 1U &&
        cache.diagnostics().glyphs == 2U && reset_shape.width == first.width &&
        reset_shape.runs.size() == first.runs.size(), "atlas reset retained stale world geometry");
    constexpr std::array<std::string_view, 5> samples{
        "IC", "CENTRAL STATION", "蘇我駅", "東京方面 次は千葉", "南千住国際空港駅"};
    for (const auto text : samples) {
        const auto near_shape = cache.shape(fonts, text, WorldTextDetail::Fine);
        const auto medium_shape = cache.shape(fonts, text, WorldTextDetail::Coarse);
        require(near_shape.width == medium_shape.width &&
            std::abs(near_shape.width - fonts.measure(text, 64.0F).width) < .001,
            "world lettering altered its sign layout");
        if (!near_shape.runs.empty()) {
            require(near_shape.runs.size() <= 3U * medium_shape.runs.size() + 16U,
                "close-up font geometry exceeded the focused regression budget");
            // Validate every source pixel, including internal holes. This is
            // stronger than merely checking for nonempty Japanese geometry.
            const auto atlas = fonts.atlas();
            double cursor = 0.0;
            for (const auto cp : utf8_to_codepoints(text)) {
                const auto* glyph = fonts.find(cp);
                require(glyph != nullptr, "world text did not load its source glyph");
                const auto single = world_text_glyph_shape(*atlas, *glyph, WorldTextDetail::Fine);
                if (glyph->drawable) {
                    const int x0 = static_cast<int>(std::lround(static_cast<double>(glyph->u0) * atlas->width));
                    const int y0 = static_cast<int>(std::lround(static_cast<double>(glyph->v0) * atlas->height));
                    for (int y = 0; y < static_cast<int>(glyph->height); ++y)
                        for (int x = 0; x < static_cast<int>(glyph->width); ++x) {
                            const bool ink = atlas->pixels[static_cast<std::size_t>(y0 + y) * atlas->width + x0 + x] >= 128U;
                            require(covered(single, static_cast<double>(glyph->bearing_x) + x + .5, -static_cast<double>(glyph->bearing_y) - y - .5) == ink,
                                "world lettering differs from its real font mask");
                        }
                }
                cursor += glyph->advance;
            }
            require(cursor == near_shape.width, "world glyph layout changed its advances");
        }
        std::cout << "World text " << text << ": Near runs=" << near_shape.runs.size()
                  << ", Medium runs=" << medium_shape.runs.size() << '\n';
    }
}

[[maybe_unused]] void require_ink(UiFontSystem& fonts, std::string_view text) {
    fonts.ensure_text(text);
    const auto atlas = fonts.atlas();
    for (const auto cp : utf8_to_codepoints(text)) {
        const auto* glyph = fonts.find(cp);
        require(glyph != nullptr, "requested glyph was not cached");
        require(glyph->advance > 0.0F, "station glyph has no advance");
        if (cp == ' ') continue;
        require(glyph->drawable && glyph->width > 0.0F && glyph->height > 0.0F,
            "supported station glyph is not drawable");
        const auto x0 = static_cast<std::uint32_t>(std::lround(glyph->u0 * static_cast<float>(atlas->width)));
        const auto y0 = static_cast<std::uint32_t>(std::lround(glyph->v0 * static_cast<float>(atlas->height)));
        const auto x1 = static_cast<std::uint32_t>(std::lround(glyph->u1 * static_cast<float>(atlas->width)));
        const auto y1 = static_cast<std::uint32_t>(std::lround(glyph->v1 * static_cast<float>(atlas->height)));
        require(x1 <= atlas->width && y1 <= atlas->height, "glyph extends beyond atlas");
        bool ink = false;
        for (auto y = y0; y < y1; ++y)
            for (auto x = x0; x < x1; ++x)
                ink = ink || atlas->pixels[static_cast<std::size_t>(y) * atlas->width + x] != 0U;
        require(ink, "drawable glyph has a blank alpha bitmap");
    }
}

void font_regression_tests() {
    auto& fonts = UiFontSystem::instance();
    fonts.reset();
    const auto initial = fonts.diagnostics();
    constexpr std::string_view latin = "CENTRAL STATION Metroplex 0123456789";
    constexpr std::string_view japanese = "蘇我駅 東京方面 次は千葉 快速 中央線 出口";
    fonts.ensure_text(latin);
    const auto measured = fonts.measure(latin, 32.0F);
    require(measured.width > 0.0F && measured.line_height > 0.0F, "font metrics are empty");

#if defined(METROPLEX_TEST_SYSTEM_FONTS)
    const bool have_latin = initial.primary_family != "unavailable" ||
        initial.japanese_family != "unavailable";
    if (have_latin) require_ink(fonts, latin);
    else std::cout << "ASCII rasterization unavailable: no installed system face\n";
    if (initial.japanese_family != "unavailable") {
        require_ink(fonts, japanese);
        require(fonts.diagnostics().missing_glyphs == 0U, "installed station font lost a glyph");
    } else {
        fonts.ensure_text(japanese);
        std::cout << "Japanese rasterization unavailable: no matching installed CJK face\n";
    }
    std::cout << "Rasterizer: " << initial.primary_family << "; Japanese: "
              << initial.japanese_family << '\n';
#else
    // The optional dependency-free build must remain usable by layout tools,
    // but the test output must not pretend it rendered visible characters.
    require(!fonts.find('M')->drawable, "metric-only build unexpectedly rasterized text");
    fonts.ensure_text(japanese);
    std::cout << "Metric-only fallback: ASCII/CJK rasterization checks skipped explicitly\n";
#endif

    const auto before_worker = fonts.atlas();
    const auto before_count = before_worker->glyphs.size();
    const auto before_generation = before_worker->generation;
    std::exception_ptr worker_error;
    std::thread worker([&] {
        try {
            auto& worker_fonts = UiFontSystem::thread_instance();
            require(worker_fonts.atlas().get() != before_worker.get(), "worker shares the HUD atlas");
            worker_fonts.ensure_text("Worker 73");
#if defined(METROPLEX_TEST_SYSTEM_FONTS)
            if (have_latin) require_ink(worker_fonts, "Worker 73");
            if (worker_fonts.diagnostics().japanese_family != "unavailable")
                require_ink(worker_fonts, "独立駅");
#endif
            worker_fonts.reset();
            require(worker_fonts.atlas()->glyphs.size() == 1U, "worker reset did not retain only space");
        } catch (...) {
            worker_error = std::current_exception();
        }
    });
    worker.join();
    if (worker_error) std::rethrow_exception(worker_error);
    require(fonts.atlas()->glyphs.size() == before_count && fonts.atlas()->generation == before_generation,
        "worker lettering mutated the HUD atlas");

    const auto missing_before = fonts.diagnostics().missing_glyphs;
    fonts.ensure_codepoint(0x10FFFFU);
    require(fonts.find(0x10FFFFU) != nullptr && !fonts.find(0x10FFFFU)->drawable,
        "unsupported Unicode scalar was presented as a rendered glyph");
#if defined(METROPLEX_TEST_FREETYPE_FONT)
    require(fonts.diagnostics().missing_glyphs == missing_before + 1U,
        "FreeType backend did not report the unavailable glyph");
#else
    (void)missing_before;
#endif
    const auto missing_once = fonts.diagnostics().missing_glyphs;
    fonts.ensure_codepoint(0x10FFFFU);
    require(fonts.diagnostics().missing_glyphs == missing_once, "cached missing glyph counted twice");
    fonts.reset();
    require(fonts.atlas().get() != before_worker.get(), "reset reused the old atlas storage");
    require(fonts.atlas()->glyphs.size() == 1U && fonts.find(' ') != nullptr,
        "reset did not retain only the space glyph");
    require(fonts.diagnostics().missing_glyphs == initial.missing_glyphs,
        "reset did not clear missing-glyph diagnostics");
    require(fonts.measure(latin, 32.0F).width == measured.width, "reset changed text measurement");
#if defined(METROPLEX_TEST_SYSTEM_FONTS)
    if (have_latin) require_ink(fonts, latin);
#endif
}
} // namespace

int main() {
    try {
        font_regression_tests();
        world_text_raster_tests();
        world_text_cache_tests();
        std::cout << "System font rasterization regression tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "System font regression failed: " << error.what() << '\n';
        return 1;
    }
}
