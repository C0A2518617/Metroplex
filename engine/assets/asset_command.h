#pragma once

#include "engine/assets/asset_builder.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace metroplex::assets {

struct AssetCommandReport {
    std::size_t commands_applied = 0U;
};

// Applies a bounded version-1 JSON command batch transactionally. The input
// document is unchanged when parsing, command execution, or final validation
// fails. A new batch must begin with `new` when the input has no identity.
[[nodiscard]] bool apply_asset_command_json(std::string_view json,
    AssetDocument& document, AssetCommandReport* report = nullptr,
    std::string* error = nullptr);

} // namespace metroplex::assets
