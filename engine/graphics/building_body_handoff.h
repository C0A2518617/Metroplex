#pragma once
#include <array>
#include <cstdint>
namespace metroplex::graphics {
struct BuildingBodyProof {
    std::uint64_t source=0, request=0;
    int layer=-1;
    bool valid=false;
};
struct BuildingProxyRange {
    std::uint32_t first=0,count=0;
    bool known=false;
    [[nodiscard]] bool valid(std::uint32_t total) const noexcept {
        return known && count>0U && first%3U==0U && count%3U==0U &&
            first<=total && count<=total-first;
    }
};
// Existing Metro/Visual enum ordinals: District=2; Far=3; CompactBase=1; FarBase=4.
// This helper never changes a request, resource budget, old resident buffer or selector.
[[nodiscard]] inline bool district_native_body_owner(bool orthographic,int metro,int visual,
    bool overview_covers,bool view_known,bool complete_scene,bool tiled_visible,
    bool published_buffers_nonempty,BuildingProxyRange proxy,std::uint32_t total,
    BuildingProxyRange rock,BuildingBodyProof wanted,BuildingBodyProof published) noexcept {
    if(!orthographic || metro!=2 || visual<0 || visual>3 || !overview_covers || !view_known ||
        !complete_scene || !tiled_visible || !published_buffers_nonempty || !proxy.valid(total) ||
        !wanted.valid || !published.valid || !wanted.request || wanted.request!=published.request ||
        wanted.source!=published.source || wanted.layer!=published.layer) return false;
    const int required=visual>=3?4:1;
    if(published.layer!=required)return false;
    if(rock.count>0U) {
        if(rock.first%3U || rock.count%3U || rock.first>total || rock.count>total-rock.first)return false;
        const auto rock_end=rock.first+rock.count,proxy_end=proxy.first+proxy.count;
        if(rock.first<proxy_end && proxy.first<rock_end)return false;
    }
    return true;
}
struct BuildingOverlayDrawRange {std::uint32_t first=0,count=0;};
[[nodiscard]] inline std::array<BuildingOverlayDrawRange,2> exclude_building_proxy(
    std::uint32_t first,std::uint32_t count,BuildingProxyRange proxy) noexcept {
    const auto end=std::uint64_t(first)+count,p_end=std::uint64_t(proxy.first)+proxy.count;
    if(end<=proxy.first || p_end<=first)return {{{first,count},{0,0}}};
    const auto a=first<proxy.first?proxy.first-first:0U;
    const auto b=p_end<end?static_cast<std::uint32_t>(end-p_end):0U;
    return {{{first,a},{b?static_cast<std::uint32_t>(p_end):0U,b}}};
}
} // namespace metroplex::graphics
