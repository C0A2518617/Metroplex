#include "engine/land_use/zoning.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <iterator>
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

bool overlaps(const ZoningRect& left, const ZoningRect& right) noexcept {
    const auto left_bounds = zoning_rect_bounds(left);
    const auto right_bounds = zoning_rect_bounds(right);
    return left_bounds.minimum_x < right_bounds.maximum_x && left_bounds.maximum_x > right_bounds.minimum_x &&
        left_bounds.minimum_z < right_bounds.maximum_z && left_bounds.maximum_z > right_bounds.minimum_z;
}

bool same_area(const ZoningRect& left, const ZoningRect& right) noexcept {
    constexpr double epsilon = 1.0e-7;
    return std::abs(left.minimum_x - right.minimum_x) <= epsilon &&
        std::abs(left.minimum_z - right.minimum_z) <= epsilon &&
        std::abs(left.maximum_x - right.maximum_x) <= epsilon &&
        std::abs(left.maximum_z - right.maximum_z) <= epsilon &&
        std::abs(std::remainder(left.rotation - right.rotation,
            6.2831853071795864769)) <= epsilon;
}

bool same_designation(const ZoningDesignation& designation, const ZoningRect& area,
    ZoningDesignationType type, std::int32_t priority) noexcept {
    return designation.type == type && designation.priority == priority &&
        same_area(designation.area, area);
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

void finalize_policy(ZoningChunkPolicy& policy, std::uint64_t seed) noexcept {
    policy.designated_fraction = clamp01(policy.designated_fraction);
    policy.unrestricted_fraction = clamp01(policy.unrestricted_fraction);
    policy.no_development_fraction = clamp01(policy.no_development_fraction);
    policy.civic_reservation_fraction = clamp01(policy.civic_reservation_fraction);
    for (auto& value : policy.allowed_fraction) value = clamp01(value);
    for (auto& value : policy.preferred_shares) value = clamp01(value);
    std::uint64_t hash = seed;
    for (const auto value : policy.allowed_fraction) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    for (const auto value : policy.preferred_shares) hash = mix(hash, std::bit_cast<std::uint64_t>(value));
    hash = mix(hash, std::bit_cast<std::uint64_t>(policy.designated_fraction));
    hash = mix(hash, std::bit_cast<std::uint64_t>(policy.no_development_fraction));
    policy.policy_hash = hash;
}

} // namespace

ZoningPoint zoning_rect_center(const ZoningRect& area) noexcept {
    return {(area.minimum_x + area.maximum_x) * 0.5, (area.minimum_z + area.maximum_z) * 0.5};
}

std::array<ZoningPoint, 4> zoning_rect_corners(const ZoningRect& raw_area) noexcept {
    const auto area = normalized_rect(raw_area);
    const auto center = zoning_rect_center(area);
    const auto half_x = (area.maximum_x - area.minimum_x) * 0.5;
    const auto half_z = (area.maximum_z - area.minimum_z) * 0.5;
    const auto cosine = std::cos(area.rotation);
    const auto sine = std::sin(area.rotation);
    const auto transform = [center, cosine, sine](double x, double z) {
        return ZoningPoint{center.x + x * cosine - z * sine, center.z + x * sine + z * cosine};
    };
    return {transform(-half_x, -half_z), transform(half_x, -half_z),
        transform(half_x, half_z), transform(-half_x, half_z)};
}

ZoningRect zoning_rect_bounds(const ZoningRect& area) noexcept {
    const auto corners = zoning_rect_corners(area);
    ZoningRect bounds{corners[0].x, corners[0].z, corners[0].x, corners[0].z};
    for (const auto corner : corners) {
        bounds.minimum_x = std::min(bounds.minimum_x, corner.x);
        bounds.minimum_z = std::min(bounds.minimum_z, corner.z);
        bounds.maximum_x = std::max(bounds.maximum_x, corner.x);
        bounds.maximum_z = std::max(bounds.maximum_z, corner.z);
    }
    return bounds;
}

bool zoning_rect_contains(const ZoningRect& raw_area, double x, double z) noexcept {
    const auto area = normalized_rect(raw_area);
    const auto center = zoning_rect_center(area);
    const auto cosine = std::cos(area.rotation);
    const auto sine = std::sin(area.rotation);
    const auto dx = x - center.x;
    const auto dz = z - center.z;
    const auto local_x = dx * cosine + dz * sine + center.x;
    const auto local_z = -dx * sine + dz * cosine + center.z;
    constexpr double epsilon = 1.0e-9;
    return local_x >= area.minimum_x - epsilon && local_x < area.maximum_x + epsilon &&
        local_z >= area.minimum_z - epsilon && local_z < area.maximum_z + epsilon;
}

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
    std::vector<const ZoningDesignation*> intersecting;
    bool has_rotated = false;
    for (const auto& designation : designations_) {
        if (!overlaps(designation.area, chunk)) continue;
        intersecting.push_back(&designation);
        has_rotated = has_rotated || std::abs(designation.area.rotation) > 1.0e-9;
    }
    if (has_rotated) {
        const auto resolution = static_cast<std::size_t>(std::clamp(
            std::ceil(config_.chunk_world_size * 2.0), 64.0, 512.0));
        const auto spacing = config_.chunk_world_size / static_cast<double>(resolution);
        std::vector<const ZoningDesignation*> winners(resolution * resolution, nullptr);
        for (const auto* designation : intersecting) {
            const auto bounds = zoning_rect_bounds(designation->area);
            const auto min_x = static_cast<std::size_t>(std::clamp(
                std::floor((bounds.minimum_x - chunk.minimum_x) / spacing), 0.0,
                static_cast<double>(resolution - 1U)));
            const auto max_x = static_cast<std::size_t>(std::clamp(
                std::floor((bounds.maximum_x - chunk.minimum_x) / spacing), 0.0,
                static_cast<double>(resolution - 1U)));
            const auto min_z = static_cast<std::size_t>(std::clamp(
                std::floor((bounds.minimum_z - chunk.minimum_z) / spacing), 0.0,
                static_cast<double>(resolution - 1U)));
            const auto max_z = static_cast<std::size_t>(std::clamp(
                std::floor((bounds.maximum_z - chunk.minimum_z) / spacing), 0.0,
                static_cast<double>(resolution - 1U)));
            for (std::size_t z = min_z; z <= max_z; ++z) for (std::size_t x = min_x; x <= max_x; ++x) {
                const auto sample_x = chunk.minimum_x + (static_cast<double>(x) + 0.5) * spacing;
                const auto sample_z = chunk.minimum_z + (static_cast<double>(z) + 0.5) * spacing;
                if (!zoning_rect_contains(designation->area, sample_x, sample_z)) continue;
                auto*& winner = winners[z * resolution + x];
                if (winner == nullptr || designation->priority > winner->priority ||
                    (designation->priority == winner->priority && designation->id > winner->id)) winner = designation;
            }
        }
        const auto fraction = 1.0 / static_cast<double>(winners.size());
        for (const auto* winner : winners) {
            if (winner == nullptr) {
                policy.unrestricted_fraction += fraction;
                for (auto& value : policy.allowed_fraction) value += fraction;
                continue;
            }
            const auto selected = mapping(winner->type);
            if (selected.explicit_designation) policy.designated_fraction += fraction;
            if (selected.no_development) policy.no_development_fraction += fraction;
            if (selected.civic_reservation) policy.civic_reservation_fraction += fraction;
            if (!selected.explicit_designation) policy.unrestricted_fraction += fraction;
            for (std::size_t component = 0; component < LandUseComponentCount; ++component) {
                if ((selected.allowed_mask & static_cast<std::uint8_t>(1U << component)) != 0U)
                    policy.allowed_fraction[component] += fraction;
                policy.preferred_shares[component] += fraction * selected.preferred[component];
            }
        }
        finalize_policy(policy, config_.seed);
        residential_permissions_[chunk_index] = policy.allowed_fraction[static_cast<std::size_t>(LandUseComponent::Residential)];
        return;
    }
    std::vector<double> x_breaks{chunk.minimum_x, chunk.maximum_x};
    std::vector<double> z_breaks{chunk.minimum_z, chunk.maximum_z};
    for (const auto* designation : intersecting) {
        const auto area = normalized_rect(designation->area);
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
        for (const auto* designation : intersecting) {
            if (!zoning_rect_contains(designation->area, sample_x, sample_z)) continue;
            if (best == nullptr || designation->priority > best->priority ||
                (designation->priority == best->priority && designation->id > best->id)) best = designation;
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
    finalize_policy(policy, config_.seed);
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
    const std::array areas{area};
    const auto ids = create_rectangles(areas, type, priority);
    return ids.empty() ? 0U : ids.front();
}

std::vector<std::uint64_t> ZoningSystem::create_rectangles(
    std::span<const ZoningRect> areas, ZoningDesignationType type, std::int32_t priority) {
    std::vector<std::uint64_t> ids;
    std::vector<std::size_t> affected;
    ids.reserve(areas.size());
    for (auto area : areas) {
        area = normalized_rect(area);
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) continue;
        const auto existing = std::find_if(designations_.begin(), designations_.end(),
            [&](const auto& designation) { return same_designation(designation, area, type, priority); });
        if (existing != designations_.end()) {
            // Painting the same cell twice is idempotent.  In particular this
            // prevents translucent zoning faces from accumulating visually.
            ids.push_back(existing->id);
            continue;
        }
        const auto id = splitmix64(config_.seed ^ next_serial_++);
        designations_.push_back({id, area, type, priority});
        ids.push_back(id);
        const auto area_chunks = affected_chunks(area);
        affected.insert(affected.end(), area_chunks.begin(), area_chunks.end());
    }
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    if (!affected.empty()) refresh_chunks(affected);
    else last_edit_metrics_ = {};
    return ids;
}

std::uint64_t ZoningSystem::paint_rectangle(
    ZoningRect area, ZoningDesignationType type, std::int32_t priority) {
    const std::array areas{area};
    const auto ids = paint_rectangles(areas, type, priority);
    return ids.empty() ? 0U : ids.front();
}

std::vector<std::uint64_t> ZoningSystem::paint_rectangles(
    std::span<const ZoningRect> areas, ZoningDesignationType type, std::int32_t priority) {
    std::vector<std::uint64_t> ids;
    std::vector<std::size_t> affected;
    ids.reserve(areas.size());
    for (auto area : areas) {
        area = normalized_rect(area);
        if (area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) continue;
        const auto existing = std::find_if(designations_.begin(), designations_.end(),
            [&](const auto& designation) { return same_area(designation.area, area); });
        if (existing == designations_.end()) {
            const auto id = splitmix64(config_.seed ^ next_serial_++);
            designations_.push_back({id, area, type, priority});
            ids.push_back(id);
            const auto area_chunks = affected_chunks(area);
            affected.insert(affected.end(), area_chunks.begin(), area_chunks.end());
            continue;
        }

        const auto id = existing->id;
        const bool changed = existing->type != type || existing->priority != priority;
        existing->area = area;
        existing->type = type;
        existing->priority = priority;
        // Collapse exact legacy layers while this cell is being repainted.
        const auto duplicate_begin = std::remove_if(std::next(existing), designations_.end(),
            [&](const auto& designation) { return same_area(designation.area, area); });
        const bool collapsed_duplicates = duplicate_begin != designations_.end();
        designations_.erase(duplicate_begin, designations_.end());
        ids.push_back(id);
        if (changed || collapsed_duplicates) {
            const auto area_chunks = affected_chunks(area);
            affected.insert(affected.end(), area_chunks.begin(), area_chunks.end());
        }
    }
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    if (!affected.empty()) refresh_chunks(affected);
    else last_edit_metrics_ = {};
    return ids;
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
    std::vector<std::size_t> affected;
    const auto remove_begin = std::remove_if(designations_.begin(), designations_.end(),
        [&](const auto& designation) {
            if (!zoning_rect_contains(designation.area, x, z)) return false;
            const auto area_chunks = affected_chunks(designation.area);
            affected.insert(affected.end(), area_chunks.begin(), area_chunks.end());
            return true;
        });
    if (remove_begin == designations_.end()) return false;
    designations_.erase(remove_begin, designations_.end());
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    refresh_chunks(affected);
    return true;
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
        if (designation.id == 0 || designation.area.minimum_x >= designation.area.maximum_x ||
            designation.area.minimum_z >= designation.area.maximum_z ||
            !std::isfinite(designation.area.minimum_x) || !std::isfinite(designation.area.minimum_z) ||
            !std::isfinite(designation.area.maximum_x) || !std::isfinite(designation.area.maximum_z) ||
            !std::isfinite(designation.area.rotation)) return fail("invalid zoning designation");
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
        hash = mix(hash, std::bit_cast<std::uint64_t>(designation.area.rotation));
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
        designation.area.minimum_z >= designation.area.maximum_z || !std::isfinite(designation.area.rotation)) return false;
    return true;
}

} // namespace metroplex::land_use
