#pragma once

#include "engine/ui/font.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace metroplex::ui {

// Fine is for close-up world signs only. Coarse preserves the existing 2x2
// silhouette and cost for medium-distance signs. Neither changes font metrics
// or the authored world-space sign envelope.
enum class WorldTextDetail : std::uint8_t { Coarse, Fine };

struct WorldTextRun { double x, y, width, height; };
struct WorldTextShape {
    std::vector<WorldTextRun> runs;
    double width = 0.0;
};

// Keep the actual source-font strokes and counters at one atlas pixel near
// the camera, rather than filling a 2x2 block on only 22% coverage. Equal
// adjacent spans merge vertically, so a long straight stem is still one quad.
// Coordinates use the font baseline, with positive y pointing upwards.
[[nodiscard]] inline WorldTextShape world_text_glyph_shape(const UiFontAtlas& atlas,
    const UiFontGlyph& glyph, WorldTextDetail detail) {
    WorldTextShape shape;
    shape.width = glyph.advance;
    if (!glyph.drawable || glyph.width <= 0.0F || glyph.height <= 0.0F ||
        static_cast<double>(glyph.width) > atlas.width || static_cast<double>(glyph.height) > atlas.height) return shape;
    const int width = static_cast<int>(glyph.width);
    const int height = static_cast<int>(glyph.height);
    const int origin_x = static_cast<int>(std::lround(static_cast<double>(glyph.u0) * atlas.width));
    const int origin_y = static_cast<int>(std::lround(static_cast<double>(glyph.v0) * atlas.height));
    if (origin_x < 0 || origin_y < 0 ||
        static_cast<std::uint64_t>(origin_x) + width > atlas.width ||
        static_cast<std::uint64_t>(origin_y) + height > atlas.height ||
        atlas.pixels.size() < static_cast<std::size_t>(atlas.width) * atlas.height) return shape;
    const int step = detail == WorldTextDetail::Fine ? 1 : 2;
    const unsigned threshold = detail == WorldTextDetail::Fine ? 128U : 220U;
    const auto filled = [&](int x, int y) {
        unsigned coverage = 0U;
        for (int dy = 0; dy < step && y + dy < height; ++dy)
            for (int dx = 0; dx < step && x + dx < width; ++dx)
                coverage += atlas.pixels[static_cast<std::size_t>(origin_y + y + dy) *
                    atlas.width + static_cast<std::size_t>(origin_x + x + dx)];
        return coverage >= threshold;
    };
    std::vector<std::size_t> previous_row, current_row;
    for (int y = 0; y < height; y += step) {
        current_row.clear();
        std::size_t previous = 0U;
        for (int x = 0; x < width;) {
            if (!filled(x, y)) { x += step; continue; }
            const int begin = x;
            do { x += step; } while (x < width && filled(x, y));
            const double left = static_cast<double>(glyph.bearing_x) + begin;
            const double run_width = x - begin;
            const double bottom = -static_cast<double>(glyph.bearing_y) - y - step;
            // Both rows are sorted left to right. A linear merge avoids
            // searching every previous span again for dense Japanese glyphs.
            while (previous < previous_row.size() && shape.runs[previous_row[previous]].x < left)
                ++previous;
            const auto joined = previous < previous_row.size() ? previous_row[previous] :
                std::numeric_limits<std::size_t>::max();
            if (joined != std::numeric_limits<std::size_t>::max() &&
                shape.runs[joined].x == left && shape.runs[joined].width == run_width &&
                shape.runs[joined].y == bottom + step) {
                shape.runs[joined].y = bottom;
                shape.runs[joined].height += step;
                current_row.push_back(joined);
            } else {
                current_row.push_back(shape.runs.size());
                shape.runs.push_back({left, bottom, run_width, static_cast<double>(step)});
            }
        }
        previous_row.swap(current_row);
    }
    return shape;
}

struct WorldTextCacheDiagnostics {
    std::size_t labels = 0U, glyphs = 0U;
    std::size_t label_runs = 0U, glyph_runs = 0U;
    std::size_t label_hits = 0U, label_misses = 0U;
    std::size_t glyph_hits = 0U, glyph_misses = 0U;
};

// Own one cache per mesh-building thread, together with its thread-local font.
// Per-glyph reuse avoids re-reading the atlas for every different station name.
// LRU entry limits AND run limits bound retained geometry (81,920 runs).
// An unusually complex single label/glyph is returned uncached, never truncated.
class WorldTextShapeCache final {
public:
    static constexpr std::size_t max_scalars = 32U;
    static constexpr std::size_t max_labels = 128U;
    static constexpr std::size_t max_glyphs = 256U;
    static constexpr std::size_t max_label_runs = 65'536U;
    static constexpr std::size_t max_glyph_runs = 16'384U;

    // The reference is valid until the next shape() call. Cache hits do not
    // touch the font atlas. Reset replaces the atlas, invalidating both caches;
    // appending unrelated glyphs to the same atlas does not invalidate them.
    [[nodiscard]] const WorldTextShape& shape(UiFontSystem& font, std::string_view text,
        WorldTextDetail detail = WorldTextDetail::Coarse) {
        const auto atlas = font.atlas();
        if (atlas_.lock().get() != atlas.get()) {
            labels_.clear();
            glyphs_.clear();
            label_runs_ = glyph_runs_ = 0U;
            atlas_ = atlas;
        }
        uncached_label_ = {};
        uncached_glyph_ = {};
        auto scalars = utf8_to_codepoints(text);
        if (scalars.size() > max_scalars) {
            scalars.resize(max_scalars - 1U);
            scalars.push_back(0x2026U);
        }
        const auto label = codepoints_to_utf8(scalars);
        std::string key(1U, detail == WorldTextDetail::Fine ? '1' : '2');
        key += label;
        if (auto found = labels_.find(key); found != labels_.end()) {
            ++label_hits_;
            found->second.last_use = ++clock_;
            return found->second.shape;
        }
        ++label_misses_;
        font.ensure_text(label);
        WorldTextShape result;
        for (const auto scalar : scalars) {
            const auto* glyph = font.find(scalar);
            if (!glyph) continue;
            const auto& glyph_shape = cached_glyph(*atlas, *glyph, detail);
            for (auto run : glyph_shape.runs) {
                run.x += result.width;
                result.runs.push_back(run);
            }
            result.width += glyph_shape.width;
        }
        if (result.runs.size() > max_label_runs) {
            uncached_label_ = std::move(result);
            return uncached_label_;
        }
        make_room(labels_, label_runs_, max_labels, max_label_runs, result.runs.size());
        label_runs_ += result.runs.size();
        return labels_.emplace(std::move(key), Entry{std::move(result), ++clock_}).first->second.shape;
    }

    [[nodiscard]] WorldTextCacheDiagnostics diagnostics() const noexcept {
        return {labels_.size(), glyphs_.size(), label_runs_, glyph_runs_,
            label_hits_, label_misses_, glyph_hits_, glyph_misses_};
    }

private:
    struct Entry { WorldTextShape shape; std::uint64_t last_use = 0U; };
    template<class Key>
    static void make_room(std::unordered_map<Key, Entry>& cache, std::size_t& runs,
        std::size_t max_entries, std::size_t max_runs, std::size_t incoming) {
        while (!cache.empty() && (cache.size() >= max_entries || runs + incoming > max_runs)) {
            const auto oldest = std::min_element(cache.begin(), cache.end(),
                [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; });
            runs -= oldest->second.shape.runs.size();
            cache.erase(oldest);
        }
    }

    const WorldTextShape& cached_glyph(const UiFontAtlas& atlas, const UiFontGlyph& glyph,
        WorldTextDetail detail) {
        const auto key = static_cast<std::uint64_t>(glyph.codepoint) |
            (static_cast<std::uint64_t>(detail) << 32U);
        if (auto found = glyphs_.find(key); found != glyphs_.end()) {
            ++glyph_hits_;
            found->second.last_use = ++clock_;
            return found->second.shape;
        }
        ++glyph_misses_;
        auto result = world_text_glyph_shape(atlas, glyph, detail);
        if (result.runs.size() > max_glyph_runs) {
            uncached_glyph_ = std::move(result);
            return uncached_glyph_;
        }
        make_room(glyphs_, glyph_runs_, max_glyphs, max_glyph_runs, result.runs.size());
        glyph_runs_ += result.runs.size();
        return glyphs_.emplace(key, Entry{std::move(result), ++clock_}).first->second.shape;
    }

    std::weak_ptr<const UiFontAtlas> atlas_;
    std::unordered_map<std::string, Entry> labels_;
    std::unordered_map<std::uint64_t, Entry> glyphs_;
    WorldTextShape uncached_label_, uncached_glyph_;
    std::size_t label_runs_ = 0U, glyph_runs_ = 0U;
    std::size_t label_hits_ = 0U, label_misses_ = 0U;
    std::size_t glyph_hits_ = 0U, glyph_misses_ = 0U;
    std::uint64_t clock_ = 0U;
};

} // namespace metroplex::ui
