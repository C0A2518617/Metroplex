#include "engine/shipping/runtime_paths.h"

#include <cstdlib>
#include <string_view>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace metroplex::shipping {
namespace {
std::filesystem::path environment_path(const char* name) {
#ifdef _MSC_VER
    if (name == nullptr || *name == '\0') return {};
    std::wstring wide_name;
    for (const unsigned char ch : std::string_view{name}) wide_name.push_back(static_cast<wchar_t>(ch));
    wchar_t* value = nullptr; std::size_t length = 0U;
    if (_wdupenv_s(&value, &length, wide_name.c_str()) == 0 && value != nullptr && length > 1U) {
        std::filesystem::path result{value}; std::free(value); return result;
    }
    if (value != nullptr) std::free(value);
#else
    if (const char* value = std::getenv(name); value != nullptr && *value != '\0') return value;
#endif
    return {};
}
}

std::filesystem::path user_data_root() {
#ifdef _WIN32
    if (auto root = environment_path("LOCALAPPDATA"); !root.empty()) return root / "Metroplex";
#endif
    if (auto root = environment_path("XDG_DATA_HOME"); !root.empty()) return root / "Metroplex";
    if (auto root = environment_path("APPDATA"); !root.empty()) return root / "Metroplex";
    return std::filesystem::temp_directory_path() / "Metroplex";
}

RuntimePaths RuntimePaths::from_executable(const std::filesystem::path& executable) {
    RuntimePaths result{};
    result.install_root = executable.empty() ? std::filesystem::current_path() : executable.parent_path();
    if (result.install_root.empty()) result.install_root = std::filesystem::current_path();
    result.asset_root = result.install_root / "assets";
    result.user_data_root = shipping::user_data_root();
    result.save_root = result.user_data_root / "saves";
    result.settings_path = result.user_data_root / "settings.ini";
    result.log_root = result.user_data_root / "logs";
    return result;
}

RuntimePaths RuntimePaths::from_process() {
#ifdef _WIN32
    std::wstring buffer(1024, L'\0');
    for (;;) {
        const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0U) break;
        if (length < buffer.size() - 1U) { buffer.resize(length); return from_executable(buffer); }
        buffer.resize(buffer.size() * 2U);
    }
#endif
    return from_executable(std::filesystem::current_path() / "metroplex.exe");
}

bool RuntimePaths::valid() const noexcept {
    return !install_root.empty() && !asset_root.empty() && !user_data_root.empty() && !save_root.empty() && !settings_path.empty() && !log_root.empty();
}

bool is_portable_asset_reference(const std::filesystem::path& path) noexcept {
    if (path.empty() || path.is_absolute()) return false;
    for (const auto& part : path) if (part == "..") return false;
    return true;
}
}
