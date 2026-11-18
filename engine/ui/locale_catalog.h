#pragma once

#include <array>
#include <string_view>

namespace metroplex::ui {

struct LocaleCatalogEntry {
    std::string_view code;
    std::string_view bcp47;
    std::string_view native_name;
};

// 29 Steam languages (excluding Arabic per project localization scope).
inline constexpr std::array<LocaleCatalogEntry, 29> supported_locales{{
    {"ja", "ja-JP", "日本語"},
    {"en", "en-US", "English"},
    {"zh-CN", "zh-CN", "简体中文"},
    {"zh-TW", "zh-TW", "繁體中文"},
    {"ko", "ko-KR", "한국어"},
    {"de", "de-DE", "Deutsch"},
    {"fr", "fr-FR", "Français"},
    {"es", "es-ES", "Español (España)"},
    {"es-419", "es-419", "Español (Latinoamérica)"},
    {"pt-BR", "pt-BR", "Português (Brasil)"},
    {"pt", "pt-PT", "Português"},
    {"ru", "ru-RU", "Русский"},
    {"pl", "pl-PL", "Polski"},
    {"it", "it-IT", "Italiano"},
    {"nl", "nl-NL", "Nederlands"},
    {"tr", "tr-TR", "Türkçe"},
    {"uk", "uk-UA", "Українська"},
    {"cs", "cs-CZ", "Čeština"},
    {"hu", "hu-HU", "Magyar"},
    {"ro", "ro-RO", "Română"},
    {"bg", "bg-BG", "Български"},
    {"el", "el-GR", "Ελληνικά"},
    {"sv", "sv-SE", "Svenska"},
    {"da", "da-DK", "Dansk"},
    {"fi", "fi-FI", "Suomi"},
    {"no", "nb-NO", "Norsk"},
    {"th", "th-TH", "ไทย"},
    {"vi", "vi-VN", "Tiếng Việt"},
    {"id", "id-ID", "Bahasa Indonesia"},
}};

[[nodiscard]] constexpr const LocaleCatalogEntry* find_locale_by_code(std::string_view code) noexcept {
    for (const auto& entry : supported_locales) {
        if (entry.code == code) return &entry;
    }
    return nullptr;
}

[[nodiscard]] constexpr const LocaleCatalogEntry* find_locale_by_bcp47(std::string_view bcp47) noexcept {
    for (const auto& entry : supported_locales) {
        if (entry.bcp47 == bcp47) return &entry;
    }
    return nullptr;
}

[[nodiscard]] constexpr bool is_supported_language(std::string_view code) noexcept {
    return find_locale_by_code(code) != nullptr;
}

[[nodiscard]] constexpr bool is_japanese_language(std::string_view code) noexcept {
    return code.empty() || code == "ja" || code == "ja-JP";
}

[[nodiscard]] constexpr std::string_view to_bcp47(std::string_view code) noexcept {
    if (const auto* by_code = find_locale_by_code(code)) return by_code->bcp47;
    if (const auto* by_bcp47 = find_locale_by_bcp47(code)) return by_bcp47->bcp47;
    return "en-US";
}

[[nodiscard]] constexpr std::string_view normalize_settings_language(std::string_view value) noexcept {
    if (const auto* by_code = find_locale_by_code(value)) return by_code->code;
    if (const auto* by_bcp47 = find_locale_by_bcp47(value)) return by_bcp47->code;
    return "ja";
}

} // namespace metroplex::ui
