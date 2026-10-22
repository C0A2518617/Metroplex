#pragma once
#include <cstdint>
#include <limits>
#include <span>
#include <vector>
namespace metroplex::transport::detail {
// One entry per node replaces lazy duplicate (cost,node) entries. Both arrays
// are bounded by node count; all priorities read the caller's exact distances.
class IndexedMinQueue {
public:
    void reset(std::span<const double> distances) {
        distances_=distances;
        nodes_.clear();
        if (nodes_.capacity()<distances.size()) nodes_.reserve(distances.size());
        positions_.assign(distances.size(),invalid);
    }
    [[nodiscard]] bool empty() const noexcept { return nodes_.empty(); }
    void push_or_decrease(std::uint32_t node) {
        auto index=positions_[node];
        if (index==invalid) {
            index=static_cast<std::uint32_t>(nodes_.size());
            nodes_.push_back(node);
        }
        while (index!=0U) {
            const auto parent=(index-1U)/2U;
            if (!before(node,nodes_[parent])) break;
            nodes_[index]=nodes_[parent];positions_[nodes_[index]]=index;index=parent;
        }
        nodes_[index]=node;positions_[node]=index;
    }
    std::uint32_t pop() {
        const auto result=nodes_.front();
        const auto value=nodes_.back();nodes_.pop_back();positions_[result]=invalid;
        if (nodes_.empty()) return result;
        std::uint32_t index=0U;
        for (auto child=1U;child<nodes_.size();child=index*2U+1U) {
            if (child+1U<nodes_.size() && before(nodes_[child+1U],nodes_[child])) ++child;
            if (!before(nodes_[child],value)) break;
            nodes_[index]=nodes_[child];positions_[nodes_[index]]=index;index=child;
        }
        nodes_[index]=value;positions_[value]=index;
        return result;
    }
private:
    bool before(std::uint32_t a,std::uint32_t b) const noexcept {
        return distances_[a]!=distances_[b] ? distances_[a]<distances_[b] : a<b;
    }
    static constexpr auto invalid=std::numeric_limits<std::uint32_t>::max();
    std::span<const double> distances_;
    std::vector<std::uint32_t> nodes_,positions_;
};
} // namespace metroplex::transport::detail
