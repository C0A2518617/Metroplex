#pragma once
namespace batch_rail_central {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    const rail::RailStation& station,double heading,double elevation,CorridorRenderLod lod) {
    if(station.layout!=rail::RailStationLayout::CentralTenCar ||
        station.elevation_mode!=rail::RailElevationMode::Surface ||
        station.document_revision.bound() || first>=end || end>mesh.vertices.size())return;
    const auto layout=rail::rail_station_site_layout(station,heading);
    const double c=std::cos(heading),s=std::sin(heading);
    const double half_length=layout.hall.width*.5,half_depth=layout.hall.depth*.5;
    for(auto i=first;i<end;++i){
        auto& v=mesh.vertices[i];
        if(i>=mesh.structural_values.size() || mesh.structural_values[i]!=rail_station_visual_code ||
            v.road_profile!=0U || (v.road_flags&0x80000000U)!=0U ||
            (v.asset_material&(rail_station_sign_structure_marker|rail_name_text_marker))!=0U)continue;
        const auto surface=(v.road_flags>>road_render_surface_shift)&255U;
        if(surface!=rail_station_concrete_surface)continue;
        const double dx=v.position[0]-layout.hall.center_x,dz=v.position[2]-layout.hall.center_z;
        const double u=dx*c+dz*s,n=-dx*s+dz*c,h=v.position[1]-elevation;
        if(std::abs(u)>half_length+.02 || std::abs(n)>half_depth+.02 || h<2.4 || h>7.95)continue;
        // Only exact ordinary hall mineral tint: do not reinterpret UV/lighting RGB payloads.
        // Keep alpha, flags, text, glazing, paid thresholds, all coordinates and indices verbatim.
        if(std::abs(v.color[0]-.72F)>.001F || std::abs(v.color[1]-.68F)>.001F ||
            std::abs(v.color[2]-.58F)>.001F)continue;
        // Warmer mineral plaster follows the reference hall rather than cool concrete.
        v.color[0]=.79F;v.color[1]=.75F;v.color[2]=.66F;
    }
    // No append: the dominant tiled roof/over-track bridge mismatch is OUTSIDE this hook.
    // Material-only work is identical at Near/Medium/Far, without added detail or route changes.
    (void)lod;
}
}
