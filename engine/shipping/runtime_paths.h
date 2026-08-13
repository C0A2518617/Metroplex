#pragma once

#include <filesystem>
#include <string>

namespace metroplex::shipping {

struct RuntimePaths {
    std::filesystem::path install_root;
    std::filesystem::path asset_root;
    std::filesystem::path user_data_root;
    std::filesystem::path save_root;
    std::filesystem::path settings_path;
    std::filesystem::path log_root;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] static RuntimePaths from_executable(const std::filesystem::path& executable);
    [[nodiscard]] static RuntimePaths from_process();
};

[[nodiscard]] std::filesystem::path user_data_root();
[[nodiscard]] bool is_portable_asset_reference(const std::filesystem::path& path) noexcept;

} // namespace metroplex::shipping
