#pragma once
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/parcel_ground_plan.h"

namespace metroplex::graphics::townhouse_household {
using P=std::array<double,3>;
using C=std::array<float,4>;
constexpr C metal{.34F,.37F,.36F,1}, dark{.065F,.075F,.075F,1}, silver{.61F,.64F,.62F,1},
    green{.23F,.34F,.29F,1}, cream{.70F,.71F,.63F,1}, clay{.43F,.28F,.20F,1};
constexpr double tau=6.283185307179586;
inline P add(P a,P b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
inline P mul(P a,double s){return {a[0]*s,a[1]*s,a[2]*s};}
inline P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline P unit(P a){return mul(a,1/std::max(1e-9,std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2])));}
// Shared vertices; ordinary authored flags, no new textures/materials/draw pass.
struct Builder {
    RoadRenderMesh& mesh;const building::ParcelFootprint& f;double ground=0;P origin{};
    std::size_t parts=0;bool near=true;
    void vertex(P p,C color) {
        p=add(p,origin);const double c=std::cos(f.rotation),s=std::sin(f.rotation);
        RoadRenderVertex v{};v.position[0]=static_cast<float>(f.center_x+p[0]*c-p[2]*s);
        v.position[1]=static_cast<float>(ground+p[1]);v.position[2]=static_cast<float>(f.center_z+p[0]*s+p[2]*c);
        std::copy(color.begin(),color.end(),v.color);v.road_flags=0x8000df05U;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(0);
    }
    void tri(unsigned a,unsigned b,unsigned c){mesh.indices.insert(mesh.indices.end(),{a,b,c});}
    void box(P p,P d,C color) {
        ++parts;const auto b=static_cast<unsigned>(mesh.vertices.size());
        for(unsigned y=0;y<2;++y)for(unsigned k=0;k<4;++k)
            vertex({p[0]+((k==0||k==3)?-.5:.5)*d[0],p[1]+(y? .5:-.5)*d[1],p[2]+(k<2?-.5:.5)*d[2]},color);
        constexpr unsigned faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
        for(auto i:faces)mesh.indices.push_back(b+i);
    }
    void tube(P a,P b,double r,C color,unsigned n=6) {
        ++parts;auto axis=unit(add(b,mul(a,-1)));auto u=unit(cross(axis,std::abs(axis[1])<.9?P{0,1,0}:P{1,0,0}));auto v=cross(axis,u);
        const auto base=static_cast<unsigned>(mesh.vertices.size());
        for(auto p:{a,b})for(unsigned i=0;i<n;++i)vertex(add(p,add(mul(u,r*std::cos(tau*i/n)),mul(v,r*std::sin(tau*i/n)))),color);
        vertex(a,color);vertex(b,color);
        for(unsigned i=0;i<n;++i){const auto j=(i+1)%n;tri(base+i,base+j,base+n+j);tri(base+i,base+n+j,base+n+i);tri(base+2*n,base+j,base+i);tri(base+2*n+1,base+n+i,base+n+j);}
    }
    // A true open ring, also used for rims, hose turns and handles.
    void ring(P center,P u,P v,double radius,double section,C color,unsigned n=20,double from=0,double arc=tau) {
        ++parts;const auto b=static_cast<unsigned>(mesh.vertices.size());const auto normal=unit(cross(u,v));const unsigned m=near?6:4;
        for(unsigned i=0;i<=n;++i){const double a=from+arc*i/n;auto radial=add(mul(u,std::cos(a)),mul(v,std::sin(a)));
            for(unsigned j=0;j<m;++j)vertex(add(center,add(mul(radial,radius+section*std::cos(tau*j/m)),mul(normal,section*std::sin(tau*j/m)))),color);}
        for(unsigned i=0;i<n;++i)for(unsigned j=0;j<m;++j){const auto a=b+i*m+j,c=b+i*m+(j+1)%m;tri(a,c+m,c);tri(a,a+m,c+m);}
    }
    void panel(std::span<const P> points,C color) {
        // Thin closed cloth/leaf surfaces avoid coincident opposite triangles
        // and their self-shadow artifacts in both native and CPU renderers.
        ++parts;const auto b=static_cast<unsigned>(mesh.vertices.size()),n=static_cast<unsigned>(points.size());
        const auto normal=unit(cross(add(points[1],mul(points[0],-1)),add(points[2],mul(points[0],-1))));
        for(double sign:{1.,-1.})for(auto p:points)vertex(add(p,mul(normal,sign*.001)),color);
        for(unsigned i=1;i+1<n;++i){tri(b,b+i,b+i+1);tri(b+n,b+n+i+1,b+n+i);}
        for(unsigned i=0;i<n;++i){auto j=(i+1)%n;tri(b+i,b+n+i,b+n+j);tri(b+i,b+n+j,b+j);}
    }
};
enum class Kind {Bicycle,Delivery,Umbrella,Water,Laundry,Pot,Can,Cleaning,Outlet,Key};
struct Placement {Kind kind;P origin,lo,hi;double anchor=0,support=0;};
inline std::vector<Placement> plan(const building::ParcelRecord& parcel,const ParcelLifeDressingContext& ctx,
    std::uint64_t seed,std::optional<std::array<double,4>> shed,float ground_y=0) {
    std::vector<Placement> result;if(!ctx.building_occupancy||!ctx.building_mesh_present||ctx.surface_only||!std::isfinite(ctx.detail_density)||ctx.detail_density<=0)return result;
    const auto& f=*ctx.building_occupancy;
    // Physical-size fixed household study. Do not shrink real bicycles to fit scaled buildings.
    if(std::abs(f.width-4.6)>.01||std::abs(f.depth-7.4)>.01)return result;
    const double c=std::cos(f.rotation),s=std::sin(f.rotation);const auto boundary=parcel_ground::corners(parcel.footprint);
    const auto height=[&](double x,double z) {
        // Match the float world positions used by the actual terrain-following shed boxes.
        return ctx.sample_ground_height ? static_cast<double>(ctx.sample_ground_height(
            static_cast<float>(f.center_x+x*c-z*s),static_cast<float>(f.center_z+x*s+z*c))) : ground_y;
    };
    const double house=ctx.townhouse_house_height.value_or(ground_y);
    // The shed is vertex-grounded. A rigid lock / clip cannot follow a warped wall;
    // require its complete host and the adjacent tool support to be level to 1 mm.
    std::optional<double> shed_height;
    if(shed) {
        const auto r=*shed;double low=1e30,high=-1e30;
        for(int iz=0;iz<=8;++iz)for(int ix=0;ix<=8;++ix) {
            const double y=height(r[0]-.15+(r[2]-r[0]+.15)*ix/8,r[1]+(r[3]-r[1]) * iz/8);
            if(!std::isfinite(y)){low=-1e30;high=1e30;}else{low=std::min(low,y);high=std::max(high,y);}
        }
        if(high-low<=.001)shed_height=height((r[0]+r[2])*.5,r[3]);
    }
    const auto put=[&](Kind kind,P o,P lo,P hi) {
        const auto minimum=add(o,lo),maximum=add(o,hi);
        double low=1e30,high=-1e30;
        for(int iz=0;iz<=4;++iz)for(int ix=0;ix<=4;++ix){double x=minimum[0]+(maximum[0]-minimum[0])*ix/4,z=minimum[2]+(maximum[2]-minimum[2])*iz/4;
            parcel_ground::Point p{f.center_x+x*c-z*s,f.center_z+x*s+z*c};
            if(!parcel_ground::contains(boundary,p)||(!ctx.ground_boundary.empty()&&!parcel_ground::contains(ctx.ground_boundary,p)))return;
            if(ctx.sample_ground_height){const double y=height(x,z);if(!std::isfinite(y))return;low=std::min(low,y);high=std::max(high,y);}}
        if(ctx.sample_ground_height&&high-low>.035)return;
        const bool shed_mounted=kind==Kind::Key||kind==Kind::Cleaning;
        const bool ground_standing=kind==Kind::Pot||kind==Kind::Can;
        const double support=height(o[0],o[2]);
        double anchor=house;
        if(shed_mounted) {if(!shed_height)return;anchor=*shed_height;}
        else if(ground_standing) anchor=support;
        else if(ctx.sample_ground_height&&!ctx.townhouse_house_height)return;
        // Rigid ground supports (including the reel) do not conform to slopes.
        if((ground_standing||kind==Kind::Water||kind==Kind::Cleaning)&&ctx.sample_ground_height&&high-low>.001)return;
        if(!std::isfinite(anchor)||!std::isfinite(support))return;
        if(kind==Kind::Cleaning && std::abs(support-anchor)>.001)return;
        // The fixed hose has limited reach; omit this combined fixture on a tall plinth.
        if(kind==Kind::Water && std::abs(support-anchor)>.10)return;
        result.push_back({kind,o,minimum,maximum,anchor,support});
    };
    const auto family=seed%3;
    if(family==0)put(Kind::Bicycle,{.90,.08,3.36},{-.88,0,-.23},{.90,1.10,.23});
    if(family!=1)put(Kind::Delivery,{-.30,.08,3.18},{-.16,0,-.23},{.16,.70,.236});
    if(family==0)put(Kind::Umbrella,{-1.82,.08,3.07},{-.10,0,-.10},{.10,.94,.10});
    // Side wall gap is between the two existing windows, below the vent cap.
    if(shed && family!=2) {
        put(Kind::Laundry,{1.95,0,-.30},{0,1.28,-.76},{.47,2.12,.76});
        if(family==1)put(Kind::Water,{1.95,0,-.30},{0,.04,-.65},{.48,.96,.34});
    }
    put(Kind::Outlet,{1.95,.68,.42},{0,0,-.075},{.055,.15,.075});
    if(shed) {
        const auto r=*shed;
        put(Kind::Key,{(r[0]+r[2])*.5+.066,.60,r[3]},{-.025,0,0},{.025,.055,.010});
        if(family==1){
            put(Kind::Pot,{2.18,.04,-2.85},{-.20,0,-.20},{.20,.67,.20});
            put(Kind::Can,{2.19,.04,-2.30},{-.20,0,-.26},{.25,.43,.23});
            put(Kind::Cleaning,{r[0]-.045,.04,r[1]+.45},{-.10,0,-.19},{.11,1.25,.19});
        } else if(family==2)put(Kind::Pot,{2.18,.04,-2.85},{-.20,0,-.20},{.20,.67,.20});
    }
    return result;
}
inline void bicycle(Builder& b) {
    const unsigned n=b.near?24:12;
    for(double x:{-.53,.53}) {
        b.ring({x,.325,0},{1,0,0},{0,1,0},.303,.022,dark,n);
        b.ring({x,.325,0},{1,0,0},{0,1,0},.277,.009,silver,n);
        b.tube({x,.325,-.048},{x,.325,.048},.025,metal);
        if(b.near)for(unsigned i=0;i<10;++i){double a=tau*i/10;b.tube({x,.325,0},{x+.27*std::cos(a),.325+.27*std::sin(a),0},.003,silver,4);}
        b.ring({x,.325,0},{1,0,0},{0,1,0},.338,.012,cream,n,0,3.141592653589793);
    }
    const P rear{-.53,.325,0},crank{-.08,.30,0},seat{-.23,.72,0},head{.36,.77,0},fork{.53,.325,0};
    for(auto ends:{std::array<P,2>{rear,seat},{seat,crank},{crank,rear},{crank,head},{seat,head},{head,fork}})b.tube(ends[0],ends[1],.019,green);
    b.tube(seat,{-.24,.86,0},.012,silver);b.box({-.25,.872,0},{.23,.045,.15},dark);
    b.tube(head,{.32,.995,0},.013,silver);
    b.tube({.32,.995,0},{.26,1.02,-.205},.011,silver);b.tube({.32,.995,0},{.26,1.02,.205},.011,silver);
    for(double z:{-.19,.19})b.tube({.24,1.02,z},{.34,1.02,z},.016,dark);
    b.ring({-.08,.30,.032},{1,0,0},{0,1,0},.095,.012,cream,12);
    b.tube({-.08,.30,-.10},{-.08,.30,.10},.012,metal);
    for(double side:{-1.,1.}){b.tube({-.08,.30,side*.10},{-.08+side*.10,.30+side*.065,side*.10},.012,metal);b.box({-.08+side*.10,.30+side*.065,side*.14},{.10,.027,.065},dark);}
    b.tube({-.08,.32,-.02},{-.29,.015,-.12},.010,metal);
    b.box({-.51,.70,0},{.34,.025,.16},silver);
    for(double z:{-.075,.075})b.tube({-.66,.70,z},{-.53,.35,z},.009,metal);
    // Open wire basket, a visible rim and base, not a filled anonymous cube.
    b.tube(head,{.57,.78,0},.012,metal);
    b.tube({.60,.78,0},{.81,.66,0},.009,metal);
    b.box({.57,.78,0},{.29,.016,.27},metal);
    for(double y:{.79,.99})for(double z:{-.145,.145})b.tube({.415,y,z},{.745,y,z},.006,silver,4);
    for(double y:{.79,.99})for(double x:{.415,.745})b.tube({x,y,-.145},{x,y,.145},.006,silver,4);
    for(double x:{.415,.525,.635,.745})for(double z:{-.145,.145})b.tube({x,.79,z},{x,.99,z},.004,silver,4);
    b.box({.82,.66,0},{.035,.048,.06},cream);b.box({-.84,.45,0},{.015,.05,.04},{.55F,.08F,.045F,1});
}
inline void delivery(Builder& b) {
    b.box({0,.035,0},{.30,.07,.40},dark);b.box({0,.37,0},{.31,.60,.41},green);
    b.box({0,.677,0},{.32,.035,.44},metal);b.box({0,.37,.211},{.273,.54,.009},dark);
    b.box({0,.37,.219},{.254,.521,.012},green);b.box({.074,.48,.225},{.07,.022,.012},silver);
    b.box({.074,.423,.226},{.024,.026,.006},dark);
    b.box({-.055,.58,.226},{.074,.044,.004},cream);
    if(b.near)for(double y:{.18,.57})b.box({-.138,y,.218},{.012,.045,.012},metal);
}
inline void umbrella(Builder& b) {
    b.box({0,.035,0},{.17,.05,.17},dark);
    for(double y:{.075,.36})for(double x:{-.075,.075})b.tube({x,y,-.075},{x,y,.075},.007,metal,4);
    for(double x:{-.075,.075})for(double z:{-.075,.075})b.tube({x,.06,z},{x,.37,z},.007,metal,4);
    b.tube({.025,.11,.015},{.025,.81,.015},.009,silver);
    for(unsigned i=0;i<6;++i){const double a=tau*i/6;b.tube({.025,.12,.015},{.025+.026*std::cos(a),.68,.015+.026*std::sin(a)},.009,{.29F,.35F,.40F,1});}
    b.ring({.025,.84,.015},{1,0,0},{0,1,0},.038,.009,dark,12,0,3.9);
}
inline void water(Builder& b,double support) {
    const double house=b.ground;
    b.box({.013,.68,.22},{.026,.10,.10},metal);
    b.tube({.02,.68,.22},{.13,.68,.22},.019,silver);b.tube({.13,.68,.22},{.13,.62,.22},.019,silver);
    b.tube({.07,.69,.22},{.07,.77,.22},.010,silver);b.tube({.07,.77,.17},{.07,.77,.27},.009,silver);
    b.ground=support;
    // Reel axle points out from wall. Open cheeks, coiled hose and crank.
    b.box({.21,.075,-.35},{.31,.045,.36},dark);
    for(double z:{-.49,-.21})b.tube({.21,.10,z},{.21,.32,-.35},.014,cream);
    b.tube({.04,.32,-.35},{.39,.32,-.35},.018,metal);
    for(double x:{.07,.34})b.ring({x,.32,-.35},{0,1,0},{0,0,1},.20,.016,cream,b.near?24:12);
    for(double x:{.07,.34})for(unsigned i=0;i<3;++i){double a=tau*i/3;b.tube({x,.32,-.35},{x,.32+.185*std::cos(a),-.35+.185*std::sin(a)},.009,cream,4);}
    const unsigned turns=b.near?7:3;
    for(unsigned i=0;i<turns;++i)b.ring({.10+.21*i/std::max(1U,turns-1),.32,-.35},{0,1,0},{0,0,1},.155,.012,green,b.near?20:10);
    b.tube({.38,.32,-.35},{.38,.43,-.35},.012,silver);b.tube({.38,.43,-.35},{.45,.43,-.35},.021,dark);
    for(auto ends:{std::array<P,2>{{{.13,.62+house-support,.22},{.15,.30,.18}}},{{{.15,.30,.18},{.14,.10,-.04}}},{{{.14,.10,-.04},{.10,.19,-.29}}}})b.tube(ends[0],ends[1],.012,green);
    b.ground=house;
    b.box({.027,.42,.23},{.038,.16,.09},dark); // clipped spray nozzle at tap
}
inline void laundry(Builder& b,bool clothes) {
    for(double z:{-.70,.70}) {
        b.box({.018,1.90,z},{.035,.30,.05},metal);
        b.tube({.04,1.98,z},{.43,1.98,z},.012,silver);
        b.tube({.04,1.78,z},{.38,1.98,z},.010,silver);
    }
    b.tube({.43,1.99,-.75},{.43,1.99,.75},.014,silver);
    if(clothes) {
        // Folded towel with actual cloth folds; shirt silhouette on a hanger.
        std::array<P,5> towel{{{.42,1.98,-.63},{.45,1.98,-.24},{.445,1.38,-.24},{.43,1.35,-.43},{.445,1.38,-.63}}};
        b.panel(towel,cream);
        for(double z:{-.61,-.27})b.box({.435,1.99,z},{.035,.05,.023},green);
        b.tube({.43,1.98,.34},{.43,1.88,.34},.004,metal,4);
        b.tube({.43,1.88,.34},{.43,1.80,.14},.004,metal,4);b.tube({.43,1.80,.14},{.43,1.80,.54},.004,metal,4);b.tube({.43,1.80,.54},{.43,1.88,.34},.004,metal,4);
        const C fabric{.49F,.58F,.62F,1};
        const std::array<P,4> body{{{.44,1.84,.21},{.44,1.84,.47},{.44,1.36,.47},{.44,1.36,.21}}};b.panel(body,fabric);
        const std::array<P,4> left{{{.44,1.84,.21},{.44,1.78,.14},{.44,1.64,.15},{.44,1.71,.21}}};b.panel(left,fabric);
        const std::array<P,4> right{{{.44,1.84,.47},{.44,1.78,.54},{.44,1.64,.53},{.44,1.71,.47}}};b.panel(right,fabric);
    }
}
inline void pot(Builder& b) {
    const unsigned n=b.near?12:8;const auto base=static_cast<unsigned>(b.mesh.vertices.size());++b.parts;
    for(unsigned y=0;y<2;++y)for(unsigned i=0;i<n;++i){const double a=tau*i/n,r=y?.14:.10;b.vertex({r*std::cos(a),y?.25:.01,r*std::sin(a)},clay);}
    for(unsigned i=0;i<n;++i){unsigned j=(i+1)%n;b.tri(base+i,base+n+j,base+j);b.tri(base+i,base+n+i,base+n+j);}
    b.ring({0,.25,0},{1,0,0},{0,0,1},.14,.018,clay,n);b.box({0,.238,0},{.17,.01,.17},{.14F,.11F,.08F,1});
    b.tube({0,.24,0},{0,.58,0},.008,green);
    for(unsigned i=0;i<(b.near?7U:4U);++i){double a=i*2.4,y=.29+i*.04;P tip{.16*std::cos(a),y+.065,.16*std::sin(a)},p{0,y,0};
        std::array<P,4> leaf{{p,{tip[0]*.55+.035,y+.06,tip[2]*.55},tip,{tip[0]*.55-.035,y+.01,tip[2]*.55}}};b.panel(leaf,{.22F,.36F,.20F,1});}
}
inline void can(Builder& b) {
    b.box({0,.14,0},{.23,.25,.18},green);b.box({0,.27,0},{.12,.018,.10},dark);
    b.ring({0,.32,0},{1,0,0},{0,1,0},.09,.014,green,12,0,3.141592653589793);
    for(double x:{-.09,.09})b.tube({x,.26,0},{x,.32,0},.014,green);
    b.tube({.08,.10,-.04},{.20,.28,-.20},.024,green);
    b.tube({.20,.28,-.20},{.21,.31,-.21},.04,silver,8);
    if(b.near)for(double x:{-.018,0.,.018})b.box({.21+x,.324,-.225},{.004,.003,.004},dark);
}
inline void cleaning(Builder& b) {
    b.tube({-.025,.13,-.06},{-.025,1.19,-.06},.012,cream);
    b.box({-.035,.12,-.06},{.06,.10,.24},green);
    for(unsigned i=0;i<(b.near?8U:4U);++i)b.box({-.035,.045,-.16+.20*i/(b.near?7:3)},{.045,.065,.018},clay);
    b.box({-.04,.27,.06},{.08,.012,.16},metal);
    b.box({-.005,.30,.06},{.012,.06,.16},metal);
    for(double z:{-.02,.14})b.box({-.04,.29,z},{.08,.04,.009},metal);
    b.tube({-.025,.29,.06},{-.025,.69,.06},.011,metal);
    b.box({.035,.95,-.06},{.14,.03,.07},dark); // reaches inset shed wall
    b.box({.035,.58,.06},{.14,.03,.04},dark); // separate dustpan clip
}
inline std::size_t append(RoadRenderMesh& mesh,const building::ParcelRecord& parcel,const ParcelLifeDressingContext& ctx,
    float ground_y,std::uint64_t seed,std::optional<std::array<double,4>> shed) {
    const auto placements=plan(parcel,ctx,seed,shed,ground_y);if(placements.empty())return 0;
    const auto& f=*ctx.building_occupancy;
    Builder b{mesh,f,0,{},0,ctx.detail_density>=.75F};
    for(const auto& p:placements){b.origin=p.origin;b.ground=p.anchor;switch(p.kind) {
        case Kind::Bicycle:bicycle(b);break;case Kind::Delivery:delivery(b);break;case Kind::Umbrella:umbrella(b);break;
        case Kind::Water:water(b,p.support);break;case Kind::Laundry:laundry(b,seed%3==1);break;case Kind::Pot:pot(b);break;
        case Kind::Can:can(b);break;case Kind::Cleaning:cleaning(b);break;
        case Kind::Outlet:b.box({.015,.075,0},{.03,.15,.12},cream);b.box({.035,.09,0},{.04,.115,.135},metal);b.box({.043,.025,0},{.015,.018,.035},dark);break;
        case Kind::Key:b.box({0,.025,.0035},{.025,.042,.007},silver);b.box({0,.026,.0075},{.004,.012,.001},dark);break;
    }}return b.parts;
}
} // namespace metroplex::graphics::townhouse_household
