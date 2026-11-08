// Regression coverage for explicit civic-concourse state and historical station saves.
#include "engine/persistence/world_save.h"
#include "engine/rail/rail_taper_path.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace {
using namespace metroplex;
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::uint64_t read_integer(std::span<const std::uint8_t> bytes,
    std::size_t offset, std::size_t width) {
    require(width <= 8U && offset <= bytes.size() && width <= bytes.size() - offset,
        "test fixture integer is out of bounds");
    std::uint64_t value = 0U;
    for (std::size_t i = 0U; i < width; ++i)
        value |= static_cast<std::uint64_t>(bytes[offset + i]) << (i * 8U);
    return value;
}

void write_integer(Bytes& bytes, std::size_t offset, std::uint64_t value,
    std::size_t width) {
    require(width <= 8U && offset <= bytes.size() && width <= bytes.size() - offset,
        "test fixture integer write is out of bounds");
    for (std::size_t i = 0U; i < width; ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (i * 8U));
}

std::uint64_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint64_t value = 1469598103934665603ULL;
    for (const auto byte : bytes) {
        value ^= byte;
        value *= 1099511628211ULL;
    }
    return value;
}

struct SaveSection {
    std::uint32_t id = 0U;
    std::uint32_t version = 0U;
    Bytes payload;
};

std::vector<SaveSection> read_sections(const Bytes& bytes) {
    require(read_integer(bytes, 0U, 8U) == persistence::SaveMagic,
        "fixture does not have the world-save magic");
    const auto count = read_integer(bytes, 20U, 4U);
    require(count > 0U && count <= 64U && 40U + count * 32U <= bytes.size(),
        "fixture directory is invalid");
    std::vector<SaveSection> sections;
    for (std::size_t i = 0U; i < count; ++i) {
        const auto entry = 40U + i * 32U;
        const auto offset = static_cast<std::size_t>(read_integer(bytes, entry + 8U, 8U));
        const auto size = static_cast<std::size_t>(read_integer(bytes, entry + 16U, 8U));
        require(offset <= bytes.size() && size <= bytes.size() - offset,
            "fixture section is out of bounds");
        const auto payload = std::span<const std::uint8_t>(bytes).subspan(offset, size);
        require(checksum(payload) == read_integer(bytes, entry + 24U, 8U),
            "fixture section checksum is invalid");
        sections.push_back({static_cast<std::uint32_t>(read_integer(bytes, entry, 4U)),
            static_cast<std::uint32_t>(read_integer(bytes, entry + 4U, 4U)),
            Bytes(payload.begin(), payload.end())});
    }
    return sections;
}

SaveSection& rail_section(std::vector<SaveSection>& sections) {
    const auto found = std::find_if(sections.begin(), sections.end(), [](const auto& section) {
        return section.id == static_cast<std::uint32_t>(persistence::SaveSectionId::Rail);
    });
    require(found != sections.end(), "Rail section is missing");
    return *found;
}

// Rebuild every offset and both checksums so malformed payload tests actually
// reach the station decoder, and the v13 fixture does not rely on section order.
Bytes rebuild_save(const Bytes& original, const std::vector<SaveSection>& sections) {
    require(original.size() >= 40U, "fixture header is missing");
    Bytes bytes(original.begin(), original.begin() + 40U);
    bytes.resize(40U + sections.size() * 32U);
    write_integer(bytes, 20U, sections.size(), 4U);
    for (std::size_t i = 0U; i < sections.size(); ++i) {
        const auto entry = 40U + i * 32U;
        const auto& section = sections[i];
        write_integer(bytes, entry, section.id, 4U);
        write_integer(bytes, entry + 4U, section.version, 4U);
        write_integer(bytes, entry + 8U, bytes.size(), 8U);
        write_integer(bytes, entry + 16U, section.payload.size(), 8U);
        write_integer(bytes, entry + 24U, checksum(section.payload), 8U);
        bytes.insert(bytes.end(), section.payload.begin(), section.payload.end());
    }
    write_integer(bytes, 24U, bytes.size(), 8U);
    write_integer(bytes, 32U, 0U, 8U);
    write_integer(bytes, 32U, checksum(bytes), 8U);
    return bytes;
}

std::vector<std::size_t> station_flag_offsets(const SaveSection& section,
    const rail::RailPersistentState& expected) {
    require(section.version == 18U, "expected the Rail v18 station schema");
    const auto& payload = section.payload;
    std::size_t cursor = 0U;
    const auto skip = [&](std::size_t size) {
        require(cursor <= payload.size() && size <= payload.size() - cursor,
            "fixture station record is truncated");
        cursor += size;
    };
    const auto take_count = [&]() {
        const auto count = read_integer(payload, cursor, 8U);
        cursor += 8U;
        return count;
    };
    require(take_count() == expected.nodes.size(), "fixture node count changed");
    skip(expected.nodes.size() * 32U); // id and three doubles
    require(take_count() == expected.edges.size(), "fixture edge count changed");
    skip(expected.edges.size() * 85U); // v9+ edge, including station ownership
    require(take_count() == expected.stations.size(), "fixture station count changed");
    std::vector<std::size_t> offsets;
    for (const auto& station : expected.stations) {
        require(read_integer(payload, cursor, 8U) == station.id, "fixture station ID changed");
        skip(8U);
        require(take_count() == station.name.size(), "fixture station name length changed");
        skip(station.name.size());
        skip(3U * 8U + 4U + 3U * 8U + 1U); // pose, platforms, capacities, mode
        require(take_count() == station.connected_edges.size(), "fixture station links changed");
        skip(station.connected_edges.size() * 8U);
        skip(2U * 8U); // waiting passengers and usage
        skip(1U + 4U + 4U * 4U + 8U + 8U); // station document revision
        require(read_integer(payload, cursor, 1U) == static_cast<std::uint8_t>(station.layout),
            "fixture station layout changed");
        skip(1U + 8U); // layout and heading
        require(read_integer(payload, cursor, 1U) == (station.civic_concourse ? 1U : 0U),
            "serialized civic-concourse flag differs from the authoritative station");
        offsets.push_back(cursor);
        skip(1U + 8U); // civic flag and independent platform length
        require(read_integer(payload, cursor, 8U) == station.next_module_id,
            "fixture station module counter changed");
        skip(8U);
        require(take_count() == station.modules.size(), "fixture module count changed");
        skip(station.modules.size() * 17U); // ID, kind, slot and definition revision
    }
    require(read_integer(payload, cursor, 8U) == expected.depots.size(),
        "station record parsing did not end at the depot count");
    return offsets;
}

Bytes read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    require(static_cast<bool>(input), "could not open saved test fixture");
    return Bytes(std::istreambuf_iterator<char>(input), {});
}

void write_file(const std::filesystem::path& path, const Bytes& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(output), "could not write modified test fixture");
}

void save(const std::filesystem::path& path, const persistence::WorldSaveState& state) {
    persistence::SaveError error;
    persistence::SaveReport report;
    const auto ok = persistence::save_world(path, state, &report, &error);
    require(ok, "world save failed: " + error.message);
    const auto found = std::find_if(report.sections.begin(), report.sections.end(), [](const auto& section) {
        return section.id == persistence::SaveSectionId::Rail;
    });
    require(found != report.sections.end() && found->version == 18U,
        "current saves must publish Rail section v18");
}

void load(const std::filesystem::path& path, persistence::WorldSaveState& state) {
    persistence::SaveError error;
    const auto ok = persistence::load_world(path, state, nullptr, &error);
    require(ok, "world load failed: " + error.message);
}

void check_stations(const persistence::WorldSaveState& state,
    const rail::RailPersistentState& expected, const std::array<bool, 4U>& flags) {
    require(state.rail.stations.size() == flags.size(), "station count changed on load");
    for (std::size_t i = 0U; i < flags.size(); ++i) {
        const auto& actual = state.rail.stations[i];
        const auto& before = expected.stations[i];
        require(actual.id == before.id && actual.name == before.name &&
            actual.layout == before.layout && actual.heading_radians == before.heading_radians &&
            actual.connected_edges == before.connected_edges,
            "station identity, name, layout, heading, or connectivity changed on load");
        require(actual.civic_concourse == flags[i],
            "wrong civic-concourse flag for station " + std::to_string(i));
        require(rail::rail_station_has_civic_concourse(actual) == flags[i],
            "corridor civic presentation differs from its saved flag");
    }
}

void station_save_regressions() {
    // Empty aggregate systems are a valid world-save fixture. Generate only
    // real station topology on in-memory flat terrain; no runtime assets needed.
    auto state = std::make_unique<persistence::WorldSaveState>();
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(60.0, 0.0, 8U);
    rail::RailNetwork network;
    const std::array<std::string, 4U> names{
        "Original Central", "North Central Transfer", "Harbor Quay", "central lowercase"};
    for (std::size_t i = 0U; i < names.size(); ++i) {
        require(network.add_station(static_cast<double>(i) * 40.0, 0.0, names[i], terrain,
            2U, rail::RailElevationMode::Surface, {}, rail::RailStationLayout::CorridorThreeCar,
            static_cast<double>(i) * 0.125) != 0U, "could not create station fixture");
    }
    state->rail = network.capture_persistent_state();
    const std::array<bool, 4U> explicit_flags{true, false, true, false};
    for (std::size_t i = 0U; i < explicit_flags.size(); ++i)
        state->rail.stations[i].civic_concourse = explicit_flags[i];

    const auto path = std::filesystem::temp_directory_path() /
        ("metroplex-station-civic-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".save");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
    } cleanup{path};

    save(path, *state);
    const auto original = read_file(path);
    auto sections = read_sections(original);
    const auto flag_offsets = station_flag_offsets(rail_section(sections), state->rail);
    require(flag_offsets.size() == explicit_flags.size(), "missing serialized station flag");
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    load(path, *loaded);
    check_stations(*loaded, state->rail, explicit_flags);

    // Both positive and negative authored choices survive a rename across
    // another full disk round trip, including an ordinary station named Central.
    const std::array<std::string, 4U> renamed{
        "Renamed civic station", "Central renamed ordinary", "North", "Lowercase Central"};
    for (std::size_t i = 0U; i < renamed.size(); ++i)
        loaded->rail.stations[i].name = renamed[i];
    const auto renamed_rail = loaded->rail;
    save(path, *loaded);
    load(path, *loaded);
    check_stations(*loaded, renamed_rail, explicit_flags);

    // Valid envelope checksums distinguish strict bool validation from a
    // checksum failure. A failed load must also preserve the caller's world.
    const auto unchanged_hash = persistence::authoritative_state_hash(*loaded);
    for (const auto bad_flag : {2U, 255U}) {
        for (const auto offset : {flag_offsets.front(), flag_offsets.back()}) {
            auto malformed = read_sections(original);
            rail_section(malformed).payload[offset] = static_cast<std::uint8_t>(bad_flag);
            write_file(path, rebuild_save(original, malformed));
            persistence::SaveError error;
            require(!persistence::load_world(path, *loaded, nullptr, &error),
                "non-boolean civic-concourse byte was accepted");
            require(error.code == persistence::SaveErrorCode::InvalidRecord,
                "invalid station flag did not reach the record decoder: " + error.message);
            require(error.message.find("id=18") != std::string::npos,
                "invalid station flag failed outside the Rail section: " + error.message);
            require(persistence::authoritative_state_hash(*loaded) == unchanged_hash,
                "rejected station payload changed the caller's world");
            check_stations(*loaded, renamed_rail, explicit_flags);
        }
    }
}

void island_station_save_roundtrip() {
    auto state = std::make_unique<persistence::WorldSaveState>();
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.water_level = -100;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0, 0, 8U);
    rail::RailNetwork network;
    const auto id = network.add_station(12.0, 18.0, "Island", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::IslandTwoTrack, .37);
    require(id != 0U && network.validate_invariants(), "island station construction failed");
    state->rail = network.capture_persistent_state();
    const auto path = std::filesystem::temp_directory_path() / ("metroplex-island-station-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".save");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove(path, e); } } cleanup{path};
    save(path, *state);
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    load(path, *loaded);
    rail::RailNetwork restored;
    require(restored.restore_persistent_state(loaded->rail) && restored.validate_invariants(),
        "island station restore failed");
    require(restored.stations().size() == 1U, "island station missing after restore");
    const auto& before = network.stations().front();
    const auto& after = restored.stations().front();
    require(static_cast<std::uint8_t>(after.layout) == 4U && after.layout == before.layout &&
        after.id == id && after.x == before.x && after.z == before.z &&
        after.elevation == before.elevation && after.heading_radians == before.heading_radians &&
        after.platforms == before.platforms && after.platform_capacity == before.platform_capacity &&
        after.passenger_capacity == before.passenger_capacity, "island station changed on disk");
}

void station_length_save_regressions() {
    auto state=std::make_unique<persistence::WorldSaveState>();
    terrain::TerrainConfig config{};
    config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0,0,8U);
    rail::RailNetwork network;
    for (const auto layout : {rail::RailStationLayout::LegacyCompact,
            rail::RailStationLayout::LocalThreeCar,rail::RailStationLayout::CentralTenCar,
            rail::RailStationLayout::CorridorThreeCar}) {
        for (const auto cars : {3U,8U,10U,12U,15U}) {
            const auto length=rail::rail_station_platform_length_for_cars(cars);
            require(network.add_station(0,0,"Length round trip",terrain,2U,
                rail::RailElevationMode::Surface,{},layout,.37,length)!=0,
                "length fixture construction failed");
        }
    }
    state->rail=network.capture_persistent_state();
    const auto path=std::filesystem::temp_directory_path()/("metroplex-station-length-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove(path,e);}} cleanup{path};
    save(path,*state);
    const auto original=read_file(path);
    auto sections=read_sections(original);
    const auto offsets=station_flag_offsets(rail_section(sections),state->rail);
    auto loaded=std::make_unique<persistence::WorldSaveState>();load(path,*loaded);
    require(persistence::authoritative_state_hash(*state)==persistence::authoritative_state_hash(*loaded),
        "extended station save hash changed on round trip");
    for(std::size_t i=0;i<state->rail.stations.size();++i) {
        const auto& a=state->rail.stations[i];const auto& b=loaded->rail.stations[i];
        require(a.id==b.id && a.layout==b.layout && a.platform_length_metres==b.platform_length_metres,
            "independent platform length or layout changed on disk");
        require(rail::rail_station_spec(a).platform_length==rail::rail_station_spec(b).platform_length,
            "resolved platform length changed on disk");
    }
    // Reject unsupported lengths with valid checksums, leaving the destination intact.
    const auto unchanged=persistence::authoritative_state_hash(*loaded);
    for(const auto value : {-1.0,1.0,64.0,66.0,306.0,
            std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        auto bad=read_sections(original);
        write_integer(rail_section(bad).payload,offsets.front()+1U,std::bit_cast<std::uint64_t>(value),8U);
        write_file(path,rebuild_save(original,bad));persistence::SaveError error;
        require(!persistence::load_world(path,*loaded,nullptr,&error),"unsupported platform length accepted");
        require(persistence::authoritative_state_hash(*loaded)==unchanged,"failed length load mutated world");
    }
    auto legacy_state=std::make_unique<persistence::WorldSaveState>();
    // Persist an actual in-place transaction, not just a newly constructed long station.
    rail::RailNetwork in_place;
    const auto id=in_place.add_station(0,0,"Existing local",terrain,2U,
        rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar,.37);
    const auto before=in_place.capture_persistent_state();
    require(in_place.extend_station(id,305.0).success(),"real in-place save fixture failed");
    legacy_state->rail=in_place.capture_persistent_state();save(path,*legacy_state);load(path,*loaded);
    require(loaded->rail.stations.front().id==id &&
        loaded->rail.stations.front().platform_length_metres==305.0,"extension lost identity or length on disk");
    require(loaded->rail.nodes.size()==before.nodes.size(),"extension save grew node identities");
    for(std::size_t i=0;i<before.nodes.size();++i)
        require(before.nodes[i].id==loaded->rail.nodes[i].id,"extension save replaced node IDs");
    require(persistence::authoritative_state_hash(*legacy_state)==persistence::authoritative_state_hash(*loaded),
        "actual extension changed across disk round trip");
}

void connected_extension_save_regressions() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.amplitude = 0.0;
    config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(200.0, -100.0, 20U);
    constexpr double heading = -0.61;
    rail::RailNetwork network;
    const auto first = network.add_station(-64.0, 32.0, "Original corridor", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::CorridorThreeCar, heading, 65.0);
    const auto last = network.add_station(-64.0 + std::cos(heading) * 650.0,
        32.0 + std::sin(heading) * 650.0, "Terminus", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::CorridorThreeCar, heading, 305.0);
    require(first != 0U && last != 0U, "connected rotated save stations failed");
    std::array<rail::RailEdgeId, 2U> approaches{};
    for (unsigned track = 0U; track < 2U; ++track) {
        const auto ap = network.station_port(first, track, 1U);
        const auto bp = network.station_port(last, track, 0U);
        require(ap && bp, "connected save port missing");
        // Store the second approach in reverse to cover both edge orientations.
        const auto built = track == 0U ? network.build_track({ap->x, ap->z, bp->x, bp->z}, terrain) :
            network.build_track({bp->x, bp->z, ap->x, ap->z}, terrain);
        require(built.success(), "connected save approach failed");
        approaches[track] = built.edge;
    }
    const auto bundle_operation = network.allocate_build_operation_id();
    const auto ap = network.station_port(first, 0U, 1U);
    const auto bp = network.station_port(last, 0U, 0U);
    const std::vector<rail::RailAlignmentPoint> bundle_centreline{{ap->x, ap->z}, {bp->x, bp->z}};
    const auto bundle_id = network.create_bundle(bundle_operation, bundle_centreline,
        4.4, {{{approaches[0], 0.0, 100.0, true}}, {{approaches[1], 0.0, 100.0, false}}});
    require(bundle_id != 0U, "connected extension bundle creation failed");
    const std::array stops{first, last};
    const std::array route{approaches[0]};
    const auto service = network.create_service("Preserved service", rail::RailServiceType::Local, stops, route);
    const auto depot_port = network.station_port(last, 0U, 0U);
    require(depot_port.has_value(), "connected save depot port missing");
    const auto depot = network.add_depot(depot_port->x, depot_port->z, terrain, 2U);
    require(service != 0U && depot != 0U && network.assign_depot(service, depot) &&
        network.assign_trainsets(service, 1U), "connected save fleet setup failed");
    require(network.set_service_display_name(service, "Airport local") &&
        network.set_service_color(service, 0.7, 0.2, 0.4), "connected service metadata setup failed");
    require(network.set_service_state(service, rail::RailOperatingState::Active), "could not start fixture service");
    rail::RailVehicleRuntime runtime;
    require(!runtime.synchronize_services(network, rail::default_rail_service_motion_spec), "initial fleet bind failed");
    require(network.set_service_state(service, rail::RailOperatingState::Suspended), "could not suspend fixture service");
    require(runtime.tick(network).inactive_vehicles == 1U, "fixture suspension did not retain vehicle");

    const auto path = std::filesystem::temp_directory_path() / ("metroplex-connected-extension-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".save");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
    } cleanup{path};
    auto state = std::make_unique<persistence::WorldSaveState>();
    state->rail = network.capture_persistent_state();
    state->has_generic_rail_vehicles = true;
    state->generic_rail_vehicles = runtime.capture_persistent_state();
    save(path, *state);
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    load(path, *loaded);
    require(network.restore_persistent_state(loaded->rail), "suspended rail restore failed");
    require(runtime.restore_persistent_state(network, loaded->generic_rail_vehicles), "suspended fleet restore failed");
    require(runtime.states().size() == 1U &&
        network.services().front().state == rail::RailOperatingState::Suspended,
        "save erased suspended trains or resumed their service");

    require(network.assign_trainsets(service, 0U), "could not withdraw saved fleet");
    require(!runtime.synchronize_services(network, rail::default_rail_service_motion_spec) && runtime.states().empty(),
        "explicit withdrawal did not clear saved fleet");
    // There is no public station-rename method: use the real save-state restore
    // path, then prove extensions/resaves preserve the authored label and flag.
    auto renamed = network.capture_persistent_state();
    renamed.stations.front().name = "Renamed Central corridor";
    renamed.stations.front().civic_concourse = true;
    require(network.restore_persistent_state(renamed), "renamed corridor restore failed");
    const auto before = network.capture_persistent_state();
    const auto original_ports = network.station_ports(first);
    const auto original_stops = network.station_stops(first);
    for (const double length : {165.0, 245.0, 305.0})
        require(network.extend_station(first, length).success(), "connected repeated extension failed");
    state->rail = network.capture_persistent_state();
    state->generic_rail_vehicles = runtime.capture_persistent_state();
    save(path, *state);
    load(path, *loaded);
    require(persistence::authoritative_state_hash(*state) == persistence::authoritative_state_hash(*loaded),
        "connected extension world changed on disk");
    rail::RailNetwork restored;
    require(restored.restore_persistent_state(loaded->rail) && restored.validate_invariants(),
        "connected extended topology restore failed");
    require(restored.validate_bundles() && restored.state_hash() == network.state_hash(),
        "extension changed bundle save state");
    const auto* extended_bundle = restored.bundle(bundle_id);
    require(extended_bundle && extended_bundle->centreline[0].x == ap->x &&
        extended_bundle->centreline[0].z == ap->z && extended_bundle->lanes[0].edges[0].s_end == 100.0,
        "extension bundle geometry did not survive save");
    const auto& station = restored.stations().front();
    require(station.id == first && station.name == renamed.stations.front().name &&
        station.civic_concourse && station.layout == rail::RailStationLayout::CorridorThreeCar &&
        station.platform_length_metres == 305.0 && station.heading_radians == heading,
        "connected extension lost station identity, label, civic choice, length or rotation");
    require(station.platforms == before.stations.front().platforms &&
        station.platform_capacity == before.stations.front().platform_capacity &&
        station.passenger_capacity == before.stations.front().passenger_capacity &&
        station.connected_edges == before.stations.front().connected_edges,
        "extension changed station layout capacity or approach ownership");
    const auto ports = restored.station_ports(first);
    const auto stop_points = restored.station_stops(first);
    require(ports.size() == original_ports.size() && stop_points.size() == original_stops.size(),
        "save changed canonical topology count");
    for (std::size_t i = 0U; i < ports.size(); ++i)
        require(ports[i].node_id == original_ports[i].node_id, "save replaced extended port identity");
    for (std::size_t i = 0U; i < stop_points.size(); ++i)
        require(stop_points[i].node_id == original_stops[i].node_id &&
            stop_points[i].x == original_stops[i].x && stop_points[i].z == original_stops[i].z,
            "save moved or replaced station stop");
    require(restored.nodes().size() == before.nodes.size() && restored.edges().size() == before.edges.size(),
        "save rebuilt extended topology with new identities");
    for (std::size_t i = 0U; i < before.edges.size(); ++i) {
        const auto& old = before.edges[i];
        const auto& current = restored.edges()[i];
        require(old.id == current.id && old.from == current.from && old.to == current.to,
            "save replaced or rewired an approach/internal edge");
        if (old.id == approaches[0] || old.id == approaches[1])
            require(std::abs(current.length - (old.length - 120.0)) < 1.0e-6,
                "connected approach length changed on disk");
    }
    const auto& current_service = restored.services().front();
    const auto& old_service = before.services.front();
    require(current_service.id == service && current_service.name == old_service.name &&
        current_service.display_name == old_service.display_name && current_service.color_r == old_service.color_r &&
        current_service.color_g == old_service.color_g && current_service.color_b == old_service.color_b &&
        current_service.stop_points == old_service.stop_points && current_service.route_edges == old_service.route_edges &&
        current_service.depot_id == depot && current_service.assigned_trainsets == 0U &&
        current_service.state == rail::RailOperatingState::Suspended,
        "extension save changed service metadata, stop identities or withdrawal state");
    require(loaded->generic_rail_vehicles.bindings.empty() && loaded->generic_rail_vehicles.vehicles.empty(),
        "load recreated an explicitly withdrawn train");
    const auto repeated_hash = restored.state_hash();
    require(restored.extend_station(first, 305.0).status == rail::RailStationExtensionStatus::NotLonger &&
        restored.state_hash() == repeated_hash, "repeated apply after reload modified rail");

    require(restored.assign_trainsets(service, 1U) &&
        restored.set_service_state(service, rail::RailOperatingState::Active), "could not resume saved extended service");
    rail::RailVehicleRuntime resumed;
    require(!resumed.synchronize_services(restored, rail::default_rail_service_motion_spec),
        "resumed extended route could not bind");
    for (unsigned tick = 0U; tick < 500U; ++tick)
        require(resumed.tick(restored).invalid_vehicles == 0U, "resumed extended train became invalid");
    require(resumed.poses().front().valid && resumed.states().front().metres_along_route_edge > 0.0,
        "resumed extended train did not move");
    state->rail = restored.capture_persistent_state();
    state->generic_rail_vehicles = resumed.capture_persistent_state();
    save(path, *state);
    load(path, *loaded);
    rail::RailNetwork final_network;
    rail::RailVehicleRuntime final_runtime;
    require(final_network.restore_persistent_state(loaded->rail) &&
        final_runtime.restore_persistent_state(final_network, loaded->generic_rail_vehicles),
        "resumed extended world restore failed");
    require(final_runtime.states().size() == 1U && final_runtime.poses().front().valid &&
        final_runtime.states().front().route_index == resumed.states().front().route_index &&
        final_runtime.states().front().metres_along_route_edge == resumed.states().front().metres_along_route_edge &&
        std::abs(final_runtime.poses().front().x - resumed.poses().front().x) < 1.0e-6 &&
        std::abs(final_runtime.poses().front().z - resumed.poses().front().z) < 1.0e-6,
        "resave moved the resumed train on its shortened approach");
}

void station_module_save_regressions() {
    terrain::TerrainConfig config{};
    config.fixture = terrain::TerrainFixture::Flat;
    config.amplitude = 0.0; config.water_level = -100.0;
    terrain::TerrainHeightfield terrain(config);
    (void)terrain.update_residency(0, 0, 8U);
    rail::RailNetwork network;
    const auto id = network.add_station(0, 0, "Module station", terrain, 2U,
        rail::RailElevationMode::Surface, {}, rail::RailStationLayout::LocalThreeCar, 0.4);
    require(id != 0U, "module save fixture station");
    auto state = std::make_unique<persistence::WorldSaveState>();
    state->rail = network.capture_persistent_state();
    const auto path = std::filesystem::temp_directory_path() / ("metroplex-station-modules-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".save");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code error; std::filesystem::remove(path,error); } } cleanup{path};
    save(path, *state);
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    load(path, *loaded);
    auto sections = read_sections(read_file(path));
    require(network.add_station_module(id, rail::RailStationModuleKind::Shop, 1U).success(), "save shop install");
    require(network.add_station_module(id, rail::RailStationModuleKind::ElevatorSet, 2U).success(), "save lift install");
    require(network.remove_station_module(id, 1U).success() &&
        network.add_station_module(id, rail::RailStationModuleKind::Shop, 1U).module_id == 3U,
        "save monotonic module IDs");
    require(network.extend_station(id, 305.0).success(), "save extension with modules");
    state->rail = network.capture_persistent_state();
    save(path, *state);
    const auto original = read_file(path);
    sections = read_sections(original);
    const auto offset = station_flag_offsets(rail_section(sections), state->rail).front();
    load(path, *loaded);
    const auto& station = loaded->rail.stations.front();
    require(station.modules == state->rail.stations.front().modules && station.next_module_id == 4U &&
        station.platform_length_metres == 305.0, "module save lost definitions, IDs, counter or extension");
    rail::RailNetwork restored;
    require(restored.restore_persistent_state(loaded->rail) && restored.state_hash() == network.state_hash(),
        "module save changed structural hash");
    // Repair file checksums for every mutation so malformed data reaches the
    // module decoder/validator rather than being rejected only by checksum.
    for (unsigned mutation = 0U; mutation < 8U; ++mutation) {
        auto malformed = sections;
        auto& payload = rail_section(malformed).payload;
        if (mutation == 0U) write_integer(payload, offset + 9U, 0U, 8U); // invalid counter
        if (mutation == 1U) write_integer(payload, offset + 17U, 3U, 8U); // excessive count
        if (mutation == 2U) write_integer(payload, offset + 25U, 0U, 8U); // zero instance ID
        if (mutation == 3U) write_integer(payload, offset + 33U, 255U, 1U); // unknown definition
        if (mutation == 4U) write_integer(payload, offset + 34U, 99U, 4U); // unknown slot
        if (mutation == 5U) write_integer(payload, offset + 38U, 99U, 4U); // unsupported revision
        if (mutation == 6U) write_integer(payload, offset + 42U, 2U, 8U); // repeated instance ID
        if (mutation == 7U) write_integer(payload, offset + 9U, 3U, 8U); // reused next ID
        write_file(path, rebuild_save(original, malformed));
        persistence::SaveError error;
        require(!persistence::load_world(path, *loaded, nullptr, &error),
            "malformed module save accepted " + std::to_string(mutation));
    }
}


// A four-lane (quad track) bundle survives a save round trip with its lane order, offsets and edges.
void quad_bundle_save_roundtrip() {
    terrain::TerrainConfig config{}; config.fixture=terrain::TerrainFixture::Flat; config.water_level=-100;
    terrain::TerrainHeightfield terrain(config); (void)terrain.update_residency(100,0,12U);
    rail::RailNetwork network;
    const double offsets[4]{-6.6,-2.2,2.2,6.6};
    std::vector<rail::RailAlignmentPoint> centre{{0,0},{100,0}};
    std::vector<std::vector<rail::RailBundleEdge>> lanes;
    for (int lane=0;lane<4;++lane) {
        const auto built=network.build_track({0,offsets[lane],100,offsets[lane]},terrain);
        require(built.success(), "quad bundle fixture track");
        lanes.push_back({{built.edge,0,100,true}});
    }
    const auto operation=network.allocate_build_operation_id();
    const auto bundle=network.create_bundle(operation,centre,4.4,lanes);
    require(bundle!=0U && network.validate_bundles() && network.bundles().size()==1U &&
        network.bundles()[0].lanes.size()==4U, "quad bundle creation");
    for (std::size_t lane=0;lane<4U;++lane)
        require(std::abs(network.bundles()[0].lanes[lane].lateral_offset_metres-offsets[lane])<1.0e-6,
            "quad bundle lane offset");
    auto state=std::make_unique<persistence::WorldSaveState>(); state->rail=network.capture_persistent_state();
    auto loaded=std::make_unique<persistence::WorldSaveState>();
    const auto path=std::filesystem::temp_directory_path()/("metroplex-quad-bundle-save-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
    struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove(path,e);} } cleanup{path};
    save(path,*state); load(path,*loaded);
    rail::RailNetwork restored;
    require(restored.restore_persistent_state(loaded->rail) && restored.validate_bundles(), "quad bundle restore");
    require(restored.state_hash()==network.state_hash(), "quad bundle hash changed");
    require(loaded->rail.bundles.size()==1U && loaded->rail.bundles[0].lanes.size()==4U, "quad bundle lane count changed");
    for (std::size_t lane=0;lane<4U;++lane) {
        const auto& a=state->rail.bundles[0].lanes[lane]; const auto& b=loaded->rail.bundles[0].lanes[lane];
        require(a.lane_index==b.lane_index && a.lateral_offset_metres==b.lateral_offset_metres &&
            a.edges.size()==b.edges.size() && a.edges[0].edge_id==b.edges[0].edge_id, "quad bundle lane changed");
    }
    // Demolishing any lane of the restored bundle removes all four lanes as one build operation.
    const auto selected=restored.bundles()[0].lanes[2].edges[0].edge_id;
    require(restored.remove_track_section(selected)==4U && restored.edges().empty() &&
        restored.bundles().empty() && restored.validate_bundles(), "quad bundle demolition");
}

// Joined bundles retain their topology and operation membership through the save format.
void joined_quad_save_roundtrip() {
    terrain::TerrainConfig config{}; config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100;
    terrain::TerrainHeightfield terrain(config); (void)terrain.update_residency(100, 0, 12U);
    for (const std::size_t main_lanes : {4U, 2U}) {
        rail::RailNetwork network;
        terrain::TerrainEditResult edit;
        rail::RailPlayerBundleRequest main_spec{{{0, 20}, {120, 20}}, {}, main_lanes};
        std::vector<rail::RailTrackPlacementRequest> main_requests;
        for (std::size_t lane = 0; lane < main_lanes; ++lane) {
            const double z = 20.0 + (static_cast<double>(lane) - (main_lanes - 1.0) / 2.0) * 4.4;
            main_requests.push_back({0, z, 120, z});
            main_spec.request_lanes.push_back(static_cast<std::uint8_t>(lane));
        }
        require(network.build_tracks_with_earthworks_atomic(main_requests, terrain, edit, nullptr, {}, &main_spec).success(), "joined quad main build");
        const auto main_id = network.bundles()[0].id;
        const auto station = network.resolve_bundle_station(main_id, 120.0);
        require(station && station->size() == main_lanes, "joined quad station");
        std::vector<rail::RailAlignmentPoint> starts;
        for (std::size_t lane = 0; lane < 4; ++lane) {
            const auto& point = (*station)[main_lanes == 4 ? lane : lane / 2];
            starts.push_back({point.x, point.z});
        }
        constexpr double angle = 3.14159265358979323846 / 60.0;
        const std::vector<rail::RailAlignmentPoint> centre{{120, 20}, {120 + 60 * std::cos(angle), 20 + 60 * std::sin(angle)}};
        const std::vector<double> offsets{-6.6, -2.2, 2.2, 6.6};
        const auto paths = rail::branch_lane_paths(centre, offsets, starts, 30.0);
        require(paths.size() == 4U, "joined quad paths");
        rail::RailPlayerBundleRequest spec{centre, {}, 4};
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (std::uint8_t lane = 0; lane < 4; ++lane) {
            spec.allowed_connections.push_back({lane, starts[lane].x, starts[lane].z});
            for (std::size_t i = 1; i < paths[lane].size(); ++i) {
                const auto& a = paths[lane][i-1]; const auto& b = paths[lane][i];
                requests.push_back({a.x, a.z, b.x, b.z}); spec.request_lanes.push_back(lane);
            }
        }
        require(network.build_tracks_with_earthworks_atomic(requests, terrain, edit, nullptr, {}, &spec).success() &&
            network.validate_bundles() && network.bundles().size() == 2U, "joined quad branch build");
        const auto branch_id = network.bundles().back().id;
        const auto selected = network.bundle(branch_id)->lanes[0].edges[0].edge_id;
        auto state = std::make_unique<persistence::WorldSaveState>(); state->rail = network.capture_persistent_state();
        auto loaded = std::make_unique<persistence::WorldSaveState>();
        const auto path = std::filesystem::temp_directory_path() / ("metroplex-joined-quad-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".save");
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove(path, e); } } cleanup{path};
        save(path, *state); load(path, *loaded);
        rail::RailNetwork restored;
        require(restored.restore_persistent_state(loaded->rail) && restored.validate_bundles() &&
            restored.state_hash() == network.state_hash(), "joined quad save restore");
        require(restored.bundle(main_id) && restored.bundle(branch_id), "joined quad saved bundles");
        const auto count = restored.edges_in_build_operation(selected).size();
        require(count > 0U && restored.remove_build_operation(selected) == count &&
            restored.bundle(main_id) && !restored.bundle(branch_id) && restored.validate_bundles(),
            "joined quad saved operation removal");
    }
}

void bundle_save_regressions() {
    terrain::TerrainConfig config{}; config.fixture=terrain::TerrainFixture::Flat; config.water_level=-100;
    terrain::TerrainHeightfield terrain(config); (void)terrain.update_residency(100,0,12U);
    rail::RailNetwork network;
    const auto a=network.build_track({0,0,100,0},terrain);
    const auto b=network.build_track({0,30,100,30},terrain);
    const auto c=network.build_track({0,60,100,60},terrain);
    const auto unbundled=network.build_track({0,90,100,90},terrain);
    require(a.success() && b.success() && c.success() && unbundled.success(), "bundle fixture tracks");
    const auto station=network.add_station(250,0,"Bundle station",terrain,2U,
        rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    require(station!=0U, "bundle fixture station");
    const std::vector<rail::RailAlignmentPoint> centre{{0,0},{100,0}};
    const auto op1=network.allocate_build_operation_id();
    const auto one=network.create_bundle(op1,centre,4.4,{{{a.edge,0,100,true}}});
    const auto op2=network.allocate_build_operation_id();
    const auto two=network.create_bundle(op2,centre,4.4,{{{b.edge,0,100,false}},{{c.edge,0,100,true}}});
    require(one && two && network.validate_bundles(), "bundle fixture creation");
    const auto plain=std::find_if(network.edges().begin(),network.edges().end(),
        [&](const auto& edge) { return edge.id==unbundled.edge; });
    require(plain!=network.edges().end() && plain->bundle_id==0U && plain->lane_index==0U &&
        plain->build_operation_id==0U, "unbundled fixture membership");
    auto state=std::make_unique<persistence::WorldSaveState>(); state->rail=network.capture_persistent_state();
    auto loaded=std::make_unique<persistence::WorldSaveState>();
    const auto path=std::filesystem::temp_directory_path()/("metroplex-bundle-save-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
    struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove(path,e);} } cleanup{path};
    save(path,*state); const auto original=read_file(path); load(path,*loaded);
    rail::RailNetwork restored; require(restored.restore_persistent_state(loaded->rail) && restored.validate_bundles(), "bundle restore");
    require(restored.state_hash()==network.state_hash() && loaded->rail.next_bundle_id==state->rail.next_bundle_id &&
        loaded->rail.next_build_operation_id==state->rail.next_build_operation_id, "bundle hash or counters changed");
    require(loaded->rail.bundles.size()==2U && loaded->rail.bundles[0].lanes.size()==1U &&
        loaded->rail.bundles[1].lanes.size()==2U, "bundle lane counts changed");
    for (std::size_t i=0;i<state->rail.bundles.size();++i) {
        const auto& x=state->rail.bundles[i]; const auto& y=loaded->rail.bundles[i];
        require(x.id==y.id && x.build_operation_id==y.build_operation_id && x.spacing_metres==y.spacing_metres &&
            x.centreline.size()==y.centreline.size(), "bundle fields changed");
        for(std::size_t j=0;j<x.centreline.size();++j) require(x.centreline[j].x==y.centreline[j].x && x.centreline[j].z==y.centreline[j].z, "centreline changed");
        for(std::size_t j=0;j<x.lanes.size();++j) {
            const auto& l=x.lanes[j]; const auto& m=y.lanes[j];
            require(l.lane_index==m.lane_index && l.lateral_offset_metres==m.lateral_offset_metres && l.edges.size()==m.edges.size(), "lane changed");
            for(std::size_t k=0;k<l.edges.size();++k) require(l.edges[k].edge_id==m.edges[k].edge_id && l.edges[k].s_begin==m.edges[k].s_begin && l.edges[k].s_end==m.edges[k].s_end && l.edges[k].forward==m.edges[k].forward, "lane edge changed");
        }
    }
    for(std::size_t i=0;i<state->rail.edges.size();++i) require(state->rail.edges[i].bundle_id==loaded->rail.edges[i].bundle_id && state->rail.edges[i].lane_index==loaded->rail.edges[i].lane_index && state->rail.edges[i].build_operation_id==loaded->rail.edges[i].build_operation_id, "edge membership changed");
    const auto unchanged=persistence::authoritative_state_hash(*loaded);
    for (unsigned mutation=0;mutation<11;++mutation) {
        auto bad=std::make_unique<persistence::WorldSaveState>(*state);
        auto& bundles=bad->rail.bundles;
        if(mutation==0) bundles[1].id=bundles[0].id;
        if(mutation==1) bundles[0].lanes[0].edges[0].edge_id=99999999;
        if(mutation==2) for(auto& edge:bad->rail.edges) if(edge.id==a.edge) edge.bundle_id=two;
        if(mutation==3) bundles[1].lanes[1].lane_index=bundles[1].lanes[0].lane_index;
        if(mutation==4) bundles[0].lanes[0].edges[0].s_end=-1;
        if(mutation==5) bundles[0].lanes[0].edges[0].s_begin=std::numeric_limits<double>::quiet_NaN();
        if(mutation==6) bundles[1].lanes.resize(5);
        if(mutation==7) {
            const auto internal=std::find_if(bad->rail.edges.begin(),bad->rail.edges.end(),[](const auto& e){return e.station_internal;});
            require(internal!=bad->rail.edges.end(), "missing internal edge");
            for(auto& edge:bad->rail.edges) if(edge.id==a.edge) { edge.bundle_id=0; edge.lane_index=0; edge.build_operation_id=0; }
            bundles[0].lanes[0].edges[0].edge_id=internal->id;
            internal->bundle_id=one; internal->lane_index=0; internal->build_operation_id=op1;
        }
        if(mutation==8) bad->rail.next_bundle_id=two;
        if(mutation==9) bad->rail.next_build_operation_id=op2;
        if(mutation==10) bundles[0].centreline[0].x=1.0e100;
        save(path,*bad); persistence::SaveError error;
        require(!persistence::load_world(path,*loaded,nullptr,&error), "invalid bundle accepted " + std::to_string(mutation));
        require(persistence::authoritative_state_hash(*loaded)==unchanged, "failed bundle load changed world");
    }
    auto sections=read_sections(original); rail_section(sections).version=16U;
    write_file(path,rebuild_save(original,sections)); persistence::SaveError error;
    require(!persistence::load_world(path,*loaded,nullptr,&error) && error.code==persistence::SaveErrorCode::UnsupportedVersion &&
        error.message.find("predates track bundles")!=std::string::npos, "Rail16 rejection");
    require(persistence::authoritative_state_hash(*loaded)==unchanged, "legacy rejection changed world");
    // Round-trip a bundle made by the player construction transaction.
    rail::RailNetwork player;
    terrain::TerrainEditResult player_edit;
    rail::RailPlayerBundleRequest player_spec{{{0, 90}, {100, 90}}, {0}, 1};
    const std::vector<rail::RailTrackPlacementRequest> player_requests{{0, 90, 100, 90}};
    require(player.build_tracks_with_earthworks_atomic(player_requests, terrain, player_edit,
        nullptr, {}, &player_spec).success(), "player bundle construction");
    state->rail=player.capture_persistent_state(); save(path,*state); load(path,*loaded);
    require(restored.restore_persistent_state(loaded->rail) && restored.validate_bundles() &&
        restored.state_hash()==player.state_hash(), "player bundle roundtrip");
    rail::RailNetwork no_bundle_net; const auto no_bundle_edge=no_bundle_net.build_track({0,100,100,100},terrain); require(no_bundle_edge.success(), "unbundled fixture");
    state->rail=no_bundle_net.capture_persistent_state(); save(path,*state); load(path,*loaded);
    require(restored.restore_persistent_state(loaded->rail) && restored.state_hash()==no_bundle_net.state_hash() && loaded->rail.bundles.empty() && loaded->rail.edges.front().bundle_id==0, "unbundled roundtrip");
    rail::RailNetwork shortened;
    const auto e1=shortened.build_track({0,130,100,130},terrain);
    const auto e2=shortened.build_track({0,160,100,160},terrain);
    const auto e3=shortened.build_track({0,190,100,190},terrain);
    require(e1.success() && e2.success() && e3.success(), "deletion fixture tracks");
    const auto op=shortened.allocate_build_operation_id();
    const auto id=shortened.create_bundle(op,centre,4.4,{{{e1.edge,0,30,true},{e2.edge,30,60,true},{e3.edge,60,100,true}}});
    require(id && shortened.remove_edge(e2.edge) && shortened.validate_bundles(), "middle edge removal");
    const auto* after=shortened.bundle(id);
    require(after && after->lanes[0].edges.size()==2 && after->lanes[0].edges[1].s_begin==30 && after->lanes[0].edges[1].s_end==70, "removed interval was not closed");
    state->rail=shortened.capture_persistent_state(); save(path,*state); load(path,*loaded);
    require(restored.restore_persistent_state(loaded->rail) && restored.validate_bundles() && restored.state_hash()==shortened.state_hash() &&
        restored.bundle(id)->lanes[0].edges[1].s_begin==30 && restored.bundle(id)->lanes[0].edges[1].s_end==70,
        "closed interval changed on save");
}

} // namespace

int main() {
    try {
        bundle_save_regressions();
        quad_bundle_save_roundtrip();
        joined_quad_save_roundtrip();
        station_save_regressions();
        island_station_save_roundtrip();
        station_length_save_regressions();
        connected_extension_save_regressions();
        station_module_save_regressions();
        std::cout << "Station civic-concourse save and migration tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Station civic-concourse save test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
