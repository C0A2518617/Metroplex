#pragma once
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
// Publication-owned bounds hierarchy. Queries return the original input order,
// preserving transparent tie order and coplanar draw ownership.
class SpatialVisibilityIndex {
    struct Node {
        MeshVisibilityRange bounds;
        std::size_t begin = 0, end = 0, left = 0, right = 0;
    };
    std::vector<MeshVisibilityRange> bounds_;
    std::vector<std::size_t> order_, exceptional_;
    std::vector<Node> nodes_;
    std::size_t build(std::size_t begin, std::size_t end) {
        const auto index = nodes_.size();
        Node node;
        node.begin = begin; node.end = end;
        node.bounds = bounds_[order_[begin]];
        for (auto i = begin + 1; i < end; ++i) for (unsigned axis = 0; axis < 3; ++axis) {
            node.bounds.minimum[axis] = std::min(node.bounds.minimum[axis], bounds_[order_[i]].minimum[axis]);
            node.bounds.maximum[axis] = std::max(node.bounds.maximum[axis], bounds_[order_[i]].maximum[axis]);
        }
        nodes_.push_back(node);
        if (end - begin > 8) {
            unsigned axis = 0;
            for (unsigned candidate = 1; candidate < 3; ++candidate)
                if (double(node.bounds.maximum[candidate]) - node.bounds.minimum[candidate] >
                    double(node.bounds.maximum[axis]) - node.bounds.minimum[axis]) axis = candidate;
            const auto middle = begin + (end - begin) / 2;
            std::nth_element(order_.begin() + begin, order_.begin() + middle, order_.begin() + end,
                [&](auto a, auto b) {
                    const double ca = double(bounds_[a].minimum[axis]) + bounds_[a].maximum[axis];
                    const double cb = double(bounds_[b].minimum[axis]) + bounds_[b].maximum[axis];
                    return ca == cb ? a < b : ca < cb;
                });
            const auto left = build(begin, middle), right = build(middle, end);
            nodes_[index].left = left; nodes_[index].right = right;
        }
        return index;
    }
    template<class Visibility>
    void query_node(std::size_t index, const Visibility& frustum,
        std::vector<std::size_t>& result) const {
        const auto& node = nodes_[index];
        if (!frustum.visible(node.bounds)) return;
        if (frustum.fully_visible(node.bounds)) {
            result.insert(result.end(), order_.begin() + node.begin, order_.begin() + node.end);
        } else if (node.right) {
            query_node(node.left, frustum, result); query_node(node.right, frustum, result);
        } else for (auto i = node.begin; i < node.end; ++i)
            if (frustum.visible(bounds_[order_[i]])) result.push_back(order_[i]);
    }
public:
    void reset(std::span<const MeshVisibilityRange> bounds) {
        bounds_.assign(bounds.begin(), bounds.end());
        order_.clear(); exceptional_.clear(); nodes_.clear();
        order_.reserve(bounds.size()); nodes_.reserve(bounds.size() / 2 + 1);
        for (std::size_t i = 0; i < bounds.size(); ++i) {
            bool finite = true;
            for (unsigned axis = 0; axis < 3; ++axis)
                finite = finite && std::isfinite(bounds[i].minimum[axis]) &&
                    std::isfinite(bounds[i].maximum[axis]) && bounds[i].minimum[axis] <= bounds[i].maximum[axis];
            (finite ? order_ : exceptional_).push_back(i);
        }
        if (!order_.empty()) build(0, order_.size());
    }
    template<class Visibility>
    void query(const Visibility& frustum, std::vector<std::size_t>& result) const {
        result.clear();
        if (!nodes_.empty()) query_node(0, frustum, result);
        for (auto index : exceptional_) if (frustum.visible(bounds_[index])) result.push_back(index);
        std::sort(result.begin(), result.end());
    }
};
} // namespace metroplex::graphics
