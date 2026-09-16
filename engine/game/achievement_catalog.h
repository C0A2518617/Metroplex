#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace metroplex::game {
struct AchievementDefinition {
    std::string_view api_name, name_ja, name_en;
    std::uint64_t population;
    std::string_view icon;
};
// Append only: bit positions are persisted in session saves.
inline constexpr std::array achievement_catalog{
    AchievementDefinition{"MP_FIRST_100","街のはじまり","A Place to Call Home",100,"home"},
    AchievementDefinition{"MP_POP_1000","町になる","Growing Together",1000,"building-community"},
    AchievementDefinition{"MP_POP_10000","都市の輪郭","City in the Making",10000,"buildings"},
    AchievementDefinition{"MP_POP_100000","十万人の暮らし","A Hundred Thousand Lives",100000,"building-skyscraper"},
    AchievementDefinition{"MP_POP_1M","百万都市","Million Strong",1000000,"world"},
    AchievementDefinition{"MP_POP_10M","巨大都市圏","Megaregion",10000000,"world"},
    AchievementDefinition{"MP_POP_80M","圧倒的都市圏","Metroplex",80000000,"world"},
    AchievementDefinition{"MP_SERVICE_PROGRAM","安心して暮らせる街","A City That Cares",0,"shield-check"},
    AchievementDefinition{"MP_RAIL_PROGRAM","鉄道が日常になる","Life on the Rails",0,"train"},
    AchievementDefinition{"MP_TRAFFIC_PROGRAM","流れる都市","Keep the City Moving",0,"road"}
};
inline constexpr std::uint64_t achievement_mask=(1ULL<<achievement_catalog.size())-1;
}
