// Regression coverage for explicit civic-concourse state and historical station saves.
#include "engine/persistence/world_save.h"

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
    require(section.version == 16U, "expected the Rail v16 station schema");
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
    require(found != report.sections.end() && found->version == 16U,
        "current saves must publish Rail section v16");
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

    // Rail v13 lacks both the civic flag and independent length.
    // Remove their actual bytes; never merely relabel a new payload.
    auto& legacy_rail = rail_section(sections);
    for (auto it = flag_offsets.rbegin(); it != flag_offsets.rend(); ++it)
        legacy_rail.payload.erase(legacy_rail.payload.begin() + static_cast<std::ptrdiff_t>(*it),
            legacy_rail.payload.begin() + static_cast<std::ptrdiff_t>(*it + 25U));
    legacy_rail.version = 13U;
    write_file(path, rebuild_save(original, sections));
    load(path, *loaded);
    const std::array<bool, 4U> migrated_flags{true, true, false, false};
    check_stations(*loaded, state->rail, migrated_flags);

    // Migration happens once: removing Central from a civic label, or adding it
    // to an ordinary label, must not flip the migrated choice after v14 resave.
    for (std::size_t i = 0U; i < renamed.size(); ++i)
        loaded->rail.stations[i].name = migrated_flags[i] ? "Migrated civic" : "New Central label";
    const auto migrated_rail = loaded->rail;
    save(path, *loaded);
    load(path, *loaded);
    check_stations(*loaded, migrated_rail, migrated_flags);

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
            check_stations(*loaded, migrated_rail, migrated_flags);
        }
    }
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
    // v14 has explicit civic presentation but no length override. Its topology
    // remains exactly as saved and the independent field migrates to zero.
    rail::RailNetwork defaults;
    for(const auto layout:{rail::RailStationLayout::LegacyCompact,
            rail::RailStationLayout::LocalThreeCar,rail::RailStationLayout::CentralTenCar,
            rail::RailStationLayout::CorridorThreeCar})
        require(defaults.add_station(0,0,"Old station",terrain,2U,
            rail::RailElevationMode::Surface,{},layout,.37)!=0,"old fixture construction failed");
    auto legacy_state=std::make_unique<persistence::WorldSaveState>();
    legacy_state->rail=defaults.capture_persistent_state();
    save(path,*legacy_state);const auto old_original=read_file(path);
    sections=read_sections(old_original);
    const auto old_offsets=station_flag_offsets(rail_section(sections),legacy_state->rail);
    auto& old=rail_section(sections);
    for(auto it=old_offsets.rbegin();it!=old_offsets.rend();++it)
        old.payload.erase(old.payload.begin()+static_cast<std::ptrdiff_t>(*it+1U),
            old.payload.begin()+static_cast<std::ptrdiff_t>(*it+25U));
    old.version=14U;write_file(path,rebuild_save(old_original,sections));load(path,*loaded);
    for(std::size_t i=0;i<loaded->rail.stations.size();++i) {
        const auto& station=loaded->rail.stations[i];
        require(station.platform_length_metres==0.0,"v14 migration invented an override");
        require(rail::rail_station_spec(station).platform_length==
            rail::rail_station_layout_spec(station.layout).platform_length,"v14 layout default changed");
        require(station.civic_concourse==legacy_state->rail.stations[i].civic_concourse,"v14 lost civic flag");
    }
    require(loaded->rail.nodes.size()==legacy_state->rail.nodes.size(),"migration changed node count");
    for(std::size_t i=0;i<loaded->rail.nodes.size();++i) {
        const auto& a=legacy_state->rail.nodes[i];const auto& b=loaded->rail.nodes[i];
        require(a.id==b.id&&a.x==b.x&&a.z==b.z&&a.elevation==b.elevation,"migration moved topology");
    }
    save(path,*loaded);load(path,*loaded);
    for(const auto& station:loaded->rail.stations)
        require(station.platform_length_metres==0,"resaved default gained an override");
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

void generic_motion_migration() {
    terrain::TerrainConfig config{};config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;
    terrain::TerrainHeightfield terrain(config);(void)terrain.update_residency(120,0,8U);
    rail::RailNetwork network;
    const auto a=network.add_station(0,0,"A",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    const auto b=network.add_station(240,0,"B",terrain,2U,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    const auto ap=network.station_port(a,0,1),bp=network.station_port(b,0,0);
    require(ap&&bp,"migration service ports");
    const auto track=network.build_track({ap->x,ap->z,bp->x,bp->z},terrain);
    require(track.success(),"migration track");
    const auto as=network.station_stop(a,0),bs=network.station_stop(b,0);
    const std::vector<rail::RailServiceStop> stops{{a,as->node_id,0,0},{b,bs->node_id,0,0}};
    const std::vector<rail::RailEdgeId> route{track.edge};
    const auto service=network.create_service("Legacy generic",rail::RailServiceType::Local,stops,route);
    const auto custom=network.create_service("Explicit custom",rail::RailServiceType::Local,stops,route);
    const rail::RailVehicleMotionSpec old_motion{58.89,100,1,1.3};
    require(network.set_service_formation(service,old_motion,240),"old generic motion");
    require(network.set_service_formation(custom,{58.89,99,1,1.3},240),"explicit custom motion");
    const auto depot=network.add_depot(ap->x,ap->z,terrain,4);
    require(network.assign_depot(service,depot)&&network.assign_trainsets(service,1),"migration fleet");
    rail::RailVehicleRuntime runtime;
    require(runtime.bind_service(network,service,old_motion).success(),"migration runtime");
    auto state=std::make_unique<persistence::WorldSaveState>();
    state->rail=network.capture_persistent_state();state->has_generic_rail_vehicles=true;
    state->generic_rail_vehicles=runtime.capture_persistent_state();
    const auto path=std::filesystem::temp_directory_path()/("metroplex-station-motion-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".save");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove(path,e);}} cleanup{path};
    save(path,*state);const auto original=read_file(path);auto sections=read_sections(original);
    const auto flags=station_flag_offsets(rail_section(sections),state->rail);
    auto& section=rail_section(sections);
    for(auto i=flags.rbegin();i!=flags.rend();++i)section.payload.erase(section.payload.begin()+static_cast<std::ptrdiff_t>(*i),section.payload.begin()+static_cast<std::ptrdiff_t>(*i+25U));
    section.version=13;write_file(path,rebuild_save(original,sections));
    auto loaded=std::make_unique<persistence::WorldSaveState>();load(path,*loaded);
    require(std::abs(loaded->rail.services[0].motion.train_length_metres-59.92)<1e-9,"old generic service envelope not migrated");
    require(std::abs(loaded->generic_rail_vehicles.bindings[0].motion.train_length_metres-59.92)<1e-9,"old generic binding envelope not migrated");
    require(std::abs(loaded->rail.services[1].motion.train_length_metres-58.89)<1e-9,"unknown custom motion was guessed");
    require(loaded->generic_rail_vehicles.vehicles[0].metres_along_route_edge==state->generic_rail_vehicles.vehicles[0].metres_along_route_edge,"migration moved train");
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
    const auto old_original = read_file(path);
    auto sections = read_sections(old_original);
    auto& old = rail_section(sections);
    const auto old_offset = station_flag_offsets(old, state->rail).front();
    // Produce a genuine v15 payload by deleting the appended counter/count,
    // not merely relabelling a v16 save. Historical stations own no modules.
    old.payload.erase(old.payload.begin() + static_cast<std::ptrdiff_t>(old_offset + 9U),
        old.payload.begin() + static_cast<std::ptrdiff_t>(old_offset + 25U));
    old.version = 15U;
    write_file(path, rebuild_save(old_original, sections));
    auto loaded = std::make_unique<persistence::WorldSaveState>();
    load(path, *loaded);
    require(loaded->rail.stations.front().modules.empty() &&
        loaded->rail.stations.front().next_module_id == 1U, "v15 gained accessories or lost first module ID");
    require(loaded->rail.stations.front().id == id &&
        loaded->rail.stations.front().connected_edges == state->rail.stations.front().connected_edges,
        "v15 module migration changed topology");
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

} // namespace

int main() {
    try {
        station_save_regressions();
        station_length_save_regressions();
        generic_motion_migration();
        connected_extension_save_regressions();
        station_module_save_regressions();
        std::cout << "Station civic-concourse save and migration tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Station civic-concourse save test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
