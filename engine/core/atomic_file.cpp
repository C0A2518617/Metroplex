#include "engine/core/atomic_file.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace metroplex::core {
namespace {
bool fail(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
    return false;
}
}

bool replace_file_atomically(const std::filesystem::path& staging,
    const std::filesystem::path& destination, std::string* error) {
    std::error_code ec;
    if (!destination.parent_path().empty()) {
        std::filesystem::create_directories(destination.parent_path(), ec);
        if (ec) {
            std::filesystem::remove(staging, ec);
            return fail(error, "cannot create destination directory");
        }
    }

#ifdef _WIN32
    if (MoveFileExW(staging.c_str(), destination.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        const auto code = GetLastError();
        std::filesystem::remove(staging, ec);
        return fail(error, "cannot atomically replace file (Windows error " +
            std::to_string(code) + ")");
    }
#else
    std::filesystem::rename(staging, destination, ec);
    if (ec) {
        const auto reason = ec.message();
        std::error_code ignored;
        std::filesystem::remove(staging, ignored);
        return fail(error, "cannot atomically replace file: " + reason);
    }
#endif
    return true;
}

} // namespace metroplex::core
