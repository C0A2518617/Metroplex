#include "engine/graphics/rail_cant.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/graphics/train_selection.h"
#include "engine/graphics/asset_preview.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <memory>
#include <system_error>

namespace metroplex::app {
namespace {

bool ensure_parent_directory(const std::filesystem::path& path, std::string& error) {
    std::error_code filesystem_error;
    const auto parent = path.parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, filesystem_error);
    if (!filesystem_error) return true;
    error = "Could not create rail preset artifact directory: " + filesystem_error.message();
    return false;
}

const rail::RailService* find_service(const rail::RailNetwork& network,
    rail::RailServiceId id) {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const auto& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

constexpr std::uint64_t initial_binding_hash = 1469598103934665603ULL;

std::uint64_t mix_binding_hash(std::uint64_t hash, std::uint64_t value) noexcept {
    return (hash ^ value) * 1099511628211ULL;
}

bool is_operating_vehicle(rail::RailVehicleStatus status) noexcept {
    return status == rail::RailVehicleStatus::Running ||
        status == rail::RailVehicleStatus::Dwelling ||
        status == rail::RailVehicleStatus::SignalHeld;
}

bool valid_asset_revision(const assets::AssetRevision& revision) noexcept {
    return revision.id != assets::AssetUuid{} && revision.revision != 0U;
}

constexpr std::size_t maximum_cached_station_decorators = 8U;

std::string lowercase_extension(std::string_view path) {
    auto extension = std::filesystem::path(path).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return extension;
}

bool station_asset_is_renderable(const assets::AssetDocument& document,
    std::string& error) {
    const auto extension = lowercase_extension(document.mesh_path);
    if (extension == ".obj") return true;
    error = "Station assets currently render OBJ meshes only; selected asset uses " +
        (extension.empty() ? std::string{"a path without a mesh extension"} : extension);
    return false;
}

bool validate_station_asset_binding(const rail::StationDocumentRevision& binding,
    const assets::PublishedAssetCatalog& catalog, std::string& error) {
    const auto* document = catalog.resolve(binding.source_asset);
    if (document == nullptr) {
        error = "Station asset revision is missing from the published asset catalog";
        return false;
    }
    return station_asset_is_renderable(*document, error);
}

graphics::RailPresetPlacement station_placement(const rail::RailNetwork& network,
    const rail::RailStation& station, double fallback_x, double fallback_z,
    double fallback_elevation) {
    graphics::RailPresetPlacement placement{fallback_x, fallback_z, fallback_elevation, 0.0};
    placement = {station.x, station.z, station.elevation, 0.0};
    // The first station recipe has canonical east-west physical ports.  An
    // approach may arrive diagonally, but rotating only its render asset would
    // make the visible track disagree with snapping and routing topology.
    (void)network;
    return placement;
}

bool station_visual_intersects_bounds(const rail::RailStation& station,
    const graphics::RoadRenderBounds* bounds) noexcept {
    if (bounds == nullptr) return true;
    constexpr double half_x = rail::rail_standard_station_half_length + 0.5;
    // Include the public-side station hall, not just the tracks/platforms.
    // The authored preset reaches z=10.975m; keep tile-edge culling conservative.
    constexpr double half_z = 11.1;
    return station.x + half_x >= bounds->minimum_x &&
        station.x - half_x <= bounds->maximum_x &&
        station.z + half_z >= bounds->minimum_y &&
        station.z - half_z <= bounds->maximum_y;
}

graphics::RoadRenderMesh place_station_decorator(const graphics::RoadRenderMesh& local,
    const graphics::RailPresetPlacement& placement) {
    auto placed = local;
    const double cosine = std::cos(placement.heading_radians);
    const double sine = std::sin(placement.heading_radians);
    for (auto& vertex : placed.vertices) {
        const double local_x = vertex.position[0];
        const double local_z = vertex.position[2];
        vertex.position[0] = static_cast<float>(placement.x + local_x * cosine - local_z * sine);
        vertex.position[1] += static_cast<float>(placement.elevation);
        vertex.position[2] = static_cast<float>(placement.z + local_x * sine + local_z * cosine);
    }
    return placed;
}

bool append_mesh(graphics::RoadRenderMesh& destination,
    const graphics::RoadRenderMesh& source) {
    return graphics::append_rail_visual_mesh(destination, source);
}

} // namespace

bool RailVerticalSliceRuntime::fail(std::string message, std::string* error) {
    status_ = std::move(message);
    if (error != nullptr) *error = status_;
    return false;
}

void RailVerticalSliceRuntime::invalidate_static_visual() noexcept {
    ++static_visual_revision_;
    ++revision_;
}

void RailVerticalSliceRuntime::invalidate_train_visual() noexcept {
    ++train_visual_revision_;
    ++revision_;
}

std::uint64_t RailVerticalSliceRuntime::binding_signature(
    const rail::RailNetwork& network) const noexcept {
    std::uint64_t hash = initial_binding_hash;
    const auto add = [&hash](std::uint64_t value) { hash = mix_binding_hash(hash, value); };
    add(train_runtime_.formation_hash);
    add(train_runtime_.service_id);
    add(train_runtime_.trainsets);

    const auto* service = find_service(network, train_runtime_.service_id);
    if (service == nullptr) return hash;
    add(service->id);
    add(static_cast<std::uint64_t>(service->state));
    add(service->depot_id);
    add(service->assigned_trainsets);
    add(network.depot_has_physical_connection(service->depot_id) ? 1U : 0U);
    // Service edits are cheap to fingerprint here.  RailVehicleRuntime
    // independently validates route edges/nodes every fixed tick, so we do
    // not repeat its O(route * topology lookup) work merely to decide whether
    // a pending asset should retry binding.
    add(service->route_edges.size());
    for (const auto edge_id : service->route_edges) add(edge_id);
    add(service->stops.size());
    for (const auto station : service->stops) add(station);
    add(service->stopping_pattern.size());
    for (const auto stopping : service->stopping_pattern) add(stopping ? 1U : 0U);
    return hash;
}

bool RailVerticalSliceRuntime::bind_train_runtime(const rail::RailNetwork& network,
    std::string& error) {
    if (train_runtime_.service_id == 0U) {
        error = "select a rail service for the train asset";
        return false;
    }

    // The operating service remains the authority for the number of consists
    // assigned to its physically connected depot.  The asset defines the
    // formation and motion properties; it never silently overwrites the
    // player's service allocation while being loaded or previewed.
    auto candidate = std::make_unique<rail::RailVehicleRuntime>();
    const auto result = candidate->bind_service(network, train_runtime_.service_id,
        rail::make_rail_vehicle_motion_spec(train_runtime_));
    if (!result.success()) {
        error = std::string(rail::rail_vehicle_bind_status_message(result.status));
        return false;
    }
    ++train_binding_revision_;
    train_vehicle_runtime_ = std::move(candidate);
    train_binding_error_.clear();
    return true;
}

std::optional<rail::StationDocumentRevision>
RailVerticalSliceRuntime::make_station_binding(const rail::StationDocument& document,
    const rail::StationRuntimeDescriptor& runtime) const {
    // The first asset-backed station intentionally supports one compact,
    // deterministic recipe.  Hash matching proves that loading an artifact
    // did not silently turn a different builder document into this preset.
    for (const auto& component : document.components) {
        if (!valid_asset_revision(component.asset)) continue;
        const auto expected = rail::make_surface_side_platform_station_preset(
            component.asset, component.asset, component.asset);
        rail::StationRuntimeDescriptor expected_runtime;
        if (!rail::compile_station(expected, expected_runtime, nullptr) ||
            expected_runtime.layout_hash != runtime.layout_hash) {
            continue;
        }
        return rail::StationDocumentRevision{
            rail::StationDocumentKind::SurfaceSidePlatform,
            rail::rail_surface_side_platform_recipe_revision, component.asset,
            runtime.layout_hash};
    }
    return std::nullopt;
}

std::optional<rail::StationRuntimeDescriptor>
RailVerticalSliceRuntime::runtime_for_station_binding(
    const rail::StationDocumentRevision& binding) {
    if (binding.kind != rail::StationDocumentKind::SurfaceSidePlatform ||
        binding.recipe_revision != rail::rail_surface_side_platform_recipe_revision ||
        !valid_asset_revision(binding.source_asset) || binding.layout_hash == 0U) {
        return std::nullopt;
    }

    // Station visuals are generated geometry, so rehydration does not need to
    // mutate or look up the asset catalog.  The immutable asset revision is
    // still present in the regenerated document and was validated on publish.
    rail::StationRuntimeDescriptor runtime;
    const auto document = rail::make_surface_side_platform_station_preset(
        binding.source_asset, binding.source_asset, binding.source_asset);
    if (!rail::compile_station(document, runtime, nullptr) ||
        runtime.layout_hash != binding.layout_hash) {
        return std::nullopt;
    }
    return runtime;
}

const graphics::RoadRenderMesh* RailVerticalSliceRuntime::ready_station_asset_decorator(
    const rail::StationDocumentRevision& binding,
    const assets::PublishedAssetCatalog* catalog,
    const std::filesystem::path& asset_root) const {
    if (catalog == nullptr || asset_root.empty()) return nullptr;
    const auto* document = catalog->resolve(binding.source_asset);
    if (document == nullptr) return nullptr;
    const auto document_hash = assets::deterministic_hash(*document);
    const auto normalized_root = asset_root.lexically_normal();
    const auto found = std::find_if(station_decorator_cache_.begin(),
        station_decorator_cache_.end(), [&](const StationDecoratorCacheEntry& entry) {
            return entry.revision == binding.source_asset &&
                entry.document_hash == document_hash && entry.asset_root == normalized_root;
        });
    return found == station_decorator_cache_.end() ? nullptr : &found->mesh;
}

bool RailVerticalSliceRuntime::prime_station_asset_decorators(
    const rail::RailNetwork& network, const assets::PublishedAssetCatalog& catalog,
    const std::filesystem::path& asset_root, std::string* error) {
    if (asset_root.empty()) {
        if (error != nullptr) *error = "Station asset root is empty";
        return false;
    }

    struct DesiredDecorator {
        assets::AssetRevision revision{};
        std::uint64_t document_hash = 0U;
        const assets::AssetDocument* document = nullptr;
    };
    std::vector<DesiredDecorator> desired;
    desired.reserve(maximum_cached_station_decorators);
    std::vector<assets::AssetRevision> requested;
    requested.reserve(maximum_cached_station_decorators);
    bool all_ready = true;
    std::string first_error;
    const auto remember_error = [&](std::string message) {
        all_ready = false;
        if (first_error.empty()) first_error = std::move(message);
    };
    const auto request = [&](const rail::StationDocumentRevision& binding) {
        if (!binding.bound()) return;
        if (std::find(requested.begin(), requested.end(), binding.source_asset) !=
            requested.end()) return;
        if (requested.size() >= maximum_cached_station_decorators) {
            remember_error("Station decorator preload limit reached; remaining stations use structural visuals");
            return;
        }
        requested.push_back(binding.source_asset);
        const auto* document = catalog.resolve(binding.source_asset);
        if (document == nullptr) {
            remember_error("Station asset revision is missing; structural station visual retained");
            return;
        }
        std::string format_error;
        if (!station_asset_is_renderable(*document, format_error)) {
            remember_error(format_error + "; structural station visual retained");
            return;
        }
        desired.push_back({binding.source_asset, assets::deterministic_hash(*document), document});
    };

    // The active authoring preset is the most likely next placement and gets
    // deterministic priority when more than the bounded cache capacity is in
    // view. Placed stations then follow their stable network order.
    if (station_binding_) request(*station_binding_);
    for (const auto& station : network.stations()) request(station.document_revision);

    const auto normalized_root = asset_root.lexically_normal();
    const auto wanted = [&](const StationDecoratorCacheEntry& entry) {
        return std::any_of(desired.begin(), desired.end(), [&](const auto& candidate) {
            return entry.revision == candidate.revision &&
                entry.document_hash == candidate.document_hash &&
                entry.asset_root == normalized_root;
        });
    };
    const auto old_size = station_decorator_cache_.size();
    station_decorator_cache_.erase(std::remove_if(station_decorator_cache_.begin(),
        station_decorator_cache_.end(), [&](const auto& entry) { return !wanted(entry); }),
        station_decorator_cache_.end());
    bool cache_changed = station_decorator_cache_.size() != old_size;

    for (const auto& candidate : desired) {
        const auto cached = std::find_if(station_decorator_cache_.begin(),
            station_decorator_cache_.end(), [&](const auto& entry) {
                return entry.revision == candidate.revision &&
                    entry.document_hash == candidate.document_hash &&
                    entry.asset_root == normalized_root;
            });
        if (cached != station_decorator_cache_.end()) continue;

        graphics::RoadRenderMesh loaded;
        std::string load_error;
        if (!graphics::build_asset_preview_mesh(normalized_root, *candidate.document,
                loaded, &load_error) || loaded.vertices.empty() || loaded.indices.empty()) {
            remember_error(load_error.empty() ?
                "Station OBJ has no drawable geometry; structural station visual retained" :
                "Station OBJ preload failed: " + load_error +
                    "; structural station visual retained");
            continue;
        }
        // The semantic code selects authored station coloring. The importer
        // keeps the high-bit material contract in road_flags for the shader.
        loaded.structural_values.assign(loaded.vertices.size(),
            graphics::rail_station_visual_code);
        station_decorator_cache_.push_back({candidate.revision,
            candidate.document_hash, normalized_root, std::move(loaded)});
        cache_changed = true;
    }

    if (cache_changed) invalidate_static_visual();
    if (error != nullptr) *error = first_error;
    return all_ready;
}

void RailVerticalSliceRuntime::set_train_presentation(bool visible, std::string_view status) {
    if (train_visible_ == visible && status_ == status) return;
    const bool visual_changed = train_visible_ != visible;
    train_visible_ = visible;
    status_.assign(status);
    ++revision_;
    if (visual_changed) ++train_visual_revision_;
}

void RailVerticalSliceRuntime::refresh_train_presentation(const rail::RailNetwork& network,
    const rail::RailVehicleTickResult* tick_result) {
    if (!train_loaded_) return;
    const auto* service = find_service(network, train_runtime_.service_id);
    if (service == nullptr) {
        set_train_presentation(false, "Train asset is waiting: its rail service no longer exists");
        return;
    }
    if (service->state != rail::RailOperatingState::Active) {
        set_train_presentation(false,
            "Train asset is waiting for its rail service to be activated");
        return;
    }
    if (service->depot_id == 0U || !network.depot_has_physical_connection(service->depot_id)) {
        set_train_presentation(false,
            "Train asset is waiting for a physically connected depot");
        return;
    }
    if (service->assigned_trainsets == 0U) {
        set_train_presentation(false,
            "Train asset is waiting for a trainset assignment");
        return;
    }
    if (train_vehicle_runtime_ == nullptr) {
        set_train_presentation(false, train_binding_error_.empty() ?
            "Train asset is waiting for a valid rail route" :
            "Train asset is waiting: " + train_binding_error_);
        return;
    }

    const auto states = train_vehicle_runtime_->states();
    const auto poses = train_vehicle_runtime_->poses();
    if (states.empty() || states.size() != poses.size()) {
        set_train_presentation(false,
            "Train asset is waiting for a valid rail vehicle binding");
        return;
    }

    std::size_t running = 0U;
    std::size_t dwelling = 0U;
    std::size_t signal_held = 0U;
    std::size_t inactive = 0U;
    std::size_t invalid = 0U;
    std::size_t transition_limited = 0U;
    for (std::size_t index = 0U; index < states.size(); ++index) {
        switch (states[index].status) {
        case rail::RailVehicleStatus::Running:
            if (poses[index].valid) ++running;
            else ++invalid;
            break;
        case rail::RailVehicleStatus::Dwelling:
            if (poses[index].valid) ++dwelling;
            else ++invalid;
            break;
        case rail::RailVehicleStatus::SignalHeld:
            if (poses[index].valid) ++signal_held;
            else ++invalid;
            break;
        case rail::RailVehicleStatus::ServiceInactive:
            ++inactive;
            break;
        case rail::RailVehicleStatus::RouteInvalid:
            ++invalid;
            break;
        case rail::RailVehicleStatus::TransitionLimitReached:
            ++transition_limited;
            break;
        }
    }
    if (tick_result != nullptr && tick_result->invalid_vehicles != 0U) ++invalid;
    if (invalid != 0U) {
        set_train_presentation(false,
            "Train asset stopped: its rail route is invalid or disconnected");
        return;
    }
    if (transition_limited != 0U) {
        set_train_presentation(false,
            "Train asset stopped: the rail route has too many short transitions");
        return;
    }
    if (inactive != 0U || running + dwelling + signal_held == 0U) {
        set_train_presentation(false,
            "Train asset is waiting for its rail service to be activated");
        return;
    }
    if (running == 0U && dwelling != 0U) {
        set_train_presentation(true, "Train is dwelling at a station");
        return;
    }
    if (running == 0U && signal_held != 0U) {
        set_train_presentation(true, "Train is held by fixed-block signalling");
        return;
    }
    set_train_presentation(true, "Train is running on its assigned rail service");
}

bool RailVerticalSliceRuntime::generate_station(assets::AssetRevision dependency,
    const assets::PublishedAssetCatalog& catalog,
    const std::filesystem::path& artifact, std::string* error) {
    auto document = rail::make_surface_side_platform_station_preset(
        dependency, dependency, dependency);
    rail::StationRuntimeDescriptor runtime;
    std::string operation_error;
    if (!rail::compile_station(document, catalog, runtime, &operation_error))
        return fail(operation_error.empty() ? "Station preset validation failed" : operation_error, error);
    const auto binding = make_station_binding(document, runtime);
    if (!binding) return fail("Station preset is not a supported immutable surface recipe", error);
    if (!validate_station_asset_binding(*binding, catalog, operation_error))
        return fail(operation_error, error);
    if (!ensure_parent_directory(artifact, operation_error) ||
        !rail::save_station_document(artifact, document, &operation_error)) {
        return fail(operation_error.empty() ? "Station artifact save failed" : operation_error, error);
    }
    station_document_ = std::move(document);
    station_runtime_ = std::move(runtime);
    station_binding_ = *binding;
    dependency_ = dependency;
    station_visible_ = true;
    status_ = "2-platform / 2-track station generated";
    invalidate_static_visual();
    if (error != nullptr) error->clear();
    return true;
}

bool RailVerticalSliceRuntime::generate_train(assets::AssetRevision dependency,
    rail::RailServiceId service, const rail::RailNetwork& network,
    const assets::PublishedAssetCatalog& catalog,
    const std::filesystem::path& artifact, std::string* error) {
    auto document = rail::make_orange_line_commuter_preset(dependency, service);
    rail::TrainRuntimeSpec runtime;
    std::string operation_error;
    if (!rail::compile_train(document, network, catalog, runtime, &operation_error))
        return fail(operation_error.empty() ? "Train preset validation failed" : operation_error, error);
    if (!ensure_parent_directory(artifact, operation_error) ||
        !rail::save_train_document(artifact, document, &operation_error)) {
        return fail(operation_error.empty() ? "Train artifact save failed" : operation_error, error);
    }
    train_document_ = std::move(document);
    train_runtime_ = std::move(runtime);
    dependency_ = dependency;
    train_loaded_ = true;
    ++train_binding_revision_;
    train_vehicle_runtime_.reset();
    // A newly authored formation must replace any already submitted dynamic
    // overlay even when its presentation state remains hidden while it binds.
    invalidate_train_visual();
    pending_binding_signature_ = binding_signature(network);
    binding_attempted_ = true;
    topology_rebind_attempted_ = false;
    if (!bind_train_runtime(network, operation_error)) {
        train_binding_error_ = operation_error;
        set_train_presentation(false, "Train asset generated; waiting: " + operation_error);
    } else {
        refresh_train_presentation(network);
    }
    if (error != nullptr) error->clear();
    return true;
}

bool RailVerticalSliceRuntime::restore_generated_train(
    assets::AssetRevision dependency, rail::RailServiceId service,
    const rail::RailNetwork& network, std::string* error) {
    auto document = rail::make_orange_line_commuter_preset(dependency, service);
    rail::TrainRuntimeSpec runtime;
    std::string operation_error;
    if (!rail::compile_train(document, network, runtime, &operation_error))
        return fail(operation_error.empty() ?
            "Saved train preset validation failed" : operation_error, error);

    train_document_ = std::move(document);
    train_runtime_ = std::move(runtime);
    dependency_ = dependency;
    train_loaded_ = true;
    ++train_binding_revision_;
    train_vehicle_runtime_.reset();
    invalidate_train_visual();
    pending_binding_signature_ = binding_signature(network);
    binding_attempted_ = true;
    topology_rebind_attempted_ = false;
    if (!bind_train_runtime(network, operation_error)) {
        train_binding_error_ = operation_error;
        set_train_presentation(false,
            "Saved train restored; waiting: " + operation_error);
    } else {
        refresh_train_presentation(network);
    }
    if (error != nullptr) error->clear();
    return true;
}

bool RailVerticalSliceRuntime::load_station(const std::filesystem::path& artifact,
    const assets::PublishedAssetCatalog& catalog, std::string* error) {
    rail::StationDocument document;
    rail::StationRuntimeDescriptor runtime;
    std::string operation_error;
    if (!rail::load_station_document(artifact, document, &operation_error) ||
        !rail::compile_station(document, catalog, runtime, &operation_error)) {
        return fail(operation_error.empty() ? "Station artifact load failed" : operation_error, error);
    }
    const auto binding = make_station_binding(document, runtime);
    if (!binding) return fail("Station artifact is not a supported immutable surface recipe", error);
    if (!validate_station_asset_binding(*binding, catalog, operation_error))
        return fail(operation_error, error);
    station_document_ = std::move(document);
    station_runtime_ = std::move(runtime);
    station_binding_ = *binding;
    dependency_ = binding->source_asset;
    station_visible_ = true;
    status_ = "Station artifact loaded";
    invalidate_static_visual();
    if (error != nullptr) error->clear();
    return true;
}

bool RailVerticalSliceRuntime::load_train(const std::filesystem::path& artifact,
    const rail::RailNetwork& network, const assets::PublishedAssetCatalog& catalog,
    std::string* error) {
    rail::TrainDocument document;
    rail::TrainRuntimeSpec runtime;
    std::string operation_error;
    if (!rail::load_train_document(artifact, document, &operation_error) ||
        !rail::compile_train(document, network, catalog, runtime, &operation_error)) {
        return fail(operation_error.empty() ? "Train artifact load failed" : operation_error, error);
    }
    train_document_ = std::move(document);
    train_runtime_ = std::move(runtime);
    dependency_ = train_document_.cars.front().asset;
    train_loaded_ = true;
    ++train_binding_revision_;
    train_vehicle_runtime_.reset();
    invalidate_train_visual();
    pending_binding_signature_ = binding_signature(network);
    binding_attempted_ = true;
    topology_rebind_attempted_ = false;
    if (!bind_train_runtime(network, operation_error)) {
        train_binding_error_ = operation_error;
        set_train_presentation(false, "Train asset loaded; waiting: " + operation_error);
    } else {
        refresh_train_presentation(network);
    }
    if (error != nullptr) error->clear();
    return true;
}

void RailVerticalSliceRuntime::tick(const rail::RailNetwork& network) {
    if (!train_loaded_) return;

    const auto signature = binding_signature(network);
    if (signature != pending_binding_signature_) {
        pending_binding_signature_ = signature;
        binding_attempted_ = false;
        topology_rebind_attempted_ = false;
        ++train_binding_revision_;
        train_vehicle_runtime_.reset();
    }
    if (train_vehicle_runtime_ == nullptr && !binding_attempted_) {
        binding_attempted_ = true;
        std::string operation_error;
        if (!bind_train_runtime(network, operation_error)) {
            train_binding_error_ = operation_error;
            set_train_presentation(false, "Train asset is waiting: " + operation_error);
            return;
        }
    }
    if (train_vehicle_runtime_ == nullptr) {
        refresh_train_presentation(network);
        return;
    }
    auto result = train_vehicle_runtime_->tick(network);
    // Topology edits are detected by RailVehicleRuntime itself.  Rebind once
    // against the edited route so a valid speed/geometry change restarts the
    // consist deterministically; an invalid route remains hidden until a
    // subsequent service/depot edit changes the pending signature.
    if (result.invalid_vehicles != 0U && !topology_rebind_attempted_) {
        topology_rebind_attempted_ = true;
        ++train_binding_revision_;
        train_vehicle_runtime_.reset();
        binding_attempted_ = true;
        std::string operation_error;
        if (!bind_train_runtime(network, operation_error)) {
            train_binding_error_ = operation_error;
            set_train_presentation(false, "Train asset stopped: " + operation_error);
            return;
        }
        result = train_vehicle_runtime_->tick(network);
    }
    refresh_train_presentation(network, &result);
    // The renderer uses this revision as its pose cache key.  Increment only
    // from the simulation fixed tick (or an explicit presentation change),
    // never from a frame-time animation path.
    if (result.running_vehicles != 0U || result.dwelling_vehicles != 0U)
        invalidate_train_visual();
}

void RailVerticalSliceRuntime::clear_station() noexcept {
    station_visible_ = false;
    station_document_ = {};
    station_runtime_ = {};
    station_binding_.reset();
    // A placed station owns its own immutable binding in RailNetwork.  Closing
    // the authoring preset must never make previously built stations vanish.
    status_ = "Station preset cleared; placed station assets remain";
    invalidate_static_visual();
}

void RailVerticalSliceRuntime::clear_train() noexcept {
    train_visible_ = false;
    train_loaded_ = false;
    train_document_ = {};
    train_runtime_ = {};
    ++train_binding_revision_;
    train_vehicle_runtime_.reset();
    train_binding_error_.clear();
    pending_binding_signature_ = 0U;
    binding_attempted_ = false;
    topology_rebind_attempted_ = false;
    status_ = "Train visual removed; artifact retained";
    invalidate_train_visual();
}

bool RailVerticalSliceRuntime::remove_trainset(rail::RailNetwork& network,
    std::uint32_t trainset_index) {
    if (!train_visible_ || train_vehicle_runtime_ == nullptr ||
        !train_vehicle_runtime_->remove_trainset(network, train_runtime_.service_id, trainset_index))
        return false;
    ++train_binding_revision_;
    // Allocation is already changed by the runtime. Acknowledge this signature
    // so the authored renderer does not rebind/teleport every surviving train.
    pending_binding_signature_ = binding_signature(network);
    refresh_train_presentation(network);
    invalidate_train_visual();
    return true;
}

std::span<const rail::RailVehiclePose> RailVerticalSliceRuntime::train_poses() const noexcept {
    return train_vehicle_runtime_ == nullptr ? std::span<const rail::RailVehiclePose>{} :
        train_vehicle_runtime_->poses();
}

std::span<const rail::RailVehicleState> RailVerticalSliceRuntime::train_states() const noexcept {
    return train_vehicle_runtime_ == nullptr ? std::span<const rail::RailVehicleState>{} :
        train_vehicle_runtime_->states();
}

double RailVerticalSliceRuntime::visual_dwell_seconds(const rail::RailNetwork& network,
    std::size_t vehicle_index) const noexcept {
    return train_vehicle_runtime_ == nullptr ? 0.0 :
        train_vehicle_runtime_->visual_dwell_seconds(network, vehicle_index);
}

std::optional<rail::RailVehicleRuntimePersistentState>
RailVerticalSliceRuntime::capture_train_runtime_state() const {
    if (train_vehicle_runtime_ == nullptr) return std::nullopt;
    return train_vehicle_runtime_->capture_persistent_state();
}

bool RailVerticalSliceRuntime::restore_train_runtime_state(const rail::RailNetwork& network,
    const rail::RailVehicleRuntimePersistentState& state, std::string* error) {
    if (!train_loaded_ || train_vehicle_runtime_ == nullptr)
        return fail("Train runtime must be rebuilt before restoring vehicle state", error);
    auto restored_state = state;
    for (auto& binding : restored_state.bindings) {
        if (binding.service_id != train_runtime_.service_id)
            return fail("Saved train runtime references a different authored service", error);
        // The reconstructed document owns the physical dimensions. Older
        // saves stored only body lengths (or body span including gaps), so
        // never let the saved binding replace its newly compiled envelope.
        // Vehicle positions, allocation, and other motion properties remain
        // exactly as saved; only the physical-envelope contract changed.
        binding.motion.train_length_metres = train_runtime_.length;
    }
    std::string restore_error;
    if (!train_vehicle_runtime_->restore_persistent_state(network, restored_state, &restore_error))
        return fail(restore_error.empty() ? "Train vehicle state restore failed" :
            restore_error, error);
    refresh_train_presentation(network);
    invalidate_train_visual();
    if (error != nullptr) error->clear();
    return true;
}

bool RailVerticalSliceRuntime::append_static_visuals(graphics::RoadRenderMesh& rail_mesh,
    const rail::RailNetwork& network, double fallback_x, double fallback_z,
    double fallback_elevation, RailVerticalSliceMeshMetrics* metrics,
    const graphics::RoadRenderBounds* render_bounds,
    const assets::PublishedAssetCatalog* asset_catalog,
    const std::filesystem::path& asset_root,
    std::vector<graphics::RailObjectRenderRange>* object_ranges) const {
    if (metrics != nullptr) *metrics = {};
    graphics::RoadRenderMesh station_mesh;
    std::vector<graphics::RailObjectRenderRange> local_ranges;
    const auto vertex_offset=rail_mesh.vertices.size(),index_offset=rail_mesh.indices.size();
    RailVerticalSliceMeshMetrics built_metrics;
    if (!build_static_visuals(station_mesh, network, fallback_x, fallback_z, fallback_elevation,
        &built_metrics, render_bounds, asset_catalog, asset_root,object_ranges ? &local_ranges : nullptr) || !append_mesh(rail_mesh, station_mesh)) return false;
    if (object_ranges) for(auto range:local_ranges) {
        range.first_vertex+=vertex_offset;range.first_index+=index_offset;object_ranges->push_back(range);
    }
    if (metrics != nullptr) *metrics = built_metrics;
    return true;
}

bool RailVerticalSliceRuntime::append_static_visuals(graphics::RailMeshPresentation& rail_mesh,
    const rail::RailNetwork& network, double fallback_x, double fallback_z,
    double fallback_elevation, RailVerticalSliceMeshMetrics* metrics,
    const graphics::RoadRenderBounds* render_bounds,
    const assets::PublishedAssetCatalog* asset_catalog,
    const std::filesystem::path& asset_root,
    std::vector<graphics::RailObjectRenderRange>* object_ranges) const {
    if (metrics != nullptr) *metrics = {};
    graphics::RoadRenderMesh station_mesh;
    std::vector<graphics::RailObjectRenderRange> local_ranges;
    const auto vertex_offset=rail_mesh.mesh().vertices.size(),index_offset=rail_mesh.mesh().indices.size();
    RailVerticalSliceMeshMetrics built_metrics;
    if (!build_static_visuals(station_mesh, network, fallback_x, fallback_z, fallback_elevation,
        &built_metrics, render_bounds, asset_catalog, asset_root,object_ranges ? &local_ranges : nullptr) || !rail_mesh.append(station_mesh)) return false;
    if (object_ranges) for(auto range:local_ranges) {
        range.first_vertex+=vertex_offset;range.first_index+=index_offset;object_ranges->push_back(range);
    }
    if (metrics != nullptr) *metrics = built_metrics;
    return true;
}

bool RailVerticalSliceRuntime::build_static_visuals(graphics::RoadRenderMesh& station_mesh,
    const rail::RailNetwork& network, double fallback_x, double fallback_z,
    double fallback_elevation, RailVerticalSliceMeshMetrics* metrics,
    const graphics::RoadRenderBounds* render_bounds,
    const assets::PublishedAssetCatalog* asset_catalog,
    const std::filesystem::path& asset_root,
    std::vector<graphics::RailObjectRenderRange>* object_ranges) const {
    if (metrics != nullptr) *metrics = {};
    bool active_binding_is_placed = false;
    for (const auto& station : network.stations()) {
        if (!station.document_revision.bound()) continue;
        active_binding_is_placed = active_binding_is_placed ||
            (station_binding_ && station.document_revision == *station_binding_);
        if (!station_visual_intersects_bounds(station, render_bounds)) continue;
        const auto runtime = runtime_for_station_binding(station.document_revision);
        if (!runtime) continue;
        const auto vertex_begin=station_mesh.vertices.size(),index_begin=station_mesh.indices.size();
        auto placement = station_placement(network, station, fallback_x, fallback_z,
            fallback_elevation);
        placement.station_name = station.name;
        const auto visual = graphics::build_station_preset_visual(*runtime,
            placement);
        if (visual.vertices.empty() || !append_mesh(station_mesh, visual)) return false;
        if (const auto* decorator = ready_station_asset_decorator(station.document_revision,
                asset_catalog, asset_root)) {
            const auto placed = place_station_decorator(*decorator, placement);
            if (!append_mesh(station_mesh, placed)) return false;
        }
        if (object_ranges) object_ranges->push_back({graphics::RailObjectKind::Station,station.id,
            vertex_begin,station_mesh.vertices.size()-vertex_begin,index_begin,station_mesh.indices.size()-index_begin});
    }
    // The active authoring preset is a preview, not shared placed state.  Show
    // it at the editor fallback only until a station with that exact immutable
    // binding exists; clearing the preset never removes placed station assets.
    if (station_visible_ && station_binding_ && !active_binding_is_placed) {
        const graphics::RailPresetPlacement preview{fallback_x, fallback_z,
            fallback_elevation, 0.0};
        const auto visual = graphics::build_station_preset_visual(station_runtime_, preview);
        if (visual.vertices.empty() || !append_mesh(station_mesh, visual)) return false;
        if (const auto* decorator = ready_station_asset_decorator(*station_binding_, asset_catalog,
                asset_root)) {
            const auto placed = place_station_decorator(*decorator, preview);
            if (!append_mesh(station_mesh, placed)) return false;
        }
    }
    if (metrics != nullptr) {
        metrics->vertices = station_mesh.vertices.size();
        metrics->indices = station_mesh.indices.size();
        metrics->additional_upload_bytes = metrics->vertices * sizeof(graphics::RoadRenderVertex) +
            metrics->indices * sizeof(std::uint32_t) + metrics->vertices * sizeof(std::uint8_t);
    }
    return true;
}

bool RailVerticalSliceRuntime::build_train_visuals(graphics::RoadRenderMesh& train_mesh,
    const rail::RailNetwork& network, RailVerticalSliceMeshMetrics* metrics,
    rail::RailServiceId hidden_service,
    std::uint32_t hidden_trainset,
    double fixed_tick_interpolation, const terrain::TerrainHeightfield* terrain,
    const graphics::RoadRenderBounds* render_bounds, rail::RailServiceId selected_service,
    std::uint32_t selected_trainset, const rail::StationPedestrianRuntime* pedestrians,
    graphics::RoadRenderMesh* selected_geometry, rail::RailServiceId hovered_service,
    std::uint32_t hovered_trainset, graphics::RoadRenderMesh* hovered_geometry,
    std::vector<graphics::IndividualVisualRange>* individuals) const {
    if (metrics != nullptr) *metrics = {};
    train_mesh = {};
    if (train_visible_) {
        if (train_vehicle_runtime_ == nullptr) return false;
        const auto states = train_vehicle_runtime_->states();
        const auto poses = train_vehicle_runtime_->poses();
        graphics::RailTrainElevationResolver train_elevations(network, terrain, render_bounds);
        const auto& train_cant=graphics::rail_cant_profile(network);
        const double interpolation = std::clamp(fixed_tick_interpolation, 0.0, 1.0);
        if (states.empty() || states.size() != poses.size()) return false;
        std::size_t visible_pose_count = 0U;
        std::size_t hidden_pose_count = 0U;
        for (std::size_t index = 0U; index < poses.size(); ++index) {
            if (!poses[index].valid || !is_operating_vehicle(states[index].status)) continue;
            ++visible_pose_count;
            if (poses[index].service_id == hidden_service &&
                poses[index].trainset_index == hidden_trainset) {
                ++hidden_pose_count;
                continue;
            }
            std::vector<graphics::RailPresetPlacement> car_placements;
            car_placements.reserve(train_document_.cars.size());
            const double body_span = rail::train_formation_body_span(train_document_);
            double formation_cursor = -body_span * 0.5;
            const double visual_offset = train_vehicle_runtime_->visual_interpolation_offset(index, interpolation);
            for (const auto& car : train_document_.cars) {
                const double formation_offset = formation_cursor + car.length * 0.5;
                std::optional<rail::RailVehiclePose> car_pose;
                if (poses[index].dwelling) {
                    car_pose = poses[index];
                    car_pose->x += std::cos(poses[index].heading_radians) * (formation_offset + visual_offset);
                    car_pose->z += std::sin(poses[index].heading_radians) * (formation_offset + visual_offset);
                } else {
                    car_pose = train_vehicle_runtime_->pose_at_formation_offset(
                        network, index, formation_offset + visual_offset);
                }
                if (!car_pose) {
                    car_placements.clear();
                    break;
                }
                car_pose->elevation = train_elevations.formation_elevation(*car_pose);
                const auto doors=rail::rail_door_state(network,states[index],poses[index],
                    train_vehicle_runtime_->visual_dwell_seconds(network,index));
                car_placements.push_back({car_pose->x, car_pose->z,
                    car_pose->elevation, car_pose->heading_radians,
                    train_vehicle_runtime_->visual_route_metres(index),doors.opening,doors.side});
                car_placements.back().rig=graphics::rail_vehicle_render_rig(network,*train_vehicle_runtime_,
                    index,formation_offset,car.length,train_elevations,visual_offset,&train_cant);
                if (const auto* service=find_service(network,poses[index].service_id)) {
                    car_placements.back().line_name=service->name;
                    car_placements.back().service_type=service->type;
                    if (!service->stops.empty()) {
                        const auto terminal=service->circular||!states[index].travelling_forward?
                            service->stops.front():service->stops.back();
                        for (const auto& station:network.stations()) if (station.id==terminal) {
                            car_placements.back().destination_name=station.name; break;
                        }
                    }
                }
                formation_cursor += car.length + rail::train_coupling_gap_metres;
            }
            if (car_placements.size() != train_document_.cars.size()) return false;
            const auto vehicle_mesh = graphics::build_commuter_train_visual(
                train_document_, car_placements);
            if (vehicle_mesh.vertices.empty() || !append_mesh(train_mesh, vehicle_mesh)) return false;
            if (selected_geometry && poses[index].service_id == selected_service && poses[index].trainset_index == selected_trainset)
                graphics::append_selected_train_geometry(*selected_geometry,vehicle_mesh,0U,0U);
            if (hovered_geometry && poses[index].service_id == hovered_service && poses[index].trainset_index == hovered_trainset)
                graphics::append_selected_train_geometry(*hovered_geometry,vehicle_mesh,0U,0U);
            if (!selected_geometry && poses[index].service_id == selected_service && poses[index].trainset_index == selected_trainset) {
                for (std::size_t car = 0U; car < car_placements.size(); ++car) {
                    const auto& placement = car_placements[car];
                    graphics::append_train_selection_outline(train_mesh, {placement.x, placement.z,
                        placement.elevation + rail::rail_train_contact_height, placement.heading_radians,
                        train_document_.cars[car].length, 3.0, 4.15});
                }
            }
            const bool managed_station = pedestrians && std::any_of(network.stations().begin(),
                network.stations().end(), [&](const auto& station) {
                    return station.id == states[index].dwelling_station_id && rail::rail_station_supports_modules(station);
                });
            if(!car_placements.empty() && !managed_station) {
                const auto middle=car_placements.size()/2;
                auto exchange_pose=poses[index];
                exchange_pose.x=car_placements[middle].x;
                exchange_pose.z=car_placements[middle].z;
                exchange_pose.elevation=car_placements[middle].elevation;
                exchange_pose.heading_radians=car_placements[middle].heading_radians;
                graphics::append_rail_platform_exchange(train_mesh,network,states[index],exchange_pose,
                    train_document_.cars[middle].length,
                    train_vehicle_runtime_->visual_dwell_seconds(network,index),individuals);
            }
        }
        if (train_mesh.vertices.empty() &&
            (visible_pose_count == 0U || hidden_pose_count != visible_pose_count)) return false;
    }
    if (metrics != nullptr) {
        metrics->vertices = train_mesh.vertices.size();
        metrics->indices = train_mesh.indices.size();
        metrics->additional_upload_bytes = metrics->vertices * sizeof(graphics::RoadRenderVertex) +
            metrics->indices * sizeof(std::uint32_t) + metrics->vertices * sizeof(std::uint8_t);
        // The independent renderer overlay uses its own draw/upload.
        metrics->additional_draws = train_mesh.indices.empty() ? 0U : 1U;
        metrics->additional_uploads = 1U;
    }
    return true;
}

bool RailVerticalSliceRuntime::append_visuals(graphics::RoadRenderMesh& rail_mesh,
    const rail::RailNetwork& network, double visual_time_seconds,
    double fallback_x, double fallback_z, double fallback_elevation,
    RailVerticalSliceMeshMetrics* metrics) const {
    // Rendering is intentionally read-only.  Train poses advance only from
    // tick(), which keeps the asset train deterministic at any frame rate.
    (void)visual_time_seconds;
    RailVerticalSliceMeshMetrics static_metrics;
    RailVerticalSliceMeshMetrics train_metrics;
    if (!append_static_visuals(rail_mesh, network, fallback_x, fallback_z,
            fallback_elevation, &static_metrics)) return false;
    graphics::RoadRenderMesh train_mesh;
    if (!build_train_visuals(train_mesh, network, &train_metrics) ||
        !append_mesh(rail_mesh, train_mesh))
        return false;
    if (metrics != nullptr) {
        metrics->vertices = static_metrics.vertices + train_metrics.vertices;
        metrics->indices = static_metrics.indices + train_metrics.indices;
        metrics->additional_upload_bytes = static_metrics.additional_upload_bytes +
            train_metrics.additional_upload_bytes;
        // Compatibility callers append into a single mesh, so they do not
        // add a distinct renderer draw/upload.
        metrics->additional_draws = 0U;
        metrics->additional_uploads = 0U;
    }
    return true;
}

} // namespace metroplex::app
