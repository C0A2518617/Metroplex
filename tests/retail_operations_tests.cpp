#include "shaders/retail_operations.h"
#include "shaders/minamo_operations.h"
#include "shaders/parcel_material.h"
#include <array>
#include <chrono>
#include <iostream>
#include <limits>
#define CHECK(x) do{if(!(x)){std::cerr<<"retail operations line "<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main(){
    using namespace metroplex::graphics;
    const float before_open=std::nextafter(8.F,0.F),before_close=std::nextafter(20.F,0.F),before_end=std::nextafter(20.5F,0.F);
    CHECK(retail_state(0,0)==0);CHECK(retail_state(0,before_open)==0);CHECK(retail_state(0,8)==1);
    CHECK(retail_state(0,before_close)==1);CHECK(retail_state(0,20)==2);CHECK(retail_state(0,before_end)==2);CHECK(retail_state(0,20.5F)==0);
    CHECK(retail_state(0,24)==0);CHECK(retail_state(0,32)==1);CHECK(retail_state(0,-4)==2);CHECK(retail_state(0,-3.5F)==0);
    CHECK(retail_state(1,19.99F)==0);CHECK(retail_state(1,20)==1);CHECK(retail_state(1,0)==1);CHECK(retail_state(1,24)==1);
    CHECK(retail_state(1,std::nextafter(2.F,0.F))==1);CHECK(retail_state(1,2)==2);CHECK(retail_state(1,2.5F)==0);CHECK(retail_state(1,26)==2);
    for(float hour:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()})
        for(unsigned index=0;index<4;++index)CHECK(retail_state(index,hour)==0);
    CHECK(retail_state(2,std::nextafter(8.F,0.F))==0);CHECK(retail_state(2,8)==1);
    CHECK(retail_state(2,std::nextafter(22.5F,0.F))==1);CHECK(retail_state(2,22.5F)==2);
    CHECK(retail_state(2,std::nextafter(23.F,0.F))==2);CHECK(retail_state(2,23)==0);
    CHECK(retail_shadow_signature(22.5F,5U)!=retail_shadow_signature(22.49F,5U));
    CHECK(retail_shadow_signature(23.F,5U)!=retail_shadow_signature(22.99F,5U));
    for(unsigned index:{3U})for(float hour:{0.F,8.F,20.F,20.25F,24.F})CHECK(retail_state(index,hour)==1);
    for(const RetailSchedule schedule:std::array<RetailSchedule,5>{{{0,0,0},{1440,60,0},{0,1440,0},{0,60,1440},{0,60,1380}}}){
        CHECK(!retail_schedule_valid(schedule));CHECK(retail_state_for_schedule(schedule,1.F)==0);
    }
    const float before_midnight=std::nextafter(0.F,-std::numeric_limits<float>::infinity());
    CHECK(retail_state_for_schedule({1200,0,30},before_midnight)==1);
    CHECK(retail_state_for_schedule({1200,0,30},0)==2);CHECK(retail_state_for_schedule({1200,0,30},.5F)==0);
    CHECK(retail_state_for_schedule({0,1200,30},before_midnight)==0);CHECK(retail_state_for_schedule({0,1200,30},0)==1);
    CHECK(retail_state_for_schedule({480,1410,30},before_midnight)==2);CHECK(retail_state_for_schedule({480,1410,30},0)==0);
    CHECK(retail_state_for_schedule({1200,0,30},std::nextafter(24.F,0.F))==1);
    CHECK(retail_state_for_schedule({1200,0,30},-24.F)==2);
    const std::array<std::array<bool,8>,3> visible{{{{true,false,false,true,true,true,true,true}},{{true,true,true,false,false,true,true,true}},{{true,false,true,false,true,true,true,true}}}};
    for(unsigned state=0;state<3;++state)for(unsigned role=0;role<8;++role)CHECK(retail_role_visible(role,state)==visible[state][role]);
    CHECK(retail_light_factor(5,0)==0);CHECK(retail_light_factor(5,1)==1);CHECK(retail_light_factor(5,2)==.5F);
    CHECK(retail_light_factor(7,0)==0);CHECK(retail_light_factor(7,1)==1);CHECK(retail_light_factor(7,2)==0);
    CHECK(retail_light_factor(6,0)==1);CHECK(retail_light_factor(6,1)==0);CHECK(retail_light_factor(6,2)==0);
    for(unsigned schedule=0;schedule<4;++schedule)for(unsigned role=0;role<8;++role){const auto p=0x10000000U|(schedule<<26U)|(role<<23U)|0x007fffffU;
        CHECK(retail_profile(p,0x80000000U));CHECK(!retail_profile(p,0));CHECK(retail_role(p)==role);CHECK(retail_schedule_index(p)==schedule);}
    CHECK(!retail_profile(0x20000000U,0x80000000U));CHECK(!retail_profile(0,0x80000000U));
    CHECK(is_authored_clear_glazing(254,0x10000000U,0xc0000080U));
    CHECK(!is_authored_clear_glazing(254,0x10000000U,0x40000080U));CHECK(!is_authored_clear_glazing(254,0x20000000U,0xc0000080U));
    CHECK(!is_authored_clear_glazing(254,0x10000000U,0x80000000U));CHECK(is_authored_clear_glazing(254,0,0x40000080U));
    CHECK(minamo_circuit_factor(5,0,7.74F)==0);CHECK(minamo_circuit_factor(5,0,7.75F)==.30F);
    CHECK(minamo_circuit_factor(5,0,8)==1);CHECK(minamo_circuit_factor(7,0,19.74F)==1);
    CHECK(minamo_circuit_factor(7,0,19.75F)==.75F);CHECK(minamo_circuit_factor(7,0,20)==0);
    CHECK(minamo_circuit_factor(5,0,20)==.5F);CHECK(minamo_circuit_factor(5,0,20.49F)==.5F);
    CHECK(minamo_circuit_factor(5,0,20.5F)==0);CHECK(minamo_circuit_factor(6,0,21)==1);
    CHECK(minamo_circuit_factor(5,0,31.75F)==.30F);CHECK(minamo_circuit_factor(5,0,-4)==.5F);
    CHECK(minamo_circuit_factor(7,1,1.75F)==.75F);CHECK(minamo_circuit_factor(5,1,2)==.5F);
    CHECK(minamo_circuit_factor(5,1,2.5F)==0);CHECK(minamo_circuit_factor(7,3,0)==1);
    for(float hour:{0.F,8.F,19.75F,20.F,20.5F,24.F})CHECK(minamo_circuit_factor(5,3,hour)==1);
    CHECK(minamo_circuit_factor(5,0,std::numeric_limits<float>::quiet_NaN())==0);
    for(unsigned schedule=0;schedule<4;++schedule)for(unsigned role=0;role<8;++role){
        const auto p=0x50000000U|(schedule<<26U)|(role<<23U)|0x007fffffU;
        CHECK(retail_profile(p,0x82000004U));CHECK(!retail_profile(p,0x80000000U));CHECK(retail_role(p)==role);CHECK(retail_schedule_index(p)==schedule);
    }
    CHECK(!retail_profile(1374279897U,2147516416U)); // Actual legacy workshop coordinate/material pair.
    CHECK(!retail_profile(0x50000000U,0x82000000U));CHECK(!retail_profile(0x50000000U,0x80000004U));
    CHECK(is_authored_clear_glazing(254,0x50000000U,0xc2000084U));
    CHECK(!is_authored_clear_glazing(254,0x50000000U,0xc0000080U));
    CHECK(!is_authored_clear_glazing(254,0x50000000U,0x40000080U));
    unsigned changes=0,previous=retail_shadow_signature(0);
    for(unsigned minute=1;minute<=1440;++minute){const auto signature=retail_shadow_signature(float(minute)/60.F);if(signature!=previous)++changes;previous=signature;CHECK(retail_shadow_signature(float(minute)/60.F,0)==0);}
    CHECK(changes==3);CHECK(retail_shadow_signature(2.25F,2U)==8U);CHECK(retail_shadow_signature(2.5F,2U)==0);
    const auto start=std::chrono::steady_clock::now();std::uint64_t checksum=0;
    for(unsigned update=0;update<1000000;++update){const float hour=float(update%1440U)/60.F;checksum+=retail_state(0,hour)+retail_state(1,hour)+retail_shadow_signature(hour);}
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    CHECK(checksum>0);std::cout<<"PASS schedule boundaries, wrapping, invalid inputs, role/light matrix, profile/glazing isolation; shadow changes/day="<<changes<<"\nhelper_updates=1000000 elapsed_ms="<<elapsed<<" checksum="<<checksum<<" (measured only; no performance threshold or GPU claim)\n";
}
