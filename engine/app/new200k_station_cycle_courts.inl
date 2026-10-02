// Small station bicycle courts occupy the residual railway-side ground, each
// with an actual walking connection to the existing station plaza or landing.
// Their envelopes join at their edges; no fake developable parcels are added.
{
    unsigned cycle_court_count=0;
    const auto dry_court=[&](const building::ParcelFootprint& site) {
        if(!clear(site))return false;
        for(double dx:{-site.width*.5,site.width*.5})
            for(double dz:{-site.depth*.5,site.depth*.5}) {
                const double x=site.center_x+dx,z=site.center_z+dz;
                if(std::abs(x-terrain::new200k_river_x(z))<50.0 ||
                    terrain::new200k_height(x,z)<-.01)return false;
            }
        return true;
    };
    for(double station_x:{640.0,230.4,1049.6}) {
        const auto station_layout=graphics::central_station_spatial_layout(station_x,rail_z,0,1,1);
        unsigned station_courts=0;
        const unsigned station_limit=station_x==640.0 ? 4U:2U;
        for(double station_side:{1.0,-1.0})for(double approach_side:{-1.0,1.0}) {
            if(station_courts>=station_limit || cycle_court_count>=8U)continue;
            const auto& entrance=station_side>0 ? station_layout.street_plaza :
                station_layout.opposite_landing;
            bool placed=false;
            // Short fallback searches accommodate both the default fixture and
            // seeded lots without forcing a court through a house or a road.
            for(double offset:{23.0,19.0,27.0,31.0})for(double setback:{0.0,1.0,-1.0}) {
                if(placed)continue;
                const double x=station_x+approach_side*offset;
                const double z=rail_z+(station_side>0 ? 17.0+setback : -10.5-setback);
                const building::ParcelFootprint court{x,z,7.0,4.6,0};
                const double aisle_z=z-station_side*1.45;
                constexpr double walk_depth=1.5;
                if(aisle_z-walk_depth*.5<entrance.center_z-entrance.depth*.5 ||
                    aisle_z+walk_depth*.5>entrance.center_z+entrance.depth*.5)continue;
                const double station_edge=entrance.center_x+approach_side*entrance.width*.5;
                const double court_edge=x-approach_side*court.width*.5;
                const building::ParcelFootprint walk{(station_edge+court_edge)*.5,
                    aisle_z,std::abs(court_edge-station_edge),walk_depth,0};
                if(walk.width<.5 || !dry_court(court) || !dry_court(walk))continue;

                const double ground=landscape_height(terrain,x,z);
                graphics::RoadRenderMesh cycles;
                // Medium retains all six bicycles and the shelter while using
                // eight-segment wheels for this always-resident station batch.
                graphics::append_station_cycle_pocket(cycles,x,z+station_side*.65,
                    ground,station_side>0 ? 0.0:pi,graphics::CorridorRenderLod::Medium);
                if(cycles.vertices.empty() || !writer.can_add(cycles.vertices.size()+8U,
                        cycles.indices.size()+12U))continue;
                constexpr auto material=graphics::parcel_life_ground_material_marker|
                    graphics::parcel_life_ground_concrete_texture;
                writer.quad(court.center_x,ground+.055,court.center_z,court.width,court.depth,
                    {.43F,.44F,.41F,1},material);
                writer.quad(walk.center_x,landscape_height(terrain,walk.center_x,walk.center_z)+.055,
                    walk.center_z,walk.width,walk.depth,{.49F,.48F,.44F,1},material);
                const auto base=static_cast<std::uint32_t>(writer.mesh.vertices.size());
                writer.mesh.vertices.insert(writer.mesh.vertices.end(),cycles.vertices.begin(),cycles.vertices.end());
                writer.mesh.structural_values.insert(writer.mesh.structural_values.end(),
                    cycles.structural_values.begin(),cycles.structural_values.end());
                for(const auto index:cycles.indices)writer.mesh.indices.push_back(base+index);
                // Preserve the cycle marker and reserve both the pad and its
                // connector against later property paving or another court.
                result.public_ground_footprints.insert(result.public_ground_footprints.end(),{court,walk});
                protected_ground.insert(protected_ground.end(),{court,walk});
                ++cycle_court_count;++station_courts;placed=true;
            }
        }
    }
}
