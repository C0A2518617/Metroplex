#include "engine/shipping/city_save.h"
#include "engine/core/bounded_input_stream.h"
#include "engine/core/path_suffix.h"

#include <algorithm>
#include <array>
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
// Byte-for-byte comparison: a copy of an already decoded file needs no second decode.
bool files_identical(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    const auto size_a = std::filesystem::file_size(a, ec); if (ec) return false;
    const auto size_b = std::filesystem::file_size(b, ec); if (ec || size_a != size_b) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    if (!fa || !fb) return false;
    std::vector<char> ba(1u << 20), bb(1u << 20);
    while (fa) {
        fa.read(ba.data(), static_cast<std::streamsize>(ba.size()));
        const auto n = fa.gcount();
        fb.read(bb.data(), n);
        if (fb.gcount() != n || !std::equal(ba.begin(), ba.begin() + n, bb.begin())) return false;
    }
    return true;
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
        if (ec || !flush_city_file(backup) || !files_identical(destination, backup))
            return fail(error, "cannot create verified city backup");
        backup_is_valid = true;
    } else if (!backup_is_valid) {
        // Never overwrite a known-good recovery generation with a corrupt
        // primary. If neither existing generation is usable, seed recovery
        // from the already verified temporary save before replacing primary.
        std::filesystem::copy_file(temp, backup,
            std::filesystem::copy_options::overwrite_existing, ec);
        if (ec || !flush_city_file(backup) || !files_identical(temp, backup))
            return fail(error, "cannot create verified city backup");
        backup_is_valid = true;
    }
    const auto temp_bytes = std::filesystem::file_size(temp, ec); ec.clear();
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(error, "cannot replace city save");
#else
    ec.clear(); std::filesystem::rename(temp, destination, ec); if (ec) return fail(error, "cannot replace city save");
#endif
    // temp was fully decoded before the move; a same-size file at destination is the moved temp.
    if (!backup_is_valid || std::filesystem::file_size(destination, ec) != temp_bytes || ec)
        return fail(error, "replaced city save failed read-back validation");
    return true;
}
}

bool save_city(const std::filesystem::path& path, const CitySaveState& state,
    const game::SaveMetadata& metadata, std::string* error, CitySaveReport* report) {
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto elapsed = [](auto from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    CitySaveReport timings;
    if (report) *report = {};
    const auto temp = core::path_with_suffix(path, ".tmp");
    std::error_code ec;
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return fail(error, "cannot create city save directory");
    // Encode straight into the atomic envelope. Component codecs retain their
    // validation and bytes; no component backup, temporary write or reread is needed.
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    const auto abort = [&](const char* message) {
        out.close(); std::filesystem::remove(temp, ec);
        return fail(error, message);
    };
    if (!out || !out.write(magic.data(), magic.size()) || !write(out, version) ||
        !write(out, std::uint64_t{0}) || !write(out, std::uint64_t{0}))
        return abort("cannot write city save header");
    const auto session_begin = out.tellp();
    auto phase = Clock::now();
    if (!game::save_game_session(out, state.session, error, metadata)) {
        const auto detail = error ? *error : std::string{"cannot write city session"};
        out.close(); std::filesystem::remove(temp, ec);
        if (error) *error = detail;
        return false;
    }
    timings.session_encode_ms = elapsed(phase);
    const auto world_begin = out.tellp();
    phase = Clock::now();
    persistence::SaveError world_error;
    if (!persistence::write_world(out, state.world, nullptr, &world_error))
        return abort(world_error.message.empty() ? "cannot write city world" : world_error.message.c_str());
    timings.world_encode_ms = elapsed(phase);
    const auto end = out.tellp();
    if (session_begin < 0 || world_begin < session_begin || end < world_begin)
        return abort("cannot measure city components");
    const auto session_bytes = static_cast<std::uint64_t>(world_begin - session_begin);
    const auto world_bytes = static_cast<std::uint64_t>(end - world_begin);
    if (session_bytes > 64ULL * 1024U * 1024U || world_bytes > 2ULL * 1024U * 1024U * 1024U)
        return abort("city save components are too large");
    out.seekp(12);
    if (!write(out, session_bytes) || !write(out, world_bytes))
        return abort("cannot finalize city save header");
    phase = Clock::now();
    out.flush(); out.close();
    if (!out || !flush_city_file(temp)) return abort("cannot commit city save to storage");
    timings.flush_ms = elapsed(phase);
    phase = Clock::now();
    if (!validate_city_file(temp)) return abort("city save failed read-back validation");
    timings.validation_ms = elapsed(phase);
    phase = Clock::now();
    if (!replace_atomic(temp, path, core::path_with_suffix(path, ".bak"), error)) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    timings.replacement_ms = elapsed(phase);
    timings.total_ms = elapsed(started);
    timings.file_bytes = static_cast<std::uint64_t>(end);
    if (report) *report = timings;
    return true;
}

CitySaveRotationResult rotate_city_save(const std::filesystem::path& source,
    const std::filesystem::path& destination, std::string* error) {
    if (error != nullptr) error->clear();
    const auto source_backup=core::path_with_suffix(source,".bak");
    const std::filesystem::path* selected=nullptr;
    if (validate_city_file(source)) selected=&source;
    else if (validate_city_file(source_backup)) selected=&source_backup;
    else return CitySaveRotationResult::NoValidSource;

    const auto staging=core::path_with_suffix(destination,".rotation.tmp");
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
    // *selected was already fully decoded above; flushing the staging copy and
    // verifying byte-for-byte identity proves content integrity without a
    // redundant full-world decode during autosave rotation.
    if (ec || !flush_city_file(staging) || !files_identical(*selected, staging)) {
        ec.clear();
        (void)std::filesystem::remove(staging,ec);
        if (error != nullptr) *error="cannot stage verified autosave generation";
        return CitySaveRotationResult::IoFailure;
    }
    if (!replace_atomic(staging,destination,
            core::path_with_suffix(destination,".bak"),error)) {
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
    // Charge only the session stream here; persistence::load_world charges
    // world_size against the shared budget when allocating the world buffer.
    budget.bytes(session_size);
    // Session format caps every vector at 256 and every string at 4096.
    // Reserve the full bounded schema even for truncated input: a forged count
    // can otherwise allocate more than a multiple of the tiny input size.
    budget.records<game::MilestoneState>(256);
    budget.records<game::UnlockId>(256);
    budget.records<game::EventState>(256);
    budget.records<game::EventHistoryEntry>(256);
    budget.records<game::ObjectiveState>(256);
    budget.bytes(4 * 4097, 4);
    auto decoded_storage = std::make_unique<CitySaveState>();
    auto& decoded = *decoded_storage;
    game::SaveMetadata decoded_metadata{};
    core::BoundedInputBuffer session_buffer(*in.rdbuf(), session_size);
    std::istream session_in(&session_buffer);
    if (!game::load_game_session(session_in, decoded.session, error, &decoded_metadata)) return false;
    // Older session codecs permit extension bytes. Seek to the declared boundary
    // after bounded decoding so extensions never become the next world header.
    in.seekg(static_cast<std::streamoff>(header_size + session_size));
    if (!in) return fail(error, "cannot seek city world");
    persistence::SaveError world_error{};
    if (!persistence::load_world(in, world_size, decoded.world, nullptr, &world_error, &budget))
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
