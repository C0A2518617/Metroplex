#pragma once

#include <filesystem>
#include <string_view>

namespace metroplex::core {
// Append an ASCII file suffix without narrowing the existing native path.
inline std::filesystem::path path_with_suffix(std::filesystem::path path,
    std::string_view suffix) {
    path += suffix;
    return path;
}
}
