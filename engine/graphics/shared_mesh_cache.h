#pragma once
#include "engine/graphics/road_render.h"
#include <memory>
#include <mutex>
#include <unordered_map>

namespace metroplex::graphics {
// Readers pin immutable entries while another worker evicts them. The cache
// owns at most its byte budget; in-use entries live until their readers finish.
template<class Key, class Hash>
class SharedMeshCache {
    struct Entry {
        RoadRenderMesh second;
        std::size_t bytes;
        std::uint64_t touched;
    };
public:
    explicit SharedMeshCache(std::size_t limit=32U*1024U*1024U) : limit_(limit) {}
    struct Iterator {
        std::shared_ptr<const Entry> entry;
        const Entry* operator->() const { return entry.get(); }
        bool operator==(const Iterator&) const = default;
    };
    Iterator end() const { return {}; }
    Iterator find(const Key& key) {
        std::lock_guard lock(mutex_);
        const auto found = entries_.find(key);
        if (found == entries_.end()) return {};
        found->second->touched = ++clock_;
        return {found->second};
    }
    void emplace(const Key& key, const RoadRenderMesh& mesh) {
        const auto bytes = mesh.vertices.capacity()*sizeof(RoadRenderVertex) +
            mesh.indices.capacity()*sizeof(std::uint32_t) + mesh.structural_values.capacity() +
            mesh.rigid_height_groups.capacity()*sizeof(mesh.rigid_height_groups.front());
        const auto limit=limit_;
        if (bytes > limit) return;
        std::lock_guard lock(mutex_);
        if (entries_.contains(key)) return;
        while (!entries_.empty() && bytes_ + bytes > limit) {
            auto victim = entries_.begin();
            for (auto it = entries_.begin(); it != entries_.end(); ++it)
                if (it->second->touched < victim->second->touched) victim = it;
            bytes_ -= victim->second->bytes;
            entries_.erase(victim);
        }
        entries_.emplace(key, std::make_shared<Entry>(Entry{mesh,bytes,++clock_}));
        bytes_ += bytes;
    }
private:
    const std::size_t limit_;
    std::mutex mutex_;
    std::unordered_map<Key,std::shared_ptr<Entry>,Hash> entries_;
    std::size_t bytes_ = 0;
    std::uint64_t clock_ = 0;
};
}
