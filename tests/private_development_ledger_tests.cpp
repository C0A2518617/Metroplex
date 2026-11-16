#include "engine/building/private_development_ledger.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace metroplex::building;
namespace {
unsigned checks=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
void ok(PrivateDevelopmentResult r){check(static_cast<bool>(r),"operation accepted");}
void near(double actual,double expected){check(std::abs(actual-expected)<1e-9,"concrete accounting amount");}
PrivateDevelopmentOwner owner(std::uint64_t id=1){return {id,2,id,3,100};}
void rejected(PrivateDevelopmentLedger& l,PrivateDevelopmentError error,const auto& operation){
 const auto hash=l.state_hash();const auto r=operation();check(!static_cast<bool>(r)&&r.error==error,"precise rejection");check(l.state_hash()==hash,"rejection transactional");
}
void accounting_and_idempotence(){
 PrivateDevelopmentLedger l;
 rejected(l,PrivateDevelopmentError::NotConfigured,[&]{return l.reserve(1,owner(),10,20,0);});
 ok(l.configure({1000,0.12},0));ok(l.configure({1000,0.12},0));
 rejected(l,PrivateDevelopmentError::AlreadyConfigured,[&]{return l.configure({2000,0.12},0);});
 ok(l.reserve(1,owner(),10,20,0));near(l.state().reserved,200);near(l.state().principal,0);near(l.state().cash,0);
 const auto reserved_hash=l.state_hash();check(l.reserve(1,owner(),10,20,0).idempotent,"reserve replay");check(l.state_hash()==reserved_hash,"reserve replay does not replenish");
 rejected(l,PrivateDevelopmentError::DuplicateConflict,[&]{return l.reserve(1,owner(),11,20,0);});
 rejected(l,PrivateDevelopmentError::CreditLimit,[&]{return l.reserve(2,owner(2),50,20,0);});
 rejected(l,PrivateDevelopmentError::DeliveryNotReady,[&]{return l.deliver(1,10,4,0,99);});
 rejected(l,PrivateDevelopmentError::InsufficientInventory,[&]{return l.consume(1,20,1,0);});
 ok(l.deliver(1,10,4,0,100));near(l.state().reserved,120);near(l.state().principal,80);near(l.state().inventory_units,4);near(l.state().supplier_paid,80);near(l.state().cash,0);
 const auto delivered_hash=l.state_hash();check(l.deliver(1,10,4,0,100).idempotent,"delivery replay");check(l.state_hash()==delivered_hash,"delivery paid once");near(l.delivered_units_for_month(0),4);
 rejected(l,PrivateDevelopmentError::DuplicateConflict,[&]{return l.deliver(1,10,3,0,100);});
 ok(l.consume(1,20,2,0));near(l.state().inventory_units,2);near(l.find_order(1)->consumed_units,2);
 check(l.consume(1,20,2,0).idempotent,"consumption replay");near(l.state().inventory_units,2);
 rejected(l,PrivateDevelopmentError::InsufficientInventory,[&]{return l.consume(1,21,3,0);});
 ok(l.cancel(1,0));near(l.state().reserved,0);near(l.state().principal,80);near(l.state().inventory_units,2);near(l.state().supplier_paid,80);
 check(l.cancel(1,0).idempotent,"cancel replay");
 rejected(l,PrivateDevelopmentError::Cancelled,[&]{return l.deliver(1,11,1,0,100);});
 rejected(l,PrivateDevelopmentError::Cancelled,[&]{return l.consume(1,21,1,0);});
 ok(l.reserve(2,owner(2),30,20,0));ok(l.deliver(2,11,1,0,100));near(l.state().principal,100);near(l.state().reserved,580);
 ok(l.accrue(1));near(l.state().unpaid_interest,1);near(l.state().interest_accrued,1);
 check(l.accrue(1).idempotent,"same month no double interest");near(l.state().unpaid_interest,1);
 rejected(l,PrivateDevelopmentError::InterestPastDue,[&]{return l.reserve(3,owner(3),1,20,1);});
 rejected(l,PrivateDevelopmentError::InterestPastDue,[&]{return l.deliver(2,12,1,1,2500);});
 ok(l.receive_business_surplus(30,0.5,1));near(l.state().cash,0.5);ok(l.repay(40,100,1));near(l.state().unpaid_interest,0.5);near(l.state().principal,100);near(l.state().interest_paid,0.5);near(l.state().cash,0);
 check(l.receive_business_surplus(30,0.5,1).idempotent,"finalized surplus replay");
 rejected(l,PrivateDevelopmentError::DuplicateConflict,[&]{return l.receive_business_surplus(30,50,1);});
 rejected(l,PrivateDevelopmentError::DuplicateConflict,[&]{return l.receive_business_surplus(31,50,1);});
 ok(l.accrue(2));near(l.state().unpaid_interest,1.5);
 ok(l.receive_business_surplus(31,51.5,2));ok(l.repay(41,100,2));near(l.state().principal,50);near(l.state().unpaid_interest,0);near(l.state().principal_repaid,50);near(l.state().cash,0);
 check(l.repay(41,100,2).idempotent,"repayment replay");near(l.state().principal,50);
 ok(l.reserve(3,owner(3),1,20,2));near(l.state().reserved,600);
 ok(l.receive_business_surplus(32,100,3));near(l.state().unpaid_interest,0.5);
 ok(l.repay(42,1000,3));near(l.state().principal,0);near(l.state().unpaid_interest,0);near(l.state().cash,49.5);near(l.state().supplier_paid,100);near(l.state().principal_repaid,100);near(l.state().interest_paid,2.5);
 ok(l.withdraw_cash(50,1000,3));near(l.state().cash,0);near(l.state().cash_withdrawn,49.5);check(l.withdraw_cash(50,1000,3).idempotent,"withdrawal replay");
 check(l.validate_invariants(),"full account invariants");
}
void decimal_repayment_boundaries(){
 for(const auto principal:{0.1,0.3,1.1,13.31,33.3,99.9,100.1,133.1,199.99,333.3,999.99,1234.56})
 for(const auto rate:{0.005,0.035,0.12})
 for(const auto months:{1U,2U,3U,7U,11U,12U,37U}){
  PrivateDevelopmentLedger l;ok(l.configure({principal*2,rate},0));
  ok(l.reserve(1,owner(),1,principal,0));ok(l.deliver(1,1,1,0,100));
  ok(l.accrue(months));const auto interest=l.state().unpaid_interest;
  const auto surplus=principal+interest+100.0;ok(l.receive_business_surplus(1,surplus,months));
  const auto cash=l.state().cash;const auto payment=l.repay(1,surplus,months);ok(payment);
  const auto& receipt=l.state().receipts.back();
  check(receipt.principal_paid<=principal && receipt.interest_paid<=interest,"each paid component bounded by actual debt, exactly");
  check(receipt.amount<=cash && receipt.amount<=surplus,"actual payment cannot overdraw cash/budget, exactly");
  check(receipt.amount==receipt.principal_paid+receipt.interest_paid,"payment is sum of actual paid components, exactly");
  check(l.state().principal==0 && l.state().unpaid_interest==0,"funded full repayment clears both actual balances, exactly");
  check(l.state().cash==cash-payment.amount && l.state().cash>=0,"cash signed conservation, exactly");
  check(l.state().supplier_paid==principal && l.state().principal_repaid==principal,"supplier payment equals repaid principal, exactly");
  check(l.validate_invariants(),"decimal history replay preserves conservation");
  PrivateDevelopmentLedger restored;check(restored.restore_persistent_state(l.capture_persistent_state()),"decimal account restores");
  check(restored.state_hash()==l.state_hash(),"decimal full repayment exact save hash");
  // A separate partial-payment case must retain its actual unpaid principal.
  PrivateDevelopmentLedger partial;ok(partial.configure({principal*2,rate},0));
  ok(partial.reserve(1,owner(),1,principal,0));ok(partial.deliver(1,1,1,0,100));ok(partial.accrue(months));
  const auto partial_cash=principal*0.37;ok(partial.receive_business_surplus(1,partial_cash,months));
  const auto old_principal=partial.state().principal,old_interest=partial.state().unpaid_interest;
  const auto paid=partial.repay(1,partial_cash,months);ok(paid);const auto& r=partial.state().receipts.back();
  check(r.principal_paid<=old_principal && r.interest_paid<=old_interest,"partial debt limits exact");
  check(r.amount<=partial_cash && r.amount==r.principal_paid+r.interest_paid,"partial cash and actual components exact");
  check(partial.state().principal==old_principal-r.principal_paid && partial.state().principal>=0,"partial principal remains exact, no tolerance forgiveness");
  check(partial.state().unpaid_interest==old_interest-r.interest_paid && partial.state().unpaid_interest>=0,"partial interest remains exact");
 }
}
void cancellation_and_save(){
 PrivateDevelopmentLedger l;ok(l.configure({200,0.035},5));ok(l.reserve(1,owner(),10,10,5));ok(l.deliver(1,1,6,5,100));ok(l.consume(1,1,2,5));ok(l.cancel(1,5));
 near(l.state().principal,60);near(l.state().inventory_units,4);near(l.state().reserved,0);
 ok(l.accrue(6));near(l.state().unpaid_interest,60*0.035/12);ok(l.receive_business_surplus(1,0,6));near(l.state().cash,0);
 const auto saved=l.capture_persistent_state();PrivateDevelopmentLedger restored;check(restored.restore_persistent_state(saved),"restore valid account");check(restored.state_hash()==l.state_hash(),"all fields hash roundtrip");
 check(restored.deliver(1,1,6,5,100).idempotent,"historical retry after later month remains no-op");check(restored.state_hash()==l.state_hash(),"historical retry changes nothing");
 ok(l.accrue(9));ok(restored.accrue(9));near(l.state().unpaid_interest,60*0.035/12*4);check(restored.state_hash()==l.state_hash(),"restored accrual continuation exact");
 rejected(l,PrivateDevelopmentError::EpochRollback,[&]{return l.accrue(8);});
 const auto hash=restored.state_hash();
 for(unsigned mutation=0;mutation<8;++mutation){auto bad=saved;
  if(mutation==0)bad.principal+=1;
  if(mutation==1)bad.terms.principal_limit=1;
  if(mutation==2)bad.cash=std::numeric_limits<double>::quiet_NaN();
  if(mutation==3)bad.orders.push_back(bad.orders[0]);
  if(mutation==4)bad.receipts.push_back(bad.receipts[0]);
  if(mutation==5)bad.receipts[0].amount+=1;
  if(mutation==6)bad.orders[0].consumed_units=7;
  if(mutation==7)bad.interest_accrued+=1;
  check(!restored.restore_persistent_state(bad),"malformed restore rejected");check(restored.state_hash()==hash,"malformed restore leaves whole account unchanged");
 }
 PrivateDevelopmentLedger zero;ok(zero.configure({0,0.035},0));rejected(zero,PrivateDevelopmentError::CreditLimit,[&]{return zero.reserve(1,owner(),1,1,0);});
 rejected(zero,PrivateDevelopmentError::InvalidInput,[&]{return zero.receive_business_surplus(1,std::numeric_limits<double>::infinity(),0);});
 PrivateDevelopmentLedger cancelled;ok(cancelled.configure({200,0.035},0));ok(cancelled.reserve(1,owner(),10,10,0));ok(cancelled.cancel(1,0));
 auto concealed=cancelled.capture_persistent_state();concealed.terms.principal_limit=50;
 check(!PrivateDevelopmentLedger::validate_state(concealed),"historical over-cap reservation cannot be concealed by cancellation");
 rejected(zero,PrivateDevelopmentError::InvalidInput,[&]{return zero.reserve(1,owner(),std::numeric_limits<double>::min(),std::numeric_limits<double>::min(),0);});
 auto too_large=saved;too_large.receipts.resize(max_private_development_receipts+1);check(!zero.restore_persistent_state(too_large),"history budget bounded");
}
void active_order_limit_and_historical_replay() {
 PrivateDevelopmentLedger ledger;
 ok(ledger.configure({100'000.0, 0.0}, 0));
 auto history = ledger.capture_persistent_state();
 // Construct a legacy ledger already at its historical limit. IDs are
 // deliberately sparse so a high-water ID cannot stand in for exact deduplication.
 for (std::size_t i = 1; i <= max_active_private_development_orders; ++i) {
  const auto id = static_cast<std::uint64_t>(i * 11);
  history.orders.push_back({id, owner(id), 0, 1, 1, 0, 0, 1, true, 0});
  history.receipts.push_back({PrivateDevelopmentReceiptKind::Reservation, id, id, 0, 0, 1, 1, 1});
  history.receipts.push_back({PrivateDevelopmentReceiptKind::Cancellation, id, id, 0, 0, 1, 0, 1});
 }
 check(ledger.restore_persistent_state(history), "full legacy history restores");
 const auto first = history.orders.front();
 const auto last = history.orders.back().id;
 check(ledger.reserve(first.id, first.owner, 1, 1, 0).idempotent, "archived reservation retry is exact");
 check(ledger.cancel(first.id, 0).idempotent, "archived cancellation retry is exact");
 rejected(ledger, PrivateDevelopmentError::DuplicateConflict, [&] {
  return ledger.reserve(first.id, first.owner, 2, 1, 0);
 });
 // IDs below the historical high-water mark can still be unused and valid.
 const auto next = last - 1;
 ok(ledger.reserve(next, owner(next), 3, 2, 0));
 ok(ledger.deliver(next, 71, 3, 0, 100));
 ok(ledger.consume(next, 17, 3, 0));
 near(ledger.state().supplier_paid, 6);
 near(ledger.state().principal, 6);
 near(ledger.state().inventory_units, 0);
 PrivateDevelopmentLedger resumed;
 check(resumed.restore_persistent_state(ledger.capture_persistent_state()), "extended history restores");
 check(resumed.state_hash() == ledger.state_hash(), "extended history keeps exact balances and receipts");
 check(resumed.deliver(next, 71, 3, 0, 100).idempotent, "paid delivery retry after restore");
 check(resumed.consume(next, 17, 3, 0).idempotent, "consumption retry after restore");
 ok(resumed.reserve(last - 2, owner(last - 2), 1, 1, 1));

 auto active = history;
 std::erase_if(active.receipts, [](const auto& receipt) {
  return receipt.kind == PrivateDevelopmentReceiptKind::Cancellation;
 });
 for (auto& order : active.orders) {
  order.cancelled = false;
  order.cancelled_units = 0;
 }
 active.reserved = static_cast<double>(active.orders.size());
 check(resumed.restore_persistent_state(active), "exactly 4,096 active orders accepted");
 rejected(resumed, PrivateDevelopmentError::StorageLimit, [&] {
  return resumed.reserve(next, owner(next), 1, 1, 0);
 });
 ok(resumed.cancel(first.id, 0));
 ok(resumed.reserve(next, owner(next), 1, 1, 0));
}
void compaction_beyond_legacy_receipt_budget() {
 PrivateDevelopmentLedger ledger;
 ok(ledger.configure({1'000'000'000.0, 0.035}, 0));
 constexpr std::uint64_t total_orders = 25'000U;
 for (std::uint64_t i = 1; i <= total_orders; ++i) {
  const std::uint64_t epoch = (i - 1U) / 500U;
  if (i > 1U && (i - 1U) % 500U == 0U) {
   ok(ledger.accrue(epoch));
   if (ledger.state().unpaid_interest > 0.0) {
    const double surplus = ledger.state().unpaid_interest + ledger.state().principal;
    ok(ledger.receive_business_surplus(i, surplus, epoch));
    ok(ledger.repay(i, surplus, epoch));
   }
  }
  ok(ledger.reserve(i, owner(i), 2.0, 10.0, epoch));
  ok(ledger.deliver(i, i, 2.0, epoch, 100));
  ok(ledger.consume(i, i, 2.0, epoch));
 }
 check(ledger.state().orders.size() <= max_private_development_orders, "orders stayed bounded");
 check(ledger.state().receipts.size() <= max_private_development_receipts, "receipts stayed bounded");
 near(ledger.state().supplier_paid, static_cast<double>(total_orders) * 20.0);
 near(ledger.state().inventory_units, 0.0);
 std::string reason;
 if (!ledger.validate_invariants(&reason)) {
  throw std::runtime_error("compacted 25k+ orders preserve exact invariants: " + reason);
 }
 PrivateDevelopmentLedger restored;
 check(restored.restore_persistent_state(ledger.capture_persistent_state()), "compacted state restores");
 check(restored.state_hash() == ledger.state_hash(), "compacted state hash matches across restore");
 const auto final_epoch = restored.state().interest_epoch + 1U;
 ok(restored.accrue(final_epoch));
 check(restored.validate_invariants(), "post-restore accrual preserves compacted invariants");
}
}
int main()try{accounting_and_idempotence();cancellation_and_save();decimal_repayment_boundaries();active_order_limit_and_historical_replay();compaction_beyond_legacy_receipt_budget();std::cout<<"private development ledger PASS: "<<checks<<" checks\n";return 0;}
catch(const std::exception& e){std::cerr<<"private development ledger FAIL: "<<e.what()<<'\n';return 1;}
