#include "engine/land_use/zoning.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::land_use {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double clamp01(double value) noexcept { return std::clamp(value, 0.0, 1.0); }

ZoningRect normalized_rect(ZoningRect area) noexcept {
    if (area.minimum_x > area.maximum_x) std::swap(area.minimum_x, area.maximum_x);
    if (area.minimum_z > area.maximum_z) std::swap(area.minimum_z, area.maximum_z);
    return area;
}

bool contains(const ZoningRect& area, double x, double z) noexcept {
    return x >= area.minimum_x && x < area.maximum_x && z >= area.minimum_z && z < area.maximum_z;
}

bool overlaps(const ZoningRect& left, const ZoningRect& right) noexcept {
    return left.minimum_x < right.maximum_x && left.maximum_x > right.minimum_x &&
        left.minimum_z < right.maximum_z && left.maximum_z > right.minimum_z;
}

struct ZoningMapping {
    std::uint8_t allowed_mask = 0;
    std::array<double, LandUseComponentCount> preferred{};
    bool explicit_designation = false;
    bool civic_reservation = false;
    bool no_development = false;
};

ZoningMapping mapping(ZoningDesignationType type) noexcept {
    const auto residential = static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(LandUseComponent::Residential));
    const auto commercial = static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(LandUseComponent::Commercial));
    const auto industrial = static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(LandUseComponent::Industrial));
    const auto civic = static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(LandUseComponent::Civic));
    const auto office = static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(LandUseComponent::Office));
    switch (type) {
    case ZoningDesignationType::Unrestricted:
        return {static_cast<std::uint8_t>(residential | commercial | industrial | civic | office), {}, false, false, false};
    case ZoningDesignationType::Residential:
        return {residential, {1.0, 0.0, 0.0, 0.0, 0.0}, true, false, false};
    case ZoningDesignationType::Commercial:
        return {commercial, {0.0, 1.0, 0.0, 0.0, 0.0}, true, false, false};
    case ZoningDesignationType::Industrial:
        return {industrial, {0.0, 0.0, 1.0, 0.0, 0.0}, true, false, false};
    case ZoningDesignationType::Mixed:
        return {static_cast<std::uint8_t>(residential | commercial), {0.70, 0.30, 0.0, 0.0, 0.0}, true, false, false};
    case ZoningDesignationType::Civic:
        return {civic, {0.0, 0.0, 0.0, 1.0, 0.0}, true, true, false};
    case ZoningDesignationType::NoDevelopment:
        return {0, {}, true, false, true};
    case ZoningDesignationType::Office:
        return {office, {0.0, 0.0, 0.0, 0.0, 1.0}, true, false, false};
    }
    return {};
}

} // namespace

ZoningSystem::ZoningSystem(const world::ChunkWorld& world, Config config)
    : world_(world), config_(config), policies_(world.chunks().size()),
      residential_permissions_(world.chunks().size(), 1.0), dirty_chunks_(world.chunks().size(), 1U) {
    if (!std::isfinite(config_.chunk_world_size) || config_.chunk_world_size <= 0.0) config_.chunk_world_size = 128.0;
    rebuild_all();
}

std::vector<std::size_t> ZoningSystem::affected_chunks(const ZoningRect& raw_area) const {
    const auto area = normalized_rect(raw_area);
    std::vector<std::size_t> result;
    if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return result;
    for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
        const auto coord = world_.chunks()[index].coord();
        const ZoningRect chunk{
            static_cast<double>(coord.x) * config_.chunk_world_size,
            static_cast<double>(coord.y) * config_.chunk_world_size,
            static_cast<double>(coord.x + 1) * config_.chunk_world_size,
            static_cast<double>(coord.y + 1) * config_.chunk_world_size};
        if (overlaps(area, chunk)) result.push_back(index);
    }
    return result;
}

void ZoningSystem::mark_dirty(std::span<const std::size_t> chunk_indices) noexcept {
    for (const auto index : chunk_indices) if (index < dirty_chunks_.size()) dirty_chunks_[index] = 1U;
}

void ZoningSystem::refresh_chunk(std::size_t chunk_index) {
    if (chunk_index >= policies_.size()) return;
    const auto coord = world_.chunks()[chunk_index].coord();
    const ZoningRect chunk{
        static_cast<double>(coord.x) * config_.chunk_world_size,
        static_cast<double>(coord.y) * config_.chunk_world_size,
        static_cast<double>(coord.x + 1) * config_.chunk_world_size,
        static_cast<double>(coord.y + 1) * config_.chunk_world_size};
    auto& policy = policies_[chunk_index];
    policy = {};
    policy.allowed_fraction.fill(0.0);
    policy.unrestricted_fraction = 0.0;
    std::vector<double> x_breaks{chunk.minimum_x, chunk.maximum_x};
    std::vector<double> z_breaks{chunk.minimum_z, chunk.maximum_z};
    for (const auto& designation : designations_) {
        const auto area = normalized_rect(designation.area);
        if (!overlaps(area, chunk)) continue;
        x_breaks.push_back(std::clamp(area.minimum_x, chunk.minimum_x, chunk.maximum_x));
        x_breaks.push_back(std::clamp(area.maximum_x, chunk.minimum_x, chunk.maximum_x));
        z_breaks.push_back(std::clamp(area.minimum_z, chunk.minimum_z, chunk.maximum_z));
        z_breaks.push_back(std::clamp(area.maximum_z, chunk.minimum_z, chunk.maximum_z));
    }
    std::sort(x_breaks.begin(), x_breaks.end());
    x_breaks.erase(std::unique(x_breaks.begin(), x_breaks.end()), x_breaks.end());
    std::sort(z_breaks.begin(), z_breaks.end());
    z_breaks.erase(std::unique(z_breaks.begin(), z_breaks.end()), z_breaks.end());
    const auto chunk_area = config_.chunk_world_size * config_.chunk_world_size;
    for (std::size_t x = 0; x + 1U < x_breaks.size(); ++x) for (std::size_t z = 0; z + 1U < z_breaks.size(); ++z) {
        const auto width = x_breaks[x + 1U] - x_breaks[x];
        const auto depth = z_breaks[z + 1U] - z_breaks[z];
        if (width <= 0.0 || depth <= 0.0) continue;
        const auto sample_x = (x_breaks[x] + x_breaks[x + 1U]) * 0.5;
        const auto sample_z = (z_breaks[z] + z_breaks[z + 1U]) * 0.5;
        const ZoningDesignation* best = nullptr;
        for (const auto& designation : designations_) {
            if (!contains(normalized_rect(designation.area), sample_x, sample_z)) continue;
            if (best == nullptr || designation.priority > best->priority ||
                (designation.priority == best->priority && designation.id > best->id)) best = &designation;
        }
        const auto fraction = width * depth / chunk_area;
        const auto selected = best == nullptr ? ZoningMapping{} : mapping(best->type);
        if (best == nullptr) {
            policy.unrestricted_fraction += fraction;
            for (auto& value : policy.allowed_fraction) value += fraction;
        } else {
            if (selected.explicit_designation) policy.designated_fraction += fraction;
            if (selected.no_development) policy.no_development_fraction += fraction;
            if (selected.civic_reservation) policy.civic_reservation_fraction += fraction;
            if (!selected.explicit_designation) policy.unrestricted_fraction += fraction;
            for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
                if ((selected.allowed_mask & static_cast<std::uint8_t>(1U << component)) != 0U) policy.allowed_fraction[component] += fraction;
                policy.preferred_shares[component] += fraction * selected.preferred[component];
            }
        }
    }
    policy.designated_fraction = clamp01(policy.designated_fraction);
    policy.unrestricted_fraction = clamp01(policy.unrestricted_fraction);
    policy.no_development_fraction = clamp01(policy.no_development_fraction);
    policy.civic_reservation_fraction = clamp01(policy.civic_reservation_fraction);
    for (auto& value : policy.allowed_fraction) value = clamp01(value);
    for (auto& value : policy.preferred_shares) value = clamp01(value);
    std::uint64_t hash = config_.seed;
    for (const auto value : policy.allowed_fraction) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    for (const auto value : policy.preferred_shares) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    hash = mix(hash, std::bit_cast<std::uint64_t>(policy.designated_fraction));
    hash = mix(hash, std::bit_cast<std::uint64_t>(policy.no_development_fraction));
    policy.policy_hash = hash;
    residential_permissions_[chunk_index] = policy.allowed_fraction[static_cast<std::size_t>(LandUseComponent::Residential)];
}

void ZoningSystem::refresh_chunks(std::span<const std::size_t> chunk_indices) {
    const auto start = std::chrono::steady_clock::now();
    last_edit_metrics_ = {};
    last_edit_metrics_.affected_chunks = chunk_indices.size();
    for (const auto index : chunk_indices) { refresh_chunk(index); ++last_edit_metrics_.coverage_intersections; }
    last_edit_metrics_.coverage_update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    mark_dirty(chunk_indices);
}

std::uint64_t ZoningSystem::create_rectangle(ZoningRect area, ZoningDesignationType type, std::int32_t priority) {
    area = normalized_rect(area);
    if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return 0;
    const auto id = splitmix64(config_.seed ^ next_serial_++);
    designations_.push_back({id, area, type, priority});
    const auto affected = affected_chunks(area);
    refresh_chunks(affected);
    return id;
}

bool ZoningSystem::modify_rectangle(std::uint64_t id, ZoningRect area, ZoningDesignationType type, std::int32_t priority) {
    const auto found = std::find_if(designations_.begin(), designations_.end(), [id](const auto& item) { return item.id == id; });
    if (found == designations_.end()) return false;
    const auto old_affected = affected_chunks(found->area);
    area = normalized_rect(area);
    if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) return false;
    found->area = area;
    found->type = type;
    found->priority = priority;
    auto affected = old_affected;
    const auto new_affected = affected_chunks(area);
    affected.insert(affected.end(), new_affected.begin(), new_affected.end());
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    refresh_chunks(affected);
    return true;
}

bool ZoningSystem::remove(std::uint64_t id) {
    const auto found = std::find_if(designations_.begin(), designations_.end(), [id](const auto& item) { return item.id == id; });
    if (found == designations_.end()) return false;
    const auto affected = affected_chunks(found->area);
    designations_.erase(found);
    refresh_chunks(affected);
    return true;
}

bool ZoningSystem::remove_at(double x, double z) {
    const ZoningDesignation* best = nullptr;
    for (const auto& designation : designations_) if (contains(normalized_rect(designation.area), x, z) &&
        (best == nullptr || designation.priority > best->priority || (designation.priority == best->priority && designation.id > best->id))) best = &designation;
    return best != nullptr && remove(best->id);
}

void ZoningSystem::rebuild_all() {
    for (std::size_t index = 0; index < policies_.size(); ++index) refresh_chunk(index);
    std::fill(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(1U));
}

void ZoningSystem::clear_dirty() noexcept { std::fill(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(0U)); }

ZoningPersistentState ZoningSystem::capture_persistent_state() const {
    return {config_, designations_, next_serial_};
}

bool ZoningSystem::restore_persistent_state(const ZoningPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (!std::isfinite(state.config.chunk_world_size) || state.config.chunk_world_size <= 0.0 || state.next_serial == 0) return fail("invalid zoning state");
    std::vector<std::uint64_t> ids;
    ids.reserve(state.designations.size());
    for (const auto& designation : state.designations) {
        if (designation.id == 0 || designation.area.minimum_x >= designation.area.maximum_x || designation.area.minimum_z >= designation.area.maximum_z) return fail("invalid zoning designation");
        ids.push_back(designation.id);
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) return fail("duplicate zoning designation ID");
    config_ = state.config;
    designations_ = state.designations;
    next_serial_ = state.next_serial;
    policies_.assign(world_.chunks().size(), {});
    residential_permissions_.assign(world_.chunks().size(), 1.0);
    dirty_chunks_.assign(world_.chunks().size(), static_cast<std::uint8_t>(1U));
    rebuild_all();
    return validate_invariants() ? true : fail("restored zoning invariant failure");
}

bool ZoningSystem::dirty(std::size_t chunk_index) const noexcept { return chunk_index < dirty_chunks_.size() && dirty_chunks_[chunk_index] != 0U; }

std::size_t ZoningSystem::dirty_chunk_count() const noexcept {
    return static_cast<std::size_t>(std::count(dirty_chunks_.begin(), dirty_chunks_.end(), static_cast<std::uint8_t>(1U)));
}

std::size_t ZoningSystem::memory_bytes() const noexcept {
    return policies_.capacity() * sizeof(ZoningChunkPolicy) + residential_permissions_.capacity() * sizeof(double) +
        dirty_chunks_.capacity() * sizeof(std::uint8_t) + designations_.capacity() * sizeof(ZoningDesignation);
}

std::uint64_t ZoningSystem::state_hash() const noexcept {
    std::uint64_t hash = config_.seed;
    for (const auto& designation : designations_) {
        hash = mix(hash, designation.id);
        hash = mix(hash, static_cast<std::uint8_t>(designation.type));
        hash = mix(hash, static_cast<std::uint32_t>(designation.priority));
        hash = mix(hash, std::bit_cast<std::uint64_t>(designation.area.minimum_x));
        hash = mix(hash, std::bit_cast<std::uint64_t>(designation.area.minimum_z));
        hash = mix(hash, std::bit_cast<std::uint64_t>(designation.area.maximum_x));
        hash = mix(hash, std::bit_cast<std::uint64_t>(designation.area.maximum_z));
    }
    for (const auto& policy : policies_) hash = mix(hash, policy.policy_hash);
    return hash;
}

bool ZoningSystem::validate_invariants() const noexcept {
    if (policies_.size() != world_.chunks().size() || residential_permissions_.size() != policies_.size()) return false;
    for (const auto& policy : policies_) {
        if (policy.designated_fraction < 0.0 || policy.designated_fraction > 1.0 ||
            policy.unrestricted_fraction < 0.0 || policy.unrestricted_fraction > 1.0 ||
            policy.no_development_fraction < 0.0 || policy.no_development_fraction > 1.0) return false;
        for (const auto value : policy.allowed_fraction) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
        for (const auto value : policy.preferred_shares) if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    }
    for (const auto& designation : designations_) if (designation.id == 0 || designation.area.minimum_x >= designation.area.maximum_x ||
        designation.area.minimum_z >= designation.area.maximum_z) return false;
    return true;
}

} // namespace metroplex::land_use
