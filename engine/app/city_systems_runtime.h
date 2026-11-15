#pragma once

#include "engine/building/building_development.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/territory_overlay.h"
#include "engine/persistence/city_systems_save.h"
#include "engine/regional/municipal_territory.h"
#include "engine/utilities/telecommunications.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <numeric>
#include <string>
#include <unordered_map>

namespace metroplex::app {

struct CityServiceRegionGrid {
    std::uint32_t columns = 0;
    double width = 0.0;
    double depth = 0.0;
};

// Regional fixtures group their parcels into a two-dimensional administrative
// grid, while ChunkWorld retains linear accounting coordinates. Service owners
// must use the same partition as those parcels and the transport mapping.
[[nodiscard]] inline std::uint32_t city_service_chunk_at(const world::ChunkWorld& world,
    double x, double z, double chunk_world_size, CityServiceRegionGrid region = {}) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z)) return 0U;
    const auto count = world.chunks().size();
    if (region.columns > 0U && count >= region.columns && count % region.columns == 0U &&
        std::isfinite(region.width) && region.width > 0.0 && std::isfinite(region.depth) && region.depth > 0.0) {
        const auto rows = static_cast<std::uint32_t>(count / region.columns);
        const auto column = static_cast<std::uint32_t>(std::clamp(x / region.width,0.0,.999999) * region.columns);
        const auto row = static_cast<std::uint32_t>(std::clamp(z / region.depth,0.0,.999999) * rows);
        return row * region.columns + column;
    }
    const auto* chunk = world.find_nearest_world_chunk(x,z,chunk_world_size);
    return chunk ? static_cast<std::uint32_t>(chunk-world.chunks().data()) : 0U;
}

// Product-facing ownership of the additional city layers. Physical utilities,
// ordinary goods shipments and municipal cash remain with their existing owners.
class CitySystemsRuntime {
public:
    simulation::CityNetworkSystems networks;
    utilities::UtilitySystem utilities;
    regional::RegionalSystem regional;
    utilities::TelecomNetworkState telecom;
    regional::RegionalServicePlan sharing;
    // Derived power, water, sewage plans retain separate physical ledgers.
    std::array<regional::RegionalServicePlan, 3> physical_utility_sharing;
    std::string status;
    // Painted administrative territory; parcels and chunk owners derive from it.
    regional::MunicipalTerritory territory;
    // Filled by the app from parcel occupancy and terrain height so the snapshot
    // reports painted (not chunk-rounded) population and ground-level labels.
    struct MunicipalityLabelAnchor { regional::MunicipalityId municipality = 0; double x = 0, y = 0, z = 0; std::size_t cells = 0; };
    std::vector<std::pair<regional::MunicipalityId, double>> municipality_population;
    std::vector<MunicipalityLabelAnchor> label_anchors;
    struct BrushStatus { bool active = false, erase = false, can_undo = false; double radius = 48.0; regional::MunicipalityId target = 0; };
    BrushStatus brush;

    explicit CitySystemsRuntime(std::size_t chunk_count)
        : networks(chunk_count), utilities(chunk_count, utility_config()),
          regional(chunk_count, regional_config()), telecom_service_(chunk_count, 0.0),
          telecom_productivity_(chunk_count, 1.0) {
        (void)regional.ensure_default_municipality();
    }

    [[nodiscard]] persistence::CitySystemsPersistentState capture() const {
        return {networks.capture_persistent_state(), utilities.capture_persistent_state(), regional.capture_persistent_state()};
    }

    // Annexation extends the existing ledgers without replaying a production
    // tick or discarding the player's municipalities, contracts and policies.
    bool resize_chunks(std::size_t count, std::string* error = nullptr) {
        const auto old_count = telecom_service_.size();
        if (count == old_count) return true;
        if (count < old_count || count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            if (error) *error = "city systems resize requires a growing valid chunk count";
            return false;
        }
        auto state = capture();
        state.networks.logistics.chunks.resize(count);
        state.networks.multimodal.zones.resize(count);
        state.networks.rail_shares.resize(count, 0.0);
        state.utilities.chunks.resize(count);
        auto owner = state.regional.municipalities.empty() ? 0U : state.regional.municipalities.front().id;
        if (owner == 0U) {
            regional::RegionalSystem initial(count, state.regional.config);
            owner = initial.ensure_default_municipality();
            state.regional = initial.capture_persistent_state();
        } else state.regional.chunk_municipality.resize(count, owner);
        for (std::size_t i = old_count; i < count; ++i) {
            const world::ChunkCoord coordinate{static_cast<std::int32_t>(i % 2048U), static_cast<std::int32_t>(i / 2048U)};
            state.networks.multimodal.zones[i].chunk = coordinate;
            state.utilities.chunks[i].chunk = coordinate;
        }
        state.networks.logistics.metrics.state_hash = 0U;
        state.networks.multimodal.metrics.state_hash = 0U;
        state.utilities.metrics.state_hash = 0U;
        state.regional.metrics.state_hash = 0U;
        CitySystemsRuntime candidate(count);
        if (!candidate.restore(state, error)) return false;
        std::copy(telecom_service_.begin(), telecom_service_.end(), candidate.telecom_service_.begin());
        std::copy(telecom_productivity_.begin(), telecom_productivity_.end(), candidate.telecom_productivity_.begin());
        candidate.telecom = telecom;
        candidate.sharing = sharing;
        candidate.physical_utility_sharing = physical_utility_sharing;
        candidate.status = status;
        candidate.territory = territory;
        candidate.municipality_population = municipality_population;
        candidate.label_anchors = label_anchors;
        candidate.brush = brush;
        *this = std::move(candidate);
        return true;
    }

    bool restore(const persistence::CitySystemsPersistentState& state, std::string* error = nullptr) {
        const auto count = state.utilities.chunks.size();
        if (state.networks.logistics.chunks.size() != count || state.regional.chunk_municipality.size() != count) {
            if (error) *error = "city systems runtime chunk count mismatch";
            return false;
        }
        CitySystemsRuntime candidate(count);
        if (!candidate.networks.restore_persistent_state(state.networks, error) ||
            !candidate.utilities.restore_persistent_state(state.utilities, error) ||
            !candidate.regional.restore_persistent_state(state.regional, error)) return false;
        *this = std::move(candidate);
        return true;
    }

    bool update_services(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy,
        std::span<const utilities::TelecomFacility> telecom_facilities,
        std::span<const utilities::TelecomDemandPoint> telecom_demand_points,
        std::span<const utilities::UtilityFacility> real_utility_facilities,
        std::span<const regional::RegionalServiceSupply> regional_supplies,
        const utilities::TelecomTerrainHeight& terrain_height = {}, bool advance_layers = true) {
        if (world.chunks().size() != telecom_service_.size() || economy.chunk_count() != telecom_service_.size()) return false;
        if (utilities.metrics().tick > tick || regional.metrics().tick > tick) return false;
        telecom = utilities::evaluate_telecommunications(telecom_facilities, telecom_demand_points, terrain_height);
        std::vector<double> weights(telecom_service_.size(), 0.0);
        std::fill(telecom_service_.begin(), telecom_service_.end(), 0.0);
        std::fill(telecom_productivity_.begin(), telecom_productivity_.end(), 0.0);
        for (const auto& point : telecom.chunks) {
            if (point.chunk >= weights.size()) { telecom.stable = false; continue; }
            const auto weight = std::isfinite(point.demand) ? std::max(0.0, point.demand) : 0.0;
            weights[point.chunk] += weight;
            telecom_service_[point.chunk] += std::clamp(point.service_ratio, 0.0, 1.0) * weight;
            telecom_productivity_[point.chunk] += std::clamp(point.company_productivity_multiplier, 1.0, 1.12) * weight;
        }
        for (std::size_t i = 0; i < weights.size(); ++i) {
            telecom_service_[i] = weights[i] > 0.0 ? telecom_service_[i] / weights[i] : 1.0;
            telecom_productivity_[i] = weights[i] > 0.0 ? telecom_productivity_[i] / weights[i] : 1.0;
        }

        const auto old = utilities.facilities();
        bool changed = old.size() != real_utility_facilities.size();
        for (std::size_t i = 0; !changed && i < old.size(); ++i)
            changed = !same_facility(old[i], real_utility_facilities[i]);
        if (changed && advance_layers) {
            auto state = utilities.capture_persistent_state();
            state.facilities.assign(real_utility_facilities.begin(), real_utility_facilities.end());
            state.metrics.state_hash = 0U;
            if (!utilities.restore_persistent_state(state)) return false;
        }
        // A paused load needs derived signal and agreement plans before its
        // first snapshot, while preserving the exact saved layer cadence/state.
        const auto utility_metrics = advance_layers ? utilities.tick(tick, world, economy,
            networks.multimodal().metrics().rail_ridership) : utilities.metrics();
        const auto regional_metrics = advance_layers ? regional.tick(tick, world, economy,
            networks.multimodal(), networks.logistics(), utilities) : regional.metrics();
        sharing = regional.plan_shared_services(regional_supplies);
        physical_utility_sharing = {};
        return telecom.stable && utility_metrics.stable && regional_metrics.stable && sharing.valid;
    }

    // Plants can belong to different towns. Share each physical utility first,
    // then evaluate the weakest resulting service, rather than discarding a
    // town's complementary surplus before its agreements can distribute it.
    bool share_physical_utilities(const std::array<std::vector<regional::RegionalServiceSupply>, 3>& supplies) {
        std::array<regional::RegionalServicePlan, 3> plans;
        for (std::size_t kind = 0; kind < plans.size(); ++kind) {
            if (std::any_of(supplies[kind].begin(), supplies[kind].end(), [](const auto& supply) {
                return supply.service != regional::SharedServiceKind::Utilities;
            })) return false;
            plans[kind] = regional.plan_shared_services(supplies[kind]);
            if (!plans[kind].valid || plans[kind].allocations.size() != regional.municipalities().size()) return false;
        }
        auto combined = sharing;
        if (!combined.valid) return false;
        std::erase_if(combined.allocations, [](const auto& allocation) { return allocation.service == regional::SharedServiceKind::Utilities; });
        std::erase_if(combined.transfers, [](const auto& transfer) { return transfer.service == regional::SharedServiceKind::Utilities; });
        for (const auto& city : regional.municipalities())
            combined.allocations.push_back({city.id, regional::SharedServiceKind::Utilities});
        for (const auto& plan : plans) {
            for (const auto& allocation : plan.allocations) {
                const auto found = std::find_if(combined.allocations.begin(), combined.allocations.end(), [&](const auto& value) {
                    return value.service == regional::SharedServiceKind::Utilities && value.municipality == allocation.municipality;
                });
                if (found == combined.allocations.end()) return false;
                // Aggregate quantities count utility-equivalent units across
                // all three conserved ledgers; usable service is their minimum.
                found->demand += allocation.demand;
                found->local_capacity += allocation.local_capacity;
                found->imported_capacity += allocation.imported_capacity;
                found->exported_capacity += allocation.exported_capacity;
                found->net_monthly_transfer += allocation.net_monthly_transfer;
                found->service_ratio = std::min(found->service_ratio, allocation.service_ratio);
            }
            combined.transfers.insert(combined.transfers.end(), plan.transfers.begin(), plan.transfers.end());
        }
        sharing = std::move(combined);
        physical_utility_sharing = std::move(plans);
        return true;
    }

    [[nodiscard]] double chunk_telecom_service(std::size_t chunk) const noexcept {
        return chunk < telecom_service_.size() ? telecom_service_[chunk] : 1.0;
    }
    void apply_parcel_logistics(std::size_t chunk, building::ParcelDevelopmentInput& input) const noexcept {
        // Rebuild this derived multiplier every update. Reusing a previous
        // minimum would make a temporary shortage permanently stop construction.
        input.construction_material_availability = 1.0;
        if (chunk >= networks.logistics().chunks().size()) return;
        const auto goods = networks.logistics().chunks()[chunk].availability;
        input.freight_accessibility = std::min(input.freight_accessibility,goods);
        input.construction_material_availability = std::min(input.construction_material_availability,goods);
    }
    [[nodiscard]] double chunk_telecom_productivity(std::size_t chunk) const noexcept {
        return chunk < telecom_productivity_.size() ? telecom_productivity_[chunk] : 1.0;
    }
    [[nodiscard]] double shared_service_ratio(std::size_t chunk, regional::SharedServiceKind service) const noexcept {
        if (regional.municipalities().size() <= 1U || !sharing.valid || chunk >= regional.chunk_municipalities().size()) return 1.0;
        const auto owner = regional.chunk_municipalities()[chunk];
        const auto found = std::find_if(sharing.allocations.begin(), sharing.allocations.end(), [&](const auto& allocation) {
            return allocation.municipality == owner && allocation.service == service;
        });
        return found != sharing.allocations.end() && std::isfinite(found->service_ratio) ? std::clamp(found->service_ratio, 0.0, 1.0) : 1.0;
    }

    // JSON fragment appended before the enclosing product snapshot's final }.
    [[nodiscard]] std::string snapshot_json(const world::ChunkWorld& world,
        std::span<const building::DevelopmentUnitState> planner_units = {}, bool english = false) const {
        (void)english;
        std::string out;
        out.reserve(8192);
        const auto push_double = [&](double value) {
            if (!std::isfinite(value)) { out += '0'; return; }
            char buf[48];
            const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general, 12);
            if (ec == std::errc()) out.append(buf, static_cast<std::size_t>(ptr - buf));
            else out += '0';
        };
        const auto push_uint = [&](std::uint64_t value) {
            char buf[32];
            const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value);
            out.append(buf, static_cast<std::size_t>(ptr - buf));
        };
        const auto append_json_string = [&](std::string_view value) {
            out += '"';
            constexpr char Hex[] = "0123456789abcdef";
            for (const auto character : value) {
                const auto byte = static_cast<unsigned char>(character);
                if (character == '"' || character == '\\') { out += '\\'; out += character; }
                else if (byte < 0x20U) { out += "\\u00"; out += Hex[byte >> 4U]; out += Hex[byte & 0xFU]; }
                else out += character;
            }
            out += '"';
        };
        const auto& freight = networks.logistics().metrics();
        const auto& transport = networks.multimodal().metrics();
        const auto sum = [](const auto& values) { return std::accumulate(values.begin(), values.end(), 0.0); };
        double road_passengers = 0.0;
        for (const auto& zone : networks.multimodal().zones()) road_passengers += zone.road_passenger_trips;
        out += ",\"cityNetworks\":{\"roadFreight\":"; push_double(finite(freight.road_freight));
        out += ",\"railFreight\":"; push_double(finite(freight.rail_freight));
        out += ",\"imports\":"; push_double(finite(sum(freight.imports)));
        out += ",\"exports\":"; push_double(finite(sum(freight.exports)));
        out += ",\"shortages\":"; push_double(finite(sum(freight.shortages)));
        out += ",\"roadPassengers\":"; push_double(finite(road_passengers));
        out += ",\"railPassengers\":"; push_double(finite(transport.rail_ridership));
        out += ",\"averageTravelMinutes\":"; push_double(finite(transport.average_travel_time));
        out += ",\"policy\":{\"freightRoadAllocation\":"; push_double(networks.policy().freight_road_allocation);
        out += ",\"freightRailAllocation\":"; push_double(networks.policy().freight_rail_allocation);
        out += "},\"telecom\":{\"coverage\":"; push_double(finite(telecom.coverage));
        out += ",\"service\":"; push_double(finite(telecom.average_service));
        out += ",\"congestion\":"; push_double(finite(telecom.congestion));
        out += ",\"demand\":"; push_double(finite(telecom.total_demand));
        out += ",\"capacity\":"; push_double(finite(telecom.total_capacity));
        out += "},\"status\":"; append_json_string(status);
        out += ",\"development\":[";
        std::vector<const building::DevelopmentUnitState*> units;
        units.reserve(planner_units.size());
        for (const auto& unit : planner_units) if (unit.chunk_index < world.chunks().size()) units.push_back(&unit);
        const auto redevelopment = [](const auto* unit) { return *std::max_element(unit->redevelopment_pressure.begin(), unit->redevelopment_pressure.end()); };
        const auto count = std::min<std::size_t>(60U, units.size());
        std::partial_sort(units.begin(), units.begin() + count, units.end(), [&](const auto* a, const auto* b) {
            const auto first = redevelopment(a), second = redevelopment(b);
            if (first != second) return first > second;
            if (a->chunk_index != b->chunk_index) return a->chunk_index < b->chunk_index;
            return a < b;
        });
        units.resize(count);
        bool separator = false;
        for (const auto* unit : units) {
            if (separator) out += ','; separator = true;
            const auto capacity = sum(unit->capacity);
            double viability = 0.0, vacancy = 0.0;
            for (std::size_t use = 0; use < building::BuildingUseCount; ++use) {
                const auto weight = capacity > 0.0 ? unit->capacity[use] / capacity : 1.0 / building::BuildingUseCount;
                viability += unit->viability[use] * weight; vacancy += unit->vacancy[use] * weight;
            }
            out += "{\"chunk\":"; push_uint(unit->chunk_index);
            out += ",\"pressure\":"; push_double(finite(*std::max_element(unit->pressure.begin(), unit->pressure.end())));
            out += ",\"viability\":"; push_double(finite(viability));
            out += ",\"condition\":"; push_double(finite(unit->average_condition));
            out += ",\"vacancy\":"; push_double(finite(vacancy));
            out += ",\"redevelopmentPressure\":"; push_double(finite(redevelopment(unit)));
            out += '}';
        }
        out += "]},\"regionalNetwork\":{\"status\":"; append_json_string(status);
        out += ",\"municipalities\":[";
        // Single-pass chunk population rollup avoids O(municipalities * chunks) scans.
        std::unordered_map<std::uint64_t, std::uint64_t> chunk_population;
        const auto chunk_limit = std::min(world.chunks().size(), regional.chunk_municipalities().size());
        for (std::size_t i = 0; i < chunk_limit; ++i)
            chunk_population[regional.chunk_municipalities()[i]] += world.chunks()[i].aggregate().population;
        separator = false;
        const auto default_muni = regional.municipalities().front().id;
        for (const auto& city : regional.municipalities()) {
            if (separator) out += ','; separator = true;
            const auto* diagnostics = regional.find_diagnostics(city.id);
            std::uint64_t population = 0U;
            const auto painted = std::find_if(municipality_population.begin(), municipality_population.end(),
                [&](const auto& value) { return value.first == city.id; });
            if (painted != municipality_population.end())
                population = static_cast<std::uint64_t>(std::llround(std::max(0.0, finite(painted->second))));
            else if (const auto pop_it = chunk_population.find(city.id); pop_it != chunk_population.end())
                population = pop_it->second;
            const auto color = graphics::municipality_color(city.id);
            const auto anchor = std::find_if(label_anchors.begin(), label_anchors.end(),
                [&](const auto& value) { return value.municipality == city.id; });
            double shared_transfer = 0.0;
            if (sharing.valid) for (const auto& allocation : sharing.allocations)
                if (allocation.municipality == city.id) shared_transfer += allocation.net_monthly_transfer;
            out += "{\"id\":"; push_uint(city.id);
            out += ",\"name\":"; append_json_string(city.name.data());
            out += ",\"propertyTaxRate\":"; push_double(city.property_tax_rate);
            out += ",\"incomeTaxRate\":"; push_double(city.income_tax_rate);
            out += ",\"salesTaxRate\":"; push_double(city.sales_tax_rate);
            out += ",\"population\":"; push_uint(population);
            out += ",\"fiscalBalance\":"; push_double(finite((diagnostics ? diagnostics->fiscal_balance : 0.0) + shared_transfer));
            out += ",\"isDefault\":"; out += (city.id == default_muni ? "true" : "false");
            out += ",\"cells\":"; push_uint(anchor != label_anchors.end() ? anchor->cells : 0U);
            out += ",\"areaKm2\":"; push_double(finite((anchor != label_anchors.end() ? static_cast<double>(anchor->cells) : 0.0) *
                territory.cell_size() * territory.cell_size() / 1'000'000.0));
            out += ",\"color\":["; push_double(color[0]); out += ','; push_double(color[1]); out += ','; push_double(color[2]); out += ']';
            if (anchor != label_anchors.end()) {
                out += ",\"label\":{\"x\":"; push_double(finite(anchor->x));
                out += ",\"y\":"; push_double(finite(anchor->y));
                out += ",\"z\":"; push_double(finite(anchor->z));
                out += '}';
            }
            out += '}';
        }
        out += "],\"paint\":{\"active\":"; out += (brush.active ? "true" : "false");
        out += ",\"erase\":"; out += (brush.erase ? "true" : "false");
        out += ",\"radius\":"; push_double(finite(brush.radius));
        out += ",\"target\":"; push_uint(brush.target);
        out += ",\"canUndo\":"; out += (brush.can_undo ? "true" : "false");
        out += ",\"cellSize\":"; push_double(territory.cell_size());
        out += ",\"revision\":"; push_uint(territory.revision());
        out += "},\"agreements\":["; separator = false;
        for (const auto& agreement : regional.agreements()) {
            if (separator) out += ','; separator = true;
            out += "{\"id\":"; push_uint(agreement.id);
            out += ",\"first\":"; push_uint(agreement.first);
            out += ",\"second\":"; push_uint(agreement.second);
            out += ",\"service\":"; push_uint(static_cast<unsigned>(agreement.service));
            out += ",\"costShareFirst\":"; push_double(agreement.cost_share_first);
            out += ",\"active\":"; out += (agreement.active ? "true" : "false");
            out += '}';
        }
        out += "],\"transfers\":["; separator = false;
        for (const auto& transfer : sharing.transfers) {
            if (separator) out += ','; separator = true;
            out += "{\"agreementId\":"; push_uint(transfer.agreement_id);
            out += ",\"service\":"; push_uint(static_cast<unsigned>(transfer.service));
            out += ",\"provider\":"; push_uint(transfer.provider);
            out += ",\"recipient\":"; push_uint(transfer.recipient);
            out += ",\"capacity\":"; push_double(finite(transfer.capacity));
            out += ",\"monthlyPayment\":"; push_double(finite(transfer.monthly_payment));
            out += '}';
        }
        out += "]}";
        return out;
    }

private:
    std::vector<double> telecom_service_;
    std::vector<double> telecom_productivity_;
    static utilities::UtilityConfig utility_config() { utilities::UtilityConfig value; value.update_period = 120U; return value; }
    static regional::RegionalConfig regional_config() { regional::RegionalConfig value; value.update_period = 120U; return value; }
    static double finite(double value) noexcept { return std::isfinite(value) ? value : 0.0; }
    static bool same_facility(const utilities::UtilityFacility& a, const utilities::UtilityFacility& b) noexcept {
        return a.id == b.id && a.kind == b.kind && a.anchor_chunk == b.anchor_chunk && a.coverage_radius == b.coverage_radius &&
            a.capacity == b.capacity && a.secondary_capacity == b.secondary_capacity && a.construction_cost == b.construction_cost &&
            a.operating_cost_per_tick == b.operating_cost_per_tick && a.maintenance_cost_per_tick == b.maintenance_cost_per_tick && a.active == b.active;
    }
    static std::string json_string(std::string_view value) {
        std::string result = "\"";
        constexpr char Hex[] = "0123456789abcdef";
        for (const auto character : value) {
            const auto byte = static_cast<unsigned char>(character);
            if (character == '"' || character == '\\') { result += '\\'; result += character; }
            else if (byte < 0x20U) { result += "\\u00"; result += Hex[byte >> 4U]; result += Hex[byte & 0xFU]; }
            else result += character;
        }
        result += '"'; return result;
    }
};
} // namespace metroplex::app
