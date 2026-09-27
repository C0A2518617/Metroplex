#include "engine/graphics/pv_city_map.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
template<class T> void write(std::ofstream& stream, T value) {
    stream.write(reinterpret_cast<const char*>(&value), sizeof(value));
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void fixture(const std::filesystem::path& path, std::uint32_t city,
    std::uint8_t visual, float height) {
    std::ofstream stream(path, std::ios::binary);
    constexpr std::array<char, 8> magic{'M','P','X','P','V','0','1','\0'};
    stream.write(magic.data(), magic.size());
    write(stream, 1U);
    for (const float bound : {-100.0F, -100.0F, 100.0F, 100.0F}) write(stream, bound);
    write(stream, 1U); write(stream, 0U); write(stream, city);
    for (const float value : {13.0F, -17.0F, 12.0F, 18.0F, .37F, height})
        write(stream, value);
    write(stream, visual);
}
}

int main() {
    const auto path = std::filesystem::temp_directory_path() / "metroplex_pv_models_test.bin";
    try {
        for (const std::uint32_t city : {1U, 2U}) {
            for (std::uint8_t visual = 60; visual <= 68; ++visual) {
                const float height = std::array<float, 3>{9.0F, 32.0F, 130.0F}[(visual - 60U) % 3U];
                fixture(path, city, visual, height);
                metroplex::graphics::PvCityMap map;
                std::string error;
                require(metroplex::graphics::load_pv_city_map(path, map, &error), error.c_str());
                const auto& mesh = map.overview.overlay;
                require(map.buildings == 1 && mesh.vertices.size() > 8, "missing model components");
                require(mesh.vertices.size() <= 48, "city model exceeds compact geometry budget");
                require(mesh.vertices.size() == mesh.structural_values.size(), "material stream mismatch");
                float max_height = 0;
                std::size_t base_corners = 0;
                for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                    const auto& p = mesh.vertices[i].position;
                    const float dx = p[0] - 13.0F, dz = p[2] + 17.0F;
                    const float u = dx * std::cos(.37F) + dz * std::sin(.37F);
                    const float v = -dx * std::sin(.37F) + dz * std::cos(.37F);
                    require(std::abs(u) <= 6.001F && std::abs(v) <= 9.001F, "model escapes source footprint");
                    require(p[1] >= .119F && p[1] <= height + .001F, "model escapes source height");
                    if (std::abs(p[1] - .12F) < .001F &&
                        std::abs(std::abs(u) - 6.0F) < .001F &&
                        std::abs(std::abs(v) - 9.0F) < .001F) ++base_corners;
                    max_height = std::max(max_height, p[1]);
                    require(mesh.structural_values[i] == visual, "wrong model family material");
                }
                require(base_corners == 4, "ground footprint must exactly match source rectangle");
                require(std::abs(max_height - height) < .001F, "model does not preserve source maximum height");
                for (const auto index : mesh.indices)
                    require(index < mesh.vertices.size(), "invalid mesh index");
            }
        }
        for (const float height : {443.2F, 541.3F}) {
            fixture(path, 2U, 68U, height);
            metroplex::graphics::PvCityMap map;
            require(metroplex::graphics::load_pv_city_map(path, map), "landmark height rejected");
            float top_width = 0;
            for (const auto& vertex : map.overview.overlay.vertices) {
                if (vertex.position[1] == height)
                    top_width = std::max(top_width, std::hypot(vertex.position[0] - 13.0F,
                        vertex.position[2] + 17.0F));
            }
            require(top_width < .4F, "landmark antenna rendered as full-width occupied floors");
        }
        for (const auto city : {3U, 255U}) {
            fixture(path, city, 60U, 10.0F);
            metroplex::graphics::PvCityMap map;
            require(!metroplex::graphics::load_pv_city_map(path, map), "invalid city style accepted");
        }
        fixture(path, 1U, 60U, 551.0F);
        metroplex::graphics::PvCityMap map;
        require(!metroplex::graphics::load_pv_city_map(path, map), "out of range height accepted");
        std::filesystem::remove(path);
        std::cout << "PV model families, dimensions, and landmark envelopes passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::filesystem::remove(path);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
