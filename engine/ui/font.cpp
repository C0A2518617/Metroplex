#include "engine/ui/font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#if defined(_WIN32)
#include <Windows.h>
#include <dwrite.h>
#include <wrl/client.h>
#elif defined(METROPLEX_HAS_FREETYPE_FONT)
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

namespace metroplex::ui {
namespace {

[[nodiscard]] std::uint32_t replacement_codepoint() noexcept { return 0xFFFDu; }

void append_codepoint(std::string& result, std::uint32_t cp) {
    if (cp <= 0x7Fu) {
        result.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        result.push_back(static_cast<char>(0xC0u | (cp >> 6U)));
        result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        result.push_back(static_cast<char>(0xE0u | (cp >> 12U)));
        result.push_back(static_cast<char>(0x80u | ((cp >> 6U) & 0x3Fu)));
        result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        result.push_back(static_cast<char>(0xF0u | (cp >> 18U)));
        result.push_back(static_cast<char>(0x80u | ((cp >> 12U) & 0x3Fu)));
        result.push_back(static_cast<char>(0x80u | ((cp >> 6U) & 0x3Fu)));
        result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

} // namespace

std::vector<std::uint32_t> utf8_to_codepoints(std::string_view text) {
    std::vector<std::uint32_t> result;
    result.reserve(text.size());
    for (std::size_t i = 0U; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        std::uint32_t cp = replacement_codepoint();
        std::size_t length = 1U;
        if (first < 0x80U) {
            cp = first;
        } else if ((first & 0xE0U) == 0xC0U && i + 1U < text.size()) {
            const auto b1 = static_cast<unsigned char>(text[i + 1U]);
            if ((b1 & 0xC0U) == 0x80U) {
                cp = (static_cast<std::uint32_t>(first & 0x1FU) << 6U) | (b1 & 0x3FU);
                length = cp >= 0x80U ? 2U : 1U;
            }
        } else if ((first & 0xF0U) == 0xE0U && i + 2U < text.size()) {
            const auto b1 = static_cast<unsigned char>(text[i + 1U]);
            const auto b2 = static_cast<unsigned char>(text[i + 2U]);
            if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
                cp = (static_cast<std::uint32_t>(first & 0x0FU) << 12U) |
                    (static_cast<std::uint32_t>(b1 & 0x3FU) << 6U) | (b2 & 0x3FU);
                length = cp >= 0x800U && !(cp >= 0xD800U && cp <= 0xDFFFU) ? 3U : 1U;
            }
        } else if ((first & 0xF8U) == 0xF0U && i + 3U < text.size()) {
            const auto b1 = static_cast<unsigned char>(text[i + 1U]);
            const auto b2 = static_cast<unsigned char>(text[i + 2U]);
            const auto b3 = static_cast<unsigned char>(text[i + 3U]);
            if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
                cp = (static_cast<std::uint32_t>(first & 0x07U) << 18U) |
                    (static_cast<std::uint32_t>(b1 & 0x3FU) << 12U) |
                    (static_cast<std::uint32_t>(b2 & 0x3FU) << 6U) | (b3 & 0x3FU);
                length = cp >= 0x10000U && cp <= 0x10FFFFU ? 4U : 1U;
            }
        }
        result.push_back(cp);
        i += length;
    }
    return result;
}

std::string codepoints_to_utf8(std::span<const std::uint32_t> codepoints) {
    std::string result;
    for (const auto cp : codepoints) append_codepoint(result, cp);
    return result;
}

struct UiFontSystem::Impl {
#if defined(_WIN32)
    using ComPtrFactory = Microsoft::WRL::ComPtr<IDWriteFactory>;
    using ComPtrFace = Microsoft::WRL::ComPtr<IDWriteFontFace>;
    ComPtrFactory factory;
    ComPtrFace primary;
    ComPtrFace japanese;
    std::vector<ComPtrFace> fallbacks;
    std::uint16_t primary_metrics_em = 2048U;
    std::uint16_t japanese_metrics_em = 2048U;
    bool com_initialized = false;
#elif defined(METROPLEX_HAS_FREETYPE_FONT)
    FT_Library library = nullptr;
    FT_Face primary = nullptr;
    FT_Face japanese = nullptr;
    std::vector<FT_Face> fallbacks;
    FcConfig* font_config = nullptr;

    ~Impl() {
        for (auto* face : fallbacks) if (face) FT_Done_Face(face);
        if (japanese) FT_Done_Face(japanese);
        if (primary) FT_Done_Face(primary);
        if (library) FT_Done_FreeType(library);
        if (font_config) FcConfigDestroy(font_config);
    }
#endif
    std::uint32_t pen_x = 2U;
    std::uint32_t pen_y = 2U;
    std::uint32_t row_height = 0U;
};

#if defined(_WIN32)
namespace {

using Microsoft::WRL::ComPtr;

[[nodiscard]] std::wstring wide(std::string_view value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
        result.data(), length);
    return result;
}

[[nodiscard]] std::string narrow(std::wstring_view value) {
    if (value.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length,
        nullptr, nullptr);
    return result;
}

bool choose_face(IDWriteFactory* factory, std::span<const char* const> candidates,
    ComPtr<IDWriteFontFace>& face, std::uint16_t& design_units, std::string& selected) {
    if (factory == nullptr) return false;
    ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection, FALSE))) return false;
    for (const auto* candidate : candidates) {
        const auto family_name = wide(candidate);
        UINT32 index = 0U;
        BOOL exists = FALSE;
        if (family_name.empty() || FAILED(collection->FindFamilyName(family_name.c_str(), &index, &exists)) || !exists) continue;
        ComPtr<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(index, &family))) continue;
        ComPtr<IDWriteFont> font;
        if (FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font))) continue;
        if (FAILED(font->CreateFontFace(&face))) continue;
        DWRITE_FONT_METRICS metrics{};
        face->GetMetrics(&metrics);
        design_units = metrics.designUnitsPerEm;
        selected = candidate;
        return true;
    }
    return false;
}

bool choose_face_from_system_file(IDWriteFactory* factory, std::span<const wchar_t* const> candidates,
    ComPtr<IDWriteFontFace>& face, std::uint16_t& design_units, std::string& selected) {
    if (factory == nullptr) return false;
    wchar_t windows_directory[MAX_PATH]{};
    const auto length = GetWindowsDirectoryW(windows_directory, MAX_PATH);
    if (length == 0U || length >= MAX_PATH - 8U) return false;
    std::wstring directory(windows_directory, length);
    directory += L"\\Fonts\\";
    for (const auto* file_name : candidates) {
        const auto path = directory + file_name;
        ComPtr<IDWriteFontFile> file;
        if (FAILED(factory->CreateFontFileReference(path.c_str(), nullptr, &file))) continue;
        BOOL supported = FALSE; DWRITE_FONT_FILE_TYPE file_type{}; DWRITE_FONT_FACE_TYPE face_type{}; UINT32 face_count = 0U;
        if (FAILED(file->Analyze(&supported, &file_type, &face_type, &face_count)) || !supported || face_count == 0U) continue;
        IDWriteFontFile* files[]{file.Get()};
        if (FAILED(factory->CreateFontFace(face_type, 1U, files, 0U, DWRITE_FONT_SIMULATIONS_NONE, &face))) continue;
        DWRITE_FONT_METRICS metrics{}; face->GetMetrics(&metrics); design_units = metrics.designUnitsPerEm;
        selected = narrow(file_name);
        return true;
    }
    return false;
}

} // namespace
#elif defined(METROPLEX_HAS_FREETYPE_FONT)
namespace {

// Match installed faces rather than assuming a font path or treating a Latin
// font returned by Fontconfig as Japanese-capable. The charset and the actual
// FreeType glyph indices must both cover the requested sample characters.
bool choose_system_face(FcConfig* config, FT_Library library, const char* language,
    std::span<const std::uint32_t> required, FT_UInt pixel_size,
    FT_Face& face, std::string& selected) {
    if (!config || !library) return false;
    const auto pattern_deleter = [](FcPattern* value) { FcPatternDestroy(value); };
    const auto charset_deleter = [](FcCharSet* value) { FcCharSetDestroy(value); };
    std::unique_ptr<FcPattern, decltype(pattern_deleter)> pattern(FcPatternCreate(), pattern_deleter);
    std::unique_ptr<FcCharSet, decltype(charset_deleter)> charset(FcCharSetCreate(), charset_deleter);
    if (!pattern || !charset) return false;
    for (const auto cp : required) FcCharSetAddChar(charset.get(), cp);
    FcPatternAddString(pattern.get(), FC_FAMILY, reinterpret_cast<const FcChar8*>("sans-serif"));
    FcPatternAddString(pattern.get(), FC_LANG, reinterpret_cast<const FcChar8*>(language));
    FcPatternAddInteger(pattern.get(), FC_WEIGHT, FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pattern.get(), FC_SLANT, FC_SLANT_ROMAN);
    FcPatternAddBool(pattern.get(), FC_SCALABLE, FcTrue);
    FcPatternAddCharSet(pattern.get(), FC_CHARSET, charset.get());
    FcConfigSubstitute(config, pattern.get(), FcMatchPattern);
    FcDefaultSubstitute(pattern.get());
    FcResult result = FcResultNoMatch;
    std::unique_ptr<FcPattern, decltype(pattern_deleter)> match(
        FcFontMatch(config, pattern.get(), &result), pattern_deleter);
    if (!match) return false;
    FcChar8* file = nullptr;
    FcChar8* family = nullptr;
    int face_index = 0;
    if (FcPatternGetString(match.get(), FC_FILE, 0, &file) != FcResultMatch) return false;
    FcPatternGetInteger(match.get(), FC_INDEX, 0, &face_index);
    FT_Face candidate = nullptr;
    if (FT_New_Face(library, reinterpret_cast<const char*>(file), face_index, &candidate) != 0) return false;
    const bool supported = FT_Select_Charmap(candidate, FT_ENCODING_UNICODE) == 0 &&
        FT_Set_Pixel_Sizes(candidate, 0U, pixel_size) == 0 &&
        std::all_of(required.begin(), required.end(), [candidate](std::uint32_t cp) {
            return FT_Get_Char_Index(candidate, cp) != 0U;
        });
    if (!supported) { FT_Done_Face(candidate); return false; }
    face = candidate;
    if (FcPatternGetString(match.get(), FC_FAMILY, 0, &family) == FcResultMatch)
        selected = reinterpret_cast<const char*>(family);
    else
        selected = candidate->family_name ? candidate->family_name : "system font";
    return true;
}

} // namespace
#endif

UiFontSystem& UiFontSystem::instance() {
    static UiFontSystem system;
    return system;
}

UiFontSystem& UiFontSystem::thread_instance() {
    thread_local UiFontSystem system;
    return system;
}

UiFontSystem::UiFontSystem() : impl_(std::make_unique<Impl>()), atlas_(std::make_shared<UiFontAtlas>()) {
    atlas_->pixels.assign(static_cast<std::size_t>(atlas_->width) * atlas_->height, 0U);
#if defined(_WIN32)
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    impl_->com_initialized = SUCCEEDED(com_result);
    Microsoft::WRL::ComPtr<IUnknown> dwrite_unknown;
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IUnknown),
        reinterpret_cast<IUnknown**>(dwrite_unknown.GetAddressOf())))) {
        dwrite_unknown.As(&impl_->factory);
        constexpr const char* primary_names[] = {"Segoe UI Variable", "Segoe UI", "Arial"};
        constexpr const char* japanese_names[] = {"Yu Gothic UI", "Yu Gothic", "Meiryo UI", "Meiryo", "Noto Sans JP"};
        constexpr const char* fallback_names[] = {
            "Microsoft YaHei UI", "Microsoft JhengHei UI", "Malgun Gothic", "Leelawadee UI", "Segoe UI Symbol"
        };
        choose_face(impl_->factory.Get(), primary_names, impl_->primary, impl_->primary_metrics_em, atlas_->primary_family);
        choose_face(impl_->factory.Get(), japanese_names, impl_->japanese, impl_->japanese_metrics_em, atlas_->japanese_family);
        for (const auto* candidate : fallback_names) {
            Impl::ComPtrFace extra;
            std::uint16_t extra_em = 2048U;
            std::string extra_name;
            const char* single[] = {candidate};
            if (choose_face(impl_->factory.Get(), single, extra, extra_em, extra_name) && extra) {
                impl_->fallbacks.push_back(std::move(extra));
            }
        }
        if (!impl_->primary) {
            constexpr const wchar_t* files[] = {L"segoeui.ttf"};
            choose_face_from_system_file(impl_->factory.Get(), files,
                impl_->primary, impl_->primary_metrics_em, atlas_->primary_family);
        }
        if (!impl_->japanese) {
            constexpr const wchar_t* files[] = {L"YuGothR.ttc"};
            choose_face_from_system_file(impl_->factory.Get(), files,
                impl_->japanese, impl_->japanese_metrics_em, atlas_->japanese_family);
        }
    }
    if (atlas_->primary_family.empty()) atlas_->primary_family = "system fallback";
    if (atlas_->japanese_family.empty()) atlas_->japanese_family = atlas_->primary_family;
    if (impl_->primary) {
        DWRITE_FONT_METRICS metrics{}; impl_->primary->GetMetrics(&metrics);
        const float scale = atlas_->canonical_size / static_cast<float>(metrics.designUnitsPerEm);
        atlas_->ascent = static_cast<float>(metrics.ascent) * scale;
        atlas_->descent = static_cast<float>(metrics.descent) * scale;
        atlas_->line_height = static_cast<float>(metrics.ascent + metrics.descent + metrics.lineGap) * scale;
    }
#elif defined(METROPLEX_HAS_FREETYPE_FONT)
    if (FT_Init_FreeType(&impl_->library) == 0) {
        impl_->font_config = FcInitLoadConfigAndFonts();
        constexpr std::uint32_t latin[] = {'M', '0', ' '};
        constexpr std::uint32_t japanese[] = {0x3042U, 0x30A2U, 0x99C5U}; // あア駅
        const auto pixels = static_cast<FT_UInt>(atlas_->canonical_size);
        choose_system_face(impl_->font_config, impl_->library, "en", latin, pixels,
            impl_->primary, atlas_->primary_family);
        choose_system_face(impl_->font_config, impl_->library, "ja", japanese, pixels,
            impl_->japanese, atlas_->japanese_family);
        constexpr std::pair<const char*, std::uint32_t> extra_scripts[] = {
            {"zh-cn", 0x57CEU}, {"zh-tw", 0x57CEU}, {"ko", 0xAC00U}, {"th", 0x0E01U}
        };
        for (const auto& [lang, sample] : extra_scripts) {
            FT_Face extra = nullptr;
            std::string extra_name;
            const std::uint32_t required[] = {sample};
            if (choose_system_face(impl_->font_config, impl_->library, lang, required, pixels, extra, extra_name) && extra) {
                impl_->fallbacks.push_back(extra);
            }
        }
    }
    if (atlas_->primary_family.empty()) atlas_->primary_family = "unavailable";
    if (atlas_->japanese_family.empty()) atlas_->japanese_family = "unavailable";
    const auto metrics_face = impl_->primary ? impl_->primary : impl_->japanese;
    if (metrics_face) {
        const auto& metrics = metrics_face->size->metrics;
        atlas_->ascent = static_cast<float>(metrics.ascender) / 64.0F;
        atlas_->descent = -static_cast<float>(metrics.descender) / 64.0F;
        atlas_->line_height = static_cast<float>(metrics.height) / 64.0F;
    }
#else
    atlas_->primary_family = "Metric-only fallback";
    atlas_->japanese_family = "unavailable";
#endif
    // Space is deliberately seeded so measurement remains stable before the
    // first visible glyph is requested.
    ensure_codepoint(' ');
}

UiFontSystem::~UiFontSystem() {
#if defined(_WIN32)
    if (impl_ && impl_->com_initialized) CoUninitialize();
#endif
}

void UiFontSystem::reset() {
    const auto old_atlas = atlas_;
    atlas_ = std::make_shared<UiFontAtlas>();
    atlas_->pixels.assign(static_cast<std::size_t>(atlas_->width) * atlas_->height, 0U);
    if (old_atlas) {
        atlas_->primary_family = old_atlas->primary_family;
        atlas_->japanese_family = old_atlas->japanese_family;
        atlas_->ascent = old_atlas->ascent;
        atlas_->descent = old_atlas->descent;
        atlas_->line_height = old_atlas->line_height;
    }
    impl_->pen_x = 2U; impl_->pen_y = 2U; impl_->row_height = 0U;
    text_draws_ = 0U;
    ensure_codepoint(' ');
}

void UiFontSystem::ensure_text(std::string_view text) {
    for (const auto cp : utf8_to_codepoints(text)) ensure_codepoint(cp);
}

void UiFontSystem::ensure_codepoint(std::uint32_t codepoint) {
    if (atlas_->glyphs.contains(codepoint)) { ++atlas_->cache_hits; return; }
    ++atlas_->cache_misses;
    UiFontGlyph glyph{};
    glyph.codepoint = codepoint;
#if defined(_WIN32)
    IDWriteFontFace* selected_face = impl_->primary.Get();
    std::uint16_t index = 0U;
    const UINT32 scalar = codepoint;
    if (selected_face) selected_face->GetGlyphIndicesW(&scalar, 1U, &index);
    if ((index == 0U || selected_face == nullptr) && impl_->japanese) {
        selected_face = impl_->japanese.Get();
        index = 0U;
        selected_face->GetGlyphIndicesW(&scalar, 1U, &index);
    }
    if (index == 0U || selected_face == nullptr) {
        for (const auto& extra : impl_->fallbacks) {
            if (!extra) continue;
            std::uint16_t extra_index = 0U;
            extra->GetGlyphIndicesW(&scalar, 1U, &extra_index);
            if (extra_index != 0U) {
                selected_face = extra.Get();
                index = extra_index;
                break;
            }
        }
    }
    if (selected_face && index != 0U) {
        DWRITE_FONT_METRICS metrics{}; selected_face->GetMetrics(&metrics);
        const float em_scale = atlas_->canonical_size / static_cast<float>(metrics.designUnitsPerEm);
        DWRITE_GLYPH_METRICS design{};
        if (SUCCEEDED(selected_face->GetDesignGlyphMetrics(&index, 1U, &design, FALSE))) {
            glyph.advance = static_cast<float>(design.advanceWidth) * em_scale;
        }
        glyph.advance = std::max(1.0F, glyph.advance);
        const float baseline = atlas_->ascent;
        const float advance = glyph.advance;
        DWRITE_GLYPH_RUN run{selected_face, atlas_->canonical_size, 1U, &index, &advance, nullptr, FALSE, 0U};
        ComPtr<IDWriteGlyphRunAnalysis> analysis;
        if (impl_->factory && SUCCEEDED(impl_->factory->CreateGlyphRunAnalysis(&run, 1.0F, nullptr,
            DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL, 0.0F, baseline, &analysis))) {
            RECT bounds{};
            if (SUCCEEDED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &bounds)) &&
                bounds.right > bounds.left && bounds.bottom > bounds.top) {
                const auto width = static_cast<std::uint32_t>(bounds.right - bounds.left);
                const auto height = static_cast<std::uint32_t>(bounds.bottom - bounds.top);
                if (impl_->pen_x + width + 2U >= atlas_->width) { impl_->pen_x = 2U; impl_->pen_y += impl_->row_height + 2U; impl_->row_height = 0U; }
                if (impl_->pen_y + height + 2U < atlas_->height) {
                    const auto size = static_cast<UINT32>(static_cast<std::size_t>(width) * height);
                    std::vector<BYTE> alpha(size, 0U);
                    if (SUCCEEDED(analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &bounds, alpha.data(), size))) {
                        for (std::uint32_t y = 0U; y < height; ++y) {
                            std::memcpy(atlas_->pixels.data() + static_cast<std::size_t>(impl_->pen_y + y) * atlas_->width + impl_->pen_x,
                                alpha.data() + static_cast<std::size_t>(y) * width, width);
                        }
                        glyph.u0 = static_cast<float>(impl_->pen_x) / static_cast<float>(atlas_->width);
                        glyph.v0 = static_cast<float>(impl_->pen_y) / static_cast<float>(atlas_->height);
                        glyph.u1 = static_cast<float>(impl_->pen_x + width) / static_cast<float>(atlas_->width);
                        glyph.v1 = static_cast<float>(impl_->pen_y + height) / static_cast<float>(atlas_->height);
                        glyph.bearing_x = static_cast<float>(bounds.left);
                        glyph.bearing_y = static_cast<float>(bounds.top) - baseline;
                        glyph.width = static_cast<float>(width);
                        glyph.height = static_cast<float>(height);
                        glyph.drawable = true;
                        impl_->pen_x += width + 2U;
                        impl_->row_height = std::max(impl_->row_height, height);
                    }
                }
            }
        }
        if (!glyph.drawable && codepoint == ' ') glyph.advance = std::max(glyph.advance, atlas_->canonical_size * 0.35F);
        if (index == 0U) ++atlas_->missing_glyphs;
        atlas_->glyphs.emplace(codepoint, glyph);
        ++atlas_->generation;
        return;
    }
#elif defined(METROPLEX_HAS_FREETYPE_FONT)
    FT_Face selected_face = impl_->primary;
    FT_UInt index = selected_face ? FT_Get_Char_Index(selected_face, codepoint) : 0U;
    if (index == 0U && impl_->japanese) {
        selected_face = impl_->japanese;
        index = FT_Get_Char_Index(selected_face, codepoint);
    }
    if (index == 0U) {
        for (auto* extra : impl_->fallbacks) {
            if (!extra) continue;
            const FT_UInt extra_index = FT_Get_Char_Index(extra, codepoint);
            if (extra_index != 0U) {
                selected_face = extra;
                index = extra_index;
                break;
            }
        }
    }
    if (selected_face && index != 0U && FT_Load_Glyph(selected_face, index, FT_LOAD_DEFAULT) == 0 &&
        FT_Render_Glyph(selected_face->glyph, FT_RENDER_MODE_NORMAL) == 0) {
        const auto& slot = *selected_face->glyph;
        const auto& bitmap = slot.bitmap;
        glyph.advance = static_cast<float>(slot.advance.x) / 64.0F;
        const auto width = bitmap.width;
        const auto height = bitmap.rows;
        if (bitmap.buffer && width > 0U && height > 0U && width + 4U < atlas_->width &&
            height + 4U < atlas_->height &&
            (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY || bitmap.pixel_mode == FT_PIXEL_MODE_MONO)) {
            if (impl_->pen_x + width + 2U >= atlas_->width) {
                impl_->pen_x = 2U; impl_->pen_y += impl_->row_height + 2U; impl_->row_height = 0U;
            }
            if (impl_->pen_y + height + 2U < atlas_->height) {
                for (std::uint32_t y = 0U; y < height; ++y) {
                    const auto row = bitmap.pitch >= 0 ? y : height - 1U - y;
                    const auto* source = bitmap.buffer + static_cast<std::size_t>(row) *
                        static_cast<std::size_t>(std::abs(bitmap.pitch));
                    auto* destination = atlas_->pixels.data() +
                        static_cast<std::size_t>(impl_->pen_y + y) * atlas_->width + impl_->pen_x;
                    for (std::uint32_t x = 0U; x < width; ++x) {
                        if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
                            destination[x] = (source[x / 8U] & (0x80U >> (x % 8U))) != 0U ? 255U : 0U;
                        else
                            destination[x] = static_cast<std::uint8_t>(static_cast<unsigned>(source[x]) *
                                255U / std::max(1U, static_cast<unsigned>(bitmap.num_grays) - 1U));
                    }
                }
                glyph.u0 = static_cast<float>(impl_->pen_x) / static_cast<float>(atlas_->width);
                glyph.v0 = static_cast<float>(impl_->pen_y) / static_cast<float>(atlas_->height);
                glyph.u1 = static_cast<float>(impl_->pen_x + width) / static_cast<float>(atlas_->width);
                glyph.v1 = static_cast<float>(impl_->pen_y + height) / static_cast<float>(atlas_->height);
                glyph.bearing_x = static_cast<float>(slot.bitmap_left);
                glyph.bearing_y = -static_cast<float>(slot.bitmap_top);
                glyph.width = static_cast<float>(width);
                glyph.height = static_cast<float>(height);
                glyph.drawable = true;
                impl_->pen_x += width + 2U;
                impl_->row_height = std::max(impl_->row_height, height);
            }
        }
        atlas_->glyphs.emplace(codepoint, glyph);
        ++atlas_->generation;
        return;
    }
    // A missing installed glyph stays blank and is reported. Do not silently
    // turn a Latin face's .notdef box into purported Japanese lettering.
    if (codepoint >= 0x20U && codepoint != 0x7FU && codepoint != replacement_codepoint())
        ++atlas_->missing_glyphs;
#endif
    // Builds without a rasterizer retain metrics for headless layout tools.
    glyph.advance = codepoint == ' ' ? atlas_->canonical_size * 0.35F : atlas_->canonical_size * 0.60F;
    glyph.width = codepoint == ' ' ? 0.0F : atlas_->canonical_size * 0.55F;
    glyph.height = codepoint == ' ' ? 0.0F : atlas_->canonical_size * 0.72F;
    glyph.drawable = false;
    if (codepoint == replacement_codepoint()) ++atlas_->missing_glyphs;
    atlas_->glyphs.emplace(codepoint, glyph);
    ++atlas_->generation;
}

const UiFontGlyph* UiFontSystem::find(std::uint32_t codepoint) const noexcept {
    const auto found = atlas_->glyphs.find(codepoint);
    return found == atlas_->glyphs.end() ? nullptr : &found->second;
}

UiFontTextMetrics UiFontSystem::measure(std::string_view text, float size_px) {
    ensure_text(text);
    const float scale = size_px / atlas_->canonical_size;
    UiFontTextMetrics result{0.0F, atlas_->ascent * scale, atlas_->descent * scale, atlas_->line_height * scale};
    for (const auto cp : utf8_to_codepoints(text)) {
        const auto* glyph = find(cp);
        if (glyph) result.width += glyph->advance * scale;
    }
    return result;
}

UiFontDiagnostics UiFontSystem::diagnostics() const {
    return {atlas_->primary_family, atlas_->japanese_family, atlas_->glyphs.size(), atlas_->missing_glyphs,
        atlas_->atlas_pages, atlas_->cache_hits, atlas_->cache_misses, text_draws_};
}

} // namespace metroplex::ui
