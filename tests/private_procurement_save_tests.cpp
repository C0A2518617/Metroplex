#include "engine/persistence/building_save.h"
#include "engine/building/private_development_ledger.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace metroplex;
namespace {
unsigned checks = 0;
void require(bool value, const char* message) {
    ++checks; if (!value) throw std::runtime_error(message);
}
void require_result(building::PrivateDevelopmentResult value, const char* message) {
    require(static_cast<bool>(value), message);
}
std::vector<std::uint8_t> encode(const building::ParcelBuildingPersistentState& state) {
    std::vector<std::uint8_t> bytes; persistence::BuildingSaveError error;
    const bool encoded = persistence::encode_building_state(state, bytes, &error);
    require(encoded, error.message.c_str());
    return bytes;
}
std::uint64_t ledger_hash(const building::PrivateDevelopmentLedgerState& state) {
    building::PrivateDevelopmentLedger ledger;
    require(ledger.restore_persistent_state(state), "valid ledger snapshot");
    return ledger.state_hash();
}
void rejection_preserves(const std::vector<std::uint8_t>& malformed,
    building::ParcelBuildingPersistentState& target) {
    const auto before = encode(target);
    persistence::BuildingSaveError error;
    require(!persistence::decode_building_state(malformed, target, &error), "bad ledger payload rejected");
    require(error.code != persistence::BuildingSaveErrorCode::None, "bad payload reports error");
    require(encode(target) == before, "failed decode preserves complete destination");
}

void verify_long_order_history(building::ParcelBuildingPersistentState state) {
    auto prototype = state.buildings.front();
    state.buildings.clear();
    for (auto& parcel : state.parcels) parcel.building = {};
    prototype.lifecycle = building::BuildingLifecycleState::Demolished;
    building::PrivateDevelopmentLedger ledger;
    require_result(ledger.configure({100.0, 0.0}, 0U), "configure long-history ledger");
    state.private_development_ledger = ledger.capture_persistent_state();
    auto& history = state.private_development_ledger;
    constexpr auto count = building::max_active_private_development_orders + 1U;
    for (std::uint64_t id = 1U; id <= count; ++id) {
        prototype.id = id;
        state.buildings.push_back(prototype);
        const building::PrivateDevelopmentOwner owner{
            prototype.parcel.id, prototype.parcel.generation, id, prototype.generation, 0U};
        history.orders.push_back({id, owner, 0U, 1.0, 1.0, 0.0, 0.0, 1.0, true, 0U});
        history.receipts.push_back({building::PrivateDevelopmentReceiptKind::Reservation,
            id, id, 0U, 0U, 1.0, 1.0, 1.0});
        history.receipts.push_back({building::PrivateDevelopmentReceiptKind::Cancellation,
            id, id, 0U, 0U, 1.0, 0.0, 1.0});
    }
    state.next_building_id = count + 1U;
    state.metrics.state_hash = 0U;
    const auto bytes = encode(state);
    building::ParcelBuildingPersistentState restored;
    persistence::BuildingSaveError error;
    const bool decoded = persistence::decode_building_state(bytes, restored, &error, persistence::BuildingSaveVersion);
    require(decoded, error.message.c_str());
    require(encode(restored) == bytes, "more than 4,096 orders preserve exact save bytes");
    require(ledger.restore_persistent_state(restored.private_development_ledger), "restore long-history ledger");
    require(ledger.cancel(1U, 0U).idempotent, "earliest cancellation retry after wire round-trip");
    auto owner = history.orders.front().owner;
    owner.building_id = count + 1U;
    require_result(ledger.reserve(count + 1U, owner, 1.0, 1.0, 1U), "new order after wire round-trip");
}

void run() {
    static_assert(persistence::BuildingSaveVersion == 15U);
    building::ParcelBuildingConfig config; config.maximum_parcels_per_chunk = 2U;
    building::ParcelBuildingSystem parcels(1U, config);
    const building::ParcelFormationInput formation{1U, 1.0, 1U, 1.0,
        0.0, building::BuildingUse::Residential, 1.0};
    require(parcels.rebuild_dirty(std::span{&formation, 1U}) == 1U, "form two unit-fixture parcels");
    require(parcels.parcels().size() >= 2U, "two fixture parcels");
    const auto first = parcels.parcels()[0], second = parcels.parcels()[1];
    building::ParcelDevelopmentInput input{};
    parcels.set_private_construction_budget(0U, 1'000'000.0);
    const auto a = parcels.force_develop({first.id, first.generation}, input, 20U);
    const auto b = parcels.force_develop({second.id, second.generation}, input, 20U);
    require(a.id != 0U && b.id != 0U, "ordinary finite-budget fixture permits");
    auto saved = parcels.capture_persistent_state(); saved.metrics.state_hash = 0U;
    verify_long_order_history(saved);
    const auto empty = encode(saved);
    // Ledger185 + disabled market49 + dispatch9; reachable vector is empty.
    constexpr std::size_t empty_ledger_bytes = 243U;
    constexpr std::size_t order_wire_bytes = 97U;
    require(empty.size() >= empty_ledger_bytes, "v14 empty ledger suffix");
    const auto prefix = empty.size() - empty_ledger_bytes;
    building::PrivateDevelopmentLedger ledger;
    require_result(ledger.configure({10'000.0, 0.12}, 0U), "configure finite private terms");
    const auto ready_a = parcels.find(a)->construction_started_tick + 1U;
    const auto ready_b = parcels.find(b)->construction_started_tick + 1U;
    const building::PrivateDevelopmentOwner owner_a{first.id, first.generation, a.id, a.generation, ready_a};
    const building::PrivateDevelopmentOwner owner_b{second.id, second.generation, b.id, b.generation, ready_b};
    require_result(ledger.reserve(a.id, owner_a, 100.0, 2.0, 0U), "reserve first order");
    require_result(ledger.deliver(a.id, 101U, 60.0, 0U, ready_a), "partial real delivery");
    require_result(ledger.consume(a.id, 102U, 20.0, 0U), "partial consumption");
    require_result(ledger.cancel(a.id, 0U), "cancel undelivered remainder");
    require_result(ledger.reserve(b.id, owner_b, 10.0, 3.0, 0U), "second pending reservation before interest is due");
    require_result(ledger.receive_business_surplus(103U, 100.0, 1U), "isolated posted-surplus fixture");
    require_result(ledger.repay(104U, 10.0, 1U), "interest and partial principal payment");
    require_result(ledger.withdraw_cash(105U, 2.0, 1U), "explicit cash withdrawal");
    require_result(ledger.accrue(2U), "next-month unpaid interest persists");
    saved.private_development_ledger = ledger.capture_persistent_state();
    for (auto& building : saved.buildings)
        if (building.id == b.id)
            building.construction_started_tick = std::numeric_limits<std::uint64_t>::max();
    saved.private_development_market.enabled = true;
    saved.private_development_market.goods_update_tick = 4'800U;
    saved.private_development_market.external_capital_index = 1.0;
    saved.private_development_market.external_import_index = 0.8;
    saved.private_development_market.package_price_index = 1.25;
    saved.private_development_market.annual_interest_rate = 0.12;
    saved.private_development_market.reachable_chunks = {0U};
    saved.private_development_dispatch_initialized = true;
    saved.private_development_last_dispatch_tick = 4'800U;
    require(saved.private_development_ledger.principal > 0.0 &&
        saved.private_development_ledger.unpaid_interest > 0.0 &&
        saved.private_development_ledger.reserved > 0.0 &&
        saved.private_development_ledger.inventory_units > 0.0 &&
        saved.private_development_ledger.cash > 0.0, "nontrivial debt, inventory, reserve and cash fixture");
    const auto bytes = encode(saved);
    building::ParcelBuildingPersistentState decoded;
    persistence::BuildingSaveError error;
    const bool decoded_ok = persistence::decode_building_state(bytes, decoded, &error);
    require(decoded_ok, error.message.c_str());
    require(encode(decoded) == bytes, "complete fieldwise byte roundtrip");
    require(ledger_hash(decoded.private_development_ledger) == ledger.state_hash(), "all ledger fields hash roundtrip");
    building::PrivateDevelopmentLedger resumed;
    require(resumed.restore_persistent_state(decoded.private_development_ledger), "resume decoded ledger");
    require_result(resumed.accrue(3U), "resumed interest tick");
    require_result(ledger.accrue(3U), "reference interest tick");
    require(resumed.state_hash() == ledger.state_hash(), "resumed accrual matches uninterrupted reference");

    auto legacy = empty; legacy.resize(prefix);
    require(persistence::decode_building_state(legacy, decoded, &error, 13U), "legacy v13 payload accepted");
    require(!decoded.private_development_ledger.initialized &&
        decoded.private_development_ledger.orders.empty() &&
        decoded.private_development_ledger.receipts.empty() &&
        decoded.private_development_ledger.principal == 0.0 &&
        decoded.private_development_ledger.unpaid_interest == 0.0 &&
        !decoded.private_development_market.enabled &&
        decoded.private_development_market.reachable_chunks.empty() &&
        !decoded.private_development_dispatch_initialized &&
        decoded.private_development_last_dispatch_tick == 0U, "legacy adds no invented private obligations or dispatch");
    const auto target_before = encode(decoded);
    require(!persistence::decode_building_state(bytes, decoded, &error, persistence::BuildingSaveVersion + 1U) &&
        error.code == persistence::BuildingSaveErrorCode::UnsupportedVersion, "future version rejected explicitly");
    require(encode(decoded) == target_before, "future version leaves destination unchanged");

    auto bad = bytes; bad[prefix] = 2U; rejection_preserves(bad, decoded);
    bad = bytes;
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    std::memcpy(bad.data() + prefix + 169U, &maximum, sizeof(maximum));
    rejection_preserves(bad, decoded); // impossible count before allocation
    bad = bytes;
    std::copy_n(bad.data() + prefix + 177U, sizeof(std::uint64_t),
        bad.data() + prefix + 177U + order_wire_bytes);
    rejection_preserves(bad, decoded); // duplicate order ID
    bad = bytes;
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    std::memcpy(bad.data() + prefix + 25U, &nan, sizeof(nan));
    rejection_preserves(bad, decoded); // nonfinite principal
    bad = bytes;
    bad[prefix + 177U + 2U * order_wire_bytes + 8U] = 255U;
    rejection_preserves(bad, decoded); // unknown receipt kind
    bad = bytes;
    const auto receipts_begin = prefix + 177U + 2U * order_wire_bytes + 8U;
    std::copy_n(bad.data() + receipts_begin, 73U,
        bad.data() + receipts_begin + 73U);
    rejection_preserves(bad, decoded); // duplicate receipt kind and ID
    const auto market_begin = bytes.size() - 62U; // market49 + one reachable4 + dispatch9
    bad = bytes; bad[market_begin] = 2U; rejection_preserves(bad, decoded);
    bad = bytes;
    std::memcpy(bad.data() + market_begin + 25U, &nan, sizeof(nan));
    rejection_preserves(bad, decoded); // nonfinite package price
    bad = bytes;
    const std::uint32_t invalid_chunk = 1U;
    std::memcpy(bad.data() + market_begin + 49U, &invalid_chunk, sizeof(invalid_chunk));
    rejection_preserves(bad, decoded); // reachable chunk outside one-chunk fixture
    bad = bytes; bad.pop_back(); rejection_preserves(bad, decoded);
    bad = bytes; bad.push_back(0U); rejection_preserves(bad, decoded);

    auto invalid = saved; invalid.private_development_ledger.orders.push_back(invalid.private_development_ledger.orders[0]);
    std::vector<std::uint8_t> untouched{1U, 2U, 3U};
    require(!persistence::encode_building_state(invalid, untouched, &error), "duplicate order encode rejected");
    require((untouched == std::vector<std::uint8_t>{1U, 2U, 3U}), "failed encode preserves destination bytes");

    building::ParcelBuildingSystem starter(1U, config);
    require(starter.rebuild_dirty(std::span{&formation, 1U}) == 1U, "form legacy starter fixture");
    const auto starter_parcel = starter.parcels()[0];
    input.starter_bootstrap = true;
    input.external_bootstrap_capital_index = 1.0;
    input.external_bootstrap_import_index = 1.0;
    starter.set_private_construction_budget(0U, 0.0);
    const auto home = starter.force_develop({starter_parcel.id, starter_parcel.generation}, input, 20U);
    require(home.id != 0U && starter.find(home)->external_bootstrap_financed, "legacy bounded first-home contract fixture");
    auto old_home = encode(starter.capture_persistent_state()); old_home.resize(old_home.size() - empty_ledger_bytes);
    require(persistence::decode_building_state(old_home, decoded, &error, 13U), "legacy first home accepted");
    require(decoded.buildings[0].external_bootstrap_financed &&
        !decoded.private_development_ledger.initialized &&
        decoded.private_development_ledger.principal == 0.0 &&
        decoded.private_development_ledger.orders.empty(), "legacy first-home flag does not fabricate procurement debt");
}
}
int main() try {
    run(); std::cout << "private procurement save: " << checks << " checks PASS\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << "private procurement save: " << error.what() << '\n'; return 1;
}
