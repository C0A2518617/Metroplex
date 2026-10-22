#pragma once
#include <memory>
#include <unordered_map>
#include <utility>

namespace metroplex::core {
// Copies share an immutable lookup. Replacing the owner's table never changes
// snapshots or invalidates their readers. A moved-from table remains queryable.
template<class Key,class Value>
class SharedLookup {
public:
    using Map=std::unordered_map<Key,Value>;
    SharedLookup& operator=(Map values) {
        values_=std::make_shared<const Map>(std::move(values));
        return *this;
    }
    [[nodiscard]] auto find(const Key& key) const { return get().find(key); }
    [[nodiscard]] auto end() const { return get().end(); }
    [[nodiscard]] auto size() const { return get().size(); }
    [[nodiscard]] bool operator==(const Map& values) const { return get()==values; }
private:
    [[nodiscard]] const Map& get() const {
        static const Map empty;
        return values_?*values_:empty;
    }
    std::shared_ptr<const Map> values_;
};
}
