#pragma once

#include "engine/graphics/road_render.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>

namespace metroplex::graphics {

// Immutable, localized meshes shared by all reference-man pedestrian instances.
struct AuthoredPedestrianSet {
    std::array<std::shared_ptr<const RoadRenderMesh>, 3> lods;
};

[[nodiscard]] std::shared_ptr<const AuthoredPedestrianSet> load_authored_pedestrian_set(
    const std::filesystem::path& directory, std::string* error = nullptr);

} // namespace metroplex::graphics
