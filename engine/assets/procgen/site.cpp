#include "engine/assets/procgen/c_detail.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace metroplex::assets::procgen {
using namespace c_detail;

// Shared multiplier for calibrating hedge foliage under game lighting.
constexpr std::array<float,4> kHedgeTint{.60F,.36F,.30F,1.F};

void append_gallery_stairs(DocumentBuilder& b,const BuildingSpec& spec) {
    for (const auto& mass:spec.masses) {
        if (!mass.gallery_stairs) continue;
        const auto& first=mass.storeys.front();
        const auto& gallery=first.count>1U || mass.storeys.size()==1U ? first : mass.storeys[1];
        const float sign=gallery.gallery_front?1.F:-1.F;
        const float face=mass.z+sign*mass.depth*.5F;
        const float landing_z=face+sign*gallery.balcony_depth*.5F;
        const float landing_depth=gallery.balcony_depth;
        const auto steel=b.material(Semantic::Metal,"gallery stair painted steel","",{.30F,.33F,.33F,1.F},.60F,.12F);
        const auto treads=b.material(Semantic::Ground,"gallery stair non-slip treads","concrete001",{.58F,.60F,.59F,1.F});
        for (float side:{-1.F,1.F}) {
            if (!(mass.gallery_stairs & (side<0.F?1U:2U))) continue;
            const float edge=mass.x+side*mass.width*.5F;
            const auto pos=[&](float x,float y,float z){return P{edge+side*x,y,landing_z+sign*z};};
            const auto deck=[&](const char* label,float x,float y,float z,float w,float d) {
                b.box(label,pos(x,y-.065F,z),{w,.13F,d},treads);
            };
            const auto rod=[&](const char* name,P a,P c) {
                const auto delta=plus(c,scale(a,-1.F));
                b.oriented_box(name,scale(plus(a,c),.5F),{.045F,length(delta),.045F},rod_rotation(delta),steel);
            };
            const auto guard=[&](float x,float y,float z,float end_y,float end_z) {
                rod("[lod:mid] gallery stair handrail",pos(x,y+1.02F,z),pos(x,end_y+1.02F,end_z));
                const auto a=pos(x,y+.52F,z), c=pos(x,end_y+.52F,end_z);
                const auto spacing=scale(plus(c,scale(a,-1.F)),.25F);
                // Each element is one thin post. A stepped array would also
                // replicate the two coordinate offsets independently.
                for (unsigned i=0;i<5U;++i)
                    b.box("[lod:near] gallery stair upright",plus(a,scale(spacing,static_cast<float>(i))),
                        {.035F,1.0F,.035F},steel);
            };
            float base=ground_foundation_height(spec);
            for (std::size_t group=0;group<mass.storeys.size();++group) {
                const auto& floor=mass.storeys[group];
                const unsigned flights=floor.count-(group+1U==mass.storeys.size()?1U:0U);
                if (flights) {
                    const auto begin=b.document().objects.size();
                    const float rise=floor.height*.5F;
                    const unsigned steps=static_cast<unsigned>(std::ceil(rise/.187F));
                    const float run=static_cast<float>(steps)*.24F;
                    const float start=-landing_depth*.5F, turn=start-run, middle=base+rise, top=middle+rise;
                    for (unsigned j=0;j<steps;++j) {
                        const float delta=static_cast<float>(j)*.24F+.12F;
                        const float height=rise*static_cast<float>(j+1U)/static_cast<float>(steps);
                        deck("[lod:mid] gallery stair tread",1.47F,base+height,start-delta,.92F,.24F);
                        deck("[lod:mid] gallery stair tread",.50F,middle+height,turn+delta,.92F,.24F);
                    }
                    const float mid=turn-.46F;
                    deck("[lod:body] gallery stair return landing",.985F,middle,mid,1.95F,.92F);
                    // The upper flight returns to the gallery and the next
                    // lower flight starts beside it on this same landing.
                    deck("[lod:body] gallery stair access landing",.9075F,top,0.F,2.115F,landing_depth);
                    for (float edge_x:{.055F,1.93F}) {
                        const float low=base+(edge_x<1.F?rise:0.F);
                        const float high=low+rise;
                        guard(edge_x,low,edge_x<1.F?turn:start,high,edge_x<1.F?start:turn);
                        const auto a=pos(edge_x,low-.14F,edge_x<1.F?turn:start);
                        const auto c=pos(edge_x,high-.14F,edge_x<1.F?start:turn);
                        rod("[lod:mid] gallery stair stringer",a,c);
                        guard(edge_x,middle,turn,middle,turn-.92F);
                    }
                    rod("[lod:mid] gallery stair landing guard",pos(.055F,middle+1.02F,turn-.92F),
                        pos(1.93F,middle+1.02F,turn-.92F));
                    guard(1.94F,top,-landing_depth*.5F+.04F,top,landing_depth*.5F-.05F);
                    rod("[lod:mid] gallery access landing guard",pos(-.15F,top+1.02F,landing_depth*.5F-.05F),
                        pos(1.94F,top+1.02F,landing_depth*.5F-.05F));
                    for (std::size_t i=begin;i<b.document().objects.size();++i) {
                        auto& object=b.document().objects[i];
                        object.array_count[1]=flights;
                        object.array_spacing[1]=flights>1U?floor.height:0.F;
                    }
                    base+=floor.height*static_cast<float>(flights);
                }
            }
            const float footing=base*.5F;
            for (float z:{.12F,-3.25F})
                b.box("[lod:body] gallery stair support",pos(1.95F,footing,z),{.10F,base,.10F},steel);
        }
    }
}

static void append_forecourt_park(DocumentBuilder& b, const MassSpec& podium,
    float front, float depth, float grade) {
    const float x = podium.x;
    const auto lawn = b.material(Semantic::Ground,"shade garden groundcover","",
        {.26F,.31F,.19F,1.F},.95F,.01F);
    const auto planting = b.material(Semantic::Vegetation,"park mixed ground foliage","",
        {.44F,.56F,.32F,1.F});
    const auto gravel = b.material(Semantic::Ground,"dark flamed granite ribbons",
        "jp_tower_podium_granite_v01",{.61F,.61F,.56F,1.F},.87F,.03F,0.F,1.4F);
    const auto stone = b.material(Semantic::Trim,"pale garden edging","jp_tower_podium_granite_v01",
        {.82F,.78F,.69F,1.F},.73F,.04F,0.F,1.4F);
    const auto metal = b.material(Semantic::Metal,"dark path light housing","",
        {.23F,.21F,.17F,1.F},.43F,.25F);
    const auto light = b.material(Semantic::Emissive,"recessed amber path lighting","",
        {1.F,.75F,.41F,1.F},.55F,.02F,.70F);
    const auto component = [&](AssetObjectKind kind, std::array<float,3> a,
        std::array<float,3> c = {}, float yaw = 0.F) {
        std::string error;
        if (!append_building_component(b.document(),kind,a,c,yaw,&error)) throw std::runtime_error(error);
    };
    const float crossing = front + depth - 1.15F;
    b.box("[lod:body] public sidewalk extension",{x,grade+.007F,crossing},
        {podium.width,.014F,2.3F},gravel);
    for (float side : {-1.F,1.F}) {
        const auto xx = [=](float offset) { return x+side*offset; };
        const float garden_z = front+depth*.54F;
        b.box("[lod:body] planted pocket park",{xx(15.F),grade+.07F,garden_z},
            {10.8F,.14F,depth*.36F},lawn);
        b.box("[lod:mid] inner garden curb",{xx(9.57F),grade+.08F,garden_z},
            {.11F,.16F,depth*.36F},stone);
        for (float dz : {-1.F,1.F}) {
            b.box("[lod:mid] transverse garden curb",{xx(15.F),grade+.08F,garden_z+dz*depth*.18F},
                {10.9F,.16F,.11F},stone);
        }
        component(AssetObjectKind::StoneParapet,{xx(20.45F),grade,garden_z-depth*.18F},
            {xx(20.45F),grade,garden_z+depth*.18F});
        component(AssetObjectKind::TreePlanter,{xx(12.3F),grade+.14F,garden_z-.50F});
        component(AssetObjectKind::TreePlanter,{xx(17.8F),grade+.14F,garden_z+.50F});
        component(AssetObjectKind::ParkBench,{xx(12.25F),grade,garden_z+depth*.18F+.55F},{},0.F);
        component(AssetObjectKind::ParkBench,{xx(17.50F),grade,garden_z+depth*.18F+.55F},{},0.F);
        component(AssetObjectKind::ParkBench,{xx(17.50F),grade,garden_z-depth*.18F-.58F},{},180.F);
        for (float px : {10.3F,14.65F,19.5F}) {
            for (float dz : {-1.30F,.75F}) {
                const float variation = (px < 15.F ? 1.F : .85F)*(dz < 0.F ? .90F : 1.F);
                b.box("[lod:mid][shared:foliage] shade groundcover clump",{xx(px),grade+.29F,garden_z+dz},
                    {1.18F*variation,.50F*variation,.90F*variation},planting);
            }
        }
        b.box("[lod:body] granite promenade stripe",{xx(7.5F),grade+.006F,front+depth*.50F},
            {.19F,.012F,depth-.02F},gravel);
        for (float dz : {depth*.39F,depth*.71F,depth*.92F}) {
            b.box("[lod:mid] recessed park wayfinding bollard",{xx(8.02F),grade+.32F,front+dz},
                {.13F,.64F,.13F},metal);
            b.box("[lod:near] warm park bollard lens",{xx(8.02F),grade+.57F,front+dz},
                {.135F,.038F,.135F},light);
        }
    }
    component(AssetObjectKind::BronzeRail,{x+4.55F,grade,front+1.50F},
        {x+11.65F,grade,front+1.50F});
}

static void append_raised_forecourt(DocumentBuilder& b, const BuildingSpec& spec, const MassSpec& podium) {
    const auto paving = b.material(Semantic::Ground, "forecourt paving", "commercial_square_tile_offwhite_v01",
        {.72F,.70F,.65F,1.F}, .86F,.04F,0.F,2.4F);
    const auto stone = b.material(Semantic::Trim, "honed entrance stone", "jp_tower_podium_granite_v01",
        {.94F,.91F,.85F,1.F},.68F,.06F,0.F,1.2F);
    const auto light_stone = b.material(Semantic::Trim, "light stone entrance surround", "concrete001",
        {.90F,.86F,.77F,1.F},.68F,.06F,0.F,1.2F);
    const auto bronze = b.material(Semantic::Metal, "satin bronze entrance fittings", "",
        {.38F,.30F,.21F,1.F},.40F,.32F);
    const auto wood = b.material(Semantic::Trim, "warm timber ceiling and lobby panels", "",
        {.42F,.29F,.18F,1.F},.57F,.07F);
    const auto glass = b.material(Semantic::ShopGlass, "recessed lobby clear glazing", "",
        {.73F,.80F,.81F,.16F},.15F,.26F);
    const auto lamp = b.material(Semantic::Emissive, "warm lobby strip light", "",
        {1.F,.78F,.49F,1.F},.60F,.02F,.82F);
    const auto soil = b.material(Semantic::Ground, "planter soil", "", {.25F,.20F,.15F,1.F});
    const auto bark = b.material(Semantic::Trim, "forecourt tree bark", "trunk_bark", {.55F,.48F,.39F,1.F});
    const auto foliage = b.material(Semantic::Vegetation, "forecourt tree foliage", "foliage_tree", {1.F,1.F,1.F,1.F});
    b.document().materials[foliage].alpha_mode = AssetAlphaMode::Mask;
    b.document().materials[foliage].alpha_cutoff = .50F;
    b.document().materials[foliage].double_sided = true;
    const float x = podium.x, front = podium.z + podium.depth * .5F;
    const float depth = spec.lot_depth * .5F - front;
    constexpr float grade = .07F;
    const float floor = ground_foundation_height(spec);
    const float head = floor + podium.storeys.front().height - .28F;
    b.box("[lod:body] street forecourt paving", {x,grade*.5F,front+depth*.5F},
        {podium.width,grade,depth}, paving);

    constexpr float landing_depth = 1.45F, tread = .36F, stair_width = 6.4F;
    constexpr float landing_half_width = 4.4F;
    b.box("[lod:body] raised entrance landing", {x,floor*.5F,front+landing_depth*.5F},
        {landing_half_width*2.F,floor,landing_depth}, stone);
    // The landing is the fourth level above the paving.
    for (unsigned step = 0; step < 3U; ++step) {
        const float top = grade + (floor-grade) * float(3U-step) / 4.F;
        b.box("[lod:body] entrance stair tread",
            {x,top*.5F,front+landing_depth+tread*(float(step)+.5F)}, {stair_width,top,tread}, stone);
        b.box("[lod:mid] stone stair nosing", {x,top-.022F,front+landing_depth+tread*float(step+1U)},
            {stair_width,.038F,.025F}, light_stone);
    }

    constexpr float run = 7.2F, thickness = .12F;
    const float rise = floor - grade;
    const float angle = std::atan2(rise,run) * degrees;
    b.oriented_box("[lod:body] transverse entrance ramp",
        {x+landing_half_width+run*.5F,(floor+grade-thickness)*.5F,front+landing_depth*.5F},
        {std::hypot(run,rise),thickness,landing_depth}, {0.F,0.F,-angle}, stone);

    const float canopy_depth = spec.park_forecourt ? 4.05F : 3.25F;
    const float canopy_width = spec.park_forecourt ? 11.8F : 9.6F;
    b.box("[lod:body] projecting lobby canopy", {x,head+.18F,front+canopy_depth*.5F},
        {canopy_width,.40F,canopy_depth+.04F}, light_stone);
    b.box("[lod:body] canopy bronze fascia", {x,head+.10F,front+canopy_depth+.025F},
        {canopy_width,.16F,.06F}, bronze);
    b.box("[lod:body] sheltered timber soffit", {x,head-.045F,front+canopy_depth*.5F},
        {canopy_width-.27F,.06F,canopy_depth-.12F}, wood);
    for (float offset : {-.72F,0.F,.72F}) {
        b.box("[lod:mid] recessed canopy light", {x,head-.082F,front+canopy_depth*(.5F+offset*.5F)},
            {canopy_width-.90F,.018F,.035F}, lamp);
    }
    if (spec.park_forecourt) {
        b.box("[lod:body] floating canopy upper stone edge",{x,head+.35F,front+canopy_depth*.5F},
            {canopy_width+.15F,.08F,canopy_depth+.12F},stone);
        b.box("[lod:mid] warm canopy perimeter light",{x,head+.035F,front+canopy_depth+.063F},
            {canopy_width-.24F,.032F,.032F},lamp);
        for (float direction : {-1.F,1.F}) {
            const float pier = x+direction*(canopy_width*.5F-.52F);
            b.box("[lod:body] honed granite canopy pier",{pier,(grade+head)*.5F,front+2.62F},
                {.39F,head-grade,.66F},light_stone);
            b.box("[lod:mid] bronze canopy pier reveal",{pier+direction*.21F,(grade+head)*.5F,front+2.62F},
                {.045F,head-grade,.55F},bronze);
        }
        for (float z : {.35F,.88F,1.41F,1.94F,2.47F,3.F,3.53F}) {
            b.box("[lod:near] recessed timber soffit seam",{x,head-.080F,front+z},
                {canopy_width-.42F,.011F,.018F},bronze);
        }
    }

    const float half_opening = raised_lobby_opening_width*.5F;
    const float height = head-floor;
    constexpr float vestibule = 1.35F;
    constexpr float room_depth = 3.65F;
    const float glass_z = front-vestibule;
    const float back = front-room_depth;
    b.box("[lod:body] lobby stone floor", {x,floor-.05F,front-room_depth*.5F},
        {raised_lobby_opening_width,.10F,room_depth}, light_stone);
    b.box("[lod:body] lobby ceiling", {x,head-.04F,front-room_depth*.5F},
        {raised_lobby_opening_width,.09F,room_depth}, wood);
    b.box("[lod:body] lobby timber back wall", {x,(floor+head)*.5F,back},
        {raised_lobby_opening_width,height,.16F}, wood);
    b.box("[lod:mid] lit stone behind lobby", {x-1.50F,floor+height*.52F,back+.10F},
        {3.35F,height*.81F,.07F}, light_stone);
    b.box("[lod:mid] lobby desk", {x-1.55F,floor+.52F,back+.67F}, {2.45F,1.04F,.64F}, stone);
    b.box("[lod:mid] lobby desk timber top", {x-1.55F,floor+1.045F,back+.67F},
        {2.55F,.085F,.73F}, wood);
    if (spec.park_forecourt) {
        const auto wall_panel = b.material(Semantic::Trim,"lobby walnut fins","",
            {.28F,.17F,.10F,1.F},.54F,.08F);
        const auto leather = b.material(Semantic::Trim,"lobby saddle leather","",
            {.49F,.29F,.16F,1.F},.78F,.04F);
        const auto top_light = b.material(Semantic::Emissive,"backlit reception stone","",
            {.83F,.63F,.43F,1.F},.71F,.04F,.21F);
        b.box("[lod:mid] illuminated reception plinth",{x-1.55F,floor+.50F,back+1.005F},
            {2.32F,.79F,.030F},top_light);
        b.box("[lod:mid] backlit stone recess trim",{x-1.5F,floor+height*.84F,back+.16F},
            {3.27F,.035F,.04F},lamp);
        auto& slats=b.box("[lod:mid] vertical walnut lobby slats",{x+.55F,floor+height*.51F,back+.13F},
            {.044F,height*.94F,.085F},wall_panel);
        slats.array_count[0]=22U; slats.array_spacing[0]=.15F;
        b.box("[lod:mid] lobby leather banquette seat",{x+2.3F,floor+.42F,back+.69F},
            {2.1F,.25F,.58F},leather);
        b.box("[lod:mid] lobby leather banquette back",{x+2.3F,floor+.68F,back+.44F},
            {2.1F,.49F,.16F},leather);
        b.box("[lod:mid] lobby stone side table",{x+2.4F,floor+.39F,back+1.35F},
            {.72F,.11F,.40F},light_stone);
        b.box("[lod:near] lobby side table bronze foot",{x+2.4F,floor+.18F,back+1.35F},
            {.11F,.36F,.12F},bronze);
    }
    for (float direction : {-1.F,1.F}) {
        b.box("[lod:body] stone lobby portal pier", {x+direction*(half_opening+.25F),(floor+head)*.5F,front+.12F},
            {.52F,height,.70F}, light_stone);
        b.box("[lod:body] lobby stone side reveal", {x+direction*(half_opening-.09F),(floor+head)*.5F,front-room_depth*.5F},
            {.18F,height,room_depth}, light_stone);
        b.box("[lod:mid] warm lobby ceiling light", {x,head-.10F,glass_z-.9F+direction*.57F},
            {raised_lobby_opening_width-.65F,.04F,.11F}, lamp);

        const float railing_x = x+direction*(stair_width*.5F-.13F);
        const float railing_run = tread*3.F;
        b.oriented_box("[lod:mid] bronze stair handrail",
            {railing_x,(floor+grade)*.5F+.87F,front+landing_depth+railing_run*.5F},
            {.048F,.048F,std::hypot(railing_run,rise)}, {std::atan2(rise,railing_run)*degrees,0.F,0.F}, bronze);
        for (float t : {.06F,.94F}) {
            const float base = t<.5F ? grade+rise*.75F : grade+rise*.25F;
            const float top = floor-rise*t+.87F;
            b.box("[lod:mid] stair handrail post",
                {railing_x,(base+top)*.5F,front+landing_depth+railing_run*t},
                {.036F,top-base,.036F}, bronze);
        }
    }
    constexpr float door_height = 2.34F;
    constexpr float door_width = 2.20F;
    for (float direction : {-1.F,1.F}) {
        const float side_width = half_opening-door_width*.5F-.17F;
        b.pane("[lod:body] fixed lobby glass", {x+direction*(door_width*.5F+side_width*.5F),(floor+head)*.5F,glass_z},
            side_width-.055F,height-.09F,0.F,glass);
        b.pane("[lod:body] sliding lobby entrance door",
            {x+direction*door_width*.25F,floor+door_height*.5F,glass_z+.018F}, door_width*.5F-.06F,door_height-.065F,0.F,glass);
        b.box("[lod:body] lobby door jamb", {x+direction*door_width*.5F,(floor+head)*.5F,glass_z+.025F},
            {.058F,height,.095F}, bronze);
    }
    b.pane("[lod:body] lobby transom glazing", {x,(floor+door_height+head)*.5F,glass_z},
        door_width-.06F,head-floor-door_height-.05F,0.F,glass);
    b.box("[lod:body] lobby sliding door header", {x,floor+door_height,glass_z+.028F}, {door_width,.10F,.12F}, bronze);
    b.box("[lod:body] sliding door meeting stile", {x,floor+door_height*.5F,glass_z+.04F}, {.038F,door_height,.07F}, bronze);
    b.box("[lod:body] bronze glazing head", {x,head-.027F,glass_z+.02F},
        {raised_lobby_opening_width-.25F,.065F,.085F}, bronze);

    if (spec.park_forecourt) {
        append_forecourt_park(b,podium,front,depth,grade);
        return;
    }
    for (float side : {-1.F,1.F}) {
        const float tree_x = x + side * 14.5F, tree_z = front + 2.05F;
        b.box("[lod:body] raised tree planter", {tree_x,.23F,tree_z}, {3.2F,.46F,2.2F}, stone);
        b.box("[lod:body] planter stone coping", {tree_x,.47F,tree_z}, {3.27F,.08F,2.26F}, light_stone);
        b.box("[lod:body] tree planter soil", {tree_x,.512F,tree_z}, {2.98F,.018F,1.98F}, soil);
        b.cylinder("[lod:body] forecourt tree trunk", {tree_x,1.68F,tree_z}, .10F, 2.34F, bark, 8);
        for (float yaw : {15.F,75.F,135.F}) {
            b.pane("[lod:body] forecourt tree canopy",
                {tree_x,2.98F,tree_z},2.7F,2.8F,yaw+side*9.F,foliage);
        }
        if (spec.forecourt_benches) {
            std::string error;
            if (!append_building_component(b.document(), AssetObjectKind::ParkBench,
                    {tree_x, grade, front + 3.65F}, {}, 0.F, &error))
                throw std::runtime_error(error);
        }
    }
}

void append_site(DocumentBuilder& b, const BuildingSpec& spec, const BuildingFrame& frame, SiteDiagnostics* diagnostics) {
    if (!frame.mass || spec.street_wall) {
        if (diagnostics) { diagnostics->early_return = !frame.mass ? "no_main_mass" : "street_wall";
            if (frame.mass) { diagnostics->gap=spec.lot_depth*.5F-(frame.mass->z+frame.mass->depth*.5F); diagnostics->gap_known=true; } }
        return;
    }
    DetailMaterials m(b);
    const auto& mass=*frame.mass;
    if (spec.raised_forecourt) {
        append_raised_forecourt(b, spec, mass);
        return;
    }
    const float half=spec.lot_width*.5F, front=spec.lot_depth*.5F;
    const float gap=front-(mass.z+mass.depth*.5F);
    const bool home=spec.use==Use::Residential && spec.density==Density::Low;
    const bool apartment=spec.use==Use::Residential && !home;
    const bool industry=spec.use==Use::Industrial;
    if (diagnostics) { diagnostics->gap=gap; diagnostics->gap_known=true; }
    if ((!home && !apartment && !industry) || gap<.45F || spec.lot_width<3.F) {
        if (diagnostics) diagnostics->early_return=(!home && !apartment && !industry) ? "use" : gap<.45F ? "gap_lt_0.45" : "lot_width_lt_3";
        return;
    }
    SiteBoundary boundary=spec.site_boundary;
    if (boundary==SiteBoundary::Auto) {
        if (industry) boundary=SiteBoundary::WeldedMesh;
        else if (apartment) boundary=b.random(0x5191)%2U?SiteBoundary::Hedge:SiteBoundary::SlatAluminium;
        else boundary=static_cast<SiteBoundary>(static_cast<unsigned>(SiteBoundary::CbDecorative)+static_cast<unsigned>(b.random(0x5191)%3U));
    }
    Kit k(b,boundary==SiteBoundary::Hedge?150U:110U);
    const auto height_roll=b.random(0x51e1)%100U;
    const float wall_height=spec.site_wall_height.value_or(height_roll<20U?1.F:height_roll<55U?1.2F:height_roll<80U?1.4F:1.6F);
    struct ButtressRun { float lo, hi, fixed, inward; bool side; };
    std::vector<ButtressRun> buttress_runs;
    const float gate_width=std::min(industry?3.5F:1.25F,spec.lot_width-.8F);
    float gx=mass.x+mass.width*.5F-1.15F;
    if (spec.site_gate==SiteGate::Left) gx=-half+gate_width*.5F+.35F;
    if (spec.site_gate==SiteGate::Centre) gx=0;
    if (spec.site_gate==SiteGate::Right) gx=half-gate_width*.5F-.35F;
    if (spec.attachments.house_details) gx=mass.x+mass.width*.5F-1.15F;
    gx=std::clamp(gx,-half+gate_width*.5F+.15F,half-gate_width*.5F-.15F);
    const float gz=front-.18F;
    // Split the street boundary around the pedestrian opening. A car opening
    // is also kept clear when a parking bay can actually fit in the setback.
    const bool side_parking=home && spec.attachments.house_details && spec.site_carport.value_or(false) &&
        mass.x-mass.width*.5F>=-half+2.59F && spec.lot_depth>=5.5F;
    const bool parking=side_parking || (home && !spec.attachments.house_details && gap>=2.8F && spec.lot_width>=5.5F);
    const bool carport=parking && spec.site_carport.value_or(b.random(0x5192)%2U==0U);
    if (diagnostics) { diagnostics->boundary=boundary; diagnostics->gate=spec.site_gate; diagnostics->gate_x=gx; diagnostics->parking=parking; diagnostics->carport=carport; }
    const float px=std::clamp(-half+(side_parking?1.30F:1.45F),-half+1.30F,half-1.35F);
    const float gate_lo=gx-gate_width*.5F, gate_hi=gx+gate_width*.5F;
    const auto wall=b.material(Semantic::WallConcrete,"site concrete block","pg_fence_cb",{1,1,1,1},.9F,.02F,0,.8F);
    const auto gate_wall=b.material(Semantic::WallConcrete,"gate concrete block","pg_fence_gate_legacy",{1,1,1,1},.9F,.02F,0,.8F);
    const auto retaining=b.material(Semantic::WallConcrete,"boundary retaining concrete","",{.75F,.75F,.72F,1});
    const auto slat_retaining=b.material(Semantic::WallConcrete,"slat retaining concrete","pg_fence_retaining",{1,1,1,1},.9F,.02F,0,.8F);
    const auto gravel=b.material(Semantic::Ground,"boundary gravel","ground_gravel_mixed_01",{.68F,.66F,.59F,1});
    const auto recess=b.material(Semantic::WallConcrete,"block wall recessed shadow","",{.18F,.18F,.16F,1},.95F,.01F);
    const auto soil=b.material(Semantic::Ground,"block wall soil","pg_fence_soil",{1,1,1,1},.95F,.01F,0,.8F);
    const auto moss=b.material(Semantic::WallConcrete,"block wall moss","pg_fence_moss",{1,1,1,1},.95F,.01F,0,.8F);
    // Vegetation keeps box-local UVs; wall materials anchor V to ground and wrap the tuft.
    const auto weeds=b.material(Semantic::Vegetation,"block wall weeds","pg_fence_weeds",{1,1,1,1},.95F,.01F,0,.4F);
    const auto openwork=b.material(Semantic::Trim,"decorative boundary openwork","pg_fence_openwork",{1,1,1,1},.9F,.02F,0,.4F);
    const auto slat=b.material(Semantic::Metal,"wood finish aluminium fence","pg_fence_slat",{1,1,1,1},.9F,.02F,0,.98F);
    const auto mesh=b.material(Semantic::Metal,"welded wire fence","pg_fence_mesh",{1,1,1,1},.98F,.005F,0,.8F);
    const auto bronze=b.material(Semantic::Metal,"slat champagne bronze","",{.51F,.44F,.345F,1},.9F,.02F);
    const auto charcoal=b.material(Semantic::Metal,"mesh charcoal","",{.137F,.149F,.157F,1},.98F,.005F);
    for (auto id : {openwork,slat,mesh,weeds,soil,moss}) {
        b.document().materials[id].alpha_mode=AssetAlphaMode::Mask;
        b.document().materials[id].alpha_cutoff=.5F;
    }
    // Above the wire area fraction (~11.5%), so distant mips do not form a solid panel.
    b.document().materials[mesh].alpha_cutoff=.16F;
    const float retaining_height=.3F+.3F*unit(b,0x51b2);
    unsigned decorative_count=0;
    // A common run preserves the same construction on street and side boundaries.
    auto boundary_run=[&](float lo,float hi,float fixed,bool side) {
        const float width=hi-lo; if (width<.25F || boundary==SiteBoundary::None) return;
        if (!k.room(boundary==SiteBoundary::Hedge?5U:boundary==SiteBoundary::CbDecorative?9U:8U)) { if (diagnostics) diagnostics->budget_omissions.push_back(side ? "side_boundary" : "street_boundary"); return; }
        const float centre=(lo+hi)*.5F;
        const auto pos=[&](float u,float y,float offset=0.F)->P { return side?P{fixed+offset,y,u}:P{u,y,fixed+offset}; };
        const auto size=[&](float length,float height,float thickness)->P { return side?P{thickness,height,length}:P{length,height,thickness}; };
        const unsigned axis=side?2U:0U;
        if (spec.attachments.house_details && boundary==SiteBoundary::CbDecorative) {
            const auto plaster=spec.site_yard=="detached" ? b.material(Semantic::WallConcrete,"house concrete block","",{201.F/255.F,198.F/255.F,189.F/255.F,1}) : b.material(Semantic::WallConcrete,"house boundary plaster","",{.65F,.65F,.62F,1});
            const auto shrub=b.material(Semantic::Vegetation,"house boundary planting","",{.27F,.38F,.21F,1});
            const float inward=side && fixed<0.F?1.F:-1.F;
            k.box("house low boundary",pos(centre,.45F),size(width,.9F,.20F),plaster,kLodMid);
            if(spec.site_yard=="detached") {
                const auto joint=b.material(Semantic::WallConcrete,"house block joints","",{.48F,.47F,.44F,1});
                auto* lines=k.box("house block joints",pos(centre,.20F,.102F),size(width,.015F,.006F),joint,kLodMid);
                array(lines,1,4,.20F);
            } else k.box("house planting strip",pos(centre,.25F,inward*.38F),size(width,.5F,.45F),shrub,kLodMid);
            if (diagnostics) diagnostics->fence=true;
            return;
        }
        if (boundary==SiteBoundary::Hedge) {
            // Reserve space inside the lot for outward-leaning leaf cards.
            const float inset=side && fixed<0.F?.30F:-.30F;
            const auto hedge_pos=[&](float u,float y)->P { return pos(u,y,inset); };
            const auto hedge_core=b.material(Semantic::Vegetation,"hedge core","foliage_hedge",kHedgeTint,.9F,.02F,0,1.F);
            const auto hedge_dry=b.material(Semantic::Vegetation,"hedge dry core","foliage_hedge_dry",kHedgeTint,.9F,.02F,0,1.F);
            const auto roll=b.random(0x51e2)%100U;
            const float height=roll<35U?1.5F:roll<75U?1.7F:1.9F;
            const float base=retaining_height;
            k.box("hedge block foundation",hedge_pos(centre,base*.5F),size(width,base,.20F),wall,kLodMid);
            const float body_height=height-base-.12F;
            k.box(side?"side hedge core":"site hedge core",hedge_pos(centre,base+body_height*.5F),size(width,body_height,.28F),hedge_core,"[lod:body][cond<2]");
            k.box(side?"side hedge core":"site hedge core",hedge_pos(centre,base+body_height*.5F),size(width,body_height,.28F),hedge_dry,"[lod:body][cond>=2]");
            if (diagnostics) diagnostics->fence=true;
            // Always pair the core with a crown in both condition bands. A
            // second tier costs two objects, while leaving room for later runs.
            const bool stepped=k.room(17U) && width>.48F;
            const float crown_width=std::max(.05F,width-.12F);
            const float lower_height=stepped?.06F:.12F;
            k.box("hedge crown",hedge_pos(centre,height-.12F+lower_height*.5F),size(crown_width,lower_height,.18F),hedge_core,"[lod:body][cond<2]");
            k.box("hedge crown",hedge_pos(centre,height-.12F+lower_height*.5F),size(crown_width,lower_height,.18F),hedge_dry,"[lod:body][cond>=2]");
            if (stepped) {
                const float upper_width=std::max(.05F,width-.48F);
                k.box("hedge upper tier",hedge_pos(centre,height-.03F),size(upper_width,.06F,.14F),hedge_core,"[lod:body][cond<2]");
                k.box("hedge upper tier",hedge_pos(centre,height-.03F),size(upper_width,.06F,.14F),hedge_dry,"[lod:body][cond>=2]");
            }
            return;
        }
        if (diagnostics) diagnostics->fence=true;
        if (boundary==SiteBoundary::CbDecorative) {
            // Put ground details on the lot side of each boundary.
            const float inward=side && fixed<0.F?1.F:-1.F;
            // V is ground-anchored at 0.8 m per texture repeat (four courses).
            // Start at ground so every 0.2 m joint aligns, including the top.
            k.box(side?"side block wall":"site block wall",pos(centre,wall_height*.5F),size(width,wall_height,.20F),wall,kLodMid);
            k.box("site block wall coping",pos(centre,wall_height+.03F),size(width,.06F,.24F),wall,kLodMid);
            if (wall_height>1.2F) buttress_runs.push_back({lo,hi,fixed,inward,side});
            // The wall texture starts at the run end, with .4 m columns.
            const unsigned columns=static_cast<unsigned>(width/.4F);
            const unsigned wanted=width>=5.F?2U:1U;
            const float decorative_y=std::min(wall_height-.30F,1.10F);
            if (columns && decorative_count<2U) {
                const unsigned first=b.random(0x51c1+decorative_count)%columns;
                if (diagnostics && !k.room(6)) diagnostics->budget_omissions.push_back("decorative_blocks");
                for (unsigned i=0; i<wanted && decorative_count<2U && i<columns && k.room(6); ++i) {
                    const unsigned column=(first+i*std::max(1U,columns/2U))%columns;
                    const float u=lo+(static_cast<float>(column)+.5F)*.4F;
                    k.box("decorative block recess",pos(u,decorative_y,.101F),size(.4F,.2F,.006F),recess,kLodMid);
                    // Keep the shadow against the uncut wall and limit projection to 2.3 cm.
                    k.box("decorative block face",pos(u,decorative_y,.12F),size(.4F,.2F,.006F),openwork,kLodMid);
                    k.box("decorative block left edge",pos(u-.19F,decorative_y,.11F),size(.02F,.2F,.02F),wall,kLodMid);
                    k.box("decorative block right edge",pos(u+.19F,decorative_y,.11F),size(.02F,.2F,.02F),wall,kLodMid);
                    k.box("decorative block top edge",pos(u,decorative_y+.09F,.11F),size(.36F,.02F,.02F),wall,kLodMid);
                    k.box("decorative block bottom edge",pos(u,decorative_y-.09F,.11F),size(.36F,.02F,.02F),wall,kLodMid);
                    ++decorative_count;
                }
            }
            if (diagnostics && !k.room(2)) diagnostics->budget_omissions.push_back("wall_soil_moss");
            if (k.room(2)) {
                k.box("block wall soil strip",pos(centre,.035F,inward*.155F),size(width,.018F,.11F),soil,kLodMid);
                k.box("block wall foot moss",pos(centre,.065F,.102F),size(width,.07F,.006F),moss,"[lod:mid]");
                if (diagnostics && !k.room()) diagnostics->budget_omissions.push_back("aged_wall_moss");
                if (k.room()) k.box("aged block wall moss",pos(centre,.10F,.103F),size(width,.07F,.006F),moss,"[lod:near][cond>=2]");
            }
            // Two tufts on clean walls; two further tufts appear with age.
            unsigned weed_count=0;
            for (unsigned i=0; i<4 && k.room(2); ++i) {
                ++weed_count;
                const float t=.12F+.76F*unit(b,0x51d0+i+(side?8U:0U));
                const float blade_width=std::min(.40F,width);
                const float u=width<=.40F?centre:std::clamp(lo+width*t,lo+.20F,hi-.20F);
                const auto tag=i<2?"[lod:mid]":"[lod:mid][cond>=2]";
                // The .4 m texture occupies one square plate; its root meets the soil top (.044 m).
                k.box("block wall weed blades",pos(u,.244F,inward*.16F),size(blade_width,.40F,.004F),weeds,tag);
                k.box("block wall weed cross",pos(u,.244F,inward*.16F),size(.004F,.40F,.40F),weeds,tag);
            }
            if (diagnostics && weed_count<4) diagnostics->budget_omissions.push_back("wall_weeds");
        } else if (boundary==SiteBoundary::SlatAluminium) {
            k.box("fence retaining wall",pos(centre,retaining_height*.5F),size(width,retaining_height,.20F),slat_retaining,kLodMid);
            k.box("retaining wall coping",pos(centre,retaining_height),size(width,.05F,.26F),slat_retaining,kLodMid);
            k.box("aluminium slat panel",pos(centre,retaining_height+.54F),size(width,.98F,.025F),slat,kLodMid);
            k.box("slat top rail",pos(centre,retaining_height+1.045F),size(width,.035F,.055F),bronze,kLodMid);
            auto* posts=k.box("slat posts",pos(lo+.04F,retaining_height+.535F,.015F),size(.05F,1.02F,.05F),bronze,kLodMid);
            const unsigned n=std::clamp(static_cast<unsigned>(std::ceil(width/2.F))+1U,2U,32U);
            array(posts,axis,n,(width-.08F)/static_cast<float>(n-1U));
        } else {
            k.box("mesh fence gravel strip",pos(centre,.045F),size(width,.04F,.28F),gravel,kLodMid);
            k.box("mesh fence plinth",pos(centre,.12F),size(width,.20F,.16F),retaining,kLodMid);
            k.box("welded mesh panel",pos(centre,.72F),size(width,1.F,.015F),mesh,kLodMid);
            // Geometry keeps vertical wires visible when the masked texture mips away.
            // Split long runs into arrays of at most 64, reserving the remaining frame details.
            const unsigned wanted_segments=static_cast<unsigned>(std::ceil(width/6.4F));
            const unsigned segments=k.room(wanted_segments+4U)?wanted_segments:1U;
            if (diagnostics && segments<wanted_segments) diagnostics->budget_omissions.push_back("mesh_wire_density");
            const float segment_width=width/static_cast<float>(segments);
            for (unsigned i=0; i<segments; ++i) {
                const unsigned wires=std::clamp(static_cast<unsigned>(std::ceil(segment_width/.10F)),1U,64U);
                const float wire_spacing=segment_width/static_cast<float>(wires);
                const float start=lo+segment_width*static_cast<float>(i);
                auto* vertical=k.box("welded mesh vertical wires",pos(start+wire_spacing*.5F,.72F),
                    size(.012F,1.F,.018F),charcoal,kLodMid);
                array(vertical,axis,wires,wire_spacing);
            }
            k.box("mesh fence top rail",pos(centre,1.23F),size(width,.035F,.05F),charcoal,kLodMid);
            auto* posts=k.box("mesh panel posts",pos(lo+.04F,.72F),size(.055F,1.2F,.055F),charcoal,kLodMid);
            const unsigned n=std::clamp(static_cast<unsigned>(std::ceil(width/2.5F))+1U,2U,32U);
            array(posts,axis,n,(width-.08F)/static_cast<float>(n-1U));
            k.box("mesh fence rust",pos(centre,.27F,.02F),size(std::min(width,.5F),.12F,.015F),m.rust,"[lod:near][cond>=2]");
        }
        if (diagnostics && !k.room()) diagnostics->budget_omissions.push_back("boundary_ivy");
        k.box("boundary ivy",pos(centre,.22F,.11F),size(std::min(.65F,width),.30F,.04F),m.leaf,"[lod:near][cond>=2]");
    };
    auto run=[&](float lo,float hi) { boundary_run(std::max(lo,-half+.04F),std::min(hi,half-.04F),gz,false); };
    const float boundary_gate_lo=boundary==SiteBoundary::Hedge?std::min(gate_lo,gx-.9F):gate_lo;
    const float boundary_gate_hi=boundary==SiteBoundary::Hedge?std::max(gate_hi,gx+.9F):gate_hi;
    if (parking) {
        // Subtract each opening separately; merging their outer bounds removes
        // the wall between a driveway and a distant pedestrian gate.
        const float car_lo=px-1.3F, car_hi=px+1.3F;
        const float first_lo=std::min(boundary_gate_lo,car_lo), first_hi=boundary_gate_lo<car_lo?boundary_gate_hi:car_hi;
        const float second_lo=std::max(boundary_gate_lo,car_lo), second_hi=boundary_gate_lo<car_lo?car_hi:boundary_gate_hi;
        run(-half+.04F,first_lo);
        run(first_hi,second_lo);
        run(std::max(first_hi,second_hi),half-.04F);
    } else {
        run(-half+.04F,boundary_gate_lo); run(boundary_gate_hi,half-.04F);
    }
    // Keep the existing clearance policy for the entire side strip.
    if (boundary!=SiteBoundary::None) for(float sign:{-1.F,1.F}) {
        const float x=sign*(half-.19F), depth=spec.lot_depth-.40F;
        const P centre{x,.48F,0}, size{.28F,.84F,depth};
        if (depth<.5F || !inside_lot(spec,centre,size) || !outside_masses(spec,centre,size) ||
            occupied(b.document(),centre,size)) continue;
        const float side_end=boundary==SiteBoundary::Hedge && std::abs(x-gx)<1.05F?std::min(depth*.5F,gz-.9F):depth*.5F;
        boundary_run(-depth*.5F,side_end,x,true);
    }
    if (diagnostics && home && boundary!=SiteBoundary::None && !k.room(6)) diagnostics->budget_omissions.push_back("home_gate");
    if (home && boundary!=SiteBoundary::None && k.room(6)) {
        const float postx=std::clamp(gx+gate_width*.5F+.12F,-half+.15F,half-.15F);
        const bool tall_pillar=boundary==SiteBoundary::CbDecorative && wall_height>=1.4F;
        const float pillar_height=spec.attachments.house_details?1.3F:(tall_pillar?wall_height+.1F:1.25F);
        const float pillar_width=spec.attachments.house_details?.35F:.24F;
        const auto pillar_mat=spec.attachments.house_details?b.material(Semantic::WallConcrete,"white gate pillar","",{.88F,.88F,.85F,1}):gate_wall;
        k.box("gate pillar",{postx,pillar_height*.5F,gz},{pillar_width,pillar_height,.24F},pillar_mat,kLodMid);
        k.box("gate nameplate",{postx,1.02F,gz+.126F},{.18F,.10F,.015F},m.enamel);
        k.box("gate post box",{postx,.72F,gz+.13F},{.17F,.22F,.035F},m.dark);
        k.box("gate intercom",{postx,.45F,gz+.13F},{.10F,.14F,.035F},m.metal);
        k.box("gate light",{postx,tall_pillar?pillar_height+.04F:1.31F,gz},{.18F,.08F,.18F},m.enamel,"[lod:near][cond<2]");
        if (!parking) {
            k.box("pedestrian gate",{gx,.52F,gz},{gate_width-.05F,.80F,.055F},m.metal,"[lod:mid][cond<2]");
            if (diagnostics && !k.room()) diagnostics->budget_omissions.push_back("rusted_pedestrian_gate");
            k.box("rusted pedestrian gate",{gx,.52F,gz},{gate_width-.05F,.80F,.055F},m.rust,"[lod:mid][cond>=2]");
        }
    }
    if (home && spec.attachments.house_details && spec.site_yard=="detached" && gap>1.5F && k.room(8)) {
        const float face=mass.z+mass.depth*.5F;
        const float lo=std::max(-half+.4F,mass.x-mass.width*.5F+.4F);
        const float hi=std::min(gx-.95F,mass.x+mass.width*.5F-.4F);
        if(hi-lo>1.2F) {
            const auto bed=b.material(Semantic::Ground,"detached planting soil","",{.40F,.36F,.29F,1});
            const float z=face+.42F;
            k.box("detached wall planting bed",{(lo+hi)*.5F,.07F,z},{hi-lo,.04F,.7F},bed,kLodMid);
            // Trees and shrubs are standard game vegetation, placed from these
            // anchors by the parcel dressing (see parcel_life_dressing.cpp).
            const float tx=std::max(lo+.5F,hi-.55F), tz=std::min(front-.85F,face+1.25F);
            k.cylinder("detached tree pit",{tx,.06F,tz},.55F,.04F,bed,kLodMid,{});
            const float bx=std::min(half-.45F,gx+1.05F);
            if(bx>gx+.8F) {
                k.box("detached gate planting bed",{bx,.07F,front-.65F},{.7F,.04F,.7F},bed,kLodMid);
            }
        }
    }
    if (diagnostics && parking && !k.room(6)) diagnostics->budget_omissions.push_back("parking");
    if (parking && k.room(6)) {
        const float depth=side_parking?5.4F:std::min(gap-.1F,4.8F), z=front-depth*.5F-.05F;
        const float parking_width=2.5F;
        if (k.room(2)) {
            const auto aged=b.material(Semantic::Ground,"aged parking","pg_ground_concrete_aged",{1,1,1,1});
            k.box("home concrete parking",{px,.09F,z},{parking_width,.045F,depth},m.concrete,"[lod:mid][cond<2]");
            k.box("home concrete parking",{px,.09F,z},{parking_width,.045F,depth},aged,"[lod:mid][cond>=2]");
        } else k.box("home concrete parking",{px,.09F,z},{parking_width,.045F,depth},m.concrete,kLodMid);
        if (spec.site_yard=="detached" && k.room(2)) {
            const auto joint=b.material(Semantic::Ground,"parking joints","",{.38F,.37F,.34F,1});
            if(depth>3.F) k.box("parking joint",{px,.116F,z-depth*.5F+3.F},{parking_width,.008F,.025F},joint,kLodMid);
            k.box("driveway curb",{px,.065F,front-.04F},{parking_width,.08F,.08F},m.concrete,kLodMid);
        }
        if (diagnostics && carport && depth>=3.F && !k.room(5)) diagnostics->budget_omissions.push_back("carport");
        if (carport && depth>=3.F && k.room(5)) {
            const auto carport_metal=spec.attachments.house_details?b.material(Semantic::Metal,"house carport dark aluminium","",{74.F/255.F,76.F/255.F,79.F/255.F,1}):m.metal;
            for (float x:side_parking?std::initializer_list<float>{px-1.12F}:std::initializer_list<float>{px-1.17F,px+1.17F}) for (float zz:{z-depth*.5F+.12F,z+depth*.5F-.12F})
                k.box("carport aluminium post",{x,1.16F,zz},{.08F,2.2F,.08F},carport_metal,kLodMid);
            if (side_parking) b.oriented_box("[lod:mid][cond<3] carport polycarbonate roof",{px,2.30F,z},{parking_width,spec.attachments.house_details?.12F:.07F,depth},{0,0,3.F},spec.attachments.house_details?carport_metal:m.glass);
            else k.box("carport polycarbonate roof",{px,2.30F,z},{parking_width,spec.attachments.house_details?.12F:.07F,depth},spec.attachments.house_details?carport_metal:m.glass,"[lod:mid][cond<3]");
            if (diagnostics && !k.room()) diagnostics->budget_omissions.push_back("broken_carport_roof");
            k.box("broken carport roof",{px-.55F,2.30F,z},{1.3F,spec.attachments.house_details?.12F:.07F,depth},spec.attachments.house_details?carport_metal:m.glass,"[lod:mid][cond>=3]");
        }
    }
    if (diagnostics && industry && boundary!=SiteBoundary::None && !k.room(4)) diagnostics->budget_omissions.push_back("factory_gate");
    if (industry && boundary!=SiteBoundary::None && k.room(4)) {
        const float width=gate_width-.08F;
        k.box("factory gate top rail",{gx,1.22F,gz},{width,.06F,.06F},m.metal,kLodMid);
        k.box("factory gate bottom rail",{gx,.20F,gz},{width,.06F,.06F},m.metal,kLodMid);
        auto* bars=k.box("factory gate vertical bars",{gx-width*.5F+.05F,.71F,gz},{.04F,1.02F,.04F},m.metal,kLodNear);
        const unsigned n=std::clamp(static_cast<unsigned>(width/.18F),2U,32U);
        array(bars,0,n,(width-.10F)/static_cast<float>(n-1U));
        k.box("factory gate rust",{gx,.35F,gz+.04F},{width*.45F,.12F,.015F},m.rust,"[lod:near][cond>=2]");
    }
    if (apartment && gap>=3.5F && spec.lot_width>=8.F) {
        const float x=-half+1.55F, z=front-1.35F;
        const P centre{x,1.1F,z}, size{2.6F,2.2F,2.F};
        if (diagnostics && inside_lot(spec,centre,size) && outside_masses(spec,centre,size) && !occupied(b.document(),centre,size) && !k.room(6)) diagnostics->budget_omissions.push_back("bicycle_shelter");
        if (inside_lot(spec,centre,size) && outside_masses(spec,centre,size) && !occupied(b.document(),centre,size) && k.room(6)) {
            for(float xx:{x-1.18F,x+1.18F}) for(float zz:{z-.88F,z+.88F})
                k.box("apartment bicycle shelter post",{xx,1.05F,zz},{.07F,2.F,.07F},m.metal,kLodMid);
            k.box("apartment bicycle shelter roof",{x,2.12F,z},{2.6F,.08F,2.F},m.glass,kLodMid);
            k.box("apartment cycle stand",{x,.21F,z},{2.2F,.08F,.10F},m.metal,kLodNear);
        }
        const P refuse{half-.8F,.55F,front-.85F}, refuse_size{1.25F,1.1F,1.25F};
        if (diagnostics && inside_lot(spec,refuse,refuse_size) && outside_masses(spec,refuse,refuse_size) && !occupied(b.document(),refuse,refuse_size) && !k.room(3)) diagnostics->budget_omissions.push_back("refuse_enclosure");
        if (inside_lot(spec,refuse,refuse_size) && outside_masses(spec,refuse,refuse_size) && !occupied(b.document(),refuse,refuse_size) && k.room(3)) {
            k.box("refuse enclosure back",{refuse[0],.55F,refuse[2]-.58F},{1.25F,1.1F,.08F},m.metal,kLodMid);
            for(float sign:{-1.F,1.F}) k.box("refuse enclosure side",{refuse[0]+sign*.59F,.55F,refuse[2]},{.07F,1.1F,1.2F},m.metal,kLodMid);
        }
    }
    if (diagnostics && industry && gap>=4.F && spec.lot_width>=12.F && !k.room(2)) diagnostics->budget_omissions.push_back("gatehouse");
    if (industry && gap>=4.F && spec.lot_width>=12.F && k.room(2)) {
        const P pos{-half+1.15F,1.1F,front-1.2F}, size{2.F,2.2F,2.F};
        if (outside_masses(spec,pos,size)) {
            k.box("factory gatehouse",pos,size,m.concrete,kLodMid);
            k.box("factory gatehouse roof",{pos[0],2.24F,pos[2]},{2.1F,.08F,2.1F},m.metal,kLodMid);
        }
    }
    // Place supports after fixed equipment so they avoid it, before life details.
    // Candidate intervals are at most 3.4 m; obstructed candidates are omitted.
    if (!buttress_runs.empty()) {
        auto support_obstacles=b.document();
        std::erase_if(support_obstacles.objects,[](const auto& object) {
            return object.name.find("block wall soil strip")!=std::string::npos ||
                object.name.find("block wall foot moss")!=std::string::npos ||
                object.name.find("aged block wall moss")!=std::string::npos;
        });
        for (const auto& span:buttress_runs) {
            const float length=span.hi-span.lo;
            const unsigned intervals=std::max(1U,static_cast<unsigned>(std::ceil(length/3.4F)));
            for (unsigned i=0; i<intervals && k.room(); ++i) {
                const float u=span.lo+length*(static_cast<float>(i)+.5F)/static_cast<float>(intervals);
                constexpr float projection=.39F;
                const float offset=span.inward*(.101F+projection*.5F);
                const P p=span.side?P{span.fixed+offset,wall_height*.5F,u}:P{u,wall_height*.5F,span.fixed+offset};
                const P size=span.side?P{projection,wall_height,.19F}:P{.19F,wall_height,projection};
                // Soil and moss may meet the support at its root; all other details
                // are checked over the full volume, including low parking surfaces.
                if (inside_lot(spec,p,size) && outside_masses(spec,p,size) && !occupied(support_obstacles,p,size)) {
                    k.box("block wall buttress",p,size,wall,kLodMid);
                    support_obstacles.objects.push_back(b.document().objects.back());
                }
            }
        }
    }
}

void append_hedge_cards(DocumentBuilder& b) {
    struct Run { P centre, size; bool side; };
    std::vector<Run> runs;
    std::uint64_t instances=0;
    for (const auto& object:b.document().objects) {
        instances+=static_cast<std::uint64_t>(object.array_count[0])*object.array_count[1]*object.array_count[2];
        if (object.name.find("hedge core")==std::string::npos || object.name.find("[cond<2]")==std::string::npos) continue;
        runs.push_back({object.position,object.dimensions,object.name.find("side hedge core")!=std::string::npos});
    }
    Kit k(b,512U);
    unsigned leaf_instances=0;
    for (std::size_t run_index=0;run_index<runs.size();++run_index) {
        const auto& run=runs[run_index];
        const unsigned axis=run.side?2U:0U;
        const float width=run.size[axis];
        if (width<1.F) continue;
        const unsigned front_count=std::clamp(static_cast<unsigned>(std::ceil(width/.55F)),1U,32U);
        const unsigned top_count=std::clamp(static_cast<unsigned>(std::ceil((width-.8F)/.70F)),1U,32U);
        const unsigned run_instances=2U*top_count+front_count;
        // Leave all existing construction, decay, and life intact; skip the whole run if full.
        if (!k.room(3U) || instances+run_instances>4096U || leaf_instances+run_instances>128U) continue;
        const auto foliage=b.material(Semantic::Vegetation,"hedge leaf spray","foliage_hedge_leaf",kHedgeTint,.9F,.02F,0,1.F);
        b.document().materials[foliage].alpha_mode=AssetAlphaMode::Mask;
        b.document().materials[foliage].alpha_cutoff=.5F;
        b.document().materials[foliage].double_sided=true;
        const float crown_top=run.centre[1]+run.size[1]*.5F+.12F;
        const unsigned normal=run.side?0U:2U;
        const float outward=run.side && run.centre[0]<0.F?-1.F:1.F;
        const float base_yaw=run.side?outward*90.F:0.F;
        for (unsigned row=0;row<3U;++row) {
            const unsigned count=row==2U?front_count:top_count;
            // The raised pair ends well inside the run; the lower front row
            // continues to both shoulders without rising above the crown.
            const float span=std::max(0.F,width-(row==2U?.50F:1.10F));
            const float step=count>1U?span/static_cast<float>(count-1U):0.F;
            const auto salt=static_cast<unsigned>(run_index)*11U+row*3U;
            const float jitter=unit(b,0x8a00U+salt);
            const float card_width=.46F+.10F*jitter;
            const float card_height=.48F+.10F*unit(b,0x8a01U+salt);
            const float tilt=12.F+8.F*jitter;
            P p=run.centre;
            if (count>1U) p[axis]-=span*.5F;
            p[1]=crown_top-card_height*.5F*std::cos(tilt*radians)+(row==2U?-.01F:.08F+.04F*jitter);
            p[normal]+=outward*(row==2U?.20F:.14F);
            const float yaw=base_yaw+(row==0U?-35.F:row==1U?35.F:0.F);
            auto* card=k.pane("foliage spray",p,card_width,card_height,yaw,foliage,"[lod:near]");
            if (card) {
                card->rotation_degrees[0]=90.F+tilt;
                array(card,axis,count,step);
            }
        }
        instances+=run_instances;
        leaf_instances+=run_instances;
    }
}

void append_site_life(DocumentBuilder& b, const BuildingSpec& spec, const BuildingFrame& frame, SiteDiagnostics* diagnostics) {
    if (spec.site_life==SiteLife::None || !frame.mass || spec.street_wall || spec.use!=Use::Residential) return;
    const auto& mass=*frame.mass;
    const float half=spec.lot_width*.5F, front=spec.lot_depth*.5F;
    const float gap=front-(mass.z+mass.depth*.5F);
    if (gap<.45F || spec.lot_width<3.F) return;
    const bool home=spec.density==Density::Low;
    const bool apartment=!home;
    SiteBoundary boundary=spec.site_boundary;
    if (boundary==SiteBoundary::Auto) {
        if (apartment) boundary=b.random(0x5191)%2U?SiteBoundary::Hedge:SiteBoundary::SlatAluminium;
        else boundary=static_cast<SiteBoundary>(static_cast<unsigned>(SiteBoundary::CbDecorative)+static_cast<unsigned>(b.random(0x5191)%3U));
    }
    const float gate_width=std::min(1.25F,spec.lot_width-.8F);
    float gx=mass.x+mass.width*.5F-1.15F;
    if (spec.site_gate==SiteGate::Left) gx=-half+gate_width*.5F+.35F;
    if (spec.site_gate==SiteGate::Centre) gx=0;
    if (spec.site_gate==SiteGate::Right) gx=half-gate_width*.5F-.35F;
    if (spec.attachments.house_details) gx=mass.x+mass.width*.5F-1.15F;
    gx=std::clamp(gx,-half+gate_width*.5F+.15F,half-gate_width*.5F-.15F);
    const bool shelter_built=std::any_of(b.document().objects.begin(),b.document().objects.end(),[](const auto& object) {
        return object.name.find("apartment bicycle shelter roof")!=std::string::npos;
    });
    Kit k(b,512U);
    DetailMaterials m(b);
    // Life consumes only the budget left after every base object, including decay.
    if ((home || apartment) && spec.site_life!=SiteLife::None) {
        // The document origin is the level lot surface, independently of the building foundation.
        const float ground=0.F;
        const float door_x=spec.ground==GroundFloorKind::Residential ? mass.x+mass.width*.5F-1.175F : mass.x;
        const float front_wall=mass.z+mass.depth*.5F;
        const auto shrub=b.material(Semantic::Vegetation,"shrub foliage","foliage_shrub",{1,1,1,1});
        const auto crown=b.material(Semantic::Vegetation,"tree foliage","foliage_tree",{1,1,1,1});
        const auto dry_foliage=b.material(Semantic::Vegetation,"dry foliage","foliage_shrub",{1.F,.75F,.40F,1});
        const auto bark=b.material(Semantic::Trim,"tree bark","trunk_bark",{1,1,1,1});
        const auto clay=b.material(Semantic::Trim,"terracotta pot","pot_terracotta",{1,1,1,1});
        for (auto id:{shrub,crown,dry_foliage}) { b.document().materials[id].alpha_mode=AssetAlphaMode::Mask; b.document().materials[id].alpha_cutoff=.5F; }
        std::uint64_t instances=0;
        for (const auto& o:b.document().objects)
            instances+=static_cast<std::uint64_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
        auto room=[&](unsigned n) { return k.room(n) && b.document().objects.size()+n<=472U && instances+n<=3840U; };
        auto add=[&](std::string_view name,P p,P size,std::uint16_t material) {
            k.box(name,p,size,material,kLodNear); ++instances;
        };
        // Rejection counts are candidate-level, while placed counts are logical props.
        std::array<std::array<unsigned,7>,8> rejected{};
        std::array<unsigned,8> made_total{}, omitted_total{};
        auto clear_place=[&](P p,P size,unsigned type) {
            auto reject=[&](unsigned why) { ++rejected[type][why]; return false; };
            const float hx=size[0]*.5F, hz=size[2]*.5F;
            if (std::abs(p[0])+hx>half-.2F || p[2]-hz< -front+.2F || p[2]+hz>front-(type==1 && boundary==SiteBoundary::None?.2F:.3F)) return reject(2);
            // The broad approach and the narrower door face are separate clearances.
            if (type!=0 && p[2]+hz>front_wall &&
                ((p[0]+hx>door_x-.7F && p[0]-hx<door_x+.7F && p[2]-hz<front_wall+1.2F) ||
                 (p[0]+hx>door_x-.5F && p[0]-hx<door_x+.5F && p[2]-hz<front_wall+1.5F))) return reject(0);
            if (type==0 && (p[2]-hz<front_wall+.15F || p[2]+hz>front_wall+.4F+size[2])) return reject(3);
            for (const auto& mm:spec.masses) {
                const float dx=std::max(0.F,std::abs(p[0]-mm.x)-mm.width*.5F-hx);
                const float dz=std::max(0.F,std::abs(p[2]-mm.z)-mm.depth*.5F-hz);
                if (type!=0 && type!=1 && dx<.25F && dz<.25F) return reject(3);
                if (type==7 && std::hypot(dx,dz)<1.2F) return reject(3);
            }
            for (const auto& o:frame.openings) {
                if (!o.ground || o.side!=0 || o.y0<=ground+.1F) continue;
                if (p[2]-hz<front_wall+.6F && p[0]+hx>o.u0-.3F && p[0]-hx<o.u1+.3F &&
                    size[1]>(type==0?.5F:.6F)) return reject(1);
            }
            if (!inside_lot(spec,p,size) || !outside_masses(spec,p,size) || occupied(b.document(),p,size)) return reject(5);
            return true;
        };
        auto leaf=[&](std::string_view name,float x,float y,float z,float width,float height,
                      std::uint16_t material,unsigned count,bool aged) {
            const bool variants=aged && room(count*2U);
            for (unsigned i=0;i<count;++i) {
                const float angle=static_cast<float>(i)*180.F/static_cast<float>(count)+13.F;
                const float w=width*(i%2U?.88F:1.F);
                auto plate=[&](std::uint16_t mat,std::string_view tags) {
                    k.box(std::string("life ")+std::string(name),{x,y,z},{w,height,.012F},mat,tags,{0,angle,0}); ++instances;
                };
                plate(material,variants?"[lod:near][cond<2]":"[lod:near]");
                if (variants) plate(dry_foliage,"[lod:near][cond>=2]");
            }
        };
        // Search near the entrance first, then the whole lot. The volume covers
        // every component, including foliage and rods, before any are emitted.
        auto find_place=[&](P size,unsigned salt,unsigned type)->std::optional<P> {
            const float step=(type==0 || (type==1 && boundary==SiteBoundary::None))?.08F:.32F;
            const unsigned nx=static_cast<unsigned>(spec.lot_width/step), nz=(type==1 && boundary==SiteBoundary::None)?1U:static_cast<unsigned>(spec.lot_depth/step);
            if (!nx || !nz) return std::nullopt;
            const unsigned total=nx*nz, start=b.random(salt)%total;
            for (unsigned i=0;i<total;++i) {
                const unsigned j=(start+i)%total;
                P p{-half+(static_cast<float>(j%nx)+.5F)*step,ground+size[1]*.5F,
                    (type==1 && boundary==SiteBoundary::None)?front-.39F:-front+(static_cast<float>(j/nx)+.5F)*step};
                const bool beside_wall=(std::abs(std::abs(p[0]-mass.x)-mass.width*.5F)<1.4F &&
                    std::abs(p[2]-mass.z)<mass.depth*.5F+1.F);
                const bool near_front=p[2]>=front_wall && p[2]<front_wall+2.F;
                const bool near_edge=half-std::abs(p[0])<1.5F || front-std::abs(p[2])<1.5F;
                const bool entrance=near_front && std::abs(p[0]-gx)<2.F;
                const bool pot_entrance=near_front && std::abs(p[0]-door_x)>=.2F && std::abs(p[0]-door_x)<=1.4F;
                const float from_front=front-p[2];
                const bool shrub_band=(boundary==SiteBoundary::None ? from_front<=.4F : from_front>=.3F && from_front<=.9F) && std::abs(p[0]-gx)>=.9F+size[0]*.5F;
                const bool suitable=type==0?pot_entrance:type==1?shrub_band:
                    type==2?(near_front || beside_wall):type==3?true:
                    type==4?(entrance || near_edge):type==5?(beside_wall || p[2]<mass.z-mass.depth*.5F):type==7?(half-std::abs(p[0])<2.F && (p[2]<-front+2.F || (boundary!=SiteBoundary::None && p[2]>front-2.F))):entrance;
                if (suitable && clear_place(p,size,type)) return p;
            }
            return std::nullopt;
        };
        auto bicycle=[&](float x,float z) {
            for (float dx:{-.52F,.52F}) add("life bicycle wheel",{x+dx,ground+.325F,z},{.65F,.65F,.03F},m.dark);
            add("life bicycle frame",{x,ground+.57F,z},{1.08F,.055F,.055F},m.metal);
            add("life bicycle seat post",{x-.18F,ground+.70F,z},{.045F,.35F,.045F},m.metal);
            add("life bicycle saddle",{x-.18F,ground+.89F,z},{.24F,.06F,.12F},m.dark);
            add("life bicycle handle post",{x+.51F,ground+.73F,z},{.045F,.45F,.045F},m.metal);
            add("life bicycle handlebar",{x+.51F,ground+.97F,z},{.08F,.05F,.24F},m.dark);
        };
        if (apartment && shelter_built && room(21)) {
            const float x=-half+1.55F, z=front-1.35F;
            const unsigned count=2U+b.random(0x71a0)%2U;
            for (unsigned i=0;i<count;++i) {
                const float zz=z+(count==2U?(i==0U?-.4F:.4F):(i==0U?-.6F:i==1U?-.3F:.3F));
                const P p{x,ground+.55F,zz}, size{1.7F,.9F,.25F};
                if (clear_place(p,size,2)) bicycle(x,zz);
            }
        }
        // Category order is independently salted; gated items remain uncommon.
        std::array<unsigned,7> order{0,1,2,3,4,5,6};
        for (unsigned i=6;i>2;--i) std::swap(order[i],order[2U+b.random(0x71b0+i)%(i-1U)]);
        const unsigned target=spec.site_life==SiteLife::Light?1U+b.random(0x71c0)%2U:
            spec.site_life==SiteLife::Rich?4U+b.random(0x71c0)%2U:3U+b.random(0x71c0)%2U;
        unsigned placed=0;
        for (unsigned type:order) {
            if (placed>=target) break;
            if (apartment && type!=0 && type!=1 && type!=4) continue;
            if (type==1 && spec.site_life==SiteLife::Light) continue;
            if (type==3 && b.random(0x71c3)%10U>=3U) continue;
            if (type==5 && b.random(0x71c5)%4U!=0U) continue;
            const unsigned count=type==0?(spec.site_life==SiteLife::Light?b.random(0x71d0)%2U:1U+b.random(0x71d0)%2U):type==1?(boundary==SiteBoundary::None?1U+b.random(0x71d1)%2U:1U+b.random(0x71d1)%3U):
                (type==4 || type==5)?1U+b.random(0x71d4+type)%2U:1U;
            const P size=type==0?P{.38F,.50F,.38F}:type==1?P{.38F,.55F,.38F}:
                type==2?P{1.7F,1.F,.25F}:type==3?P{1.8F,1.65F,.45F}:
                type==4?P{.48F,.70F,.48F}:type==5?P{.35F,1.F,.35F}:P{.25F,.60F,.25F};
            const unsigned boxes=type==0?4U:type==1?4U:type==2?7U:type==3?8U:type==4?4U:1U;
            unsigned made=0;
            for (unsigned i=0;i<count;++i) {
                if (!room(boxes)) { ++rejected[type][4]; omitted_total[type]+=count-i; if (diagnostics) diagnostics->budget_omissions.push_back("life"); break; }
                const auto at=find_place(size,0x7200+type*23+i,type); if (!at) { ++omitted_total[type]; ++rejected[type][6]; continue; }
                const float x=(*at)[0], z=(*at)[2];
                if (type==0) {
                    add("life flower pot",{x,ground+.12F,z},{.30F,.24F,.30F},clay);
                    leaf("pot foliage",x,ground+.36F,z,.36F,.28F,shrub,3,true);
                } else if (type==1) leaf("shrub",x,ground+.275F,z,.36F,.55F,shrub,4,true);
                else if (type==2) bicycle(x,z);
                else if (type==3) {
                    for(float dx:{-.8F,.8F}) add("life laundry pole",{x+dx,ground+.775F,z},{.055F,1.55F,.055F},m.metal);
                    add("life laundry rail",{x,ground+1.64F,z},{1.7F,.04F,.04F},m.metal);
                    const auto blue=b.material(Semantic::Trim,"laundry pale blue","",{.58F,.73F,.77F,1});
                    const auto yellow=b.material(Semantic::Trim,"laundry pale yellow","",{.83F,.78F,.52F,1});
                    const auto pink=b.material(Semantic::Trim,"laundry pale pink","",{.79F,.60F,.61F,1});
                    const std::array<std::uint16_t,5> colors{m.enamel,blue,yellow,pink,m.enamel};
                    for(unsigned n=0;n<5;++n) add("life laundry",{x-.6F+.3F*n,ground+1.34F,z},{.24F,.55F,.025F},colors[n]);
                } else if (type==4) {
                    const auto blue=b.material(Semantic::Trim,"blue refuse bin","",{.235F,.392F,.588F,1});
                    const auto grey=b.material(Semantic::Trim,"grey refuse bin","",{.42F,.43F,.42F,1});
                    const auto lid=b.material(Semantic::Trim,"blue bin lid","",{.12F,.21F,.32F,1});
                    const auto dark_lid=b.material(Semantic::Trim,"grey bin lid","",{.23F,.24F,.23F,1});
                    add("life refuse bin",{x,ground+.32F,z},{.42F,.64F,.42F},i%2?grey:blue);
                    add("life refuse lid",{x,ground+.665F,z},{.48F,.05F,.48F},i%2?dark_lid:lid);
                    for (float dx:{-.12F,.12F})
                        add("life refuse rib",{x+dx,ground+.32F,z+.211F},{.025F,.56F,.006F},i%2?grey:blue);
                } else if (type==5) add("life gas cylinder",{x,ground+.5F,z},{.35F,1.F,.35F},m.enamel);
                else add("life umbrella stand",{x,ground+.3F,z},{.25F,.6F,.25F},m.dark);
                ++made; ++made_total[type];
            }
            if (type==1 && home && spec.site==SiteKind::Landscaped && b.random(0x71e1)%100U<35U && room(5)) {
                const P tree_size{1.6F,2.6F,1.6F};
                if (const auto tree=find_place(tree_size,0x71e2,7)) {
                    ++made_total[7];
                    add("life garden tree trunk",{(*tree)[0],ground+.9F,(*tree)[2]},{.12F,1.8F,.12F},bark);
                    leaf("garden tree crown",(*tree)[0],ground+1.95F,(*tree)[2],1.5F,1.3F,crown,4,false);
                }
            }
            if (made) ++placed;
        }
            // Each actual ground-floor front window gets at most one additional pot.
        if (spec.site_life!=SiteLife::Light) {
            const P size{.38F,.50F,.38F};
            constexpr unsigned boxes=4U;
                unsigned window_index=0;
                for (const auto& opening:frame.openings) {
                    if (!opening.ground || opening.side!=0 || opening.y0<=ground+.1F) continue;
                    const unsigned index=window_index++;
                    if (b.random(0x7300+index)%2U==0U) continue;
                    if (!room(boxes)) { ++omitted_total[0]; ++rejected[0][4]; continue; }
                    bool found=false;
                    for (float x=opening.u0+.19F; x<=opening.u1-.19F; x+=.12F) {
                        const P p{x,ground+.25F,front_wall+.35F};
                        if (!clear_place(p,size,0)) continue;
                        add("life flower pot",{x,ground+.12F,p[2]},{.30F,.24F,.30F},clay);
                        leaf("pot foliage",x,ground+.36F,p[2],.36F,.28F,shrub,3,true);
                        ++made_total[0]; found=true; break;
                    }
                    if (!found) { ++omitted_total[0]; ++rejected[0][6]; }
                }
            }
        bool debug_life=false;
#ifdef _MSC_VER
        char* debug=nullptr; std::size_t debug_length=0;
        if (_dupenv_s(&debug,&debug_length,"METROPLEX_DEBUG_LIFE")==0 && debug) {
            debug_life=debug_length==2U && debug[0]=='1';
        }
        std::free(debug);
#else
        if (const char* debug=std::getenv("METROPLEX_DEBUG_LIFE")) debug_life=debug[0]=='1' && debug[1]=='\0';
#endif
        if (debug_life) {
            constexpr const char* names[]={"pot","shrub","bicycle","laundry","refuse","gas","umbrella","tree"};
            std::fprintf(stderr,"life %s",spec.id.c_str());
            for (unsigned t=0;t<8;++t) std::fprintf(stderr," %s placed=%u omitted=%u candidates[clearance=%u,window=%u,edge=%u,wall=%u,budget=%u,overlap=%u,no_candidate=%u]",names[t],made_total[t],omitted_total[t],rejected[t][0],rejected[t][1],rejected[t][2],rejected[t][3],rejected[t][4],rejected[t][5],rejected[t][6]);
            std::fprintf(stderr,"\n");
        }
    }

}
} // namespace metroplex::assets::procgen

