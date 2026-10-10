#include "engine/assets/court_residences.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace metroplex::assets::court_residences {
namespace {
constexpr float pitch=3.10F, ground=.18F;
enum Mat : std::uint16_t {Wall,Tile,Slab,Metal,Glass,Linen,Oak,Roof,Paving,Soil,Leaf,Equipment,Light};
struct Author {
    AssetDocument d;
    bool far;
    Author(std::size_t slot,bool distant):far(distant) {
        const auto it=std::find(indices.begin(),indices.end(),slot);
        if(it==indices.end())throw std::invalid_argument("Unknown court residence slot");
        const auto n=static_cast<std::size_t>(it-indices.begin());
        d.id=id(slot); d.name=slot==64?"Parkside Long Residence":slot==65?"Station Courtyard Residence":"Sora Terrace Residence";
        d.provenance="Metroplex residential court v2; original metre-authored Japanese apartment plans; local construction reference, no photo claim";
        d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::High,3,
            static_cast<float>(footprints[n][0]),static_cast<float>(footprints[n][1]),static_cast<float>(footprints[n][0]),1,1,"japan"};
        const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
            d.materials.push_back({name,texture,.03F,rough,0,color,2});
        };
        material("Warm white precast apartment wall","wall_precast_concrete_cool_03",{.88F,.88F,.85F,1});
        material("Muted warm small format exterior tile","wall_brick_narrow_warm_03",{.61F,.58F,.52F,1});
        material("Pale concrete slab edges and balcony parapets","wall_mortar_light_01",{.76F,.77F,.75F,1});
        material("Graphite aluminum frames coping and drains","",{.18F,.20F,.21F,1},.4F);
        material("Architectural clear glazing","",{.23F,.32F,.34F,.24F},.18F);
        d.materials[Glass].reflectivity=.30F;
        material("Quiet interior curtain backing","",{.48F,.46F,.41F,1});
        material("Apartment oak entrance doors","japan_house_refine_door_oak_v01",{.45F,.34F,.23F,1});
        material("Waterproof roof and terrace membrane","roof_waterproof_japan_02",{.40F,.43F,.43F,1});
        d.materials[Roof].texture_scale_m=4.F;
        material("Concrete entrance and courtyard paving","wall_mortar_light_01",{.61F,.63F,.61F,1});
        material("Landscape gravel soil","ground_gravel_mixed_01",{.24F,.25F,.22F,1});
        material("Court planting foliage","",{.25F,.37F,.20F,1});
        material("Domestic equipment enamel","",{.71F,.73F,.70F,1});
        material("Small warm entrance lamps","",{.96F,.79F,.48F,1});
        d.materials[Light].emission=.40F;
        if(slot==80) {d.materials[Wall].base_color={.93F,.94F,.92F,1};d.materials[Tile].texture="wall_siding_masonry_white_01";d.materials[Tile].base_color={.65F,.69F,.70F,1};}
    }
    AssetObject& box(std::string name,float x,float y,float z,float w,float h,float depth,Mat mat) {
        AssetObject o;o.name=std::move(name);o.position={x,y,z};o.dimensions={w,h,depth};o.face_materials.fill(mat);
        d.objects.push_back(std::move(o));return d.objects.back();
    }
    void repeat(unsigned nx,unsigned ny,unsigned nz,float dx,float dy,float dz) {
        auto& o=d.objects.back();o.array_count={nx,ny,nz};o.array_spacing={dx,dy,dz};
    }
    void face(std::string name,float u,float y,float fixed,float w,float h,float thick,Mat mat,bool side,
        unsigned nx=1,unsigned ny=1,float dx=0,float dy=pitch) {
        box(std::move(name),side?fixed:u,y,side?u:fixed,side?thick:w,h,side?w:thick,mat);
        repeat(side?1:nx,ny,side?nx:1,side?0:dx,dy,side?dx:0);
    }
    void skin(float outward,bool side) {
        auto& o=d.objects.back();
        const float w=o.dimensions[side?2:0],h=o.dimensions[1];
        o.kind=AssetObjectKind::Plane;
        o.dimensions=side?std::array<float,3>{h,.01F,w}:std::array<float,3>{w,.01F,h};
        o.rotation_degrees=side?std::array<float,3>{0,0,-90.F*outward}:std::array<float,3>{90.F*outward,0,0};
    }
    // The wall is actually missing at every aperture. Full-height piers sit
    // 12 mm proud of continuous spandrels, avoiding coincident front faces.
    void facade(const std::string& name,float u,float base,float fixed,float width,unsigned floors,unsigned bays,
        bool side,float outward,Mat mat,bool tall=false,bool doors=false) {
        const bool mixedEntry=name=="Station inner courtyard sliders";
        const float step=width/static_cast<float>(bays),opening=doors?1.12F:tall?2.70F:1.55F;
        const float sill=name=="Core front recessed lobby aperture"?0.F:mixedEntry?.02F:doors?.04F:tall?.16F:.92F, h=doors?2.18F:tall?2.18F:1.40F;
        const float full=static_cast<float>(floors)*pitch, gap=step-opening;
        for(float sign:{-1.F,1.F})
            face(name+" end pier",u+sign*(width*.5F-gap*.25F),base+full*.5F,fixed+outward*.012F,gap*.5F,full,.23F,mat,side);
        if(bays>1)face(name+" dwelling piers",u-width*.5F+step,base+full*.5F,fixed+outward*.012F,gap,full,.23F,mat,side,bays-1,1,step);
        if(sill>.01F) {face(name+" ground sill band",u,base+sill*.5F,fixed+(far?outward*.11F:0),width,sill,.22F,mat,side);if(far)skin(outward,side);}
        if(floors>1) {face(name+" interstorey spandrel",u,base+sill+h+(pitch-h)*.5F,fixed+(far?outward*.11F:0),width,pitch-h,.22F,mat,side,1,floors-1);if(far)skin(outward,side);}
        const float cap=pitch-sill-h;
        face(name+" roof head band",u,base+full-cap*.5F,fixed+(far?outward*.11F:0),width,cap,.22F,mat,side);if(far)skin(outward,side);
        const float first=u-width*.5F+step*.5F;
        if(mixedEntry) {
            face("Station courtyard apartment front door",first-.80F,base+sill+h*.5F,fixed-outward*.035F,1.0F,h-.08F,.03F,Oak,side,bays,floors,step);
            if(far)skin(outward,side);
            face("Station courtyard separate living glazing",first+.54F,base+sill+h*.5F,fixed-outward*.04F,1.52F,h-.08F,.03F,Glass,side,bays,floors,step);skin(outward,side);
            if(far)return;
            face("Domestic station separate living curtain",first+.54F,base+sill+h*.5F,fixed-outward*.24F,1.48F,h-.12F,.025F,Linen,side,bays,floors,step);skin(outward,side);
            face("Domestic station door glazing division jamb",first-.26F,base+sill+h*.5F,fixed+outward*.035F,.055F,h,.085F,Metal,side,bays,floors,step);
            face("Domestic station apartment entry pull",first-.40F,base+1.02F,fixed+outward*.08F,.028F,.22F,.04F,Metal,side,bays,floors,step);
        } else if(far) {
            // Recessed panes remain behind the real holes and are hidden by
            // the opaque piers, preserving the exact window/door rhythm.
            face(name+(doors?" recessed doors":" recessed glazing"),u,base+sill+h*.5F,fixed-outward*.04F,width-.12F,h,.035F,doors?Oak:Glass,side,1,floors);
            skin(outward,side);
            return;
        }
        if(!mixedEntry) {
            face(name+(doors?" individual entry doors":" apartment glazing"),first,base+sill+h*.5F,fixed-outward*.035F,opening-.08F,h-.08F,.03F,doors?Oak:Glass,side,bays,floors,step);
            if(!doors)skin(outward,side);
            if(!doors && name!="Core front recessed lobby aperture") {face("Domestic "+name+" quiet curtain recess",first,base+sill+h*.5F,fixed-outward*.24F,opening-.14F,h-.12F,.025F,Linen,side,bays,floors,step);skin(outward,side);}
        }
        for(float sign:{-1.F,1.F}) {
            face("Domestic "+name+" frame jamb",first+sign*(opening-.045F)*.5F,base+sill+h*.5F,fixed+outward*.035F,.045F,h,.085F,Metal,side,bays,floors,step);
            face("Domestic "+name+" frame head sill",first,base+sill+(sign>0?h-.0225F:.0225F),fixed+outward*.035F,opening-.09F,.045F,.085F,Metal,side,bays,floors,step);
        }
        if(!doors && tall && !mixedEntry)face("Domestic "+name+" meeting stile",first,base+sill+h*.5F,fixed+outward*.045F,.032F,h-.09F,.07F,Metal,side,bays,floors,step);
        else if(doors)face("Domestic "+name+" door pull",first+.38F,base+1.02F,fixed+outward*.08F,.028F,.22F,.04F,Metal,side,bays,floors,step);
    }
    void balcony(const std::string& name,float u,float base,float fixed,float width,unsigned floors,unsigned bays,bool side,float out,bool glass=false,float depth=1.75F) {
        const bool shared=name.find("gallery")!=std::string::npos || name.find("access")!=std::string::npos || name.find("circulation")!=std::string::npos;
        const bool courtBridge=name=="Station courtyard access balcony",soraBridge=name=="Sora inner circulation gallery";
        const float gapLo=courtBridge?-4.90F:soraBridge?.30F:0.F,gapHi=courtBridge?-1.55F:soraBridge?1.54F:0.F;
        face(name+" supported deck",u,base-.07F,fixed+out*depth*.5F,width,.18F,depth,Slab,side,1,floors);
        const auto guard=[&](float lo,float hi) {
            if(hi-lo<.02F)return;
            face(name+" parapet",(lo+hi)*.5F,base+.53F,fixed+out*(depth-.075F),hi-lo,glass?.96F:.98F,glass?.04F:.13F,glass?Glass:Wall,side,1,floors);
            if(far)skin(out,side);
            if(!far)face(name+" continuous handrail",(lo+hi)*.5F,base+1.055F,fixed+out*(depth-.075F),hi-lo,.055F,.16F,Metal,side,1,floors);
        };
        if(courtBridge || soraBridge) {guard(u-width*.5F,gapLo);guard(gapHi,u+width*.5F);}else guard(u-width*.5F,u+width*.5F);
        for(float sign:{-1.F,1.F}) {
            if((soraBridge && sign<0) || (name=="Park rear access gallery" && sign*u<0))continue;
            face(name+" end return",u+sign*(width*.5F-.055F),base+.53F,fixed+out*depth*.5F,.11F,1.0F,depth,Slab,side,1,floors);if(far)skin(sign,!side);
        }
        if(!far) {
            const float step=width/static_cast<float>(bays);
            if(bays>1 && !shared)face("Domestic "+name+" privacy escape partitions",u-width*.5F+step,base+1.03F,fixed+out*.83F,.06F,1.90F,1.43F,Equipment,side,bays-1,floors,step);
            if(courtBridge || soraBridge) {
                for(unsigned i=0;i<=bays;++i) {
                    const float at=u-width*.5F+.12F+static_cast<float>(i)*(width-.24F)/static_cast<float>(bays);
                    if(at>gapLo && at<gapHi)continue;
                    face("Domestic "+name+" rail support posts",at,base+.54F,fixed+out*(depth-.075F),.045F,1.03F,.08F,Metal,side,1,floors);
                }
            } else face("Domestic "+name+" rail support posts",u-width*.5F+.12F,base+.54F,fixed+out*(depth-.075F),.045F,1.03F,.08F,Metal,side,bays+1,floors,(width-.24F)/static_cast<float>(bays));
        }
    }
    void floor_roof(const std::string& name,float x,float z,float w,float depth,unsigned floors,float base=ground,bool parapets=true) {
        box(name+" concrete floor plates",x,base-.09F,z,w,.18F,depth,Slab);repeat(1,floors,1,0,pitch,0);
        const float top=base+pitch*static_cast<float>(floors);
        box(name+" waterproof roof",x,top,z,w+.08F,.18F,depth+.08F,Roof);
        if(!parapets)return;
        for(float s:{-1.F,1.F}) {
            box(name+" roof parapet long",x,top+.28F,z+s*depth*.5F,w,.42F,.14F,Wall);
            box(name+" roof parapet return",x+s*w*.5F,top+.28F,z,.14F,.42F,depth,Wall);
            if(!far) {
                box("Domestic "+name+" long coping",x,top+.505F,z+s*depth*.5F,w+.14F,.035F,.20F,Metal);
                box("Domestic "+name+" return coping",x+s*w*.5F,top+.505F,z,.20F,.035F,depth+.14F,Metal);
            }
        }
    }
    void core(float x,float z,unsigned floors) {
        const float height=pitch*static_cast<float>(floors),top=ground+height;
        // 1.25 m side passage connects front landings to the rear access
        // gallery; no full floor plate is allowed across either stair flight.
        box("Core continuous left gallery floors",x-1.57F,ground-.08F,z,1.25F,.16F,7.85F,Slab);repeat(1,floors,1,0,pitch,0);
        box("Core front landing and lobby",x,ground-.08F,z+3.045F,4.40F,.16F,1.89F,Slab);repeat(1,floors,1,0,pitch,0);
        box("Core rear lift lobby floors",x-1.35F,ground-.08F,z-3.10F,1.68F,.16F,1.80F,Slab);repeat(1,floors,1,0,pitch,0);
        for(float sign:{-1.F,1.F})box("Core full height supporting wall",x+sign*2.28F,ground+height*.5F,z,.22F,height,8,Tile);
        facade("Core front recessed lobby aperture",x,ground,z+4,4.56F,floors,1,false,1,Tile,true);
        facade("Core rear entry",x-1.50F,ground,z-4,1.52F,floors,1,false,-1,Tile,false,true);
        box("Core lift shaft rear wall",x+.72F,ground+height*.5F,z-3.93F,2.9F,height,.22F,Tile);
        box("Core enclosed lift shaft",x+.69F,ground+height*.5F,z-2.73F,2.75F,height,2.20F,Tile);
        if(!far) {
            box("Domestic core lift doors",x-.708F,ground+1.12F,z-2.8F,.035F,2.15F,1.12F,Metal);repeat(1,floors,1,0,pitch,0);
            // Eighteen 172 mm risers. The two flights occupy separate lanes;
            // successive flights have 3.1 m vertical spacing / 2.94 m clear.
            for(unsigned k=0;k<9;++k) {
                const float rise=pitch/18.F;
                box("Domestic core ascending stair tread",x,ground+rise*static_cast<float>(k+1)-.055F,z+1.98F-.26F*static_cast<float>(k),1.13F,.11F,.27F,Slab);repeat(1,floors-1,1,0,pitch,0);
                box("Domestic core return stair tread",x+1.27F,ground+pitch*.5F+rise*static_cast<float>(k+1)-.055F,z-.10F+.26F*static_cast<float>(k),1.13F,.11F,.27F,Slab);repeat(1,floors-1,1,0,pitch,0);
            }
            box("Domestic core halfway landing",x+.635F,ground+pitch*.5F-.07F,z-.87F,2.40F,.14F,1.26F,Slab);repeat(1,floors-1,1,0,pitch,0);
            for(unsigned flight=0;flight<2;++flight) {
                const float cx=x+1.27F*static_cast<float>(flight);
                for(float s:{-1.F,1.F}) {
                    auto& beam=box("Domestic core sloping stair stringer",cx+s*.535F,ground+.72F+pitch*.5F*static_cast<float>(flight),z+.94F,.08F,.19F,2.78F,Slab);
                    beam.rotation_degrees[0]=flight==0?33.5F:-33.5F;repeat(1,floors-1,1,0,pitch,0);
                    auto& rail=box("Domestic core stair handrail",cx+s*.56F,ground+1.72F+pitch*.5F*static_cast<float>(flight),z+.94F,.035F,.045F,2.78F,Metal);
                    rail.rotation_degrees[0]=flight==0?33.5F:-33.5F;repeat(1,floors-1,1,0,pitch,0);
                }
            }
        }
        box("Core waterproof roof slab",x,top+.06F,z,4.78F,.24F,8.18F,Roof);
        box("Core elevator overrun",x+.55F,top+.60F,z-2.75F,2.65F,1.05F,2.2F,Tile);
        box("Core overrun metal cap",x+.55F,top+1.16F,z-2.75F,2.85F,.10F,2.4F,Metal);
    }
    void drain(float x,float z,float height) {
        box("Domestic vertical rainwater leader",x,height*.5F+.12F,z,.085F,height,.085F,Metal);
        box("Domestic rainwater drain shoe",x,.15F,z+.12F,.11F,.12F,.34F,Metal);
    }
    void planter(float x,float z,float w,float depth) {
        box("Landscape planted bed",x,.21F,z,w,.32F,depth,Slab);
        box("Landscape exposed planting soil",x,.38F,z,w-.12F,.035F,depth-.12F,Soil);
        box("Landscape low mixed hedge",x,.70F,z,w-.24F,.58F,depth-.24F,Leaf);
    }
    void tree(float x,float z) {
        box("Court tree supported trunk",x,1.40F,z,.15F,2.55F,.15F,Oak);
        auto& crown=box("Court tree layered crown",x,2.64F,z,1.65F,1.70F,1.65F,Leaf);
        crown.kind=AssetObjectKind::Sphere;crown.segments=6;
    }
    void site(float w,float depth) {
        box("Complete site gravel ground",0,.035F,0,w-.06F,.07F,depth-.06F,Soil);
        box("Complete site continuous pavement",0,.095F,0,w-.32F,.05F,depth-.32F,Paving);
    }
    void living(float x,float z,unsigned floors,bool side=false) {
        if(far)return;
        // Equipment is against an unpierced party-wall end, clear of glazing.
        face("Domestic wall side heat pump brackets",x,ground+.28F,z,.90F,.06F,.55F,Metal,side,1,floors);
        face("Domestic balcony outdoor heat pump",x,ground+.58F,z,.78F,.54F,.34F,Equipment,side,1,floors);
        face("Domestic heat pump ventilation face",x,ground+.59F,z+.18F,.52F,.35F,.025F,Metal,side,1,floors);
        face("Domestic heat pump service pipe",x+.43F,ground+.85F,z,.04F,1.25F,.04F,Metal,side,1,floors);
    }
    AssetDocument finish() {
        // Coalesce exact editable repetitions across opposite wings / setback
        // stages. This reduces document objects, never expanded mesh budgets.
        const auto close=[](float x,float y){return std::abs(x-y)<.0001F;};
        for(std::size_t i=0;i<d.objects.size();++i)for(std::size_t j=i+1;j<d.objects.size();) {
            auto& p=d.objects[i];auto& q=d.objects[j];bool merged=false;
            bool match=p.name==q.name && p.kind==q.kind && p.face_materials==q.face_materials && p.segments==q.segments;
            for(unsigned k=0;k<3;++k)match=match && close(p.dimensions[k],q.dimensions[k]) && close(p.rotation_degrees[k],q.rotation_degrees[k]);
            if(match)for(unsigned axis=0;axis<3 && !merged;++axis) {
                bool same=true;
                for(unsigned k=0;k<3;++k)if(k!=axis)same=same && close(p.position[k],q.position[k]) && p.array_count[k]==q.array_count[k] && (p.array_count[k]==1 || close(p.array_spacing[k],q.array_spacing[k]));
                if(!same)continue;
                const float spacing=p.array_count[axis]>1?p.array_spacing[axis]:q.array_count[axis]>1?q.array_spacing[axis]:std::abs(p.position[axis]-q.position[axis]);
                if(spacing<.001F || (p.array_count[axis]>1 && q.array_count[axis]>1 && !close(p.array_spacing[axis],q.array_spacing[axis])))continue;
                if(close(p.position[axis]+spacing*static_cast<float>(p.array_count[axis]),q.position[axis]) || close(q.position[axis]+spacing*static_cast<float>(q.array_count[axis]),p.position[axis])) {
                    p.position[axis]=std::min(p.position[axis],q.position[axis]);p.array_spacing[axis]=spacing;p.array_count[axis]+=q.array_count[axis];merged=true;
                }
            }
            if(merged)d.objects.erase(d.objects.begin()+static_cast<std::ptrdiff_t>(j));else ++j;
        }
        for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
        return std::move(d);
    }
};

AssetDocument make(std::size_t slot,bool far) {
    Author a(slot,far);
    if(slot==64) {
        constexpr unsigned floors=8;
        a.site(28,18);
        a.core(0,-.35F,floors);
        for(float s:{-1.F,1.F}) {
            const float x=s*7.66F;
            a.floor_roof("Park family wing",x,-1.05F,10.55F,8.10F,floors);
            a.facade("Park living room sliders",x,ground,3.0F,10.55F,floors,2,false,1,Wall,true);
            a.facade("Park rear apartment entrances",x,ground,-5.10F,10.55F,floors,2,false,-1,Tile,false,true);
            a.facade("Park end bedroom windows",-1.05F,ground,s*12.935F,8.10F,floors,2,true,s,Wall);
            a.balcony("Park continuous family balcony",x,ground,3.04F,10.55F,floors,2,false,1);
            a.balcony("Park rear access gallery",x,ground,-5.15F,10.55F,floors,2,false,-1,false,1.45F);
            a.box("Park wing inner party wall",s*2.43F,ground+pitch*4,-1.05F,.18F,pitch*8,8.10F,Wall);
            a.planter(s*8.4F,7.3F,8.20F,1.40F);a.tree(s*11.7F,6.8F);
            if(!far) {
                a.drain(s*12.75F,4.76F,pitch*8);
                a.living(s*12.3F,3.55F,floors);
                a.box("Domestic park balcony drying rail",s*7.2F,ground+1.92F,4.11F,1.50F,.035F,.035F,Metal);a.repeat(1,4,1,0,pitch*2,0);
            }
        }
        a.box("Park continuous rear cross gallery",0,ground-.06F,-5.25F,5.0F,.18F,2.10F,Slab);a.repeat(1,floors,1,0,pitch,0);
        a.box("Park rear cross gallery outer guard",0,ground+.54F,-6.24F,5.0F,1.04F,.12F,Wall);a.repeat(1,floors,1,0,pitch,0);
        a.box("Park entrance level approach",0,.15F,6.15F,3.10F,.06F,5.50F,Paving);
        a.box("Park main entrance canopy",0,2.87F,4.68F,4.05F,.16F,2.30F,Slab);
        for(float s:{-1.F,1.F})a.box("Park canopy support",s*1.94F,1.47F,5.63F,.12F,2.77F,.12F,Metal);
        a.box("Park entry wall address plaque",1.45F,1.55F,3.79F,.75F,.24F,.04F,Metal);
        a.box("Park rear service enclosure",10.50F,1.03F,-7.58F,3.40F,1.81F,1.15F,Tile);
        a.box("Park service enclosure roof",10.50F,1.98F,-7.58F,3.6F,.10F,1.35F,Metal);
        if(!far) {
            a.box("Domestic park mailbox group",-1.74F,1.12F,3.88F,.82F,.60F,.18F,Equipment);
            a.box("Domestic park entry lamp",1.55F,2.40F,3.82F,.20F,.13F,.11F,Light);
            a.box("Domestic park garden seat",-5.1F,.56F,6.12F,1.8F,.12F,.45F,Oak);
            a.box("Domestic park bench legs",-5.80F,.34F,6.12F,.09F,.40F,.37F,Metal);a.repeat(2,1,1,1.4F,0,0);
        }
    } else if(slot==65) {
        constexpr unsigned floors=8;
        a.site(24,24);
        a.core(0,-7.10F,floors);
        for(float s:{-1.F,1.F}) {
            const float x=s*8.30F;
            a.floor_roof("Station courtyard side wing",x,0,5.50F,19.0F,floors);
            a.facade("Station quiet street bedroom windows",0,ground,s*11.05F,19.0F,floors,3,true,s,Tile);
            a.facade("Station inner courtyard sliders",0,ground,s*5.55F,19.0F,floors,3,true,-s,Wall,true);
            a.facade("Station street end windows",x,ground,9.50F,5.5F,floors,1,false,1,Tile);
            a.facade("Station rear noise side windows",x,ground,-9.50F,5.5F,floors,1,false,-1,Tile);
            a.balcony("Station courtyard access balcony",0,ground,s*5.50F,19.0F,floors,3,true,-s,false,1.65F);
            a.floor_roof("Station rear service return",s*3.96F,-10.30F,3.12F,1.6F,floors);
            a.facade("Station rear return punched window",s*3.96F,ground,-11.10F,3.12F,floors,1,false,-1,Tile);
            a.facade("Station court service return window",s*3.96F,ground,-9.50F,3.12F,floors,1,false,1,Wall);
            a.box("Station service return end enclosure",s*5.48F,ground+pitch*4,-10.30F,.16F,pitch*8,1.60F,Tile);
            a.box("Station balcony to lift landing",s*3.47F,ground-.06F,-3.225F,2.55F,.18F,3.35F,Slab);a.repeat(1,floors,1,0,pitch,0);
            a.box("Station lobby bridge front guard",s*3.47F,ground+.54F,-1.61F,2.55F,1.04F,.10F,Wall);a.repeat(1,floors,1,0,pitch,0);
            a.box("Station lobby bridge rear guard",s*3.47F,ground+.54F,-4.91F,2.55F,1.04F,.10F,Wall);a.repeat(1,floors,1,0,pitch,0);
            a.planter(s*2.68F,6.7F,1.35F,4.30F);a.tree(s*2.7F,5.60F);
            if(!far) {a.drain(s*5.66F,9.34F,pitch*8);a.living(s*9.90F,9.70F,floors);}
        }
        a.box("Station core front cross landing",0,ground-.06F,-2.325F,4.40F,.18F,1.55F,Slab);a.repeat(1,floors,1,0,pitch,0);
        a.box("Station upper front cross landing guard",0,ground+pitch+.54F,-1.61F,4.40F,1.04F,.10F,Wall);a.repeat(1,floors-1,1,0,pitch,0);
        a.box("Station open courtyard paving",0,.15F,2.7F,7.60F,.06F,16.60F,Paving);
        a.box("Station gate to lobby continuous walkway",0,.177F,4.35F,2.70F,.014F,14.70F,Slab);
        for(float s:{-1.F,1.F}) {
            a.box("Station gate tiled pier",s*2.2F,1.39F,10.35F,.48F,2.55F,.60F,Tile);
            a.box("Station low front boundary",s*7.36F,.66F,10.8F,7.40F,1.06F,.22F,Tile);
        }
        a.box("Station entry open gate canopy",0,2.75F,10.35F,4.95F,.15F,1.45F,Metal);
        a.box("Station sheltered lobby canopy",0,2.84F,-2.38F,4.6F,.16F,1.5F,Slab);
        a.box("Station screened refuse enclosure",-8.40F,1.15F,10.55F,3.80F,2.0F,1.50F,Tile);
        a.box("Station refuse shelter cap",-8.40F,2.20F,10.55F,4.0F,.10F,1.70F,Metal);
        if(!far) {
            a.box("Domestic station refuse ventilated door",-8.40F,1.09F,11.32F,3.35F,1.7F,.045F,Metal);
            a.box("Domestic station gate intercom",1.94F,1.38F,10.63F,.14F,.24F,.045F,Equipment);
            a.box("Domestic station lobby mailboxes",-1.80F,1.34F,-2.94F,.70F,.80F,.14F,Equipment);
            a.box("Domestic station courtyard bench",2.65F,.54F,2.9F,1.80F,.12F,.46F,Oak);
            a.box("Domestic station bench supports",1.98F,.34F,2.9F,.1F,.36F,.40F,Metal);a.repeat(2,1,1,1.34F,0,0);
        }
    } else {
        constexpr unsigned floors=11;
        a.site(24,22);
        a.core(0,-3.70F,floors);
        for(float s:{-1.F,1.F}) {
            const float x=s*6.52F;
            const std::array<unsigned,3> counts{4,4,3};
            unsigned first=0;
            for(unsigned stage=0;stage<3;++stage) {
                const float front=6.15F-static_cast<float>(stage)*(s<0?2.15F:1.65F);
                const float back=-8.15F;
                const float depth=front-back,cz=(front+back)*.5F;
                const float base=ground+pitch*static_cast<float>(first);
                const float width=stage==2?6.25F:8.22F;
                const float cx=stage==2?x-s*.985F:x;
                a.floor_roof("Sora inhabited terrace wing",cx,cz,width,depth,counts[stage],base,stage==2);
                a.facade("Sora terrace room sliders",cx,base,front,width,counts[stage],stage==2?1:2,false,1,Wall,true);
                a.facade("Sora rear bedroom openings",cx,base,back,width,counts[stage],stage==2?1:2,false,-1,Tile);
                a.facade("Sora outer side bedroom apertures",cz,base,cx+s*width*.5F,depth,counts[stage],2,true,s,Wall);
                const float galleryLength=front-.30F,galleryCenter=(front+.30F)*.5F;
                a.facade("Sora inner gallery entrances",galleryCenter,base,cx-s*width*.5F,galleryLength,counts[stage],stage==2?1:2,true,-s,Tile,false,true);
                a.box("Sora core abutting inner party wall",cx-s*width*.5F,base+pitch*static_cast<float>(counts[stage])*.5F,-3.925F,.20F,pitch*static_cast<float>(counts[stage]),8.45F,Tile);
                a.balcony("Sora front room balcony",cx,base+(stage>0?pitch:0.F),front+.03F,width,counts[stage]-(stage>0?1U:0U),stage==2?1:2,false,1,stage==1,1.62F);
                // Galleries occupy the open sky slot in front of the core;
                // they never run through the lift shaft or stair flights.
                a.balcony("Sora inner circulation gallery",galleryCenter,base,cx-s*width*.5F-.03F*s,galleryLength,counts[stage],stage==2?1:2,true,-s,false,1.22F);
                if(stage>0) {
                    const float oldfront=6.15F-static_cast<float>(stage-1)*(s<0?2.15F:1.65F);
                    const float terraceDepth=oldfront-front+1.65F;
                    a.box("Sora setback terrace structural slab",x,base-.03F,front+terraceDepth*.5F,8.22F,.20F,terraceDepth,Slab);
                    a.box("Sora usable setback terrace paving",x,base+.105F,front+terraceDepth*.5F,8.22F,.07F,terraceDepth, Paving);
                    a.box("Sora setback terrace front guard",x,base+.65F,oldfront+1.58F,8.22F,1.02F,.10F,stage==1?Glass:Wall);
                    a.box("Sora setback terrace cap",x,base+1.18F,oldfront+1.58F,8.22F,.05F,.12F,Metal);
                    for(float end:{-1.F,1.F})a.box("Sora setback terrace side guard",x+end*4.06F,base+.65F,front+terraceDepth*.5F,.10F,1.02F,terraceDepth,Wall);
                    if(stage==2) {
                        a.box("Sora upper setback service ledge parapet",s*10.56F,base+.42F,cz,.14F,.72F,depth,Wall);
                        if(!far)a.box("Domestic Sora service ledge coping",s*10.56F,base+.80F,cz,.20F,.04F,depth,Metal);
                    }
                    if(!far) {
                        a.box("Domestic Sora terrace planter",x-s*2.45F,base+.37F,oldfront+.68F,1.70F,.46F,.64F,Slab);
                        a.box("Domestic Sora terrace low planting",x-s*2.45F,base+.74F,oldfront+.68F,1.52F,.30F,.48F,Leaf);
                        a.box("Domestic Sora terrace outdoor table",x+s*2.10F,base+.80F,oldfront+.20F,.80F,.07F,.75F,Oak);
                        a.box("Domestic Sora terrace table support",x+s*2.10F,base+.46F,oldfront+.20F,.09F,.63F,.09F,Metal);
                    }
                }
                first+=counts[stage];
            }
            a.planter(s*7.4F,9.10F,6.6F,1.10F);a.tree(s*10.30F,8.50F);
            if(!far) {a.drain(s*10.45F,-8.03F,pitch*8);a.drain(s*8.25F,-8.03F,pitch*11);}
        }
        a.box("Sora core front cross lobby landing",0,ground-.06F,.92F,4.80F,.18F,1.25F,Slab);a.repeat(1,floors,1,0,pitch,0);
        a.box("Sora upper cross lobby guard",0,ground+pitch+.55F,1.515F,2.35F,1.0F,.10F,Wall);a.repeat(1,floors-1,1,0,pitch,0);
        a.box("Sora street to lobby approach",0,.15F,5.0F,2.68F,.06F,11.35F,Paving);
        a.box("Sora entrance canopy",0,2.85F,1.23F,3.80F,.16F,2.05F,Slab);
        for(float s:{-1.F,1.F})a.box("Sora entrance canopy columns",s*1.83F,1.47F,2.18F,.11F,2.77F,.11F,Metal);
        a.box("Sora rear utility shelter",7.55F,1.03F,-9.45F,3.60F,1.8F,1.15F,Tile);
        a.box("Sora rear utility shelter roof",7.55F,1.99F,-9.45F,3.80F,.11F,1.32F,Metal);
        if(!far) {
            a.box("Domestic Sora lobby mailboxes",-1.70F,1.11F,.46F,.88F,.65F,.22F,Equipment);
            a.box("Domestic Sora entrance light",1.50F,2.32F,.42F,.18F,.12F,.10F,Light);
            a.box("Domestic Sora lobby intercom",1.73F,1.35F,.45F,.14F,.25F,.08F,Equipment);
        }
    }
    return a.finish();
}
} // namespace
AssetDocument document(std::size_t slot) {return make(slot,false);}
AssetDocument distant_document(const AssetDocument& source) {
    const auto slot=index(source);
    if(slot<0)return source;
    auto result=make(static_cast<std::size_t>(slot),true);
    result.materials=source.materials;result.appearances=source.appearances;
    result.revision=source.revision;result.transform=source.transform;
    result.provenance=source.provenance;result.name=source.name;
    return result;
}
} // namespace metroplex::assets::court_residences
