// Opt-in seed layout. Roads and real ParcelBuildingSystem records are the
// durable result; ordinary parcel dressing renders/updates both fresh and
// saved cities. There is no screenshot-only ground mesh to reconstruct.
PopulationCityConfig frontage_city_config(bool sample) {
    auto c=population_city_config_for_target(sample ? 20'000U : 1'000'000U);
    c.seed=0x415A554D413031ULL;
    c.blocks_x=c.blocks_z=sample ? 16U : 124U;
    c.block_spacing=40.;c.chunk_count=sample ? 4U : 16U;
    c.minimum_frontage=6.;c.maximum_frontage=24.;c.enable_frontage_city=true;
    return c;
}

PopulationCityBlueprint make_frontage_city_blueprint(PopulationCityConfig config) {
    PopulationCityBlueprint out;out.config=config;out.parcel_formation.resize(config.chunk_count);
    for(auto& input:out.parcel_formation){input.municipality=1;input.use_explicit_candidates=true;}
    const unsigned n=config.blocks_x;const double extent=n*config.block_spacing;
    const auto smooth=[](double v){v=std::clamp(v,0.,1.);return v*v*(3.-2.*v);};
    const auto point=[&](double x,double z){
        const double west=1.-smooth((x/extent-.43)/.20);
        const double north=1.-smooth((z/extent-.45)/.20);
        const double edge=std::sin(std::numbers::pi*x/extent)*std::sin(std::numbers::pi*z/extent);
        // District-scale inherited routes. The south-east retains its grid.
        return transport::RoadGeometryPoint{x+28.*std::sin(z/210.)*west*edge,
            z+23.*std::sin(x/260.)*north*edge};
    };
    const auto park=[&](unsigned x,unsigned z){
        return n>20 && ((x>=n/5&&x<n/5+4&&z>=n/4&&z<n/4+4)||
            (x>=n*3/4&&x<n*3/4+3&&z>=n*2/3&&z<n*2/3+5));
    };
    const auto id=[&](unsigned x,unsigned z){return std::uint64_t(z)*(n+1)+x+1;};
    for(unsigned z=0;z<=n;++z)for(unsigned x=0;x<=n;++x){auto p=point(x*config.block_spacing,z*config.block_spacing);if(!out.roads.add_node({id(x,z),{p.x,p.y},{}}))throw std::runtime_error("frontage node rejected");}
    std::vector<std::uint64_t> vertical((n+1)*n);
    std::uint64_t next=1;
    for(unsigned z=0;z<=n;++z)for(unsigned x=0;x<=n;++x)for(unsigned axis=0;axis<2;++axis){
        if((axis==0&&x==n)||(axis==1&&z==n))continue;
        // A merged park keeps its perimeter street, not an interior road grid.
        if(axis==0&&z>0&&z<n&&park(x,z-1)&&park(x,z))continue;
        if(axis==1&&x>0&&x<n&&park(x-1,z)&&park(x,z))continue;
        transport::RoadSourceSegment s;s.id=next++;s.from_node=id(x,z);s.to_node=id(x+(axis==0),z+(axis==1));
        const unsigned line=axis==0 ? z : x;
        s.profile=line%12==0 ? transport::RoadProfile::Arterial : line%4==0 ? transport::RoadProfile::Collector : transport::RoadProfile::Local;
        s.capacity=s.profile==transport::RoadProfile::Local?180.:720.;s.free_flow_cost=1.;
        // The common centreline renderer receives sampled gentle bends.
        for(unsigned step=1;step<4;++step){double t=step*.25;auto p=point((x+(axis==0?t:0))*config.block_spacing,(z+(axis==1?t:0))*config.block_spacing);s.geometry.push_back(p);}
        if(axis==1)vertical[z*(n+1)+x]=s.id;
        if(!out.roads.add_segment(s))throw std::runtime_error("frontage road rejected");
    }
    std::unordered_map<std::int64_t,std::vector<std::size_t>> occupied;
    const auto buckets=[&](const building::ParcelFootprint& f){auto b=expanded_footprint_bounds(f,.25);return std::array<int,4>{int(std::floor(b.minimum_x/64.)),int(std::floor(b.maximum_x/64.)),int(std::floor(b.minimum_z/64.)),int(std::floor(b.maximum_z/64.))};};
    const auto bucket=[](int x,int z){return (std::int64_t(z)<<32)^std::uint32_t(x);};
    const auto legal=[&](const building::ParcelFootprint& f){
        if(footprint_intersects_any_road(out.roads,f))return false;
        auto enlarged=f;enlarged.width+=.3;enlarged.depth+=.3;auto b=buckets(enlarged);
        for(int z=b[2];z<=b[3];++z)for(int x=b[0];x<=b[1];++x)for(auto index:occupied[bucket(x,z)])
            if(footprints_overlap(enlarged,out.parcels[index].formation.footprint))return false;
        return true;
    };
    const auto columns=population_city_region_columns(config);
    for(unsigned z=0;z<n;++z)for(unsigned x=0;x<n;++x){
        if(park(x,z)||x==n/2)continue; // real elevated rail/station reservation
        for(unsigned side=0;side<2;++side){
            const auto* road=out.roads.find_segment(vertical[z*(n+1)+x+side]);if(!road)continue;
            const auto a=out.roads.find_node(road->from_node)->position,b=out.roads.find_node(road->to_node)->position;
            const double length=std::hypot(b.x-a.x,b.y-a.y),tx=(b.x-a.x)/length,tz=(b.y-a.y)/length;
            const double sign=side==0?1.:-1.,nx=tz*sign,nz=-tx*sign;
            const double half=road_corridor_half_width(road->profile);
            const auto* opposite=out.roads.find_segment(vertical[z*(n+1)+x+(1-side)]);
            const double opposite_half=opposite?road_corridor_half_width(opposite->profile):3.25;
            const auto oa=opposite?out.roads.find_node(opposite->from_node)->position:a;
            const auto ob=opposite?out.roads.find_node(opposite->to_node)->position:b;
            const double cell_width=std::abs(((oa.x+ob.x-a.x-b.x)*.5)*nx+((oa.y+ob.y-a.y-b.y)*.5)*nz);
            const double front_setback=building_road_setback+.15;

            const double end=std::max(road_corridor_half_width(z%12==0?transport::RoadProfile::Arterial:z%4==0?transport::RoadProfile::Collector:transport::RoadProfile::Local),
                road_corridor_half_width((z+1)%12==0?transport::RoadProfile::Arterial:(z+1)%4==0?transport::RoadProfile::Collector:transport::RoadProfile::Local))+1.;
            const unsigned parts=(x<n/2 && road->profile==transport::RoadProfile::Local) ? 3U : 2U;
            const double stride=(length-2.*end)/parts;if(stride<6.)continue;
            for(unsigned part=0;part<parts;++part){
                const auto random=mix(config.seed^(std::uint64_t(z)<<32)^std::uint64_t(x*17+side*7+part));
                const double along=end+(part+.5)*stride;
                const double depth=std::clamp((cell_width-half-opposite_half-2.*front_setback)*.5-.25,9.5,16.);
                CityParcelBlueprint p;p.formation.footprint={a.x+tx*along+nx*(half+front_setback+depth*.5),a.y+tz*along+nz*(half+front_setback+depth*.5),stride-.7,depth,std::atan2(tz*sign,tx*sign)};
                for(unsigned attempt=0;attempt<3&&!legal(p.formation.footprint);++attempt){p.formation.footprint.width*=.91;p.formation.footprint.depth*=.91;}
                if(!legal(p.formation.footprint))continue;
                const auto& f=p.formation.footprint;
                const double rail_x=(n/2+.5)*config.block_spacing;
                double station_distance=extent;
                for(double fraction:{.25,.5,.75})station_distance=std::min(station_distance,std::hypot(f.center_x-rail_x,f.center_z-extent*fraction));
                const bool core=station_distance<150.;
                const bool main=road->profile!=transport::RoadProfile::Local;
                const bool west=x<n/2;const bool house=west&&!main&&!core&&random%5<2;
                p.district=core?CityDistrict::StationFront:main?CityDistrict::Cbd:west?CityDistrict::Suburban:CityDistrict::Residential;
                p.formation.land_use=random%7==0?building::BuildingUse::Commercial:main&&random%9==0?building::BuildingUse::Office:building::BuildingUse::Residential;
                p.planned_floor_count=std::uint16_t(core?14+random%9:main?8+random%5:house?2+random%2:6+random%5);
                p.formation.road_id=road->id;p.formation.road_access=1.;
                p.formation.maximum_density=building::DevelopmentDensity::High;
                const auto cx=std::min(columns-1,unsigned(f.center_x/extent*columns));
                const auto rows=config.chunk_count/columns,cz=std::min(rows-1,unsigned(f.center_z/extent*rows));p.chunk_index=cz*columns+cx;
                p.initial_capacity_weight=f.width*f.depth*p.planned_floor_count;p.future_capacity_weight=p.initial_capacity_weight;
                out.parcel_formation[p.chunk_index].candidates.push_back(p.formation);
                auto bins=buckets(f);auto index=out.parcels.size();out.parcels.push_back(p);
                for(int bz=bins[2];bz<=bins[3];++bz)for(int bx=bins[0];bx<=bins[1];++bx)occupied[bucket(bx,bz)].push_back(index);
            }
        }
    }
    // Fill only genuinely unowned street-front gaps. Existing properties,
    // parks, railway land and the road carriageway remain authoritative.
    // These are real small homes/shops, not decorative building instances.
    for (const auto& road:out.roads.segments()) {
        const auto a=out.roads.find_node(road.from_node)->position,b=out.roads.find_node(road.to_node)->position;
        if (std::abs(b.x-a.x)<std::abs(b.y-a.y)) continue;
        const double length=std::hypot(b.x-a.x,b.y-a.y),tx=(b.x-a.x)/length,tz=(b.y-a.y)/length;
        const double half=road_corridor_half_width(road.profile);
        for (int side:{-1,1}) for (double along=6.;along<length-5.;along+=8.8) {
            const double nx=-tz*side,nz=tx*side;
            CityParcelBlueprint p;p.street_infill=true;p.district=CityDistrict::Residential;
            p.formation.footprint={a.x+tx*along+nx*(half+building_road_setback+.15+2.6),a.y+tz*along+nz*(half+building_road_setback+.15+2.6),7.4,5.2,std::atan2(tz,tx)+(side>0?std::numbers::pi:0.)};
            const auto& f=p.formation.footprint;auto bounds=expanded_footprint_bounds(f,.3);
            if(bounds.minimum_x<0||bounds.minimum_z<0||bounds.maximum_x>extent||bounds.maximum_z>extent)continue;
            if(bounds.maximum_x>(n/2)*config.block_spacing&&bounds.minimum_x<(n/2+1)*config.block_spacing)continue;
            bool reserved=false;
            const int cellx=int(f.center_x/config.block_spacing),cellz=int(f.center_z/config.block_spacing);
            for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx)
                if(cellx+dx>=0&&cellz+dz>=0&&cellx+dx<int(n)&&cellz+dz<int(n)&&park(cellx+dx,cellz+dz))reserved=true;
            if(reserved||!legal(f))continue;
            const auto random=mix(config.seed^std::uint64_t(std::llround(f.center_x*100))^(std::uint64_t(std::llround(f.center_z*100))<<32));
            p.formation.land_use=random%13==0?building::BuildingUse::Commercial:building::BuildingUse::Residential;
            p.formation.road_id=road.id;p.formation.road_access=1.;p.planned_floor_count=2+random%2;
            p.formation.maximum_density=building::DevelopmentDensity::Medium;
            const auto cx=std::min(columns-1,unsigned(f.center_x/extent*columns)),rows=config.chunk_count/columns;
            p.chunk_index=std::min(rows-1,unsigned(f.center_z/extent*rows))*columns+cx;
            p.initial_capacity_weight=f.width*f.depth*p.planned_floor_count;p.future_capacity_weight=p.initial_capacity_weight;
            out.parcel_formation[p.chunk_index].candidates.push_back(p.formation);
            auto bins=buckets(f);auto index=out.parcels.size();out.parcels.push_back(p);
            for(int bz=bins[2];bz<=bins[3];++bz)for(int bx=bins[0];bx<=bins[1];++bx)occupied[bucket(bx,bz)].push_back(index);
        }
    }
    out.metrics.target_population=config.target_population;out.metrics.total_parcels=out.metrics.buildable_parcels=out.parcels.size();
    for(auto& p:out.parcels){out.metrics.street_infill_parcels+=p.street_infill;++out.metrics.parcels_by_district[std::size_t(p.district)];++out.metrics.buildable_by_use[std::size_t(p.formation.land_use)];out.metrics.high_rise_parcels+=p.planned_floor_count>=10;}
    for(auto& r:out.roads.segments()){auto a=out.roads.find_node(r.from_node)->position,b=out.roads.find_node(r.to_node)->position;out.metrics.diagonal_road_segments+=std::abs(a.x-b.x)>.01&&std::abs(a.y-b.y)>.01;out.metrics.irregular_road_segments+=!r.geometry.empty();}
    return out;
}

bool validate_frontage_city_blueprint(const PopulationCityBlueprint& b,std::string* error){
    if(!b.roads.validate(error)||b.parcels.empty())return false;
    std::unordered_set<std::uint64_t> seen;std::vector<std::uint64_t> queue;
    for(auto& n:b.roads.nodes())if(!n.connected_segments.empty()){queue.push_back(n.id);seen.insert(n.id);break;}
    for(std::size_t i=0;i<queue.size();++i)for(auto id:b.roads.find_node(queue[i])->connected_segments){auto*r=b.roads.find_segment(id);auto other=r->from_node==queue[i]?r->to_node:r->from_node;if(seen.insert(other).second)queue.push_back(other);}
    for(auto& n:b.roads.nodes())if(!n.connected_segments.empty()&&!seen.contains(n.id)){set_error(error,"frontage road graph disconnected");return false;}
    for(auto& p:b.parcels)if(!b.roads.find_segment(p.formation.road_id)||footprint_intersects_any_road(b.roads,p.formation.footprint)){set_error(error,"frontage lot lacks a legal road edge");return false;}
    return true;
}

rail::RailPersistentState make_frontage_city_rail(const PopulationCityBlueprint& b){
    rail::RailPersistentState state;const double extent=b.config.blocks_x*b.config.block_spacing,x=(b.config.blocks_x/2+.5)*b.config.block_spacing;
    for(unsigned i=0;i<=4;++i)state.nodes.push_back({state.next_node_id++,x,extent*i*.25,12.});
    for(unsigned i=1;i<state.nodes.size();++i)state.edges.push_back({state.next_edge_id++,state.nodes[i-1].id,state.nodes[i].id,extent*.25,0.,80.,24.,rail::RailElevationMode::Elevated,false,true,0.,0.});
    for (unsigned i=1; i<=3; ++i) {
        rail::RailStation station;
        station.id=state.next_station_id++;
        station.name="Azuma "+std::to_string(i);
        station.x=x;
        station.z=extent*i*.25;
        station.elevation=12.;
        station.platforms=2;
        station.layout=rail::RailStationLayout::CorridorThreeCar;
        station.elevation_mode=rail::RailElevationMode::Elevated;
        station.connected_edges={i,i+1};
        station.heading_radians=std::numbers::pi/2.;
        state.stations.push_back(std::move(station));
    }
    return state;
}
