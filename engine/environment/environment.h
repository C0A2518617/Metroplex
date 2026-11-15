#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::environment {
// Game indices, NOT physical concentrations or decibels. Derived equilibrium
// fields rebuild from saved sources/terrain; no camera residency dependency.
struct Source { double x=0,z=0,air=0,noise=0,water=0; };
struct Exposure {
    double air=0,noise=0,water=0;
    double health_stress() const { return .25*air + .12*noise; }
    double residential_penalty() const { return .30*air + .20*noise; }
};
struct Cell { std::int32_t x=0,z=0; bool operator==(const Cell&) const = default; };
struct CellHash { std::size_t operator()(Cell c) const noexcept {
    return static_cast<std::size_t>((static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.x))*0x9e3779b185ebca87ULL) ^ static_cast<std::uint32_t>(c.z));
} };
class Environment {
public:
    static constexpr double cell_size=128.0;
    using Heights=std::function<double(double,double)>;
    void rebuild(std::span<const Source> sources, const Heights& height);
    Exposure sample(double x,double z) const;
    std::size_t cell_count() const { return field_.size(); }
    std::size_t truncated_routes() const { return truncated_routes_; }
    std::uint64_t revision() const { return revision_; }
    // Stable output for rendering/tests; unordered_map iteration never defines
    // floating-point accumulation or downstream tie-breaking.
    std::vector<std::pair<Cell,Exposure>> cells() const;
private:
    std::unordered_map<Cell,Exposure,CellHash> field_;
    std::vector<Exposure> dense_grid_;
    std::int32_t dense_min_x_=0, dense_min_z_=0, dense_width_=0, dense_height_=0;
    bool dense_valid_=false;
    std::size_t truncated_routes_=0;
    std::uint64_t revision_=0;
};
// Sample atmospheric channels continuously between cell centres. Water stays
// in its routed cell: smoothing it would leak pollution across watersheds.
template<class Lookup>
Exposure sample_field(double x, double z, const Lookup& lookup) {
    const double gx=x/Environment::cell_size-.5, gz=z/Environment::cell_size-.5;
    const auto ix=static_cast<std::int32_t>(std::floor(gx));
    const auto iz=static_cast<std::int32_t>(std::floor(gz));
    const double tx=gx-ix, tz=gz-iz;
    Exposure result{};
    for(int dz=0;dz<2;++dz) for(int dx=0;dx<2;++dx) {
        const auto e=lookup(Cell{ix+dx,iz+dz});
        const double weight=(dx?tx:1-tx)*(dz?tz:1-tz);
        result.air+=e.air*weight; result.noise+=e.noise*weight;
    }
    result.water=lookup(Cell{static_cast<std::int32_t>(std::floor(x/Environment::cell_size)),
        static_cast<std::int32_t>(std::floor(z/Environment::cell_size))}).water;
    return result;
}
}
