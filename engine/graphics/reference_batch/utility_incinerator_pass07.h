#pragma once
namespace batch_utility_incinerator_pass07 {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::WasteIncinerator||first>=end||end>mesh.vertices.size())return;
    // Exact corners of the single original Steel canopy part, not every steel
    // vertex in its bounding volume (18 other vertices occur inside that box).
    constexpr std::uint32_t old_flags=0x80008f57U;
    constexpr std::uint32_t new_flags=0x8000db0dU;
    const double c=std::cos(rotation),s=std::sin(rotation);
    const auto close=[](double a,double b){return std::abs(a-b)<.001;};
    for(std::size_t i=first;i<end;++i){
        auto& v=mesh.vertices[i];
        if(v.road_flags!=old_flags)continue;
        const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double lx=dx*c+dz*s,lz=-dx*s+dz*c,ly=v.position[1]-ground;
        if(!(close(lx,-17.)||close(lx,3.))||!(close(lz,-11.)||close(lz,-7.))||
            !(close(ly,6.375)||close(ly,6.625)))continue;
        std::array<float,4> color{.22F,.28F,.31F,1.F};
        if(!valid){color[0]=.92F;color[1]*=.22F;color[2]*=.22F;}
        if(preview)color[3]=valid?.48F:.58F;
        std::copy(color.begin(),color.end(),v.color);
        v.road_flags=new_flags; // Same nonemissive untextured matte blue as owned piers.
    }
}
}
