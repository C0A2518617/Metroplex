#pragma once
#include <array>
#include <cstdint>
#include <vector>
namespace metroplex::utilities {
// Derived from roadside development, not authoritative save data. Each
// category's shares sum to one within a chunk. Empty means legacy chunk nodes.
struct DemandDestination {
    std::uint64_t node = 0;
    std::array<double,3> share{1,1,1}; // residential, commercial/office, industrial
    friend bool operator==(const DemandDestination&, const DemandDestination&) = default;
};
using DemandDistribution = std::vector<std::vector<DemandDestination>>;
}
