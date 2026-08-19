#include "engine/app/rail_vertical_slice.h"

#include <algorithm>
#include <cmath>
#include <limits>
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

const rail::RailNode* find_node(const rail::RailNetwork& network, rail::RailNodeId id) {
    const auto found = std::find_if(network.nodes().begin(), network.nodes().end(),
        [id](const auto& node) { return node.id == id; });
    return found == network.nodes().end() ? nullptr : &*found;
}

const rail::RailEdge* find_edge(const rail::RailNetwork& network, rail::RailEdgeId id) {
    const auto found = std::find_if(network.edges().begin(), network.edges().end(),
        [id](const auto& edge) { return edge.id == id; });
    return found == network.edges().end() ? nullptr : &*found;
}

const rail::RailService* find_service(const rail::RailNetwork& network,
    rail::RailServiceId id) {
    const auto found = std::find_if(network.services().begin(), network.services().end(),
        [id](const auto& service) { return service.id == id; });
    return found == network.services().end() ? nullptr : &*found;
}

graphics::RailPresetPlacement station_placement(const rail::RailNetwork& network,
    double fallback_x, double fallback_z, double fallback_elevation) {
    graphics::RailPresetPlacement placement{fallback_x, fallback_z, fallback_elevation, 0.0};
    if (network.stations().empty()) return placement;
    const auto& station = network.stations().front();
    placement = {station.x, station.z, station.elevation, 0.0};

    const rail::RailEdge* edge = nullptr;
    if (!station.connected_edges.empty()) edge = find_edge(network, station.connected_edges.front());
    if (edge == nullptr && !network.edges().empty()) edge = &network.edges().front();
    if (edge == nullptr) return placement;
    const auto* from = find_node(network, edge->from);
    const auto* to = find_node(network, edge->to);
    if (from != nullptr && to != nullptr)
        placement.heading_radians = std::atan2(to->z - from->z, to->x - from->x);
    return placement;
}

bool train_placement(const rail::TrainDocument& document, const rail::RailNetwork& network,
    double visual_time_seconds, graphics::RailPresetPlacement& placement) {
    if (!std::isfinite(visual_time_seconds)) return false;
    const rail::RailService* service = document.service_id == 0U ? nullptr :
        find_service(network, document.service_id);
    const std::size_t route_size = service == nullptr ? 0U : service->route_edges.size();
    const double phase = std::fmod(std::max(0.0, visual_time_seconds) * 0.02, 1.0);

    const rail::RailEdge* edge = nullptr;
    double edge_position = phase;
    if (route_size != 0U) {
        const double route_position = phase * static_cast<double>(route_size);
        const auto route_index = std::min(static_cast<std::size_t>(route_position), route_size - 1U);
        edge = find_edge(network, service->route_edges[route_index]);
        edge_position = route_position - static_cast<double>(route_index);
    }
    if (edge == nullptr) {
        const auto found = std::find_if(network.edges().begin(), network.edges().end(),
            [](const auto& candidate) { return candidate.enabled; });
        if (found == network.edges().end()) return false;
        edge = &*found;
    }

    const auto* from = find_node(network, edge->from);
    const auto* to = find_node(network, edge->to);
    if (from == nullptr || to == nullptr) return false;
    placement.x = from->x + (to->x - from->x) * edge_position;
    placement.z = from->z + (to->z - from->z) * edge_position;
    placement.elevation = from->elevation + (to->elevation - from->elevation) * edge_position;
    placement.heading_radians = std::atan2(to->z - from->z, to->x - from->x);
    return true;
}

bool append_mesh(graphics::RoadRenderMesh& destination,
    const graphics::RoadRenderMesh& source) {
    if (source.vertices.empty()) return source.indices.empty();
    constexpr auto maximum_indexable_vertices =
        static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
    if (source.structural_values.size() != source.vertices.size() ||
        destination.structural_values.size() != destination.vertices.size() ||
        source.vertices.size() > maximum_indexable_vertices ||
        destination.vertices.size() > maximum_indexable_vertices - source.vertices.size() ||
        source.indices.size() > destination.indices.max_size() - destination.indices.size()) {
        return false;
    }
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    if (std::any_of(source.indices.begin(), source.indices.end(), [&](std::uint32_t index) {
        return index >= source.vertices.size() || index >
            std::numeric_limits<std::uint32_t>::max() - base;
    })) return false;

    destination.vertices.reserve(destination.vertices.size() + source.vertices.size());
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    destination.structural_values.reserve(destination.structural_values.size() +
        source.structural_values.size());
    destination.vertices.insert(destination.vertices.end(),
        source.vertices.begin(), source.vertices.end());
    destination.structural_values.insert(destination.structural_values.end(),
        source.structural_values.begin(), source.structural_values.end());
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    return true;
}

} // namespace

bool RailVerticalSliceRuntime::fail(std::string message, std::string* error) {
    status_ = std::move(message);
    if (error != nullptr) *error = status_;
    return false;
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
    if (!ensure_parent_directory(artifact, operation_error) ||
        !rail::save_station_document(artifact, document, &operation_error)) {
        return fail(operation_error.empty() ? "Station artifact save failed" : operation_error, error);
    }
    station_document_ = std::move(document);
    station_runtime_ = std::move(runtime);
    dependency_ = dependency;
    station_visible_ = true;
    status_ = "2-platform / 2-track station generated";
    ++revision_;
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
    graphics::RailPresetPlacement initial_placement{};
    if (!train_placement(document, network, 0.0, initial_placement))
        return fail("A valid rail edge is required to display the train preset", error);
    if (!ensure_parent_directory(artifact, operation_error) ||
        !rail::save_train_document(artifact, document, &operation_error)) {
        return fail(operation_error.empty() ? "Train artifact save failed" : operation_error, error);
    }
    train_document_ = std::move(document);
    train_runtime_ = std::move(runtime);
    dependency_ = dependency;
    train_visible_ = true;
    status_ = service == 0U ? "10-car 6M4T train generated on the first rail edge" :
        "10-car 6M4T train generated for an existing service";
    ++revision_;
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
    station_document_ = std::move(document);
    station_runtime_ = std::move(runtime);
    dependency_ = station_document_.components.front().asset;
    station_visible_ = true;
    status_ = "Station artifact loaded";
    ++revision_;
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
    graphics::RailPresetPlacement initial_placement{};
    if (!train_placement(document, network, 0.0, initial_placement))
        return fail("A valid rail edge is required to display the train artifact", error);
    train_document_ = std::move(document);
    train_runtime_ = std::move(runtime);
    dependency_ = train_document_.cars.front().asset;
    train_visible_ = true;
    status_ = "Train artifact loaded";
    ++revision_;
    if (error != nullptr) error->clear();
    return true;
}

void RailVerticalSliceRuntime::clear_station() noexcept {
    station_visible_ = false;
    station_document_ = {};
    station_runtime_ = {};
    status_ = "Station visual removed; artifact retained";
    ++revision_;
}

void RailVerticalSliceRuntime::clear_train() noexcept {
    train_visible_ = false;
    train_document_ = {};
    train_runtime_ = {};
    status_ = "Train visual removed; artifact retained";
    ++revision_;
}

bool RailVerticalSliceRuntime::append_visuals(graphics::RoadRenderMesh& rail_mesh,
    const rail::RailNetwork& network, double visual_time_seconds,
    double fallback_x, double fallback_z, double fallback_elevation,
    RailVerticalSliceMeshMetrics* metrics) const {
    graphics::RoadRenderMesh station_mesh;
    graphics::RoadRenderMesh train_mesh;
    if (station_visible_) {
        station_mesh = graphics::build_station_preset_visual(station_runtime_,
            station_placement(network, fallback_x, fallback_z, fallback_elevation));
        if (station_mesh.vertices.empty()) return false;
    }
    if (train_visible_) {
        graphics::RailPresetPlacement placement{};
        if (!train_placement(train_document_, network, visual_time_seconds, placement)) return false;
        train_mesh = graphics::build_commuter_train_visual(train_document_, placement);
        if (train_mesh.vertices.empty()) return false;
    }

    graphics::RoadRenderMesh slice_mesh;
    if (!append_mesh(slice_mesh, station_mesh) || !append_mesh(slice_mesh, train_mesh) ||
        !append_mesh(rail_mesh, slice_mesh)) return false;
    if (metrics != nullptr) {
        metrics->vertices = station_mesh.vertices.size() + train_mesh.vertices.size();
        metrics->indices = station_mesh.indices.size() + train_mesh.indices.size();
        metrics->additional_upload_bytes = metrics->vertices * sizeof(graphics::RoadRenderVertex) +
            metrics->indices * sizeof(std::uint32_t) + metrics->vertices * sizeof(std::uint8_t);
        // Geometry is appended before the existing set_rail_mesh call.
        metrics->additional_draws = 0U;
        metrics->additional_uploads = 0U;
    }
    return true;
}

} // namespace metroplex::app
