#include "engine/persistence/building_save.h"
#include "engine/core/atomic_file.h"
#include "engine/core/path_suffix.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <type_traits>
#include <vector>

namespace metroplex::persistence {
namespace {

constexpr std::uint32_t EndianMarker = 0x01020304U;
constexpr std::uint64_t MaximumRecords = 10'000'000ULL;
void set_error(BuildingSaveError* error, BuildingSaveErrorCode code, const char* message) { if (error != nullptr) { error->code = code; error->message = message; } }
std::uint64_t checksum(std::span<const std::uint8_t> bytes) noexcept { std::uint64_t hash = 1469598103934665603ULL; for (const auto value : bytes) { hash ^= value; hash *= 1099511628211ULL; } return hash; }

struct Writer {
    std::vector<std::uint8_t> bytes;
    template<class T> void pod(const T& value) { static_assert(std::is_trivially_copyable_v<T>); const auto* data = reinterpret_cast<const std::uint8_t*>(&value); bytes.insert(bytes.end(), data, data + sizeof(T)); }
    template<class T> void vector(const std::vector<T>& values) { static_assert(std::is_trivially_copyable_v<T>); pod(static_cast<std::uint64_t>(values.size())); if (!values.empty()) { const auto* data = reinterpret_cast<const std::uint8_t*>(values.data()); bytes.insert(bytes.end(), data, data + values.size() * sizeof(T)); } }
};

struct Reader {
    std::span<const std::uint8_t> bytes; std::size_t offset = 0; LoadMemoryBudget* budget = nullptr;
    template<class T> bool pod(T& value) { static_assert(std::is_trivially_copyable_v<T>); if (offset > bytes.size() || sizeof(T) > bytes.size() - offset) return false; std::memcpy(&value, bytes.data() + offset, sizeof(T)); offset += sizeof(T); return true; }
    template<class T> bool vector(std::vector<T>& values) { static_assert(std::is_trivially_copyable_v<T>); std::uint64_t count = 0; if (!pod(count) || count > MaximumRecords || count > std::numeric_limits<std::size_t>::max() / sizeof(T)) return false; const auto size = static_cast<std::size_t>(count) * sizeof(T); if (offset > bytes.size() || size > bytes.size() - offset) return false; if (budget) budget->records<T>(count); values.resize(static_cast<std::size_t>(count)); if (size > 0U) std::memcpy(values.data(), bytes.data() + offset, size); offset += size; return true; }
};

// v14 appends the authoritative private procurement ledger. These records are
// field-wise encoded: neither vector internals nor ABI padding enter the save.
void write_private_development_ledger(Writer& writer,
    const building::PrivateDevelopmentLedgerState& state) {
    writer.pod(static_cast<std::uint8_t>(state.initialized));
    writer.pod(state.terms.principal_limit); writer.pod(state.terms.annual_interest_rate);
    writer.pod(state.interest_epoch);
    for (const auto value : {state.principal, state.unpaid_interest, state.reserved,
        state.inventory_units, state.cash, state.supplier_paid, state.principal_repaid,
        state.interest_paid, state.interest_accrued, state.business_surplus_received,
        state.cash_withdrawn}) writer.pod(value);
    writer.pod(state.archived.epoch);
    for (const auto value : {state.archived.supplier_paid, state.archived.principal_repaid,
        state.archived.interest_paid, state.archived.interest_accrued,
        state.archived.business_surplus_received, state.archived.cash_withdrawn}) writer.pod(value);
    writer.pod(static_cast<std::uint64_t>(state.orders.size()));
    for (const auto& order : state.orders) {
        writer.pod(order.id);
        writer.pod(order.owner.parcel_id); writer.pod(order.owner.parcel_generation);
        writer.pod(order.owner.building_id); writer.pod(order.owner.building_generation);
        writer.pod(order.owner.delivery_ready_tick); writer.pod(order.reserved_epoch);
        for (const auto value : {order.requested_units, order.unit_price,
            order.delivered_units, order.consumed_units, order.cancelled_units}) writer.pod(value);
        writer.pod(static_cast<std::uint8_t>(order.cancelled)); writer.pod(order.cancel_epoch);
    }
    writer.pod(static_cast<std::uint64_t>(state.receipts.size()));
    for (const auto& receipt : state.receipts) {
        writer.pod(static_cast<std::uint8_t>(receipt.kind));
        writer.pod(receipt.id); writer.pod(receipt.order_id); writer.pod(receipt.epoch);
        writer.pod(receipt.observed_tick);
        for (const auto value : {receipt.units, receipt.requested_amount, receipt.amount,
            receipt.principal_paid, receipt.interest_paid}) writer.pod(value);
    }
}

bool read_private_development_ledger(Reader& reader, std::uint32_t version,
    building::PrivateDevelopmentLedgerState& state) {
    std::uint8_t initialized{};
    if (!reader.pod(initialized) || initialized > 1U ||
        !reader.pod(state.terms.principal_limit) || !reader.pod(state.terms.annual_interest_rate) ||
        !reader.pod(state.interest_epoch)) return false;
    state.initialized = initialized != 0U;
    for (auto* value : {&state.principal, &state.unpaid_interest, &state.reserved,
        &state.inventory_units, &state.cash, &state.supplier_paid, &state.principal_repaid,
        &state.interest_paid, &state.interest_accrued, &state.business_surplus_received,
        &state.cash_withdrawn}) if (!reader.pod(*value)) return false;
    if (version >= 15U) {
        if (!reader.pod(state.archived.epoch)) return false;
        for (auto* value : {&state.archived.supplier_paid, &state.archived.principal_repaid,
            &state.archived.interest_paid, &state.archived.interest_accrued,
            &state.archived.business_surplus_received, &state.archived.cash_withdrawn}) {
            if (!reader.pod(*value)) return false;
        }
    }
    std::uint64_t count{};
    // Fixed wire sizes: Order97 and Receipt73 bytes, independent of struct ABI.
    if (!reader.pod(count) || count > building::max_private_development_orders || reader.offset > reader.bytes.size() ||
        count > (reader.bytes.size() - reader.offset) / 97U) return false;
    if (reader.budget) reader.budget->records<building::PrivateDevelopmentOrder>(count);
    state.orders.resize(static_cast<std::size_t>(count));
    for (auto& order : state.orders) {
        if (!reader.pod(order.id) || !reader.pod(order.owner.parcel_id) ||
            !reader.pod(order.owner.parcel_generation) || !reader.pod(order.owner.building_id) ||
            !reader.pod(order.owner.building_generation) || !reader.pod(order.owner.delivery_ready_tick) ||
            !reader.pod(order.reserved_epoch)) return false;
        for (auto* value : {&order.requested_units, &order.unit_price, &order.delivered_units,
            &order.consumed_units, &order.cancelled_units}) if (!reader.pod(*value)) return false;
        std::uint8_t cancelled{};
        if (!reader.pod(cancelled) || cancelled > 1U || !reader.pod(order.cancel_epoch)) return false;
        order.cancelled = cancelled != 0U;
    }
    if (!reader.pod(count) || count > building::max_private_development_receipts || reader.offset > reader.bytes.size() ||
        count > (reader.bytes.size() - reader.offset) / 73U) return false;
    if (reader.budget) reader.budget->records<building::PrivateDevelopmentReceipt>(count);
    state.receipts.resize(static_cast<std::size_t>(count));
    for (auto& receipt : state.receipts) {
        std::uint8_t kind{};
        if (!reader.pod(kind) || kind > static_cast<std::uint8_t>(
                building::PrivateDevelopmentReceiptKind::Cancellation) ||
            !reader.pod(receipt.id) || !reader.pod(receipt.order_id) || !reader.pod(receipt.epoch) ||
            !reader.pod(receipt.observed_tick)) return false;
        receipt.kind = static_cast<building::PrivateDevelopmentReceiptKind>(kind);
        for (auto* value : {&receipt.units, &receipt.requested_amount, &receipt.amount,
            &receipt.principal_paid, &receipt.interest_paid}) if (!reader.pod(*value)) return false;
    }
    return true; // Semantic validation runs before the decoded state is committed.
}

bool valid_private_development_market(const building::PrivateDevelopmentMarketInput& market,
    std::size_t chunk_count) {
    if (!std::isfinite(market.external_capital_index) || market.external_capital_index < 0.0 ||
        !std::isfinite(market.external_import_index) || market.external_import_index < 0.0 ||
        !std::isfinite(market.package_price_index) || market.package_price_index <= 0.0 ||
        !std::isfinite(market.annual_interest_rate) || market.annual_interest_rate < 0.0 ||
        market.reachable_chunks.size() > chunk_count) return false;
    auto sorted = market.reachable_chunks;
    std::sort(sorted.begin(), sorted.end());
    return (sorted.empty() || sorted.back() < chunk_count) &&
        std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end();
}

void write_private_development_market(Writer& writer,
    const building::ParcelBuildingPersistentState& state) {
    const auto& market = state.private_development_market;
    writer.pod(static_cast<std::uint8_t>(market.enabled)); writer.pod(market.goods_update_tick);
    writer.pod(market.external_capital_index); writer.pod(market.external_import_index);
    writer.pod(market.package_price_index); writer.pod(market.annual_interest_rate);
    writer.vector(market.reachable_chunks);
    writer.pod(static_cast<std::uint8_t>(state.private_development_dispatch_initialized));
    writer.pod(state.private_development_last_dispatch_tick);
}

bool read_private_development_market(Reader& reader,
    building::ParcelBuildingPersistentState& state) {
    auto& market = state.private_development_market;
    std::uint8_t enabled{}, dispatch_initialized{};
    std::uint64_t count{};
    if (!reader.pod(enabled) || enabled > 1U || !reader.pod(market.goods_update_tick) ||
        !reader.pod(market.external_capital_index) || !reader.pod(market.external_import_index) ||
        !reader.pod(market.package_price_index) || !reader.pod(market.annual_interest_rate) ||
        !reader.pod(count) || count > state.dirty_chunks.size() || count > MaximumRecords ||
        reader.offset > reader.bytes.size() ||
        count > (reader.bytes.size() - reader.offset) / sizeof(std::uint32_t)) return false;
    market.enabled = enabled != 0U;
    if (reader.budget) reader.budget->records<std::uint32_t>(count);
    market.reachable_chunks.resize(static_cast<std::size_t>(count));
    for (auto& chunk : market.reachable_chunks) if (!reader.pod(chunk)) return false;
    if (!reader.pod(dispatch_initialized) || dispatch_initialized > 1U ||
        !reader.pod(state.private_development_last_dispatch_tick)) return false;
    state.private_development_dispatch_initialized = dispatch_initialized != 0U;
    return true;
}

void write_state(Writer& writer, const building::ParcelBuildingPersistentState& state) {
    writer.pod(state.config); writer.vector(state.parcels); writer.vector(state.buildings); writer.vector(state.dirty_chunks); writer.vector(state.parcel_begin_by_chunk); writer.vector(state.parcel_count_by_chunk); writer.pod(state.metrics); writer.pod(state.next_parcel_id); writer.pod(state.next_building_id); writer.vector(state.chunk_aggregates); writer.vector(state.municipality_aggregates); writer.pod(state.parcel_cursor); writer.pod(state.building_cursor); writer.pod(state.last_update_tick); writer.pod(state.has_update_tick); writer.vector(state.asset_bindings); writer.vector(state.names); writer.vector(state.fires); writer.vector(state.municipal_land_holdings); writer.pod(state.private_construction_budget_enabled); writer.pod(state.private_construction_budget_epoch); writer.pod(state.private_construction_budget_remaining);
    write_private_development_ledger(writer, state.private_development_ledger);
    write_private_development_market(writer, state);
}

bool read_parcels(Reader& reader, std::uint32_t version,
    std::vector<building::ParcelRecord>& parcels) {
    if (version >= 4U) return reader.vector(parcels);
    // v1-v3 ended at water_exclusion. Preserve that on-disk POD prefix,
    // defaulting only the new zoning ceiling; never reinterpret old strides.
    constexpr auto legacy_size = offsetof(building::ParcelRecord, maximum_density);
    static_assert(legacy_size % alignof(building::ParcelRecord) == 0);
    std::uint64_t count = 0;
    if (!reader.pod(count) || count > MaximumRecords ||
        count > (reader.bytes.size() - reader.offset) / legacy_size) return false;
    if (reader.budget) reader.budget->records<building::ParcelRecord>(count);
    parcels.resize(static_cast<std::size_t>(count));
    for (auto& parcel : parcels) {
        std::memcpy(&parcel, reader.bytes.data() + reader.offset, legacy_size);
        reader.offset += legacy_size;
    }
    return true;
}

bool read_buildings(Reader& reader, std::uint32_t version,
    std::vector<building::BuildingEntity>& buildings) {
    if (version >= 11U) return reader.vector(buildings);
    constexpr auto original_size = offsetof(building::BuildingEntity,
        last_tenant_conversion_tick);
    constexpr auto with_tenants_size = offsetof(building::BuildingEntity,
        construction_year);
    constexpr auto with_calendar_size =
        (offsetof(building::BuildingEntity, external_bootstrap_financed) +
            alignof(building::BuildingEntity) - 1U) /
        alignof(building::BuildingEntity) * alignof(building::BuildingEntity);
    static_assert(original_size % alignof(building::BuildingEntity) == 0);
    static_assert(with_tenants_size % alignof(building::BuildingEntity) == 0);
    const auto legacy_size = version >= 9U ? with_calendar_size :
        version >= 6U ? with_tenants_size : original_size;
    std::uint64_t count = 0;
    if (!reader.pod(count) || count > MaximumRecords ||
        count > (reader.bytes.size() - reader.offset) / legacy_size) return false;
    if (reader.budget) reader.budget->records<building::BuildingEntity>(count);
    buildings.resize(static_cast<std::size_t>(count));
    for (auto& item : buildings) {
        std::memcpy(&item, reader.bytes.data() + reader.offset, legacy_size);
        reader.offset += legacy_size;
        item.external_bootstrap_financed = false;
        item.private_ledger_owned = false;
    }
    return true;
}

bool read_asset_bindings(Reader& reader, std::uint32_t version,
    std::vector<building::BuildingAssetBinding>& bindings) {
    if (version < 2U) return true;
    if (version >= 13U) return reader.vector(bindings);
    // v2-v6 ended after scale; v7 ended after the position offsets. Both
    // records include trailing alignment padding, now reused by new fields.
    constexpr auto alignment = alignof(building::BuildingAssetBinding);
    constexpr auto old_binding_size = (offsetof(building::BuildingAssetBinding,
        offset_x) + alignment - 1U) / alignment * alignment;
    constexpr auto offset_binding_size = (offsetof(building::BuildingAssetBinding,
        surface_override) + alignment - 1U) / alignment * alignment;
    constexpr auto surface_binding_size = (offsetof(building::BuildingAssetBinding,
        player_placed) + alignment - 1U) / alignment * alignment;
    const auto legacy_size = version >= 8U ? surface_binding_size :
        version >= 7U ? offset_binding_size : old_binding_size;
    std::uint64_t count = 0;
    if (!reader.pod(count) || count > MaximumRecords ||
        count > (reader.bytes.size() - reader.offset) / legacy_size) return false;
    if (reader.budget) reader.budget->records<building::BuildingAssetBinding>(count);
    bindings.resize(static_cast<std::size_t>(count));
    for (auto& binding : bindings) {
        std::memcpy(&binding, reader.bytes.data() + reader.offset, legacy_size);
        reader.offset += legacy_size;
        if (version < 7U) {
            binding.offset_x = 0.0F;
            binding.offset_z = 0.0F;
        }
        if (version < 8U) binding.surface_override = building::ParcelSurfaceOverride::Auto;
        binding.player_placed = false;
    }
    return true;
}

bool read_state(Reader& reader, std::uint32_t version,
    building::ParcelBuildingPersistentState& state) {
    if (!(reader.pod(state.config) && read_parcels(reader, version, state.parcels) && read_buildings(reader, version, state.buildings) && reader.vector(state.dirty_chunks) && reader.vector(state.parcel_begin_by_chunk) && reader.vector(state.parcel_count_by_chunk) && reader.pod(state.metrics) && reader.pod(state.next_parcel_id) && reader.pod(state.next_building_id) && reader.vector(state.chunk_aggregates) && reader.vector(state.municipality_aggregates) && reader.pod(state.parcel_cursor) && reader.pod(state.building_cursor) && reader.pod(state.last_update_tick) && reader.pod(state.has_update_tick))) return false;
    return read_asset_bindings(reader, version, state.asset_bindings) &&
        (version < 3U || reader.vector(state.names)) &&
        (version < 5U || reader.vector(state.fires)) &&
        (version < 10U || reader.vector(state.municipal_land_holdings)) &&
        (version < 12U ||
            (reader.pod(state.private_construction_budget_enabled) &&
             reader.pod(state.private_construction_budget_epoch) &&
             reader.pod(state.private_construction_budget_remaining))) &&
        (version < 14U ||
            (read_private_development_ledger(reader, version, state.private_development_ledger) &&
             read_private_development_market(reader, state)));
}

bool validate(const building::ParcelBuildingPersistentState& state, std::string* detail = nullptr) {
    if (!building::PrivateDevelopmentLedger::validate_state(state.private_development_ledger, detail)) {
        if (detail && detail->empty()) *detail = "invalid private development ledger";
        return false;
    }
    if (!valid_private_development_market(state.private_development_market, state.dirty_chunks.size())) {
        if (detail) *detail = "invalid private development market";
        return false;
    }
    if (state.dirty_chunks.empty()) {
        if (detail) *detail = "empty dirty chunks";
        return false;
    }
    building::ParcelBuildingSystem candidate(state.dirty_chunks.size(), state.config);
    return candidate.restore_persistent_state(state, detail);
}

} // namespace

bool encode_building_state(const building::ParcelBuildingPersistentState& state,
    std::vector<std::uint8_t>& bytes, BuildingSaveError* error) {
    std::string detail;
    if (!validate(state, &detail)) {
        set_error(error, BuildingSaveErrorCode::InvalidState,
            detail.empty() ? "building state is invalid" : detail.c_str());
        return false;
    }
    Writer payload;
    write_state(payload, state);
    bytes = std::move(payload.bytes);
    if (error != nullptr) *error = {};
    return true;
}

bool decode_building_state(std::span<const std::uint8_t> bytes,
    building::ParcelBuildingPersistentState& state, BuildingSaveError* error,
    std::uint32_t version, LoadMemoryBudget* budget) try {
    LoadMemoryBudget local_budget;
    if (version == 0U || version > BuildingSaveVersion) {
        set_error(error, BuildingSaveErrorCode::UnsupportedVersion, "unsupported building state version");
        return false;
    }
    Reader reader{bytes, 0, budget ? budget : &local_budget};
    building::ParcelBuildingPersistentState decoded{};
    if (!read_state(reader, version, decoded) || reader.offset != bytes.size()) {
        set_error(error, BuildingSaveErrorCode::Truncated, "invalid building state payload");
        return false;
    }
    // The rolling in-memory hash gained calendar, tenant, placement and land
    // ownership fields across these versions. The enclosing file checksum
    // validates the legacy payload; recompute its runtime hash on restore.
    if (version < BuildingSaveVersion)
        decoded.metrics.state_hash = 0U;
    if (!validate(decoded)) {
        set_error(error, BuildingSaveErrorCode::InvalidState, "building state failed validation");
        return false;
    }
    state = std::move(decoded);
    if (error != nullptr) *error = {};
    return true;
} catch (const LoadMemoryExceeded& e) {
    if (budget) throw; // The enclosing world decoder owns the shared budget.
    set_error(error, BuildingSaveErrorCode::Bounds, e.what()); return false;
} catch (const std::bad_alloc&) {
    if (budget) throw;
    set_error(error, BuildingSaveErrorCode::Bounds, "not enough memory to load buildings"); return false;
}

bool save_buildings(const std::filesystem::path& path, const building::ParcelBuildingPersistentState& state, BuildingSaveError* error) {
    std::vector<std::uint8_t> payload_bytes;
    if (!encode_building_state(state, payload_bytes, error)) return false;
    Writer file; file.pod(BuildingSaveMagic); file.pod(BuildingSaveVersion); file.pod(EndianMarker); file.pod(static_cast<std::uint64_t>(payload_bytes.size())); file.pod(checksum(payload_bytes)); file.bytes.insert(file.bytes.end(), payload_bytes.begin(), payload_bytes.end());
    const auto temporary = core::path_with_suffix(path, ".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) { set_error(error, BuildingSaveErrorCode::Io, "cannot open building save temporary file"); return false; }
        output.write(reinterpret_cast<const char*>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size()));
        output.flush(); output.close();
        if (!output) { std::error_code ignored; std::filesystem::remove(temporary, ignored); set_error(error, BuildingSaveErrorCode::Io, "cannot write building save"); return false; }
    }
    if (!core::replace_file_atomically(temporary, path)) { set_error(error, BuildingSaveErrorCode::Io, "cannot replace building save"); return false; }
    if (error != nullptr) *error = {}; return true;
}

bool load_buildings(const std::filesystem::path& path, building::ParcelBuildingPersistentState& state, BuildingSaveError* error) {
    std::ifstream input(path, std::ios::binary | std::ios::ate); if (!input) { set_error(error, BuildingSaveErrorCode::Io, "cannot open building save"); return false; }
    const auto end = input.tellg(); if (end < 0 || static_cast<std::uint64_t>(end) > 2ULL * 1024ULL * 1024ULL * 1024ULL) { set_error(error, BuildingSaveErrorCode::Bounds, "building save is too large"); return false; }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end)); input.seekg(0); input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); if (!input && !bytes.empty()) { set_error(error, BuildingSaveErrorCode::Truncated, "building save is truncated"); return false; }
    Reader reader{bytes}; std::uint64_t magic = 0, payload_size = 0, stored_checksum = 0; std::uint32_t version = 0, endian = 0;
    if (!reader.pod(magic) || !reader.pod(version) || !reader.pod(endian) || !reader.pod(payload_size) || !reader.pod(stored_checksum)) { set_error(error, BuildingSaveErrorCode::Truncated, "building save header is truncated"); return false; }
    if (magic != BuildingSaveMagic) { set_error(error, BuildingSaveErrorCode::BadMagic, "invalid building save magic"); return false; }
    if ((version == 0U || version > BuildingSaveVersion) || endian != EndianMarker) { set_error(error, BuildingSaveErrorCode::UnsupportedVersion, "unsupported building save version or endian"); return false; }
    if (payload_size != bytes.size() - reader.offset) { set_error(error, BuildingSaveErrorCode::Bounds, "invalid building save payload size"); return false; }
    const auto payload = std::span<const std::uint8_t>(bytes).subspan(reader.offset); if (checksum(payload) != stored_checksum) { set_error(error, BuildingSaveErrorCode::ChecksumMismatch, "building save checksum mismatch"); return false; }
    return decode_building_state(payload, state, error, version);
}

} // namespace metroplex::persistence
