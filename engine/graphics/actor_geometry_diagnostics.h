#pragma once

#include "engine/graphics/road_render.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace metroplex::graphics::actor_geometry_diagnostics {

// Diagnostic controls only. Reading environment variables belongs to the
// caller, once before worker launch; this parser has no process-global state.
struct WatchTarget {
    std::size_t worker = 0U;
    std::size_t vertex = 0U; // Zero-based index in this worker's vertex vector.
};

struct Config {
    std::optional<std::size_t> worker_count;
    std::optional<WatchTarget> watch;
};

inline std::size_t parse_decimal(std::string_view value, const char* name) {
    if (value.empty() || value.find_first_not_of("0123456789") != std::string_view::npos)
        throw std::invalid_argument(std::string(name) + " must be a nonempty decimal integer");
    std::size_t result = 0U;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::invalid_argument(std::string(name) + " is out of range");
    return result;
}

inline Config parse_config(std::optional<std::string_view> workers = std::nullopt,
    std::optional<std::string_view> watch_worker = std::nullopt,
    std::optional<std::string_view> watch_vertex = std::nullopt) {
    Config result;
    if (workers) {
        const auto count = parse_decimal(*workers, "actor geometry worker count");
        if (count < 1U || count > 8U)
            throw std::invalid_argument("actor geometry worker count must be in [1,8]");
        result.worker_count = count;
    }
    if (watch_worker.has_value() != watch_vertex.has_value())
        throw std::invalid_argument("actor geometry watch worker and vertex must be supplied together");
    if (watch_worker) {
        const auto worker = parse_decimal(*watch_worker, "actor geometry watch worker");
        const auto vertex = parse_decimal(*watch_vertex, "actor geometry watch vertex");
        if (worker >= 8U)
            throw std::invalid_argument("actor geometry watch worker must be in [0,7]");
        if (result.worker_count && worker >= *result.worker_count)
            throw std::invalid_argument("actor geometry watch worker exceeds the requested worker count");
        result.watch = WatchTarget{worker, vertex};
    }
    return result;
}

struct Context {
    std::uint32_t generator_version = 0U;
    bool cache_centerlines = false;
    double visual_time_seconds = 0.0;
};

// Called only by the opt-in staging probe, after all worker futures have
// joined. Both spans must remain live and immutable for this comparison.
// A mismatch identifies a copy boundary, not its underlying cause (compiler,
// allocator, stray writer or hardware). Preserve both buffers for diagnosis.
inline void verify_vertex_copy(std::span<const RoadRenderVertex> source,
    std::span<const RoadRenderVertex> destination, std::size_t worker,
    std::size_t destination_first, Context context = {}) {
    if (source.size() != destination.size())
        throw std::logic_error("actor geometry copy probe needs equal ranges");
    const auto before = std::as_bytes(source), after = std::as_bytes(destination);
    if (before.empty() || std::memcmp(before.data(), after.data(), before.size()) == 0) return;
    std::size_t byte = 0U;
    while (byte < before.size() && before[byte] == after[byte]) ++byte;
    if (byte == before.size())
        throw std::runtime_error("actor geometry copy mismatch disappeared during inspection");
    const auto vertex = byte / sizeof(RoadRenderVertex);
    using Bytes = std::array<std::byte, sizeof(RoadRenderVertex)>;
    const auto reread = [](const RoadRenderVertex& value) {
        Bytes result{};
        const auto* live = reinterpret_cast<const volatile unsigned char*>(&value);
        for (std::size_t offset = 0U; offset < result.size(); ++offset)
            result[offset] = static_cast<std::byte>(live[offset]);
        return result;
    };
    const auto source_reread = reread(source[vertex]);
    const auto destination_reread = reread(destination[vertex]);
    Bytes recopied{};
    std::memcpy(recopied.data(), &source[vertex], recopied.size());
    const auto flags = [](const Bytes& value) {
        std::uint32_t result = 0U;
        std::memcpy(&result, value.data() + offsetof(RoadRenderVertex, road_flags), sizeof(result));
        return result;
    };
    std::ostringstream error;
    error << "actor geometry copy failure stage=part-after-copy worker=" << worker
        << " source_vertex=" << vertex << " destination_vertex=" << destination_first + vertex
        << " generator=" << context.generator_version
        << " cache_centerlines=" << context.cache_centerlines
        << " visual_time=" << context.visual_time_seconds
        << " source_address=" << &source[vertex] << " destination_address=" << &destination[vertex]
        << " byte=" << byte % sizeof(RoadRenderVertex) << std::hex
        << " source_byte=0x" << std::to_integer<unsigned>(before[byte])
        << " destination_byte=0x" << std::to_integer<unsigned>(after[byte])
        << " source_flags=0x" << source[vertex].road_flags
        << " destination_flags=0x" << destination[vertex].road_flags
        << " source_profile=0x" << source[vertex].road_profile
        << " destination_profile=0x" << destination[vertex].road_profile
        << " source_reread_flags=0x" << flags(source_reread)
        << " destination_reread_flags=0x" << flags(destination_reread)
        << " recopy_flags=0x" << flags(recopied) << std::dec
        << " recopy_matches_source=" << (recopied == source_reread)
        << " reread_matches=" << (source_reread == destination_reread);
    throw std::runtime_error(error.str());
}

struct Actor {
    std::size_t index = 0U;
    std::uint64_t stable_id = 0U;
    std::uint32_t style = 0U;
    bool pedestrian = false;
    bool operator==(const Actor&) const = default;
};

struct Allocation {
    std::uintptr_t base = 0U;
    std::size_t size = 0U;
    std::size_t capacity = 0U;
};

inline Allocation allocation(const std::vector<RoadRenderVertex>& vertices) noexcept {
    // Convert while the allocation is live. Stored addresses are subsequently
    // logged as integers only, never compared/dereferenced as freed pointers.
    return {reinterpret_cast<std::uintptr_t>(vertices.data()), vertices.size(), vertices.capacity()};
}

// One worker-local index, not an address watch. Appending can relocate its
// storage, but does not change its index. Own exact object-representation bytes
// rather than retaining an element pointer or relying on memberwise copying.
class VertexWatch {
public:
    VertexWatch(const Config& config, std::size_t worker, Context context = {}) noexcept
        : worker_(worker), context_(context) {
        if (config.watch && config.watch->worker == worker) target_ = config.watch->vertex;
    }

    [[nodiscard]] bool enabled() const noexcept { return target_.has_value(); }
    [[nodiscard]] bool armed() const noexcept { return armed_; }
    [[nodiscard]] std::optional<std::size_t> target_index() const noexcept { return target_; }

    void before_append(const std::vector<RoadRenderVertex>& vertices, Actor actor) {
        if (!enabled()) return;
        if (append_pending_) throw std::logic_error("actor geometry watch append already pending");
        const auto current = allocation(vertices);
        if (armed_) verify(vertices, "before-append", actor, last_observed_, current);
        before_ = current;
        pending_actor_ = actor;
        append_pending_ = true;
        append_completed_ = false;
    }

    // Call immediately after append_actor, before a broader staged scan can
    // throw. Only an already-armed watch is compared here. An after-append
    // report covers the entire append, including any internal reallocations.
    void after_append(const std::vector<RoadRenderVertex>& vertices, Actor actor) {
        if (!enabled()) return;
        if (!append_pending_ || actor != pending_actor_)
            throw std::logic_error("actor geometry watch append boundaries do not match");
        const auto current = allocation(vertices);
        if (armed_) verify(vertices, "after-append", actor, before_, current);
        append_pending_ = false;
        append_completed_ = true;
    }

    // The caller must first validate the completed owner's emitted range.
    // A target not yet emitted stays unarmed and is never read. The local
    // invariant check also prevents recording an already-invalid target.
    void arm_after_validated_append(const std::vector<RoadRenderVertex>& vertices,
        std::size_t first_vertex, Actor owner) {
        if (!enabled() || armed_) return;
        if (!append_completed_ || owner != pending_actor_ || first_vertex != before_.size)
            throw std::logic_error("actor geometry watch needs a completed validated owner append");
        if (*target_ < first_vertex || *target_ >= vertices.size()) return;
        const auto& vertex = vertices[*target_];
        if (vertex.road_profile != 0U && (vertex.road_flags & (1U << 15U)) == 0U)
            throw std::runtime_error("actor geometry watch cannot arm on a missing packed-normal flag");
        std::memcpy(original_.data(), &vertex, original_.size());
        owner_ = owner;
        owner_allocation_ = allocation(vertices);
        last_observed_ = owner_allocation_;
        armed_ = true;
    }

private:
    static_assert(std::is_trivially_copyable_v<RoadRenderVertex>);
    static_assert(std::is_standard_layout_v<RoadRenderVertex>);
    using Bytes = std::array<std::byte, sizeof(RoadRenderVertex)>;

    static std::uint32_t word(const Bytes& bytes, std::size_t offset) noexcept {
        std::uint32_t result = 0U;
        std::memcpy(&result, bytes.data() + offset, sizeof(result));
        return result;
    }

    static void describe_allocation(std::ostringstream& out, const char* name, Allocation value) {
        out << ' ' << name << "_base=0x" << std::hex << value.base << std::dec
            << ' ' << name << "_size=" << value.size
            << ' ' << name << "_capacity=" << value.capacity;
    }

    static void describe_actor(std::ostringstream& out, const char* name, Actor actor) {
        out << ' ' << name << "_actor=" << actor.index
            << ' ' << name << "_stable_id=" << actor.stable_id
            << ' ' << name << "_style=" << actor.style
            << ' ' << name << "_pedestrian=" << actor.pedestrian;
    }

    void verify(const std::vector<RoadRenderVertex>& vertices, const char* stage,
        Actor current_actor, Allocation before, Allocation current) {
        Bytes observed{};
        const bool missing = *target_ >= vertices.size();
        if (!missing) {
            std::memcpy(observed.data(), &vertices[*target_], observed.size());
            if (observed == original_) {
                last_observed_ = current;
                return;
            }
        }
        std::ostringstream error;
        error << "actor geometry watch failure stage=" << stage
            << " generator=" << context_.generator_version
            << " cache_centerlines=" << context_.cache_centerlines
            << " visual_time=" << context_.visual_time_seconds
            << " worker=" << worker_ << " vertex=" << *target_;
        describe_actor(error, "owner", owner_);
        describe_actor(error, "current", current_actor);
        describe_allocation(error, "owner", owner_allocation_);
        describe_allocation(error, "before", before);
        describe_allocation(error, "after", current);
        if (missing) {
            error << " target_missing=1";
        } else {
            error << " address=0x" << std::hex
                << reinterpret_cast<std::uintptr_t>(&vertices[*target_])
                << " flags_before=0x" << word(original_, offsetof(RoadRenderVertex, road_flags))
                << " flags_after=0x" << word(observed, offsetof(RoadRenderVertex, road_flags))
                << " profile_before=0x" << word(original_, offsetof(RoadRenderVertex, road_profile))
                << " profile_after=0x" << word(observed, offsetof(RoadRenderVertex, road_profile))
                << std::dec << " changed_bytes=";
            bool first = true;
            for (std::size_t byte = 0U; byte < original_.size(); ++byte) {
                if (original_[byte] == observed[byte]) continue;
                if (!first) error << ',';
                first = false;
                error << byte << ":0x" << std::hex << std::setw(2) << std::setfill('0')
                    << std::to_integer<unsigned>(original_[byte]) << "->0x"
                    << std::setw(2) << std::to_integer<unsigned>(observed[byte]) << std::dec;
            }
        }
        // Never update the baseline or repair the mesh on failure.
        throw std::runtime_error(error.str());
    }

    std::size_t worker_ = 0U;
    Context context_{};
    std::optional<std::size_t> target_;
    bool armed_ = false;
    bool append_pending_ = false;
    bool append_completed_ = false;
    Actor pending_actor_{}, owner_{};
    Allocation before_{}, owner_allocation_{}, last_observed_{};
    Bytes original_{};
};

} // namespace metroplex::graphics::actor_geometry_diagnostics
