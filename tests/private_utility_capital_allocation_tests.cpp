#include "engine/economy/aggregate_economy.h"
#include "engine/world/chunk_world.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace e=metroplex::economy;
void require(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(message);
}
bool near(double a,double b) {return std::abs(a-b)<1.e-7;}
struct Observation {double capex=0.0,debt=0.0,materials=0.0,labor=0.0,pending=0.0,operating=0.0;};

Observation fund(std::size_t parts,e::FirmIndustry industry,
                 double current_jobs=20.0,double current_revenue=100.0,
                 double current_cost=20.0,double credit=0.0) {
    metroplex::world::ChunkWorld world({1000U,1U,0xA771U});
    e::AggregateEconomy system(world);
    auto& chunk=system.chunks().front();
    for(auto& firm:chunk.firms) {
        firm.jobs_available=0.0;firm.jobs_filled=0.0;
        firm.revenue=0.0;firm.operating_cost=0.0;
    }
    const auto index=static_cast<std::size_t>(industry);
    auto& utility=chunk.firms[index];
    utility.jobs_available=20.0;utility.jobs_filled=20.0;
    utility.revenue=100.0;utility.operating_cost=20.0;
    chunk.jobs_available=20.0;chunk.jobs_filled=20.0;
    chunk.firm_revenue=100.0;chunk.firm_costs=20.0;
    auto& manufacturing=chunk.sectors[static_cast<std::size_t>(e::Sector::Manufacturing)];
    manufacturing.inventory=100000.0;manufacturing.price=1.0;
    for(auto& cohort:chunk.household_cohorts)cohort.unemployed=1000.0;
    std::vector<e::BuildingTenantInput> buildings(parts);
    for(std::size_t i=0;i<parts;++i) {
        auto& building=buildings[i];
        building.building_id=static_cast<std::uint64_t>(i+1U);
        building.chunk_index=0U;building.floor_area=10000.0/static_cast<double>(parts);
        building.use_shares.fill(0.0);
        const auto use=utility.sector==e::FirmSector::Commercial?1U:
            utility.sector==e::FirmSector::Industrial?2U:4U;
        building.use_shares[use]=1.0;
    }
    // This is the production public allocator, not hand-authored per-tenant
    // finance. A monthly snapshot can subsequently lag current aggregate jobs.
    system.reconcile_building_tenants(buildings);
    double represented_jobs=0.0;
    for(const auto& tenant:system.building_tenants())represented_jobs+=tenant.employment[index];
    require(near(represented_jobs,20.0),"fixture did not allocate full utility employment");
    utility.jobs_filled=current_jobs;utility.jobs_available=std::max(20.0,current_jobs);
    utility.revenue=current_revenue;utility.operating_cost=current_cost;
    auto external=system.external_economy();external.capital_availability=credit;
    system.set_external_economy(external);
    std::vector<e::InfrastructureServiceInput> infrastructure(1);
    infrastructure.front().power_service_ratio=1.0;
    system.set_infrastructure_services(infrastructure);
    std::vector<e::ResidualServiceInput> demand(1);
    demand.front().demand[static_cast<std::size_t>(e::EssentialService::PotableWater)]=10000.0;
    demand.front().demand[static_cast<std::size_t>(e::EssentialService::Sanitation)]=10000.0;
    demand.front().household_income=10000.0;
    demand.front().water_source=10000.0;
    system.set_residual_service_inputs(demand);
    // tick calls the private-utility live update before its later firm stage;
    // the original aggregate finance is the known input to this accounting period.
    (void)system.tick(0U,e::EconomyMode::AllHotReference);
    Observation result{};
    const auto kind=industry==e::FirmIndustry::PrivateWater?
        e::PrivateUtilityKind::Water:e::PrivateUtilityKind::Sanitation;
    std::size_t assets=0U;
    for(const auto& asset:system.private_utility_assets())if(asset.kind==kind) {
        ++assets;result.capex+=asset.last_capex;result.debt+=asset.capital_debt;
        result.materials+=asset.last_materials_used;result.labor+=asset.last_construction_labor;
        result.pending+=asset.pending_capacity;result.operating+=asset.last_operating_capacity;
        require(asset.pending_ready_tick==2400U||asset.pending_capacity==0.0,
            "utility investment bypassed its existing lead time");
    }
    require(assets==parts,"live utility assets did not match allocated tenants");
    require(result.materials<=100000.0&&result.labor<=3000.0,
        "utility investment exceeded physical input resources");
    require(std::isfinite(result.capex)&&std::isfinite(result.debt),"non-finite utility finance");
    return result;
}

int main() try {
    for(auto industry:{e::FirmIndustry::PrivateWater,e::FirmIndustry::PrivateSanitation}) {
        const auto one=fund(1U,industry);
        require(near(one.capex,80.0)&&near(one.debt,0.0),"single tenant finance baseline changed");
        for(auto parts:{2U,5U}) {
            const auto split=fund(parts,industry);
            std::cout<<"{\"check\":\"live_shared_industry_cash\",\"industry\":"
                <<static_cast<unsigned>(industry)<<",\"tenants\":"<<parts
                <<",\"cash_budget\":80,\"capex\":"<<split.capex<<"}\n";
            require(split.capex<=80.0+1.e-7,"multiple utility tenants duplicated aggregate operating surplus");
            require(near(split.capex,one.capex)&&near(split.debt,0.0),
                "splitting equivalent occupied buildings changed total cash investment");
            require(split.pending>0.0&&near(split.operating,0.0),
                "new investment must be pending before becoming operational");
        }
        const auto stale=fund(2U,industry,10.0);
        require(stale.capex<=80.0+1.e-7&&stale.capex>0.0,
            "stale tenant employment duplicated or disabled current industry cash");
        const auto reduced_profit=fund(2U,industry,20.0,30.0,20.0);
        require(reduced_profit.capex<=10.0+1.e-7,
            "stale tenant revenue replaced current industry operating surplus");
        const auto zero_jobs=fund(2U,industry,0.0);
        require(near(zero_jobs.capex,0.0),"zero current jobs allocated industry cash to stale tenants");
        const auto credit=fund(2U,industry,20.0,0.0,0.0,1.0);
        require(credit.capex>0.0&&near(credit.capex,credit.debt),
            "cash allocation disabled legitimate credit-funded construction");
    }
    std::cout<<"Private water/sanitation shared cash allocation and live tick regressions PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"PRIVATE UTILITY CAPITAL ERROR: "<<error.what()<<'\n';return 1;
}
