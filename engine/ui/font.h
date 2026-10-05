#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace metroplex::ui {

// Logical typography sizes are expressed in pixels at 1080p/100% DPI. The
// renderer scales these values with the same logical canvas scale as panels.
struct TypographyTokens {
    float caption = 12.0F;
    float body = 14.0F;
    float label = 14.0F;
    float value = 16.0F;
    float heading = 20.0F;
    float large_kpi = 26.0F;
};

struct UiFontGlyph {
    std::uint32_t codepoint = 0U;
    float u0 = 0.0F;
    float v0 = 0.0F;
    float u1 = 0.0F;
    float v1 = 0.0F;
    float bearing_x = 0.0F;
    float bearing_y = 0.0F;
    float width = 0.0F;
    float height = 0.0F;
    float advance = 0.0F;
    bool drawable = false;
};

struct UiFontAtlas {
    std::uint32_t width = 2048U;
    std::uint32_t height = 2048U;
    std::uint64_t generation = 0U;
    float canonical_size = 64.0F;
    float ascent = 48.0F;
    float descent = 16.0F;
    float line_height = 72.0F;
    std::string primary_family;
    std::string japanese_family;
    std::vector<std::uint8_t> pixels;
    std::unordered_map<std::uint32_t, UiFontGlyph> glyphs;
    std::size_t atlas_pages = 1U;
    std::size_t cache_hits = 0U;
    std::size_t cache_misses = 0U;
    std::size_t missing_glyphs = 0U;
};

struct UiFontTextMetrics {
    float width = 0.0F;
    float ascent = 0.0F;
    float descent = 0.0F;
    float line_height = 0.0F;
};

struct UiFontDiagnostics {
    std::string primary_family;
    std::string japanese_family;
    std::size_t glyph_count = 0U;
    std::size_t missing_glyphs = 0U;
    std::size_t atlas_pages = 1U;
    std::size_t cache_hits = 0U;
    std::size_t cache_misses = 0U;
    std::size_t text_draws = 0U;
};

[[nodiscard]] std::vector<std::uint32_t> utf8_to_codepoints(std::string_view text);
[[nodiscard]] std::string codepoints_to_utf8(std::span<const std::uint32_t> codepoints);

// Font ownership deliberately remains in the process. The Windows backend
// selects faces from DirectWrite's system collection; Linux uses Fontconfig
// and FreeType when available. Neither backend copies system font files into
// the game directory.
class UiFontSystem final {
public:
    static UiFontSystem& instance();
    // Independent atlas for worker-owned world lettering; never mutates the HUD atlas.
    static UiFontSystem& thread_instance();

    UiFontSystem(const UiFontSystem&) = delete;
    UiFontSystem& operator=(const UiFontSystem&) = delete;

    void ensure_text(std::string_view text);
    void ensure_codepoint(std::uint32_t codepoint);
    [[nodiscard]] const UiFontGlyph* find(std::uint32_t codepoint) const noexcept;
    [[nodiscard]] UiFontTextMetrics measure(std::string_view text, float size_px);
    [[nodiscard]] std::shared_ptr<const UiFontAtlas> atlas() const noexcept { return atlas_; }
    [[nodiscard]] UiFontDiagnostics diagnostics() const;
    [[nodiscard]] const TypographyTokens& tokens() const noexcept { return tokens_; }
    void note_text_draw() noexcept { ++text_draws_; }
    void reset();

private:
    UiFontSystem();
    ~UiFontSystem();

    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::shared_ptr<UiFontAtlas> atlas_;
    TypographyTokens tokens_{};
    std::size_t text_draws_ = 0U;
};

} // namespace metroplex::ui
