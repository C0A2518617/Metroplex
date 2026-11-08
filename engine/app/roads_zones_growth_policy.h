#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cmath>
namespace metroplex::tenk_gate {
// SplitMix64 gives each block a reproducible independent selection without
// touching simulation RNGs. Policy seeds change only the diagnostic choices.
constexpr std::uint64_t policy_random(std::uint64_t policy_seed, std::uint64_t block) noexcept {
    auto x=policy_seed + 0x9e3779b97f4a7c15ULL * (block+1);
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    return x^(x>>31);
}
constexpr bool civic_opportunity(std::uint64_t policy_seed, std::uint64_t block) noexcept {
    return (policy_random(policy_seed,block)&3U)==0;
}
// The park target is one per 2,000 residents; the other scores are real
// measured service ratios. Choose the lowest score, with a seeded tie order.
inline unsigned civic_choice(std::uint64_t policy_seed, std::uint64_t block,
    const std::array<double, 4>& ratios, std::uint64_t parks, double population) noexcept {
    const double target=std::max(1.0,population/2000.0);
    std::array<double,5> scores{};
    for(unsigned i=0;i<4;++i) scores[i]=std::isfinite(ratios[i]) ? std::clamp(ratios[i],0.0,1.0) : 0.0;
    scores[4]=std::min(1.0,static_cast<double>(parks)/target);
    const auto first=static_cast<unsigned>((policy_random(policy_seed^0xa5a5a5a5ULL,block)%5U));
    unsigned best=first;
    for(unsigned i=1;i<5;++i) {const auto k=(first+i)%5U; if(scores[k]<scores[best]) best=k;}
    return best;
}
}
