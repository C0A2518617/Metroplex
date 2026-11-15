#include "engine/building/private_development_ledger.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <unordered_map>
#include <array>
#include <utility>
namespace metroplex::building {
namespace {
using S=PrivateDevelopmentLedgerState;using O=PrivateDevelopmentOrder;using R=PrivateDevelopmentReceipt;
using K=PrivateDevelopmentReceiptKind;using E=PrivateDevelopmentError;using Result=PrivateDevelopmentResult;
bool nonnegative(double n){return std::isfinite(n)&&n>=0;}
bool close(double a,double b){return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=64.0*std::numeric_limits<double>::epsilon()*std::max({1.0,std::abs(a),std::abs(b)});}
Result fail(E e){return {false,false,e,0};}
bool owner_equal(const PrivateDevelopmentOwner& a,const PrivateDevelopmentOwner& b){
 return a.parcel_id==b.parcel_id&&a.parcel_generation==b.parcel_generation&&a.building_id==b.building_id&&
 a.building_generation==b.building_generation&&a.delivery_ready_tick==b.delivery_ready_tick;
}
O* order(S& s,std::uint64_t id){for(auto& o:s.orders)if(o.id==id)return &o;return nullptr;}
const O* order(const S& s,std::uint64_t id){for(const auto& o:s.orders)if(o.id==id)return &o;return nullptr;}
const R* receipt(const S& s,K kind,std::uint64_t id){for(const auto& r:s.receipts)if(r.kind==kind&&r.id==id)return &r;return nullptr;}
bool active_order(const O& order) noexcept {
    return !order.cancelled && order.consumed_units < order.requested_units;
}
bool same_request(const R& a,const R& b){return a.kind==b.kind&&a.id==b.id&&a.order_id==b.order_id&&
 a.epoch==b.epoch&&a.observed_tick==b.observed_tick&&a.units==b.units&&a.requested_amount==b.requested_amount;}
Result duplicate(const R& old,const R& request){return same_request(old,request)?Result{false,true,E::None,old.amount}:fail(E::DuplicateConflict);}
struct PaidParts { double amount=0,principal=0,interest=0; };
PaidParts paid_parts(double principal,double interest,double cash,double maximum){
 const auto available=std::min(maximum,cash);
 PaidParts paid;paid.interest=std::min(available,interest);
 paid.principal=std::min(principal,available-paid.interest);
 paid.amount=paid.interest+paid.principal;
 if(paid.amount>available){
  // Retain any unpayable rounding remainder as debt; never overdraw cash or
  // erase a residual with a tolerance. Leave one cash ULP before recombining.
  paid.principal=std::min(principal,std::max(0.0,std::nextafter(available,0.0)-paid.interest));
  paid.amount=paid.interest+paid.principal;
 }
 return paid;
}
void refresh(S& s){s.reserved=0;s.inventory_units=0;for(const auto& o:s.orders){
 s.reserved+=(o.requested_units-o.delivered_units-o.cancelled_units)*o.unit_price;
 s.inventory_units+=o.delivered_units-o.consumed_units;
}}
}
E PrivateDevelopmentLedger::advance(S& s,std::uint64_t epoch){
 if(!s.initialized)return E::NotConfigured;if(epoch<s.interest_epoch)return E::EpochRollback;
 const auto interest=s.principal*s.terms.annual_interest_rate/12.0*static_cast<double>(epoch-s.interest_epoch);
 if(!nonnegative(interest)||!std::isfinite(s.interest_accrued+interest)||!std::isfinite(s.unpaid_interest+interest))return E::InvalidInput;
 s.interest_accrued+=interest;s.unpaid_interest+=interest;s.interest_epoch=epoch;return E::None;
}
Result PrivateDevelopmentLedger::commit(S&& s,double amount){
 if(s.orders.size()>max_private_development_orders||s.receipts.size()>max_private_development_receipts)return fail(E::StorageLimit);
 if(!validate_state(s))return fail(E::InvariantFailure);state_=std::move(s);return {true,false,E::None,amount};
}
Result PrivateDevelopmentLedger::configure(PrivateDevelopmentTerms terms,std::uint64_t first_month){
 if(!nonnegative(terms.principal_limit)||!nonnegative(terms.annual_interest_rate)||terms.annual_interest_rate>1)return fail(E::InvalidInput);
 if(state_.initialized)return state_.terms.principal_limit==terms.principal_limit&&state_.terms.annual_interest_rate==terms.annual_interest_rate?
 Result{false,true,E::None,0}:fail(E::AlreadyConfigured);
 auto s=state_;s.initialized=true;s.terms=terms;s.interest_epoch=first_month;return commit(std::move(s));
}
Result PrivateDevelopmentLedger::reserve(std::uint64_t id,PrivateDevelopmentOwner owner_ref,double units,double price,std::uint64_t epoch){
 if(const auto* old=find_order(id))return owner_equal(old->owner,owner_ref)&&old->requested_units==units&&old->unit_price==price&&old->reserved_epoch==epoch?
 Result{false,true,E::None,units*price}:fail(E::DuplicateConflict);
 if(!id||!owner_ref.parcel_id||!owner_ref.building_id||!std::isfinite(units)||units<=0||!std::isfinite(price)||price<=0||(!std::isfinite(units*price)||units*price<=0))return fail(E::InvalidInput);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);
 if(s.unpaid_interest>0)return fail(E::InterestPastDue);
 if(static_cast<std::size_t>(std::count_if(s.orders.begin(),s.orders.end(),active_order))>=max_active_private_development_orders)return fail(E::StorageLimit);
 const auto cost=units*price;if(cost>s.terms.principal_limit-s.principal-s.reserved)return fail(E::CreditLimit);
 O o;o.id=id;o.owner=owner_ref;o.reserved_epoch=epoch;o.requested_units=units;o.unit_price=price;s.orders.push_back(o);R r;r.kind=K::Reservation;r.id=id;r.order_id=id;r.epoch=epoch;r.units=units;r.requested_amount=price;r.amount=cost;s.receipts.push_back(r);refresh(s);return commit(std::move(s),cost);
}
Result PrivateDevelopmentLedger::deliver(std::uint64_t id,std::uint64_t event,double units,std::uint64_t epoch,std::uint64_t tick){
 R request;request.kind=K::Delivery;request.id=event;request.order_id=id;request.epoch=epoch;request.observed_tick=tick;request.units=units;
 if(const auto* old=receipt(state_,request.kind,event))return duplicate(*old,request);
 if(!event||!std::isfinite(units)||units<=0)return fail(E::InvalidInput);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);auto* o=order(s,id);if(!o)return fail(E::UnknownOrder);
 if(o->cancelled)return fail(E::Cancelled);if(s.unpaid_interest>0)return fail(E::InterestPastDue);if(tick<o->owner.delivery_ready_tick)return fail(E::DeliveryNotReady);
 if(units>o->requested_units-o->delivered_units-o->cancelled_units)return fail(E::InsufficientReservation);
 const auto cost=units*o->unit_price;if(!std::isfinite(cost)||cost<=0)return fail(E::InvalidInput);
 o->delivered_units+=units;s.principal+=cost;s.supplier_paid+=cost;request.amount=cost;s.receipts.push_back(request);refresh(s);return commit(std::move(s),cost);
}
Result PrivateDevelopmentLedger::consume(std::uint64_t id,std::uint64_t event,double units,std::uint64_t epoch){
 R request;request.kind=K::Consumption;request.id=event;request.order_id=id;request.epoch=epoch;request.units=units;
 if(const auto* old=receipt(state_,request.kind,event))return duplicate(*old,request);
 if(!event||!std::isfinite(units)||units<=0)return fail(E::InvalidInput);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);auto* o=order(s,id);if(!o)return fail(E::UnknownOrder);
 if(o->cancelled)return fail(E::Cancelled);if(units>o->delivered_units-o->consumed_units)return fail(E::InsufficientInventory);
 o->consumed_units+=units;s.receipts.push_back(request);refresh(s);return commit(std::move(s));
}
Result PrivateDevelopmentLedger::cancel(std::uint64_t id,std::uint64_t epoch){
 if(const auto* o=find_order(id);o&&o->cancelled)return o->cancel_epoch==epoch?Result{false,true,E::None,0}:fail(E::DuplicateConflict);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);auto* o=order(s,id);if(!o)return fail(E::UnknownOrder);
 const auto released=(o->requested_units-o->delivered_units)*o->unit_price;
 o->cancelled_units=o->requested_units-o->delivered_units;o->cancelled=true;o->cancel_epoch=epoch;R r;r.kind=K::Cancellation;r.id=id;r.order_id=id;r.epoch=epoch;r.units=o->cancelled_units;r.amount=released;s.receipts.push_back(r);refresh(s);return commit(std::move(s),released);
}
Result PrivateDevelopmentLedger::accrue(std::uint64_t epoch){
 if(!state_.initialized)return fail(E::NotConfigured);if(epoch==state_.interest_epoch)return {false,true,E::None,0};
 auto s=state_;const auto before=s.unpaid_interest;if(auto e=advance(s,epoch);e!=E::None)return fail(e);const auto amount=s.unpaid_interest-before;return commit(std::move(s),amount);
}
Result PrivateDevelopmentLedger::receive_business_surplus(std::uint64_t event,double amount,std::uint64_t epoch){
 R request;request.kind=K::BusinessSurplus;request.id=event;request.epoch=epoch;request.requested_amount=amount;request.amount=amount;
 if(const auto* old=receipt(state_,request.kind,event))return duplicate(*old,request);
 if(!event||!nonnegative(amount))return fail(E::InvalidInput);
 for(const auto& r:state_.receipts)if(r.kind==K::BusinessSurplus&&r.epoch==epoch)return fail(E::DuplicateConflict);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);s.cash+=amount;s.business_surplus_received+=amount;s.receipts.push_back(request);return commit(std::move(s),amount);
}
Result PrivateDevelopmentLedger::repay(std::uint64_t event,double maximum,std::uint64_t epoch){
 R request;request.kind=K::Repayment;request.id=event;request.epoch=epoch;request.requested_amount=maximum;
 if(const auto* old=receipt(state_,request.kind,event))return duplicate(*old,request);
 if(!event||!nonnegative(maximum))return fail(E::InvalidInput);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);
 const auto paid=paid_parts(s.principal,s.unpaid_interest,s.cash,maximum);request.amount=paid.amount;request.interest_paid=paid.interest;request.principal_paid=paid.principal;
 s.cash-=request.amount;s.unpaid_interest-=request.interest_paid;s.principal-=request.principal_paid;s.interest_paid+=request.interest_paid;s.principal_repaid+=request.principal_paid;
 s.receipts.push_back(request);return commit(std::move(s),request.amount);
}
Result PrivateDevelopmentLedger::withdraw_cash(std::uint64_t event,double maximum,std::uint64_t epoch){
 R request;request.kind=K::CashWithdrawal;request.id=event;request.epoch=epoch;request.requested_amount=maximum;
 if(const auto* old=receipt(state_,request.kind,event))return duplicate(*old,request);
 if(!event||!nonnegative(maximum))return fail(E::InvalidInput);
 auto s=state_;if(auto e=advance(s,epoch);e!=E::None)return fail(e);request.amount=std::min(maximum,s.cash);s.cash-=request.amount;s.cash_withdrawn+=request.amount;s.receipts.push_back(request);return commit(std::move(s),request.amount);
}
const O* PrivateDevelopmentLedger::find_order(std::uint64_t id) const noexcept{return order(state_,id);}
double PrivateDevelopmentLedger::delivered_units_for_month(std::uint64_t epoch) const noexcept{
 double units=0;for(const auto& r:state_.receipts)if(r.kind==K::Delivery&&r.epoch==epoch)units+=r.units;return units;
}
bool PrivateDevelopmentLedger::validate_state(const S& s,std::string* error){
 const auto bad=[&](const char* text){if(error)*error=text;return false;};
 if(s.orders.size()>max_private_development_orders||s.receipts.size()>max_private_development_receipts)return bad("developer record budget exceeded");
 if(!nonnegative(s.terms.principal_limit)||!nonnegative(s.terms.annual_interest_rate)||s.terms.annual_interest_rate>1)return bad("invalid developer terms");
 for(auto n:{s.principal,s.unpaid_interest,s.reserved,s.inventory_units,s.cash,s.supplier_paid,s.principal_repaid,s.interest_paid,s.interest_accrued,s.business_surplus_received,s.cash_withdrawn})if(!nonnegative(n))return bad("invalid developer balance");
 if(!s.initialized&&(!s.orders.empty()||!s.receipts.empty()||s.terms.principal_limit!=0||s.interest_epoch!=0||s.principal||s.unpaid_interest||s.reserved||s.inventory_units||s.cash||s.supplier_paid||s.principal_repaid||s.interest_paid||s.interest_accrued||s.business_surplus_received||s.cash_withdrawn))return bad("unconfigured developer has activity");
 if(s.principal+s.reserved>s.terms.principal_limit)return bad("developer credit cap exceeded");
 std::unordered_map<std::uint64_t,std::size_t> indices;double reserved=0,inventory=0;
 std::size_t active_orders=0U;
 for(std::size_t i=0;i<s.orders.size();++i){const auto& o=s.orders[i];
  if(!o.id||!indices.emplace(o.id,i).second||!o.owner.parcel_id||!o.owner.building_id||o.reserved_epoch>s.interest_epoch)return bad("invalid developer order identity");
  if(!std::isfinite(o.requested_units)||o.requested_units<=0||!std::isfinite(o.unit_price)||o.unit_price<=0||(!std::isfinite(o.requested_units*o.unit_price)||o.requested_units*o.unit_price<=0)||!nonnegative(o.delivered_units)||!nonnegative(o.consumed_units)||!nonnegative(o.cancelled_units))return bad("invalid developer quantities");
  if(o.delivered_units+o.cancelled_units>o.requested_units||o.consumed_units>o.delivered_units)return bad("developer quantity overdraw");
  if(o.cancelled?o.cancel_epoch<o.reserved_epoch||o.cancel_epoch>s.interest_epoch||!close(o.cancelled_units,o.requested_units-o.delivered_units):o.cancelled_units!=0||o.cancel_epoch!=0)return bad("invalid developer cancellation");
  if(active_order(o)&&++active_orders>max_active_private_development_orders)return bad("active developer order budget exceeded");
  reserved+=(o.requested_units-o.delivered_units-o.cancelled_units)*o.unit_price;inventory+=o.delivered_units-o.consumed_units;
 }
 double paid=0,repaid=0,interest_paid=0,surplus=0,withdrawn=0,cash=0,principal=0,interest=0,accrued=0,all_units=0,open_credit=0;std::uint64_t epoch=0;
 std::array<std::unordered_set<std::uint64_t>,7> receipt_ids;std::unordered_set<std::uint64_t> surplus_epochs;
 std::vector<double> delivered(s.orders.size()),consumed(s.orders.size()),pending(s.orders.size());
 std::vector<bool> created(s.orders.size()),cancelled(s.orders.size());
 for(const auto& r:s.receipts){
  if(!r.id||r.epoch<epoch||r.epoch>s.interest_epoch||static_cast<unsigned>(r.kind)>static_cast<unsigned>(K::Cancellation))return bad("invalid developer receipt identity/time");
  if(!receipt_ids[static_cast<unsigned>(r.kind)].insert(r.id).second)return bad("duplicate developer receipt");
  for(auto n:{r.units,r.requested_amount,r.amount,r.principal_paid,r.interest_paid})if(!nonnegative(n))return bad("invalid developer receipt amount");
  const auto additional=principal*s.terms.annual_interest_rate/12.0*static_cast<double>(r.epoch-epoch);interest+=additional;accrued+=additional;epoch=r.epoch;
  if(!nonnegative(interest)||!nonnegative(accrued))return bad("developer interest overflow");
  if(r.kind==K::Reservation||r.kind==K::Cancellation||r.kind==K::Delivery||r.kind==K::Consumption){
   const auto found=indices.find(r.order_id);if(found==indices.end())return bad("unknown developer receipt order");
   const auto i=found->second;const auto& o=s.orders[i];
   if(r.epoch<o.reserved_epoch||r.principal_paid||r.interest_paid)return bad("invalid developer physical receipt");
   if(r.kind==K::Reservation){
    if(created[i]||r.id!=o.id||r.epoch!=o.reserved_epoch||r.observed_tick||r.units!=o.requested_units||r.requested_amount!=o.unit_price||r.amount!=r.units*o.unit_price||interest>0)return bad("invalid developer reservation receipt");
    created[i]=true;pending[i]=r.units;open_credit+=r.amount;
   }else{
    if(!created[i]||cancelled[i]||r.requested_amount)return bad("developer receipt on inactive order");
    if(r.kind==K::Cancellation){
     if(r.id!=o.id||!o.cancelled||r.epoch!=o.cancel_epoch||r.observed_tick||!close(r.units,pending[i])||r.amount!=r.units*o.unit_price)return bad("invalid developer cancellation receipt");
     cancelled[i]=true;open_credit-=r.amount;pending[i]=0;
    }else if(r.kind==K::Delivery){
     if(r.units<=0||r.units>pending[i]||r.amount<=0||interest>0||r.observed_tick<o.owner.delivery_ready_tick||r.amount!=r.units*o.unit_price)return bad("invalid paid developer delivery");
     pending[i]-=r.units;open_credit-=r.amount;paid+=r.amount;principal+=r.amount;delivered[i]+=r.units;all_units+=r.units;
     if(!std::isfinite(all_units))return bad("developer shipment count overflow");
    }else{
     if(r.units<=0||r.amount||r.observed_tick||r.units>delivered[i]-consumed[i])return bad("invalid developer consumption receipt");consumed[i]+=r.units;
    }
   }
  }else{
   if(r.order_id||r.units||r.observed_tick)return bad("invalid developer financial receipt");
   if(r.kind==K::BusinessSurplus){
    if(!surplus_epochs.insert(r.epoch).second)return bad("duplicate monthly developer settlement");
    if(r.amount!=r.requested_amount||r.principal_paid||r.interest_paid)return bad("invalid actual developer cash receipt");surplus+=r.amount;cash+=r.amount;
   }else if(r.kind==K::Repayment){
    const auto payment_parts=paid_parts(principal,interest,cash,r.requested_amount);
    if(!close(r.amount,payment_parts.amount)||!close(r.interest_paid,payment_parts.interest)||!close(r.principal_paid,payment_parts.principal)||r.amount!=r.interest_paid+r.principal_paid)return bad("developer repayment lacks cash/debt");
    cash-=r.amount;principal-=r.principal_paid;interest-=r.interest_paid;repaid+=r.principal_paid;interest_paid+=r.interest_paid;
   }else{
    if(r.principal_paid||r.interest_paid||r.amount!=std::min(r.requested_amount,cash))return bad("developer cash withdrawal lacks cash");cash-=r.amount;withdrawn+=r.amount;
   }
  }
  if(!std::isfinite(open_credit)||!std::isfinite(principal)||principal+open_credit>s.terms.principal_limit&&!close(principal+open_credit,s.terms.principal_limit))return bad("historical developer credit cap exceeded");
 }
 for(std::size_t i=0;i<s.orders.size();++i)if(!created[i]||cancelled[i]!=s.orders[i].cancelled||!close(delivered[i],s.orders[i].delivered_units)||!close(consumed[i],s.orders[i].consumed_units))return bad("developer order/receipt mismatch");
 const auto additional=principal*s.terms.annual_interest_rate/12.0*static_cast<double>(s.interest_epoch-epoch);interest+=additional;accrued+=additional;
 if(!close(s.reserved,reserved)||!close(s.reserved,open_credit)||!close(s.inventory_units,inventory)||!close(s.supplier_paid,paid)||!close(s.principal_repaid,repaid)||!close(s.interest_paid,interest_paid)||!close(s.business_surplus_received,surplus)||!close(s.cash_withdrawn,withdrawn)||!close(s.cash,cash)||!close(s.principal,principal)||!close(s.unpaid_interest,interest)||!close(s.interest_accrued,accrued))return bad("developer accounting mismatch");
 return true;
}
bool PrivateDevelopmentLedger::validate_invariants(std::string* e) const{return validate_state(state_,e);}
bool PrivateDevelopmentLedger::restore_persistent_state(const S& s,std::string* e){if(!validate_state(s,e))return false;auto candidate=s;state_=std::move(candidate);return true;}
std::uint64_t PrivateDevelopmentLedger::state_hash() const noexcept{
 std::uint64_t h=1469598103934665603ULL;const auto u=[&](std::uint64_t v){for(unsigned i=0;i<8;++i){h^=v&255U;h*=1099511628211ULL;v>>=8;}};const auto d=[&](double v){u(std::bit_cast<std::uint64_t>(v));};
 const auto& s=state_;u(s.initialized);d(s.terms.principal_limit);d(s.terms.annual_interest_rate);u(s.interest_epoch);
 for(auto n:{s.principal,s.unpaid_interest,s.reserved,s.inventory_units,s.cash,s.supplier_paid,s.principal_repaid,s.interest_paid,s.interest_accrued,s.business_surplus_received,s.cash_withdrawn})d(n);
 u(s.orders.size());for(const auto& o:s.orders){u(o.id);u(o.owner.parcel_id);u(o.owner.parcel_generation);u(o.owner.building_id);u(o.owner.building_generation);u(o.owner.delivery_ready_tick);u(o.reserved_epoch);for(auto n:{o.requested_units,o.unit_price,o.delivered_units,o.consumed_units,o.cancelled_units})d(n);u(o.cancelled);u(o.cancel_epoch);}
 u(s.receipts.size());for(const auto& r:s.receipts){u(static_cast<unsigned>(r.kind));u(r.id);u(r.order_id);u(r.epoch);u(r.observed_tick);for(auto n:{r.units,r.requested_amount,r.amount,r.principal_paid,r.interest_paid})d(n);}return h;
}
} // namespace metroplex::building
