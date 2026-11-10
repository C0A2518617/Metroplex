// Japanese ground-floor shop kits; owner B. No continuous weathering here.
#include "engine/assets/procgen/signs_kit.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets::procgen {
namespace {
struct ShopMaterials {
    std::uint16_t wall, metal, wood, glass, dark, floor, shutter, fabric, boards, goods;
    explicit ShopMaterials(DocumentBuilder& b, std::string_view trade) {
        wall=b.material(Semantic::WallPlaster,"Shop plaster reveals","",{.81F,.79F,.70F,1});
        metal=b.material(Semantic::Trim,"Shop satin aluminium sash","",{.44F,.47F,.46F,1},.42F,.28F);
        wood=b.material(Semantic::WallWood,"Shop stained timber joinery","",{.30F,.22F,.15F,1});
        glass=b.material(Semantic::ShopGlass,"One shop room per pane","",{.70F,.78F,.77F,1},.21F,.24F,0,1);
        dark=b.material(Semantic::Door,"Shop shaded interior recess","",{.12F,.15F,.14F,1});
        floor=b.material(Semantic::Ground,"Shop cleanable threshold","",{.57F,.57F,.52F,1});
        shutter=b.material(Semantic::Metal,"Galvanized shop shutter","",{.57F,.59F,.56F,1},.69F,.12F);
        fabric=b.material(Semantic::Fabric,"Shop indigo split curtain","",{.17F,.25F,.27F,1});
        boards=b.material(Semantic::Boards,"Weathered entrance plywood","",{.43F,.35F,.24F,1});
        const std::array<float,4> goods_color=trade=="鮮魚" ? std::array<float,4>{.57F,.64F,.65F,1} :
            trade=="精肉" ? std::array<float,4>{.57F,.27F,.22F,1} : std::array<float,4>{.40F,.49F,.24F,1};
        goods=b.material(Semantic::Trim,"Unbranded produce display","",goods_color);
    }
};

void opening_frame(DocumentBuilder& b, float x, float y0, float top, float z,
    float width, std::uint16_t material) {
    for (float direction : {-1.F,1.F})
        b.box("[lod:body] Shop opening jamb",{x+direction*(width*.5F-.025F),(top+y0)*.5F,z},
            {.05F,top-y0,.095F},material);
    for (float y : {y0,top})
        b.box("[lod:body] Shop opening head or sill",{x,y,z},{width,.045F,.11F},material);
}

void glazing(DocumentBuilder& b, float x, float bottom, float top, float z,
    float width, const ShopMaterials& m, bool timber, bool office, const SignSpec& wordmark) {
    const auto frame=timber ? m.wood : m.metal;
    // Each leaf is a separate Plane with a full 0..1 room UV, not a tiled box.
    const float door_width=std::min(1.30F,width*.43F), display=width-door_width-.07F;
    const float door_x=x+width*.5F-door_width*.5F-.025F;
    const float sill=timber ? bottom+.12F : bottom+.40F;
    if (display>.12F) {
        const float display_x=x-width*.5F+display*.5F+.025F;
        b.box("[lod:body] Shop supported display waist wall",{display_x,(bottom+sill)*.5F,z-.02F},
            {display,sill-bottom,.13F},timber ? m.wood : m.wall);
        b.pane("[lod:body][cond<2] Shop FIX display pane",{display_x,(sill+top)*.5F,z-.018F},
            display-.04F,top-sill-.05F,0,m.glass);
        opening_frame(b,display_x,sill,top,z,display,frame);
        if (office) {
            const auto& entry=signs::lookup(wordmark,"small-office");
            const auto letters=b.material(Semantic::Sign,"Glass mounted vinyl lettering","",{.88F,.87F,.76F,1});
            // The printed panel uses the catalog rather than per-character mesh.
            const auto printed=b.material(Semantic::Sign,"Glass mounted fictional office name",entry.clean,{1,1,1,1},.7F,.02F,0,1);
            const float printed_width=std::min(display*.82F,1.12F), printed_height=printed_width/entry.aspect;
            b.box("[lod:mid][cond<2] Glass lettering thin carrier",{display_x,top-.59F,z+.018F},
                {printed_width+.025F,printed_height+.025F,.018F},letters);
            b.pane("[lod:mid][cond<2] Glass lettering print",{display_x,top-.59F,z+.031F},
                printed_width,printed_height,0,printed);
        }
    }
    opening_frame(b,door_x,bottom,top,z+.02F,door_width,frame);
    for (float leaf : {-.25F,.25F})
        b.pane("[lod:body][cond<2] Shop sliding entrance leaf",{door_x+leaf*door_width,(bottom+top)*.5F,z+.008F},
            door_width*.5F-.035F,top-bottom-.06F,0,m.glass);
    b.box("[lod:mid][cond<2] Shop entrance meeting stile",{door_x,(bottom+top)*.5F,z+.055F},
        {.035F,top-bottom,.05F},frame);
    b.box("[lod:near][cond<2] Shop sliding door handle",{door_x+.09F,bottom+.95F,z+.085F},
        {.025F,.20F,.045F},m.metal);
    if (timber) {
        const int count=std::clamp(int(width/.15F),3,40);
        auto& lattice=b.box("[lod:mid][cond<2] Shop vertical timber lattice",{x-width*.5F+.09F,(bottom+top)*.5F,z+.09F},
            {.027F,top-bottom-.08F,.035F},m.wood);
        lattice.array_count[0]=static_cast<unsigned>(count);
        lattice.array_spacing[0]=(width-.18F)/float(count-1);
        b.box("[lod:mid][cond<2] Shop timber lattice crossrail",{x,bottom+.84F,z+.10F},{width,.04F,.04F},m.wood);
    }
}

void closure(DocumentBuilder& b, float x, float bottom, float top, float z, float width,
    const ShopMaterials& m, bool raised_visible) {
    b.box("[lod:body] Shop shutter roll box",{x,top+.10F,z+.07F},{width+.10F,.23F,.28F},m.shutter);
    for (float direction : {-1.F,1.F})
        b.box("[lod:mid] Shop shutter guide rail",{x+direction*(width*.5F-.025F),(bottom+top)*.5F,z+.07F},
            {.05F,top-bottom,.09F},m.metal);
    if (raised_visible)
        b.box("[lod:mid][cond<2] Raised shutter bottom rail",{x,top-.12F,z+.09F},{width,.15F,.06F},m.shutter);
    // One shallow continuous sheet avoids holes between the corrugations.
    b.box("[lod:body][cond>=2] Closed abandoned shop shutter",{x,(bottom+top)*.5F,z+.07F},
        {width-.08F,top-bottom,.045F},m.shutter);
    const unsigned courses=std::max(2U,static_cast<unsigned>((top-bottom)/.095F));
    auto& ribs=b.box("[lod:mid][cond>=2] Closed shutter folded horizontal ribs",{x,bottom+.045F,z+.102F},
        {width-.09F,.013F,.02F},m.metal);
    ribs.array_count[1]=courses;
    ribs.array_spacing[1]=(top-bottom-.09F)/float(courses-1);
    const auto& letting=signs::lookup({SignKind::Standing,"テナント募集","red-white"},"");
    const auto paper=b.material(Semantic::Sign,"Vacant shop letting notice",letting.worn,{1,1,1,1},.9F,.01F,0,1);
    const float size=std::min(.46F,width*.64F);
    b.pane("[lod:mid][cond>=2] Vacant shop letting poster",{x,(bottom+top)*.5F+.09F,z+.119F},size,size,0,paper);
    for (int i=0;i<3;++i)
        b.oriented_box("[lod:mid][cond>=3] Ruined shop entrance boarding",{x,bottom+.36F+float(i)*.47F,z+.16F},
            {width-.06F,.22F,.055F},{0,0,i%2 ? 5.F : -4.F},m.boards);
}

void stall(DocumentBuilder& b, float x, float bottom, float top, float z, float width,
    const ShopMaterials& m, bool fish) {
    // The room plane is at the back of the recess, leaving an open serving edge.
    b.pane("[lod:body][cond<2] Open stall interior room",{x,(bottom+top)*.5F,z-.35F},
        width-.08F,top-bottom-.06F,0,m.glass);
    b.box("[lod:mid][cond<2] Stall solid display counter",{x,bottom+.55F,z+.17F},
        {width*.84F,.78F,.58F},m.wood);
    b.oriented_box("[lod:mid][cond<2] Stall inclined display top",{x,bottom+.99F,z+.18F},
        {width*.88F,.065F,.65F},{-8,0,0},m.wood);
    const int count=std::clamp(int(width/.45F),2,8);
    for (int i=0;i<count;++i) {
        const float px=x-width*.36F+float(i)*width*.72F/float(count-1);
        b.box("[lod:near][cond<2] Stall removable produce tray",{px,bottom+1.065F,z+.19F},
            {width*.67F/float(count),.11F,.43F},m.boards);
        for (int n=0;n<3;++n) {
            auto& fruit=b.box("[lod:near][cond<2] Stall unbranded seasonal produce",{px,bottom+1.15F,z+.05F+float(n)*.12F},
                fish ? std::array<float,3>{.20F,.045F,.075F} : std::array<float,3>{.11F,.09F,.10F},m.goods);
            fruit.kind=AssetObjectKind::Sphere; fruit.segments=6;
        }
    }
}

void tavern(DocumentBuilder& b, float x, float top, float z, float width, const ShopMaterials& m) {
    const auto lamp=b.material(Semantic::Emissive,"Warm paper shop lantern","",{.89F,.51F,.27F,1},.8F,.01F,.42F);
    const float px=x-width*.35F;
    b.box("[lod:mid] Lantern iron wall hook",{px,top-.12F,z+.19F},{.04F,.16F,.38F},m.metal);
    b.cylinder("[lod:mid][cond<2] Tavern warm paper lantern",{px,top-.48F,z+.34F},.15F,.43F,lamp,12);
    for (float y : {top-.68F,top-.28F})
        b.cylinder("[lod:mid][cond<2] Lantern dark end ring",{px,y,z+.34F},.115F,.035F,m.wood,10);
    b.box("[lod:mid] Tavern rope curtain rod",{x,top-.07F,z+.14F},{width*.65F,.04F,.04F},m.wood);
    const int ropes=std::clamp(int(width*.65F/.07F),4,36);
    auto& rope=b.box("[lod:near][cond<2] Tavern short rope curtain",{x-width*.31F,top-.41F,z+.14F},
        {.018F,.64F,.018F},m.fabric);
    rope.array_count[0]=static_cast<unsigned>(ropes);
    rope.array_spacing[0]=width*.62F/float(ropes-1);
}
} // namespace

void append_storefront(DocumentBuilder& b, const BuildingSpec& spec, const BuildingFrame& frame) {
    const bool shop=spec.ground==GroundFloorKind::Shop || spec.ground==GroundFloorKind::ShopHouse;
    const bool entrance=spec.ground==GroundFloorKind::Lobby || spec.ground==GroundFloorKind::Loading;
    if (!shop && !entrance) return;
    const auto& side=frame.sides[0];
    const float width=side.u1-side.u0, height=frame.ground_floor_height;
    if (width<.7F || height<1.6F) return;
    const float x=(side.u0+side.u1)*.5F, front=side.plane;
    const bool has_awning=std::any_of(spec.storefront.signs.begin(),spec.storefront.signs.end(),
        [](const SignSpec& s){return s.kind==SignKind::Awning;});
    if (entrance) {
        // A owns every Lobby/Loading wall, opening, and door.
        if (!has_awning && !spec.attachments.entrance_canopy) signs::canopy(b,x,height-.72F,front,width-.08F,false);
        signs::append(b,spec,frame);
        return;
    }
    const bool timber=spec.storefront.type=="wood-lattice" || spec.storefront.type=="izakaya";
    const bool cafe=spec.storefront.type=="cafe", open=spec.storefront.type=="open-stall";
    SignSpec wordmark{SignKind::WallLettering,"","ink-white"};
    for (const auto& sign : spec.storefront.signs) if (!sign.text.empty() && sign.kind!=SignKind::None) {
        wordmark.text=sign.text; wordmark.style=sign.style; break;
    }
    auto trade_spec=wordmark;
    trade_spec.kind=SignKind::Fascia;
    const auto trade=signs::lookup(trade_spec,spec.storefront.type).industry;
    const ShopMaterials m(b,trade);
    const float recess=.30F+.05F*float(spec.seed%7U); // 0.30..0.60 m, stable across runs
    const float back=front-recess, bottom=.12F, top=height-.76F;
    // A leaves this complete +Z ground-storey facade open for B.
    b.box("[lod:body] Shop facade fascia mounting band",{x,(top+height)*.5F,front-.035F},
        {width,height-top,.17F},m.wall);
    b.box("[lod:body] Recessed shop paved approach",{x,.065F,(front+back)*.5F},
        {width,.13F,recess+.18F},m.floor);
    b.box("[lod:body] Recessed shop soffit",{x,top-.025F,(front+back)*.5F},
        {width,.05F,recess+.03F},m.wall);
    const auto lamp=b.material(Semantic::Emissive,"shop entrance light","",{1.F,.82F,.58F,1.F},.6F,.02F,.65F);
    b.box("[lod:mid][cond<2] shop soffit light",{x,top-.061F,(front+back)*.5F},
        {std::min(width*.5F,1.2F),.025F,.14F},lamp);
    const int bays=std::clamp(int(spec.storefront.bays),1,std::min(16,std::max(1,int(width/.9F))));
    const float span=width/float(bays);
    for (int i=0;i<=bays;++i) {
        const float px=side.u0+float(i)*span;
        const float pier=i==0 || i==bays ? .12F : .13F;
        b.box("[lod:body] Shop bay structural pier and reveal",{px+(i==0 ? pier*.5F : i==bays ? -pier*.5F : 0.F),(bottom+top)*.5F,(front+back)*.5F},
            {pier,top-bottom,recess+.12F},timber ? m.wood : m.wall);
    }
    for (int i=0;i<bays;++i) {
        const float centre=side.u0+span*(float(i)+.5F), clear=span-.19F;
        if (open) stall(b,centre,bottom,top,back,clear,m,trade=="鮮魚");
        else if (cafe) {
            // A broad FIX bay with a slender independent entrance leaf.
            glazing(b,centre,bottom,top,back,clear,m,false,false,wordmark);
            b.box("[lod:near][cond<2] Cafe inside window counter",{centre-clear*.18F,.79F,back-.18F},
                {clear*.50F,.06F,.28F},m.wood);
        } else glazing(b,centre,bottom,top,back,clear,m,timber,spec.storefront.type=="small-office",wordmark);
        closure(b,centre,bottom,top,front-.10F,clear,m,spec.storefront.type=="shutter");
        if (spec.storefront.type=="izakaya") tavern(b,centre,top,back,clear,m);
    }
    if (!has_awning) signs::canopy(b,x,height-.72F,front,width-.08F,cafe);
    signs::append(b,spec,frame);
}
} // namespace metroplex::assets::procgen
