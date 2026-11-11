#pragma once
// Shared site primitives use metres in facility-local coordinates.
namespace batch_water_sites {
struct Site {
    RoadRenderMesh& mesh; double x,z,r,g; const FacilityMaterials& m; bool preview,valid;
    Material water() const { return make_material({.243F,.431F,.471F,1},.25F,.35F,0,0,preview,valid); }
    Material concrete() const { return make_material({.725F,.733F,.725F,1},.03F,.9F,0,0,preview,valid); }
    void box(double a,double b,double w,double d,double y,double h,const Material& mat) const {
        append_box(mesh,x,z,r,a,b,w,d,g+y,h,mat);
    }
    void cylinder(double a,double b,double radius,double y,double h,const Material& mat,unsigned n=16) const {
        append_cylinder(mesh,x,z,r,a,b,radius,g+y,h,n,mat);
    }
    void basin(double a,double b,double w,double d) const {
        box(a,b,w,d,.12,.85,concrete());
        box(a,b,w-1.0,d-1.0,.98,.04,water());
    }
    void building(double a,double b,double w,double d,double h) const {
        box(a,b,w,d,.2,h,m.body); box(a,b,w+.3,d+.3,h+.2,.3,concrete());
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
    s.box(0,0,199,149,.05,.1,s.m.soil_cap);
    s.box(0,57,195,8,.16,.12,s.m.asphalt); s.box(0,0,8,115,.16,.12,s.m.asphalt);
    // Four 50 x 12 sedimentation basins, each with a transverse travelling bridge.
    for(int i=0;i<4;++i) { double z=-60+i*15.; s.basin(-63,z,50,12);
        s.box(-63,z,2,12,1.1,.35,s.m.steel);
    }
    // Eight 20 x 10 filter beds in two rows.
    for(int row=0;row<2;++row) for(int i=0;i<4;++i) s.basin(19+i*22.,-60+row*13.,20,10);
    s.building(48,20,30,15,10);
    s.box(-55,23,50,30,.2,2.5,s.concrete()); s.box(-55,23,49,29,2.71,.15,s.m.soil_cap);
    s.basin(20,16,12,12); s.cylinder(78,25,2.5,.2,12,s.concrete());
    s.cylinder(78,25,4,12.2,4,s.concrete());
    for(int i=0;i<7;++i) s.tree(-90+i*29.,68,101U+i);
    s.fence(200,150,0);
}
}
