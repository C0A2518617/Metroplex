#include "engine/assets/older_neighborhood.h"

namespace metroplex::assets::older_neighborhood {
// Small authoring vocabulary shared by these two documents. Everything remains
// an editable primitive; furnishings use residential_props in the site planner.
struct Builder {
    AssetDocument doc;
    using P=std::array<float,3>;
    using Rect=std::array<float,4>;
    std::uint16_t plaster,tile,roof,metal,silver,glass,wood,concrete,enamel,pipe,shade,age;
    explicit Builder(std::size_t slot) {
        const bool teal=slot==82;
        doc.id=id(slot);doc.name=teal?"Teal Tile Shutter House":"Ochre Workshop House";
        doc.provenance="Metroplex older neighborhood v1; original editable geometry from parent-inspected photo description; assumed dimensions, hidden plan and rear; no era or actual-use claim";
        const auto size=footprints[teal?0:1];
        doc.growable={true,teal?GrowableBuildingUse::Commercial:GrowableBuildingUse::Residential,
            GrowableBuildingDensity::Low,1,float(size[0]),float(size[1]),float(size[0]),1,1,"japan"};
        plaster=material("Maintained mineral plaster",teal?std::array<float,4>{.80F,.78F,.69F,1}:std::array<float,4>{.79F,.69F,.46F,1},.94F,"wall_mortar_light_01");
        tile=material("Glazed teal square tile",{.14F,.245F,.255F,1},.42F);
        roof=material(teal?"Dark weathered roof":"Red brown clay roof",teal?std::array<float,4>{.13F,.145F,.14F,1}:std::array<float,4>{.36F,.17F,.105F,1},.83F);
        metal=material("Black painted iron",{.10F,.115F,.11F,1},.62F);
        silver=material("Satin aged aluminum",{.53F,.55F,.51F,1},.39F);
        glass=material("Recessed blue grey glass",{.17F,.235F,.25F,1},.26F);
        wood=material("Dark stained timber",{.19F,.115F,.065F,1},.8F);
        concrete=material("Worn swept concrete",{.53F,.52F,.47F,1},.96F,"wall_mortar_light_01");
        enamel=material("Service appliance warm enamel",{.78F,.77F,.66F,1},.69F);
        pipe=material("Faded blue grey service paint",{.38F,.51F,.53F,1},.72F);
        shade=material("Deep interior shadow",{.115F,.13F,.12F,1},.95F);
        age=material("Localized mineral rain stain",teal?std::array<float,4>{.62F,.61F,.52F,1}:std::array<float,4>{.62F,.53F,.35F,1},.98F);
    }
    std::uint16_t material(const char* name,std::array<float,4> color,float rough=.8F,const char* texture="") {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.035F,rough,0,color,1.82F});return slot;
    }
    AssetObject& box(std::string name,P p,P size,std::uint16_t mat) {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(mat);doc.objects.push_back(std::move(o));return doc.objects.back();
    }
    void repeat(unsigned nx,unsigned ny,unsigned nz,P spacing) {
        doc.objects.back().array_count={nx,ny,nz};doc.objects.back().array_spacing=spacing;
    }
    void rod(const char* name,P a,P b,float width,std::uint16_t mat) {
        const float dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        auto& o=box(name,{(a[0]+b[0])*.5F,(a[1]+b[1])*.5F,(a[2]+b[2])*.5F},
            {width,std::sqrt(dx*dx+dy*dy+dz*dz),width},mat);
        o.rotation_degrees[0]=std::atan2(dz,std::hypot(dx,dy))*57.2957795F;
        o.rotation_degrees[2]=std::atan2(-dx,dy)*57.2957795F;
    }
    void panel(const char* name,bool side,float plane,float lo,float hi,float bottom,float top,
               std::uint16_t mat,const std::vector<Rect>& holes={}) {
        std::vector<float> ys{bottom,top};
        for(const auto& h:holes){ys.push_back(h[2]);ys.push_back(h[3]);}
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t row=1;row<ys.size();++row) {
            const float y0=ys[row-1],y1=ys[row],yc=(y0+y1)*.5F;
            std::vector<std::array<float,2>> cuts;
            for(const auto& h:holes)if(yc>h[2]&&yc<h[3])cuts.push_back({h[0],h[1]});
            std::sort(cuts.begin(),cuts.end());float start=lo;
            const auto span=[&](float a,float z) {
                if(z-a<.001F)return;
                box(name,side?P{plane,yc,(a+z)*.5F}:P{(a+z)*.5F,yc,plane},
                    side?P{.18F,y1-y0,z-a}:P{z-a,y1-y0,.18F},mat);
            };
            for(const auto& cut:cuts){span(start,cut[0]);start=cut[1];}span(start,hi);
        }
    }
    void window(const char* stem,bool side,float plane,float x,float y,float w,float h,bool hood=true) {
        const float sign=plane>0?1.F:-1.F,z=plane+sign*.08F;
        const auto p=[&](float u,float v,float depth){return side?P{depth,v,u}:P{u,v,depth};};
        const auto size=[&](float width,float height,float depth){return side?P{depth,height,width}:P{width,height,depth};};
        box(std::string(stem)+" glazing",p(x,y,plane),size(w-.07F,h-.07F,.025F),glass);
        for(float u:{x-w*.5F+.026F,x+w*.5F-.026F,x})
            box(std::string(stem)+" sash",p(u,y,z),size(.052F,h,.095F),silver);
        for(float v:{y-h*.5F+.022F,y+h*.5F-.022F})
            box(std::string(stem)+" rail",p(x,v,z),size(w,.044F,.12F),silver);
        if(hood)box(std::string(stem)+" flat hood",p(x,y+h*.5F+.09F,plane+sign*.21F),size(w+.22F,.055F,.47F),metal);
    }
    void door(float x,float z,float floor,float width=1.F) {
        box("Site dark timber pedestrian door",{x,floor+1.04F,z},{width-.08F,2.08F,.06F},wood);
        for(float u:{x-width*.5F,x+width*.5F})box("Site door jamb",{u,floor+1.065F,z+.03F},{.055F,2.13F,.12F},silver);
        box("Site door head",{x,floor+2.11F,z+.03F},{width+.055F,.055F,.12F},silver);
        box("Site low threshold",{x,floor-.015F,z+.09F},{width+.07F,.03F,.28F},concrete);
        box("Domestic door pull",{x+width*.32F,floor+1.02F,z+.055F},{.025F,.29F,.045F},silver);
        for(int i=0;i<6;++i)box("Domestic door timber board joint",{x-width*.37F+float(i)*width*.15F,floor+1.04F,z+.034F},{.008F,2.F,.008F},shade);
    }
    void guard(float x,float y,float z,float width,float depth) {
        box("Site balcony supported floor",{x,y-.07F,z-depth*.5F},{width,.14F,depth},concrete);
        box("Site black guard top",{x,y+.95F,z},{width,.045F,.045F},metal);
        box("Site black guard bottom",{x,y+.12F,z},{width,.032F,.032F},metal);
        const auto count=static_cast<unsigned>(std::floor(width/.18F));
        box("Domestic balcony thin iron pickets",{x-width*.5F+.03F,y+.535F,z},{.022F,.83F,.022F},metal);
        repeat(count+1,1,1,{(width-.06F)/float(count),0,0});
        for(float u:{x-width*.5F,x+width*.5F}) {
            box("Site black guard end post",{u,y+.50F,z},{.045F,1.F,.045F},metal);
            box("Site black guard return",{u,y+.95F,z-depth*.5F},{.045F,.045F,depth},metal);
        }
    }
    void ac(float x,float y,float z) {
        for(float u:{x-.28F,x+.28F}) {
            box("Domestic AC wall bracket upright",{u,y-.12F,z-.24F},{.045F,.70F,.04F},silver);
            box("Domestic AC bracket seat",{u,y-.305F,z},{.045F,.045F,.51F},silver);
            rod("Domestic AC diagonal bracket",{u,y-.43F,z-.24F},{u,y-.305F,z+.20F},.025F,silver);
        }
        box("Domestic wall AC enamel casing",{x,y,z},{.82F,.57F,.38F},enamel);
        auto& fan=box("Domestic AC dark round fan",{x-.09F,y,z+.197F},{.41F,.025F,.41F},metal);
        fan.kind=AssetObjectKind::Cylinder;fan.segments=16;fan.rotation_degrees[0]=90;
        box("Domestic AC fan grille",{x-.09F,y-.165F,z+.216F},{.37F,.016F,.015F},silver);repeat(1,8,1,{0,.047F,0});
        box("Domestic AC service louvre",{x+.28F,y-.15F,z+.20F},{.09F,.015F,.015F},silver);repeat(1,7,1,{0,.05F,0});
        box("Domestic AC insulated bend",{x+.51F,y,z-.14F},{.26F,.065F,.07F},enamel);
        box("Domestic AC insulated wall drop",{x+.60F,y-.65F,z-.25F},{.065F,1.30F,.07F},enamel);
    }
    void downpipe(float x,float z,float top) {
        box("Site rain downpipe",{x,(top+.14F)*.5F,z},{.075F,top-.14F,.075F},pipe);
        for(float y=.55F;y<top;y+=1.55F)box("Domestic rain pipe saddle",{x,y,z-.03F},{.13F,.035F,.13F},silver);
        box("Domestic rain drain shoe",{x,.17F,z+.065F},{.08F,.08F,.19F},pipe);
        box("Domestic rain drain grate",{x,.093F,z+.13F},{.25F,.026F,.25F},metal);
    }
    void meters(float x,float z) {
        box("Domestic electricity meter cabinet",{x,1.60F,z},{.32F,.47F,.13F},enamel);
        box("Domestic meter glass",{x,1.66F,z+.075F},{.14F,.17F,.015F},glass);
        box("Domestic service connection box",{x+.30F,2.02F,z},{.20F,.25F,.14F},pipe);
        rod("Domestic service cable up",{x,1.86F,z-.02F},{x,2.55F,z-.02F},.022F,metal);
        rod("Domestic service cable across",{x,2.55F,z-.02F},{x+.65F,2.55F,z-.02F},.022F,metal);
    }
    void apron() {
        box("Site swept concrete apron",{0,.04F,0},{doc.growable.footprint_width-.04F,.08F,doc.growable.footprint_depth-.04F},concrete);
        box("Domestic street channel grate",{0,.087F,4.10F},{doc.growable.footprint_width-.25F,.014F,.12F},silver);
        box("Domestic street channel slot",{-doc.growable.footprint_width*.5F+.22F,.097F,4.10F},{.045F,.008F,.09F},metal);
        repeat(static_cast<unsigned>((doc.growable.footprint_width-.44F)/.17F),1,1,{.17F,0,0});
    }
    void restrained_stains(float plane,std::span<const P> streaks) {
        for(const auto& p:streaks)box("Domestic local rain trace",{p[0],p[1],plane},{.028F,p[2],.004F},age);
    }
};

inline AssetDocument teal_document() {
    Builder b(82);b.apron();
    constexpr float front=2.91F,back=-3.51F;
    const auto shutter=b.material("Sand beige rolling shutter",{.65F,.62F,.49F,1},.77F);
    const auto fascia=b.material("Faded cyan enamel fascia",{.33F,.62F,.61F,1},.68F);
    const auto grout=b.material("Teal tile recessed grout",{.18F,.235F,.23F,1},.88F);
    const auto red=b.material("Generic vending machine red",{.55F,.085F,.06F,1},.53F);
    const auto white=b.material("Generic vending machine white",{.88F,.86F,.77F,1},.58F);
    b.box("Site ground structural slab",{0,.10F,-.30F},{7.F,.04F,6.60F},b.concrete);
    for(float y:{3.12F,6.12F,8.94F})b.box("Site continuous floor slab",{0,y,-.30F},{7.F,.16F,6.60F},b.plaster);
    b.panel("Site ground front piers and lintel",false,front,-3.5F,3.5F,.12F,3.04F,b.plaster,
        {{-3.24F,-.94F,.12F,2.49F},{-.68F,1.62F,.12F,2.49F},{2.04F,3.08F,.12F,2.28F}});
    for(float x:{-2.09F,.47F}) {
        b.box("Site closed beige roller shutter",{x,1.30F,front-.025F},{2.30F,2.36F,.055F},shutter);
        b.box("Domestic roller shutter corrugation",{x,.18F,front+.017F},{2.25F,.018F,.013F},b.silver);b.repeat(1,31,1,{0,.074F,0});
        for(float u:{x-1.16F,x+1.16F})b.box("Site shutter metal guide",{u,1.30F,front+.06F},{.065F,2.37F,.10F},b.silver);
        b.box("Site shutter bottom rail",{x,.16F,front+.04F},{2.29F,.06F,.09F},b.metal);
        b.box("Domestic shutter recessed handle",{x,.88F,front+.018F},{.23F,.065F,.016F},b.metal);
    }
    b.box("Site broad faded cyan sign fascia",{-.79F,2.83F,3.09F},{5.56F,.60F,.27F},fascia);
    b.box("Site sign weather cap",{-.79F,3.15F,3.11F},{5.65F,.045F,.37F},b.silver);
    b.door(2.56F,2.87F,.13F,1.02F);
    b.box("Site right entrance short awning",{2.70F,2.57F,3.20F},{1.61F,.07F,.84F},b.metal);
    b.rod("Domestic canopy brace",{3.40F,2.21F,3.01F},{3.40F,2.53F,3.58F},.032F,b.metal);
    // Actual tile-clad aperture wall, with a projecting left window bay.
    b.panel("Site teal middle aperture wall",false,front,-3.5F,3.5F,3.20F,6.04F,b.tile,
        {{-3.12F,-.66F,3.83F,5.51F},{-.15F,.27F,3.79F,5.47F},{.76F,3.03F,3.92F,5.50F}});
    b.window("Site projecting left aluminum window",false,3.19F,-1.89F,4.67F,2.46F,1.68F);
    for(float x:{-3.145F,-.635F})b.box("Site tiled bay cheek",{x,4.67F,3.08F},{.05F,1.76F,.40F},b.tile);
    for(float y:{3.78F,5.56F})b.box("Site tiled bay horizontal return",{-1.89F,y,3.08F},{2.56F,.10F,.40F},b.tile);
    b.window("Site narrow middle window",false,front,.06F,4.63F,.42F,1.68F,false);
    b.window("Site right sliding window",false,front,1.895F,4.71F,2.27F,1.58F);
    const auto darker=b.material("Middle right shaded glazing",{.115F,.17F,.175F,1},.31F);
    for(auto& object:b.doc.objects)if(object.name=="Site right sliding window glazing")object.face_materials.fill(darker);
    // Flat grout ribbons share the same tile module around both corners.
    // They are clipped to solid wall spans and remain editable Near detail.
    const auto tile_grid=[&](const AssetObject& o,bool side) {
        const unsigned u=side?2U:0U;
        const float x0=o.position[u]-o.dimensions[u]*.5F,x1=o.position[u]+o.dimensions[u]*.5F;
        const float y0=o.position[1]-o.dimensions[1]*.5F,y1=o.position[1]+o.dimensions[1]*.5F;
        const float gx=-3.42F+std::ceil((x0+.008F+3.42F)/.145F)*.145F;
        const float gy=3.24F+std::ceil((y0+.008F-3.24F)/.145F)*.145F;
        const auto ribbon=[&](const char* name,float x,float y,float w,float h) {
            auto& line=b.box(name,side?Builder::P{std::copysign(3.505F,o.position[0]),y,x}:Builder::P{x,y,3.005F},
                side?Builder::P{h,.004F,w}:Builder::P{w,.004F,h},grout);
            line.kind=AssetObjectKind::Plane;
            line.rotation_degrees=side?Builder::P{0,0,o.position[0]>0?-90.F:90.F}:Builder::P{90,0,0};
        };
        if(gx<x1-.008F && o.dimensions[1]>.025F) {
            ribbon("Domestic teal vertical tile grout",gx,o.position[1],.007F,o.dimensions[1]-.01F);
            const auto n=static_cast<unsigned>(std::floor((x1-.008F-gx)/.145F))+1;
            b.repeat(side?1:n,1,side?n:1,side?Builder::P{0,0,.145F}:Builder::P{.145F,0,0});
        }
        if(gy<y1-.008F && o.dimensions[u]>.025F) {
            ribbon("Domestic teal horizontal tile grout",o.position[u],gy,o.dimensions[u]-.01F,.007F);
            b.repeat(1,static_cast<unsigned>(std::floor((y1-.008F-gy)/.145F))+1,1,{0,.145F,0});
        }
    };
    const auto wall_parts=b.doc.objects;
    for(const auto& o:wall_parts)if(o.name=="Site teal middle aperture wall")tile_grid(o,false);
    b.panel("Site upper ivory aperture wall",false,front,-3.5F,3.5F,6.20F,8.86F,b.plaster,
        {{-3.10F,-.56F,6.46F,8.27F},{.54F,2.79F,6.94F,8.30F}});
    b.window("Site upper balcony sliding window",false,front,-1.83F,7.365F,2.54F,1.81F);
    for(auto& object:b.doc.objects)if(object.name=="Site upper balcony sliding window flat hood")object.position[1]+=.08F;
    b.window("Site upper right sliding window",false,front,1.665F,7.62F,2.25F,1.36F);
    b.guard(-1.82F,6.34F,3.65F,2.96F,.66F);
    b.box("Site upper right storm shutter housing",{3.12F,7.63F,3.03F},{.51F,1.44F,.17F},shutter);
    b.box("Domestic storm shutter rib",{2.93F,7.63F,3.125F},{.015F,1.38F,.012F},b.silver);b.repeat(7,1,1,{.065F,0,0});
    // Secondary elevations are authored assumptions, with tile corner returns.
    for(float side:{-3.41F,3.41F})for(int floor=0;floor<3;++floor) {
        const float y0=floor==0?.12F:floor==1?3.20F:6.20F,y1=floor==0?3.04F:floor==1?6.04F:8.86F;
        const float wy=y0+1.58F;
        b.panel("Site side aperture wall",true,side,-3.42F,2.82F,y0,y1,floor==1?b.tile:b.plaster,{{-2.50F,-1.28F,wy-.51F,wy+.51F}});
        b.window("Site side aluminum window",true,side,-1.89F,wy,1.22F,1.02F);
    }
    const auto side_parts=b.doc.objects;
    for(const auto& o:side_parts)if(o.name=="Site side aperture wall" && o.face_materials[0]==b.tile)tile_grid(o,true);
    for(int floor=0;floor<3;++floor) {
        const float y0=floor==0?.12F:floor==1?3.20F:6.20F,y1=floor==0?3.04F:floor==1?6.04F:8.86F;
        const float wy=y0+1.55F;
        b.panel("Site rear aperture wall",false,back,-3.5F,3.5F,y0,y1,b.plaster,{{-2.52F,-1.20F,wy-.48F,wy+.48F},{.77F,2.29F,wy-.48F,wy+.48F}});
        for(float x:{-1.86F,1.53F})b.window("Site rear aluminum window",false,back,x,wy,x<0?1.32F:1.52F,.96F);
    }
    // Front/back slopes use adjoining coplanar editable strips. The two
    // triangular hip prisms close their tapered ends with continuous slopes.
    const float roof_angle=std::atan2(.84F,3.76F)*57.2957795F;
    for(float side:{-1.F,1.F})for(unsigned row=0;row<30;++row) {
        const float t=(float(row)+.5F)/30.F;
        auto& strip=b.box("Site hipped roof course [face +Y]",{0,9.015F+t*.84F,-.30F+side*3.76F*(1-t)},
            {7.92F-2.F*t*2.8F,.065F,std::hypot(3.76F,.84F)/30.F},b.roof);
        strip.rotation_degrees[0]=side*roof_angle;
    }
    for(float side:{-1.F,1.F}) {
        auto& hip=b.box("Site hipped roof end slope",{side*(3.96F-2.8F/3.F),9.295F,-.30F},
            {7.52F*1.154701F,.065F,std::hypot(2.8F,.84F)*1.333333F},b.roof);
        hip.kind=AssetObjectKind::Cylinder;hip.segments=3;
        hip.rotation_degrees={-std::atan2(.84F,2.8F)*57.2957795F,-side*90.F,0};
    }
    for(float side:{-1.F,1.F})for(float end:{-1.F,1.F})
        b.rod("Site dark hip seam cap",{side*3.96F,9.05F,-.30F+end*3.76F},
            {side*1.16F,9.89F,-.30F},.075F,b.roof);
    b.box("Site dark hip ridge cap",{0,9.875F,-.30F},{2.42F,.10F,.18F},b.roof);
    for(float z:{3.40F,-4.0F})b.box("Site deep eave fascia and gutter",{0,8.98F,z},{7.92F,.15F,.14F},b.metal);
    for(float x:{-3.92F,3.92F})b.box("Site side deep eave fascia",{x,8.98F,-.30F},{.10F,.15F,7.42F},b.metal);
    b.downpipe(-3.62F,3.05F,8.98F);b.downpipe(3.62F,-3.60F,8.98F);
    b.ac(2.11F,6.55F,3.22F);b.meters(3.28F,-3.67F);
    b.box("Domestic front service cable vertical",{3.39F,5.36F,3.018F},{.025F,6.20F,.025F},b.metal);
    b.box("Domestic front service cable horizontal",{.10F,6.16F,3.04F},{6.64F,.027F,.027F},b.metal);
    b.rod("Domestic dish mounting arm",{-3.45F,7.75F,2.7F},{-3.81F,8.0F,2.85F},.043F,b.silver);
    auto& dish=b.box("Domestic small satellite dish",{-3.82F,8.17F,2.87F},{.51F,.07F,.51F},b.enamel);
    dish.kind=AssetObjectKind::Cylinder;dish.segments=20;dish.rotation_degrees[0]=58;
    b.rod("Domestic satellite feed arm",{-3.82F,8.0F,2.9F},{-3.82F,8.16F,3.23F},.018F,b.silver);
    // Generic, unlettered vending machine in the separate right frontage.
    b.box("Domestic generic vending body",{3.60F,.995F,3.43F},{.72F,1.79F,.59F},red);
    b.box("Domestic vending white display surround",{3.60F,1.24F,3.735F},{.62F,1.02F,.025F},white);
    b.box("Domestic vending dark display",{3.52F,1.36F,3.753F},{.41F,.65F,.015F},b.glass);
    b.box("Domestic vending product cans",{3.37F,1.16F,3.768F},{.055F,.13F,.024F},white);b.repeat(4,3,1,{.095F,.19F,0});
    b.box("Domestic vending coin panel",{3.81F,1.09F,3.755F},{.095F,.34F,.025F},b.metal);
    b.box("Domestic vending pickup recess",{3.59F,.38F,3.738F},{.52F,.20F,.019F},b.shade);
    for(float y:{.16F,.42F}) {
        b.box("Domestic stackable crate base",{1.65F,y,3.39F},{.46F,.045F,.35F},b.pipe);
        for(float x:{1.43F,1.87F})b.box("Domestic crate short wall",{x,y+.11F,3.39F},{.022F,.22F,.35F},b.pipe);
        for(float z:{3.225F,3.555F}) {
            b.box("Domestic crate rim",{1.65F,y+.21F,z},{.46F,.035F,.025F},b.pipe);
            b.box("Domestic crate open lattice",{1.45F,y+.12F,z},{.018F,.15F,.025F},b.pipe);b.repeat(6,1,1,{.078F,0,0});
        }
    }
    const std::array<Builder::P,7> stains{{{-3.01F,6.53F,.39F},{-.64F,6.51F,.43F},{.62F,6.75F,.25F},{2.70F,6.61F,.51F},{-3.02F,2.54F,.16F},{-.89F,2.52F,.18F},{1.47F,2.53F,.15F}}};
    b.restrained_stains(3.002F,stains);
    b.doc.appearances.push_back({"teal-reference","Faded teal / ivory",82,{{b.tile,b.doc.materials[b.tile]}}});
    auto sage=b.doc.materials[b.tile];sage.base_color={.30F,.45F,.39F,1};
    auto muted=b.doc.materials[fascia];muted.base_color={.43F,.59F,.54F,1};
    b.doc.appearances.push_back({"teal-soft-sage","Soft sage tile / ivory",18,{{b.tile,sage},{fascia,muted}}});
    return b.doc;
}

inline AssetDocument ochre_document() {
    Builder b(83);b.apron();
    constexpr float front=2.71F,back=-3.31F;
    const auto brick=b.material("Small planter fired brick",{.42F,.23F,.14F,1},.9F);
    const auto soil=b.material("Planter dark soil",{.20F,.18F,.12F,1},1.F);
    const auto tilelight=b.material("Clay roof occasional lighter tile",{.43F,.22F,.13F,1},.88F);
    b.box("Site ground floor slab",{0,.10F,-.30F},{9.F,.04F,6.20F},b.concrete);
    b.box("Site continuous upper floor slab",{0,2.93F,-.30F},{9.F,.18F,6.20F},b.plaster);
    b.box("Site continuous roof ceiling",{0,5.74F,-.30F},{9.F,.14F,6.20F},b.plaster);
    b.panel("Site ground aperture wall",false,front,-4.5F,4.5F,.12F,2.84F,b.plaster,
        {{-4.10F,-.72F,.12F,2.63F},{1.03F,2.09F,.12F,2.28F},{2.81F,3.89F,1.29F,2.16F}});
    b.panel("Site upper aperture wall",false,front,-4.5F,4.5F,3.02F,5.67F,b.plaster,
        {{-3.88F,-1.32F,3.55F,5.13F},{1.30F,3.90F,3.55F,5.13F},{-.28F,.28F,4.10F,4.94F}});
    for(float x:{-2.60F,2.60F}) {
        b.window("Site broad upper sliding window",false,front,x,4.34F,x<0?2.56F:2.60F,1.58F);
        b.guard(x,3.47F,3.08F,2.82F,.28F);
        b.box("Site deep upper window hood",{x,5.25F,2.96F},{2.97F,.075F,.75F},b.metal);
        for(float u:{x-1.28F,x+1.28F})b.rod("Domestic hood bracket",{u,5.01F,2.82F},{u,5.21F,3.27F},.025F,b.metal);
    }
    // Narrow center bay projects independently of the two wide upstairs bays.
    b.panel("Site projecting center plaster bay",false,2.995F,-.49F,.49F,2.84F,5.67F,b.plaster,{{-.28F,.28F,4.10F,4.94F}});
    for(float x:{-.445F,.445F})b.box("Site center bay return",{x,4.255F,2.85F},{.09F,2.83F,.38F},b.plaster);
    b.window("Site narrow center bay window",false,2.995F,0,4.52F,.56F,.84F,false);
    b.box("Site center bay hood",{0,5.015F,3.10F},{.77F,.05F,.41F},b.metal);
    b.door(1.56F,2.68F,.13F,1.04F);
    b.box("Site entry timber canopy",{1.56F,2.48F,3.04F},{1.51F,.09F,.77F},b.wood);
    for(float x:{.94F,2.18F})b.rod("Domestic entry canopy brace",{x,2.15F,2.81F},{x,2.435F,3.34F},.038F,b.wood);
    b.window("Site lower barred window",false,front,3.35F,1.725F,1.08F,.87F,false);
    b.box("Site window security bar top",{3.35F,2.14F,2.90F},{1.15F,.03F,.035F},b.metal);
    b.box("Site window security bar bottom",{3.35F,1.30F,2.90F},{1.15F,.03F,.035F},b.metal);
    b.box("Domestic window security pickets",{2.84F,1.72F,2.90F},{.020F,.84F,.025F},b.metal);b.repeat(7,1,1,{.17F,0,0});
    // Garage is an actual void below the supported upper slab. Its rear wall
    // and side partition enclose a 3.2m-deep work bay; no decorative car is added.
    b.box("Site garage rear shadow wall",{-2.41F,1.48F,-.63F},{3.38F,2.72F,.16F},b.shade);
    b.box("Site garage right supporting partition",{-.64F,1.48F,1.03F},{.16F,2.72F,3.48F},b.plaster);
    b.box("Site garage exposed lintel",{-2.41F,2.75F,2.73F},{3.58F,.22F,.28F},b.wood);
    for(float x:{-4.08F,-.74F})b.box("Site garage gate fixed jamb",{x,1.37F,2.82F},{.065F,2.50F,.10F},b.pipe);
    b.box("Site accordion gate top track",{-2.41F,2.615F,2.855F},{3.40F,.055F,.13F},b.pipe);
    b.box("Site accordion gate bottom track",{-2.41F,.132F,2.855F},{3.40F,.024F,.10F},b.silver);
    // Part-folded gate: compressed diamond lattice occupies only the left
    // 0.66m. Vertical pivots alternate in depth, showing folded steel leaves.
    for(int i=0;i<6;++i) {
        const float x=-4.035F+float(i)*.115F,z=2.87F+(i%2?.055F:0.F);
        b.box("Site accordion gate pivot upright",{x,1.375F,z},{.025F,2.43F,.027F},b.pipe);
        for(int tier=0;tier<3;++tier) {
            const float y=.20F+float(tier)*.78F;
            b.rod("Site accordion gate diagonal lattice",{x,y,z},{x+.115F,y+.76F,z+.018F},.024F,b.pipe);
            b.rod("Site accordion gate crossing lattice",{x,y+.76F,z+.022F},{x+.115F,y,z+.04F},.024F,b.pipe);
        }
    }
    b.box("Domestic folded gate handle",{-3.43F,1.28F,2.99F},{.045F,.23F,.08F},b.silver);
    b.box("Domestic garage shelf board",{-3.70F,1.05F,-.40F},{.55F,.055F,.35F},b.wood);
    for(float x:{-3.92F,-3.47F})b.box("Domestic shelf support leg",{x,.565F,-.40F},{.055F,.97F,.055F},b.wood);
    b.box("Domestic garage storage box",{-3.70F,1.24F,-.40F},{.39F,.32F,.28F},b.pipe);
    for(float side:{-4.41F,4.41F})for(int floor=0;floor<2;++floor) {
        const float y0=floor==0?.12F:3.02F,y1=floor==0?2.84F:5.67F,wy=y0+1.61F;
        b.panel("Site side aperture wall",true,side,-3.22F,2.62F,y0,y1,b.plaster,{{-2.12F,-.94F,wy-.43F,wy+.43F}});
        b.window("Site side utility sash",true,side,-1.53F,wy,1.18F,.86F);
    }
    for(int floor=0;floor<2;++floor) {
        const float y0=floor==0?.12F:3.02F,y1=floor==0?2.84F:5.67F,wy=y0+1.59F;
        b.panel("Site rear aperture wall",false,back,-4.5F,4.5F,y0,y1,b.plaster,
            {{-3.23F,-1.77F,wy-.49F,wy+.49F},{1.70F,3.30F,wy-.49F,wy+.49F}});
        for(float x:{-2.50F,2.50F})b.window("Site rear aluminum window",false,back,x,wy,x<0?1.46F:1.60F,.98F);
    }
    // Front and rear triangular gables; the ridge runs along the street-depth
    // axis. Deep side eaves and front bargeboards expose the timber roof framing.
    const float run=4.98F,rise=.94F,angle=std::atan2(rise,run)*57.2957795F;
    for(float side:{-1.F,1.F}) {
        auto& slope=b.box("Site shallow clay roof slope",{side*run*.5F,6.19F,-.30F},
            {std::hypot(run,rise),.13F,7.16F},b.roof);
        slope.rotation_degrees[2]=-side*angle;
        b.box("Site timber eave fascia",{side*4.94F,5.68F,-.30F},{.11F,.17F,7.16F},b.wood);
        b.box("Site side rain gutter",{side*5.035F,5.66F,-.30F},{.13F,.11F,7.24F},b.pipe);
        for(unsigned row=0;row<12;++row) {
            const float t=(float(row)+.20F)/12.F;
            b.box("Domestic clay tile overlapping course",{side*run*(1-t),5.79F+t*rise,-.30F},
                {.055F,.027F,7.13F},b.roof).rotation_degrees[2]=-side*angle;
        }
        for(unsigned col=0;col<23;++col) {
            const float z=-3.79F+float(col)*.317F;
            b.box("Domestic clay tile raised roll",{side*run*.5F,6.27F,z},
                {std::hypot(run,rise),.043F,.037F},b.roof).rotation_degrees[2]=-side*angle;
        }
        for(unsigned i=0;i<13;++i)b.box("Domestic exposed timber side rafter end",
            {side*4.69F,5.67F,-3.60F+float(i)*.55F},{.65F,.105F,.075F},b.wood).rotation_degrees[2]=-side*angle;
        for(float z:{3.23F,-3.83F}) {
            b.box("Site front and rear sloping bargeboard",{side*run*.5F,6.14F,z},
                {std::hypot(run,rise),.15F,.12F},b.wood).rotation_degrees[2]=-side*angle;
            // Short exposed ends beneath the overhanging gable roof, attached
            // to the wall and bargeboard rather than floating decoration.
            for(unsigned i=0;i<9;++i) {
                const float x=side*(.28F+float(i)*.54F),y=6.66F-std::abs(x)/run*rise-.11F;
                b.box("Domestic exposed front gable rafter end",{x,y,z>0?3.00F:-3.60F},
                    {.075F,.105F,.54F},b.wood);
            }
        }
    }
    for(float z:{2.71F,-3.31F}) {
        auto& gable=b.box("Site shallow triangular gable closure",{0,5.77F+.83F/3.F,z},
            {9.F*1.154701F,.18F,.83F*1.333333F},b.plaster);
        gable.kind=AssetObjectKind::Cylinder;gable.segments=3;gable.rotation_degrees={-90,0,0};
        // Project the sill slightly beyond the ceiling edge: coincident front
        // faces produced a dark seam where the triangular infill meets the slab.
        b.box("Site front and rear gable sill closure",{0,5.745F,z+(z>0?.16F:-.16F)},
            {9.08F,.20F,.16F},b.plaster);
    }
    b.box("Site clay ridge cap",{0,6.73F,-.30F},{.20F,.14F,7.21F},b.roof);
    for(int i=0;i<5;++i)b.box("Domestic occasional replaced clay tile",
        {2.15F-float(i%2)*1.10F,6.31F+float(i%2)*.21F,-3.0F+float(i)*1.35F},
        {.34F,.026F,.285F},tilelight).rotation_degrees[2]=-angle;
    b.downpipe(-4.65F,3.08F,5.67F);b.downpipe(4.64F,-3.43F,5.66F);
    b.box("Site front gutter outlet elbow",{-4.84F,5.64F,3.08F},{.43F,.075F,.075F},b.pipe);
    b.box("Site rear gutter outlet elbow",{4.84F,5.64F,-3.43F},{.43F,.075F,.075F},b.pipe);
    // Services cross just below the floor band, away from pedestrian headroom.
    b.box("Site faded blue facade service pipe",{.13F,2.73F,2.87F},{8.51F,.05F,.05F},b.pipe);
    b.box("Site service pipe descent",{.55F,1.41F,2.87F},{.05F,2.65F,.05F},b.pipe);
    for(float x:{-3.1F,-1.5F,.55F,2.4F,3.8F})b.box("Domestic service pipe wall clip",{x,2.73F,2.85F},{.11F,.045F,.11F},b.silver);
    b.ac(-3.95F,3.10F,3.10F);b.meters(.35F,2.875F);
    b.box("Domestic rear water heater",{.10F,1.67F,-3.53F},{.43F,.67F,.25F},b.enamel);
    for(float x:{-.01F,.21F})b.box("Domestic rear heater pipe",{x,.80F,-3.46F},{.025F,1.05F,.027F},b.pipe);
    // A low brick planter is beside the doorway, never in its approach.
    b.box("Site planter soil",{2.75F,.21F,3.31F},{.79F,.24F,.43F},soil);
    for(float x:{2.31F,3.19F})b.box("Site planter brick end",{x,.25F,3.31F},{.10F,.34F,.62F},brick);
    for(float z:{3.05F,3.57F})b.box("Site planter brick side",{2.75F,.25F,z},{.81F,.34F,.10F},brick);
    const auto mortar=b.material("Planter pale mortar joints",{.56F,.49F,.37F,1},.96F);
    for(float y:{.19F,.30F})b.box("Domestic planter bed joint",{2.75F,y,3.623F},{.82F,.012F,.007F},mortar);
    for(int row=0;row<3;++row)for(int col=0;col<4;++col) {
        const float x=2.40F+float(col)*.22F+float(row%2)*.055F;
        if(x<3.15F)b.box("Domestic planter brick end joint",{x,.145F+float(row)*.11F,3.623F},{.012F,.10F,.007F},mortar);
    }
    const auto green=b.material("Planter hardy green leaves",{.26F,.34F,.16F,1},.92F);
    for(int i=0;i<9;++i) {
        const float x=2.42F+float(i)*.079F;
        b.rod("Domestic planter weed stem",{x,.33F,3.31F},{x+.04F,.56F+float(i%3)*.05F,3.30F},.015F,green);
        b.box("Domestic planter narrow leaf",{x,.47F,3.34F},{.12F,.012F,.035F},green).rotation_degrees[2]=float(i%2?25:-30);
    }
    const std::array<Builder::P,8> stains{{{-3.85F,3.31F,.26F},{-1.34F,3.26F,.38F},{1.30F,3.32F,.23F},{3.89F,3.24F,.43F},{-.29F,3.91F,.24F},{.28F,3.87F,.29F},{4.19F,2.36F,.53F},{-4.22F,2.42F,.38F}}};
    b.restrained_stains(2.802F,stains);
    b.doc.appearances.push_back({"ochre-reference","Warm ochre / red clay",86,{{b.plaster,b.doc.materials[b.plaster]}}});
    auto cream=b.doc.materials[b.plaster];cream.base_color={.85F,.78F,.59F,1};
    auto paleage=b.doc.materials[b.age];paleage.base_color={.70F,.63F,.45F,1};
    b.doc.appearances.push_back({"ochre-pale-cream","Pale cream / red clay",14,{{b.plaster,cream},{b.age,paleage}}});
    for(std::size_t i=0;i<b.doc.objects.size();++i)b.doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return b.doc;
}
AssetDocument document(std::size_t slot) {return slot==82?teal_document():ochre_document();}

// Distant box silhouette retains each tier, roof, sign/garage void and large
// window patches. No Near services, grilles, grout or household props survive.
AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    const bool teal=index(source)==82;
    const auto mat=[&](std::string_view name) {
        for(std::size_t i=0;i<source.materials.size();++i)
            if(source.materials[i].name==name)return static_cast<std::uint16_t>(i);
        return std::uint16_t{};
    };
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t material) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(material);doc.objects.push_back(o);
    };
    const auto wall=mat("Maintained mineral plaster");
    if(teal) {
        box("Far ground block",{0,1.62F,-.34F},{7.F,3.F,6.28F},wall);
        box("Far teal middle block",{0,4.62F,-.34F},{7.F,3.F,6.28F},mat("Glazed teal square tile"));
        box("Far ivory upper block",{0,7.62F,-.34F},{7.F,3.F,6.28F},wall);
        // Deliberately coarse box silhouette at Far; no near roof-course mesh.
        for(unsigned row=0;row<7;++row) {
            const float t=float(row)/7.F;
            box("Far hipped roof silhouette",{0,9.03F+t*.84F,-.30F},
                {7.92F-2.F*t*2.8F,.145F,7.52F*(1-t)+.13F},mat("Dark weathered roof"));
        }
    } else {
        box("Far garage left support",{-4.30F,1.48F,-.30F},{.40F,2.72F,6.20F},wall);
        box("Far ground right block",{1.89F,1.48F,-.35F},{5.22F,2.72F,6.10F},wall);
        box("Far garage rear volume",{-2.41F,1.48F,-2.02F},{3.38F,2.72F,2.76F},wall);
        box("Far upper block",{0,4.34F,-.365F},{9.F,2.98F,6.09F},wall);
    }
    for(const auto& o:source.objects) {
        const std::string_view n=o.name;
        if(n.starts_with("Domestic "))continue;
        const bool mass=n=="Site swept concrete apron";
        const bool roof=n=="Site dark hip ridge cap" || (!teal &&
            (n=="Site shallow clay roof slope" || n=="Site clay ridge cap" || n=="Site shallow triangular gable closure"));
        // Side windows are omitted in the box silhouette; front/rear large
        // patches remain outside the cores, with resolved appearance materials.
        const bool opening=(n.find("glazing")!=n.npos && n.find("side")==n.npos) ||
            n=="Site closed beige roller shutter" || n=="Site dark timber pedestrian door";
        const bool identity=n=="Site broad faded cyan sign fascia" || n=="Site right entrance short awning" ||
            n=="Site projecting center plaster bay" || n=="Site center bay return" || n=="Site tiled bay cheek" ||
            n=="Site tiled bay horizontal return" || n=="Site garage rear shadow wall" ||
            n=="Site garage exposed lintel" || n=="Site entry timber canopy" || n=="Site balcony supported floor";
        if(mass||roof||opening||identity)doc.objects.push_back(o);
    }
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::older_neighborhood
