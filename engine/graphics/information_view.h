#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <vector>

namespace metroplex::graphics {
// Colours are already resolved from chunk/use/road values by the caller.
// Geography is independent of camera position and includes the entire city.
struct InformationColorRegion {
    double center_x = 0, center_z = 0, width = 0, depth = 0, rotation = 0;
    std::array<float,4> color{};
};
struct InformationColorGrid {
    std::vector<std::uint32_t> words;
    std::size_t region_count = 0, cell_count = 0, reference_count = 0;
};
inline std::uint32_t information_cell_hash(std::uint32_t x, std::uint32_t z) noexcept {
    auto h = x * 0x9e3779b9U ^ z * 0x85ebca6bU;
    h ^= h >> 16U; h *= 0x7feb352dU; h ^= h >> 15U;
    return h;
}
// ByteAddressBuffer ABI: 8-word header, 8-word sparse cell slots, region
// references, then 12-word OBB+colour records. No dense world-sized texture.
inline InformationColorGrid build_information_color_grid(std::span<const InformationColorRegion> regions) {
    struct Cell { std::vector<std::uint32_t> regions; std::array<double,4> sum{}; };
    std::map<std::pair<std::int32_t,std::int32_t>,Cell> cells;
    std::vector<std::array<std::uint32_t,12>> records;
    const auto bits=[](double v) { return std::bit_cast<std::uint32_t>(static_cast<float>(v)); };
    const auto coordinate=[](double v) {
        v=std::floor(v/64.0);
        if (!std::isfinite(v) || v < std::numeric_limits<std::int32_t>::min() ||
            v >= std::numeric_limits<std::int32_t>::max())
            throw std::out_of_range("information region exceeds spatial index coordinates");
        return static_cast<std::int32_t>(v);
    };
    for (const auto& region:regions) {
        if (!(region.width>0 && region.depth>0) || !std::isfinite(region.rotation)) continue;
        bool finite=true; for (auto value:region.color) finite=finite&&std::isfinite(value);
        if (!finite) continue;
        const double c=std::cos(region.rotation),s=std::sin(region.rotation);
        const double hx=region.width*.5,hz=region.depth*.5;
        const double margin=std::abs(c)+std::abs(s);
        const double ex=std::abs(c)*hx+std::abs(s)*hz+margin,ez=std::abs(s)*hx+std::abs(c)*hz+margin;
        const auto minx=coordinate(region.center_x-ex),maxx=coordinate(region.center_x+ex);
        const auto minz=coordinate(region.center_z-ez),maxz=coordinate(region.center_z+ez);
        if (records.size()>=std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("information region index overflow");
        const auto index=static_cast<std::uint32_t>(records.size());
        records.push_back({bits(region.center_x),bits(region.center_z),bits(hx),bits(hz),bits(c),bits(s),
            bits(region.color[0]),bits(region.color[1]),bits(region.color[2]),bits(region.color[3]),0,0});
        for (std::int64_t z=minz;z<=maxz;++z) for (std::int64_t x=minx;x<=maxx;++x) {
            auto& cell=cells[{static_cast<std::int32_t>(x),static_cast<std::int32_t>(z)}];
            cell.regions.push_back(index);
            for (std::size_t i=0;i<4;++i) cell.sum[i]+=region.color[i];
        }
    }
    InformationColorGrid result;
    result.region_count=records.size();result.cell_count=cells.size();
    for (const auto& [key,cell]:cells) result.reference_count+=cell.regions.size();
    std::size_t capacity=1;
    while(capacity<cells.size()*2U) capacity*=2U;
    const auto references=8U+capacity*8U;
    const auto record_start=references+result.reference_count;
    const auto total=record_start+records.size()*12U;
    if(total>std::numeric_limits<std::uint32_t>::max()/4U)
        throw std::length_error("information colour buffer exceeds byte addressing");
    result.words.resize(total);
    result.words[0]=static_cast<std::uint32_t>(capacity-1U);
    result.words[1]=32U;result.words[2]=static_cast<std::uint32_t>(references*4U);
    result.words[3]=static_cast<std::uint32_t>(record_start*4U);
    result.words[4]=static_cast<std::uint32_t>(records.size());
    std::size_t cursor=0;
    for(const auto& [key,cell]:cells) {
        auto slot=information_cell_hash(static_cast<std::uint32_t>(key.first),static_cast<std::uint32_t>(key.second))&(capacity-1U);
        while(result.words[8U+slot*8U+3U]!=0U) slot=(slot+1U)&(capacity-1U);
        auto* entry=result.words.data()+8U+slot*8U;
        entry[0]=static_cast<std::uint32_t>(key.first);entry[1]=static_cast<std::uint32_t>(key.second);
        entry[2]=static_cast<std::uint32_t>(cursor);entry[3]=static_cast<std::uint32_t>(cell.regions.size());
        for(std::size_t i=0;i<4;++i) entry[4U+i]=bits(cell.sum[i]/cell.regions.size());
        for(auto index:cell.regions) result.words[references+cursor++]=index;
    }
    for(std::size_t i=0;i<records.size();++i)
        std::copy(records[i].begin(),records[i].end(),result.words.begin()+record_start+i*12U);
    return result;
}
}
