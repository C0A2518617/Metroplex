#pragma once
#include "engine/assets/raised_lettering.h"

namespace metroplex::assets {
namespace metropolitan_buildings {
struct Definition { const char* name; const char* brand; GrowableBuildingUse use;
    GrowableBuildingDensity density; float width,depth,height; };
inline constexpr std::array<Definition,8> definitions{{
    {"Neon Lane Tenants","NEON",GrowableBuildingUse::Commercial,GrowableBuildingDensity::Medium,12,12,29},
    {"Koyo Entertainment","KOYO",GrowableBuildingUse::Commercial,GrowableBuildingDensity::High,18,14,46},
    {"Luna Corner","LUNA",GrowableBuildingUse::Commercial,GrowableBuildingDensity::Medium,14,14,32},
    {"Hoshi Department Tower","HOSHI",GrowableBuildingUse::Commercial,GrowableBuildingDensity::High,30,24,75},
    {"Aster Blade Offices","ASTER",GrowableBuildingUse::Office,GrowableBuildingDensity::High,24,22,70},
    {"Nami Crown Offices","NAMI",GrowableBuildingUse::Office,GrowableBuildingDensity::High,30,26,95},
    {"Mirai Exchange","MIRAI",GrowableBuildingUse::Office,GrowableBuildingDensity::High,36,28,90},
    {"Sora Terrace Residence","SORA",GrowableBuildingUse::Residential,GrowableBuildingDensity::High,24,22,65}
}};
// Four elevations retain glazing, spandrels and relief even in compact previews.
inline void elevation(kansa_buildings::Author& a,float x,float z,float w,float d,
    float bottom,float top,float pitch,bool residential=false) {
    const unsigned rows=std::max(1U,static_cast<unsigned>((top-bottom)/pitch));
    for(float side:{-1.F,1.F}) {
        const float face=z+side*(d*.5F+.035F);
        a.box(side>0?"Metropolitan glazing [face +Z]":"Metropolitan glazing [face -Z]",
            x,bottom+pitch*.51F,face,w-.40F,pitch*.66F,.07F,6);a.repeat(1,rows,1,0,pitch,0);
        a.box("Metropolitan horizontal spandrel",x,bottom+pitch*.08F,face,w,.24F,.16F,residential?9:4);a.repeat(1,rows,1,0,pitch,0);
        const unsigned bays=std::max(2U,static_cast<unsigned>(w/2.1F));
        const float dx=(w-.35F)/static_cast<float>(bays);
        a.box("Metropolitan facade verticals",x-w*.5F+.175F,bottom+(top-bottom)*.5F,face+side*.065F,
            .11F,top-bottom,.18F,7);a.repeat(bays+1U,1,1,dx,0,0);
        a.box("Metropolitan side glazing",x+side*(w*.5F+.035F),bottom+pitch*.51F,z,
            .07F,pitch*.66F,d-.40F,6);a.repeat(1,rows,1,0,pitch,0);
        a.box("Metropolitan side spandrel",x+side*(w*.5F+.07F),bottom+pitch*.08F,z,
            .16F,.24F,d,4);a.repeat(1,rows,1,0,pitch,0);
        const unsigned sidebays=std::max(2U,static_cast<unsigned>(d/2.2F));
        a.box("Metropolitan side mullions",x+side*(w*.5F+.09F),bottom+(top-bottom)*.5F,z-d*.5F+.175F,
            .18F,top-bottom,.11F,7);a.repeat(1,1,sidebays+1U,0,0,(d-.35F)/static_cast<float>(sidebays));
    }
}
inline void mass(kansa_buildings::Author& a,const char* name,float x,float z,float w,float d,float base,float top,unsigned material=0) {
    auto& o=a.box(name,x,(base+top)*.5F,z,w,top-base,d,material);o.face_materials[4]=1;
}
// The large towers read as grouped vertical bays, not a stack of bright stripes.
// One glazing plane per elevation also keeps stepped silhouettes inexpensive.
inline void tower_elevation(kansa_buildings::Author& a,float x,float z,float w,float d,
    float bottom,float top,unsigned pier=9) {
    const float h=top-bottom;
    for(float side:{-1.F,1.F}) {
        a.box(side>0?"Tower glass veil [face +Z]":"Tower glass veil [face -Z]",
            x,(bottom+top)*.5F,z+side*(d*.5F+.025F),w-.30F,h-.18F,.05F,6);
        a.box("Tower side glass veil",x+side*(w*.5F+.025F),(bottom+top)*.5F,z,
            .05F,h-.18F,d-.30F,6);
        const unsigned bays=std::max(2U,static_cast<unsigned>(w/4.5F));
        a.box("Tower full height stone piers",x-w*.5F+.16F,(bottom+top)*.5F,
            z+side*(d*.5F+.14F),.32F,h,.32F,pier);
        a.repeat(bays+1U,1,1,(w-.32F)/static_cast<float>(bays),0,0);
        const unsigned sidebays=std::max(2U,static_cast<unsigned>(d/4.5F));
        a.box("Tower side full height stone piers",x+side*(w*.5F+.14F),(bottom+top)*.5F,
            z-d*.5F+.16F,.32F,h,.32F,pier);
        a.repeat(1,1,sidebays+1U,0,0,(d-.32F)/static_cast<float>(sidebays));
        const unsigned floors=std::max(1U,static_cast<unsigned>(h/3.65F));
        const float pitch=h/static_cast<float>(floors);
        a.box("Tower quiet floor transoms",x,bottom+pitch*.12F,z+side*(d*.5F+.065F),w,.12F,.08F,7);
        a.repeat(1,floors,1,0,pitch,0);
        a.box("Tower side quiet floor transoms",x+side*(w*.5F+.065F),bottom+pitch*.12F,z,.08F,.12F,d,7);
        a.repeat(1,floors,1,0,pitch,0);
    }
}
inline void garden_edge(kansa_buildings::Author& a,float x,float z,float width,float y) {
    a.box("Terrace integrated stone planter",x,y+.32F,z,width,.64F,1.10F,5);
    a.box("Terrace clipped garden planting",x,y+.83F,z,width-.20F,.45F,.90F,13);
}
inline void street(kansa_buildings::Author& a,float w,float d,float podium_top) {
    // A real open arcade: the main podium begins at 4m, supported by columns,
    // while the glazed shops sit 1.15m back from the street edge.
    mass(a,"Recessed ground retail volume",0,-.55F,w,d-1.1F,0,4,5);
    mass(a,"Continuous upper street podium",0,0,w,d,4,podium_top,5);
    a.box("Ground floor shop glazing [face +Z]",0,1.65F,d*.5F-1.075F,w-.5F,2.95F,.07F,6);
    a.box("Arcade stone columns",-w*.5F+.22F,2,d*.5F-.22F,.44F,4,.44F,0);
    a.repeat(5,1,1,(w-.44F)/4.F,0,0);
    a.box("Street podium cornice",0,4.10F,0,w+.12F,.22F,d+.12F,9);
    a.door(0,d*.5F-1.01F);
    const auto start=a.d.objects.size();a.door(0,-d*.5F-.07F,true);
    for(auto i=start;i<a.d.objects.size();++i)a.d.objects[i].name="Rear service "+a.d.objects[i].name;
    for(float side:{-1.F,1.F})a.side_pane(side*(w*.5F+.035F),1.7F,-d*.18F,d*.45F,2.65F);
}
} // namespace metropolitan_buildings

inline AssetDocument make_metropolitan_building(std::size_t index) {
    using namespace metropolitan_buildings;
    using T=raised_lettering::Treatment;
    const auto& s=definitions.at(index-73U);const unsigned kind=static_cast<unsigned>(index-73U);
    AssetDocument doc;doc.id=make_test_asset_uuid(0x47524F5741424C45ULL+index);doc.name=s.name;
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,s.use,s.density,static_cast<std::uint8_t>(s.density==GrowableBuildingDensity::Medium?2:3),
        s.width,s.depth,s.width,.75F,1.20F,"japan"};
    kansa_buildings::Author a(doc);
    doc.provenance="Metroplex metropolitan architecture v2; stepped skyline families and solid street typography";
    doc.materials[0].texture="wall_precast_concrete_cool_03";doc.materials[0].texture_scale_m=4;
    doc.materials[4].name="Metropolitan ceramic accent";doc.materials[5].name="Metropolitan podium stone";
    doc.materials[5].texture="";doc.materials[5].base_color={.60F,.57F,.51F,1};
    doc.materials[6].base_color={.20F,.36F,.43F,1};doc.materials[6].emission=.015F;
    doc.materials[7].base_color={.36F,.41F,.44F,1};
    const std::array<std::array<float,4>,8> colors{{{.38F,.16F,.18F,1},{.12F,.30F,.34F,1},{.43F,.28F,.46F,1},
        {.39F,.32F,.23F,1},{.29F,.42F,.47F,1},{.15F,.27F,.35F,1},{.43F,.39F,.31F,1},{.32F,.46F,.43F,1}}};
    doc.materials[4].base_color=colors[kind];
    const float w=s.width-1.4F,d=s.depth-1.6F;
    const float podium=kind<3?4.9F:kind==3?15.F:kind==6?18.F:8.F;
    street(a,w,d,podium);
    if(kind<3) {
        const float front=d*.5F;
        mass(a,"Tenant stacked main volume",0,0,w,d,podium,s.height-2.2F);
        elevation(a,0,0,w,d,podium,s.height-3.F,3.7F);
        // A solid colored side pier carries letters above the tenant signs.
        a.box("Typography side wall pier",w*.5F+.10F,s.height-5.1F,0,.20F,4.7F,d-.3F,4);
        raised_lettering::word(a,s.brand,{w*.5F+.20F,s.height-5.1F,0},1.65F,T::Metal,true);
        a.box("Tenant frontage ceramic pier",-w*.32F,(podium+s.height-2.2F)*.5F,front+.14F,
            1.35F,s.height-2.2F-podium,.28F,4);
        const std::array<const char*,4> tenants{{"sign_cafe_komorebi","sign_izakaya_yoi","sign_ramen_hachiban","sign_diner_minato"}};
        const unsigned floors=kind==1?8U:5U;
        for(unsigned floor=0;floor<floors;++floor) {
            const float y=6.4F+static_cast<float>(floor)*3.7F;
            a.sign(w*.18F,y,front+.20F,w*.45F,tenants[floor%tenants.size()]);
        }
        a.box("Front channel letter mounting lintel",0,s.height-1.15F,front-.05F,w,2.1F,.40F,4);
        raised_lettering::word(a,s.brand,{0,s.height-1.1F,front+.15F},1.35F,T::Channel);
        // Roof lintel is anchored in the roof edge, not floating above it.
        a.box("Roof lintel supporting posts",-w*.5F+.18F,s.height-2.F,front-.05F,.36F,1.5F,.4F,7);
        a.repeat(2,1,1,w-.36F,0,0);
        if(kind==2) {
            // Cylindrical glass stair/entry drum genuinely changes the corner
            // silhouette. It grows from the pavement, with a fitted stone cap.
            const float radius=1.7F,cx=w*.5F-radius+.10F,cz=front-radius+.10F;
            // Remove the square ground-floor corner behind the curved drum.
            // Keep IDs stable and append a second rear return rather than erase.
            for(auto& o:doc.objects)if(o.name=="Recessed ground retail volume") {
                o.dimensions[0]=w-radius*2.F;o.position[0]=-radius;
            }
            mass(a,"Corner ground floor rear return",w*.5F-radius,-radius*.5F-.55F,
                radius*2.F,d-radius-1.1F,0,4,5);
            for(auto& o:doc.objects)if(o.name=="Ground floor shop glazing [face +Z]") {
                o.dimensions[0]=w-radius*2.F-.5F;o.position[0]=-radius;
            }
            a.cylinder("Rounded corner entrance drum",cx,2.45F,cz,radius*2.F,4.9F,6,24);
            a.cylinder("Rounded corner canopy",cx,4.9F,cz,radius*2.F+.12F,.20F,4,24);
        }
        a.parapet(0,0,w,d,s.height-2.2F);a.hvac(-w*.22F,s.height-2.2F,-d*.18F,1.3F);
    } else {
        if(kind==3 || kind==6) {
            // Retail/redevelopment bases are predominantly stone, with tall
            // punched bays below the brand frieze and actual projecting fins.
            // Ground glazing belongs to the recessed street arcade, while the
            // tower above retains the finer curtain-wall module.
            const float bottom=4.8F,top=kind==3?9.8F:11.8F;
            for(float side:{-1.F,1.F}) {
                const unsigned bays=static_cast<unsigned>(w/2.8F);
                const float pitch=(w-1.5F)/static_cast<float>(bays);
                a.box("Stone podium punched glazing",-w*.5F+.75F+pitch*.5F,(bottom+top)*.5F,
                    side*(d*.5F+.035F),1.05F,top-bottom,.07F,6);
                a.repeat(bays,1,1,pitch,0,0);
                a.box("Stone podium projecting fins",-w*.5F+.75F,(bottom+top)*.5F,
                    side*(d*.5F+.14F),.28F,top-bottom+.3F,.32F,9);
                a.repeat(bays+1U,1,1,pitch,0,0);
                const unsigned sidebays=static_cast<unsigned>(d/2.8F);
                const float dz=(d-1.5F)/static_cast<float>(sidebays);
                a.box("Stone podium side punched glazing",side*(w*.5F+.035F),(bottom+top)*.5F,
                    -d*.5F+.75F+dz*.5F,.07F,top-bottom,1.05F,6);
                a.repeat(1,1,sidebays,0,0,dz);
                a.box("Stone podium side projecting fins",side*(w*.5F+.14F),(bottom+top)*.5F,
                    -d*.5F+.75F,.32F,top-bottom+.3F,.28F,9);
                a.repeat(1,1,sidebays+1U,0,0,dz);
            }
        } else elevation(a,0,0,w,d,4.9F,podium-.4F,3.5F);
        if(kind==3) {
            // Hoshi: broad department-store shoulders step back twice. The
            // occupied terraces are silhouette, not decoration on a full box.
            const std::array<float,3> tops{{43.F,64.F,73.F}};
            for(unsigned tier=0;tier<3;++tier) {
                const float tw=w*(.88F-.20F*tier),td=d*(.80F-.16F*tier);
                const float tx=-w*.085F*tier,tz=-d*.08F*tier;
                const float base=tier==0?podium:tops[tier-1];
                mass(a,tier==0?"Metropolitan tower shaft":"Department setback occupied tier",tx,tz,tw,td,base,tops[tier],5);
                tower_elevation(a,tx,tz,tw,td,base+.15F,tops[tier]-.25F,5);
                a.box("Department terrace stone cornice",tx,tops[tier],tz,tw+.45F,.55F,td+.45F,9);
                garden_edge(a,tx,tz+td*.5F-.6F,tw*.68F,tops[tier]+.3F);
            }
            mass(a,"Department tower recessed crown",-w*.17F,-d*.16F,w*.28F,d*.28F,73.F,s.height,4);
        } else if(kind==4) {
            // Aster: unequal narrow blades leave an actual notch against sky.
            const float tx=-w*.17F,td=d*.80F,tw=w*.54F;
            mass(a,"Metropolitan tower shaft",tx,-.5F,tw,td,podium,63.F);
            tower_elevation(a,tx,-.5F,tw,td,podium+.15F,62.8F,9);
            mass(a,"Blade tower solid service spine",tx-tw*.5F+.5F,-.5F,1.6F,td,podium,s.height,9);
            // The exposed core flank faces whole city blocks. Two broad stair
            // glazing slots keep it architectural at distance, while retaining
            // the continuous stone blade at the corners and above the roof.
            const float spine_face=tx-tw*.5F-.30F;
            a.box("Blade core recessed glazing slots",spine_face-.035F,37.F,-.5F-td*.23F,
                .07F,54.F,td*.20F,6);
            a.repeat(1,1,2,0,0,td*.46F);
            a.box("Blade core glazing transoms",spine_face-.075F,11.F,-.5F-td*.23F,
                .09F,.14F,td*.20F,7);
            a.repeat(1,15,2,0,3.65F,td*.46F);
            mass(a,"Blade recessed upper lantern",tx+.7F,-.5F,tw-3.F,td-2.F,63.F,68.F,6);
            a.box("Blade tower projecting roof fin",tx,68.3F,-.5F,tw,.6F,td,9);
            const float wx=w*.30F,ww=w*.23F;
            mass(a,"Blade lower companion tower",wx,.5F,ww,d*.68F,podium,48.F,4);
            tower_elevation(a,wx,.5F,ww,d*.68F,podium+.15F,47.8F,4);
            a.box("Blade companion roof cap",wx,48.2F,.5F,ww+.3F,.4F,d*.68F+.3F,9);
            garden_edge(a,wx,d*.34F-.2F,ww-.6F,48.4F);
        } else if(kind==5) {
            // Nami: three occupied stages taper into a tall framed lantern.
            const float tw=w*.76F,td=d*.72F,tz=-d*.06F;
            mass(a,"Metropolitan tower shaft",0,tz,tw,td,podium,68.F,4);
            tower_elevation(a,0,tz,tw,td,podium+.15F,67.8F,7);
            a.box("Crown first shoulder ledge",0,68.2F,tz,tw+.5F,.7F,td+.5F,9);
            mass(a,"Crown recessed occupied storeys",0,tz,tw*.78F,td*.78F,68.F,84.F,4);
            tower_elevation(a,0,tz,tw*.78F,td*.78F,68.6F,83.8F,9);
            mass(a,"Crown glazed lantern",0,tz,tw*.53F,td*.53F,84.F,s.height-.8F,6);
            for(float side:{-1.F,1.F}) {
                a.box("Crown vertical bronze fins",-tw*.32F,89.5F,tz+side*td*.32F,.48F,11.F,.65F,4);
                a.repeat(5,1,1,tw*.16F,0,0);
                a.box("Crown side bronze fins",side*tw*.32F,89.5F,tz-td*.16F,.65F,11.F,.48F,4);
                a.repeat(1,1,3,0,0,td*.16F);
            }
            a.box("Crown upper continuous rim",0,s.height-.35F,tz,tw*.70F,.70F,td*.70F,9);
        } else if(kind==6) {
            // Mirai: a warm stone sibling and cool glass main wing frame a
            // genuine slot, crossed by a single occupied bridge at mid-height.
            const float tx=-w*.22F,tz=-d*.10F,tw=w*.46F,td=d*.65F;
            mass(a,"Metropolitan tower shaft",tx,tz,tw,td,podium,85.F,4);
            tower_elevation(a,tx,tz,tw,td,podium+.15F,84.8F,7);
            const float wx=w*.30F,ww=w*.27F;
            mass(a,"Lower redevelopment wing",wx,-d*.02F,ww,d*.70F,podium,59.F,5);
            tower_elevation(a,wx,-d*.02F,ww,d*.70F,podium+.15F,58.8F,5);
            a.parapet(wx,-d*.02F,ww,d*.70F,59.F);
            garden_edge(a,wx,d*.27F,ww-.7F,59.F);
            mass(a,"Exchange occupied skybridge",w*.07F,-d*.04F,w*.25F,d*.25F,43.F,48.F,6);
            a.box("Exchange bridge structural lintel",w*.07F,48.F,-d*.04F,w*.25F,.65F,d*.25F,9);
            mass(a,"Tower recessed mechanical crown",tx-.6F,tz,tw*.75F,td*.78F,85.F,s.height,4);
            a.box("Exchange offset crown blade",tx-tw*.34F,88.F,tz,.8F,8.F,td*.82F,9);
        } else {
            // Sora: residential tiers retreat toward the rear with usable
            // garden decks; no hidden full-height shaft fills the setbacks.
            const std::array<float,3> tops{{33.2F,49.F,61.6F}};
            for(unsigned tier=0;tier<3;++tier) {
                const float tw=w*(.78F-.15F*tier),td=d*(.69F-.14F*tier);
                const float tx=-w*.06F*tier,tz=-d*.07F*tier;
                const float base=tier==0?podium:tops[tier-1];
                mass(a,tier==0?"Metropolitan tower shaft":"Residential setback occupied tier",tx,tz,tw,td,base,tops[tier],5);
                elevation(a,tx,tz,tw,td,base+.15F,tops[tier]-.2F,3.15F,true);
                const unsigned rows=static_cast<unsigned>((tops[tier]-base)/3.15F);
                for(float side:{-1.F,1.F}) {
                    a.box("Residential projecting terrace slab",tx,base+.25F,tz+side*(td*.5F+.52F),tw+.2F,.22F,1.15F,9);
                    a.repeat(1,rows,1,0,3.15F,0);
                    a.box("Residential terrace outer guard",tx,base+.86F,tz+side*(td*.5F+1.03F),tw+.2F,1.F,.12F,5);
                    a.repeat(1,rows,1,0,3.15F,0);
                }
                a.box("Residential garden terrace roof",tx,tops[tier],tz,tw+.4F,.35F,td+2.2F,9);
                garden_edge(a,tx,tz+td*.5F+.35F,tw*.80F,tops[tier]+.2F);
            }
            mass(a,"Residential roof garden service crown",-w*.12F,-d*.14F,w*.29F,d*.24F,61.6F,s.height,5);
        }
        a.parapet(0,0,w,d,podium);
        garden_edge(a,0,d*.5F-1.1F,w*.64F,podium);
        // Keep plant on the exposed front podium terrace, clear of the towers.
        a.hvac(w*.38F,podium,d*.35F,1.F);
        // Brand letters use the podium wall so the high tower never requires a
        // signboard stretching across glazing. Spaced entry letters are lower.
        const float brand_y=kind==3?11.9F:kind==6?14.6F:6.35F;
        a.box("Podium brand stone frieze",0,brand_y,d*.5F+.09F,w,2.7F,.18F,5);
        raised_lettering::word(a,s.brand,{0,brand_y,d*.5F+.18F},1.9F,T::Channel);
        a.box("Side brand stone frieze",w*.5F+.06F,podium-1.5F,0,.20F,2.1F,d-.35F,5);
        raised_lettering::word(a,s.brand,{w*.5F+.16F,podium-1.5F,0},1.4F,T::Metal,true);
        a.box("Entrance lettering stone lintel",0,3.43F,d*.5F-1.10F,3.2F,.58F,.16F,5);
        raised_lettering::word(a,s.brand,{0,3.43F,d*.5F-1.02F},.43F,T::PinMounted);
    }
    doc.preview.camera="orbit:40,28,40";
    return doc;
}
} // namespace metroplex::assets
