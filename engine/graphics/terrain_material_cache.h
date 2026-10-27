#pragma once
#include <cstdint>
#include <vector>

namespace metroplex::graphics {
// Exact dependencies, not a lossy hash. A moving view never pays cache MRT
// writes: filling requires two consecutive identical eligible frames.
struct TerrainMaterialCachePolicy {
    enum class Action { Fallback, Fill, Reuse };
    std::vector<std::uint64_t> previous, ready;
    Action select(bool eligible,const std::vector<std::uint64_t>& key) {
        if(!eligible || key.empty()) { reset(); return Action::Fallback; }
        const bool stable=previous==key;
        previous=key;
        if(ready==key)return Action::Reuse;
        ready.clear();
        return stable ? Action::Fill : Action::Fallback;
    }
    void published(const std::vector<std::uint64_t>& key) { ready=key; }
    void reset() { previous.clear(); ready.clear(); }
};
}
