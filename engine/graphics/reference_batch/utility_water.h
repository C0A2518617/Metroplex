#pragma once
// Shared site primitives use metres in facility-local coordinates.
namespace batch_water_sites {
struct Site {
    RoadRenderMesh& mesh; double x,z,r,g; const FacilityMaterials& m; bool preview,valid; bool water_site;
    bool compact_sewage = false;
    // 1: clean, 2: aeration, 3: settling circle, 4: flowing channel.
    Material water(unsigned kind=1) const {
        const Color color = compact_sewage && kind==2 ? Color{.12F,.16F,.14F,1} :
            compact_sewage && kind==3 ? Color{.055F,.12F,.18F,1} :
            kind==2 ? Color{.25F,.29F,.18F,1} :
            kind==3 ? Color{.30F,.36F,.30F,1} :
            kind==4 ? Color{.27F,.34F,.26F,1} : Color{.15F,.37F,.39F,1};
        return make_material(color,.25F,.35F,0,0,preview,valid);
    }
    void mark_water(std::size_t first, double a, double b, double w, double d, unsigned kind) const {
        if (preview || !valid) return;
        const double c=std::cos(r), sn=std::sin(r);
        for (auto i=first; i<mesh.vertices.size(); ++i) {
            auto& v=mesh.vertices[i];
            const double dx=v.position[0]-x, dz=v.position[2]-z;
            v.road_coordinates[0]=static_cast<float>((dx*c+dz*sn-a)/(w*.5));
            v.road_coordinates[1]=static_cast<float>((-dx*sn+dz*c-b)/(d*.5));
            v.asset_material=0x00070000U | kind;
            // The channel shader advects along its first coordinate.
            if (kind==4U && d>w) std::swap(v.road_coordinates[0],v.road_coordinates[1]);
        }
    }
    void round_water(double a,double b,double radius,double y,unsigned kind) const {
        const auto first=mesh.vertices.size();
        cylinder(a,b,radius,y,.04,water(kind),24);
        mark_water(first,a,b,radius*2,radius*2,kind);
    }
    Material concrete() const { return make_material({.725F,.733F,.725F,1},.03F,.9F,0,water_site ? 1371U : 0U,preview,valid); }
    Material basin_edge() const { if (!water_site) return concrete(); return make_material({1,1,1,1},.03F,.9F,0,water_site ? 1388U : 0U,preview,valid); }
    Material dark_concrete() const { return make_material({1,1,1,1},.03F,.9F,0,water_site ? 1373U : 0U,preview,valid); }
    Material deck() const { if (!water_site) return concrete(); return make_material({1,1,1,1},.1F,.75F,0,water_site ? 1389U : 0U,preview,valid); }
    Material weeds() const { return make_material({.85F,.9F,.8F,1},.01F,.98F,0,water_site ? 1385U : 0U,preview,valid); }
    void box(double a,double b,double w,double d,double y,double h,const Material& mat) const {
        append_box(mesh,x,z,r,a,b,w,d,g+y,h,mat);
    }
    void cylinder(double a,double b,double radius,double y,double h,const Material& mat,unsigned n=16) const {
        append_cylinder(mesh,x,z,r,a,b,radius,g+y,h,n,mat);
    }
    Material pavement() const { return make_material({.39F,.40F,.41F,1},.01F,.95F,0,water_site ? 1374U : 0U,preview,valid); }
    void basin(double a,double b,double w,double d,unsigned kind=1,
        std::optional<Color> tint = std::nullopt) const {
        box(a,b,w,d,.12,.25,concrete());
        const auto first=mesh.vertices.size();
        auto surface=water(kind);
        if (tint) surface.color=preview_color(*tint,preview,valid);
        box(a,b,w-1.,d-1.,.72,.04,surface);
        mark_water(first,a,b,w-1.,d-1.,kind);
        for (double side : {-1.,1.}) {
            box(a,b+side*(d-.5)/2,w,.5,.12,1.2,basin_edge());
            box(a+side*(w-.5)/2,b,.5,d-1.,.12,1.2,basin_edge());
        }
    }
    void bridge(double a,double b,double span) const {
        box(a,b,2.2,span,1.33,.3,deck());
        for(double side : {-1.,1.}) {
            box(a+side*.95,b,.12,span,2.45,.12,m.steel);
            for(double offset=-span/2+1;offset<span/2;offset+=3.)
                box(a+side*.95,b+offset,.12,.12,1.6,.9,m.steel);
        }
    }
    void travelling_bridge(double a,double b,double w,double d) const {
        for(double side : {-1.,1.}) {
            box(a,b+side*(d/2+.4),w,.25,1.34,.18,m.steel);
            box(a,b+side*(d/2-.5),.3,.3,1.35,2.3,m.steel);
        }
        box(a,b,.5,d,3.5,.45,m.steel);
        bridge(a,b,d);
    }
    void building(double a,double b,double w,double d,double h) const {
        box(a,b,w,d,.2,h,water_site ? concrete() : m.body); box(a,b,w+.3,d+.3,h+.2,.3,concrete());
        for(double y=3.;y<h-1.;y+=3.5) box(a,b-d*.5-.04,w-3,.1,y,1.2,m.window);
    }
    void fence(double w,double d,double gate) const { append_perimeter(mesh,x,z,r,w-.5,d-.5,g,m.steel,gate,8); }
    void tree(double a,double b,unsigned seed) const {
        const double c=std::cos(r),s=std::sin(r);
        append_broadleaf_tree(mesh,x+a*c-b*s,g+.15,z+a*s+b*c,5,2,seed,0U,
            preview_color({.16F,.30F,.11F,1},preview,valid),preview_color({.30F,.47F,.18F,1},preview,valid));
    }
};
inline void build(const Site& s) {
    const auto painted = [&](Color color) {
        return make_material(color,.12F,.65F,0,0,s.preview,s.valid);
    };
    const auto blue = painted({.20F,.43F,.54F,1});
    const auto roof = painted({.30F,.46F,.48F,1});
    const auto white = painted({.84F,.86F,.79F,1});
    const auto sand = painted({.49F,.43F,.31F,1});
    const auto walkway = s.deck();
    s.box(0,0,199,149,.05,.1,s.weeds());
    s.box(0,46.5,10,57,.15,.10,s.pavement());
    s.box(0,31,188,9,.15,.10,s.pavement());
    s.box(-96,-13,5,86,.15,.10,s.pavement());
    s.box(95,-11,5,86,.15,.10,s.pavement());
    s.box(-46,-30,91,78,.15,.085,s.concrete());
    s.box(48,-45,91,47,.15,.085,s.concrete());

    // Raw water and flocculation feed four parallel sedimentation lanes.
    s.basin(-84,-30,10,62,4,Color{.22F,.27F,.21F,1});
    for (int i=0; i<4; ++i) {
        const double z=-56.+17.*i;
        s.basin(-70,z,12,11,4,Color{.26F,.32F,.21F,1});
        s.basin(-37,z,48,12,1,Color{.23F,.34F,.29F,1});
        s.travelling_bridge(-37,z,48,12);
        for (const double dz : {-3.,0.,3.})
            s.box(-62.2,z+dz,4.2,.55,1.30,.24,blue);
        for (const double dx : {-3.,0.,3.})
            s.box(-70+dx,z,.17,10,1.09,.24,walkway);
        s.box(-10,z,5.5,2.8,1.31,.2,walkway);
    }
    s.basin(-8,-30,5,62,4,Color{.14F,.27F,.26F,1});
    s.box(0,-15,8,83,.235,.08,s.pavement());
    for (const double z : {-53.,-23.}) s.box(-6,z,12,2.2,1.33,.22,walkway);

    // Beds have clear water and a pale media apron. The collector feeds a covered reservoir.
    for (int row=0; row<2; ++row) for (int i=0; i<4; ++i) {
        const double x=17.+20.*i, z=-56.+16.*row;
        s.basin(x,z,16,12,1,Color{.10F,.31F,.36F,1});
        s.box(x,z+5.0,14.8,1.1,1.15,.21,sand);
        s.box(x,z-5.2,15.8,1.5,1.33,.15,walkway);
        for (const double dx : {-6.,6.}) s.box(x+dx,z-5.2,.8,.8,1.48,.22,blue);
    }
    s.basin(46,-25,75,4,4,Color{.12F,.31F,.34F,1});
    s.box(47,-5,68,30,.16,2.8,s.concrete());
    s.box(47,-5,67.2,29.2,2.96,.15,s.m.soil_cap);
    for (const double x : {24.,46.,68.}) {
        s.box(x,-5,1.55,1.3,3.11,.25,s.concrete());
        s.cylinder(x,-5,.33,3.36,.53,blue,12);
        s.cylinder(x,-5,.45,3.89,.09,white,12);
        s.box(x,-20.3,2.2,.38,.15,2.82,s.concrete());
    }
    s.box(47,7,66,1.45,3.12,.07,walkway);

    // Chemical deliveries stay beside the process yard. The office opens to the public forecourt.
    s.box(-48,10.5,77,31,.15,.08,s.concrete());
    s.building(-56,15,25,11,6.4);
    s.box(-56,15,24.7,10.7,6.9,.11,roof);
    for (const double x : {-64.,-57.,-50.}) {
        s.box(x,20.56,4,.10,.23,3.7,s.m.steel);
        for (int slat=0; slat<4; ++slat) s.box(x,20.62,3.9,.03,.84+slat*.6,.045,white);
    }
    for (const double x : {-31.,-22.}) {
        s.cylinder(x,13,2.75,.24,4.7,s.concrete(),24);
        s.cylinder(x,13,2.83,4.94,.16,blue,24);
        s.box(x,18.1,.34,5,.44,.34,blue);
        s.box(x,17.6,.86,.82,.23,.21,s.concrete());
    }
    s.building(44,48,38,14,8.1);
    s.box(44,48,37.7,13.7,8.6,.11,roof);
    for (const double x : {29.,36.,43.,50.,57.})
        s.box(x,55.12,4.85,.10,4.34,1.6,s.m.window);
    s.box(37,55.12,6.25,.11,.25,2.85,s.m.window);
    s.box(37,56.8,8.6,3.6,3.13,.31,roof);
    for (const double x : {33.2,40.8}) s.box(x,58.25,.28,.28,.24,2.95,s.m.steel);
    s.box(23,60,41,6,.16,.11,s.concrete());
    s.box(37,62,4.8,8,.28,.06,s.concrete());
    s.box(15,67.1,29,2.5,.17,.11,s.concrete());
    s.box(31,65.6,3.0,4.7,.17,.11,s.concrete());
    for (int slot=0; slot<=6; ++slot) s.box(56+3.8*slot,63,.09,5.4,.17,.018,white);
    for (const double x : {-88.,-64.,-39.,-15.,14.,86.})
        s.tree(x,69,static_cast<unsigned>(110+x));
    s.fence(200,150,11);
}
}
