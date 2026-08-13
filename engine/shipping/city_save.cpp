#include "engine/shipping/city_save.h"

#include <array>
#include <fstream>
#include <vector>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace metroplex::shipping {
namespace {
constexpr std::array<char, 8> magic{'M', 'P', 'L', 'X', 'C', 'I', 'T', 'Y'};
constexpr std::uint32_t version = 1U;
template <typename T> bool write(std::ostream& out, const T& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); return static_cast<bool>(out); }
template <typename T> bool read(std::istream& in, T& value) { in.read(reinterpret_cast<char*>(&value), sizeof(value)); return static_cast<bool>(in); }
bool fail(std::string* error, const char* message) { if (error != nullptr) *error = message; return false; }
bool read_bytes(const std::filesystem::path& path, std::vector<char>& bytes, std::string* error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate); if (!in) return fail(error, "cannot open city component");
    const auto size = in.tellg(); if (size < 0 || static_cast<std::uint64_t>(size) > 2ULL * 1024ULL * 1024ULL * 1024ULL) return fail(error, "city component is too large");
    bytes.resize(static_cast<std::size_t>(size)); in.seekg(0); in.read(bytes.data(), static_cast<std::streamsize>(bytes.size())); return static_cast<bool>(in) || bytes.empty();
}
bool replace_atomic(const std::filesystem::path& temp, const std::filesystem::path& destination, const std::filesystem::path& backup, std::string* error) {
    std::error_code ec; const bool had_destination = std::filesystem::exists(destination, ec); ec.clear();
    if (!destination.parent_path().empty()) std::filesystem::create_directories(destination.parent_path(), ec);
    if (had_destination) { ec.clear(); std::filesystem::copy_file(destination, backup, std::filesystem::copy_options::overwrite_existing, ec); if (ec) return fail(error, "cannot create city backup"); }
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(error, "cannot replace city save");
#else
    ec.clear(); std::filesystem::remove(destination, ec); ec.clear(); std::filesystem::rename(temp, destination, ec); if (ec) return fail(error, "cannot replace city save");
#endif
    if (!had_destination) { ec.clear(); std::filesystem::copy_file(destination, backup, std::filesystem::copy_options::overwrite_existing, ec); if (ec) return fail(error, "cannot create initial city backup"); }
    return true;
}
}

bool save_city(const std::filesystem::path& path, const CitySaveState& state, const game::SaveMetadata& metadata, std::string* error) {
    const auto base = path.string() + ".components"; const auto session_path = base + ".session"; const auto world_path = base + ".world"; const auto temp = path.string() + ".tmp";
    std::error_code ec; if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), ec);
    if (!game::save_game_session(session_path, state.session, error, metadata)) return false;
    if (!persistence::save_world(world_path, state.world, nullptr, nullptr)) { std::filesystem::remove(session_path, ec); return fail(error, "cannot write city world"); }
    std::vector<char> session_bytes; std::vector<char> world_bytes;
    if (!read_bytes(session_path, session_bytes, error) || !read_bytes(world_path, world_bytes, error)) { std::filesystem::remove(session_path, ec); std::filesystem::remove(world_path, ec); return false; }
    std::ofstream out(temp, std::ios::binary | std::ios::trunc); if (!out || !out.write(magic.data(), magic.size()) || !write(out, version) || !write(out, static_cast<std::uint64_t>(session_bytes.size())) || !write(out, static_cast<std::uint64_t>(world_bytes.size())) || !session_bytes.empty() && !out.write(session_bytes.data(), static_cast<std::streamsize>(session_bytes.size())) || !world_bytes.empty() && !out.write(world_bytes.data(), static_cast<std::streamsize>(world_bytes.size()))) { std::filesystem::remove(session_path, ec); std::filesystem::remove(world_path, ec); std::filesystem::remove(temp, ec); return fail(error, "cannot write city save"); }
    out.flush(); out.close(); std::filesystem::remove(session_path, ec); std::filesystem::remove(world_path, ec);
    return replace_atomic(temp, path, path.string() + ".bak", error);
}

bool load_city(const std::filesystem::path& path, CitySaveState& state, std::string* error, game::SaveMetadata* metadata) {
    std::ifstream in(path, std::ios::binary); if (!in) return fail(error, "cannot open city save"); std::array<char, 8> header{}; std::uint32_t file_version{}; std::uint64_t session_size{}, world_size{};
    if (!in.read(header.data(), header.size()) || header != magic || !read(in, file_version) || file_version != version || !read(in, session_size) || !read(in, world_size) || session_size > 64ULL * 1024ULL * 1024ULL || world_size > 2ULL * 1024ULL * 1024ULL * 1024ULL) return fail(error, "invalid city save header");
    std::vector<char> session_bytes(static_cast<std::size_t>(session_size)); std::vector<char> world_bytes(static_cast<std::size_t>(world_size));
    if ((!session_bytes.empty() && !in.read(session_bytes.data(), static_cast<std::streamsize>(session_bytes.size()))) || (!world_bytes.empty() && !in.read(world_bytes.data(), static_cast<std::streamsize>(world_bytes.size())))) return fail(error, "truncated city save");
    const auto base = path.string() + ".load"; const auto session_path = base + ".session"; const auto world_path = base + ".world"; std::error_code ec;
    { std::ofstream out(session_path, std::ios::binary | std::ios::trunc); if (!out.write(session_bytes.data(), static_cast<std::streamsize>(session_bytes.size()))) return fail(error, "cannot stage city session"); }
    { std::ofstream out(world_path, std::ios::binary | std::ios::trunc); if (!out.write(world_bytes.data(), static_cast<std::streamsize>(world_bytes.size()))) return fail(error, "cannot stage city world"); }
    const bool session_ok = game::load_game_session(session_path, state.session, error, metadata); persistence::SaveError world_error{}; const bool world_ok = persistence::load_world(world_path, state.world, nullptr, &world_error); std::filesystem::remove(session_path, ec); std::filesystem::remove(world_path, ec);
    if (!session_ok) return false; if (!world_ok) return fail(error, world_error.message.empty() ? "invalid city world" : world_error.message.c_str()); return true;
}
}
