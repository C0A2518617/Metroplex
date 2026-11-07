#include "engine/persistence/building_save.h"
#include "engine/persistence/world_save.h"
#include "engine/shipping/city_save.h"
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <vector>
using namespace metroplex;
namespace {
unsigned checks = 0;
void require(bool value, const char* message) { ++checks; if (!value) throw std::runtime_error(message); }
template<class T> T read(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    require(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset, "bounded test schema read");
    T value{}; std::memcpy(&value, bytes.data() + offset, sizeof(T)); return value;
}
template<class T> void write(std::vector<std::uint8_t>& bytes, std::size_t offset, T value) {
    require(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset, "bounded test schema write");
    std::memcpy(bytes.data() + offset, &value, sizeof(T));
}
std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    require(static_cast<bool>(file), "open fixture output");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
void checked_write(const std::filesystem::path& path, std::vector<std::uint8_t> bytes) {
    require(!std::filesystem::exists(path), "never overwrite existing file");
    write<std::uint64_t>(bytes, 32U, 0U);
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto value : bytes) { hash ^= value; hash *= 1099511628211ULL; }
    write(bytes, 32U, hash);
    std::ofstream file(path, std::ios::binary);
    require(static_cast<bool>(file.write(reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()))), "write isolated malformed fixture");
}
void run(const std::filesystem::path& source, const std::filesystem::path& output) {
    static_assert(persistence::SaveFormatVersion == 30U);
    static_assert(persistence::BuildingSaveVersion == 14U);
    require(!std::filesystem::exists(output), "test output must be a fresh isolated directory");
    auto city = std::make_unique<shipping::CitySaveState>(); std::string message;
    const bool loaded = shipping::load_city(source, *city, &message);
    require(loaded, message.c_str());
    const auto expected_hash = persistence::authoritative_state_hash(city->world);
    std::filesystem::create_directories(output);
    const auto normal = output / "world28.mplxsave";
    persistence::SaveError error;
    require(persistence::save_world(normal, city->world, nullptr, &error), "save full valid world28");
    auto restored = std::make_unique<persistence::WorldSaveState>();
    require(persistence::load_world(normal, *restored, nullptr, &error), "world28 load");
    require(persistence::authoritative_state_hash(*restored) == expected_hash, "complete authoritative world roundtrip");
    auto bytes = read_file(normal);
    require(read<std::uint32_t>(bytes, 8U) == persistence::SaveFormatVersion, "new outer format declared");
    const auto count = read<std::uint32_t>(bytes, 20U);
    std::size_t section_version = 0U;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto offset = 40U + 32U * index;
        if (read<std::uint32_t>(bytes, offset) == 20U) section_version = offset + 4U;
    }
    require(section_version != 0U && read<std::uint32_t>(bytes, section_version) == 14U,
        "world28 contains building section14");
    write<std::uint32_t>(bytes, section_version, 13U);
    const auto downgrade = output / "inconsistent-world28-building13.mplxsave";
    checked_write(downgrade, bytes);
    const auto before = persistence::authoritative_state_hash(*restored);
    require(!persistence::load_world(downgrade, *restored, nullptr, &error), "new world cannot downgrade away ledger");
    require(error.code == persistence::SaveErrorCode::UnsupportedVersion &&
        error.message.find("requires building section version 14") != std::string::npos,
        "explicit required-ledger schema error");
    require(persistence::authoritative_state_hash(*restored) == before, "schema failure leaves destination unchanged");
    bytes = read_file(normal); write<std::uint32_t>(bytes, 8U, persistence::SaveFormatVersion + 1U);
    const auto future = output / "future-world29.mplxsave"; checked_write(future, bytes);
    require(!persistence::load_world(future, *restored, nullptr, &error) &&
        error.code == persistence::SaveErrorCode::UnsupportedVersion, "future world rejected");
    require(persistence::authoritative_state_hash(*restored) == before, "future version preserves destination");
}
}
int main(int argc, char** argv) try {
    require(argc == 3, "usage: private_procurement_world_save_tests copied-city-save fresh-output-directory");
    run(argv[1], argv[2]);
    std::cout << "private procurement world save: " << checks << " checks PASS\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << "private procurement world save: " << error.what() << '\n'; return 1;
}
