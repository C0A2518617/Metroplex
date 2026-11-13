#pragma once

namespace batch_civic {

struct Surface {
    Color color;
    std::uint32_t material;
    std::uint32_t texture = 0U;
    float scale = .33F;
};

const Surface concrete{{.89F,.87F,.81F,1},authored_material_flags(.05F,.88F,0,34)};
const Surface stone{{.69F,.69F,.66F,1},authored_material_flags(.07F,.82F),1372U};
const Surface tile{{.88F,.80F,.70F,1},authored_material_flags(.08F,.81F,0,44)};
const Surface panel{{.92F,.93F,.90F,1},authored_material_flags(.08F,.81F),1382U};
const Surface pitched_roof{{.44F,.52F,.54F,1},authored_material_flags(.12F,.69F,0,31)};
const Surface roof{{.64F,.66F,.65F,1},authored_material_flags(.04F,.91F,0,32)};
const Surface asphalt{{.76F,.76F,.74F,1},authored_material_flags(.02F,.93F),1374U,.25F};
const Surface sidewalk{{.90F,.89F,.85F,1},authored_material_flags(.04F,.83F),1376U,.42F};
const Surface soil{{.93F,.90F,.82F,1},authored_material_flags(.02F,.97F),1384U,.25F};
const Surface grass{{.86F,.91F,.80F,1},authored_material_flags(.02F,.94F),1385U,.25F};
const Surface metal{{.35F,.39F,.40F,1},authored_material_flags(.22F,.63F)};
const Surface dark{{.105F,.129F,.14F,1},authored_material_flags(.06F,.83F)};
const Surface white{{.94F,.94F,.90F,1},authored_material_flags(.10F,.76F)};
const Surface blue{{.10F,.23F,.36F,1},authored_material_flags(.12F,.61F)};
const Surface teal{{.25F,.43F,.43F,1},authored_material_flags(.10F,.74F)};
const Surface red{{.72F,.115F,.075F,1},authored_material_flags(.13F,.60F)};
const Surface amber{{.81F,.64F,.24F,1},authored_material_flags(.06F,.75F)};
const Surface wood{{.57F,.39F,.24F,1},authored_material_flags(.05F,.84F,0,124)};
const Surface glass{{.43F,.55F,.60F,1},authored_material_flags(.43F,.31F,.08F,15)};
const Surface privacy{{.59F,.67F,.66F,1},authored_material_flags(.20F,.56F,.11F,15)};
const Surface net{{.48F,.52F,.49F,1},authored_material_flags(.13F,.81F)};

struct Rect {
    double x, z, width, depth;
    [[nodiscard]] double front() const { return z-depth*.5; }
    [[nodiscard]] double back() const { return z+depth*.5; }
    [[nodiscard]] double left() const { return x-width*.5; }
    [[nodiscard]] double right() const { return x+width*.5; }
};

struct Site {
    RoadRenderMesh& mesh;
    const civic::CivicFacility& f;
    double ground;
    bool preview, valid;

    [[nodiscard]] Color color(const Surface& surface) const {
        return tint(surface.color,preview,valid);
    }
    void texture_since(std::size_t first, std::uint32_t texture) const {
        if (!texture) return;
        for (; first<mesh.vertices.size(); ++first) mesh.vertices[first].authored_texture_id=texture;
    }
    void box(double x,double z,double w,double d,double y,double h,
        const Surface& surface) const {
        const auto first=mesh.vertices.size();
        append_authored_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,color(surface),
            surface.material,0U,surface.scale);
        texture_since(first,surface.texture);
    }
    void box(Rect rect,double y,double h,const Surface& surface) const {
        box(rect.x,rect.z,rect.width,rect.depth,y,h,surface);
    }
    void quad(std::array<LocalPoint,4> points,const Surface& surface,
        float u,float v,std::uint32_t metadata=0U) const {
        const auto first=mesh.vertices.size();
        for (auto& point : points) point[1]+=ground;
        append_authored_quad(mesh,f.x,f.z,f.rotation,points,color(surface),surface.material,metadata,u,v);
        texture_since(first,surface.texture);
    }
    void pole(double x,double z,double y,double height,double radius,const Surface& surface) const {
        append_authored_cylinder(mesh,f.x,f.z,f.rotation,x,z,radius,ground+y,height,8U,
            color(surface),surface.material);
    }
    void ground_patch(Rect rect,const Surface& surface,double y=.202) const {
        quad({{{rect.left(),y,rect.front()},{rect.right(),y,rect.front()},
               {rect.right(),y,rect.back()},{rect.left(),y,rect.back()}}},
            surface,static_cast<float>(rect.width)*surface.scale,static_cast<float>(rect.depth)*surface.scale);
    }
    void path(double x,double from,double to,double width,const Surface& surface=sidewalk) const {
        if (to>from) ground_patch({x,(from+to)*.5,width,to-from},surface,.222);
    }
    void tree(double x,double z,double scale=1.,bool cherry=false) const {
        const auto trunk=tint({.40F,.29F,.19F,1},preview,valid);
        const auto lower=tint(cherry ? Color{.62F,.33F,.40F,1} : Color{.23F,.37F,.22F,1},preview,valid);
        const auto upper=tint(cherry ? Color{.84F,.64F,.68F,1} : Color{.34F,.51F,.27F,1},preview,valid);
        if (!cherry) {
            append_low_poly_tree(mesh,f.x,f.z,f.rotation,x,z,ground+.198,scale,trunk,lower,upper,metal.material,metal.material);
            return;
        }
        const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
        const double px=f.x+x*c-z*sn,pz=f.z+x*sn+z*c;
        const auto seed=static_cast<std::uint64_t>(std::llround(px*100)) ^
            (static_cast<std::uint64_t>(std::llround(pz*100))*0x9E3779B97F4A7C15ULL);
        const auto semantics=mesh.structural_values.size();
        append_broadleaf_tree(mesh,px,ground+.198,pz,scale*2.88,scale*.82,seed,3U,lower,upper);
        mesh.structural_values.resize(semantics);
    }
    void sign(double x,double z,double y,double width,double height,std::uint32_t texture) const {
        box(x,z,width+.16,.12,y-.05,height+.1,dark);
        const auto c=std::cos(f.rotation),sn=std::sin(f.rotation);
        const double face_z=z-.065;
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        append_japanese_sign_face(mesh,f.x+x*c-face_z*sn,ground+y,f.z+x*sn+face_z*c,
            width,height,f.rotation+3.14159265358979323846,texture,color(white));
        mesh.indices.insert(mesh.indices.end(),{base+2,base+1,base,base+3,base+2,base});
    }
    void ribbon(double along,double face,double w,double y,double h,
        bool side,double direction,unsigned floor,unsigned bay,
        const Surface& material=glass) const {
        const auto p=[&](double offset,double up,double out)->LocalPoint {
            if (side) return {face+direction*out,y+up,along+direction*offset};
            return {along-direction*offset,y+up,face+direction*out};
        };
        const auto metadata=f.service==civic::CivicServiceType::Healthcare ?
            healthcare_window_metadata(floor,bay) :
            f.service==civic::CivicServiceType::Fire ? fire_window_metadata(floor,bay) :
            school_window_metadata(floor,bay);
        quad({p(-w*.5,0,.005),p(w*.5,0,.005),p(w*.5,h,.005),p(-w*.5,h,.005)},
            material,1,1,metadata);
        quad({p(-w*.5,-.08,0),p(-w*.5,-.08,.13),p(w*.5,-.08,.13),p(w*.5,-.08,0)},stone,1,1);
        for (const double offset : {-w*.5,0.,w*.5}) {
            quad({p(offset-.028,0,.016),p(offset+.028,0,.016),p(offset+.028,h,.016),p(offset-.028,h,.016)},
                metal,1,1);
        }
        for (const double up : {0.,h}) {
            quad({p(-w*.5,up-.03,.016),p(w*.5,up-.03,.016),p(w*.5,up+.03,.016),p(-w*.5,up+.03,.016)},
                metal,1,1);
        }
    }
    void edge(double from,double to,double cross,double height,bool side=false) const {
        if (to<=from) return;
        const auto run=[&](double along,double along_size,double bottom,double tall) {
            if (side) box(cross,along,.07,along_size,bottom,tall,metal);
            else box(along,cross,along_size,.07,bottom,tall,metal);
        };
        const int bays=std::max(1,static_cast<int>(std::ceil((to-from)/3.0)));
        for (int i=0; i<=bays; ++i) run(from+(to-from)*i/bays,.09,.19,height);
        for (const double fraction : {.22,.58,.98}) run((from+to)*.5,to-from,.19+height*fraction,.045);
    }
    void ball_stop(double from,double to,double cross,bool side=false) const {
        constexpr double height=5.9;
        edge(from,to,cross,height,side);
        const auto strip=[&](double a,double b,double bottom,double top) {
            const auto point=[&](double along,double y) -> LocalPoint {
                return side ? LocalPoint{cross,y,along} : LocalPoint{along,y,cross};
            };
            const auto p=point(a,bottom),q=point(b,bottom),r=point(b,top),t=point(a,top);
            quad({p,q,r,t},net,1,1);
            quad({q,p,t,r},net,1,1);
        };
        for (double y=.59;y<height;y+=.42) {
            strip(from,to,.19+y,.208+y);
        }
        for (double position=from+.48;position<to;position+=.48)
            strip(position-.009,position+.009,.19,height+.19);
    }
    void roof_details(Rect r,double y,const Surface& parapet) const {
        box(r,y,.17,roof);
        for (double side : {-1.,1.}) {
            box(r.x,r.z+side*(r.depth*.5-.09),r.width,.18,y+.17,.42,parapet);
            box(r.x+side*(r.width*.5-.09),r.z,.18,r.depth-.36,y+.17,.42,parapet);
        }
        if (r.width<4 || r.depth<4) return;
        box(r.x-r.width*.27,r.z+r.depth*.22,2.05,1.55,y+.17,1.2,concrete);
        box(r.x-r.width*.27,r.z+r.depth*.22,2.14,1.64,y+1.37,.13,roof);
        equipment(r.x+r.width*.28,r.z+r.depth*.22,y+.17);
    }
    void equipment(double x,double z,double y) const {
        box(x,z,1.95,1.45,y,.14,stone);
        box(x,z,1.68,1.22,y+.14,.66,panel);
        for (int blade=0;blade<5;++blade)
            box(x,z-.625,1.42,.035,y+.21+blade*.108,.035,metal);
        box(x-.9,z,.14,.86,y+.16,.19,metal);
    }
    void wing(Rect r,unsigned floors,double storey,double base,const Surface& wall,
        double pitch,bool glazed_ground=true) const {
        box(r,base,floors*storey,wall);
        for (unsigned floor=0;floor<floors;++floor) {
            const double y=base+floor*storey;
            if (floor) {
                for (const double sign : {-1.,1.}) {
                    box(r.x,r.z+sign*r.depth*.5,r.width,.17,y-.11,.22,stone);
                    box(r.x+sign*r.width*.5,r.z,.17,r.depth,y-.11,.22,stone);
                }
            }
            if (floor==0 && !glazed_ground) continue;
            for (const double sign : {-1.,1.}) {
                const int front_bays=std::max(1,static_cast<int>(r.width/pitch));
                const int side_bays=std::max(1,static_cast<int>(r.depth/(pitch*1.25)));
                for (int i=0;i<front_bays;++i) {
                    const double spacing=r.width/front_bays;
                    ribbon(r.left()+spacing*(i+.5),r.z+sign*r.depth*.5,spacing*.66,y+.86,storey*.48,
                        false,sign,floor,static_cast<unsigned>(i));
                }
                for (int i=0;i<side_bays;++i) {
                    const double spacing=r.depth/side_bays;
                    ribbon(r.front()+spacing*(i+.5),r.x+sign*r.width*.5,spacing*.50,y+.86,storey*.46,
                        true,sign,floor,static_cast<unsigned>(i+9));
                }
            }
        }
    }
    void entry(double x,double front,double width,double reach,const Surface& cap=stone) const {
        constexpr double y=.19;
        box(x,front-.055,width,.14,y,2.72,dark);
        // Set the glass back from the reveal and add a shallow mullion/door pull.
        ribbon(x,front-.133,width*.87,y+.06,2.45,false,-1,0,2);
        for (double side : {-1.,1.}) {
            box(x+side*width*.49,front-.13,.08,.20,y,2.73,metal);
            box(x+side*.12,front-.168,.035,.055,y+1.01,.38,metal);
        }
        box(x,front-.12,width,.21,y+2.69,.09,metal);
        box(x,front-reach*.5,width+1.2,reach,3.05,.27,cap);
        for (const double side : {-1.,1.})
            box(x+side*(width*.5+.45),front-reach+.22,.18,.20,y,3.05-y,metal);
        ground_patch({x,front-reach*.5,width+.7,reach},sidewalk,.233);
    }
    void sliding_entry(double x,double front,double width,double reach,const Surface& cap=stone) const {
        constexpr double y=.19;
        box(x,front-.055,width,.14,y,2.72,dark);
        ribbon(x,front-.145,width*.94,y+.07,2.41,false,-1,0,2,privacy);
        box(x,front-.16,width+.23,.20,y+2.48,.15,metal);
        box(x,front-.16,width+.23,.15,y+.025,.035,metal);
        for (double side : {-1.,1.})
            box(x+side*(width*.5+.45),front-reach+.22,.18,.20,y,3.05-y,metal);
        box(x,front-reach*.5,width+1.2,reach,3.05,.27,cap);
        ground_patch({x,front-reach*.5,width+.7,reach},sidewalk,.233);
    }
    void shutters(double x,double face,double width,double height,double opening) const {
        box(x,face,width+.15,.14,.19,.13,stone);
        box(x,face,width+.26,.22,height+.16,.34,dark);
        box(x,face-.05,width,.08,opening,height+.17-opening,metal);
        for (double y=opening+.22;y<height+.13;y+=.29)
            box(x,face-.10,width,.026,y,.029,stone);
        for (const double side : {-1.,1.})
            box(x+side*(width*.5+.03),face-.1,.07,.085,.19,height,stone);
    }
    void bollards(double x,double z,double step,unsigned count) const {
        for (unsigned i=0;i<count;++i) {
            const double p=x+i*step;
            pole(p,z,.194,.78,.061,metal);
            pole(p,z,.74,.09,.063,amber);
        }
    }
    void bench(double x,double z) const {
        box(x,z,1.76,.42,.62,.065,wood);
        box(x,z+.17,1.76,.065,.77,.29,wood);
        for (const double side : {-1.,1.}) {
            box(x+side*.67,z,.09,.36,.19,.43,metal);
            box(x+side*.67,z+.18,.08,.07,.60,.45,metal);
        }
    }
    void bicycle(double x,double z) const {
        const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
        mesh.structural_values.resize(mesh.vertices.size(),0U);
        const auto first=mesh.vertices.size();
        append_reviewed_bicycle_geometry(mesh,f.x+x*c-z*sn,ground+.198,f.z+x*sn+z*c,
            f.rotation+1.57079632679489661923);
        if (preview) for (auto i=first;i<mesh.vertices.size();++i) {
            auto& vertex=mesh.vertices[i];
            const auto t=tint({vertex.color[0],vertex.color[1],vertex.color[2],vertex.color[3]},true,valid);
            std::copy(t.begin(),t.end(),vertex.color);
        }
    }
    void lamp(double x,double z,double height=4.6) const {
        pole(x,z,.19,height,.075,metal);
        box(x,z-.25,.16,.58,.19+height-.02,.12,metal);
        box(x,z-.48,.27,.34,.19+height-.075,.07,white);
    }
    void bay_lines(double left,double z,unsigned count,double span=2.75,double length=5.4) const {
        for (unsigned i=0;i<=count;++i)
            ground_patch({left+span*i,z,.08,length},white,.252);
    }
};
}
