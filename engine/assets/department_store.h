#pragma once
#include "engine/assets/facility_advertising.h"
#include "engine/assets/raised_lettering.h"

namespace metroplex::assets::department_store {
using kansa_buildings::Author;

// A compact urban department store: mostly enclosed sales floors, a public
// restaurant crown, and real recessed street displays. Dimensions are metres.
// Elevation-local u points toward +X; outward v points toward +Z. Quarter-turn
// instances share the same details without hand-mirrored text or array axes.
inline void turn(Author& a, std::size_t first, float x, float z, bool side) {
    for (auto i=first;i<a.d.objects.size();++i) {
        auto& o=a.d.objects[i];
        const auto p=o.position, spacing=o.array_spacing;
        const auto count=o.array_count;
        if (side) {
            o.position={x+p[2],p[1],z-p[0]};
            o.rotation_degrees[1]+=90.F;
            o.array_count={count[2],count[1],count[0]};
            o.array_spacing={spacing[2],spacing[1],-spacing[0]};
        } else {o.position[0]+=x;o.position[2]+=z;}
    }
}

inline void build(Author& a, unsigned lobby, unsigned light) {
    const auto stone=a.material("Department limestone ashlar","wall_tile_beige_01",{.85F,.82F,.73F,1});
    a.d.materials[stone].texture_scale_m=3.2F;
    const auto ceramic=a.material("Department ivory ceramic","wall_tile_beige_01",{.91F,.89F,.81F,1});
    a.d.materials[ceramic].texture_scale_m=1.65F;
    const auto bronze=a.material("Department champagne bronze","",{.39F,.29F,.18F,1});
    a.d.materials[bronze].reflectivity=.42F;
    a.d.materials[bronze].roughness=.38F;
    const auto dark=a.material("Department charcoal granite","",{.18F,.20F,.20F,1});
    a.d.materials[dark].reflectivity=.18F;
    const auto burgundy=a.material("Department burgundy enamel","",{.27F,.055F,.09F,1});
    a.d.materials[burgundy].reflectivity=.24F;
    const auto warm=a.material("Metropolitan continuous emission display backdrop","",{.76F,.67F,.49F,1});
    a.d.materials[warm].emission=.20F;
    const auto porcelain=a.material("Department ivory display furniture","",{.88F,.85F,.76F,1});
    a.d.materials[porcelain].reflectivity=.15F;
    const auto cloth=a.material("Department fashion ochre fabric","",{.65F,.29F,.12F,1});
    a.d.materials[cloth].reflectivity=.12F;

    auto block=[&](const char* name,float x,float z,float w,float d,float low,float high,unsigned m) {
        auto& o=a.box(name,x,(low+high)*.5F,z,w,high-low,d,m);
        o.face_materials[4]=1;
    };
    a.box("Department public pavement",0,.055F,0,35.8F,.11F,27.8F,2);
    a.box("Department entrance carpet paving",0,.12F,10.3F,7.8F,.04F,6.5F,dark);
    a.box("Department pavement cross joints",0,.125F,10.F,34.5F,.015F,.035F,10);
    a.repeat(1,1,3,0,0,1.5F);
    a.box("Department pavement long joints",-16.F,.125F,11.3F,.035F,.015F,4.8F,10);
    a.repeat(17,1,1,2.F,0,0);
    a.box("Department drainage at arcade",0,.14F,9.65F,32.F,.03F,.16F,7);

    // The public bays are hollow ahead of this core. No solid ground-floor
    // volume extends through the entrance vestibule or the display objects.
    block("Department ground sales core",-1.F,-3.8F,28.F,16.4F,.15F,6.6F,stone);
    block("Department broad enclosed sales volume",0,-1.5F,32.F,21.F,6.6F,34.5F,stone);
    block("Department dining gallery recessed core",-.6F,-2.25F,29.4F,19.5F,34.5F,39.8F,stone);
    a.box("Department dining gallery rear return wall",0,37.15F,-11.88F,32.F,5.3F,.24F,stone);
    a.box("Department dining gallery west return wall",-15.88F,37.15F,-1.5F,.24F,5.3F,21.F,stone);
    a.box("Department charcoal base course",0,.50F,4.45F,31.8F,.72F,.24F,dark);

    // Street showcases: a metre of physical depth, lit back wall, stone sill,
    // bronze reveals, a display plinth and two visibly different collections.
    auto showcase=[&](float x,float z,bool side,bool fashion) {
        const auto first=a.d.objects.size();
        a.box("Department showcase lit rear wall",0,2.95F,-1.28F,4.4F,4.5F,.12F,warm);
        a.box("Department display fabric back panels",-1.95F,3.1F,-1.17F,.07F,4.F,.08F,bronze);
        a.repeat(4,1,1,1.3F,0,0);
        a.box("Department showcase raised stone floor",0,.48F,-.6F,4.7F,.30F,1.8F,dark);
        for(float edge:{-1.F,1.F}) {
            a.box("Department showcase deep stone jamb",edge*2.36F,3.05F,-.45F,.36F,5.9F,2.F,stone);
            a.box("Department showcase bronze reveal",edge*2.16F,2.95F,.31F,.085F,4.75F,.19F,bronze);
        }
        a.box("Department showcase bronze head",0,5.30F,.31F,4.4F,.14F,.19F,bronze);
        a.box("Department showcase luminous ceiling",0,5.16F,-.32F,4.15F,.08F,1.20F,light);
        a.box("Department showcase display pedestal",0,.91F,-.20F,2.9F,.54F,.92F,porcelain);
        if(fashion) {
            for(float u:{-.75F,.75F}) {
                a.cylinder("Department mannequin stand",u,1.22F,-.15F,.55F,.08F,bronze);
                a.box("Department mannequin legs",u-.13F,1.71F,-.15F,.12F,.91F,.18F,porcelain);
                a.repeat(2,1,1,.26F,0,0);
                a.cylinder("Department fashion silhouette",u,2.47F,-.15F,.55F,.80F,u<0?cloth:burgundy,8);
                a.d.objects.back().dimensions[2]=.32F;
                a.cylinder("Department mannequin head",u,3.02F,-.15F,.25F,.30F,porcelain,8);
                for(float armSide:{-1.F,1.F})
                    a.beam("Department mannequin arms",{u+armSide*.30F,2.75F,-.15F},
                        {u+armSide*.40F,2.15F,-.12F},.12F,porcelain);
            }
        } else {
            a.box("Department homewares display shelf",0,2.45F,-.15F,3.F,.12F,.7F,bronze);
            for(float u:{-1.F,0.F,1.F}) {
                a.cylinder("Department ceramics display",u,1.58F,-.15F,.44F,.65F,porcelain,12);
                a.box("Department gift display",u,2.75F,-.15F,.58F,.48F,.40F,u==0?burgundy:cloth);
            }
        }
        turn(a,first,x,z,side);
    };
    showcase(-12.F,7.65F,false,true);
    showcase(-6.3F,7.65F,false,false);
    showcase(6.3F,7.65F,false,true);
    showcase(12.F,7.65F,false,false);
    showcase(15.4F,-2.6F,true,true);
    showcase(15.4F,-8.3F,true,false);

    // Main vestibule: doors are set 2.7 m behind the canopy edge. Bright side
    // reveals and ceiling give the entrance a readable depth in the daytime.
    a.box("Department entrance sliding glass leaf",-2.5F,2.5F,5.35F,1.65F,4.65F,.08F,lobby);
    a.repeat(2,1,1,5.F,0,0);
    a.box("Department entrance visible inner wall",0,2.6F,4.52F,3.2F,4.9F,.10F,warm);
    a.box("Department visible welcome counter",0,1.18F,4.94F,2.2F,1.12F,.55F,porcelain);
    a.box("Department welcome counter top",0,1.78F,4.94F,2.4F,.10F,.7F,bronze);
    a.box("Department entrance stone portal",-3.65F,3.15F,7.45F,.55F,6.1F,3.9F,stone);
    a.repeat(2,1,1,7.3F,0,0);
    a.box("Department vestibule warm side reveal",-3.34F,2.8F,6.7F,.09F,4.95F,2.55F,warm);
    a.repeat(2,1,1,6.68F,0,0);
    a.box("Department automatic door stiles",-2.5F,2.3F,5.43F,.075F,4.2F,.13F,bronze);
    a.repeat(2,1,1,5.F,0,0);
    a.box("Department door push rails",-2.5F,1.25F,5.49F,1.6F,.055F,.07F,bronze);
    a.repeat(2,1,1,5.F,0,0);
    a.box("Department luminous vestibule ceiling",0,5.8F,6.7F,6.8F,.10F,3.1F,light);
    a.box("Department entrance projecting canopy",0,6.35F,8.65F,9.F,.50F,6.F,bronze);
    a.box("Department entrance ivory soffit",0,6.04F,8.65F,8.6F,.10F,5.8F,porcelain);
    a.box("Department entrance recessed light strip",-3.5F,5.98F,8.65F,.13F,.03F,5.4F,light);
    a.repeat(3,1,1,3.5F,0,0);
    // Continuous lower arcade canopy turns the street corner.
    a.box("Department bronze street canopy",0,5.78F,8.65F,32.8F,.25F,2.8F,bronze);
    a.box("Department side street canopy",16.10F,5.78F,-1.4F,2.6F,.25F,22.3F,bronze);
    a.box("Department front canopy opal band",0,5.68F,10.06F,32.7F,.13F,.06F,light);
    a.box("Department side canopy opal band",17.43F,5.68F,-1.4F,.06F,.13F,22.3F,light);

    // Tall corner window belongs to the public escalator hall.
    a.box("Department corner hall back wall",13.7F,3.3F,4.5F,4.1F,6.3F,.12F,warm);
    a.box("Department corner hall glazing",16.18F,3.1F,6.5F,.08F,5.5F,4.8F,lobby);
    a.box("Department corner hall bronze mullions",16.25F,3.1F,4.15F,.15F,5.6F,.08F,bronze);
    a.repeat(1,1,4,0,0,1.57F);

    // A limestone plinth and contrasting enamel fascia establish the brand
    // below a largely opaque, fine-grained ceramic sales-floor envelope.
    a.box("Department front burgundy brand frieze",0,8.65F,9.08F,31.9F,2.45F,.25F,burgundy);
    a.box("Department side burgundy brand frieze",16.08F,8.65F,-1.5F,.25F,2.45F,21.F,burgundy);
    raised_lettering::word(a,"CIVIC",{0,8.65F,9.22F},1.45F,raised_lettering::Treatment::Channel);
    const auto sideSign=a.d.objects.size();
    a.sign(0,8.65F,0,8.F,"sign_civic_market");
    turn(a,sideSign,16.25F,-1.8F,true);
    a.box("Department front limestone belt",0,10.35F,9.18F,32.5F,.65F,.70F,stone);
    a.box("Department side limestone belt",16.18F,10.35F,-1.5F,.70F,.65F,21.5F,stone);
    a.box("Department front ceramic middle field",0,22.1F,9.045F,18.5F,22.9F,.12F,ceramic);
    a.box("Department side ceramic middle field",16.045F,22.1F,-1.5F,.12F,22.9F,20.9F,ceramic);
    a.box("Department front ceramic expansion joints",-9.F,22.1F,9.12F,.035F,22.9F,.025F,bronze);
    a.repeat(7,1,1,3.F,0,0);
    a.box("Department side ceramic expansion joints",16.12F,22.1F,-10.5F,.025F,22.9F,.035F,bronze);
    a.repeat(1,1,7,0,0,3.F);
    a.box("Department ceramic horizontal joints",0,12.5F,9.12F,18.5F,.025F,.025F,bronze);
    a.repeat(1,8,1,0,2.8F,0);
    a.box("Department side ceramic horizontal joints",16.12F,12.5F,-1.5F,.025F,.025F,21.F,bronze);
    a.repeat(1,8,1,0,2.8F,0);

    // Narrow deeply framed windows at the ends, with opaque central sales
    // floors. This deliberately avoids an office curtain-wall rhythm.
    for(float x:{-12.6F,12.6F}) {
        a.box("Department tall recessed window backing",x,22.3F,9.08F,4.7F,23.F,.12F,dark);
        a.box("Department paired sales floor windows",x-.92F,13.F,9.19F,1.60F,3.3F,.06F,6);
        a.repeat(2,5,1,1.84F,4.55F,0);
        for(float edge:{-1.F,1.F}) {
            a.box("Department deep limestone window jamb",x+edge*2.43F,22.3F,9.40F,.53F,23.1F,.88F,stone);
        }
        a.box("Department projecting window sill",x,11.25F,9.42F,4.65F,.25F,.85F,stone);
        a.repeat(1,6,1,0,4.55F,0);
        a.box("Department paired window bronze mullion",x,22.3F,9.32F,.17F,23.F,.28F,bronze);
    }
    // A public dining gallery crowns the main body. Its broad glass bays
    // sit between heavy cornices, distinct from the enclosed merchandise floors.
    for(float side:{-1.F,1.F}) {
        a.box("Department main front cornice",0,34.1F,side>0?9.25F:-12.10F,32.8F,.8F,.9F,stone);
        a.box("Department main side cornice",side*16.25F,34.1F,-1.5F,.9F,.8F,21.8F,stone);
    }
    a.box("Department dining gallery warm interior",0,36.9F,7.57F,30.8F,4.45F,.08F,warm);
    a.box("Department dining gallery side interior",14.17F,36.9F,-1.5F,.08F,4.45F,20.3F,warm);
    a.box("Department dining gallery clerestory",0,38.5F,9.10F,30.8F,1.05F,.08F,lobby);
    a.box("Department dining gallery side clerestory",16.10F,38.5F,-1.5F,.08F,1.05F,20.3F,lobby);
    a.box("Department dining loggia protective parapet",0,35.04F,9.10F,30.8F,1.08F,.22F,stone);
    a.box("Department dining loggia side parapet",16.10F,35.04F,-1.5F,.22F,1.08F,20.3F,stone);
    a.box("Department dining gallery bronze sill",0,35.64F,9.10F,30.8F,.12F,.40F,bronze);
    a.box("Department dining gallery side sill",16.10F,35.64F,-1.5F,.40F,.12F,20.3F,bronze);
    a.box("Department dining gallery tables",-13.5F,35.7F,8.35F,1.3F,.14F,.85F,porcelain);
    a.repeat(10,1,1,3.F,0,0);
    a.box("Department dining gallery table bases",-13.5F,35.2F,8.35F,.18F,.95F,.18F,bronze);
    a.repeat(10,1,1,3.F,0,0);
    a.box("Department dining gallery chair backs",-14.3F,35.7F,8.35F,.12F,1.1F,.60F,burgundy);
    a.repeat(10,1,1,3.F,0,0);
    a.box("Department dining gallery side tables",15.25F,35.7F,-9.9F,.85F,.14F,1.3F,porcelain);
    a.repeat(1,1,7,0,0,2.8F);
    a.box("Department dining gallery side table bases",15.25F,35.2F,-9.9F,.18F,.95F,.18F,bronze);
    a.repeat(1,1,7,0,0,2.8F);
    a.box("Department dining gallery side chair backs",15.25F,35.7F,-10.7F,.60F,1.1F,.12F,burgundy);
    a.repeat(1,1,7,0,0,2.8F);
    a.box("Department dining gallery stone columns",-15.F,36.9F,9.39F,.42F,4.8F,.7F,stone);
    a.repeat(11,1,1,3.F,0,0);
    a.box("Department dining gallery side columns",16.39F,36.9F,-11.3F,.7F,4.8F,.42F,stone);
    a.repeat(1,1,8,0,0,2.8F);
    a.box("Department main roof cornice",0,39.8F,-1.5F,33.F,.55F,22.1F,stone).face_materials[4]=1;
    a.box("Department cornice bronze front drip",0,39.5F,9.6F,33.F,.13F,.15F,bronze);
    a.box("Department cornice bronze side drip",16.6F,39.5F,-1.5F,.15F,.13F,22.1F,bronze);

    // One substantial garden setback, followed by a quiet restaurant pavilion.
    block("Department rooftop restaurant base",-2.F,-3.F,22.F,14.F,40.05F,46.F,stone);
    block("Department rooftop restaurant upper",-2.F,-3.F,22.F,14.F,46.F,53.F,ceramic);
    a.box("Department rooftop restaurant front glazing",-2.F,48.8F,4.06F,21.1F,4.6F,.08F,lobby);
    a.box("Department rooftop restaurant side glazing",9.06F,48.8F,-3.F,.08F,4.6F,13.1F,lobby);
    a.box("Department pavilion front bronze fins",-12.5F,49.F,4.28F,.14F,5.1F,.42F,bronze);
    a.repeat(8,1,1,3.F,0,0);
    a.box("Department pavilion side bronze fins",9.28F,49.F,-9.5F,.42F,5.1F,.14F,bronze);
    a.repeat(1,1,6,0,0,2.6F);
    a.box("Department pavilion front lower windows",-10.9F,43.F,4.08F,3.6F,3.65F,.08F,lobby);
    a.repeat(5,1,1,4.45F,0,0);
    a.box("Department pavilion side lower windows",9.08F,43.F,-7.9F,.08F,3.65F,3.1F,lobby);
    a.repeat(1,1,3,0,0,4.5F);
    a.box("Department pavilion rear windows",-10.9F,43.F,-10.07F,3.6F,3.65F,.08F,lobby);
    a.repeat(5,2,1,4.45F,5.8F,0);
    a.box("Department pavilion west windows",-13.07F,43.F,-7.9F,.08F,3.65F,3.1F,lobby);
    a.repeat(1,2,3,0,5.8F,4.5F);
    a.box("Department pavilion broad eave",-2.F,53.F,-3.F,23.1F,.46F,15.1F,bronze).face_materials[4]=1;
    block("Department enclosed roof services",-3.F,-5.8F,11.F,6.2F,53.25F,57.35F,dark);
    a.box("Department roof service cap",-3.F,57.45F,-5.8F,11.5F,.20F,6.7F,bronze);
    a.box("Department roof service front louvers",-3.F,53.65F,-2.65F,10.5F,.12F,.15F,bronze);
    a.repeat(1,11,1,0,.32F,0);
    a.box("Department roof service side louvers",2.58F,53.65F,-5.8F,.15F,.12F,5.8F,bronze);
    a.repeat(1,11,1,0,.32F,0);
    a.hvac(-6.F,53.25F,-5.8F,1.4F);

    // Garden has a solid parapet, large planted beds and a shaded dining deck.
    a.box("Department roof garden stone parapet",0,40.7F,9.05F,32.3F,1.25F,.44F,stone);
    a.box("Department roof garden side parapet",16.05F,40.7F,-1.5F,.44F,1.25F,21.4F,stone);
    a.box("Department roof garden parapet coping",0,41.36F,9.05F,32.5F,.13F,.56F,bronze);
    a.box("Department roof garden side coping",16.05F,41.36F,-1.5F,.56F,.13F,21.4F,bronze);
    for(float x:{-10.5F,9.5F}) {
        a.box("Department roof garden planted bed",x,40.55F,7.2F,7.F,.9F,1.9F,stone);
        a.box("Department roof garden shrub mass",x,41.17F,7.2F,6.7F,.56F,1.6F,13);
    }
    a.box("Department terrace timber deck",12.3F,40.12F,-1.F,5.6F,.15F,13.F,8);
    a.box("Department dining pergola posts",10.F,41.75F,-6.5F,.16F,3.3F,.16F,bronze);
    a.repeat(2,1,2,4.6F,0,11.F);
    a.box("Department dining pergola shade blades",12.3F,43.5F,-6.5F,5.3F,.20F,.35F,porcelain);
    a.repeat(1,1,14,0,0,.86F);
    a.box("Department terrace dining tables",12.3F,40.95F,-4.F,1.1F,.12F,1.1F,porcelain);
    a.repeat(1,1,3,0,0,3.4F);
    a.box("Department terrace table legs",12.3F,40.53F,-4.F,.15F,.78F,.15F,bronze);
    a.repeat(1,1,3,0,0,3.4F);
    a.box("Department terrace chair seats",11.2F,40.65F,-4.F,.56F,.12F,.56F,burgundy);
    a.repeat(2,1,3,2.2F,0,3.4F);
    a.box("Department terrace chair backs",10.95F,40.95F,-4.F,.10F,.60F,.56F,burgundy);
    a.repeat(2,1,3,2.7F,0,3.4F);
    a.box("Department terrace chair pedestals",11.2F,40.35F,-4.F,.18F,.5F,.18F,bronze);
    a.repeat(2,1,3,2.2F,0,3.4F);

    // The advertisements occupy the authored central wall, not occupied glass.
    facility_advertising::panel(a,"sign_campaign_civic_sale",0,17.9F,9.29F,13.F,3.25F);
    facility_advertising::panel(a,"sign_campaign_civic_food",16.28F,22.2F,-6.6F,3.15F,12.6F,true,true);
    facility_advertising::panel(a,"sign_campaign_civic_living",16.28F,22.2F,.0F,3.15F,12.6F,true,true);
    a.box("Department upper identity stone tablet",0,28.05F,9.22F,12.F,3.1F,.30F,stone);
    a.sign(0,28.05F,9.46F,10.7F,"sign_civic_market");
    facility_advertising::panel(a,"sign_campaign_civic_program",4.25F,1.5F,10.4F,1.2F,1.6F);
    a.box("Department programme board pedestal",4.25F,.46F,10.5F,.18F,.65F,.18F,bronze);
    a.box("Department programme board foot",4.25F,.19F,10.5F,1.3F,.16F,.65F,dark);
    for(float x:{-12.5F,12.5F}) {
        a.box("Department street planter",x,.52F,11.9F,4.2F,.75F,1.15F,stone);
        a.box("Department street planting",x,1.02F,11.9F,3.9F,.4F,.93F,13);
        a.box("Department street bench",x,.61F,12.8F,3.4F,.16F,.52F,8);
        a.box("Department street bench feet",x-1.1F,.33F,12.8F,.18F,.5F,.40F,dark);
        a.repeat(2,1,1,2.2F,0,0);
    }
    // Service elevation: loading, an enclosed stair and grouped ventilation.
    a.box("Department rear loading dock",0,2.4F,-12.08F,5.2F,4.3F,.16F,dark);
    a.box("Department rear loading shutter",0,.5F,-12.2F,4.7F,.18F,.08F,10);
    a.repeat(1,18,1,0,.22F,0);
    a.box("Department loading canopy",0,4.8F,-12.6F,6.F,.3F,1.6F,bronze);
    a.box("Department rear stair windows",-12.5F,8.F,-12.07F,1.2F,2.8F,.10F,6);
    a.repeat(2,7,1,25.F,4.6F,0);
    a.box("Department rear ventilation banks",-5.F,14.F,-12.12F,3.F,.13F,.15F,bronze);
    a.repeat(3,6,1,5.F,.32F,0);
    a.box("Department rear stone expansion joints",-8.F,22.F,-12.06F,.035F,34.F,.03F,dark);
    a.repeat(3,1,1,8.F,0,0);
    // The less public -X elevation has quiet punched openings and the same
    // cornice, avoiding an unfinished blank side in a corner parcel.
    a.box("Department west recessed window strips",-16.065F,14.F,-8.F,.10F,2.8F,2.5F,6);
    a.repeat(1,5,4,0,4.55F,4.5F);
    a.box("Department west window sills",-16.22F,12.5F,-8.F,.45F,.18F,2.8F,stone);
    a.repeat(1,5,4,0,4.55F,4.5F);
}
} // namespace metroplex::assets::department_store
