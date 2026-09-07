#pragma once

#include "product_version.h"

#include <string_view>

namespace metroplex::shipping {

inline constexpr std::string_view build_version = generated_build_version;
inline constexpr std::string_view product_name = "Metroplex";
inline constexpr std::string_view demo_brand = "Metroplex Demo";

enum class ProductEdition : unsigned char { Full, Demo };

[[nodiscard]] constexpr std::string_view edition_label(ProductEdition edition) noexcept {
    return edition == ProductEdition::Demo ? demo_brand : product_name;
}

} // namespace metroplex::shipping
