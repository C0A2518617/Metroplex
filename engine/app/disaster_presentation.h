#pragma once
#include "engine/graphics/building_debris.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/simulation/disasters.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace metroplex::app {
// A presentation cache only. Authoritative rubble references and their asset
// bindings are saved in the city; loading regenerates the settled geometry.
class DisasterPresentation {
public:
    void reset() { debris_.clear(); revision_ = 0; last_hash_ = ~std::uint64_t{0}; scan_ = 0; }
    void damaged(building::BuildingReference ref, double damage,
        const building::ParcelBuildingSystem& buildings, std::uint64_t tick) {
        const auto* body = buildings.find(ref);
        if (body && body->condition <= damage) {
            debris_[ref.id] = {ref, tick, false, {}};
            ++revision_;
        }
    }
    std::optional<graphics::RoadRenderMesh> update(const simulation::DisasterSystem& disasters,
        const building::ParcelBuildingSystem& buildings, const assets::GrowableBuildingCatalog& catalog,
        const std::filesystem::path& asset_root, const terrain::TerrainHeightfield& terrain,
        std::uint64_t tick, double camera_x, double camera_z, double radius) {
        const auto nearby = [&](building::BuildingReference ref) {
            const auto* body = buildings.find(ref);
            const auto* parcel = body ? buildings.find(body->parcel) : nullptr;
            return parcel && std::hypot(parcel->footprint.center_x - camera_x,
                parcel->footprint.center_z - camera_z) < radius;
        };
        const auto old_size = debris_.size();
        std::erase_if(debris_, [&](const auto& entry) {
            return !disasters.is_rubble(entry.second.ref) || !nearby(entry.second.ref);
        });
        if (debris_.size() != old_size) ++revision_;
        // Bounded discovery avoids a whole-city scan when viewing a large event.
        const auto rubble = disasters.rubble();
        for (std::size_t count = 0; count < std::min<std::size_t>(256, rubble.size()); ++count) {
            scan_ %= rubble.size();
            const auto ref = rubble[scan_++];
            if (nearby(ref)) debris_.try_emplace(ref.id, Entry{ref, 0, false, {}});
        }
        // Authoring capture can load an asset. Queue at most one per frame; the
        // cached body is reused through the whole animation and while settled.
        for (auto& [id, entry] : debris_) {
            if (entry.ready) continue;
            graphics::RoadRenderMesh body;
            if (graphics::capture_growable_building_body_mesh(buildings, catalog, asset_root,
                    &terrain, tick, id, body))
                entry.shape = graphics::build_building_debris_template(body, id);
            entry.ready = true; ++revision_;
            break;
        }
        auto hash = revision_;
        for (const auto& [id, entry] : debris_)
            hash = hash * 1099511628211ULL ^ (id + animation_step(entry, tick));
        if (hash == last_hash_) return {};
        last_hash_ = hash;
        graphics::RoadRenderMesh result;
        for (const auto& [id, entry] : debris_) {
            (void)id;
            if (!entry.ready) continue;
            auto mesh = graphics::build_building_debris_mesh(entry.shape,
                static_cast<float>(animation_step(entry, tick)) / 40.F, &terrain);
            const auto offset = static_cast<std::uint32_t>(result.vertices.size());
            result.vertices.insert(result.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
            for (const auto index : mesh.indices) result.indices.push_back(offset + index);
        }
        return result;
    }
private:
    struct Entry {
        building::BuildingReference ref{};
        std::uint64_t began = 0;
        bool ready = false;
        graphics::BuildingDebrisTemplate shape;
    };
    static std::uint64_t animation_step(const Entry& entry, std::uint64_t tick) {
        return entry.began == 0 ? 40 : std::min<std::uint64_t>(40, (tick - std::min(tick, entry.began)) / 2);
    }
    std::map<building::BuildingId, Entry> debris_;
    std::uint64_t revision_ = 0, last_hash_ = ~std::uint64_t{0};
    std::size_t scan_ = 0;
};
}
