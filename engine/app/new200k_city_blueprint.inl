// Included in population_city_fixture.cpp: reuse the authoritative clearance
// predicates, never its road lattice or block-to-parcel authoring.
PopulationCityConfig new50k_city_config() {
    auto config = new200k_city_config();
    config.target_population = 50'000U;
    return config;
}

PopulationCityConfig new200k_city_config() {
    auto config = population_city_config_for_target(200'000U);
    config.seed = 0x4E45573230304BULL;
    // Extent/index metadata only. No block coordinates author a road or lot.
    config.blocks_x = 160U;
    config.blocks_z = 80U;
    config.maximum_frontage = 52.0;
    config.enable_new200k = true;
    return config;
}

PopulationCityBlueprint make_new200k_blueprint(PopulationCityConfig config) {
    if(config.blocks_x!=160||config.blocks_z!=80||config.block_spacing!=32.0||config.chunk_count!=9||
        config.minimum_frontage>5.4||config.maximum_frontage<52.0)
        throw std::invalid_argument("New200K requires its 5120 x 2560 m extent, nine chunks and authored frontage range");
    const auto region_config = config;
    // The original centre is authored in metres; expansion does not enlarge
    // its houses, stations, river crossings, or narrow streets.
    config.blocks_x = config.blocks_z = 40U;
    using Point = transport::RoadGeometryPoint;
    struct Stroke { Point a, b; transport::RoadProfile profile; std::vector<double> cuts{0.0,1.0}; };
    std::vector<Stroke> strokes;
    const auto path = [&](const std::vector<Point>& points, transport::RoadProfile profile) {
        for (std::size_t i=1; i<points.size(); ++i)
            if (std::hypot(points[i].x-points[i-1].x,points[i].y-points[i-1].y)>2.0)
                strokes.push_back({points[i-1],points[i],profile});
    };
    const auto local = transport::RoadProfile::Local;
    const auto collector = transport::RoadProfile::Collector;
    // Large axes come from inherited routes and district boundaries.
    path({{470,45},{505,160},{565,290},{620,415},{677,587},{685,620}},collector);
    path({{685,692},{733,800},{825,930},{930,1040},{1090,1205}},collector);
    path({{55,55},{170,48},{270,60},{300,145},{275,275},{300,420},{270,565},{275,620}},local);
    path({{55,55},{45,275},{60,420},{50,587},{55,620}},local);
    path({{55,717},{50,875},{75,1060},{100,1205},{220,1215},{285,1205}},local);
    path({{55,717},{275,717}},local);
    path({{470,45},{745,55},{995,45},{1230,70},{1220,265},{1230,420},{1220,587},{1230,620}},local);
    path({{455,1205},{745,1210},{1090,1205},{1230,1210},{1220,1040},{1230,875},{1220,717},{1230,692}},local);
    const auto crossings=approved_rail_crossing_columns(config);
    const double rail_z=rail_corridor_z_at(config,1280,1280,640);
    std::vector<Point> east_bank,west_bank;
    for(unsigned i=0;i<=16;++i) {
        const double z=45+i*72.5;
        east_bank.push_back({terrain::new200k_river_x(z)+58,z});
        west_bank.push_back({terrain::new200k_river_x(z)-58,z});
    }
    // Bank streets stop on the two frontage roads; the railway is crossed
    // only by the four authorized streets, never by a riverside fifth one.
    path(std::vector<Point>(east_bank.begin(),east_bank.begin()+9),local);
    path(std::vector<Point>(east_bank.begin()+9,east_bank.end()),local);
    path(std::vector<Point>(west_bank.begin(),west_bank.begin()+9),local);
    path(std::vector<Point>(west_bank.begin()+9,west_bank.end()),local);
    path({{55,55},west_bank.front()},local);
    path({east_bank.front(),{470,45}},local);
    path({{285,1205},west_bank.back()},local);
    path({east_bank.back(),{455,1205}},local);
    path({{45,275},{155,245},{275,275}},collector);
    path({east_bank[3],{565,290},{730,265},{920,230},{1080,205},{1220,265}},collector);
    path({{60,420},{180,400},{300,420},east_bank[5],{620,415},{805,380},{1010,365},{1230,420}},collector);
    path({{50,587},{165,565},{270,565}},collector);
    path({east_bank[7],{677,587},{855,565},{1040,590},{1220,587}},collector);
    path({{75,1060},{180,1035},west_bank[14]},collector);
    path({{50,875},{180,855},west_bank[12],east_bank[12],{620,905},{825,930},{1030,900},{1230,875}},collector);
    path({east_bank[14],{740,1080},{930,1040},{1080,1020},{1220,1040}},collector);
    for(const auto column:crossings) {
        const double x=column*config.block_spacing;
        path({{x,587},{x,717}},collector);
    }
    // Ordinary frontage runs close to the tracks. Pull it back only around
    // the three real station sites, leaving room for their standard access.
    path({{55,631},{150,631},{175,620},{275,620}},local);
    path({{55,673},{150,673},{175,692},{275,692},{275,717}},local);
    path({east_bank[8],{448,631},{575,631},{595,620},{685,620},{705,631},
        {995,631},{1015,620},{1080,620},{1100,631},{1230,620}},local);
    path({east_bank[9],{448,673},{575,673},{595,692},{685,692},{705,673},
        {995,673},{1015,692},{1080,692},{1100,673},{1230,692}},local);
    path({east_bank[10],{640,765},{733,800},{920,775},{1105,745},{1220,717}},collector);
    path({{640,692},{640,765},{620,905},{740,1080},{745,1210}},local);
    path({{745,55},{760,170},{730,265},{805,380},{855,565},{832,587}},collector);
    path({{995,45},{1000,130},{1080,205},{1010,365},{1040,590}},collector);
    path({{1030,900},{1080,1020},{1090,1205}},local);

    #include "engine/app/new200k_dense_streets.inl"
    #include "engine/app/new200k_dense_infill.inl"
    // Reserve suburb entrances before the centre accepts neighbouring homes.
    path({{1230,420},{1360,400}},collector);
    path({{1230,875},{1360,960}},collector);

    // Short inherited access lanes end inside a block. They share a real
    // junction with the public street and receive the same frontage pass as
    // every other road, so the houses at the end remain reachable.
    const auto through_street_count=strokes.size();
    unsigned access_lane_count=0;
    const auto reserved_station=central_station_layout_for(config);
    for(std::size_t i=0;i<through_street_count && access_lane_count<24;++i) {
        const auto street=strokes[i];
        const auto random=mix(config.seed^i^0x414343455353ULL);
        const double length=std::hypot(street.b.x-street.a.x,street.b.y-street.a.y);
        if(street.profile!=local || length<60 || random%9!=0)continue;
        const double t=.35+unit(random>>8)*.30;
        const Point start{street.a.x+(street.b.x-street.a.x)*t,street.a.y+(street.b.y-street.a.y)*t};
        const double side=random%2==0?1.0:-1.0;
        const Point end{start.x-(street.b.y-street.a.y)/length*side*13.0,
            start.y+(street.b.x-street.a.x)/length*side*13.0};
        if(end.x<45 || end.x>1230 || end.y<45 || end.y>1200 || std::abs(end.y-rail_z)<42 ||
            std::abs(end.x-terrain::new200k_river_x(end.y))<55)continue;
        bool clear=true;
        for(std::size_t other=0;other<strokes.size();++other) {
            if(other==i)continue;
            const auto& road=strokes[other];
            const double dx=road.b.x-road.a.x,dz=road.b.y-road.a.y;
            const double fraction=std::clamp(((end.x-road.a.x)*dx+(end.y-road.a.y)*dz)/(dx*dx+dz*dz),0.0,1.0);
            if(std::hypot(end.x-road.a.x-fraction*dx,end.y-road.a.y-fraction*dz)<10) {clear=false;break;}
        }
        for(const auto& site:std::array<building::ParcelFootprint,3>{reserved_station.hall,
                reserved_station.street_plaza,reserved_station.opposite_landing})
            if(line_intersects_expanded_footprint(site,start,end,4.0))clear=false;
        if(clear) {strokes.push_back({start,end,local});++access_lane_count;}
    }

    const auto cross=[](Point a,Point b){return a.x*b.y-a.y*b.x;};
    // Split every geometric intersection, including T-junctions; visual
    // crossing without shared routable authority would leave disconnected roads.
    for(std::size_t i=0;i<strokes.size();++i) for(std::size_t j=i+1;j<strokes.size();++j) {
        auto& a=strokes[i];auto& b=strokes[j];
        const Point u{a.b.x-a.a.x,a.b.y-a.a.y},v{b.b.x-b.a.x,b.b.y-b.a.y},d{b.a.x-a.a.x,b.a.y-a.a.y};
        const double denominator=cross(u,v);
        if(std::abs(denominator)<1.e-9)continue;
        const double t=cross(d,v)/denominator,s=cross(d,u)/denominator;
        if(t>=-1.e-8&&t<=1+1.e-8&&s>=-1.e-8&&s<=1+1.e-8) {
            a.cuts.push_back(std::clamp(t,0.0,1.0));b.cuts.push_back(std::clamp(s,0.0,1.0));
        }
    }
    PopulationCityBlueprint result;result.config=config;result.parcel_formation.resize(config.chunk_count);
    for(auto& input:result.parcel_formation)input.use_explicit_candidates=true;
    const auto node=[&](Point p) {
        for(const auto& n:result.roads.nodes())if(std::hypot(n.position.x-p.x,n.position.y-p.y)<.015)return n.id;
        const auto id=static_cast<transport::RoadSourceNodeId>(result.roads.nodes().size()+1);
        if(!result.roads.add_node({id,{p.x,p.y},{}}))throw std::runtime_error("New200K node rejected");
        return id;
    };
    for(auto& stroke:strokes) {
        std::sort(stroke.cuts.begin(),stroke.cuts.end());
        stroke.cuts.erase(std::unique(stroke.cuts.begin(),stroke.cuts.end(),[](double a,double b){return std::abs(a-b)<1.e-7;}),stroke.cuts.end());
        for(std::size_t i=1;i<stroke.cuts.size();++i) {
            const auto point=[&](double t){return Point{stroke.a.x+(stroke.b.x-stroke.a.x)*t,stroke.a.y+(stroke.b.y-stroke.a.y)*t};};
            const auto a=point(stroke.cuts[i-1]),b=point(stroke.cuts[i]);
            if(std::hypot(a.x-b.x,a.y-b.y)<.1)continue;
            const auto from=node(a),to=node(b);
            if(from==to)continue;
            const auto definition=transport::road_profile_definition(stroke.profile);
            transport::RoadSourceSegment segment{result.roads.segments().size()+1,from,to,stroke.profile,
                transport::RoadDirectionality::TwoWay,definition.capacity,definition.free_flow_cost,{}};
            // Crossings over the river remain level while the terrain contains
            // the actual excavated channel. The saved road owns this elevation.
            if(std::min({terrain::new200k_height(a.x,a.y),terrain::new200k_height(b.x,b.y),
                terrain::new200k_height((a.x+b.x)*.5,(a.y+b.y)*.5)})<-.1) {
                segment.elevation_mode=transport::RoadElevationMode::Fixed;segment.fixed_elevation=.35;
            }
            if(!result.roads.add_segment(std::move(segment)))throw std::runtime_error("New200K road rejected");
        }
    }
    const auto station=central_station_layout_for(config);
    // Reserve the two real walking links before accepting neighbouring lots.
    for(const auto footprint:std::array<building::ParcelFootprint,2>{{
        {640,685.15,21,7.2,0},{640,630.625,3.4,14.75,0}}}) {
        CityParcelBlueprint walk;walk.buildable=false;walk.open_space=OpenSpaceType::Greenway;
        walk.renewal_priority=station_transition_plaza_priority;
        walk.district=CityDistrict::StationFront;walk.formation.footprint=footprint;
        walk.chunk_index=4;result.parcels.push_back(walk);
    }
    constexpr unsigned columns=40;
    std::array<std::vector<std::size_t>,columns*columns> occupied;
    const auto cell_range=[&](const building::ParcelFootprint& f) {
        const auto bounds=expanded_footprint_bounds(f,.35);
        const auto cell=[](double value){return static_cast<unsigned>(std::clamp(std::floor(value/32),0.0,39.0));};
        return std::array<unsigned,4>{cell(bounds.minimum_x),cell(bounds.maximum_x),cell(bounds.minimum_z),cell(bounds.maximum_z)};
    };
    const auto index_parcel=[&](std::size_t index) {
        const auto cells=cell_range(result.parcels[index].formation.footprint);
        for(unsigned z=cells[2];z<=cells[3];++z)for(unsigned x=cells[0];x<=cells[1];++x)
            occupied[z*columns+x].push_back(index);
    };
    for(std::size_t i=0;i<result.parcels.size();++i)index_parcel(i);
    const auto legal=[&](const building::ParcelFootprint& f) {
        const auto bounds=expanded_footprint_bounds(f,0);
        if(bounds.minimum_x<25||bounds.maximum_x>1250||bounds.minimum_z<25||bounds.maximum_z>1220)return false;
        if(footprint_intersects_any_road(result.roads,f)||footprint_intersects_rail(config,f))return false;
        if(footprints_overlap(f,station.hall)||footprints_overlap(f,station.street_plaza)||
            footprints_overlap(f,station.opposite_landing)||footprints_overlap(f,station.entrance_canopy))return false;
        for(double x:{230.4,640.0,1049.6})
            if(footprints_overlap(f,{x,rail_z,75.0,28.0,0}))return false;
        for(double z:{bounds.minimum_z,f.center_z,bounds.maximum_z})
            if(bounds.minimum_x<terrain::new200k_river_x(z)+44&&bounds.maximum_x>terrain::new200k_river_x(z)-44)return false;
        auto clearance=f;clearance.width+=.6;clearance.depth+=.6;
        const auto cells=cell_range(clearance);
        for(unsigned z=cells[2];z<=cells[3];++z)for(unsigned x=cells[0];x<=cells[1];++x)
            for(const auto index:occupied[z*columns+x])
                if(footprints_overlap(clearance,result.parcels[index].formation.footprint))return false;
        return true;
    };
    std::uint64_t ordinal=0;
    for(unsigned pass=0;pass<2;++pass)for(const auto& road:result.roads.segments()) {
        const auto& a=result.roads.find_node(road.from_node)->position;
        const auto& b=result.roads.find_node(road.to_node)->position;
        const double length=std::hypot(b.x-a.x,b.y-a.y),tx=(b.x-a.x)/length,tz=(b.y-a.y)/length;
        for(int side:{-1,1}) for(double distance=pass==0?1.0:0.5;distance<length-3;) {
            const auto random=mix(config.seed^++ordinal);
            const bool main_street=road.profile==collector;
            const double px=a.x+tx*distance,pz=a.y+tz*distance;
            const double center_distance=std::hypot(px-640,pz-690);
            const bool central=center_distance<150;
            const bool shopping=(std::abs(pz-692)<14&&std::abs(px-640)<155)||
                (std::abs(px-640)<14&&pz>692&&pz<830);
            const bool industry=px>1090&&pz<220&&main_street;
            const bool apartment=pass==0&&(central||main_street)&&random%4==0;
            const double width=pass>0?5.4+unit(random)*1.0:industry?17+unit(random)*7:
                apartment?13.0+unit(random)*6:shopping?6.5+unit(random)*4:5.5+unit(random)*2.0;
            const double depth=pass>0?7.5+unit(random>>9)*1.5:industry?16+unit(random>>9)*6:
                apartment?12+unit(random>>9)*4:8.0+unit(random>>9)*2.0;
            const double t=(distance+width*.5)/length;
            distance+=pass>0?2.5:width+.45+unit(random>>15)*.65;
            if(t>1.0)continue;
            const double offset=road_corridor_half_width(road.profile)+building_road_setback+.20+depth*.5;
            building::ParcelFootprint f{a.x+(b.x-a.x)*t-side*tz*offset,
                a.y+(b.y-a.y)*t+side*tx*offset,width,depth,std::atan2(tz,tx)+(side>0?pi:0)};
            if(!legal(f))continue;
            CityParcelBlueprint parcel;
            parcel.district=industry ? CityDistrict::Industrial : central ? CityDistrict::StationFront :CityDistrict::Residential;
            parcel.formation.footprint=f;parcel.formation.road_id=road.id;
            parcel.formation.land_use=industry?building::BuildingUse::Industrial:
                shopping?building::BuildingUse::Commercial:
                apartment&&random%3==0?building::BuildingUse::Office:
                main_street&&random%9==0?building::BuildingUse::Commercial:building::BuildingUse::Residential;
            parcel.planned_floor_count=static_cast<std::uint16_t>(industry?1+random%2:
                apartment?(central&&pz>710&&width>=17&&depth>=14&&random%7==0?10:4+random%3):
                shopping?2+random%3:2+(random%6==0?1:0));
            parcel.stage=central?DevelopmentStage::Renewal:DevelopmentStage::Existing;
            parcel.initial_capacity_weight=width*depth*parcel.planned_floor_count;
            parcel.future_capacity_weight=parcel.initial_capacity_weight*1.15;
            const unsigned x=std::min(2U,static_cast<unsigned>(f.center_x/1280*3));
            const unsigned z=std::min(2U,static_cast<unsigned>(f.center_z/1280*3));
            parcel.chunk_index=z*3+x;
            // Occasional real gaps follow ownership along the street, rather
            // than repeating the same park inside every road cell.
            if(pass==0&&random%103==0&&!central) {
                parcel.buildable=false;parcel.open_space=industry?OpenSpaceType::Yard:OpenSpaceType::ParkingLot;
            } else result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
            result.parcels.push_back(parcel);index_parcel(result.parcels.size()-1);
        }
    }
    // The shallow railway-facing lots need their own frontage pass: an
    // ordinary 8--10 m-deep house cannot fit between a 6.5 m street and the
    // rail reserve. Leaving every rejected lot as lawn made the side streets
    // read as a landscaped boulevard rather than a Japanese railway edge.
    #include "engine/app/new200k_railside_lots.inl"
    // Parking needs a usable driveway outside the public junction/crosswalk
    // envelope. A road-fronting rectangle alone does not guarantee access:
    // acute corners can consume most of a short segment's sidewalk. Keep
    // those parcels as quiet gravel gardens, rather than inaccessible bays.
    graphics::RoadNodeRenderCache parking_junctions;
    for(const auto& parcel:result.parcels)
        if(!parcel.buildable&&!parcel.civic_site&&parcel.open_space==OpenSpaceType::ParkingLot)
            parking_junctions.mark_segment_created(parcel.formation.road_id);
    parking_junctions.rebuild(result.roads);
    for(auto& parcel:result.parcels) {
        if(parcel.buildable||parcel.civic_site||parcel.open_space!=OpenSpaceType::ParkingLot)continue;
        const auto& f=parcel.formation.footprint;
        const auto* road=result.roads.find_segment(parcel.formation.road_id);
        const auto* from=road?result.roads.find_node(road->from_node):nullptr;
        const auto* to=road?result.roads.find_node(road->to_node):nullptr;
        bool accessible=road&&from&&to&&road->grade==transport::RoadGrade::AtGrade&&
            road->elevation_mode==transport::RoadElevationMode::FollowTerrain;
        if(accessible) {
            const double dx=to->position.x-from->position.x,dz=to->position.y-from->position.y;
            const double length=std::hypot(dx,dz);
            const double entry_station=((f.center_x-from->position.x)*dx+
                (f.center_z-from->position.y)*dz)/std::max(.001,length);
            const auto* cuts=parking_junctions.find_segment_cutbacks(road->id);
            const double start=cuts&&cuts->from?std::min(cuts->from->distance,length*.49)+
                cuts->from->marking_clearance:0.0;
            const double end=length-(cuts&&cuts->to?std::min(cuts->to->distance,length*.49)+
                cuts->to->marking_clearance:0.0);
            const double entry_width=f.depth<10.5?f.width-.02:std::min(4.6,f.width-.02);
            const double clearance=entry_width*.5+graphics::road_driveway_transition_length+.01;
            accessible=entry_station-clearance>=start&&entry_station+clearance<=end;
            if(accessible&&cuts) {
                const auto pose=road_frontage_pose(result.roads,road->id,f.center_x,f.center_z);
                const auto& runtime=transport::road_corridor_type(road->profile);
                const double signed_lateral=((f.center_z-from->position.y)*dx-
                    (f.center_x-from->position.x)*dz)/std::max(.001,length);
                double sidewalk_width=0.0;
                for(const auto& band:runtime.bands) {
                    if(band.type!=corridor::CorridorElementType::Sidewalk)continue;
                    if((band.minimum_offset+band.maximum_offset)*signed_lateral>0)
                        sidewalk_width=band.maximum_offset-band.minimum_offset;
                }
                if(!pose||sidewalk_width<=.02)accessible=false;
                else {
                    const double outer=road_corridor_half_width(road->profile);
                    const building::ParcelFootprint crossing{
                        pose->closest_x-pose->front_x*(outer-sidewalk_width*.5),
                        pose->closest_z-pose->front_z*(outer-sidewalk_width*.5),
                        entry_width-.01,sidewalk_width-.01,pose->rotation};
                    const auto crosses_carriageway=[&](const auto& endpoint) {
                        if(!endpoint)return false;
                        for(const auto& exclusion:endpoint->carriageway_exclusions) {
                            graphics::parcel_ground::Polygon boundary;
                            double winding=0;
                            for(std::size_t i=0;i<exclusion.size();++i) {
                                const auto a=exclusion[i],b=exclusion[(i+1)%exclusion.size()];
                                boundary.push_back({a.x,a.y});winding+=a.x*b.y-b.x*a.y;
                            }
                            if(winding<0)std::reverse(boundary.begin(),boundary.end());
                            if(graphics::parcel_ground::area(graphics::parcel_ground::intersect(
                                graphics::parcel_ground::corners(crossing),boundary))>.0001)return true;
                        }
                        return false;
                    };
                    // At acute joins, an adjoining carriageway can clip an
                    // outer sidewalk farther along than its centre cutback.
                    // That exclusion is also authoritative for lot access.
                    accessible=!crosses_carriageway(cuts->from)&&!crosses_carriageway(cuts->to);
                }
            }
        }
        if(!accessible)parcel.open_space=OpenSpaceType::VacantLot;
    }
    // Tall station residences survive frontage variation. Selecting from
    // accepted lots keeps the skyline inside the same clearance authority;
    // a rare random combination must not erase the district's height layer.
    unsigned station_towers=0;
    for(auto& parcel:result.parcels) {
        if(station_towers>=3)break;
        const auto& footprint=parcel.formation.footprint;
        if(!parcel.buildable || parcel.planned_floor_count<4 ||
            parcel.district!=CityDistrict::StationFront || footprint.center_z<710 ||
            footprint.width<14 || footprint.depth<12 ||
            parcel.formation.land_use==building::BuildingUse::Industrial)continue;
        parcel.planned_floor_count=static_cast<std::uint16_t>(8+station_towers);
        parcel.initial_capacity_weight=footprint.width*footprint.depth*parcel.planned_floor_count;
        parcel.future_capacity_weight=parcel.initial_capacity_weight*1.15;
        ++station_towers;
    }
    #include "engine/app/new200k_residential_expansion.inl"
    result.metrics=measure_population_city_blueprint(result);
    return result;
}
