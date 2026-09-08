#pragma once

#include <filesystem>
#include <string>

namespace metroplex::core {

// Replaces destination with an already-written staging file without deleting
// the last known-good destination first. On failure, destination is preserved
// and the staging file is removed.
bool replace_file_atomically(const std::filesystem::path& staging,
    const std::filesystem::path& destination, std::string* error = nullptr);

} // namespace metroplex::core
