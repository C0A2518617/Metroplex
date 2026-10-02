// Included after the parcel primitive vocabulary. All dimensions are metres.
// This family is shared by placed props and actual near-field parcel dressing.
struct DetailPropBuilder {
    RoadRenderMesh& mesh;
    const building::ParcelRecord& parcel;
    double x,y,z,heading=0;
    using P=std::array<double,3>;
    void vertex(P p,Color color) {
        const double c=std::cos(heading),s=std::sin(heading);
        append_vertex(mesh,parcel,static_cast<float>(x+p[0]*c-p[2]*s),
            static_cast<float>(y+p[1]),static_cast<float>(z+p[0]*s+p[2]*c),color);
        if(color==dirt) {
            mesh.vertices.back().road_flags=material_flags(.03F,.98F)|(40U<<24U);
            mesh.vertices.back().road_coordinates[0]=static_cast<float>(p[0]*2);
            mesh.vertices.back().road_coordinates[1]=static_cast<float>(p[2]*2);
        }
    }
    void box(double px,double py,double pz,double w,double h,double d,Color color) {
        const double c=std::cos(heading),s=std::sin(heading);
        const auto first=mesh.vertices.size();
        append_box_geometry(mesh,parcel,static_cast<float>(x+px*c-pz*s),
            static_cast<float>(y+py),static_cast<float>(z+px*s+pz*c),
            static_cast<float>(w),static_cast<float>(h),static_cast<float>(d),
            static_cast<float>(heading),color);
        // Soil must not fall through the shader's legacy brown=wood inference.
        if(color==dirt)for(auto i=first;i<mesh.vertices.size();++i) {
            mesh.vertices[i].road_flags=material_flags(.03F,.98F)|(40U<<24U);
            const auto corner=(i-first)%4;
            mesh.vertices[i].road_coordinates[0]=(corner==0 || corner==3)?0:static_cast<float>(w*2);
            mesh.vertices[i].road_coordinates[1]=corner<2?0:static_cast<float>(d*2);
        }
    }
    void quad(P a,P b,P c,P d,Color color,bool double_sided=false) {
        const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const P& p:{a,b,c,d})vertex(p,color);
        mesh.indices.insert(mesh.indices.end(),{start,start+1,start+2,start,start+2,start+3});
        if(double_sided)mesh.indices.insert(mesh.indices.end(),{start+2,start+1,start,start+3,start+2,start});
    }
    void rod(P a,P b,double radius,Color color,unsigned sides=8) {
        P delta{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
        const auto axis=product::unit(delta);
        const P ref=std::abs(axis[1])<.9?P{0,1,0}:P{1,0,0};
        const auto u=product::unit({axis[1]*ref[2]-axis[2]*ref[1],
            axis[2]*ref[0]-axis[0]*ref[2],axis[0]*ref[1]-axis[1]*ref[0]});
        const P v{axis[1]*u[2]-axis[2]*u[1],axis[2]*u[0]-axis[0]*u[2],axis[0]*u[1]-axis[1]*u[0]};
        const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& p:{a,b}) for(unsigned i=0;i<sides;++i) {
            const double angle=2*pi*i/sides;
            P q{};for(unsigned k=0;k<3;++k)q[k]=p[k]+radius*(u[k]*std::cos(angle)+v[k]*std::sin(angle));
            auto shaded=color;
            for(unsigned k=0;k<3;++k)shaded[k]*=static_cast<float>(.86+.14*(.5+.5*std::cos(angle)));
            vertex(q,shaded);
            mesh.vertices.back().road_flags=color==dirt?
                material_flags(.03F,.98F)|(40U<<24U):material_for(color);
            if(color==dirt) {
                mesh.vertices.back().road_coordinates[0]=static_cast<float>(q[0]*2);
                mesh.vertices.back().road_coordinates[1]=static_cast<float>(q[2]*2);
            }
        }
        vertex(a,color);vertex(b,color);
        for(unsigned i=0;i<sides;++i) {
            const auto next=(i+1)%sides;
            mesh.indices.insert(mesh.indices.end(),{start+i,start+next,start+sides+next,
                start+i,start+sides+next,start+sides+i,
                start+2*sides,start+next,start+i,start+2*sides+1,start+sides+i,start+sides+next});
        }
    }
    void ellipsoid(P center,P radii,Color color,unsigned sides=12,unsigned rings=6) {
        const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
        for(unsigned r=0;r<=rings;++r)for(unsigned i=0;i<sides;++i) {
            const double lat=-pi*.5+pi*r/rings,a=2*pi*i/sides;
            auto shade=color;
            for(unsigned k=0;k<3;++k)shade[k]*=static_cast<float>(.82+.18*(.5+.5*std::sin(lat)));
            vertex({center[0]+radii[0]*std::cos(lat)*std::cos(a),
                center[1]+radii[1]*std::sin(lat),center[2]+radii[2]*std::cos(lat)*std::sin(a)},shade);
        }
        for(unsigned r=0;r<rings;++r)for(unsigned i=0;i<sides;++i){
            const auto a=start+r*sides+i,b=start+r*sides+(i+1)%sides;
            mesh.indices.insert(mesh.indices.end(),{a,b,a+sides,b,b+sides,a+sides});
        }
    }
    void ring(double px,double py,double pz,double outer,double inner,double h,Color color,unsigned sides=32) {
        for(unsigned i=0;i<sides;++i) {
            const double a=2*pi*i/sides,b=2*pi*(i+1)/sides;
            const auto p=[&](double r,double y0,double angle)->P{return {px+r*std::cos(angle),y0,pz+r*std::sin(angle)};};
            quad(p(outer,py,a),p(outer,py,b),p(outer,py+h,b),p(outer,py+h,a),color);
            quad(p(inner,py+h,a),p(inner,py+h,b),p(inner,py,b),p(inner,py,a),color);
            quad(p(inner,py+h,a),p(outer,py+h,a),p(outer,py+h,b),p(inner,py+h,b),color);
        }
    }
    void sign(double px,double py,double pz,double w,double h,std::uint32_t texture,double aspect=4) {
        const double c=std::cos(heading),s=std::sin(heading);
        const auto p=world_point(parcel,static_cast<float>(x+px*c-pz*s),static_cast<float>(z+px*s+pz*c));
        append_japanese_sign_face(mesh,p.x,y+py,p.z,w,h,parcel.footprint.rotation+heading,texture,{1,1,1,1},aspect);
        mesh.structural_values.resize(mesh.vertices.size(),0);
    }
    void leaf(P stem,double length,double width,double angle,Color color) {
        const P tip{stem[0]+std::cos(angle)*length,stem[1]+length*.28,stem[2]+std::sin(angle)*length};
        const P mid{(stem[0]+tip[0])*.5,stem[1]+length*.23,(stem[2]+tip[2])*.5};
        const P left{mid[0]-std::sin(angle)*width,mid[1]-.025,mid[2]+std::cos(angle)*width};
        const P right{mid[0]+std::sin(angle)*width,mid[1]-.025,mid[2]-std::cos(angle)*width};
        quad(stem,left,tip,mid,color,true);quad(stem,mid,tip,right,color,true);
    }
};

void append_detailed_vending(DetailPropBuilder& b) {
    const Color enamel{.62F,.065F,.04F,1};
    const auto start=b.mesh.vertices.size();
    b.box(0,.08,0,1.02,1.73,.70,enamel);
    // Folded casing lips, service-door gap and adjustable ground feet.
    for(double side:{-.49,.49})b.box(side,.12,.365,.035,1.63,.025,galvanized);
    b.box(0,1.78,.02,1.05,.065,.74,enamel);
    for(double px:{-.37,.37})for(double pz:{-.24,.24})
        b.rod({px,0,pz},{px,.12,pz},.045,charcoal,12);
    b.box(-.10,.68,.365,.72,.93,.024,charcoal);
    b.box(-.10,.70,.383,.68,.87,.020,glass_dark);
    for(int row=0;row<3;++row)for(int col=0;col<5;++col) {
        const double px=-.38+col*.14,py=.79+row*.25;
        const auto drink=col%3==0?blue:col%3==1?cream:green;
        b.rod({px,py,.407},{px,py+.13,.407},.035,drink,12);
        b.rod({px,py+.13,.407},{px,py+.15,.407},.019,galvanized,10);
        b.box(px,py+.037,.443,.06,.049,.012,white);
        b.box(px,py-.054,.428,.10,.038,.015,white);
        b.box(px,py-.108,.431,.065,.025,.014,pale_blue);
    }
    b.box(.398,.86,.376,.135,.50,.024,metal);
    b.box(.398,1.18,.397,.10,.12,.025,charcoal);
    b.rod({.398,1.13,.418},{.398,1.13,.43},.029,rubber,16);
    b.box(.399,.92,.407,.087,.11,.018,glass_dark);
    b.box(.398,.82,.407,.105,.016,.020,charcoal);
    b.box(.40,.57,.388,.13,.12,.026,charcoal);
    b.box(-.1,.22,.369,.68,.19,.05,charcoal);
    b.box(-.1,.23,.401,.63,.15,.022,glass_dark);
    b.box(-.1,.20,.43,.72,.035,.10,galvanized);
    b.box(-.04,1.62,.383,.86,.13,.025,white);
    // Original geometric water-drop brand badge on BOTH side panels.
    // Side logos are actual raised plaques; a rear service panel is distinct.
    for(double side:{-.522,.522}) {
        b.box(side,.58,0,.024,.82,.47,white);
        b.ellipsoid({side,1.04,0},{.016,.12,.10},blue,12,6);
        b.quad({side,1.24,0},{side,1.06,.084},{side,1.0,0},{side,1.06,-.084},blue,true);
        for(int stripe=0;stripe<3;++stripe)
            b.box(side,.68+stripe*.08,0,.03,.025,.34,blue);
    }
    b.box(0,.15,-.359,.88,1.48,.025,galvanized);
    b.box(0,.32,-.379,.73,.47,.018,charcoal);
    for(int i=0;i<12;++i)b.box(0,.34+i*.036,-.394,.74,.012,.022,metal);
    b.box(.30,1.27,-.387,.16,.21,.014,white);
    for(double px:{-.40,.40})for(double py:{.20,1.55})
        b.rod({px,py,-.395},{px,py,-.407},.013,metal,8);
    b.rod({.31,.25,-.39},{.31,.08,-.41},.018,rubber);
    b.rod({.31,.08,-.41},{.08,.035,-.41},.018,rubber);
    // Paired can/bottle holes on a recycling box are a recognisable street
    // companion to the illuminated drinks display, kept in the same footprint.
    b.box(.78,.035,.01,.36,.035,.54,concrete);
    b.box(.78,.07,.01,.35,.88,.51,cream);
    b.box(.78,.95,.01,.39,.065,.55,metal);
    for(double hole:{.69,.86}) {
        b.rod({hole,.87,.273},{hole,.87,.288},.057,charcoal,12);
        b.box(hole,.71,.274,.095,.04,.02,blue);
    }
    b.box(.78,.18,.274,.28,.46,.013,white);
    for(auto i=start;i<b.mesh.vertices.size();++i) {
        auto& v=b.mesh.vertices[i];
        if(v.color[0]>.50F && v.color[1]<.15F)
            v.road_flags=material_flags(.37F,.33F);
    }
}

void append_detailed_garbage_net(DetailPropBuilder& b) {
    // Bags sit on the ground. The net drapes over them and has weighted edges,
    // a visible fine grid and a folded-back upper corner, not green solid walls.
    const Color sack{.68F,.70F,.64F,1},net{.10F,.30F,.56F,1};
    for(int i=0;i<5;++i) {
        const double px=-.44+(i%3)*.43,pz=i<3?-.14:.15;
        const double h=.30+(i%2)*.09;
        b.ellipsoid({px,h*.5+.02,pz},{.205,h*.5,.20},sack,12,6);
        b.rod({px,h-.02,pz},{px+.025,h+.07,pz},.035,sack);
        b.rod({px-.025,h+.04,pz},{px+.060,h+.05,pz},.015,white);
    }
    const auto height=[](double px,double pz){return .07+.43*std::pow(std::max(0.,1-std::pow(px/.68,4)),.55)*
        std::pow(std::max(0.,1-std::pow(pz/.38,4)),.35);};
    for(int i=0;i<=18;++i)for(int j=0;j<8;++j) {
        const double px=-.66+i*.0733,z0=-.36+j*.09;
        b.rod({px,height(px,z0),z0},{px,height(px,z0+.09),z0+.09},.006,net,6);
    }
    for(int i=0;i<=10;++i)for(int j=0;j<12;++j) {
        const double pz=-.36+i*.072,x0=-.66+j*.11;
        b.rod({x0,height(x0,pz),pz},{x0+.11,height(x0+.11,pz),pz},.006,net,6);
    }
    for(double pz:{-.37,.37})b.rod({-.67,.055,pz},{.67,.055,pz},.022,net,8);
    for(double px:{-.65,.65})b.rod({px,.035,-.34},{px,.035,.34},.026,charcoal,8);
}

void append_detailed_banner(DetailPropBuilder& b) {
    b.box(-.29,0,0,.28,.09,.28,white);
    b.box(-.29,.09,0,.22,.06,.22,white);
    b.rod({-.29,.15,0},{-.29,2.1,0},.018,galvanized,12);
    b.rod({-.29,2.07,0},{.34,2.07,0},.018,galvanized,10);
    for(int i=0;i<8;++i) {
        const double x0=-.26+i*.075,x1=x0+.075;
        const double z0=.035*std::sin(i*.75),z1=.035*std::sin((i+1)*.75);
        b.quad({x0,.48,z0},{x1,.48,z1},{x1,2.02,z1},{x0,2.02,z0},red,true);
    }
    for(double py:{.58,1.15,1.78,2.02})
        b.rod({-.30,py,-.03},{-.25,py,.045},.010,white,8);
    b.sign(.025,.52,.055,.52,1.44,70,.34);
    auto rear=b;rear.heading+=pi;rear.sign(-.025,.52,.055,.52,1.44,70,.34);
}

void append_detailed_sandwich(DetailPropBuilder& b) {
    for(double side:{-1.,1.})for(double px:{-.34,.34})
        b.rod({px,.025,side*.23},{px,.98,0},.023,wood,12);
    for(double side:{-1.,1.}) {
        const double z0=side*.205,z1=side*.022;
        b.quad({-.32,.18,z0},{.32,.18,z0},{.32,.88,z1},{-.32,.88,z1},charcoal,true);
        b.rod({-.34,.18,z0},{.34,.18,z0},.023,wood,10);
        b.rod({-.34,.9,z1},{.34,.9,z1},.023,wood,10);
        for(int line=0;line<5;++line) {
            const double py=.32+line*.08,pz=side*(.23-py*.205);
            b.box(-.045,py,pz,.41,.012,.012,white);
            b.box(.23,py,pz,.055,.016,.013,cream);
        }
    }
    b.rod({-.37,.95,0},{.37,.95,0},.026,metal,12);
    for(double px:{-.3,.3})b.rod({px,.36,-.15},{px,.36,.15},.011,galvanized,8);
    b.box(0,.64,.109,.57,.18,.018,white);
    b.sign(0,.65,.121,.53,.15,61,4);
}

void append_detailed_flower_planter(DetailPropBuilder& b,double width,double depth,bool flowerbed) {
    const double edge=flowerbed?.11:.065,wallh=flowerbed?.25:.43;
    const Color ceramic{.50F,.47F,.40F,1};
    b.box(0,0,0,width,.06,depth,ceramic);
    for(double side:{-1.,1.}) {
        b.box(0,.04,side*(depth/2-edge/2),width,wallh,edge,ceramic);
        b.box(side*(width/2-edge/2),.04,0,edge,wallh,depth-edge*2,ceramic);
        b.box(0,wallh+.04,side*(depth/2-edge/2),width+.02,.045,edge+.035,concrete);
    }
    b.box(0,wallh-.03,0,width-2*edge,.035,depth-2*edge,dirt);
    for(int i=0;i<(flowerbed?15:7);++i) {
        const double px=(unit_random(117U,static_cast<std::uint64_t>(i)*3)-.5)*(width-edge*3-.22);
        const double pz=(unit_random(118U,static_cast<std::uint64_t>(i)*7)-.5)*(depth-edge*3-.22);
        const double h=flowerbed?.18+.14*unit_random(91U,i):.25+.28*unit_random(92U,i);
        b.rod({px,wallh,pz},{px+.035,wallh+h,pz+.02},.009,foliage_deep,6);
        for(int leaf=0;leaf<5;++leaf)
            b.leaf({px,wallh+.05+leaf*h*.14,pz},flowerbed?.14:.13,.035,
                i*2.1+leaf*2.4,leaf%2?foliage_deep:foliage_mid);
        if(flowerbed) {
            const auto petal=i%3==0?Color{.65F,.24F,.37F,1}:i%3==1?cream:Color{.72F,.59F,.25F,1};
            for(int k=0;k<6;++k)b.leaf({px+.035,wallh+h,pz+.02},.064,.032,k*pi/3,petal);
            b.ellipsoid({px+.035,wallh+h+.013,pz+.02},{.018,.012,.018},yellow,8,3);
        }
    }
    for(int i=0;i<15;++i) {
        const double px=(unit_random(39U,i)-.5)*(width-edge*3),pz=(unit_random(40U,i)-.5)*(depth-edge*3);
        b.ellipsoid({px,wallh+.01,pz},{.020,.010,.016},gravel,6,3);
    }
}

// Small domestic/storefront pots use a tapered vessel and exposed soil rather
// than scaling down the civic concrete planter. Variant affects foliage only.
void append_detailed_domestic_pot(DetailPropBuilder& b,unsigned variant) {
    const Color clay=variant%2==0?Color{.59F,.32F,.20F,1}:Color{.76F,.71F,.59F,1};
    constexpr unsigned sides=10;
    for(unsigned side=0;side<sides;++side) {
        const double a=2*pi*side/sides,c=2*pi*(side+1)/sides;
        const auto point=[](double angle,double radius,double y) {
            return DetailPropBuilder::P{std::cos(angle)*radius,y,std::sin(angle)*radius};
        };
        b.quad(point(a,.12,0),point(a,.18,.28),point(c,.18,.28),point(c,.12,0),clay);
        b.quad(point(a,.18,.25),point(a,.19,.30),point(c,.19,.30),point(c,.18,.25),clay);
        b.quad(point(a,.19,.30),point(a,.15,.30),point(c,.15,.30),point(c,.19,.30),clay);
    }
    b.rod({0,.25,0},{0,.26,0},.15,dirt,10);
    const unsigned stems=variant%3==0?3U:5U;
    for(unsigned stem=0;stem<stems;++stem) {
        const double heading=stem*2.4+variant;
        const double px=.065*std::cos(heading),pz=.065*std::sin(heading);
        const double height=variant%3==0?.44:.23+.035*stem;
        b.rod({px,.26,pz},{px,.26+height,pz},.007,foliage_deep,6);
        for(unsigned leaf=0;leaf<4;++leaf)
            b.leaf({px,.32+height*leaf/5,pz},variant%3==0?.12:.16,.04,
                heading+leaf*2.1,leaf%2?foliage_deep:foliage_mid);
    }
}

void append_detailed_ac(DetailPropBuilder& b) {
    for(double px:{-.24,.24})b.box(px,0,0,.12,.08,.43,rubber);
    b.box(0,.07,0,.70,.54,.43,white);
    b.box(0,.605,0,.73,.028,.455,galvanized);
    b.box(-.11,.16,.223,.43,.38,.016,charcoal);
    // Circular fan blades behind a concentric wire guard.
    for(int k=0;k<5;++k) {
        const double a=2*pi*k/5;
        b.quad({-.11,.35,.24},{-.11+.15*std::cos(a),.35+.15*std::sin(a),.24},
            {-.11+.15*std::cos(a+.48),.35+.15*std::sin(a+.48),.24},
            {-.11+.03*std::cos(a+.6),.35+.03*std::sin(a+.6),.24},metal,true);
    }
    b.rod({-.11,.35,.24},{-.11,.35,.264},.04,galvanized,20);
    for(double r:{.06,.10,.145,.188})for(int k=0;k<24;++k) {
        const double a=k*2*pi/24,c=(k+1)*2*pi/24;
        b.rod({-.11+r*std::cos(a),.35+r*std::sin(a),.265},
            {-.11+r*std::cos(c),.35+r*std::sin(c),.265},.0035,galvanized,6);
    }
    for(int k=0;k<8;++k){const double a=k*pi/4;
        b.rod({-.11,.35,.266},{-.11+.19*std::cos(a),.35+.19*std::sin(a),.266},.004,galvanized,6);}
    b.box(.252,.14,.232,.14,.42,.018,white);
    b.box(.25,.47,.245,.10,.075,.010,pale_blue);
    for(int row=0;row<14;++row)b.box(0,.11+row*.032,-.225,.61,.011,.024,metal);
    for(double py:{.19,.29}) {
        b.rod({.35,py,-.13},{.40,py,-.13},.016,galvanized);
        b.rod({.40,py,-.13},{.40,.08,-.13},.023,white);
    }
}

// The reviewed stand-alone bicycle is used at exactly the same wheel radius,
// axle spacing and saddle/handle height in both bicycle parking compounds.
void append_reviewed_bicycle(DetailPropBuilder& b) {
    const double c=std::cos(b.heading),s=std::sin(b.heading);
    for(double along:{-.42,.42})append_wheel_geometry(b.mesh,b.parcel,
        static_cast<float>(b.x+along*c),static_cast<float>(b.y),static_cast<float>(b.z+along*s),
        .28F,.07F,static_cast<float>(b.heading),rubber);
    for(const auto& ends:std::array<std::array<double,4>,5>{{
        {{-.42,.28,0,.66}},{{0,.66,.42,.28}},{{-.42,.28,.42,.28}},
        {{-.05,.56,-.13,.82}},{{.30,.30,.39,.91}}}})
        append_profile_beam_geometry(b.mesh,b.parcel,static_cast<float>(b.x),static_cast<float>(b.z),
            static_cast<float>(ends[0]),static_cast<float>(b.y+ends[1]),
            static_cast<float>(ends[2]),static_cast<float>(b.y+ends[3]),.05F,.05F,
            static_cast<float>(b.heading),blue);
    b.box(-.15,.80,0,.22,.055,.12,charcoal);
    b.box(.39,.88,0,.30,.05,.05,metal);
}

void append_detailed_cycle_parking(DetailPropBuilder& b,bool sidecourt) {
    const double w=sidecourt?1.90:1.85,d=sidecourt?4.10:1.85;
    b.box(0,0,0,w,.035,d,concrete);
    for(double px:{-.43,.43}) {
        auto cycle=b;
        const double localz=sidecourt?-.60:0;
        const double c=std::cos(b.heading),s=std::sin(b.heading);
        cycle.x+=px*c-localz*s;cycle.z+=px*s+localz*c;cycle.y+=.04;
        cycle.heading+=pi*.5;
        append_reviewed_bicycle(cycle);
        // Wheel stops and hoop anchors are grounded around the full-size bike.
        b.box(px,.04,localz+.64,.10,.05,.42,galvanized);
        b.rod({px-.10,.04,localz+.4},{px-.10,.43,localz+.4},.012,metal);
        b.rod({px+.10,.04,localz+.4},{px+.10,.43,localz+.4},.012,metal);
        b.rod({px-.10,.43,localz+.4},{px+.10,.43,localz+.4},.012,metal);
    }
    for(double px:{-w*.44,w*.44}) {
        b.rod({px,.035,-d*.43},{px,sidecourt?1.15:1.95,-d*.43},.030,galvanized,12);
    }
    if(!sidecourt) {
        b.box(0,1.94,0,1.83,.09,1.83,metal);
        for(int i=0;i<5;++i)b.box(-.72+i*.36,2.025,0,.025,.018,1.82,galvanized);
        b.box(0,1.63,.83,1.15,.28,.05,white);
        b.sign(0,1.65,.861,1.05,.24,50);
    } else {
        for(double py:{.5,1.10})b.rod({-.86,py,-1.85},{.86,py,-1.85},.025,galvanized);
        b.box(0,.04,1.62,1.3,.01,.045,white);
    }
}

void append_detailed_cyclist(DetailPropBuilder& b) {
    append_reviewed_bicycle(b);
    const auto point=world_point(b.parcel,static_cast<float>(b.x),static_cast<float>(b.z));
    product::Builder rider{b.mesh,point.x,b.y,point.z,b.heading+b.parcel.footprint.rotation,30U};
    const Color trousers{.09F,.12F,.15F,1},shirt{.59F,.48F,.21F,1};
    const auto limb=[&](product::Point a,product::Point c,double r,Color color) {
        const product::Point axis{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
        const double length=std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
        product::person_volume(rider,{(a[0]+c[0])*.5,(a[1]+c[1])*.5,(a[2]+c[2])*.5},
            {r,length*.58,r},color,axis,10,6);
    };
    product::person_volume(rider,{-.10,.92,0},{.15,.13,.17},trousers);
    const std::array<product::BodyRing,4> torso{{{.95,.12,.16,-.10},{1.08,.13,.17,-.035},
        {1.23,.13,.20,.035},{1.34,.07,.085,.09}}};
    product::person_torso(rider,torso,shirt,true);
    for(double side:{-1.,1.}) {
        limb({-.10,.93,side*.10},{.22,.65,side*.115},.074,trousers);
        limb({.22,.65,side*.115},{.03,.35,side*.115},.055,trousers);
        product::person_volume(rider,{.09,.34,side*.115},{.13,.045,.065},charcoal);
        limb({.04,1.23,side*.18},{.28,1.09,side*.20},.055,shirt);
        limb({.28,1.09,side*.20},{.40,.92,side*.13},.04,skin);
        product::person_volume(rider,{.40,.91,side*.13},{.04,.04,.05},skin);
    }
    product::person_volume(rider,{.09,1.40,0},{.06,.08,.06},skin);
    product::person_volume(rider,{.11,1.52,0},{.092,.13,.094},skin, {0,1,0},14,8);
    product::person_volume(rider,{.09,1.59,0},{.10,.075,.10},charcoal,{0,1,0},14,6);
    product::person_volume(rider,{.195,1.53,0},{.025,.027,.023},skin);
}
