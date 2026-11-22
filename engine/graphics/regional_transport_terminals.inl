// Geometry is expressed in the local coordinates shared by placement and
// regional transport. The cargo quay faces +Z and the runway runs along Z.

inline constexpr Finish asphalt_finish{1374U,.24F,6,237,true};
inline constexpr Finish concrete_finish{1371U,.28F,8,222,true};
inline constexpr Finish apron_finish{1372U,.20F,8,227,true};
inline constexpr Finish painted_metal_finish{1390U,.30F,34,157,true};
inline constexpr Finish roof_finish{1378U,.23F,42,143,true};
inline constexpr Finish glass_finish{0U,.25F,117,63,true,true};
inline constexpr Finish paint_finish{0U,.25F,11,202,true};
inline constexpr Color terminal_paint{.73F,.74F,.68F,1};

inline void terminal_beam(Builder& b,Point from,Point to,double width,Color color,Finish finish = {}) {
    const double dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
    const double length=std::hypot(dx,dy,dz),horizontal=std::hypot(dx,dz);
    if(length<=.001) return;
    const Point u=horizontal>.001 ? Point{-dz/horizontal,0,dx/horizontal} : Point{1,0,0};
    const Point v{(dy*u.z-dz*u.y)/length,(dz*u.x-dx*u.z)/length,(dx*u.y-dy*u.x)/length};
    const auto corner=[&](Point p,double a,double c) {
        return Point{p.x+width*.5*(a*u.x+c*v.x),p.y+width*.5*(a*u.y+c*v.y),
            p.z+width*.5*(a*u.z+c*v.z)};
    };
    const Point a=corner(from,-1,-1),c=corner(from,1,-1),d=corner(from,1,1),e=corner(from,-1,1);
    const Point f=corner(to,-1,-1),g=corner(to,1,-1),h=corner(to,1,1),i=corner(to,-1,1);
    b.face(a,c,g,f,color,finish);b.face(c,d,h,g,color,finish);b.face(d,e,i,h,color,finish);
    b.face(e,a,f,i,color,finish);b.face(a,e,d,c,color,finish);b.face(f,g,h,i,color,finish);
}

inline void terminal_line(Builder& b,double ax,double az,double cx,double cz,double y,double width,Color color,
    Finish finish = {}) {
    const double length=std::hypot(cx-ax,cz-az);
    if(length<=.001) return;
    const double x=(cz-az)/length*width*.5,z=(ax-cx)/length*width*.5;
    b.face({ax+x,y,az+z},{cx+x,y,cz+z},{cx-x,y,cz-z},{ax-x,y,az-z},color,finish);
}

inline void shipping_container(Builder& b,double x,double y,double z,unsigned paint,double length=12.0) {
    constexpr double w=2.42,h=2.57;
    constexpr std::array<Color,4> rim_colors{{
        {.30F,.065F,.04F,1},{.06F,.17F,.31F,1},{.075F,.20F,.11F,1},{.39F,.40F,.37F,1},
    }};
    const auto index=paint % static_cast<unsigned>(rim_colors.size());
    const Color tint = paint%3U==0U ? Color{.83F,.82F,.79F,1} : Color{.98F,.98F,.98F,1};
    const Color& rim=rim_colors[index];
    const Color shade{rim[0]*.64F,rim[1]*.64F,rim[2]*.64F,1};
    const Finish corrugated{1424U+index,.36F,21,181,true};
    b.box(x,y,z,length,h,w,tint,corrugated);
    for(double side:{-1.,1.}) {
        for(double xoff:{-length*.5+.12,length*.5-.12})
            b.box(x+xoff,y,z+side*w*.5,.16,h,.07,rim,paint_finish);
        b.box(x,y+.12,z+side*w*.5,length,.14,.07,shade,paint_finish);
    }
    b.box(x+length*.5,y+.18,z,.025,h-.37,.065,shade,paint_finish);
    for(double dz:{-.63,-.32,.32,.63})b.box(x+length*.5+.025,y+.22,z+dz,.06,h-.45,.055,steel,paint_finish);
    b.box(x+length*.5-.48,y+.57,z+w*.5+.034,.55,.23,.015,terminal_paint,paint_finish);
}

inline void container_crane(Builder& b,double x) {
    constexpr Color frame{.84F,.29F,.105F,1}, highlight{.89F,.38F,.15F,1};
    constexpr Color beam_shade{.14F,.14F,.13F,1};
    for(double side:{-1.,1.}) {
        const double leg=x+side*7.5,head=x+side*3.7;
        for(double z:{-22.,-4.}) {
            b.box(leg,.1,z,3.7,.66,2.45,beam_shade);
            for(double t:{-1.,1.})b.box(leg+t*1.15,.17,z+.42,.82,.64,1.3,dark);
            terminal_beam(b,{leg,.55,z},{head,25,z},1.45,frame,painted_metal_finish);
        }
        terminal_beam(b,{leg,3,-22},{head,16,-4},.52,highlight,painted_metal_finish);
        terminal_beam(b,{leg,3,-4},{head,16,-22},.52,frame,painted_metal_finish);
        terminal_beam(b,{head,20,-25},{head,20,35},1.38,frame,painted_metal_finish);
        terminal_beam(b,{head,23,-25},{head,23,35},.76,highlight,painted_metal_finish);
        for(double z=-24;z<31;z+=5)
            terminal_beam(b,{head,20,z},{head,23,z+5},.32,highlight,painted_metal_finish);
    }
    for(double z:{-24.,-21.,-8.,7.,21.,34.})
        b.box(x,20.0,z,8.5,.65,.68,highlight,painted_metal_finish);
    terminal_beam(b,{x-3.7,25,-9},{x,34,-15},.92,frame,painted_metal_finish);
    terminal_beam(b,{x+3.7,25,-9},{x,34,-15},.92,frame,painted_metal_finish);
    terminal_beam(b,{x,34,-15},{x,23,20},.17,beam_shade);
    terminal_beam(b,{x,34,-15},{x,23,33},.17,beam_shade);
    terminal_beam(b,{x,34,-15},{x,22,-24},.17,beam_shade);
    b.box(x,18.5,19,7,1.45,2.9,beam_shade);
    b.box(x+3.6,17.2,19,1.8,1.65,2.1,ivory);
    b.box(x+3.6,17.7,20.06,1.46,.82,.04,glass,glass_finish);
    for(double dx:{-1.1,1.1})b.box(x+dx,12.2,19,.055,6.5,.055,dark);
    b.box(x,11.9,19,6.1,.43,2.45,{.79F,.65F,.23F,1});
    b.box(x,33.9,-15,.36,.2,.36,red);
}

inline void cargo_terminal(Builder& b) {
    using namespace transport;
    constexpr Color deck{.86F,.86F,.83F,1}, concrete{.86F,.84F,.79F,1};
    constexpr Color apron{.84F,.82F,.76F,1}, yellow{.77F,.50F,.055F,1}, curb{.64F,.63F,.56F,1};
    constexpr double half=cargo_port_half_quay_length, depth=cargo_port_yard_depth;
    b.box(0,-8,-depth*.5,2*half,8,depth,concrete,concrete_finish);
    b.box(0,0,-depth*.5,2*half,.13,depth,deck,asphalt_finish);
    b.box(0,.13,-13,2*half,.025,26,apron,apron_finish);
    b.box(0,-.75,-.05,2*half,.94,.14,curb,concrete_finish);
    for(double z:{-4.,-22.}) {
        b.box(0,.155,z,2*half-2,.018,.11,dark);
        b.box(0,.17,z,2*half-2,.023,.046,steel);
    }
    for(double x=-half+5;x<half;x+=10) {
        b.box(x,-1.7,.11,.65,1.55,.28,dark);
        b.box(x,.17,-.85,.55,.58,.32,dark);
        b.box(x,.6,-.85,.67,.14,.41,steel);
    }
    for(double z:{-29.,-46.,-63.,-77.}) {
        for(double x=-113;x<114;x+=7.0) if(std::abs(x)>9)
            terminal_line(b,x,z,x+3.4,z,.153,.15,yellow,paint_finish);
    }
    for(int block=0;block<2;++block) for(int row=0;row<3;++row) {
        const double z=-36.0-row*17.0;
        for(int bay=0;bay<8;++bay) {
            const double x=(block==0?-1.0:1.0)*(14.0+13.1*bay);
            terminal_line(b,x-6.4,z-4.6,x-6.4,z+4.6,.151,.1,yellow,paint_finish);
            for(int slot=0;slot<3;++slot) {
                const unsigned seed=static_cast<unsigned>(bay*43+slot*13+row*19+block*31);
                if(seed%13==0) continue;
                const int count=1+static_cast<int>((seed^(seed>>2))%3);
                for(int layer=0;layer<count;++layer)
                    shipping_container(b,x,.13+layer*2.58,z+(slot-1)*2.7,
                        (seed ^ (seed>>3))+static_cast<unsigned>(layer)*3U);
            }
        }
    }
    for(double x:{-32.,31.})container_crane(b,x);
    for(double x:{-70.,69.}) {
        constexpr Color yard{.69F,.59F,.29F,1};
        for(double dx:{-3.7,3.7}) {
            for(double dz:{-5.6,5.6}) {
                b.box(x+dx,.18,-53+dz,1.55,1.0,2.2,dark);
                terminal_beam(b,{x+dx,.9,-53+dz},{x+dx*.7,11,-53+dz},.84,yard,painted_metal_finish);
            }
            b.box(x+dx*.7,10.6,-53,.9,1.05,13,yard,painted_metal_finish);
        }
        b.box(x,10.65,-53,8,.95,1.22,yard,painted_metal_finish);
        b.box(x+2.9,8.9,-53,1.65,1.6,2.35,glass,glass_finish);
        b.box(x-.8,8.6,-53,2.5,.4,6.0,steel);
    }
    for(double x:{-118.,118.}) {
        b.box(x,.13,-45,.36,.27,90,curb);
        b.box(x,.38,-45,.16,1.28,90,steel);
    }
    for(double x:{-65.5,65.5})b.box(x,.13,-89.5,109,.98,.29,concrete);
    for(double x:{-5.2,5.2}) {
        b.box(x,.13,-84,1.25,.19,10,curb);
        b.box(x,.32,-84,1.8,2.65,3.3,ivory,apron_finish);
        b.box(x-.92,1.18,-84,.036,1.12,2.47,glass,glass_finish);
        b.box(x,.83,-88,.13,.14,4.1,red);
    }
    b.box(0,3.31,-84,13.6,.29,5.6,steel,roof_finish);
    b.box(0,3.6,-86.8,9,.59,.13,blue);
    b.box(-26,.13,-83,23,3.8,11,ivory,apron_finish);
    b.box(-26,3.93,-83,24,.28,11.6,steel,roof_finish);
    b.box(-26,1.35,-77.46,17,1.53,.055,glass,glass_finish);
    b.box(29,.13,-83,24,3.5,11,concrete,concrete_finish);
    b.box(29,3.63,-83,25,.3,11.7,steel,roof_finish);
    for(double x:{21.,27.,33.,39.})b.box(x,.41,-77.46,3.3,2.48,.065,steel);
    for(double x:{-102.,-47.,47.,102.}) {
        b.box(x,.13,-74,.34,12,.34,steel);
        b.box(x,11.65,-74,3.2,.24,.8,steel);
        for(double dx:{-1.25,1.25})b.box(x+dx,11.47,-74,.62,.19,.7,ivory);
    }
}

inline void regional_air_terminal(Builder& b) {
    using namespace transport;
    constexpr Color asphalt{.78F,.79F,.80F,1}, apron{.90F,.89F,.85F,1};
    constexpr Color yellow{.88F,.60F,.09F,1}, amber{.92F,.59F,.22F,1};
    constexpr Color edge{.21F,.43F,.55F,1}, paving{.83F,.82F,.77F,1};
    constexpr Color roof{.91F,.93F,.91F,1}, seam{.49F,.51F,.51F,1};
    constexpr Color roof_shade{.70F,.73F,.72F,1}, near_glass{.08F,.14F,.17F,1};
    constexpr double end=regional_airport_half_runway_length;
    b.box(0,-1.22,0,36,1.27,end*2,asphalt,asphalt_finish);
    for(double side:{-1.,1.}) {
        b.box(side*16.9,.05,0,.35,.014,2*end-3,terminal_paint,paint_finish);
        for(int i=0;i<5;++i)for(double sign:{-1.,1.})
            b.box(sign*(2.2+i*2.6),.05,side*(end-17),1.25,.018,16,terminal_paint,paint_finish);
        for(double x:{-9.8,9.8})b.box(x,.05,side*(end-92),3.1,.018,21,terminal_paint,paint_finish);
        for(double x:{-9.7,-7.9,7.9,9.7})b.box(x,.05,side*(end-122),.72,.018,15,terminal_paint,paint_finish);
        for(double z=-end+2;z<end;z+=22)b.box(side*18.5,.1,z,.25,.21,.31,ivory);
    }
    for(double z=-252;z<=252;z+=18)b.box(0,.05,z,.36,.018,9.8,terminal_paint,paint_finish);
    b.box(regional_airport_taxiway_x,-1.22,0,16,1.26,2*(end-40),asphalt,asphalt_finish);
    b.box(regional_airport_taxiway_x,.04,0,.22,.017,2*(end-42),yellow,paint_finish);
    for(double z:{-295.,-161.,163.,295.}) {
        const double sign=z<0?-1:1;
        b.box(26,-1.18,z,19,1.225,16,asphalt,asphalt_finish);
        b.face({33,.044,z-8},{51,.044,z-22},{51,.044,z+22},{33,.044,z+8},asphalt,asphalt_finish);
        terminal_line(b,17,z,26,z,.06,.23,yellow,paint_finish);
        terminal_line(b,26,z,regional_airport_taxiway_x,z-18*sign,.06,.23,yellow,paint_finish);
        for(double x:{19.5,21.6})b.box(x,.06,z,.16,.018,7.1,yellow,paint_finish);
    }
    for(double z=-276;z<=276;z+=13)for(double x:{34.3,51.6})b.box(x,.06,z,.2,.25,.28,edge);
    b.box(82.5,-1.23,-21,70,1.28,176,apron,apron_finish);
    b.box(60,-1.23,-21,14,1.29,166,apron,apron_finish);
    for(double x=52;x<118;x+=6.0)terminal_line(b,x,-108,x,66,.052,.025,seam);
    for(double z=-105;z<66;z+=6.0)terminal_line(b,52,z,117,z,.052,.025,seam);
    for(double z:{regional_airport_gate_z,-21.,23.}) {
        terminal_line(b,regional_airport_taxiway_x,z-16,59,z,.073,.2,yellow);
        terminal_line(b,regional_airport_taxiway_x,z+16,59,z,.073,.2,yellow);
        terminal_line(b,59,z,101,z,.073,.25,yellow);
        for(double x:{regional_airport_gate_x,regional_airport_gate_x+3.})b.box(x,.073,z,.21,.018,3.1,yellow);
        for(double side:{-1.,1.}) {
            terminal_line(b,69,z+side*15.5,105,z+side*15.5,.067,.17,white);
            terminal_line(b,105,z+side*15.5,105,z+side*8,.067,.17,white);
        }
    }
    b.box(122,-1.2,-39,29,1.33,116,paving,concrete_finish);
    b.box(121,.13,-39,22,7.85,110,ivory,apron_finish);
    for(double x:{109.98,132.03})for(double z=-90;z<=13;z+=2.65) {
        const Color tint=static_cast<int>(z+91)%3==0?near_glass:glass;
        b.box(x,1.4,z,.06,4.8,2.46,tint,glass_finish);
        b.box(x,3.92,z,.086,.1,2.46,steel);
    }
    for(double z:{-94.05,16.05})b.box(121,1.65,z,17.2,4.0,.07,near_glass,glass_finish);
    for(double z=-92;z<=14;z+=5.3) {
        b.box(109.72,0,z,.22,8.25,.17,roof_shade);
        b.box(132.3,0,z,.22,8.25,.17,roof_shade);
    }
    for(double z:{-85.,-66.6,-48.2,-29.8,-11.4,7.}) {
        constexpr std::array<double,7> offsets{-9.35,-7.9,-4.65,0,4.65,7.9,9.35};
        constexpr std::array<double,7> heights{8.0,8.63,9.49,9.86,9.49,8.63,8.0};
        for(std::size_t i=1;i<offsets.size();++i) {
            const double a=z+offsets[i-1],d=z+offsets[i],ya=heights[i-1],yd=heights[i];
            const Color tint=i<=3?roof:roof_shade;
            b.face({107.7,ya,a},{134.3,ya,a},{134.3,yd,d},{107.7,yd,d},tint,roof_finish);
            b.face({107.7,ya,a},{107.7,yd,d},{107.7,8,d},{107.7,8,a},seam,paint_finish);
            b.face({134.3,ya,a},{134.3,8,a},{134.3,8,d},{134.3,yd,d},seam,paint_finish);
        }
        b.box(121,8.01,z+9.1,26.65,.09,.17,seam);
    }
    for(double z:{regional_airport_gate_z,-21.}) {
        b.box(104,4.45,z-6.6,12.1,2.4,2.85,roof_shade,painted_metal_finish);
        for(double x=99;x<109;x+=1.42)b.box(x,5.02,z-8.05,1.26,.99,.04,glass,glass_finish);
        b.box(97.4,4.35,z-4.45,3.0,2.5,5.0,roof,painted_metal_finish);
        terminal_beam(b,{96.5,5.2,z-4.15},{93.2,3.03,z-1.98},1.64,roof_shade,painted_metal_finish);
        b.box(93.05,2.12,z-1.96,1.95,2.05,1.62,roof);
        b.box(93.1,2.3,z-1.1,1.31,1.65,.14,dark);
        b.box(98.1,.11,z-5.5,.49,4.32,.49,steel);
        b.box(94,.18,z-3.6,.53,2.0,.53,steel);
    }
    // Landside drop-off, bus bay and kerb; the apron has its own route.
    b.box(141,-1.20,-44,18,1.25,112,asphalt,asphalt_finish);
    b.box(142,-1.20,-45,16,1.25,13,asphalt,asphalt_finish);
    b.box(135,.055,-39,4,.14,106,paving,concrete_finish);
    b.box(135,4.25,-48,7,.35,42,roof,roof_finish);
    for(double z:{-67.,-56.,-45.,-34.,-27.})b.box(138,.2,z,.19,4.06,.19,steel);
    for(double z:{-85.,-72.,-56.,-37.,-24.,-11.,2.})
        terminal_line(b,143,z,143,z+4,.058,.14,white);
    for(double z:{-50.4,-49.4,-48.4,-47.4,-46.4,-45.4})
        terminal_line(b,137,z,150,z,.061,.48,white);
    b.box(136,.20,-64,1.65,.16,4.3,blue);
    b.box(136,2.62,-64,2.6,.12,5.2,roof,roof_finish);
    for(double z:{-66.,-62.})b.box(134.9,.33,z,.13,2.3,.13,steel);
    b.box(134.9,1.04,-64,.075,1.47,4.12,near_glass,glass_finish);
    b.box(135.38,.59,-64,.48,.13,2.62,ivory);
    b.box(103,-1.19,49,16,1.32,25,apron,apron_finish);
    b.box(103,.13,52,9.1,4.4,17.4,ivory,apron_finish);
    b.box(103,4.53,52,10.4,.29,18.1,seam,roof_finish);
    b.box(106.4,.13,59,5.1,15.9,5.1,roof_shade,concrete_finish);
    b.box(106.4,16.03,59,7.8,1.0,7.8,ivory,painted_metal_finish);
    b.box(106.4,17.03,59,7.4,2.64,7.4,glass,glass_finish);
    b.box(106.4,19.67,59,8.15,.35,8.15,roof,roof_finish);
    b.box(106.4,20.02,59,.15,2.82,.15,steel);
    b.box(106.4,22.8,59,.34,.16,.35,red);
    for(double x:{95.,115.})for(double z:{-105.,36.}) {
        b.box(x,.09,z,.29,10.2,.29,steel);
        b.box(x,10.15,z,2.1,.24,.76,steel);
        b.box(x-.66,10.00,z,.56,.16,.56,ivory);
        b.box(x+.66,10.00,z,.56,.16,.56,ivory);
    }
    b.box(-20,0,-230,.17,5.5,.17,steel);
    b.box(-17.7,5.2,-230,4.6,.53,.55,amber);
    for(double x:{-19.3,-17.0})b.box(x,5.22,-230,.62,.55,.56,white);
}

inline void container_ship(Builder& b) {
    constexpr Color hull{.105F,.198F,.24F,1}, lower{.42F,.17F,.13F,1};
    constexpr Color deck{.29F,.34F,.32F,1};
    const std::array<Point,8> perimeter{{{-4,0,-37},{-7.5,0,-31},{-7.5,0,26},{-4.7,0,33},
        {0,0,38},{4.7,0,33},{7.5,0,26},{7.5,0,-31}}};
    for(std::size_t i=0;i<perimeter.size();++i) {
        const auto a=perimeter[(i+1)%perimeter.size()],c=perimeter[i];
        b.face({a.x*.85,-1.6,a.z},{c.x*.85,-1.6,c.z},{c.x,1.45,c.z},{a.x,1.45,a.z},lower,painted_metal_finish);
        b.face({a.x,1.45,a.z},{c.x,1.45,c.z},{c.x,4.15,c.z},{a.x,4.15,a.z},hull,painted_metal_finish);
        b.face({0,4.15,0},{a.x,4.15,a.z},{c.x,4.15,c.z},{0,4.15,0},deck,paint_finish);
    }
    b.box(0,4.15,-35,8,1.8,4,ivory);
    b.box(0,4.15,-27,10.8,5.4,11.5,ivory);
    b.box(0,8.05,-20.58,13.6,2.25,4.9,ivory);
    b.box(0,9.14,-18.09,12.9,.78,.062,glass);
    b.box(0,10.27,-20.8,14.0,.24,5.23,ivory);
    b.box(1.6,9.55,-28.3,2.15,4.0,2.72,hull);
    b.box(1.6,12.73,-28.3,2.27,.44,2.87,ivory);
    b.box(0,4.15,31,.18,8.4,.18,steel);
    b.box(0,11.7,31,3.4,.16,.18,steel);
    for(int row=0;row<7;++row) for(int col=0;col<2;++col) {
        const double x=(col==0?-1.0:1.0)*3.1,z=-15.0+6.13*row;
        const int levels=1+(row*5+col*13)%3;
        for(int layer=0;layer<levels;++layer) {
            auto local=b.transform({x,4.15+2.58*layer,z});
            Builder stack{b.mesh,local,b.angle+std::numbers::pi/2};
            shipping_container(stack,0,0,0,static_cast<unsigned>(row+col*3+layer*7),6.05);
        }
    }
}
