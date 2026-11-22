#include "engine/building/private_development_ledger.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>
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
bool active_order(const O& order) noexcept {
 return !order.cancelled && order.consumed_units < order.requested_units;
}
bool settled_order(const O& order) noexcept {
 return !active_order(order) && close(order.delivered_units, order.consumed_units);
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
}
void PrivateDevelopmentLedger::rebuild_indices(){
 order_index_.clear();
 order_index_.reserve(state_.orders.size());
 active_order_count_=0U;
 for(std::size_t i=0;i<state_.orders.size();++i){
  order_index_.emplace(state_.orders[i].id,i);
  if(active_order(state_.orders[i]))++active_order_count_;
 }
 for(auto& map:receipt_index_)map.clear();
 surplus_epochs_.clear();
 for(std::size_t i=0;i<state_.receipts.size();++i){
  const auto& r=state_.receipts[i];
  receipt_index_[static_cast<unsigned>(r.kind)].emplace(r.id,i);
  if(r.kind==K::BusinessSurplus)surplus_epochs_.insert(r.epoch);
 }
}
void PrivateDevelopmentLedger::compact_settled_records(){
 const auto current_epoch=state_.interest_epoch;
 std::unordered_map<std::uint64_t,std::uint64_t> max_order_epoch;
 max_order_epoch.reserve(state_.orders.size());
 for(const auto& o:state_.orders){
  max_order_epoch.emplace(o.id,o.cancelled?std::max(o.reserved_epoch,o.cancel_epoch):o.reserved_epoch);
 }
 for(const auto& r:state_.receipts){
  if(r.kind==K::Reservation||r.kind==K::Cancellation||r.kind==K::Delivery||r.kind==K::Consumption){
   if(const auto it=max_order_epoch.find(r.order_id);it!=max_order_epoch.end()){
    it->second=std::max(it->second,r.epoch);
   }
  }
 }
 // Archive only a clean chronological prefix [archived.epoch, cutoff_epoch) in
 // which every order has fully settled and has no receipts at or after cutoff.
 // That keeps archived principal, cash, and interest exact across mixed active
 // and settled orders in validate_state().
 std::uint64_t cutoff_epoch=current_epoch;
 for(bool changed=true;changed;){
  changed=false;
  for(const auto& o:state_.orders){
   if(o.reserved_epoch>=cutoff_epoch)continue;
   const auto max_it=max_order_epoch.find(o.id);
   const auto last_epoch=max_it!=max_order_epoch.end()?max_it->second:o.reserved_epoch;
   if(!settled_order(o)||last_epoch>=cutoff_epoch){
    cutoff_epoch=o.reserved_epoch;
    changed=true;
   }
  }
 }
 bool mutated=false;
 if(cutoff_epoch>state_.archived.epoch){
  bool has_prefix_work=false;
  for(const auto& o:state_.orders)if(o.reserved_epoch<cutoff_epoch){has_prefix_work=true;break;}
  if(!has_prefix_work){
   for(const auto& r:state_.receipts)if(r.epoch<cutoff_epoch){has_prefix_work=true;break;}
  }
  if(has_prefix_work){
   const double monthly_rate=state_.terms.annual_interest_rate/12.0;
   std::uint64_t epoch_cursor=state_.archived.epoch;
   double running_principal=state_.archived.supplier_paid-state_.archived.principal_repaid;
   double accrued=state_.archived.interest_accrued;
   std::erase_if(state_.orders,[&](const O& o){return o.reserved_epoch<cutoff_epoch;});
   std::erase_if(state_.receipts,[&](const R& r){
    if(r.epoch>=cutoff_epoch)return false;
    accrued+=running_principal*monthly_rate*static_cast<double>(r.epoch-epoch_cursor);
    epoch_cursor=r.epoch;
    if(r.kind==K::Delivery){
     running_principal+=r.amount;
     state_.archived.supplier_paid+=r.amount;
    }else if(r.kind==K::BusinessSurplus){
     state_.archived.business_surplus_received+=r.amount;
    }else if(r.kind==K::Repayment){
     running_principal-=r.principal_paid;
     state_.archived.principal_repaid+=r.principal_paid;
     state_.archived.interest_paid+=r.interest_paid;
    }else if(r.kind==K::CashWithdrawal){
     state_.archived.cash_withdrawn+=r.amount;
    }
    return true;
   });
   accrued+=running_principal*monthly_rate*static_cast<double>(cutoff_epoch-epoch_cursor);
   state_.archived.interest_accrued=std::max(0.0,accrued);
   state_.archived.epoch=cutoff_epoch;
   mutated=true;
  }
 }
 if(state_.orders.size()>=max_private_development_orders||state_.receipts.size()>=max_private_development_receipts){
  std::unordered_set<std::uint64_t> prune_cancelled_ids;
  for(const auto& o:state_.orders){
   if(o.cancelled&&settled_order(o)&&o.delivered_units==0.0&&o.cancel_epoch<current_epoch){
    prune_cancelled_ids.insert(o.id);
   }
  }
  if(prune_cancelled_ids.empty()){
   for(const auto& o:state_.orders){
    if(o.cancelled&&settled_order(o)&&o.delivered_units==0.0){
     prune_cancelled_ids.insert(o.id);
    }
   }
  }
  if(!prune_cancelled_ids.empty()){
   std::erase_if(state_.orders,[&](const O& o){return prune_cancelled_ids.contains(o.id);});
   std::erase_if(state_.receipts,[&](const R& r){
    return (r.kind==K::Reservation||r.kind==K::Cancellation||r.kind==K::Delivery||r.kind==K::Consumption)&&
     prune_cancelled_ids.contains(r.order_id);
   });
   mutated=true;
  }
 }
 if(mutated)rebuild_indices();
}
bool PrivateDevelopmentLedger::ensure_order_capacity(){
 if(state_.orders.size()<max_private_development_orders)return true;
 compact_settled_records();
 return state_.orders.size()<max_private_development_orders;
}
bool PrivateDevelopmentLedger::ensure_receipt_capacity(){
 if(state_.receipts.size()<max_private_development_receipts)return true;
 compact_settled_records();
 return state_.receipts.size()<max_private_development_receipts;
}
E PrivateDevelopmentLedger::check_advance(const S& s,std::uint64_t epoch,double& out_interest){
 if(!s.initialized)return E::NotConfigured;
 if(epoch<s.interest_epoch)return E::EpochRollback;
 const auto interest=s.principal*s.terms.annual_interest_rate/12.0*static_cast<double>(epoch-s.interest_epoch);
 if(!nonnegative(interest)||!std::isfinite(s.interest_accrued+interest)||!std::isfinite(s.unpaid_interest+interest))return E::InvalidInput;
 out_interest=interest;
 return E::None;
}
void PrivateDevelopmentLedger::apply_advance(S& s,std::uint64_t epoch,double interest){
 s.interest_accrued+=interest;s.unpaid_interest+=interest;s.interest_epoch=epoch;
}
Result PrivateDevelopmentLedger::configure(PrivateDevelopmentTerms terms,std::uint64_t first_month){
 if(!nonnegative(terms.principal_limit)||!nonnegative(terms.annual_interest_rate)||terms.annual_interest_rate>1)return fail(E::InvalidInput);
 if(state_.initialized)return state_.terms.principal_limit==terms.principal_limit&&state_.terms.annual_interest_rate==terms.annual_interest_rate?
 Result{false,true,E::None,0}:fail(E::AlreadyConfigured);
 state_.initialized=true;state_.terms=terms;state_.interest_epoch=first_month;
 return {true,false,E::None,0};
}
Result PrivateDevelopmentLedger::reserve(std::uint64_t id,PrivateDevelopmentOwner owner_ref,double units,double price,std::uint64_t epoch){
 if(const auto* old=find_order(id))return owner_equal(old->owner,owner_ref)&&old->requested_units==units&&old->unit_price==price&&old->reserved_epoch==epoch?
 Result{false,true,E::None,units*price}:fail(E::DuplicateConflict);
 if(!id||!owner_ref.parcel_id||!owner_ref.building_id||!std::isfinite(units)||units<=0||!std::isfinite(price)||price<=0||(!std::isfinite(units*price)||units*price<=0))return fail(E::InvalidInput);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 if(state_.unpaid_interest+interest>0)return fail(E::InterestPastDue);
 if(active_order_count_>=max_active_private_development_orders)return fail(E::StorageLimit);
 const auto cost=units*price;
 if(cost>state_.terms.principal_limit-state_.principal-state_.reserved)return fail(E::CreditLimit);
 if(!ensure_order_capacity()||!ensure_receipt_capacity())return fail(E::StorageLimit);
 apply_advance(state_,epoch,interest);
 O o;o.id=id;o.owner=owner_ref;o.reserved_epoch=epoch;o.requested_units=units;o.unit_price=price;
 order_index_.emplace(id,state_.orders.size());
 state_.orders.push_back(o);
 ++active_order_count_;
 R r;r.kind=K::Reservation;r.id=id;r.order_id=id;r.epoch=epoch;r.units=units;r.requested_amount=price;r.amount=cost;
 receipt_index_[static_cast<unsigned>(K::Reservation)].emplace(id,state_.receipts.size());
 state_.receipts.push_back(r);
 state_.reserved+=cost;
 return {true,false,E::None,cost};
}
Result PrivateDevelopmentLedger::deliver(std::uint64_t id,std::uint64_t event,double units,std::uint64_t epoch,std::uint64_t tick){
 R request;request.kind=K::Delivery;request.id=event;request.order_id=id;request.epoch=epoch;request.observed_tick=tick;request.units=units;
 const auto& del_map=receipt_index_[static_cast<unsigned>(K::Delivery)];
 if(const auto it=del_map.find(event);it!=del_map.end())return duplicate(state_.receipts[it->second],request);
 if(!event||!std::isfinite(units)||units<=0)return fail(E::InvalidInput);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 const auto ord_it=order_index_.find(id);
 if(ord_it==order_index_.end())return fail(E::UnknownOrder);
 auto& o=state_.orders[ord_it->second];
 if(o.cancelled)return fail(E::Cancelled);
 if(state_.unpaid_interest+interest>0)return fail(E::InterestPastDue);
 if(tick<o.owner.delivery_ready_tick)return fail(E::DeliveryNotReady);
 if(units>o.requested_units-o.delivered_units-o.cancelled_units)return fail(E::InsufficientReservation);
 const auto cost=units*o.unit_price;
 if(!std::isfinite(cost)||cost<=0)return fail(E::InvalidInput);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 // Compacting may shift order indices; re-lookup by id.
 auto& target=state_.orders[order_index_.at(id)];
 apply_advance(state_,epoch,interest);
 target.delivered_units+=units;
 state_.principal+=cost;
 state_.supplier_paid+=cost;
 state_.reserved=std::max(0.0,state_.reserved-cost);
 state_.inventory_units+=units;
 request.amount=cost;
 receipt_index_[static_cast<unsigned>(K::Delivery)].emplace(event,state_.receipts.size());
 state_.receipts.push_back(request);
 return {true,false,E::None,cost};
}
Result PrivateDevelopmentLedger::consume(std::uint64_t id,std::uint64_t event,double units,std::uint64_t epoch){
 R request;request.kind=K::Consumption;request.id=event;request.order_id=id;request.epoch=epoch;request.units=units;
 const auto& con_map=receipt_index_[static_cast<unsigned>(K::Consumption)];
 if(const auto it=con_map.find(event);it!=con_map.end())return duplicate(state_.receipts[it->second],request);
 if(!event||!std::isfinite(units)||units<=0)return fail(E::InvalidInput);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 const auto ord_it=order_index_.find(id);
 if(ord_it==order_index_.end())return fail(E::UnknownOrder);
 const auto& o=state_.orders[ord_it->second];
 if(o.cancelled)return fail(E::Cancelled);
 if(units>o.delivered_units-o.consumed_units)return fail(E::InsufficientInventory);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 auto& target=state_.orders[order_index_.at(id)];
 const bool was_active=active_order(target);
 apply_advance(state_,epoch,interest);
 target.consumed_units+=units;
 if(was_active&&!active_order(target))--active_order_count_;
 state_.inventory_units=std::max(0.0,state_.inventory_units-units);
 receipt_index_[static_cast<unsigned>(K::Consumption)].emplace(event,state_.receipts.size());
 state_.receipts.push_back(request);
 return {true,false,E::None,0};
}
Result PrivateDevelopmentLedger::cancel(std::uint64_t id,std::uint64_t epoch){
 if(const auto* o=find_order(id);o&&o->cancelled)return o->cancel_epoch==epoch?Result{false,true,E::None,0}:fail(E::DuplicateConflict);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 const auto ord_it=order_index_.find(id);
 if(ord_it==order_index_.end())return fail(E::UnknownOrder);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 auto& target=state_.orders[order_index_.at(id)];
 const bool was_active=active_order(target);
 const auto released=(target.requested_units-target.delivered_units)*target.unit_price;
 apply_advance(state_,epoch,interest);
 target.cancelled_units=target.requested_units-target.delivered_units;
 target.cancelled=true;
 target.cancel_epoch=epoch;
 if(was_active)--active_order_count_;
 state_.reserved=std::max(0.0,state_.reserved-released);
 R r;r.kind=K::Cancellation;r.id=id;r.order_id=id;r.epoch=epoch;r.units=target.cancelled_units;r.amount=released;
 receipt_index_[static_cast<unsigned>(K::Cancellation)].emplace(id,state_.receipts.size());
 state_.receipts.push_back(r);
 return {true,false,E::None,released};
}
Result PrivateDevelopmentLedger::accrue(std::uint64_t epoch){
 if(!state_.initialized)return fail(E::NotConfigured);
 if(epoch==state_.interest_epoch)return {false,true,E::None,0};
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 apply_advance(state_,epoch,interest);
 return {true,false,E::None,interest};
}
Result PrivateDevelopmentLedger::receive_business_surplus(std::uint64_t event,double amount,std::uint64_t epoch){
 R request;request.kind=K::BusinessSurplus;request.id=event;request.epoch=epoch;request.requested_amount=amount;request.amount=amount;
 const auto& bs_map=receipt_index_[static_cast<unsigned>(K::BusinessSurplus)];
 if(const auto it=bs_map.find(event);it!=bs_map.end())return duplicate(state_.receipts[it->second],request);
 if(!event||!nonnegative(amount))return fail(E::InvalidInput);
 if(surplus_epochs_.contains(epoch))return fail(E::DuplicateConflict);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 apply_advance(state_,epoch,interest);
 state_.cash+=amount;
 state_.business_surplus_received+=amount;
 surplus_epochs_.insert(epoch);
 receipt_index_[static_cast<unsigned>(K::BusinessSurplus)].emplace(event,state_.receipts.size());
 state_.receipts.push_back(request);
 return {true,false,E::None,amount};
}
Result PrivateDevelopmentLedger::repay(std::uint64_t event,double maximum,std::uint64_t epoch){
 R request;request.kind=K::Repayment;request.id=event;request.epoch=epoch;request.requested_amount=maximum;
 const auto& rep_map=receipt_index_[static_cast<unsigned>(K::Repayment)];
 if(const auto it=rep_map.find(event);it!=rep_map.end())return duplicate(state_.receipts[it->second],request);
 if(!event||!nonnegative(maximum))return fail(E::InvalidInput);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 apply_advance(state_,epoch,interest);
 const auto paid=paid_parts(state_.principal,state_.unpaid_interest,state_.cash,maximum);
 request.amount=paid.amount;request.interest_paid=paid.interest;request.principal_paid=paid.principal;
 state_.cash-=request.amount;
 state_.unpaid_interest-=request.interest_paid;
 state_.principal-=request.principal_paid;
 state_.interest_paid+=request.interest_paid;
 state_.principal_repaid+=request.principal_paid;
 receipt_index_[static_cast<unsigned>(K::Repayment)].emplace(event,state_.receipts.size());
 state_.receipts.push_back(request);
 return {true,false,E::None,request.amount};
}
Result PrivateDevelopmentLedger::withdraw_cash(std::uint64_t event,double maximum,std::uint64_t epoch){
 R request;request.kind=K::CashWithdrawal;request.id=event;request.epoch=epoch;request.requested_amount=maximum;
 const auto& cw_map=receipt_index_[static_cast<unsigned>(K::CashWithdrawal)];
 if(const auto it=cw_map.find(event);it!=cw_map.end())return duplicate(state_.receipts[it->second],request);
 if(!event||!nonnegative(maximum))return fail(E::InvalidInput);
 double interest=0;
 if(auto e=check_advance(state_,epoch,interest);e!=E::None)return fail(e);
 if(!ensure_receipt_capacity())return fail(E::StorageLimit);
 apply_advance(state_,epoch,interest);
 request.amount=std::min(maximum,state_.cash);
 state_.cash-=request.amount;
 state_.cash_withdrawn+=request.amount;
 receipt_index_[static_cast<unsigned>(K::CashWithdrawal)].emplace(event,state_.receipts.size());
 state_.receipts.push_back(request);
 return {true,false,E::None,request.amount};
}
const O* PrivateDevelopmentLedger::find_order(std::uint64_t id) const noexcept{
 const auto it=order_index_.find(id);
 return it!=order_index_.end()?&state_.orders[it->second]:nullptr;
}
double PrivateDevelopmentLedger::delivered_units_for_month(std::uint64_t epoch) const noexcept{
 double units=0;for(const auto& r:state_.receipts)if(r.kind==K::Delivery&&r.epoch==epoch)units+=r.units;return units;
}
bool PrivateDevelopmentLedger::validate_state(const S& s,std::string* error){
 const auto bad=[&](const char* text){if(error)*error=text;return false;};
 if(s.orders.size()>max_private_development_orders||s.receipts.size()>max_private_development_receipts)return bad("developer record budget exceeded");
 if(!nonnegative(s.terms.principal_limit)||!nonnegative(s.terms.annual_interest_rate)||s.terms.annual_interest_rate>1)return bad("invalid developer terms");
 for(auto n:{s.principal,s.unpaid_interest,s.reserved,s.inventory_units,s.cash,s.supplier_paid,s.principal_repaid,s.interest_paid,s.interest_accrued,s.business_surplus_received,s.cash_withdrawn})if(!nonnegative(n))return bad("invalid developer balance");
 if(s.archived.epoch>s.interest_epoch)return bad("invalid archived developer epoch");
 for(auto n:{s.archived.supplier_paid,s.archived.principal_repaid,s.archived.interest_paid,s.archived.interest_accrued,s.archived.business_surplus_received,s.archived.cash_withdrawn})if(!nonnegative(n))return bad("invalid archived developer balance");
 const double archived_principal=s.archived.supplier_paid-s.archived.principal_repaid;
 const double archived_cash=s.archived.business_surplus_received-s.archived.principal_repaid-s.archived.interest_paid-s.archived.cash_withdrawn;
 if(!nonnegative(archived_principal)||!nonnegative(archived_cash))return bad("invalid archived developer net balance");
 if(!s.initialized&&(!s.orders.empty()||!s.receipts.empty()||s.terms.principal_limit!=0||s.interest_epoch!=0||s.principal||s.unpaid_interest||s.reserved||s.inventory_units||s.cash||s.supplier_paid||s.principal_repaid||s.interest_paid||s.interest_accrued||s.business_surplus_received||s.cash_withdrawn||s.archived.epoch||s.archived.supplier_paid||s.archived.principal_repaid||s.archived.interest_paid||s.archived.interest_accrued||s.archived.business_surplus_received||s.archived.cash_withdrawn))return bad("unconfigured developer has activity");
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
 const double monthly_rate=s.terms.annual_interest_rate/12.0;
 const auto archived_interest_at=[&](std::uint64_t target_epoch){
  if(target_epoch<s.archived.epoch)return 0.0;
  return s.archived.interest_accrued+archived_principal*monthly_rate*static_cast<double>(target_epoch-s.archived.epoch)-s.archived.interest_paid;
 };
 const auto archived_principal_at=[&](std::uint64_t target_epoch){
  return target_epoch>=s.archived.epoch?archived_principal:0.0;
 };
 const auto archived_cash_at=[&](std::uint64_t target_epoch){
  return target_epoch>=s.archived.epoch?archived_cash:0.0;
 };
 double paid=0,repaid=0,interest_paid=0,surplus=0,withdrawn=0,cash=0,principal=0,interest=0,accrued=0,all_units=0,open_credit=0;std::uint64_t epoch=0;
 std::array<std::unordered_set<std::uint64_t>,7> receipt_ids;std::unordered_set<std::uint64_t> surplus_epochs;
 std::vector<double> delivered(s.orders.size()),consumed(s.orders.size()),pending(s.orders.size());
 std::vector<bool> created(s.orders.size()),cancelled(s.orders.size());
 for(const auto& r:s.receipts){
  if(!r.id||r.epoch<epoch||r.epoch>s.interest_epoch||static_cast<unsigned>(r.kind)>static_cast<unsigned>(K::Cancellation))return bad("invalid developer receipt identity/time");
  if(!receipt_ids[static_cast<unsigned>(r.kind)].insert(r.id).second)return bad("duplicate developer receipt");
  for(auto n:{r.units,r.requested_amount,r.amount,r.principal_paid,r.interest_paid})if(!nonnegative(n))return bad("invalid developer receipt amount");
  const auto additional=principal*monthly_rate*static_cast<double>(r.epoch-epoch);interest+=additional;accrued+=additional;epoch=r.epoch;
  const double total_interest_now=interest+archived_interest_at(r.epoch);
  const double total_accrued_now=accrued+(r.epoch>=s.archived.epoch?s.archived.interest_accrued+archived_principal*monthly_rate*static_cast<double>(r.epoch-s.archived.epoch):0.0);
  if(!std::isfinite(total_interest_now)||total_interest_now<-1.0e-9||!std::isfinite(total_accrued_now)||total_accrued_now<-1.0e-9)return bad("developer interest overflow");
  if(r.kind==K::Reservation||r.kind==K::Cancellation||r.kind==K::Delivery||r.kind==K::Consumption){
   const auto found=indices.find(r.order_id);if(found==indices.end())return bad("unknown developer receipt order");
   const auto i=found->second;const auto& o=s.orders[i];
   if(r.epoch<o.reserved_epoch||r.principal_paid||r.interest_paid)return bad("invalid developer physical receipt");
   if(r.kind==K::Reservation){
    if(created[i]||r.id!=o.id||r.epoch!=o.reserved_epoch||r.observed_tick||r.units!=o.requested_units||r.requested_amount!=o.unit_price||r.amount!=r.units*o.unit_price||total_interest_now>1.0e-9)return bad("invalid developer reservation receipt");
    created[i]=true;pending[i]=r.units;open_credit+=r.amount;
   }else{
    if(!created[i]||cancelled[i]||r.requested_amount)return bad("developer receipt on inactive order");
    if(r.kind==K::Cancellation){
     if(r.id!=o.id||!o.cancelled||r.epoch!=o.cancel_epoch||r.observed_tick||!close(r.units,pending[i])||r.amount!=r.units*o.unit_price)return bad("invalid developer cancellation receipt");
     cancelled[i]=true;open_credit-=r.amount;pending[i]=0;
    }else if(r.kind==K::Delivery){
     if(r.units<=0||r.units>pending[i]||r.amount<=0||total_interest_now>1.0e-9||r.observed_tick<o.owner.delivery_ready_tick||r.amount!=r.units*o.unit_price)return bad("invalid paid developer delivery");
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
    const double total_principal=principal+archived_principal_at(r.epoch);
    const double total_cash=cash+archived_cash_at(r.epoch);
    const auto payment_parts=paid_parts(total_principal,std::max(0.0,total_interest_now),total_cash,r.requested_amount);
    if(!close(r.amount,payment_parts.amount)||!close(r.interest_paid,payment_parts.interest)||!close(r.principal_paid,payment_parts.principal)||r.amount!=r.interest_paid+r.principal_paid)return bad("developer repayment lacks cash/debt");
    cash-=r.amount;principal-=r.principal_paid;interest-=r.interest_paid;repaid+=r.principal_paid;interest_paid+=r.interest_paid;
   }else{
    const double total_cash=cash+archived_cash_at(r.epoch);
    if(r.principal_paid||r.interest_paid||!close(r.amount,std::min(r.requested_amount,total_cash)))return bad("developer cash withdrawal lacks cash");cash-=r.amount;withdrawn+=r.amount;
   }
  }
  const double total_principal_now=principal+archived_principal_at(r.epoch);
  if(!std::isfinite(open_credit)||!std::isfinite(total_principal_now)||total_principal_now<-1.0e-9||(total_principal_now+open_credit>s.terms.principal_limit&&!close(total_principal_now+open_credit,s.terms.principal_limit)))return bad("historical developer credit cap exceeded");
 }
 for(std::size_t i=0;i<s.orders.size();++i)if(!created[i]||cancelled[i]!=s.orders[i].cancelled||!close(delivered[i],s.orders[i].delivered_units)||!close(consumed[i],s.orders[i].consumed_units))return bad("developer order/receipt mismatch");
 const auto additional=principal*monthly_rate*static_cast<double>(s.interest_epoch-epoch);interest+=additional;accrued+=additional;
 const double archived_accrued=s.archived.interest_accrued+archived_principal*monthly_rate*static_cast<double>(s.interest_epoch-s.archived.epoch);
 paid+=s.archived.supplier_paid;repaid+=s.archived.principal_repaid;interest_paid+=s.archived.interest_paid;
 surplus+=s.archived.business_surplus_received;withdrawn+=s.archived.cash_withdrawn;
 principal+=archived_principal;cash+=archived_cash;accrued+=archived_accrued;interest+=s.archived.interest_accrued+archived_principal*monthly_rate*static_cast<double>(s.interest_epoch-s.archived.epoch)-s.archived.interest_paid;
 const auto close_scaled=[&](double a,double b,double scale){
  return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=64.0*std::numeric_limits<double>::epsilon()*std::max({1.0,std::abs(a),std::abs(b),std::abs(scale)});
 };
 if(!close_scaled(s.reserved,reserved,s.supplier_paid))return bad("developer accounting mismatch: reserved");
 if(!close_scaled(s.reserved,open_credit,s.supplier_paid))return bad("developer accounting mismatch: open_credit");
 if(!close(s.inventory_units,inventory))return bad("developer accounting mismatch: inventory");
 if(!close(s.supplier_paid,paid))return bad("developer accounting mismatch: supplier_paid");
 if(!close(s.principal_repaid,repaid))return bad("developer accounting mismatch: principal_repaid");
 if(!close(s.interest_paid,interest_paid))return bad("developer accounting mismatch: interest_paid");
 if(!close(s.business_surplus_received,surplus))return bad("developer accounting mismatch: surplus");
 if(!close(s.cash_withdrawn,withdrawn))return bad("developer accounting mismatch: withdrawn");
 if(!close_scaled(s.cash,cash,s.business_surplus_received))return bad("developer accounting mismatch: cash");
 if(!close_scaled(s.principal,principal,s.supplier_paid))return bad("developer accounting mismatch: principal");
 if(!close_scaled(s.unpaid_interest,interest,s.interest_accrued))return bad("developer accounting mismatch: unpaid_interest");
 if(!close(s.interest_accrued,accrued))return bad("developer accounting mismatch: interest_accrued");
 return true;
}
bool PrivateDevelopmentLedger::validate_invariants(std::string* e) const{return validate_state(state_,e);}
bool PrivateDevelopmentLedger::restore_persistent_state(const S& s,std::string* e){
 if(!validate_state(s,e))return false;
 state_=s;
 rebuild_indices();
 return true;
}
std::uint64_t PrivateDevelopmentLedger::state_hash() const noexcept{
 std::uint64_t h=1469598103934665603ULL;const auto u=[&](std::uint64_t v){for(unsigned i=0;i<8;++i){h^=v&255U;h*=1099511628211ULL;v>>=8;}};const auto d=[&](double v){u(std::bit_cast<std::uint64_t>(v));};
 const auto& s=state_;u(s.initialized);d(s.terms.principal_limit);d(s.terms.annual_interest_rate);u(s.interest_epoch);
 for(auto n:{s.principal,s.unpaid_interest,s.reserved,s.inventory_units,s.cash,s.supplier_paid,s.principal_repaid,s.interest_paid,s.interest_accrued,s.business_surplus_received,s.cash_withdrawn})d(n);
 u(s.archived.epoch);for(auto n:{s.archived.supplier_paid,s.archived.principal_repaid,s.archived.interest_paid,s.archived.interest_accrued,s.archived.business_surplus_received,s.archived.cash_withdrawn})d(n);
 u(s.orders.size());for(const auto& o:s.orders){u(o.id);u(o.owner.parcel_id);u(o.owner.parcel_generation);u(o.owner.building_id);u(o.owner.building_generation);u(o.owner.delivery_ready_tick);u(o.reserved_epoch);for(auto n:{o.requested_units,o.unit_price,o.delivered_units,o.consumed_units,o.cancelled_units})d(n);u(o.cancelled);u(o.cancel_epoch);}
 u(s.receipts.size());for(const auto& r:s.receipts){u(static_cast<unsigned>(r.kind));u(r.id);u(r.order_id);u(r.epoch);u(r.observed_tick);for(auto n:{r.units,r.requested_amount,r.amount,r.principal_paid,r.interest_paid})d(n);}return h;
}
} // namespace metroplex::building
