#include "engine/persistence/city_systems_save.h"
#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>

namespace metroplex::persistence {
namespace {
#include "engine/persistence/city_systems_fields.inc"
template<class T> struct is_vector : std::false_type {};
template<class T, class A> struct is_vector<std::vector<T,A>> : std::true_type {};
template<class T> struct is_array : std::false_type {};
template<class T, std::size_t N> struct is_array<std::array<T,N>> : std::true_type {};

template<bool Reading> struct Archive {
    std::vector<std::uint8_t> output;
    std::span<const std::uint8_t> input;
    std::size_t offset = 0;
    LoadMemoryBudget* budget = nullptr;
    template<class... T> bool operator()(T&... values) { return (one(values) && ...); }
    template<class T> bool one(T& value) {
        using V = std::remove_cv_t<T>;
        if constexpr (std::is_same_v<V,bool>) {
            std::uint8_t raw = value ? 1U : 0U;
            if (!one(raw) || raw > 1U) return false;
            if constexpr (Reading) value = raw != 0U;
            return true;
        } else if constexpr (std::is_enum_v<V>) {
            auto raw = static_cast<std::underlying_type_t<V>>(value);
            if (!one(raw)) return false;
            if constexpr (Reading) value = static_cast<V>(raw);
            return true;
        } else if constexpr (std::is_integral_v<V>) {
            using U = std::make_unsigned_t<V>;
            if constexpr (Reading) {
                if (offset > input.size() || sizeof(V) > input.size()-offset) return false;
                std::uint64_t raw = 0;
                for (std::size_t i=0;i<sizeof(V);++i) raw |= static_cast<std::uint64_t>(input[offset++]) << (8U*i);
                value = std::bit_cast<V>(static_cast<U>(raw));
            } else {
                const auto raw = static_cast<std::uint64_t>(static_cast<U>(value));
                for (std::size_t i=0;i<sizeof(V);++i) output.push_back(static_cast<std::uint8_t>(raw >> (8U*i)));
            }
            return true;
        } else if constexpr (std::is_floating_point_v<V>) {
            using U = std::conditional_t<sizeof(V)==8,std::uint64_t,std::uint32_t>;
            auto raw = std::bit_cast<U>(value);
            if (!one(raw)) return false;
            if constexpr (Reading) value = std::bit_cast<V>(raw);
            return std::isfinite(value);
        } else if constexpr (is_array<V>::value) {
            for (auto& element : value) if (!one(element)) return false;
            return true;
        } else if constexpr (is_vector<V>::value) {
            std::uint64_t count = value.size();
            if (!one(count) || count > 1'000'000U) return false;
            if constexpr (Reading) {
                if (count > input.size()-offset) return false;
                if (budget) budget->records<typename V::value_type>(count);
                value.clear();
                for (std::uint64_t i=0;i<count;++i) {
                    typename V::value_type element{};
                    if (!one(element)) return false;
                    value.push_back(std::move(element));
                }
            } else {
                for (const auto& element : value) if (!one(element)) return false;
            }
            return true;
        } else return fields(*this,value);
    }
};
}

bool validate_city_systems(const CitySystemsPersistentState& state, std::size_t chunks) {
    if (state.networks.logistics.chunks.size()!=chunks || state.utilities.chunks.size()!=chunks ||
        state.regional.chunk_municipality.size()!=chunks) return false;
    simulation::CityNetworkSystems networks(chunks);
    utilities::UtilitySystem utilities(chunks);
    regional::RegionalSystem regional(chunks);
    return networks.restore_persistent_state(state.networks) &&
        utilities.restore_persistent_state(state.utilities) &&
        regional.restore_persistent_state(state.regional);
}

std::vector<std::uint8_t> encode_city_systems(const CitySystemsPersistentState& state) {
    Archive<false> archive{};
    if (!archive.one(state)) return {};
    return std::move(archive.output);
}

bool decode_city_systems(std::span<const std::uint8_t> bytes, CitySystemsPersistentState& state,
    LoadMemoryBudget* budget) {
    Archive<true> archive{}; archive.input=bytes; archive.budget=budget;
    CitySystemsPersistentState candidate;
    if (!archive.one(candidate) || archive.offset!=bytes.size() ||
        !validate_city_systems(candidate,candidate.utilities.chunks.size())) return false;
    state=std::move(candidate); return true;
}
}
