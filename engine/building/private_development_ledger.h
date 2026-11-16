#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace metroplex::building {
inline constexpr std::size_t max_active_private_development_orders = 4096;
inline constexpr std::size_t max_private_development_receipts=65536;
// A persisted order requires a unique reservation receipt. The wire record
// budget is independent from the number of simultaneously active orders.
inline constexpr std::size_t max_private_development_orders = max_private_development_receipts;
struct PrivateDevelopmentTerms { double principal_limit=0.0; double annual_interest_rate=0.035; };
struct PrivateDevelopmentOwner {
 std::uint64_t parcel_id=0; std::uint32_t parcel_generation=0;
 std::uint64_t building_id=0; std::uint32_t building_generation=0;
 std::uint64_t delivery_ready_tick=0;
};
struct PrivateDevelopmentOrder {
 std::uint64_t id=0; PrivateDevelopmentOwner owner{}; std::uint64_t reserved_epoch=0;
 double requested_units=0,unit_price=0,delivered_units=0,consumed_units=0,cancelled_units=0;
 bool cancelled=false; std::uint64_t cancel_epoch=0;
};
enum class PrivateDevelopmentReceiptKind : std::uint8_t { Delivery,Consumption,BusinessSurplus,Repayment,CashWithdrawal,Reservation,Cancellation };
struct PrivateDevelopmentReceipt {
 PrivateDevelopmentReceiptKind kind=PrivateDevelopmentReceiptKind::Delivery;
 std::uint64_t id=0,order_id=0,epoch=0,observed_tick=0;
 double units=0,requested_amount=0,amount=0,principal_paid=0,interest_paid=0;
};
struct PrivateDevelopmentArchivedTotals {
 std::uint64_t epoch=0;
 double supplier_paid=0,principal_repaid=0,interest_paid=0,interest_accrued=0;
 double business_surplus_received=0,cash_withdrawn=0;
};
struct PrivateDevelopmentLedgerState {
 bool initialized=false; PrivateDevelopmentTerms terms{}; std::uint64_t interest_epoch=0;
 double principal=0,unpaid_interest=0,reserved=0,inventory_units=0,cash=0;
 double supplier_paid=0,principal_repaid=0,interest_paid=0,interest_accrued=0;
 double business_surplus_received=0,cash_withdrawn=0;
 PrivateDevelopmentArchivedTotals archived{};
 std::vector<PrivateDevelopmentOrder> orders;
 std::vector<PrivateDevelopmentReceipt> receipts;
};
enum class PrivateDevelopmentError : std::uint8_t {
 None,NotConfigured,AlreadyConfigured,InvalidInput,UnknownOrder,UnknownReceipt,
 DuplicateConflict,EpochRollback,CreditLimit,InsufficientReservation,
 DeliveryNotReady,InsufficientInventory,Cancelled,InvariantFailure,InterestPastDue,StorageLimit
};
struct PrivateDevelopmentResult {
 bool applied=false,idempotent=false; PrivateDevelopmentError error=PrivateDevelopmentError::None;
 double amount=0; explicit operator bool() const noexcept { return error==PrivateDevelopmentError::None; }
};
// Units are quoted paid construction packages (materials plus outside labor),
// not free manufacturing inventory. All epochs are completed billing months.
// Supplier payment is financed directly: delivery raises debt and supplier_paid,
// never developer cash. Cash first enters this ledger from ownership-validated,
// finalized monthly business surplus, net of existing utility/GPU commitments.
// The caller atomically settles one monthly receipt and owns physical shipping.
class PrivateDevelopmentLedger {
public:
 PrivateDevelopmentResult configure(PrivateDevelopmentTerms terms,std::uint64_t first_month);
 PrivateDevelopmentResult reserve(std::uint64_t order_id,PrivateDevelopmentOwner owner,
     double package_units,double unit_price,std::uint64_t month_epoch);
 PrivateDevelopmentResult deliver(std::uint64_t order_id,std::uint64_t delivery_id,
     double units,std::uint64_t month_epoch,std::uint64_t observed_tick);
 PrivateDevelopmentResult consume(std::uint64_t order_id,std::uint64_t consumption_id,
     double units,std::uint64_t month_epoch);
 PrivateDevelopmentResult cancel(std::uint64_t order_id,std::uint64_t month_epoch);
 PrivateDevelopmentResult accrue(std::uint64_t month_epoch);
 PrivateDevelopmentResult receive_business_surplus(std::uint64_t receipt_id,double amount,std::uint64_t month_epoch);
 PrivateDevelopmentResult repay(std::uint64_t payment_id,double maximum,std::uint64_t month_epoch);
 PrivateDevelopmentResult withdraw_cash(std::uint64_t receipt_id,double maximum,std::uint64_t month_epoch);
 double delivered_units_for_month(std::uint64_t month) const noexcept;
 const PrivateDevelopmentOrder* find_order(std::uint64_t id) const noexcept;
 const PrivateDevelopmentLedgerState& state() const noexcept { return state_; }
 PrivateDevelopmentLedgerState capture_persistent_state() const { return state_; }
 bool restore_persistent_state(const PrivateDevelopmentLedgerState& state,std::string* error=nullptr);
 bool validate_invariants(std::string* error=nullptr) const;
 static bool validate_state(const PrivateDevelopmentLedgerState& state,std::string* error=nullptr);
 std::uint64_t state_hash() const noexcept;
private:
 PrivateDevelopmentLedgerState state_{};
 std::unordered_map<std::uint64_t,std::size_t> order_index_{};
 std::array<std::unordered_map<std::uint64_t,std::size_t>,7> receipt_index_{};
 std::unordered_set<std::uint64_t> surplus_epochs_{};
 std::size_t active_order_count_=0U;
 void rebuild_indices();
 void compact_settled_records();
 bool ensure_order_capacity();
 bool ensure_receipt_capacity();
 static PrivateDevelopmentError check_advance(const PrivateDevelopmentLedgerState&,std::uint64_t,double& out_interest);
 static void apply_advance(PrivateDevelopmentLedgerState&,std::uint64_t,double interest);
};
} // namespace metroplex::building
