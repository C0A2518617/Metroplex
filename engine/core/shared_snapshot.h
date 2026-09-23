#pragma once

#include <memory>
#include <optional>
#include <utility>

namespace metroplex::core {

// The caller supplies the complete content identity (including world/load
// generation when revisions can be reset). Readers retain immutable ownership
// across subsequent edits; taking an unchanged snapshot never copies the data.
template<class Value, class Key>
class SharedSnapshotCache {
public:
    template<class Capture>
    std::shared_ptr<const Value> acquire(const Key& key, Capture&& capture) {
        if (!value_ || !key_ || *key_ != key) {
            auto next = std::make_shared<const Value>(std::forward<Capture>(capture)());
            value_ = std::move(next);
            key_ = key;
        }
        return value_;
    }
    void clear() noexcept { value_.reset(); key_.reset(); }
private:
    std::optional<Key> key_;
    std::shared_ptr<const Value> value_;
};

} // namespace metroplex::core
