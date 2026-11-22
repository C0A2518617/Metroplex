#include "engine/civic/civic_services.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_set>

namespace metroplex::civic {
namespace {

constexpr double epsilon = 1.0e-9;

std::size_t service_index(CivicServiceType service) noexcept {
    return static_cast<std::size_t>(service);
}

bool valid_service(std::uint8_t value) noexcept { return value < CivicServiceTypeCount; }

bool valid_archetype(std::uint8_t value) noexcept { return value <= static_cast<std::uint8_t>(CivicFacilityArchetype::Small); }

std::uint64_t double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

bool valid_config(const CivicServiceConfig& config) noexcept {
    if (config.update_period == 0U || config.max_access_labels_per_node == 0U || config.max_access_labels_per_node > 32U) return false;
    for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
        if (!std::isfinite(config.maximum_travel_cost[service]) || config.maximum_travel_cost[service] <= 0.0 ||
            !std::isfinite(config.impedance_scale[service]) || config.impedance_scale[service] <= 0.0 ||
            !std::isfinite(config.impedance_exponent[service]) || config.impedance_exponent[service] <= 0.0 ||
            !std::isfinite(config.funding_level[service]) || config.funding_level[service] < 0.0 || config.funding_level[service] > 2.0) return false;
    }
    const auto& d = config.demand;
    for (const auto value : std::array<double, 10>{d.fire_population, d.fire_developed_land, d.fire_built_capacity,
        d.fire_industrial_share, d.police_population, d.police_commercial_activity, d.police_developed_land,
        d.healthcare_population, d.education_child_population, d.education_fallback_child_fraction}) {
        if (!std::isfinite(value) || value < 0.0) return false;
    }
    return true;
}

} // namespace

CivicServiceSystem::CivicServiceSystem(
    const world::ChunkWorld& world,
    const economy::AggregateEconomy& economy,
    const land_use::ResidentialHousingSystem& housing,
    const land_use::GeneralizedLandUseSystem& land_use,
    CivicServiceConfig config)
    : world_(world), economy_(economy), housing_(housing), land_use_(land_use), config_(config),
      chunks_(world.chunks().size()) {
    config_.update_period = std::max<std::uint32_t>(1U, config_.update_period);
    config_.max_access_labels_per_node = std::clamp<std::uint32_t>(config_.max_access_labels_per_node, 1U, 32U);
    for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
        if (!std::isfinite(config_.maximum_travel_cost[service]) || config_.maximum_travel_cost[service] <= 0.0) {
            config_.maximum_travel_cost[service] = 8.0;
        }
        if (!std::isfinite(config_.impedance_scale[service]) || config_.impedance_scale[service] <= 0.0) {
            config_.impedance_scale[service] = 4.0;
        }
        if (!std::isfinite(config_.impedance_exponent[service]) || config_.impedance_exponent[service] <= 0.0) {
            config_.impedance_exponent[service] = 1.0;
        }
        if (!std::isfinite(config_.funding_level[service])) config_.funding_level[service] = 1.0;
        config_.funding_level[service] = std::clamp(config_.funding_level[service], 0.0, 2.0);
    }
}

double CivicServiceSystem::clamp01(double value) noexcept {
    return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}

std::uint64_t CivicServiceSystem::mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::size_t CivicServiceSystem::state_bytes() const noexcept {
    std::size_t cache_bytes = accessibility_road_values_.capacity() * sizeof(std::uint64_t);
    if (road_network_snapshot_) cache_bytes += road_network_snapshot_->graph_memory_bytes();
    for (const auto& service : accessibility_cache_) {
        cache_bytes += service.capacity() * sizeof(std::vector<Reachability>);
        for (const auto& chunk : service) cache_bytes += chunk.capacity() * sizeof(Reachability);
    }
    return cache_bytes + chunks_.capacity() * sizeof(CivicChunkServiceState) +
        epidemic_healthcare_pressure_.capacity() * sizeof(double) +
        facilities_.capacity() * sizeof(CivicFacility) +
        facility_diagnostics_.capacity() * sizeof(CivicFacilityDiagnostic);
}

std::size_t CivicServiceSystem::chunk_index(world::ChunkCoord chunk) const noexcept {
    for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
        if (world_.chunks()[index].coord() == chunk) return index;
    }
    return std::numeric_limits<std::size_t>::max();
}

const CivicFacility* CivicServiceSystem::find_facility(CivicFacilityId id) const noexcept {
    const auto found = std::find_if(facilities_.begin(), facilities_.end(), [id](const auto& facility) { return facility.id == id; });
    return found == facilities_.end() ? nullptr : &*found;
}

void CivicServiceSystem::mark_dirty() noexcept {
    dirty_ = true;
    ++facility_generation_;
}

void CivicServiceSystem::set_road_network(const transport::RoadNetwork* network) noexcept {
    if (road_network_ == network) return;
    road_network_snapshot_.reset();
    road_snapshot_source_ = nullptr;
    accessibility_road_values_valid_ = false;
    road_network_ = network;
    dirty_ = true;
    ++accessibility_generation_;
}

void CivicServiceSystem::set_chunk_world_size(double size) noexcept {
    if (!std::isfinite(size) || size < 0.0 || chunk_world_size_ == size) return;
    chunk_world_size_ = size;
    accessibility_cache_valid_ = false;
    dirty_ = true;
    ++accessibility_generation_;
}

bool CivicServiceSystem::set_epidemic_healthcare_pressure(std::span<const double> pressure) {
    if (pressure.size() != world_.chunks().size() ||
        !std::all_of(pressure.begin(), pressure.end(), [](double value) {
            return std::isfinite(value) && value >= 0.0 && value <= 1.0;
        })) return false;
    if (pressure.size() == epidemic_healthcare_pressure_.size() &&
        std::equal(pressure.begin(), pressure.end(), epidemic_healthcare_pressure_.begin())) return true;
    epidemic_healthcare_pressure_.assign(pressure.begin(), pressure.end());
    dirty_ = true;
    return true;
}

void CivicServiceSystem::set_road_network_snapshot(const transport::RoadNetwork& network) {
    // Construct before releasing the old snapshot: network may refer to it.
    auto snapshot = std::make_shared<const transport::RoadNetwork>(network);
    // Re-copying the same logical source (especially after restoring a save)
    // is not an authoritative network attachment event. Preserve generations
    // and cadence just as the borrowed pointer API does; invalidate derived
    // reachability even when the replacement has matching revision counters.
    if (road_snapshot_source_ != &network) {
        dirty_ = true;
        ++accessibility_generation_;
    }
    road_snapshot_source_ = &network;
    accessibility_cache_valid_ = false;
    accessibility_road_values_valid_ = false;
    road_network_ = snapshot.get();
    road_network_snapshot_ = std::move(snapshot);
}

CivicFacilityId CivicServiceSystem::create_facility(
    CivicServiceType service, world::ChunkCoord chunk, double capacity,
    CivicFacilityArchetype archetype, bool enabled) {
    return create_facility(service, chunk, capacity, archetype, enabled,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(), 0.0);
}

CivicFacilityId CivicServiceSystem::create_facility(
    CivicServiceType service, world::ChunkCoord chunk, double capacity,
    CivicFacilityArchetype archetype, bool enabled, double x, double z,
    double rotation) {
    // Legacy callers supplied only a chunk.  Their visual pose is therefore
    // deterministically anchored at that chunk until a real placement pose is
    // provided by the player command.
    if (!std::isfinite(x)) x = static_cast<double>(chunk.x);
    if (!std::isfinite(z)) z = static_cast<double>(chunk.y);
    CivicFacility facility{next_facility_id_++, service, chunk, capacity, enabled,
        archetype, x, z, rotation};
    if (!add_facility(facility)) return 0;
    return facility.id;
}

bool CivicServiceSystem::add_facility(CivicFacility facility) {
    if (facility.id == 0 || find_facility(facility.id) != nullptr ||
        !valid_service(static_cast<std::uint8_t>(facility.service)) ||
        !valid_archetype(static_cast<std::uint8_t>(facility.archetype)) ||
        chunk_index(facility.chunk) == std::numeric_limits<std::size_t>::max() ||
        !std::isfinite(facility.capacity) || facility.capacity < 0.0 ||
        !std::isfinite(facility.x) || !std::isfinite(facility.z) ||
        !std::isfinite(facility.rotation)) return false;
    facilities_.push_back(facility);
    std::sort(facilities_.begin(), facilities_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    next_facility_id_ = std::max(next_facility_id_, facility.id + 1U);
    sync_dirty_facility_diagnostics();
    mark_dirty();
    return true;
}

bool CivicServiceSystem::remove_facility(CivicFacilityId id) {
    const auto found = std::find_if(facilities_.begin(), facilities_.end(), [id](const auto& facility) { return facility.id == id; });
    if (found == facilities_.end()) return false;
    facilities_.erase(found);
    sync_dirty_facility_diagnostics();
    mark_dirty();
    return true;
}

bool CivicServiceSystem::set_capacity(CivicFacilityId id, double capacity) {
    if (!std::isfinite(capacity) || capacity < 0.0) return false;
    auto* facility = const_cast<CivicFacility*>(find_facility(id));
    if (facility == nullptr) return false;
    if (facility->capacity == capacity) return true;
    facility->capacity = capacity;
    sync_dirty_facility_diagnostics();
    mark_dirty();
    return true;
}

bool CivicServiceSystem::set_enabled(CivicFacilityId id, bool enabled) {
    auto* facility = const_cast<CivicFacility*>(find_facility(id));
    if (facility == nullptr) return false;
    if (facility->enabled == enabled) return true;
    facility->enabled = enabled;
    sync_dirty_facility_diagnostics();
    mark_dirty();
    return true;
}

bool CivicServiceSystem::set_funding_level(CivicServiceType service, double funding) {
    const auto index = service_index(service);
    if (index >= CivicServiceTypeCount || !std::isfinite(funding) || funding < 0.0 || funding > 2.0) return false;
    if (config_.funding_level[index] == funding) return true;
    config_.funding_level[index] = funding;
    sync_dirty_facility_diagnostics();
    mark_dirty();
    return true;
}

bool CivicServiceSystem::move_facility(CivicFacilityId id, world::ChunkCoord chunk) {
    if (chunk_index(chunk) == std::numeric_limits<std::size_t>::max()) return false;
    auto* facility = const_cast<CivicFacility*>(find_facility(id));
    if (facility == nullptr) return false;
    if (facility->chunk == chunk) return true;
    facility->chunk = chunk;
    mark_dirty();
    return true;
}

std::uint64_t CivicServiceSystem::demand_fingerprint() const noexcept {
    std::uint64_t hash = config_.seed ^ 0x434956494344454DU;
    for (std::size_t index = 0; index < world_.chunks().size(); ++index) {
        const auto& aggregate = world_.chunks()[index].aggregate();
        hash = mix(hash, aggregate.population);
        hash = mix(hash, aggregate.child_population);
        hash = mix(hash, aggregate.generation);
        if (index < epidemic_healthcare_pressure_.size())
            hash = mix(hash, double_bits(epidemic_healthcare_pressure_[index]));
        if (index < economy_.chunk_count()) {
            hash = mix(hash, double_bits(economy_.chunk_at(index).sectors[static_cast<std::size_t>(economy::Sector::Services)].employment));
        }
        if (index < land_use_.chunks().size()) {
            const auto& state = land_use_.chunks()[index];
            hash = mix(hash, double_bits(state.developed_fraction));
            for (const auto value : state.existing.shares) hash = mix(hash, double_bits(value));
            for (const auto value : state.capacity) hash = mix(hash, double_bits(value));
        }
    }
    return hash;
}

double CivicServiceSystem::demand_for(std::size_t index, CivicServiceType service) const noexcept {
    if (index >= world_.chunks().size()) return 0.0;
    const auto& aggregate = world_.chunks()[index].aggregate();
    const auto population = static_cast<double>(aggregate.population);
    const auto& land_state = land_use_.chunks()[index];
    const auto developed = clamp01(land_state.developed_fraction);
    const auto industrial = clamp01(land_state.existing[land_use::LandUseComponent::Industrial]);
    const auto built_capacity = std::max(0.0, land_state.capacity[static_cast<std::size_t>(land_use::LandUseComponent::Residential)] +
        land_state.capacity[static_cast<std::size_t>(land_use::LandUseComponent::Commercial)] +
        land_state.capacity[static_cast<std::size_t>(land_use::LandUseComponent::Industrial)]);
    const auto& economy_state = economy_.chunk_at(index);
    const auto commercial_activity = std::max(0.0, economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment);
    if (population <= 0.0 && developed <= 0.0 && built_capacity <= 0.0 && commercial_activity <= 0.0) return 0.0;
    const auto& d = config_.demand;
    switch (service) {
    case CivicServiceType::Fire:
        return std::max(0.0, d.fire_population * population + d.fire_developed_land * developed +
            d.fire_built_capacity * built_capacity + d.fire_industrial_share * industrial * population);
    case CivicServiceType::Police:
        return std::max(0.0, d.police_population * population + d.police_commercial_activity * commercial_activity +
            d.police_developed_land * developed);
    case CivicServiceType::Healthcare:
        if (population <= 0.0) return 0.0;
        return std::max(0.0, d.healthcare_population * population *
            (1.0 + 4.0 * (index < epidemic_healthcare_pressure_.size() ?
                epidemic_healthcare_pressure_[index] : 0.0)));
    case CivicServiceType::Education: {
        if (population <= 0.0) return 0.0;
        const auto child_population = aggregate.child_population > 0U ?
            static_cast<double>(aggregate.child_population) : population * d.education_fallback_child_fraction;
        return std::max(0.0, d.education_child_population * child_population);
    }
    }
    return 0.0;
}

double CivicServiceSystem::effectiveness(CivicServiceType service, double travel_cost) const noexcept {
    const auto index = service_index(service);
    if (index >= CivicServiceTypeCount || !std::isfinite(travel_cost) || travel_cost < 0.0 ||
        travel_cost > config_.maximum_travel_cost[index]) return 0.0;
    const auto scaled = std::max(0.0, travel_cost) / config_.impedance_scale[index];
    return clamp01(std::exp(-std::pow(scaled, config_.impedance_exponent[index])));
}

std::vector<std::vector<CivicServiceSystem::Reachability>> CivicServiceSystem::build_accessibility(
    CivicServiceType service, const std::vector<std::size_t>& service_facilities) const {
    std::vector<std::vector<Reachability>> result(chunks_.size());
    if (road_network_ == nullptr || road_network_->nodes().empty() || service_facilities.empty()) return result;

    const auto mapping = transport::map_chunks_to_network(world_, *road_network_, chunk_world_size_);
    if (mapping.access_nodes.size() != world_.chunks().size()) return result;

    struct Label { std::size_t facility_index = 0; double cost = 0.0; };
    struct QueueItem {
        transport::RoadNodeId node = 0;
        std::size_t facility_index = 0;
        double cost = 0.0;
        bool operator>(const QueueItem& other) const noexcept {
            if (cost != other.cost) return cost > other.cost;
            if (facility_index != other.facility_index) return facility_index > other.facility_index;
            return node > other.node;
        }
    };
    std::vector<std::vector<Label>> labels(road_network_->nodes().size());
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<>> queue;
    const auto max_cost = config_.maximum_travel_cost[service_index(service)];
    const auto label_less = [this](const Label& left, const Label& right) {
        if (left.cost != right.cost) return left.cost < right.cost;
        return facilities_[left.facility_index].id < facilities_[right.facility_index].id;
    };
    const auto insert_label = [&](transport::RoadNodeId node, Label label) {
        auto& node_labels = labels[node];
        const auto same = std::find_if(node_labels.begin(), node_labels.end(), [&](const auto& existing) {
            return existing.facility_index == label.facility_index;
        });
        if (same != node_labels.end()) {
            if (same->cost <= label.cost) return false;
            *same = label;
        } else {
            node_labels.push_back(label);
        }
        std::sort(node_labels.begin(), node_labels.end(), label_less);
        if (node_labels.size() > config_.max_access_labels_per_node) node_labels.pop_back();
        const auto retained = std::find_if(node_labels.begin(), node_labels.end(), [&](const auto& current) {
            return current.facility_index == label.facility_index && current.cost == label.cost;
        });
        if (retained == node_labels.end()) return false;
        queue.push({node, label.facility_index, label.cost});
        return true;
    };
    for (const auto facility_index : service_facilities) {
        const auto chunk = chunk_index(facilities_[facility_index].chunk);
        if (chunk == std::numeric_limits<std::size_t>::max() || !facilities_[facility_index].enabled) continue;
        const auto node = mapping.access_nodes[chunk];
        if (node < road_network_->nodes().size()) insert_label(node, {facility_index, 0.0});
    }
    while (!queue.empty()) {
        const auto item = queue.top();
        queue.pop();
        const auto& node_labels = labels[item.node];
        const auto current = std::find_if(node_labels.begin(), node_labels.end(), [&](const auto& label) {
            return label.facility_index == item.facility_index && label.cost == item.cost;
        });
        if (current == node_labels.end()) continue;
        for (const auto edge_id : road_network_->outgoing_edges(item.node)) {
            const auto& edge = road_network_->edges()[edge_id];
            const auto cost = edge.free_flow_cost;
            if (!edge.enabled || !std::isfinite(cost) || cost < 0.0) continue;
            const auto next_cost = item.cost + cost;
            if (next_cost > max_cost * civic_archetype_multiplier(facilities_[item.facility_index].archetype)) continue;
            insert_label(edge.to, {item.facility_index, next_cost});
        }
    }
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto node = mapping.access_nodes[index];
        if (node >= labels.size()) continue;
        for (const auto& label : labels[node]) {
            const auto range_scale = std::max(0.05, civic_archetype_multiplier(facilities_[label.facility_index].archetype));
            const auto effect = effectiveness(service, label.cost / range_scale);
            if (effect > 0.0) result[index].push_back({label.facility_index, label.cost, effect});
        }
        std::sort(result[index].begin(), result[index].end(), [&](const auto& left, const auto& right) {
            if (left.travel_cost != right.travel_cost) return left.travel_cost < right.travel_cost;
            return facilities_[left.facility_index].id < facilities_[right.facility_index].id;
        });
    }
    return result;
}

void CivicServiceSystem::derive_demand() {
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
            chunks_[index].demand[service] = demand_for(index, static_cast<CivicServiceType>(service));
            chunks_[index].delivered[service] = 0.0;
            chunks_[index].unmet[service] = chunks_[index].demand[service];
            chunks_[index].service_ratio[service] = chunks_[index].demand[service] > epsilon ? 0.0 : 1.0;
            chunks_[index].coverage_ratio[service] = 0.0;
            chunks_[index].accessible_capacity[service] = 0.0;
            chunks_[index].primary_facility[service] = 0;
        }
    }
}

std::uint64_t CivicServiceSystem::accessibility_fingerprint() const {
    auto hash = mix(0x4349564143434553ULL, world_.chunks().size());
    for (const auto& chunk : world_.chunks()) {
        hash = mix(hash, static_cast<std::uint64_t>(chunk.coord().x));
        hash = mix(hash, static_cast<std::uint64_t>(chunk.coord().y));
    }
    hash = mix(hash, facilities_.size());
    for (const auto& facility : facilities_) {
        hash = mix(hash, facility.id);
        hash = mix(hash, service_index(facility.service));
        hash = mix(hash, static_cast<std::uint64_t>(facility.chunk.x));
        hash = mix(hash, static_cast<std::uint64_t>(facility.chunk.y));
        hash = mix(hash, facility.enabled);
        hash = mix(hash, static_cast<std::uint64_t>(facility.archetype));
    }
    hash = mix(hash, config_.max_access_labels_per_node);
    for (const auto value : config_.maximum_travel_cost) hash = mix(hash, double_bits(value));
    for (const auto value : config_.impedance_scale) hash = mix(hash, double_bits(value));
    for (const auto value : config_.impedance_exponent) hash = mix(hash, double_bits(value));
    if (road_network_ == nullptr) return mix(hash, 0U);
    hash = mix(hash, 1U);
    hash = mix(hash, road_network_->width());
    hash = mix(hash, road_network_->height());
    hash = mix(hash, road_network_->nodes().size());
    const auto road_prefix = hash;
    // This object has no mutable alias, unlike the borrowed RoadNetwork API.
    // A newly published snapshot clears validity even if versions match.
    if (road_network_snapshot_ && accessibility_cache_enabled_ &&
        accessibility_road_values_valid_ && accessibility_road_prefix_ == road_prefix)
        return accessibility_road_fingerprint_;
    const auto road_edges = road_network_->edges();
    const auto offsets = road_network_->adjacency_offsets();
    const auto adjacency = road_network_->adjacency_edges();
    const auto value_count = road_edges.size() * 4U + offsets.size() + adjacency.size();
    bool unchanged = accessibility_cache_enabled_ && accessibility_road_values_valid_ &&
        accessibility_road_prefix_ == road_prefix && accessibility_road_values_.size() == value_count;
    std::size_t cursor = 0U;
    if (unchanged) {
        for (const auto& edge : road_edges) {
            if (accessibility_road_values_[cursor] != edge.from ||
                accessibility_road_values_[cursor + 1U] != edge.to ||
                accessibility_road_values_[cursor + 2U] != static_cast<std::uint64_t>(edge.enabled) ||
                accessibility_road_values_[cursor + 3U] != double_bits(edge.free_flow_cost)) {
                unchanged = false;
                break;
            }
            cursor += 4U;
        }
    }
    if (unchanged) {
        for (const auto value : offsets) {
            if (accessibility_road_values_[cursor++] != value) { unchanged = false; break; }
        }
    }
    if (unchanged) {
        for (const auto value : adjacency) {
            if (accessibility_road_values_[cursor++] != value) { unchanged = false; break; }
        }
    }
    if (unchanged) return accessibility_road_fingerprint_;
    accessibility_road_values_valid_ = false;
    accessibility_road_values_.clear();
    accessibility_road_values_.reserve(value_count);
    const auto record = [&](std::uint64_t value) {
        accessibility_road_values_.push_back(value);
        hash = mix(hash, value);
    };
    // RoadNetwork exposes mutable edges; revision counters alone miss direct
    // edits and same-version replacement. Scan only actual reachability inputs,
    // never live flow/capacity, before reusing the much costlier label search.
    for (const auto& edge : road_edges) {
        record(edge.from);
        record(edge.to);
        record(edge.enabled);
        record(double_bits(edge.free_flow_cost));
    }
    for (const auto value : offsets) record(value);
    for (const auto value : adjacency) record(value);
    accessibility_road_prefix_ = road_prefix;
    accessibility_road_fingerprint_ = hash;
    accessibility_road_values_valid_ = true;
    return hash;
}

void CivicServiceSystem::solve_service(
    CivicServiceType service, const std::vector<std::size_t>& service_facilities,
    const std::vector<std::vector<Reachability>>& access) {
    const auto service_slot = service_index(service);
    std::vector<double> remaining(facilities_.size(), 0.0);
    const auto funding_modifier = std::sqrt(std::clamp(config_.funding_level[service_slot], 0.0, 2.0));
    for (const auto facility_index : service_facilities) remaining[facility_index] =
        facilities_[facility_index].enabled ? facilities_[facility_index].capacity * funding_modifier : 0.0;
    // Keep the pre-allocation capacity snapshot separate.  accessible_capacity
    // describes what the network could serve from this chunk, while remaining
    // is mutated by the deterministic allocation pass below.
    const auto accessible_capacity = remaining;

    for (std::size_t chunk = 0; chunk < chunks_.size(); ++chunk) {
        auto& state = chunks_[chunk];
        double no_coverage = 1.0;
        for (const auto& reach : access[chunk]) {
            no_coverage *= 1.0 - reach.effectiveness;
            state.accessible_capacity[service_slot] += accessible_capacity[reach.facility_index] * reach.effectiveness;
            auto& diagnostic = facility_diagnostics_[reach.facility_index];
            ++diagnostic.reachable_chunks;
        }
        state.coverage_ratio[service_slot] = clamp01(1.0 - no_coverage);
        if (!access[chunk].empty()) state.primary_facility[service_slot] = facilities_[access[chunk].front().facility_index].id;

        double remaining_demand = state.demand[service_slot];
        for (const auto& reach : access[chunk]) {
            if (remaining_demand <= epsilon || reach.effectiveness <= epsilon) break;
            const auto raw_available = remaining[reach.facility_index];
            const auto deliverable = raw_available * reach.effectiveness;
            const auto delivered = std::min(remaining_demand, deliverable);
            if (delivered <= 0.0) continue;
            remaining[reach.facility_index] -= delivered / reach.effectiveness;
            state.delivered[service_slot] += delivered;
            remaining_demand -= delivered;
            auto& diagnostic = facility_diagnostics_[reach.facility_index];
            diagnostic.allocated_capacity += delivered / reach.effectiveness;
            diagnostic.mean_travel_cost += delivered * reach.travel_cost;
            diagnostic.max_served_travel_cost = std::max(diagnostic.max_served_travel_cost, reach.travel_cost);
        }
        state.delivered[service_slot] = std::clamp(state.delivered[service_slot], 0.0, state.demand[service_slot]);
        state.unmet[service_slot] = std::max(0.0, state.demand[service_slot] - state.delivered[service_slot]);
        state.service_ratio[service_slot] = state.demand[service_slot] > epsilon ?
            clamp01(state.delivered[service_slot] / state.demand[service_slot]) : 1.0;
    }
    for (const auto facility_index : service_facilities) {
        auto& diagnostic = facility_diagnostics_[facility_index];
        if (diagnostic.allocated_capacity > epsilon) diagnostic.mean_travel_cost /=
            std::max(epsilon, diagnostic.allocated_capacity);
        const auto funded_capacity = facilities_[facility_index].enabled ?
            facilities_[facility_index].capacity * funding_modifier : 0.0;
        diagnostic.unused_capacity = std::max(0.0, funded_capacity - diagnostic.allocated_capacity);
    }
}

void CivicServiceSystem::sync_dirty_facility_diagnostics() {
    std::unordered_map<CivicFacilityId, CivicFacilityDiagnostic> existing;
    existing.reserve(facility_diagnostics_.size());
    for (const auto& diagnostic : facility_diagnostics_) existing.emplace(diagnostic.id, diagnostic);
    facility_diagnostics_.assign(facilities_.size(), {});
    for (std::size_t index = 0; index < facilities_.size(); ++index) {
        const auto& facility = facilities_[index];
        auto& diagnostic = facility_diagnostics_[index];
        if (const auto found = existing.find(facility.id); found != existing.end()) {
            diagnostic = found->second;
        }
        diagnostic.id = facility.id;
        diagnostic.service = facility.service;
        const auto funded_capacity = facility.enabled ? facility.capacity *
            std::sqrt(std::clamp(config_.funding_level[service_index(facility.service)], 0.0, 2.0)) : 0.0;
        diagnostic.allocated_capacity = std::clamp(diagnostic.allocated_capacity, 0.0, funded_capacity);
        diagnostic.unused_capacity = std::max(0.0, funded_capacity - diagnostic.allocated_capacity);
    }
    rebuild_summary();
}

void CivicServiceSystem::rebuild_summary() {
    services_ = {};
    for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
        auto& summary = services_[service];
        summary.minimum_service_ratio = 1.0;
        for (const auto& facility : facilities_) if (service_index(facility.service) == service) {
            ++summary.facility_count;
            if (facility.enabled) summary.total_capacity += facility.capacity * std::sqrt(std::clamp(config_.funding_level[service], 0.0, 2.0));
        }
        for (const auto& chunk : chunks_) {
            summary.total_demand += chunk.demand[service];
            summary.total_accessible_capacity += chunk.accessible_capacity[service];
            summary.total_delivered += chunk.delivered[service];
            summary.total_unmet += chunk.unmet[service];
            summary.mean_service_ratio += chunk.service_ratio[service];
            summary.minimum_service_ratio = std::min(summary.minimum_service_ratio, chunk.service_ratio[service]);
            summary.maximum_service_ratio = std::max(summary.maximum_service_ratio, chunk.service_ratio[service]);
            summary.mean_coverage_ratio += chunk.coverage_ratio[service];
            summary.reachable_chunks += chunk.coverage_ratio[service] > epsilon ? 1U : 0U;
        }
        if (!chunks_.empty()) {
            summary.mean_service_ratio /= static_cast<double>(chunks_.size());
            summary.mean_coverage_ratio /= static_cast<double>(chunks_.size());
        } else {
            summary.minimum_service_ratio = 1.0;
        }
        for (const auto& diagnostic : facility_diagnostics_) if (service_index(diagnostic.service) == service) {
            summary.allocated_capacity += diagnostic.allocated_capacity;
            summary.unused_capacity += diagnostic.unused_capacity;
        }
        summary.capacity_conservation_residual = std::abs(summary.allocated_capacity + summary.unused_capacity - summary.total_capacity);
        summary.demand_accounting_residual = std::abs(summary.total_demand - summary.total_delivered - summary.total_unmet);
    }
}

CivicTickMetrics CivicServiceSystem::update(std::uint64_t tick) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    const auto current_network_revision = road_network_ == nullptr ? 0U : road_network_->revision();
    const auto current_cost_revision = road_network_ == nullptr ? 0U : road_network_->cost_capacity_revision();
    if (current_network_revision != last_network_revision_ || current_cost_revision != last_cost_revision_) {
        dirty_ = true;
        ++accessibility_generation_;
    }
    const auto fingerprint = demand_fingerprint();
    if (fingerprint != last_demand_fingerprint_) {
        dirty_ = true;
        ++demand_generation_;
    }
    const auto periodic = last_solve_tick_ == std::numeric_limits<std::uint64_t>::max() ||
        tick >= last_solve_tick_ + config_.update_period;
    if (!config_.enabled || (!dirty_ && !periodic)) {
        service_state_age_ = last_solve_tick_ == std::numeric_limits<std::uint64_t>::max() ? 0U : tick - last_solve_tick_;
        metrics_.service_state_age = service_state_age_;
        metrics_.civic_facility_generation = facility_generation_;
        metrics_.civic_demand_generation = demand_generation_;
        metrics_.civic_accessibility_generation = accessibility_generation_;
        metrics_.civic_solve_generation = solve_generation_;
        metrics_.memory_bytes = state_bytes();
        metrics_.services = services_;
        metrics_.stable = validate_invariants();
        return metrics_;
    }

    const auto demand_start = std::chrono::steady_clock::now();
    derive_demand();
    last_demand_fingerprint_ = fingerprint;
    metrics_.demand_derivation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - demand_start).count();

    facility_diagnostics_.assign(facilities_.size(), {});
    std::array<std::vector<std::size_t>, CivicServiceTypeCount> by_service;
    for (std::size_t index = 0; index < facilities_.size(); ++index) {
        facility_diagnostics_[index].id = facilities_[index].id;
        facility_diagnostics_[index].service = facilities_[index].service;
        by_service[service_index(facilities_[index].service)].push_back(index);
    }
    const auto accessibility_start = std::chrono::steady_clock::now();
    const auto access_fingerprint = accessibility_fingerprint();
    metrics_.accessibility_cache_hit = accessibility_cache_enabled_ &&
        accessibility_cache_valid_ && access_fingerprint == accessibility_cache_fingerprint_;
    if (!metrics_.accessibility_cache_hit) {
        accessibility_cache_valid_ = false;
        for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
            accessibility_cache_[service] = build_accessibility(
                static_cast<CivicServiceType>(service), by_service[service]);
        }
        accessibility_cache_fingerprint_ = access_fingerprint;
        accessibility_cache_valid_ = true;
    }
    metrics_.accessibility_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - accessibility_start).count();
    const auto allocation_start = std::chrono::steady_clock::now();
    for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
        solve_service(static_cast<CivicServiceType>(service), by_service[service], accessibility_cache_[service]);
    }
    metrics_.allocation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - allocation_start).count();
    const auto statistics_start = std::chrono::steady_clock::now();
    rebuild_summary();
    metrics_.statistics_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - statistics_start).count();
    last_solve_tick_ = tick;
    service_state_age_ = 0;
    last_network_revision_ = current_network_revision;
    last_cost_revision_ = current_cost_revision;
    ++solve_generation_;
    dirty_ = false;
    metrics_.updated = true;
    metrics_.chunks_processed = chunks_.size();
    metrics_.facilities_processed = facilities_.size();
    metrics_.service_state_age = 0;
    metrics_.civic_facility_generation = facility_generation_;
    metrics_.civic_demand_generation = demand_generation_;
    metrics_.civic_accessibility_generation = accessibility_generation_;
    metrics_.civic_solve_generation = solve_generation_;
    metrics_.memory_bytes = state_bytes();
    metrics_.services = services_;
    metrics_.stable = validate_invariants();
    metrics_.solve_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

CivicPersistentState CivicServiceSystem::capture_persistent_state() const {
    return {config_, facilities_, chunks_, facility_diagnostics_, services_, next_facility_id_, facility_generation_,
        demand_generation_, accessibility_generation_, solve_generation_, last_demand_fingerprint_, last_network_revision_,
        last_cost_revision_, last_solve_tick_, service_state_age_, dirty_};
}

bool CivicServiceSystem::restore_persistent_state(const CivicPersistentState& state, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (!valid_config(state.config)) return fail("invalid civic config");
    if (state.chunks.size() != world_.chunks().size() || state.facility_diagnostics.size() != state.facilities.size()) return fail("civic state size mismatch");
    std::unordered_set<CivicFacilityId> ids;
    for (std::size_t index = 0; index < state.facilities.size(); ++index) {
        const auto& facility = state.facilities[index];
        if (facility.id == 0 || !ids.insert(facility.id).second || !valid_service(static_cast<std::uint8_t>(facility.service)) ||
            !valid_archetype(static_cast<std::uint8_t>(facility.archetype)) || chunk_index(facility.chunk) == std::numeric_limits<std::size_t>::max() ||
            !std::isfinite(facility.capacity) || facility.capacity < 0.0 ||
            !std::isfinite(facility.x) || !std::isfinite(facility.z) ||
            !std::isfinite(facility.rotation)) return fail("invalid civic facility");
        if (index > 0 && state.facilities[index - 1].id >= facility.id) return fail("civic facilities are not sorted");
        if (state.facility_diagnostics[index].id != facility.id ||
            !valid_service(static_cast<std::uint8_t>(state.facility_diagnostics[index].service))) return fail("invalid civic diagnostic");
    }
    accessibility_cache_valid_ = false;
    accessibility_cache_ = {};
    accessibility_road_values_valid_ = false;
    accessibility_road_values_.clear();
    config_ = state.config;
    facilities_ = state.facilities;
    std::sort(facilities_.begin(), facilities_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    chunks_ = state.chunks;
    facility_diagnostics_ = state.facility_diagnostics;
    services_ = state.services;
    next_facility_id_ = state.next_facility_id;
    facility_generation_ = state.facility_generation;
    demand_generation_ = state.demand_generation;
    accessibility_generation_ = state.accessibility_generation;
    solve_generation_ = state.solve_generation;
    last_demand_fingerprint_ = state.last_demand_fingerprint;
    last_network_revision_ = state.last_network_revision;
    last_cost_revision_ = state.last_cost_revision;
    last_solve_tick_ = state.last_solve_tick;
    service_state_age_ = state.service_state_age;
    dirty_ = state.dirty;
    return validate_invariants() ? true : fail("restored civic invariant failure");
}

std::uint64_t CivicServiceSystem::state_hash() const noexcept {
    std::uint64_t hash = config_.seed ^ 0x4349564943535441ULL;
    hash = mix(hash, config_.enabled ? 1U : 0U);
    hash = mix(hash, config_.update_period);
    hash = mix(hash, config_.max_access_labels_per_node);
    for (const auto value : config_.maximum_travel_cost) hash = mix(hash, double_bits(value));
    for (const auto value : config_.impedance_scale) hash = mix(hash, double_bits(value));
    for (const auto value : config_.impedance_exponent) hash = mix(hash, double_bits(value));
    for (const auto value : config_.funding_level) hash = mix(hash, double_bits(value));
    const auto& demand = config_.demand;
    for (const auto value : std::array<double, 10>{demand.fire_population, demand.fire_developed_land, demand.fire_built_capacity,
        demand.fire_industrial_share, demand.police_population, demand.police_commercial_activity, demand.police_developed_land,
        demand.healthcare_population, demand.education_child_population, demand.education_fallback_child_fraction}) {
        hash = mix(hash, double_bits(value));
    }
    hash = mix(hash, next_facility_id_);
    hash = mix(hash, facility_generation_);
    hash = mix(hash, demand_generation_);
    hash = mix(hash, accessibility_generation_);
    hash = mix(hash, solve_generation_);
    hash = mix(hash, last_demand_fingerprint_);
    hash = mix(hash, last_network_revision_);
    hash = mix(hash, last_cost_revision_);
    hash = mix(hash, last_solve_tick_);
    for (const auto& facility : facilities_) {
        hash = mix(hash, facility.id); hash = mix(hash, static_cast<std::uint64_t>(facility.service));
        hash = mix(hash, static_cast<std::uint32_t>(facility.chunk.x)); hash = mix(hash, static_cast<std::uint32_t>(facility.chunk.y));
        hash = mix(hash, double_bits(facility.capacity)); hash = mix(hash, facility.enabled ? 1U : 0U);
        hash = mix(hash, static_cast<std::uint64_t>(facility.archetype));
        hash = mix(hash, double_bits(facility.x)); hash = mix(hash, double_bits(facility.z));
        hash = mix(hash, double_bits(facility.rotation));
    }
    for (const auto& chunk : chunks_) {
        for (const auto value : chunk.demand) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.delivered) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.unmet) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.service_ratio) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.coverage_ratio) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.accessible_capacity) hash = mix(hash, double_bits(value));
        for (const auto value : chunk.primary_facility) hash = mix(hash, value);
    }
    for (const auto& diagnostic : facility_diagnostics_) {
        hash = mix(hash, diagnostic.id); hash = mix(hash, static_cast<std::uint64_t>(diagnostic.service));
        hash = mix(hash, diagnostic.reachable_chunks); hash = mix(hash, double_bits(diagnostic.allocated_capacity));
        hash = mix(hash, double_bits(diagnostic.unused_capacity)); hash = mix(hash, double_bits(diagnostic.mean_travel_cost));
        hash = mix(hash, double_bits(diagnostic.max_served_travel_cost));
    }
    for (const auto& summary : services_) {
        hash = mix(hash, double_bits(summary.total_demand)); hash = mix(hash, double_bits(summary.total_capacity));
        hash = mix(hash, double_bits(summary.total_accessible_capacity)); hash = mix(hash, double_bits(summary.total_delivered));
        hash = mix(hash, double_bits(summary.total_unmet)); hash = mix(hash, double_bits(summary.mean_service_ratio));
        hash = mix(hash, double_bits(summary.minimum_service_ratio)); hash = mix(hash, double_bits(summary.maximum_service_ratio));
        hash = mix(hash, double_bits(summary.mean_coverage_ratio)); hash = mix(hash, double_bits(summary.allocated_capacity));
        hash = mix(hash, double_bits(summary.unused_capacity)); hash = mix(hash, summary.facility_count); hash = mix(hash, summary.reachable_chunks);
    }
    hash = mix(hash, service_state_age_); hash = mix(hash, dirty_ ? 1U : 0U);
    return hash;
}

bool CivicServiceSystem::validate_invariants() const noexcept {
    if (chunks_.size() != world_.chunks().size() || facility_diagnostics_.size() != facilities_.size()) return false;
    if (!epidemic_healthcare_pressure_.empty() && epidemic_healthcare_pressure_.size() != chunks_.size()) return false;
    for (const auto value : epidemic_healthcare_pressure_)
        if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    for (const auto funding : config_.funding_level) if (!std::isfinite(funding) || funding < 0.0 || funding > 2.0) return false;
    std::unordered_set<CivicFacilityId> ids;
    for (const auto& facility : facilities_) {
        if (facility.id == 0 || !ids.insert(facility.id).second || !valid_service(static_cast<std::uint8_t>(facility.service)) ||
            !valid_archetype(static_cast<std::uint8_t>(facility.archetype)) || !std::isfinite(facility.capacity) || facility.capacity < 0.0 ||
            !std::isfinite(facility.x) || !std::isfinite(facility.z) || !std::isfinite(facility.rotation)) return false;
    }
    for (const auto& chunk : chunks_) {
        for (std::size_t service = 0; service < CivicServiceTypeCount; ++service) {
            if (!std::isfinite(chunk.demand[service]) || chunk.demand[service] < 0.0 ||
                !std::isfinite(chunk.delivered[service]) || chunk.delivered[service] < -epsilon || chunk.delivered[service] > chunk.demand[service] + epsilon ||
                !std::isfinite(chunk.unmet[service]) || chunk.unmet[service] < -epsilon ||
                !std::isfinite(chunk.service_ratio[service]) || chunk.service_ratio[service] < -epsilon || chunk.service_ratio[service] > 1.0 + epsilon ||
                !std::isfinite(chunk.coverage_ratio[service]) || chunk.coverage_ratio[service] < -epsilon || chunk.coverage_ratio[service] > 1.0 + epsilon ||
                !std::isfinite(chunk.accessible_capacity[service]) || chunk.accessible_capacity[service] < -epsilon) return false;
        }
    }
    for (std::size_t index = 0; index < facilities_.size(); ++index) {
        const auto& facility = facilities_[index];
        const auto& diagnostic = facility_diagnostics_[index];
        const auto funded_capacity = facility.capacity * std::sqrt(std::clamp(
            config_.funding_level[service_index(facility.service)], 0.0, 2.0));
        if (diagnostic.id != facility.id || !std::isfinite(diagnostic.allocated_capacity) || diagnostic.allocated_capacity < -epsilon ||
            !std::isfinite(diagnostic.unused_capacity) || diagnostic.unused_capacity < -epsilon ||
            diagnostic.allocated_capacity + diagnostic.unused_capacity > funded_capacity + 1.0e-6) return false;
    }
    for (const auto& summary : services_) {
        if (!std::isfinite(summary.total_demand) || !std::isfinite(summary.total_capacity) || !std::isfinite(summary.total_delivered) ||
            !std::isfinite(summary.total_unmet) || summary.total_demand < -epsilon || summary.total_capacity < -epsilon ||
            summary.total_delivered < -epsilon || summary.total_unmet < -epsilon || summary.capacity_conservation_residual > 1.0e-6 ||
            summary.demand_accounting_residual > 1.0e-6) return false;
    }
    return true;
}

} // namespace metroplex::civic
