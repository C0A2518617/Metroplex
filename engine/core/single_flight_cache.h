#pragma once

#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace metroplex::core {

// Retain only weak results. Equal keys share one in-flight factory, while
// expensive factories for unrelated keys never hold the cache mutex.
template<class Key, class Value, class Hash = std::hash<Key>>
class SingleFlightWeakCache {
public:
    using Pointer = std::shared_ptr<const Value>;

    template<class Factory>
    Pointer get(const Key& key, Factory&& factory) {
        std::shared_future<Pointer> pending;
        std::shared_ptr<std::promise<Pointer>> producer;
        {
            std::lock_guard lock(mutex_);
            for (auto it = entries_.begin(); it != entries_.end();) {
                if (!it->second.pending.valid() && it->second.value.expired())
                    it = entries_.erase(it);
                else ++it;
            }
            auto& entry = entries_[key];
            if (auto value = entry.value.lock()) return value;
            if (entry.pending.valid()) pending = entry.pending;
            else {
                producer = std::make_shared<std::promise<Pointer>>();
                pending = producer->get_future().share();
                entry.pending = pending;
            }
        }
        if (!producer) return pending.get();
        try {
            auto value = std::forward<Factory>(factory)();
            {
                std::lock_guard lock(mutex_);
                auto& entry = entries_.at(key);
                entry.value = value;
                entry.pending = {};
            }
            producer->set_value(value);
            return value;
        } catch (...) {
            const auto failure = std::current_exception();
            {
                std::lock_guard lock(mutex_);
                entries_.erase(key);
            }
            producer->set_exception(failure);
            std::rethrow_exception(failure);
        }
    }

private:
    struct Entry {
        std::weak_ptr<const Value> value;
        std::shared_future<Pointer> pending;
    };
    std::mutex mutex_;
    std::unordered_map<Key, Entry, Hash> entries_;
};

} // namespace metroplex::core
