#pragma once
namespace batch_utility_landfill {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::Landfill || first>=end || end>mesh.vertices.size())return;
    const double c=std::cos(rotation),s=std::sin(rotation);
    const auto local=[&](const RoadRenderVertex& v){
        const double dx=v.position[0]-x,dz=v.position[2]-z;
        return std::array<double,3>{dx*c+dz*s,v.position[1]-ground,-dx*s+dz*c};
    };
    const auto mineral=make_material({.74F,.72F,.65F,1},.03F,.92F,0,texture_concrete,preview,valid);
    // Authored landfill administration body: local (14,1.95,13), 6 x 3.1 x 5.
    // Keep all source material/night/preview flags; only ordinary concrete RGB changes.
    for(auto i=first;i<end;++i){
        auto& v=mesh.vertices[i];const auto p=local(v);
        if(v.road_flags!=m.concrete.flags || p[0]<10.99 || p[0]>17.01 ||
            p[2]<10.39 || p[2]>15.61 || p[1]<.399 || p[1]>3.501)continue;
        for(unsigned channel=0;channel<3;++channel)v.color[channel]=mineral.color[channel];
    }
    // Reference closed cells expose dry soil between sparse growth, rather than a continuous green carpet.
    // Select complete horizontal triangles of the authored final cap tiers only.
    // The right active cap, stepped sides, wells, haul road and pond remain untouched.
    const auto closed=make_material({.70F,.64F,.51F,1},.01F,.98F,0,texture_ground_earth,preview,valid);
    constexpr std::uint32_t texture_bits=0x7f000000U;
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
        const auto a=mesh.indices[t],b=mesh.indices[t+1],d=mesh.indices[t+2];
        if(a<first || b<first || d<first || a>=end || b>=end || d>=end)continue;
        const auto pa=local(mesh.vertices[a]),pb=local(mesh.vertices[b]),pd=local(mesh.vertices[d]);
        if(std::abs(pa[1]-pb[1])>.002 || std::abs(pa[1]-pd[1])>.002)continue;
        const auto owns=[](const std::array<double,3>& p){
            return (std::abs(p[1]-4.41)<.006 && p[0]>=-17.31 && p[0]<=-4.69 && p[2]>=-11.91 && p[2]<=-2.09) ||
                (std::abs(p[1]-2.81)<.006 && p[0]>=-16.31 && p[0]<=-3.69 && p[2]>=7.09 && p[2]<=12.91);
        };
        if(!owns(pa) || !owns(pb) || !owns(pd))continue;
        for(auto index:{a,b,d}){
            auto& v=mesh.vertices[index];
            v.road_flags=(v.road_flags&~texture_bits)|(closed.flags&texture_bits);
            for(unsigned channel=0;channel<3;++channel)v.color[channel]=closed.color[channel];
        }
    }
    // Seven wall-backed shallow joints: 28 vertices/42 indices, at most 20% body budget.
    if((end-first)/5U<28U)return;
    const auto joint=make_material({.60F,.59F,.54F,1},.02F,.9F,0,0,preview,valid);
    const double lo=ground+.44,hi=ground+3.47;
    for(double zz:{11.35,13.0,14.65}){
        const double a=zz-.009,b=zz+.009;
        append_quad(mesh,x,z,rotation,std::array<Point,4>{{
            {10.987,lo,a},{10.987,lo,b},{10.987,hi,b},{10.987,hi,a}}},joint,1,1);
    }
    for(double yy:{1.46,2.48}){
        const double a=ground+yy-.009,b=ground+yy+.009;
        append_quad(mesh,x,z,rotation,std::array<Point,4>{{
            {10.985,a,10.53},{10.985,a,15.47},{10.985,b,15.47},{10.985,b,10.53}}},joint,1,1);
    }
    for(double xx:{11.15,16.85}){
        const double a=xx-.009,b=xx+.009;
        append_quad(mesh,x,z,rotation,std::array<Point,4>{{
            {a,lo,10.387},{a,hi,10.387},{b,hi,10.387},{b,lo,10.387}}},joint,1,1);
    }
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    // Only the new ground-cover group is budget-gated. Keep all old wall joints.
    // Six groups x32v plus the preserved28v joints =220v maximum.
    if((end-first)/5U<220U)return;
    unsigned group=0;
    const auto patch=[&](double xx,double zz,double yy,double w,double d){
        // Four nonrectangular mound quads share an irregular eight-point perimeter.
        // Four narrow leaning leaves break the silhouette without alpha cards or new textures.
        constexpr double pi=3.14159265358979323846;
        constexpr std::array<double,8> radii{{.82,1.,.78,.94,.83,.97,.76,.89}};
        const double phase=.37*double(group++);
        const auto ring=[&](unsigned n)->Point{
            const unsigned i=n%8U;const double a=phase+pi*double(i)/4.;
            return {xx+w*radii[i]*std::cos(a),ground+yy+.012+.007*double(i%3U),zz+d*radii[i]*std::sin(a)};
        };
        const Point center{xx,ground+yy+.105,zz};
        for(unsigned sector=0;sector<4U;++sector){
            const auto tint=make_material({.57F+.025F*float(sector%2U),.56F+.02F*float((sector+1U)%2U),.39F,1.F},.01F,.98F,0.F,texture_ground_weedy,preview,valid);
            append_top({center,ring(2U*sector),ring(2U*sector+1U),ring(2U*sector+2U)},tint,1,1);
        }
        const auto leaf=make_material({.62F,.63F,.43F,1.F},.01F,.97F,0.F,texture_ground_weedy,preview,valid);
        for(unsigned n=0;n<4U;++n){
            const double a=phase+pi*double(n)*.5,ca=std::cos(a),sa=std::sin(a);
            const double reach=std::min(w,d)*(.62+.06*double(n%2U)),width=.055+.012*double(n%2U);
            const auto q=[&](double along,double tangent,double height)->Point{
                return {xx+along*ca-tangent*sa,ground+yy+height,zz+along*sa+tangent*ca};
            };
            append_top({q(.05*reach,-width,.026),q(.75*reach,-.22*width,.18+.015*double(n)),
                q(.95*reach,.15*width,.225+.008*double(n)),q(.03*reach,width,.029)},leaf,1,1);
        }
    };
    patch(-15.2,-9.4,4.424,.65,.85);patch(-8.0,-4.2,4.424,.85,.55);patch(-12.2,-6.0,4.424,.65,.6);
    patch(-14.3,9.1,2.824,.65,.65);patch(-6.0,11.2,2.824,.7,.45);patch(-10.0,10.3,2.824,.75,.55);
}
}
