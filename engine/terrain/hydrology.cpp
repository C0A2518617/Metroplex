#include "engine/terrain/hydrology.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::terrain {
namespace {

constexpr double epsilon = 1.0e-6;
constexpr std::array<std::int32_t, 8> neighbor_x{{-1, 0, 1, -1, 1, -1, 0, 1}};
constexpr std::array<std::int32_t, 8> neighbor_z{{-1, -1, -1, 0, 0, 1, 1, 1}};

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t coordinate_id(std::int64_t x, std::int64_t z) noexcept {
    std::uint64_t hash = 0x485944524F43454EULL;
    hash = mix(hash, static_cast<std::uint64_t>(x));
    return mix(hash, static_cast<std::uint64_t>(z));
}

std::int64_t floor_div(std::int64_t value, std::int64_t divisor) noexcept {
    const auto quotient = value / divisor;
    const auto remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

std::int64_t floor_mod(std::int64_t value, std::int64_t divisor) noexcept {
    const auto remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

struct PageLookup {
    std::unordered_map<TerrainPageCoord, const TerrainPage*, TerrainPageCoordHash> pages;
    std::int64_t stride = 1;
    std::uint32_t resolution = 2;
};

const TerrainPage* find_page(const PageLookup& lookup, std::int64_t x, std::int64_t z,
    std::uint32_t& local_x, std::uint32_t& local_z) noexcept {
    const auto page_x = floor_div(x, lookup.stride);
    const auto page_z = floor_div(z, lookup.stride);
    const auto base_x = floor_mod(x, lookup.stride);
    const auto base_z = floor_mod(z, lookup.stride);
    for (std::int32_t x_offset = 0; x_offset <= 1; ++x_offset) {
        if (x_offset != 0 && base_x != 0) continue;
        for (std::int32_t z_offset = 0; z_offset <= 1; ++z_offset) {
            if (z_offset != 0 && base_z != 0) continue;
            const auto found = lookup.pages.find({static_cast<std::int32_t>(page_x - x_offset), static_cast<std::int32_t>(page_z - z_offset)});
            if (found == lookup.pages.end()) continue;
            local_x = static_cast<std::uint32_t>(x_offset == 0 ? base_x : lookup.stride);
            local_z = static_cast<std::uint32_t>(z_offset == 0 ? base_z : lookup.stride);
            return found->second;
        }
    }
    return nullptr;
}

} // namespace

HydrologySnapshot HydrologySnapshot::build(const TerrainHeightfield& terrain,
    std::span<const TerrainPageCoord> pages, HydrologyConfig config) {
    const auto start = std::chrono::steady_clock::now();
    if (config.stream_accumulation == 0 || config.river_accumulation < config.stream_accumulation ||
        config.major_river_accumulation < config.river_accumulation) {
        throw std::invalid_argument("invalid hydrology accumulation thresholds");
    }
    std::vector<TerrainPageCoord> selected;
    if (pages.empty()) {
        selected.reserve(terrain.resident_pages().size());
        for (const auto* page : terrain.resident_pages()) selected.push_back(page->coord);
    } else selected.assign(pages.begin(), pages.end());
    std::sort(selected.begin(), selected.end(), [](auto left, auto right) {
        return left.z != right.z ? left.z < right.z : left.x < right.x;
    });
    selected.erase(std::unique(selected.begin(), selected.end()), selected.end());
    HydrologySnapshot result{};
    result.config_ = config;
    if (selected.empty()) return result;

    PageLookup lookup{};
    lookup.stride = static_cast<std::int64_t>(terrain.config().resolution - 1U);
    lookup.resolution = terrain.config().resolution;
    for (const auto coord : selected) {
        const auto* page = terrain.find_page(coord);
        if (page == nullptr) throw std::invalid_argument("hydrology requires resident terrain pages");
        lookup.pages.emplace(coord, page);
    }
    const auto minimum_x = static_cast<std::int64_t>(selected.front().x);
    const auto maximum_x = static_cast<std::int64_t>(selected.front().x);
    const auto minimum_z = static_cast<std::int64_t>(selected.front().z);
    const auto maximum_z = static_cast<std::int64_t>(selected.front().z);
    auto min_x = minimum_x; auto max_x = maximum_x; auto min_z = minimum_z; auto max_z = maximum_z;
    for (const auto coord : selected) {
        min_x = std::min(min_x, static_cast<std::int64_t>(coord.x)); max_x = std::max(max_x, static_cast<std::int64_t>(coord.x));
        min_z = std::min(min_z, static_cast<std::int64_t>(coord.z)); max_z = std::max(max_z, static_cast<std::int64_t>(coord.z));
    }
    result.origin_x_ = min_x * lookup.stride;
    result.origin_z_ = min_z * lookup.stride;
    const auto max_global_x = (max_x + 1) * lookup.stride;
    const auto max_global_z = (max_z + 1) * lookup.stride;
    const auto width = max_global_x - result.origin_x_ + 1;
    const auto height = max_global_z - result.origin_z_ + 1;
    if (width <= 0 || height <= 0 || width > std::numeric_limits<std::int32_t>::max() || height > std::numeric_limits<std::int32_t>::max()) {
        throw std::invalid_argument("hydrology region is too large");
    }
    result.width_ = static_cast<std::int32_t>(width);
    result.height_ = static_cast<std::int32_t>(height);
    const auto envelope=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height);
    const auto resident_samples=static_cast<std::uint64_t>(selected.size())*lookup.resolution*lookup.resolution;
    result.sparse_=envelope>resident_samples*2U || envelope>static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    if(result.sparse_) {
        if(resident_samples>static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))
            throw std::invalid_argument("hydrology resident samples exceed index capacity");
        result.cells_.reserve(static_cast<std::size_t>(resident_samples));
        for(const auto coord:selected)for(std::uint32_t z=0;z<lookup.resolution;++z)
            for(std::uint32_t x=0;x<lookup.resolution;++x) {
                HydrologyCell cell;
                cell.global_x=static_cast<std::int64_t>(coord.x)*lookup.stride+x;
                cell.global_z=static_cast<std::int64_t>(coord.z)*lookup.stride+z;
                result.cells_.push_back(cell);
            }
        std::sort(result.cells_.begin(),result.cells_.end(),[](const auto& a,const auto& b){
            return a.global_z!=b.global_z?a.global_z<b.global_z:a.global_x<b.global_x;});
        result.cells_.erase(std::unique(result.cells_.begin(),result.cells_.end(),[](const auto& a,const auto& b){
            return a.global_x==b.global_x&&a.global_z==b.global_z;}),result.cells_.end());
    } else {
        result.cells_.resize(static_cast<std::size_t>(envelope));
        for(std::size_t index=0;index<result.cells_.size();++index) {
            result.cells_[index].global_x=result.origin_x_+static_cast<std::int64_t>(index%static_cast<std::size_t>(width));
            result.cells_[index].global_z=result.origin_z_+static_cast<std::int64_t>(index/static_cast<std::size_t>(width));
        }
    }
    const auto index_of = [&](std::int64_t x, std::int64_t z) -> std::int32_t {
        if (x < result.origin_x_ || z < result.origin_z_ || x >= max_global_x + 1 || z >= max_global_z + 1) return -1;
        if(result.sparse_) {
            const auto found=std::lower_bound(result.cells_.begin(),result.cells_.end(),std::pair{x,z},[](const auto& cell,const auto& key){
                return cell.global_z!=key.second?cell.global_z<key.second:cell.global_x<key.first;});
            return found!=result.cells_.end()&&found->global_x==x&&found->global_z==z?
                static_cast<std::int32_t>(found-result.cells_.begin()):-1;
        }
        return static_cast<std::int32_t>((z - result.origin_z_) * width + (x - result.origin_x_));
    };
    for (auto& cell:result.cells_) {
            const auto x=cell.global_x,z=cell.global_z;
            std::uint32_t local_x = 0; std::uint32_t local_z = 0;
            const auto* page = find_page(lookup, x, z, local_x, local_z);
            if (page != nullptr && local_x < lookup.resolution && local_z < lookup.resolution) {
                cell.height = page->heights[static_cast<std::size_t>(local_z) * lookup.resolution + local_x];
                cell.valid = true;
            }
    }

    const auto direction_start = std::chrono::steady_clock::now();
    for (std::size_t index = 0; index < result.cells_.size(); ++index) {
        auto& cell = result.cells_[index];
        if (!cell.valid) continue;
        bool has_candidate = false;
        double best_slope = -std::numeric_limits<double>::infinity();
        std::int64_t best_x = 0; std::int64_t best_z = 0;
        for (std::size_t direction = 0; direction < neighbor_x.size(); ++direction) {
            const auto candidate_x = cell.global_x + neighbor_x[direction];
            const auto candidate_z = cell.global_z + neighbor_z[direction];
            const auto candidate_index = index_of(candidate_x, candidate_z);
            if (candidate_index < 0 || !result.cells_[static_cast<std::size_t>(candidate_index)].valid) continue;
            const auto& candidate = result.cells_[static_cast<std::size_t>(candidate_index)];
            const double delta = static_cast<double>(cell.height) - candidate.height;
            const double distance = (neighbor_x[direction] != 0 && neighbor_z[direction] != 0) ? 1.4142135623730951 : 1.0;
            // Every edge strictly decreases (height,z,x). Treating nearby
            // heights as equal is non-transitive and admits three-cell cycles.
            const bool lower = delta > 0.0;
            const bool equal_ranked = delta == 0.0 &&
                (candidate.global_z < cell.global_z || (candidate.global_z == cell.global_z && candidate.global_x < cell.global_x));
            if (!lower && !equal_ranked) continue;
            const double candidate_slope = lower ? delta / distance : 0.0;
            if (!has_candidate || candidate_slope > best_slope + epsilon ||
                (std::abs(candidate_slope - best_slope) <= epsilon &&
                    (candidate.global_z < best_z || (candidate.global_z == best_z && candidate.global_x < best_x)))) {
                has_candidate = true; best_slope = candidate_slope; best_x = candidate.global_x; best_z = candidate.global_z;
                cell.downstream = candidate_index; cell.slope = static_cast<float>(candidate_slope);
            }
        }
        if (!has_candidate) {
            const bool boundary = (result.sparse_ && (index_of(cell.global_x-1,cell.global_z)<0 ||
                index_of(cell.global_x+1,cell.global_z)<0 || index_of(cell.global_x,cell.global_z-1)<0 ||
                index_of(cell.global_x,cell.global_z+1)<0)) || cell.global_x == result.origin_x_ || cell.global_z == result.origin_z_ ||
                cell.global_x == max_global_x || cell.global_z == max_global_z;
            cell.sink = boundary ? HydrologySinkKind::BoundaryOutlet : HydrologySinkKind::ClosedDepression;
            ++result.metrics_.sinks;
            if (boundary) ++result.metrics_.outlets;
        } else ++result.metrics_.drainage_cells;
        ++result.metrics_.cells;
    }
    result.metrics_.flow_direction_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - direction_start).count();

    const auto accumulation_start = std::chrono::steady_clock::now();
    std::vector<std::int32_t> order;
    order.reserve(result.cells_.size());
    for (std::size_t index = 0; index < result.cells_.size(); ++index) if (result.cells_[index].valid) order.push_back(static_cast<std::int32_t>(index));
    std::sort(order.begin(), order.end(), [&result](auto left, auto right) {
        const auto& a = result.cells_[static_cast<std::size_t>(left)]; const auto& b = result.cells_[static_cast<std::size_t>(right)];
        // This must be a strict weak order, matching the flow-edge order.
        if (a.height != b.height) return a.height > b.height;
        return a.global_z != b.global_z ? a.global_z > b.global_z : a.global_x > b.global_x;
    });
    for (const auto index : order) result.cells_[static_cast<std::size_t>(index)].accumulation = 1;
    for (const auto index : order) {
        auto& cell = result.cells_[static_cast<std::size_t>(index)];
        if (cell.downstream >= 0) result.cells_[static_cast<std::size_t>(cell.downstream)].accumulation += cell.accumulation;
    }
    result.metrics_.accumulation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - accumulation_start).count();

    const auto watershed_start = std::chrono::steady_clock::now();
    std::set<std::uint64_t> watershed_ids;
    std::vector<std::int32_t> path;
    for (std::size_t index = 0; index < result.cells_.size(); ++index) {
        auto& cell = result.cells_[index];
        if (!cell.valid) continue;
        path.clear();
        auto cursor = static_cast<std::int32_t>(index);
        while (cursor >= 0 && result.cells_[static_cast<std::size_t>(cursor)].watershed_id == 0) {
            if(path.size()>=result.cells_.size())
                throw std::logic_error("hydrology flow graph contains a cycle");
            path.push_back(cursor);
            const auto next = result.cells_[static_cast<std::size_t>(cursor)].downstream;
            if (next < 0) break;
            cursor = next;
        }
        std::uint64_t id = cursor >= 0 ? result.cells_[static_cast<std::size_t>(cursor)].watershed_id : 0;
        if (id == 0) {
            const auto& root = result.cells_[static_cast<std::size_t>(cursor >= 0 ? cursor : index)];
            id = coordinate_id(root.global_x, root.global_z);
        }
        for (const auto path_index : path) result.cells_[static_cast<std::size_t>(path_index)].watershed_id = id;
        watershed_ids.insert(id);
    }
    result.metrics_.watersheds = watershed_ids.size();
    result.metrics_.watershed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - watershed_start).count();

    const auto river_start = std::chrono::steady_clock::now();
    std::map<std::uint64_t, RiverNode> nodes;
    for (const auto& cell : result.cells_) {
        if (!cell.valid || cell.accumulation < config.stream_accumulation || cell.downstream < 0) continue;
        const auto& destination = result.cells_[static_cast<std::size_t>(cell.downstream)];
        const auto from = coordinate_id(cell.global_x, cell.global_z);
        const auto to = coordinate_id(destination.global_x, destination.global_z);
        nodes.emplace(from, RiverNode{from, cell.global_x, cell.global_z, cell.accumulation});
        nodes.emplace(to, RiverNode{to, destination.global_x, destination.global_z, destination.accumulation});
        RiverClass classification = RiverClass::Stream;
        if (cell.accumulation >= config.major_river_accumulation) classification = RiverClass::MajorRiver;
        else if (cell.accumulation >= config.river_accumulation) classification = RiverClass::River;
        result.river_segments_.push_back({mix(from, to), from, to, cell.accumulation, classification});
        ++result.metrics_.river_cells;
    }
    for (const auto& [id, node] : nodes) { (void)id; result.river_nodes_.push_back(node); }
    std::sort(result.river_segments_.begin(), result.river_segments_.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    result.metrics_.river_segments = result.river_segments_.size();
    result.metrics_.river_extraction_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - river_start).count();
    result.state_hash_ = 0x485944524F4C4F47ULL;
    result.state_hash_ = mix(result.state_hash_, config.stream_accumulation);
    result.state_hash_ = mix(result.state_hash_, config.river_accumulation);
    result.state_hash_ = mix(result.state_hash_, config.major_river_accumulation);
    for (const auto& cell : result.cells_) if (cell.valid) {
        result.state_hash_ = mix(result.state_hash_, static_cast<std::uint64_t>(cell.downstream + 1));
        result.state_hash_ = mix(result.state_hash_, cell.accumulation);
        result.state_hash_ = mix(result.state_hash_, cell.watershed_id);
    }
    result.metrics_.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

const HydrologyCell* HydrologySnapshot::find(std::int64_t global_x, std::int64_t global_z) const noexcept {
    if (global_x < origin_x_ || global_z < origin_z_ || global_x >= origin_x_ + width_ || global_z >= origin_z_ + height_) return nullptr;
    if(sparse_) {
        const auto found=std::lower_bound(cells_.begin(),cells_.end(),std::pair{global_x,global_z},[](const auto& cell,const auto& key){
            return cell.global_z!=key.second?cell.global_z<key.second:cell.global_x<key.first;});
        return found!=cells_.end()&&found->global_x==global_x&&found->global_z==global_z&&found->valid?&*found:nullptr;
    }
    const auto& cell = cells_[static_cast<std::size_t>(global_z - origin_z_) * static_cast<std::size_t>(width_) +
        static_cast<std::size_t>(global_x - origin_x_)];
    return cell.valid ? &cell : nullptr;
}

bool HydrologySnapshot::validate() const noexcept {
    std::unordered_set<std::uint64_t> watersheds;
    for (std::size_t index = 0; index < cells_.size(); ++index) {
        const auto& cell = cells_[index];
        if (!cell.valid) continue;
        if (!std::isfinite(cell.height) || !std::isfinite(cell.slope) || cell.slope < 0.0f || cell.accumulation == 0 || cell.watershed_id == 0) return false;
        if (cell.downstream >= 0) {
            if (static_cast<std::size_t>(cell.downstream) >= cells_.size() || !cells_[static_cast<std::size_t>(cell.downstream)].valid ||
                cells_[static_cast<std::size_t>(cell.downstream)].height > cell.height) return false;
        }
        std::unordered_set<std::int32_t> seen;
        auto cursor = static_cast<std::int32_t>(index);
        while (cursor >= 0) {
            if (!seen.insert(cursor).second) return false;
            cursor = cells_[static_cast<std::size_t>(cursor)].downstream;
        }
        watersheds.insert(cell.watershed_id);
    }
    return std::all_of(river_segments_.begin(), river_segments_.end(), [this](const auto& segment) {
        const auto from = std::find_if(river_nodes_.begin(), river_nodes_.end(), [&](const auto& node) { return node.id == segment.from_node; });
        const auto to = std::find_if(river_nodes_.begin(), river_nodes_.end(), [&](const auto& node) { return node.id == segment.to_node; });
        return from != river_nodes_.end() && to != river_nodes_.end();
    });
}

const HydrologySnapshot& HydrologySystem::rebuild(const TerrainHeightfield& terrain) {
    return rebuild(terrain, {});
}

const HydrologySnapshot& HydrologySystem::rebuild(const TerrainHeightfield& terrain, std::span<const TerrainPageCoord> pages) {
    const auto start = std::chrono::steady_clock::now();
    snapshot_ = HydrologySnapshot::build(terrain, pages, config_);
    update_metrics_ = {};
    update_metrics_.resident_pages = pages.empty() ? terrain.resident_pages().size() : pages.size();
    update_metrics_.recomputed_cells = snapshot_.cells().size();
    update_metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    update_metrics_.derived = snapshot_.metrics();
    return snapshot_;
}

const HydrologySnapshot& HydrologySystem::rebuild_after_terrain_edit(const TerrainHeightfield& terrain,
    std::span<const TerrainPageCoord> changed_pages) {
    const auto start = std::chrono::steady_clock::now();
    std::unordered_set<TerrainPageCoord, TerrainPageCoordHash> changed(changed_pages.begin(), changed_pages.end());
    const auto stride = static_cast<std::int64_t>(terrain.config().resolution - 1U);
    std::unordered_set<std::uint64_t> previous_downstream;
    std::vector<bool> visited(snapshot_.cells().size(), false);
    for (std::size_t index = 0; index < snapshot_.cells().size(); ++index) {
        const auto& cell = snapshot_.cells()[index];
        if (!cell.valid) continue;
        const auto page = TerrainPageCoord{static_cast<std::int32_t>(floor_div(cell.global_x, stride)), static_cast<std::int32_t>(floor_div(cell.global_z, stride))};
        if (!changed.contains(page)) continue;
        auto cursor = static_cast<std::int32_t>(index);
        while (cursor >= 0 && static_cast<std::size_t>(cursor) < snapshot_.cells().size()) {
            const auto cursor_index = static_cast<std::size_t>(cursor);
            const auto& downstream = snapshot_.cells()[cursor_index];
            if (!downstream.valid || visited[cursor_index]) break;
            visited[cursor_index] = true;
            previous_downstream.insert(coordinate_id(downstream.global_x, downstream.global_z));
            cursor = downstream.downstream;
        }
    }
    snapshot_ = HydrologySnapshot::build(terrain, {}, config_);
    update_metrics_ = {};
    update_metrics_.changed_pages = changed_pages.size();
    update_metrics_.resident_pages = terrain.resident_pages().size();
    update_metrics_.recomputed_cells = snapshot_.cells().size();
    for (const auto& cell : snapshot_.cells()) {
        if (!cell.valid) continue;
        const auto page = TerrainPageCoord{static_cast<std::int32_t>(floor_div(cell.global_x, stride)), static_cast<std::int32_t>(floor_div(cell.global_z, stride))};
        if (changed.contains(page)) ++update_metrics_.affected_cells;
    }
    update_metrics_.downstream_cells = previous_downstream.empty() ? update_metrics_.affected_cells : previous_downstream.size();
    update_metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    update_metrics_.derived = snapshot_.metrics();
    return snapshot_;
}

} // namespace metroplex::terrain
