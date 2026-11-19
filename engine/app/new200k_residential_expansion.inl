// Included after the inherited Kawase centre is complete. New neighbourhoods
// use ordinary metre-scale streets and apartment lots; no population weights
// inflate a detached house into an invisible tower.
result.config = region_config;
const auto add_expansion_road = [&](Point a, Point b) {
    const auto from = node(a), to = node(b);
    const auto definition = transport::road_profile_definition(collector);
    const auto id = static_cast<transport::RoadSegmentId>(result.roads.segments().size() + 1U);
    if (!result.roads.add_segment({id, from, to, collector,
            transport::RoadDirectionality::TwoWay, definition.capacity, definition.free_flow_cost, {}}))
        throw std::runtime_error("New200K expansion road rejected");
    return id;
};
// The railway remains in its inherited location. Both sides connect via the
// four original public crossings; no unmarked fifth crossing is introduced.
const auto expansion_district = [&](double first_z, unsigned rows, unsigned horizontal_blocks = 23U) {
    constexpr double first_x = 1360.0, spacing = 160.0;
    std::vector<transport::RoadSegmentId> frontages(horizontal_blocks * (rows + 1U));
    for (unsigned row = 0; row <= rows; ++row)
        for (unsigned column = 0; column < horizontal_blocks; ++column)
            frontages[row * horizontal_blocks + column] = add_expansion_road(
                {first_x + column * spacing, first_z + row * spacing},
                {first_x + (column + 1U) * spacing, first_z + row * spacing});
    for (unsigned column = 0; column <= horizontal_blocks; ++column)
        for (unsigned row = 0; row < rows; ++row)
            add_expansion_road({first_x + column * spacing, first_z + row * spacing},
                {first_x + column * spacing, first_z + (row + 1U) * spacing});
    for (unsigned row = 0; row < rows; ++row) {
        for (unsigned column = 0; column < horizontal_blocks; ++column) {
            const double x = first_x + column * spacing, z = first_z + row * spacing;
            const auto random = mix(region_config.seed ^ static_cast<std::uint64_t>(x * 11 + z * 17));
            // Four independent road-fronting apartment buildings surround an
            // open interior; 65 square metres per flat and real shared space.
            for (unsigned side = 0; side < 2U; ++side) {
                for (unsigned frontage = 0; frontage < 2U; ++frontage) {
                    CityParcelBlueprint apartment;
                    apartment.district = CityDistrict::Residential;
                    apartment.formation.footprint = {x + 43.0 + frontage * 74.0,
                        z + (side == 0U ? 24.0 : 136.0), 44.0, 22.0, side == 0U ? 0.0 : pi};
                    apartment.formation.road_id = frontages[(row + side) * horizontal_blocks + column];
                    apartment.formation.land_use = building::BuildingUse::Residential;
                    apartment.planned_floor_count = static_cast<std::uint16_t>(6U + (random + side + frontage) % 3U);
                    apartment.stage = DevelopmentStage::Stable;
                    apartment.initial_capacity_weight = static_cast<double>(new200k_dwelling_units(apartment));
                    apartment.future_capacity_weight = apartment.initial_capacity_weight;
                    if (footprint_intersects_any_road(result.roads, apartment.formation.footprint) ||
                        footprint_intersects_rail(result.config, apartment.formation.footprint))
                        throw std::runtime_error("New200K expansion apartment lacks physical clearance");
                    result.parcels.push_back(apartment);
                }
            }
            // A reachable neighbourhood shop/office and a small public green
            // occupy the side street frontage, preserving mixed local land use.
            const auto* side_road = result.roads.find_segment(
                static_cast<transport::RoadSegmentId>(frontages.back() + 1U + column * rows + row));
            if (!side_road) throw std::runtime_error("New200K neighbourhood frontage missing");
            CityParcelBlueprint service;
            service.district = CityDistrict::Subcenter;
            service.formation.footprint = {x + 25.0, z + 80.0, 28.0, 28.0, pi * .5};
            service.formation.road_id = side_road->id;
            service.formation.land_use = random % 3U == 0U ? building::BuildingUse::Office : building::BuildingUse::Commercial;
            service.planned_floor_count = static_cast<std::uint16_t>(2U + random % 3U);
            service.initial_capacity_weight = 28.0 * 28.0 * service.planned_floor_count;
            service.future_capacity_weight = service.initial_capacity_weight;
            result.parcels.push_back(service);
            CityParcelBlueprint green;
            green.buildable = false;
            green.district = CityDistrict::Suburban;
            green.open_space = OpenSpaceType::Park;
            green.formation.footprint = {x + 126.0, z + 80.0, 34.0, 34.0, 0.0};
            green.formation.road_id = side_road->id;
            result.parcels.push_back(green);
        }
    }
};
if (region_config.target_population <= 50'000U) {
    expansion_district(80.0, 2U, 10U);
    expansion_district(800.0, 2U, 10U);
} else {
    expansion_district(80.0, 3U);
    expansion_district(800.0, 10U);
}
// Simulation chunks cover the expanded region. Rebuild the candidate index
// after moving the boundaries so the old centre and new flats share one truth.
for (auto& input : result.parcel_formation) input.candidates.clear();
for (auto& parcel : result.parcels) {
    const auto& f = parcel.formation.footprint;
    const unsigned x = std::min(2U, static_cast<unsigned>(f.center_x / terrain::new200k_extent * 3U));
    const unsigned z = std::min(2U, static_cast<unsigned>(f.center_z / terrain::new200k_depth * 3U));
    parcel.chunk_index = z * 3U + x;
    if (parcel.buildable) result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
    if (parcel.formation.land_use == building::BuildingUse::Residential && parcel.buildable) {
        parcel.initial_capacity_weight = static_cast<double>(new200k_dwelling_units(parcel));
        parcel.future_capacity_weight = parcel.initial_capacity_weight;
    }
}
