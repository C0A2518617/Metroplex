#pragma once
// Shared site primitives use metres in facility-local coordinates.
namespace batch_water_sites {
struct Site {
    RoadRenderMesh& mesh; double x,z,r,g; const FacilityMaterials& m; bool preview,valid; bool water_site;
    // 1: clean, 2: aeration, 3: settling circle, 4: flowing channel.
    Material water(unsigned kind=1) const {
        const Color color = kind==2 ? Color{.25F,.29F,.18F,1} :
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
    void basin(double a,double b,double w,double d,unsigned kind=1) const {
        box(a,b,w,d,.12,.25,concrete());
        const auto first=mesh.vertices.size();
        box(a,b,w-1.,d-1.,.72,.04,water(kind));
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
    s.box(0,0,199,149,.05,.1,s.weeds());
    s.box(0,57,195,8,.16,.12,s.pavement()); s.box(0,0,8,115,.16,.12,s.pavement());
    s.box(-63,-37,57,59,.16,.10,s.concrete());
    s.box(52,-53,94,32,.16,.10,s.concrete());
    // Four 50 x 12 sedimentation basins with travelling bridges and rails.
    for(int i=0;i<4;++i) { double z=-60+i*15.; s.basin(-63,z,50,12);
        s.travelling_bridge(-63,z,50,12);
    }
    // Eight 20 x 10 filter beds in two rows.
    for(int row=0;row<2;++row) for(int i=0;i<4;++i) s.basin(19+i*22.,-60+row*13.,20,10);
    s.building(48,20,30,15,10);
    s.building(52,-30,19,9,5);
    s.box(-55,23,50,30,.2,2.5,s.concrete()); s.box(-55,23,49,29,2.71,.15,s.m.soil_cap);
    s.basin(20,16,12,12); s.cylinder(78,25,2.5,.2,12,s.concrete());
    s.cylinder(78,25,4,12.2,4,s.concrete());
    for(int i=0;i<7;++i) s.tree(-90+i*29.,68,101U+i);
    s.fence(200,150,0);
}
}
