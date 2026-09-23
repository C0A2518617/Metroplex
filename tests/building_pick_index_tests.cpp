#include "engine/ui/building_pick_index.h"
#include "engine/ui/data_visualization.h"
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if(!value)throw std::runtime_error(message); }
void picking() {
    ui::BuildingPickIndex index;
    std::vector<ui::BuildingPickProxy> proxies;
    // More than one BVH leaf, including negative coordinates and rotated bodies.
    for(std::uint64_t i=0;i<40;++i)
        proxies.push_back({{i+1,1},{static_cast<double>(i)*30.-600.,-20.,8.,4.,0.},12.});
    proxies[0].footprint.rotation=std::numbers::pi/2.;
    unsigned samples=0;
    double ground=3.;
    auto sample=[&](double,double){++samples;return ground;};
    require(index.update(proxies,1,sample),"initial index did not build");
    require(samples==40,"initial terrain sampling mismatch");
    const double down[]{0,-1,0};
    const double rotated_hit[]{-600,50,-16.5},rotated_miss[]{-596.5,50,-20};
    auto hit=index.pick(rotated_hit,down);
    require(hit&&hit->id==1,"rotated negative-coordinate body missed");
    require(!index.pick(rotated_miss,down),"AABB broad phase accepted a point outside rotated body");
    require(!index.update(proxies,1,sample)&&samples==40,"unchanged index resampled terrain");
    proxies[0].footprint.center_x=-700;
    proxies[0].building.generation=2;
    require(index.update(proxies,1,sample)&&samples==41,"single move resampled unchanged city");
    require(!index.pick(rotated_hit,down),"moved building left stale pick geometry");
    const double moved[]{-700,50,-20};
    hit=index.pick(moved,down);
    require(hit&&hit->generation==2,"replacement generation was not returned");
    const double horizontal[]{1,0,0},above_old_ground[]{-710,25,-20};
    require(!index.pick(above_old_ground,horizontal),"old terrain accepted an elevated ray");
    ground=20;
    require(index.update(proxies,2,sample)&&samples==81,"terrain revision did not resample city");
    require(index.pick(above_old_ground,horizontal).has_value(),"terrain revision left stale vertical bounds");
    proxies={{ {10,1},{0,0,8,8,0},5 },{{11,1},{0,0,8,8,0},9}};
    index.update(proxies,3,[](double,double){return 0.;});
    const double origin[]{0,20,0};
    require(index.pick(origin,down)->id==11,"pick did not choose nearest surface");
    proxies[0].height=9;
    index.update(proxies,3,[](double,double){return 0.;});
    require(index.pick(origin,down)->id==10,"equal-distance order differs from legacy picking");
    index.update(std::span<const ui::BuildingPickProxy>{},3,[](double,double){return 0.;});
    require(!index.pick(origin,down),"deleted buildings remained pickable");
}
void parcels() {
    ui::ParcelPickIndex index;
    std::vector<building::ParcelRecord> parcels(2);
    parcels[0].id=8;parcels[1].id=9;
    for(auto& parcel:parcels)parcel.footprint={-5,-5,10,10,0};
    index.update(parcels,1);
    require(index.pick(.34,-5)->id==8,"parcel tolerance/order differs from legacy fallback");
    require(!index.pick(.36,-5),"parcel fallback exceeds legacy tolerance");
    parcels.erase(parcels.begin());
    parcels[0].generation=4;
    index.update(parcels,2);
    const auto hit=index.pick(-5,-5);
    require(hit&&hit->id==9&&hit->generation==4,"parcel replacement cache stale");
    parcels[0].footprint.center_x=50;
    index.update(parcels,std::nullopt);
    require(!index.pick(-5,-5),"unknown revision did not inspect mutable parcel geometry");
}
void history() {
    ui::HistoryStore history(2,8),other;
    require(history.revision()!=other.revision(),"new history aliases another cache identity");
    std::array<double,ui::HistoryMetricCount> values{};
    require(history.record_month(0,1950,1,values),"first month rejected");
    auto revision=history.revision();
    require(history.record_month(4,1950,1,values)&&history.revision()==revision,
        "unchanged month invalidates chart serialization");
    values[0]=100;
    require(history.record_month(5,1950,1,values)&&history.revision()!=revision,
        "changed current-month values did not invalidate charts");
    revision=history.revision();
    require(history.record_month(6,1950,2,values)&&history.revision()!=revision,
        "new date with equal values did not invalidate charts");
    revision=history.revision();
    require(!history.record_month(7,1950,0,values)&&history.revision()==revision,
        "invalid month changed chart identity");
    auto saved=history.capture_persistent_state();
    require(history.restore_persistent_state(saved)&&history.revision()!=revision,
        "restore did not invalidate chart cache");
    revision=history.revision();saved.samples[0].month=0;
    require(!history.restore_persistent_state(saved)&&history.revision()==revision,
        "failed restore invalidated unchanged history");
    history.clear();
    require(history.samples().empty()&&history.revision()!=revision,"clear left a stale chart identity");
}
}
int main() {
    try {picking();parcels();history();std::cout<<"Building pick/cache tests passed\n";return 0;}
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
