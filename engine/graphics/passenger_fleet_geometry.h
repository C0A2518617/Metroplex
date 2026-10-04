#pragma once
#include "engine/graphics/passenger_fleet_profiles.h"
#include "engine/graphics/passenger_fleet_wheels.h"
#include "engine/graphics/japanese_plate_geometry.h"

namespace metroplex::graphics::product::passenger_fleet {
using FacePoint=std::array<double,2>;
inline void face_panel(Builder b,const Model& m,bool front,std::span<const FacePoint> contour,
    Color color,double offset=.005,unsigned detail=5) {
    FacePoint center{};
    for(const auto& p:contour)for(unsigned k=0;k<2;++k)center[k]+=p[k]/double(contour.size());
    // Triangulate in the 2-D fascia domain, then project every subdivided
    // vertex. A single 3-D fan cuts through the convex painted bumper.
    for(std::size_t edge=0;edge<contour.size();++edge) {
        const auto a=contour[edge],c=contour[(edge+1)%contour.size()];
        const auto first=static_cast<std::uint32_t>(b.mesh.vertices.size());
        const auto index=[&](unsigned row,unsigned col) {
            return first+row*(detail+1)-row*(row-1)/2+col;
        };
        for(unsigned row=0;row<=detail;++row)for(unsigned col=0;col<=detail-row;++col) {
            const double u=double(row)/detail,v=double(col)/detail;
            const double t=center[0]+u*(a[0]-center[0])+v*(c[0]-center[0]),
                y=center[1]+u*(a[1]-center[1])+v*(c[1]-center[1]);
            b.vertex(face_point(m,front,t,y,offset),Point{front?1.:-1.,0,0},color);
        }
        const auto triangle=[&](std::uint32_t p,std::uint32_t q,std::uint32_t r) {
            const auto& v0=b.mesh.vertices[p];const auto& v1=b.mesh.vertices[q];const auto& v2=b.mesh.vertices[r];
            Point u{},v{},n{};
            for(unsigned k=0;k<3;++k) {
                u[k]=double(v1.position[k])-v0.position[k];v[k]=double(v2.position[k])-v0.position[k];
                n[k]=double((v0.road_profile>>(10*k))&1023U)/511.5-1.;
            }
            if(liftback::dot(liftback::cross(u,v),n)<0)b.mesh.indices.insert(b.mesh.indices.end(),{p,r,q});
            else b.mesh.indices.insert(b.mesh.indices.end(),{p,q,r});
        };
        for(unsigned row=0;row<detail;++row)for(unsigned col=0;col<detail-row;++col) {
            triangle(index(row,col),index(row+1,col),index(row,col+1));
            if(col+row+1<detail)triangle(index(row,col+1),index(row+1,col),index(row+1,col+1));
        }
    }
}
inline void face_rectangle(Builder b,const Model& m,bool front,double t0,double t1,
    double low,double high,Color color,double offset=.005,unsigned count=8,unsigned vertical=1) {
    liftback::patch(b,color,count,vertical,[&](double u,double v){
        return face_point(m,front,std::lerp(t0,t1,u),std::lerp(low,high,v),offset);
    },Point{front?1.:-1.,0,0});
}
inline void face_circle(Builder b,const Model& m,bool front,double t,double y,double r,
    Color color,double offset,unsigned segments,double inner=0) {
    const double w=profile(m,(front?1.:-1.)*(m.dimensions.length*.5-
        (front?m.front_corner:m.rear_corner)),&Station::width);
    if(inner==0) {
        std::vector<Point> contour;contour.reserve(segments);
        for(unsigned i=0;i<segments;++i){const double a=2*pi*i/segments;
            contour.push_back(face_point(m,front,t+r*std::sin(a)/w,y+r*std::cos(a),offset));}
        polygon(b,contour,color,{front?1.:-1.,0,0});return;
    }
    liftback::patch(b,color,segments,1,[&](double u,double v){
        const double a=2*pi*u,rad=std::lerp(inner,r,v);
        return face_point(m,front,t+rad*std::sin(a)/w,y+rad*std::cos(a),offset);
    },Point{front?1.:-1.,0,0});
}
inline void face_line(Builder b,const Model& m,bool front,std::span<const FacePoint> contour,
    Color color,double radius=.005,double offset=.009,unsigned detail=1) {
    std::vector<Point> p;
    for(std::size_t i=0;i+1<contour.size();++i)for(unsigned j=0;j<detail;++j) {
        const double u=double(j)/detail;
        p.push_back(face_point(m,front,std::lerp(contour[i][0],contour[i+1][0],u),
            std::lerp(contour[i][1],contour[i+1][1],u),offset));
    }
    const auto& last=contour.back();p.push_back(face_point(m,front,last[0],last[1],offset));
    tube(b,p,radius,color,4);
}

inline void append(Builder& destination,std::uint8_t style,Color paint,double travel,
    double steering,std::uint32_t requested_lod) {
    if(style!=0U&&style!=2U&&style!=3U)return;
    const auto& m=model_for(style);const auto lod=std::min(requested_lod,2U);
    const bool box=style==0U,yaris=style==2U;
    const unsigned fine=lod==0?16U:lod==1?8U:3U;
    const unsigned fascia_detail=lod==0?5U:lod==1?4U:2U;
    const float alpha=paint[3];
    const Color black{.018F,.023F,.023F,alpha},seal_color{.027F,.032F,.032F,alpha},
        glass_color{.11F,.17F,.15F,alpha},alloy_color{.44F,.47F,.48F,alpha},
        dark_metal{.08F,.095F,.10F,alpha},white_light{.91F,.965F,1.F,alpha},
        red_light{.52F,.017F,.012F,alpha},plate_color=box?
            Color{.78F,.68F,.26F,alpha}:Color{.72F,.745F,.716F,alpha};
    auto body=destination;body.code=50U;
    body.flags=vehicle_material_with(body.flags,vehicle_material_paint)|(1U<<8U)|vehicle_clearcoat_flag;
    auto trim=body;trim.flags=vehicle_material_with(body.flags,vehicle_material_plastic);
    auto rubber=body;rubber.flags=vehicle_material_with(body.flags,vehicle_material_rubber);
    auto metal=body;metal.flags=vehicle_material_with(body.flags,vehicle_material_metal);
    auto glass=body;glass.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    if(lod<2)glass.flags|=vehicle_clear_glazing_flag;
    auto lens=body;lens.flags=vehicle_material_with(body.flags,vehicle_material_glass);
    auto lamp=lens;lamp.code=52U;
    const double rear=-m.dimensions.length*.5+m.rear_corner,
        front=m.dimensions.length*.5-m.front_corner,arch=m.radius+.042;

    for(double side:{-1.,1.}) {
        const std::array<double,6> cut{rear,m.rear_axle-arch,m.rear_axle+arch,
            m.front_axle-arch,m.front_axle+arch,front};
        for(unsigned part=0;part<5;++part) {
            const bool wheel=part==1||part==3;
            const double axle=part==1?m.rear_axle:m.front_axle;
            const auto surface=[&](double u,double v) {
                const double x=wheel?axle-arch*std::cos(pi*u):std::lerp(cut[part],cut[part+1],u),
                    low=wheel?m.radius+arch*std::sin(pi*u):.18;
                return side_point(m,x,std::lerp(low,belt(m,x),v),side);
            };
            liftback::patch(body,paint,wheel?(lod<2?fine:6U):std::max(2U,fine/2),
                lod==0?8U:lod==1?5U:2U,surface,[&](double u,double v){
                    const auto p=surface(u,v);return side_normal(m,p[0],p[1],side);});
        }
        if(lod<2)for(double axle:{m.rear_axle,m.front_axle}) {
            liftback::patch(body,paint,fine,2,[&](double u,double v){
                const double t=pi*u,r=arch+.010*v,x=axle-r*std::cos(t),y=m.radius+r*std::sin(t);
                auto p=side_point(m,x,y,side);p[2]+=side*.004*std::sin(pi*v);return p;
            },Point{0,0,side});
            liftback::patch(rubber,seal_color,fine,1,[&](double u,double v){
                const double t=pi*u,x=axle-arch*std::cos(t),y=m.radius+arch*std::sin(t);
                return Point{x,y,side*std::lerp(side_width(m,x,y),m.track-.085,v)};
            },[&](double u,double){return Point{std::cos(pi*u),-std::sin(pi*u),0};});
        }
        liftback::patch(body,paint,fine*2,2,[&](double u,double v){
            const double x=std::lerp(m.window_rear,m.windshield_base,u);
            return liftback::mix(side_point(m,x,belt(m,x),side),window_point(m,x,0,side),v);
        },Point{0,1,side});
        liftback::patch(body,paint,fine*2,2,[&](double u,double v){
            const double x=std::lerp(m.window_rear,m.windshield_base,u);
            return liftback::mix(window_point(m,x,1,side),roof_point(m,x,side),v);
        },Point{0,1,side});
        const auto side_band=[&](double a,double c,Builder b,Color color) {
            liftback::patch(b,color,std::max(1U,fine/3),lod<2?4U:1U,[&](double u,double v){
                return window_point(m,std::lerp(a,c,u),v,side);},Point{0,0,side});
        };
        side_band(m.rear_glass_base,m.window_rear,body,paint);
        const std::array<double,6> intervals=box?std::array<double,6>{m.window_rear,-1.04,-.994,-.14,-.084,m.windshield_base-.036}:
            yaris?std::array<double,6>{m.window_rear,-1.24,-1.214,-.23,-.170,m.windshield_base-.040}:
                std::array<double,6>{m.window_rear,-1.105,-1.060,-.20,-.142,m.windshield_base-.040};
        for(unsigned pane=0;pane<3;++pane) {
            const double a=intervals[pane*2],c=intervals[pane*2+1];
            const double inset=std::min(.033,(c-a)*.15);
            // These are open frames: there is no opaque blue cabin beneath.
            liftback::patch(glass,glass_color,lod<2?std::max(3U,fine/2):2U,lod<2?4U:1U,
                [&](double u,double v){return window_point(m,std::lerp(a+inset,c-inset,u),
                    std::lerp(.034,.960,v),side);},Point{0,0,side});
            for(unsigned edge=0;edge<4;++edge) {
                liftback::patch(rubber,seal_color,lod<2?3U:1U,1,[&](double u,double v){
                    const double x=(edge==0||edge==2)?std::lerp(a,c,u):edge==1?
                        std::lerp(c-inset,c,v):std::lerp(a,a+inset,v);
                    const double h=(edge==1||edge==3)?u:edge==0?v*.034:1-v*.040;
                    return window_point(m,x,h,side);
                },Point{0,0,side});
            }
            if(pane<2)side_band(c,intervals[pane*2+2],trim,black);
        }
        side_band(intervals[5],m.windshield_base,body,paint);

        if(lod==2) {
            // A closed, opaque inner cabin supports the deliberately coarse
            // outer panes. Different pane/frame tessellation must not expose
            // the sky through the roof rail at long distance.
            liftback::patch(glass,glass_color,12,1,[&](double u,double v) {
                const double x=std::lerp(m.window_rear,m.windshield_base,u);
                auto low=window_point(m,x,0,side),high=roof_point(m,x,side);
                low[1]-=.018;low[2]-=side*.014;
                high[1]-=.003;high[2]-=side*.014;
                return liftback::mix(low,high,v);
            },Point{0,0,side});
        }

        if(lod<2) {
            const auto seam=[&](std::span<const FacePoint> points) {
                std::vector<Point> path;
                for(std::size_t j=1;j<points.size();++j) {
                    const unsigned n=lod==0?6U:3U;
                    for(unsigned k=0;k<n;++k){const double t=double(k)/n;
                        auto p=side_point(m,std::lerp(points[j-1][0],points[j][0],t),
                            std::lerp(points[j-1][1],points[j][1],t),side);
                        p[2]+=side*.002;path.push_back(p);}
                }
                const auto& q=points.back();auto p=side_point(m,q[0],q[1],side);p[2]+=side*.002;path.push_back(p);
                tube(trim,path,.0015,{.055F,.060F,.062F,alpha},4);
            };
            const double split=box?-.11:yaris?-.20:-.17;
            const std::array<FacePoint,5> front_door{{{m.windshield_base-.04,belt(m,m.windshield_base)},
                {m.windshield_base-.10,.45},{m.windshield_base-.14,.225},{split,.225},{split,belt(m,split)}}};
            seam(front_door);
            const double rear_door=box?-1.015:yaris?-1.34:-1.28;
            const std::array<FacePoint,5> back_door{{{split,.225},{rear_door+.22,.225},
                {rear_door+.12,.52},{rear_door,.75},{rear_door,belt(m,rear_door)}}};seam(back_door);
            for(double x:{split+.145,rear_door+.18}) {
                const double y=belt(m,x)-.083,z=side_width(m,x,y);
                liftback::rounded_box(body,{paint[0]*.21F,paint[1]*.21F,paint[2]*.21F,alpha},
                    {x,y,side*(z+.001)},{.099,.028,.003},.002,0);
                liftback::rounded_box(body,paint,{x,y+.007,side*(z+.019)},
                    {.09,.015,.012},.009,0);
            }
            if(box) {
                // Sliding-door runner and the paired handles distinguish the
                // tall kei from a shortened minivan with ordinary hinged doors.
                std::array<Point,2> runner{{side_point(m,-1.56,.658,side),side_point(m,-1.00,.658,side)}};
                for(auto& p:runner)p[2]+=side*.004;tube(trim,runner,.007,black,4);
            }
            vehicle_mirror(body,m.windshield_base-.12,belt(m,m.windshield_base)+.095,
                side*(m.dimensions.width*.5+.012),paint);
            if(lod==0&&side>0) {
                std::vector<Point> fuel;
                for(unsigned i=0;i<=24;++i){const double t=2*pi*i/24;
                    auto p=side_point(m,m.rear_axle-.24+.087*std::cos(t),.81+.082*std::sin(t),side);
                    p[2]+=.002;fuel.push_back(p);}tube(trim,fuel,.0015,{.07F,.073F,.071F,alpha},4);
            }
        }
    }
    // Roof, actual front/rear glazing, and their rubber perimeter strips.
    const auto roof_patch=[&](double a,double c,Builder b,Color color,double t0=-1,double t1=1,unsigned across=0) {
        liftback::patch(b,color,fine,across?across:fine,[&](double u,double v){
            return roof_point(m,std::lerp(a,c,u),std::lerp(t0,t1,v));},Point{0,1,0});
    };
    roof_patch(m.roof_rear,m.roof_front,body,paint);
    for(bool forward:{false,true}) {
        const double a=forward?m.roof_front:m.rear_glass_base,
            c=forward?m.windshield_base:m.roof_rear;
        roof_patch(a+.027,c-.027,glass,glass_color,-.946,.946,lod<2?fine:2U);
        roof_patch(a,a+.027,rubber,black);roof_patch(c-.027,c,rubber,black);
        roof_patch(a+.027,c-.027,rubber,black,-.972,-.946,1);
        roof_patch(a+.027,c-.027,rubber,black,.946,.972,1);
        roof_patch(a,c,body,paint,-1,-.972,1);roof_patch(a,c,body,paint,.972,1,1);
    }
    for(bool forward:{false,true}) {
        const double sign=forward?1.:-1.,end=sign*m.dimensions.length*.5,
            join=forward?m.windshield_base:m.rear_glass_base;
        const auto hood=[&](double u,double t) {
            auto outside=face_point(m,forward,t,profile(m,end,&Station::roof)+.035*t*t);
            const auto inside=roof_point(m,join,t);
            auto p=liftback::mix(outside,inside,u);
            p[1]+=(box?.010:.020)*std::sin(pi*u)*(1-t*t);return p;
        };
        liftback::patch(body,paint,fine,fine*2,[&](double u,double v){return hood(u,2*v-1);},Point{0,1,0});
        for(double side:{-1.,1.})liftback::patch(body,paint,fine,2,[&](double u,double v){
            const auto a=hood(u,side);return liftback::mix(a,side_point(m,a[0],belt(m,a[0]),side),v);
        },Point{0,1,side});
        liftback::patch(body,paint,fine*2,lod<2?8U:2U,[&](double u,double v){
            const double t=2*u-1;return face_point(m,forward,t,
                std::lerp(.18,profile(m,end,&Station::roof)+.035*t*t,v));},Point{sign,0,0});
    }

    // Brand-free fascia: every chamber, air opening and lens is modeled.
    if(box) {
        face_rectangle(trim,m,true,-.58,.58,.607,.677,black,.007,lod<2?8U:2U);
        face_rectangle(trim,m,true,-.87,.87,.278,.477,black,.008,lod<2?10U:6U,lod<2?1U:2U);
        face_rectangle(metal,m,true,-.81,.81,.371,.378,dark_metal,.012,8);
        if(lod<2)for(unsigned row=0;row<3;++row) {
            const unsigned columns=lod==0?26U:16U;
            for(unsigned col=0;col<columns;++col) {
                const double t=std::lerp(-.47,.47,double(col)/(columns-1));
                face_circle(trim,m,true,t,.802+row*.035,.0055,black,.009,6);
            }
        }
        for(double side:{-1.,1.}) {
            const std::array<FacePoint,8> head{{{side*.53,.740},{side*.93,.740},{side*.98,.771},
                {side*.98,.962},{side*.94,.986},{side*.54,.986},{side*.515,.960},{side*.515,.773}}};
            face_panel(trim,m,true,head,black,.011,fascia_detail);
            face_circle(metal,m,true,side*.747,.858,.109,alloy_color,.016,lod<2?fine*2:10U,.079);
            face_circle(lamp,m,true,side*.747,.858,.099,white_light,.020,lod<2?fine*2:10U,.086);
            face_circle(lens,m,true,side*.747,.858,.053,{.14F,.18F,.19F,alpha},.023,lod<2?16U:8U);
            const std::array<FacePoint,6> tail{{{side*.850,.600},{side*.970,.631},{side*.962,1.182},
                {side*.891,1.223},{side*.846,1.122},{side*.828,.686}}};
            face_panel(trim,m,false,tail,black,.009,fascia_detail);
            face_rectangle(lamp,m,false,side*.872,side*.932,.646,1.133,red_light,.015,lod<2?4U:1U,8U);
            face_rectangle(lens,m,false,side*.852,side*.886,.893,1.121,{.43F,.42F,.34F,alpha},.021,2,5U);
        }
    } else {
        const std::array<FacePoint,10> yaris_grill{{{-.60,.241},{-.746,.370},{-.650,.603},{-.450,.730},{0,.756},
            {.450,.730},{.650,.603},{.746,.370},{.60,.241},{0,.229}}};
        const std::array<FacePoint,8> wagon_grill{{{-.755,.238},{-.865,.320},{-.800,.570},{-.480,.656},
            {.480,.656},{.800,.570},{.865,.320},{.755,.238}}};
        if(yaris)face_panel(trim,m,true,yaris_grill,black,.012,lod==2?4U:fascia_detail);
        else {face_panel(trim,m,true,wagon_grill,black,.012,lod==2?4U:fascia_detail);
            face_rectangle(trim,m,true,-.59,.59,.710,.770,black,.011,fine);
            face_rectangle(metal,m,true,-.52,.52,.756,.771,dark_metal,.017,fine);}
        const unsigned rows=lod==0?7U:lod==1?4U:2U,cols=lod==0?11U:lod==1?7U:4U;
        for(unsigned row=0;row<rows;++row) {
            const double y=std::lerp(.28,yaris?.67:.59,double(row)/(rows-1)),
                half=yaris?std::lerp(.66,.43,double(row)/(rows-1)):
                    std::lerp(.77,.62,double(row)/(rows-1));
            for(unsigned col=0;col<cols;++col) {
                const double t=std::lerp(-half,half,double(col)/(cols-1));
                const std::array<FacePoint,3> slat{{{t-.044,y},{t,y+.014},{t+.044,y}}};
                face_line(trim,m,true,slat,{.065F,.075F,.079F,alpha},lod==2?.004:.003,.020);
            }
        }
        for(double side:{-1.,1.}) {
            const std::array<FacePoint,5> head=yaris?std::array<FacePoint,5>{{
                {side*.38,.769},{side*.94,.917},{side*.982,.884},{side*.938,.746},{side*.615,.694}}}:
                std::array<FacePoint,5>{{{side*.35,.718},{side*.960,.927},{side*.982,.869},
                    {side*.83,.700},{side*.43,.685}}};
            face_panel(trim,m,true,head,black,.019,lod==2?3U:fascia_detail);
            std::array<FacePoint,4> led{{{side*.940,.873},{side*.878,.775},{side*.614,.735},{side*.440,.757}}};
            if(!yaris)led={{{side*.958,.867},{side*.828,.724},{side*.53,.714},{side*.44,.738}}};
            face_line(lamp,m,true,led,white_light,lod<2?.010:.012,.027,fascia_detail);
            face_circle(metal,m,true,side*.762,yaris?.794:.793,.046,alloy_color,.029,lod<2?12U:6U,.032);
            face_circle(lens,m,true,side*.762,yaris?.794:.793,.030,{.19F,.24F,.25F,alpha},.031,lod<2?12U:6U);
            if(lod<2) {
                const std::array<FacePoint,5> intake{{{side*.77,.265},{side*.968,.283},
                    {side*.950,.516},{side*.858,.560},{side*.790,.474}}};
                face_panel(trim,m,true,intake,black,.015,fascia_detail);
                if(!yaris)face_circle(lens,m,true,side*.895,.372,.048,{.30F,.36F,.36F,alpha},.023,12);
            }
            const std::array<FacePoint,6> tail=yaris?std::array<FacePoint,6>{{
                {side*.96,.886},{side*.978,1.024},{side*.78,1.109},{side*.47,1.061},
                {side*.46,.927},{side*.69,.894}}}:std::array<FacePoint,6>{{
                {side*.95,.733},{side*.975,1.016},{side*.84,1.087},{side*.46,1.008},
                {side*.50,.902},{side*.81,.873}}};
            face_panel(trim,m,false,tail,black,.014,fascia_detail);
            const std::array<FacePoint,4> red_path{{{side*.52,yaris?1.035:.996},
                {side*.91,yaris?1.055:1.035},{side*.915,yaris?.950:.928},{side*.71,yaris?.932:.911}}};
            face_line(lamp,m,false,red_path,red_light,lod<2?.024:.029,.022,fascia_detail);
            if(!yaris)face_rectangle(lens,m,false,side*.855,side*.964,.794,.874,
                {.41F,.42F,.39F,alpha},.023,2);
        }
        if(yaris)face_rectangle(trim,m,false,-.59,.59,.995,1.055,black,.014,
            lod==2?8U:fine,lod==2?4U:1U);
    }
    const double front_plate_y=box?.383:yaris?.439:.439;
    const double plate_offset=box?-.16:0;
    face_rectangle(trim,m,true,plate_offset-.222,plate_offset+.222,front_plate_y-.084,front_plate_y+.084,
        black,.029,lod<2?4U:1U);
    face_rectangle(trim,m,true,plate_offset-.207,plate_offset+.207,front_plate_y-.073,front_plate_y+.073,
        plate_color,.033,lod<2?4U:1U);
    face_rectangle(trim,m,false,-.217,.217,box?.515:.570,box?.676:.731,black,.023,lod<2?4U:1U);
    face_rectangle(trim,m,false,-.205,.205,box?.528:.583,box?.663:.718,plate_color,.026,lod<2?4U:1U);
    if(lod<2) {
        append_japanese_plate_ink(trim,[&](double u,double v) {
            return face_point(m,true,plate_offset+u,front_plate_y+v,.0345);
        },false,alpha);
        append_japanese_plate_ink(trim,[&](double u,double v) {
            return face_point(m,false,-u,(box?.5955:.6505)+v,.0275);
        },true,alpha);
    }
    face_rectangle(body,m,false,-.285,.285,box?.685:.746,box?.722:.782,paint,.022,lod<2?6U:1U);
    for(double side:{-1.,1.})face_rectangle(lens,m,false,side*.69,side*.90,.233,.259,red_light,.014,2);
    const std::array<Point,4> undertray{{{rear,.167,-m.track},{front,.167,-m.track},
        {front,.167,m.track},{rear,.167,m.track}}};polygon(trim,undertray,black,{0,-1,0});

    if(lod<2) {
        for(double side:{-1.,1.}) {
            std::vector<Point> wiper;
            for(unsigned k=0;k<5;++k){auto p=roof_point(m,m.windshield_base-.039-.002*k,side*(.12+.15*k));
                p[1]+=.005;wiper.push_back(p);}tube(trim,wiper,.006,black,4);
        }
        std::array<Point,2> rear_wiper{{roof_point(m,m.rear_glass_base+.105,-.30),
            roof_point(m,m.rear_glass_base+.095,.33)}};
        for(auto& p:rear_wiper)p[1]+=.007;tube(trim,rear_wiper,.009,black,4);
        // A roof-edge spoiler, with its lamp contained within the body height.
        liftback::patch(body,paint,fine,2,[&](double u,double v){
            auto p=roof_point(m,m.roof_rear-.035+.070*v,2*u-1);p[1]+=.008;return p;
        },Point{0,1,0});
        const auto high_lamp=[&](double u,double v){auto p=roof_point(m,m.roof_rear-.042,
            std::lerp(-.20,.20,u));p[1]-=.003+v*.014;p[0]-=.004;return p;};
        liftback::patch(lamp,red_light,4,1,high_lamp,Point{-1,0,0});

        const Color upholstery=box?Color{.16F,.165F,.153F,alpha}:Color{.059F,.068F,.069F,alpha},
            dash{.030F,.039F,.041F,alpha},lining{.078F,.083F,.080F,alpha};
        const double seat_y=box?.63:.505,head_y=seat_y+.540,seat_x=box?.23:.10;
        liftback::rounded_box(trim,dash,{-.25,.310,0},{(m.windshield_base-m.rear_glass_base)*.47,.055,m.track*.90},.025,0);
        liftback::rounded_box(trim,dash,{m.windshield_base-.205,belt(m,m.windshield_base)-.055,0},
            {.235,.095,m.track*.88},.034,0);
        for(double side:{-1.,1.})for(double x:{seat_x,seat_x-(box?.91:.87)}) {
            liftback::rounded_box(trim,upholstery,{x,seat_y,side*m.track*.47},{.23,.075,.205},.044,0);
            liftback::rounded_box(trim,upholstery,{x-.22,seat_y+.232,side*m.track*.47},
                {.074,.23,.205},.042,0);
            liftback::rounded_box(trim,upholstery,{x-.23,head_y,side*m.track*.47},{.064,.077,.118},.030,0);
        }
        for(double side:{-1.,1.}) {
            liftback::rounded_box(trim,dash,{-.26,seat_y+.09,side*m.track*.95},
                {.90,.15,.024},.009,0);
            liftback::patch(trim,lining,fine,1,[&](double u,double v){
                auto p=window_point(m,std::lerp(m.window_rear,m.windshield_base,u),v*.012,side);
                p[1]-=.015;p[2]-=side*(.016+.022*v);return p;},Point{0,1,-side});
            // Inner door skins cover the reverse of the painted belt. They
            // stop below the open panes and leave the real cabin visible.
            liftback::patch(trim,lining,fine,3,[&](double u,double v){
                const double x=std::lerp(m.window_rear,m.windshield_base,u),
                    y=std::lerp(seat_y-.15,belt(m,x)+.023,v);
                auto p=side_point(m,x,y,side);p[2]-=side*(.036+.010*v);return p;
            },Point{0,0,-side});
        }
        liftback::patch(trim,lining,fine,lod==0?5U:2U,[&](double u,double v){
            auto p=roof_point(m,std::lerp(m.roof_rear+.035,m.roof_front-.035,u),(2*v-1)*.965);
            p[1]-=.047;return p;},Point{0,-1,0});
        const double steering_y=belt(m,m.windshield_base)+.025,steering_x=m.windshield_base-.39;
        std::vector<Point> wheel;
        for(unsigned i=0;i<=16;++i){const double a=2*pi*i/16;
            wheel.push_back({steering_x+.026*std::cos(a),steering_y+.117*std::cos(a),
                -m.track*.47+.117*std::sin(a)});}tube(trim,wheel,.011,dash,5);
        liftback::rounded_box(trim,dash,{steering_x,steering_y,-m.track*.47},{.022,.037,.048},.012,0);
        if(yaris)liftback::rounded_box(trim,black,{m.windshield_base-.11,belt(m,m.windshield_base)+.065,0},
            {.024,.066,.127},.007,0);
    }
    wheels(body,m,style,paint,travel,steering,lod);
}
} // namespace metroplex::graphics::product::passenger_fleet
