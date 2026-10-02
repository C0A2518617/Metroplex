// Fill only the unoccupied railway-side reserve. Boolean clipping follows the
// actual property/road edges; rejecting whole 2 x 4 m samples left conspicuous
// staircase-shaped lawn fragments beside rotated houses and parking aprons.
{
    namespace ground = graphics::parcel_ground;
    const double rail_z=rail_corridor_z_at(blueprint.config,city_width,city_depth,640);
    std::vector<building::ParcelFootprint> protected_ground;
    for(double x:{230.4,640.0,1049.6}) {
        const auto layout=graphics::central_station_spatial_layout(x,rail_z,0,1,1);
        protected_ground.insert(protected_ground.end(),{layout.hall,layout.street_plaza,
            layout.opposite_landing,layout.entrance_canopy});
        protected_ground.push_back({x,rail_z,65.0,12.0,0});
    }
    for(const auto& parcel:blueprint.parcels) {
        const auto& f=parcel.formation.footprint;
        const auto bounds=expanded_footprint_bounds(f,0);
        if(bounds.maximum_z>=rail_z-25 && bounds.minimum_z<=rail_z+25)
            protected_ground.push_back(f);
    }
    // Open-space footprints alone omit their attached driveway/walking aprons.
    // Preserve both forms before generating any railway-side ground ourselves.
    protected_ground.insert(protected_ground.end(),result.public_ground_footprints.begin(),
        result.public_ground_footprints.end());
    ground::Plan protected_polygons;
    for(const auto& polygon:result.public_ground_polygons)protected_polygons.reserve(polygon);
    const auto clear=[&](const building::ParcelFootprint& f) {
        if(std::abs(f.center_x-terrain::new200k_river_x(f.center_z))<50.0 ||
            terrain::new200k_height(f.center_x,f.center_z)<-.01 ||
            footprint_intersects_any_road_surface(blueprint.roads,f,.25))return false;
        for(const auto& occupied:protected_ground)if(footprints_overlap(f,occupied))return false;
        const auto bounds=expanded_footprint_bounds(f,0);
        const auto polygon=ground::corners(f);
        for(const auto& occupied:protected_polygons.public_surfaces) {
            if(occupied.maximum[0]<=bounds.minimum_x || occupied.minimum[0]>=bounds.maximum_x ||
                occupied.maximum[1]<=bounds.minimum_z || occupied.minimum[1]>=bounds.maximum_z)continue;
            if(ground::area(ground::intersect(polygon,occupied.polygon))>1.e-7)return false;
        }
        return true;
    };
    // These accepted pads/links must be cut out of gravel too, rather than
    // adding a second coplanar surface beneath their concrete.
    #include "engine/app/new200k_station_cycle_courts.inl"

    ground::Plan exclusions;
    const auto reserve=[&](ground::Polygon polygon) {
        if(polygon.size()<3)return;
        double min_z=1.e30,max_z=-1.e30;
        for(const auto point:polygon) {
            min_z=std::min(min_z,point[1]);max_z=std::max(max_z,point[1]);
        }
        if(max_z>=rail_z-22.5 && min_z<=rail_z+22.5)exclusions.reserve(std::move(polygon));
    };
    for(const auto& footprint:protected_ground)reserve(ground::corners(footprint));
    for(const auto& polygon:result.public_ground_polygons)reserve(polygon);
    for(const auto& segment:blueprint.roads.segments()) {
        const double half_width=road_corridor_half_width(segment.profile)+.035;
        visit_road_line_pieces(blueprint.roads,segment,[&](const auto a,const auto b) {
            if(std::max(a.y,b.y)+half_width<rail_z-22.5 ||
                std::min(a.y,b.y)-half_width>rail_z+22.5)return;
            const double length=std::hypot(b.x-a.x,b.y-a.y);
            if(length<1.e-8)return;
            reserve(ground::corners({(a.x+b.x)*.5,(a.y+b.y)*.5,length,
                half_width*2,std::atan2(b.y-a.y,b.x-a.x)}));
            // Round caps also protect junction corners and bends between
            // centreline chords. Circumscribed edges never cut into the road.
            constexpr unsigned sides=16;
            const double radius=half_width/std::cos(pi/sides);
            for(const auto endpoint:{a,b}) {
                ground::Polygon cap;
                for(unsigned i=0;i<sides;++i) {
                    const double angle=2*pi*i/sides;
                    cap.push_back({endpoint.x+std::cos(angle)*radius,
                        endpoint.y+std::sin(angle)*radius});
                }
                reserve(std::move(cap));
            }
        });
    }
    // The bank is a smooth boundary too. Short connected trapezoids preserve
    // the entire 50 m riparian strip without a sampled stair-step coastline.
    for(double z=rail_z-22.5;z<rail_z+22.5;z+=1.0) {
        const double next=std::min(z+1.0,rail_z+22.5);
        const double a=terrain::new200k_river_x(z),b=terrain::new200k_river_x(next);
        reserve({{a-50.01,z},{a+50.01,z},{b+50.01,next},{b-50.01,next}});
    }
    const auto subtract=[&](std::vector<ground::Polygon> pieces,
        const ground::ReservedSurface& obstacle) {
        std::vector<ground::Polygon> result_pieces;
        for(auto& piece:pieces) {
            double min_x=1.e30,min_z=1.e30,max_x=-1.e30,max_z=-1.e30;
            for(const auto p:piece) {
                min_x=std::min(min_x,p[0]);max_x=std::max(max_x,p[0]);
                min_z=std::min(min_z,p[1]);max_z=std::max(max_z,p[1]);
            }
            if(obstacle.maximum[0]<=min_x || obstacle.minimum[0]>=max_x ||
                obstacle.maximum[1]<=min_z || obstacle.minimum[1]>=max_z ||
                ground::area(ground::intersect(piece,obstacle.polygon))<1.e-7) {
                result_pieces.push_back(std::move(piece));continue;
            }
            // Peel off the outside of each convex obstacle edge. All emitted
            // pieces stay convex, non-overlapping, and ready for fan triangles.
            auto remainder=std::move(piece);
            for(std::size_t edge=0;edge<obstacle.polygon.size() && remainder.size()>=3;++edge) {
                const auto a=obstacle.polygon[edge],b=obstacle.polygon[(edge+1)%obstacle.polygon.size()];
                const ground::Point normal{b[1]-a[1],a[0]-b[0]};
                const double limit=ground::dot(a,normal);
                auto outside=ground::clip(remainder,{-normal[0],-normal[1]},-limit);
                if(outside.size()>=3 && ground::area(outside)>1.e-7)
                    result_pieces.push_back(std::move(outside));
                remainder=ground::clip(std::move(remainder),normal,limit);
            }
        }
        return result_pieces;
    };
    const auto material=[](std::uint32_t texture) {
        return graphics::parcel_life_ground_material_marker|texture;
    };
    for(double side:{-1.0,1.0})for(unsigned band=0;band<5;++band) {
        const double depth=band==0 ? 2.5 : 4.0;
        const double z=rail_z+side*(band==0 ? 5.25 : 8.5+(band-1)*depth);
        std::vector<ground::Polygon> pieces{ground::corners({638.0,z,1226.0,depth,0})};
        for(const auto& obstacle:exclusions.public_surfaces)pieces=subtract(std::move(pieces),obstacle);
        for(const auto& piece:pieces) {
            if(piece.size()<3 || ground::area(piece)<1.e-7)continue;
            const auto texture=band==0 ? graphics::parcel_life_ground_gravel_01_texture :
                graphics::parcel_life_ground_gravel_02_texture;
            if(!append_terrain_polygon(writer,piece,terrain,{.48F,.47F,.43F,1},.032,material(texture)))break;
            result.public_ground_polygons.push_back(piece);
            double start=1.e30,end=-1.e30;
            ground::Point centre{};
            for(const auto p:piece) {
                start=std::min(start,p[0]);end=std::max(end,p[0]);
                centre[0]+=p[0];centre[1]+=p[1];
            }
            centre[0]/=piece.size();centre[1]/=piece.size();
            const double width=end-start;
            const auto seed=mix(static_cast<std::uint64_t>(centre[0]*13+z*71));
            const auto overlay=[&](const building::ParcelFootprint& site,
                const std::array<float,4>& color,double offset,std::uint32_t texture_id=0U) {
                const auto clipped=ground::intersect(ground::corners(site),piece);
                if(clipped.size()>=3 && ground::area(clipped)>1.e-7)
                    append_terrain_polygon(writer,clipped,terrain,color,offset,texture_id);
            };
            if(band==0) {
                const double drain_z=z-side*(depth*.5-.22);
                overlay({(start+end)*.5,drain_z,width,.28,0},{.39F,.40F,.37F,1},.044,
                    material(graphics::parcel_life_ground_concrete_texture));
                for(double gx=std::ceil(start/8.0)*8.0;gx<end;gx+=8.0)
                    for(unsigned slot=0;slot<4;++slot)
                        overlay({gx+slot*.10,drain_z,.038,.21,0},{.14F,.16F,.15F,1},.048);
                const building::ParcelFootprint cabinet{centre[0],centre[1],.85,.65,0};
                const auto cabinet_corners=ground::corners(cabinet);
                if(width>8.0 && seed%3U==0 && std::all_of(cabinet_corners.begin(),cabinet_corners.end(),
                    [&](auto p){return ground::contains(piece,p);})) {
                    const double x=centre[0],cz=centre[1],y=landscape_height(terrain,x,cz)+.032;
                    writer.box(x,y,cz,.72,.11,.58,{.45F,.46F,.43F,1});
                    writer.box(x,y+.11,cz,.58,1.1,.44,{.58F,.60F,.56F,1});
                    writer.box(x,y+1.21,cz,.64,.06,.50,{.41F,.44F,.43F,1});
                    writer.box(x,y+.62,cz-.225,.045,.11,.025,{.19F,.22F,.20F,1});
                }
            }
            if(band==0 && width>4.0 && seed%4U!=0) {
                // Scrub follows the rail boundary. Isolated rectangular
                // overlays across every band read as green rugs on gravel.
                const double cx=start+width*.22,cz=z+side*(depth*.5-.25);
                const double half=std::min(width*.17,1.75);
                const ground::Polygon scrub{{cx-half,cz-.04},{cx-half*.55,cz-.20},
                    {cx+half*.60,cz-.15},{cx+half,cz+.02},{cx+half*.55,cz+.19},
                    {cx-half*.55,cz+.16}};
                const auto clipped=ground::intersect(scrub,piece);
                if(clipped.size()>=3 && ground::area(clipped)>1.e-7)
                    append_terrain_polygon(writer,clipped,terrain,{.38F,.41F,.29F,1},.038,
                        material(graphics::parcel_life_ground_weedy_soil_texture));
            }
        }
    }
}
