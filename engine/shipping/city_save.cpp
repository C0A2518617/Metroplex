#include "engine/shipping/city_save.h"

#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <memory>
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
// Bounded copy for city envelopes. Full decoding and durable read-back
// validation still run after staging; no checksum or recovery check is skipped.
bool copy_component(std::istream& in,std::ostream& out,std::uint64_t bytes) {
    std::array<char,64U*1024U> buffer{};
    while (bytes!=0U) {
        const auto count=static_cast<std::streamsize>(std::min<std::uint64_t>(bytes,buffer.size()));
        if (!in.read(buffer.data(),count) || !out.write(buffer.data(),count)) return false;
        bytes-=static_cast<std::uint64_t>(count);
    }
    return true;
}
// Atomically claim a private directory: concurrent readers must never share
// staging files, and importing a save must not require a writable source folder.
class LoadStaging {
public:
    std::filesystem::path directory;
    bool create() {
        std::error_code ec;
        const auto root = std::filesystem::temp_directory_path(ec);
        if (ec) return false;
        static std::atomic<std::uint64_t> sequence{0};
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            const auto name = "metroplex-load-" + std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()) +
                "-" + std::to_string(sequence.fetch_add(1));
            const auto candidate = root / name;
            if (std::filesystem::create_directory(candidate, ec)) {
                directory = candidate;
                return true;
            }
            if (ec) return false;
        }
        return false;
    }
    ~LoadStaging() {
        if (!directory.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(directory, ec);
        }
    }
};
bool stage_component(const std::filesystem::path& path,std::istream& in,std::uint64_t bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!copy_component(in,out,bytes)) return false;
    out.flush();
    out.close();
    return static_cast<bool>(out);
}
bool validate_city_file(const std::filesystem::path& path) {
    auto checked = std::make_unique<CitySaveState>();
    game::SaveMetadata metadata{};
    std::string validation_error;
    return load_city(path, *checked, &validation_error, &metadata);
}
bool flush_city_file(const std::filesystem::path& path) {
#ifdef _WIN32
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    const bool flushed=FlushFileBuffers(file)!=FALSE;
    const bool closed=CloseHandle(file)!=FALSE;
    return flushed&&closed;
#else
    (void)path;
    return true;
#endif
}
bool replace_atomic(const std::filesystem::path& temp, const std::filesystem::path& destination, const std::filesystem::path& backup, std::string* error) {
    std::error_code ec; const bool had_destination = std::filesystem::exists(destination, ec); ec.clear();
    if (!destination.parent_path().empty()) std::filesystem::create_directories(destination.parent_path(), ec);
    const bool destination_is_valid = had_destination && validate_city_file(destination);
    // A valid destination is about to become the new backup, so decoding the
    // old backup first would add a full large-city load with no safety value.
    bool backup_is_valid = destination_is_valid;
    if (!destination_is_valid)
        backup_is_valid = std::filesystem::is_regular_file(backup, ec) && !ec &&
            validate_city_file(backup);
    ec.clear();
    if (destination_is_valid) {
        std::filesystem::copy_file(destination, backup,
            std::filesystem::copy_options::overwrite_existing, ec);
        // The backup is the last recovery boundary after primary replacement.
        // A successful byte count is insufficient evidence: decode the flushed
        // copy before the old recovery generation can be considered replaced.
        if (ec || !flush_city_file(backup) || !validate_city_file(backup))
            return fail(error, "cannot create verified city backup");
        backup_is_valid = true;
    } else if (!backup_is_valid) {
        // Never overwrite a known-good recovery generation with a corrupt
        // primary. If neither existing generation is usable, seed recovery
        // from the already verified temporary save before replacing primary.
        std::filesystem::copy_file(temp, backup,
            std::filesystem::copy_options::overwrite_existing, ec);
        if (ec || !flush_city_file(backup) || !validate_city_file(backup))
            return fail(error, "cannot create verified city backup");
        backup_is_valid = true;
    }
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(error, "cannot replace city save");
#else
    ec.clear(); std::filesystem::remove(destination, ec); ec.clear(); std::filesystem::rename(temp, destination, ec); if (ec) return fail(error, "cannot replace city save");
#endif
    if (!backup_is_valid || !validate_city_file(destination))
        return fail(error, "replaced city save failed read-back validation");
    return true;
}
}

bool save_city(const std::filesystem::path& path, const CitySaveState& state, const game::SaveMetadata& metadata, std::string* error) {
    const auto base = path.string() + ".components";
    const std::filesystem::path session_path = base + ".session";
    const std::filesystem::path world_path = base + ".world";
    const std::filesystem::path temp = path.string() + ".tmp";
    std::error_code ec;
    const auto cleanup_components = [&] {
        for (const auto& component : std::array{
                session_path,
                std::filesystem::path{session_path.string() + ".bak"},
                std::filesystem::path{session_path.string() + ".tmp"},
                world_path,
                std::filesystem::path{world_path.string() + ".bak"},
                std::filesystem::path{world_path.string() + ".tmp"}}) {
            ec.clear();
            (void)std::filesystem::remove(component, ec);
        }
    };
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), ec);
    if (!game::save_game_session(session_path, state.session, error, metadata)) {
        cleanup_components();
        return false;
    }
    if (!persistence::save_world(world_path, state.world, nullptr, nullptr)) {
        cleanup_components();
        return fail(error, "cannot write city world");
    }
    std::ifstream session_in(session_path,std::ios::binary|std::ios::ate);
    std::ifstream world_in(world_path,std::ios::binary|std::ios::ate);
    const auto session_size=session_in.tellg(),world_size=world_in.tellg();
    if (!session_in || !world_in || session_size<0 || world_size<0 ||
        static_cast<std::uint64_t>(session_size)>2ULL*1024U*1024U*1024U ||
        static_cast<std::uint64_t>(world_size)>2ULL*1024U*1024U*1024U) {
        session_in.close();world_in.close();cleanup_components();
        return fail(error,"cannot read city components");
    }
    session_in.seekg(0);world_in.seekg(0);
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if (!out || !out.write(magic.data(),magic.size()) || !write(out,version) ||
        !write(out,static_cast<std::uint64_t>(session_size)) ||
        !write(out,static_cast<std::uint64_t>(world_size)) ||
        !copy_component(session_in,out,static_cast<std::uint64_t>(session_size)) ||
        !copy_component(world_in,out,static_cast<std::uint64_t>(world_size))) {
        out.close();session_in.close();world_in.close();cleanup_components();
        std::filesystem::remove(temp,ec);
        return fail(error,"cannot write city save");
    }
    session_in.close();world_in.close();
    out.flush();
    const bool flushed = static_cast<bool>(out);
    out.close();
    const bool closed = static_cast<bool>(out);
    cleanup_components();
    if (!flushed || !closed) {
        std::filesystem::remove(temp, ec);
        return fail(error, "cannot flush city save");
    }
    if (!flush_city_file(temp)) {
        std::filesystem::remove(temp,ec);
        return fail(error,"cannot commit city save to storage");
    }
    if (!validate_city_file(temp)) {
        std::filesystem::remove(temp, ec);
        return fail(error, "city save failed read-back validation");
    }
    if (!replace_atomic(temp, path, path.string() + ".bak", error)) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

CitySaveRotationResult rotate_city_save(const std::filesystem::path& source,
    const std::filesystem::path& destination, std::string* error) {
    if (error != nullptr) error->clear();
    const auto source_backup=std::filesystem::path{source.string()+".bak"};
    const std::filesystem::path* selected=nullptr;
    if (validate_city_file(source)) selected=&source;
    else if (validate_city_file(source_backup)) selected=&source_backup;
    else return CitySaveRotationResult::NoValidSource;

    const auto staging=std::filesystem::path{destination.string()+".rotation.tmp"};
    std::error_code ec;
    if (!destination.parent_path().empty())
        std::filesystem::create_directories(destination.parent_path(),ec);
    if (ec) {
        if (error != nullptr) *error="cannot create autosave rotation directory";
        return CitySaveRotationResult::IoFailure;
    }
    ec.clear();
    std::filesystem::copy_file(*selected,staging,
        std::filesystem::copy_options::overwrite_existing,ec);
    // copy_file completion and equal length cannot prove content identity.
    // Fully decode the durable staging copy before it is allowed to replace a
    // user generation; correctness takes priority over rotation throughput.
    if (ec || !flush_city_file(staging) || !validate_city_file(staging)) {
        ec.clear();
        (void)std::filesystem::remove(staging,ec);
        if (error != nullptr) *error="cannot stage verified autosave generation";
        return CitySaveRotationResult::IoFailure;
    }
    if (!replace_atomic(staging,destination,
            std::filesystem::path{destination.string()+".bak"},error)) {
        ec.clear();
        (void)std::filesystem::remove(staging,ec);
        return CitySaveRotationResult::IoFailure;
    }
    return CitySaveRotationResult::Rotated;
}

bool load_city(const std::filesystem::path& path, CitySaveState& state, std::string* error, game::SaveMetadata* metadata, persistence::LoadMemoryBudget* shared_budget) try {
    persistence::LoadMemoryBudget local_budget;
    auto& budget = shared_budget ? *shared_budget : local_budget;
    budget.bytes(sizeof(CitySaveState), 4);
    if (error != nullptr) error->clear();
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return fail(error, "cannot open city save");
    const auto file_size = in.tellg();
    constexpr std::uint64_t header_size = 28;
    if (file_size < static_cast<std::streamoff>(header_size))
        return fail(error, "city save header is truncated");
    in.seekg(0);
    std::array<char, 8> header{};
    std::uint32_t file_version{};
    std::uint64_t session_size{}, world_size{};
    if (!in.read(header.data(), header.size()) || header != magic)
        return fail(error, "invalid city save magic");
    if (!read(in, file_version)) return fail(error, "city save version is truncated");
    if (file_version != version) return fail(error, "unsupported city save version");
    if (!read(in, session_size) || !read(in, world_size) ||
        session_size < 12 || session_size > 64ULL * 1024ULL * 1024ULL ||
        world_size < 40 || world_size > 2ULL * 1024ULL * 1024ULL * 1024ULL)
        return fail(error, "invalid city save header");
    // Reject forged lengths before allocating either component.
    if (session_size + world_size != static_cast<std::uint64_t>(file_size) - header_size)
        return fail(error, "city save component lengths do not match file size");
    budget.bytes(session_size + world_size);
    // Session format caps every vector at 256 and every string at 4096.
    // Reserve the full bounded schema even for truncated input: a forged count
    // can otherwise allocate more than a multiple of the tiny input size.
    budget.records<game::MilestoneState>(256);
    budget.records<game::UnlockId>(256);
    budget.records<game::EventState>(256);
    budget.records<game::EventHistoryEntry>(256);
    budget.records<game::ObjectiveState>(256);
    budget.bytes(4 * 4097, 4);
    LoadStaging staging;
    if (!staging.create()) return fail(error, "cannot create city load staging directory");
    const auto session_path = staging.directory / "session";
    const auto world_path = staging.directory / "world";
    if (!stage_component(session_path,in,session_size)) return fail(error, "cannot stage city session");
    if (!stage_component(world_path,in,world_size)) return fail(error, "cannot stage city world");
    auto decoded_storage = std::make_unique<CitySaveState>();
    auto& decoded = *decoded_storage;
    game::SaveMetadata decoded_metadata{};
    if (!game::load_game_session(session_path, decoded.session, error, &decoded_metadata)) return false;
    persistence::SaveError world_error{};
    if (!persistence::load_world(world_path, decoded.world, nullptr, &world_error, &budget))
        return fail(error, world_error.message.empty() ? "invalid city world" : world_error.message.c_str());
    state = std::move(decoded);
    if (metadata != nullptr) *metadata = std::move(decoded_metadata);
    return true;
} catch (const persistence::LoadMemoryExceeded& e) {
    return fail(error, e.what());
} catch (const std::bad_alloc&) {
    return fail(error, "not enough memory to load save; current city was not changed");
}
}
