// Included after the ordinary parcels; use the same spatial index and full
// station/road/rail clearance predicate. These are saved lots, not fake houses.
for (const auto& road : result.roads.segments()) {
    if (road.profile != local) continue;
    const auto& a = result.roads.find_node(road.from_node)->position;
    const auto& b = result.roads.find_node(road.to_node)->position;
    const double length = std::hypot(b.x-a.x, b.y-a.y);
    if (length < 10.0) continue;
    const double tx = (b.x-a.x)/length, tz = (b.y-a.y)/length;
    if (std::abs(tx) < .85 || std::abs((a.y+b.y)*.5-rail_z) > 44.0) continue;
    for (double distance = 4.0; distance < length-4.0; distance += 3.1) {
        const double x = a.x+distance*tx, z = a.y+distance*tz;
        const double side = (rail_z-z)*tx > 0 ? 1.0 : -1.0;
        const auto random = mix(config.seed ^ road.id ^
            (static_cast<std::uint64_t>(distance*10.0)<<24U) ^ 0x5241494C4C4F54ULL);
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            const bool parking = attempt == 2 || random%7U == 0;
            const double width = attempt == 0 ? 6.4 : attempt == 1 ? 5.4 : 3.1;
            const double depth = attempt == 0 ? 6.6 : 5.6;
            const double offset = road_corridor_half_width(road.profile) +
                building_road_setback + .20 + depth*.5;
            building::ParcelFootprint f{x-side*tz*offset, z+side*tx*offset,
                width, depth, std::atan2(tz,tx)+(side>0 ? pi : 0)};
            if (!legal(f)) continue;
            CityParcelBlueprint parcel;
            parcel.formation.footprint=f; parcel.formation.road_id=road.id;
            const double station_distance=std::min({std::abs(f.center_x-230.4),
                std::abs(f.center_x-640.0),std::abs(f.center_x-1049.6)});
            parcel.district=station_distance<120 ? CityDistrict::StationFront : CityDistrict::Residential;
            parcel.formation.land_use=station_distance<120 && random%3U!=0 ?
                building::BuildingUse::Commercial : building::BuildingUse::Residential;
            parcel.planned_floor_count=static_cast<std::uint16_t>(2U+(random%5U==0 ? 1U : 0U));
            parcel.initial_capacity_weight=width*depth*parcel.planned_floor_count;
            parcel.future_capacity_weight=parcel.initial_capacity_weight*1.15;
            parcel.street_infill=true;
            parcel.chunk_index=std::min(2U,static_cast<unsigned>(f.center_z/1280*3))*3+
                std::min(2U,static_cast<unsigned>(f.center_x/1280*3));
            if (parking) {
                parcel.buildable=false; parcel.open_space=OpenSpaceType::ParkingLot;
            } else result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
            result.parcels.push_back(parcel); index_parcel(result.parcels.size()-1);
            break;
        }
    }
}
