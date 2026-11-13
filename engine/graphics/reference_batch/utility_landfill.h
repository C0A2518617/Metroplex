#pragma once
namespace batch_landfill_site {
inline Material color(const batch_water_sites::Site& s, float r, float g, float b) {
    return make_material({r,g,b,1},.03F,.92F,0,0,s.preview,s.valid);
}
// All parts of a discarded item receive the same 3-axis transform. Build once
// at the origin, then bury its foot in the sampled heap; no axis-aligned stickers.
inline void place_item(const batch_water_sites::Site& s,std::size_t first,
    double x,double y,double z,double yaw,double pitch,double roll) {
    const double cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    const double cr=std::cos(roll),sr=std::sin(roll),c=std::cos(s.r),sn=std::sin(s.r);
    for(auto i=first;i<s.mesh.vertices.size();++i) {
        auto& v=s.mesh.vertices[i];
        const double dx=v.position[0]-s.x,dz=v.position[2]-s.z;
        const double lx=dx*c+dz*sn,ly=v.position[1]-s.g,lz=-dx*sn+dz*c;
        const double ax=lx*cr-ly*sr,ay=lx*sr+ly*cr;
        const double by=ay*cp-lz*sp,bz=ay*sp+lz*cp;
        const double tx=x+ax*cy-bz*sy,tz=z+ax*sy+bz*cy;
        v.position[0]=static_cast<float>(s.x+tx*c-tz*sn);
        v.position[1]=static_cast<float>(s.g+y+by);
        v.position[2]=static_cast<float>(s.z+tx*sn+tz*c);
    }
}
// Cylindrical tyres run across the vehicle rather than standing upright.
inline void wheel(const batch_water_sites::Site& s,double x,double z,double radius,double width) {
    constexpr double tau=6.283185307179586;
    for(int i=0;i<10;++i) {
        const double a=tau*i/10., b=tau*(i+1)/10., cy=s.g+.35+radius;
        const Point p0{x+radius*std::cos(a),cy+radius*std::sin(a),z-width*.5};
        const Point p1{x+radius*std::cos(b),cy+radius*std::sin(b),z-width*.5};
        const Point p2{p1[0],p1[1],z+width*.5}, p3{p0[0],p0[1],z+width*.5};
        append_quad(s.mesh,s.x,s.z,s.r,{p0,p1,p2,p3},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p1,p0,{x,cy,z-width*.5},{x,cy,z-width*.5}},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p3,p2,{x,cy,z+width*.5},{x,cy,z+width*.5}},s.m.steel,1,1);
    }
}
inline void build(const batch_water_sites::Site& s, unsigned fill_stage) {
    using batch_pump_sites::material;
    const auto concrete = material(s,1371,{.58F,.56F,.51F,1});
    const auto soil = material(s,1384,{.53F,.41F,.28F,1});
    const auto gravel = material(s,1386,{.57F,.55F,.48F,1});
    const auto waste = material(s,1391,{.97F,.92F,.80F,1});
    const auto net = color(s,.30F,.37F,.29F);
    const auto rust = color(s,.48F,.35F,.25F);
    auto cardboard = color(s,.49F,.39F,.25F);
    cardboard.texture_id = surface_cardboard;
    constexpr double half_width = 98.8;
    constexpr double half_depth = 78.8;
    constexpr int columns = 80;
    constexpr int rows = 64;

    // Both sides and the rear join the same low, compacted working surface.
    // Only the narrow entrance apron penetrates it. Depth increases at coarse
    // inventory milestones, which are also the mesh-cache revision.
    const auto height = [fill_stage](double x,double z) {
        const double perimeter = std::clamp(
            std::min(half_width-std::abs(x),half_depth-std::abs(z))/11.0,0.0,1.0);
        const double approach = std::clamp((z-24.0)/19.0,0.0,1.0) *
            std::clamp((19.0-std::abs(x-2.0))/12.0,0.0,1.0);
        const double grain = .53*std::sin(x*.19+z*.13) + .31*std::cos(z*.37-x*.22);
        const double lift = 2.35 + .31*fill_stage + .72*std::sin(z*.054) + grain;
        return .28 + perimeter*(1.0-approach)*lift;
    };
    const auto grid_point = [&](int col,int row) -> Point {
        const double x = half_width*(2.0*col/columns-1.0);
        const double z = half_depth*(2.0*row/rows-1.0);
        return {x,s.g+height(x,z),z};
    };
    // Material boundaries duplicate only their shared edge vertices. Metre-
    // based UVs keep the refuse at its authored scale across the whole lot.
    const auto material_index = [fill_stage](double x,double z) -> unsigned {
        return fill_stage==10 || (z>29 && std::abs(x-2.0)<(z>57 ? 14.5 : 10.5)) ? 1U : 0U;
    };
    constexpr auto missing = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::array<std::uint32_t,2>> grid((columns+1)*(rows+1),{missing,missing});
    const auto vertex = [&](int col,int row,unsigned mat) {
        auto& index = grid[row*(columns+1)+col][mat];
        if (index != missing) return index;
        const auto p = grid_point(col,row);
        const double scale = mat==1 ? 9.0 : 8.2;
        auto surface = mat==1 ? soil : waste;
        if (mat==0) {
            const float shade=static_cast<float>(.94+.045*std::sin(p[0]*.16+p[2]*.12)+
                .025*std::cos(p[2]*.28-p[0]*.07));
            for (int i=0; i<3; ++i) surface.color[i]*=shade;
        }
        index = static_cast<std::uint32_t>(s.mesh.vertices.size());
        append_vertex(s.mesh,s.x,s.z,s.r,p,surface,
            static_cast<float>((p[0]+.27*p[2])/scale),
            static_cast<float>((p[2]-.27*p[0])/scale));
        return index;
    };
    for (int row=0; row<rows; ++row) for (int col=0; col<columns; ++col) {
        const double x = half_width*(2.0*(col+.5)/columns-1.0);
        const double z = half_depth*(2.0*(row+.5)/rows-1.0);
        const unsigned mat = material_index(x,z);
        const auto a=vertex(col,row,mat), b=vertex(col,row+1,mat);
        const auto c=vertex(col+1,row+1,mat), d=vertex(col+1,row,mat);
        s.mesh.indices.insert(s.mesh.indices.end(),{a,b,c,a,c,d});
    }
    const auto wall = [&](double x,double z,double width,double depth) {
        s.box(x,z,width,depth,.12,2.35,concrete);
        s.box(x,z,width+.12,depth+.12,2.47,.14,s.m.steel);
    };
    wall(0,-79.2,198.6,.8);
    for (double x : {-99.2,99.2}) wall(x,0,.8,159.2);
    wall(-56.5,79.2,85.4,.8);
    wall(57.5,79.2,83.4,.8);
    for (double z : {-79.2,79.2}) {
        for (int i=-16; i<=16; ++i) {
            const double x = i*6.0;
            if (z>0 && x>-14 && x<16) continue;
            s.box(x,z,.14,.14,2.51,1.9,net);
        }
    }
    for (double x : {-99.2,99.2}) {
        for (int i=-13; i<=13; ++i) s.box(x,i*6.0,.14,.14,2.51,1.9,net);
        s.box(x,0,.06,157.0,4.36,.06,net);
    }
    s.box(0,-79.2,198.0,.06,4.36,.06,net);

    // Gate, weighbridge, cabin and wheel wash share the one service entrance.
    s.box(1,76.5,27.5,6.5,.29,.08,gravel);
    s.box(-2,67,4.0,12,.29,.10,s.deck());
    for (double x : {-4.05,.05}) s.box(x,67,.16,12,.40,.10,s.m.warning);
    s.box(9.0,72.4,5.1,6.6,.38,3.0,concrete);
    s.box(9.0,72.4,5.55,6.95,3.38,.20,s.m.roof);
    s.box(6.41,72.7,.12,2.6,1.46,1.08,s.m.window);
    s.box(9.2,75.73,1.0,.12,.39,2.0,s.m.steel);
    s.box(4.9,77,.18,2.6,.41,.14,s.m.warning);
    s.box(4.9,75.7,.18,.18,.39,1.15,s.m.safety_red);
    for (int i=0; i<5; ++i) s.box(-7.5,73+i*.7,1.8,.16,.39,.04,s.m.white);

    if (fill_stage<10) {
        for (int i=0; i<40; ++i) {
            const double x = -90.0 + std::fmod(i*37.43+12.0,180.0);
            const double z = -70.0 + std::fmod(i*25.81+9.0,143.0);
            if (z>27 && std::abs(x-2.0)<21.0) continue;
            const double y = height(x,z)-.06;
            const double angle = i*2.3999632297;
            if (i%4==0) {
                s.cylinder(x,z,.32,y,.16,s.m.steel,10);
                s.cylinder(x,z,.15,y+.155,.012,waste,8);
            } else {
                append_box(s.mesh,s.x,s.z,s.r,x,z,.48+(i%3)*.19,.52,s.g+y,
                    .15+(i%3)*.065,i%3==0 ? rust : cardboard,angle);
            }
        }
    }
    for (double dx : {-1.1,1.1}) {
        for (int i=0; i<11; ++i) {
            const double z = 42.0 + i*2.2;
            const double x = -2.0 + dx + .9*std::sin(z*.076);
            s.box(x,z,.25,2.22,height(x,z)+.006,.017,soil);
        }
    }
    if (fill_stage<10) {
        const double machine_y = height(2.5,46.0);
        s.box(2.5,46,3.1,5.4,machine_y,.90,s.m.steel);
        s.box(2.5,46,2.4,3.4,machine_y+.84,1.1,s.m.warning);
        s.box(2.5,46.1,1.54,1.62,machine_y+1.94,1.55,s.m.warning);
        s.box(2.5,45.24,1.37,.08,machine_y+2.18,1.04,s.m.window);
        s.box(2.5,43.02,3.55,.38,machine_y+.28,.98,s.m.warning);
    }
}
}
