#pragma once
#include "engine/assets/high_commercial_reference_batch1.h"
#include "engine/assets/grocery_hybrid_materials.h"
#include "engine/assets/minamo_detail_refinement.h"
namespace metroplex::assets::high_commercial::reference_batch2 {
using reference_batch1::box;
using reference_batch1::rail;
using reference_batch1::roof_fans;
inline void foliage(AssetDocument& d){
 std::vector<AssetObject> beds;
 for(const auto& o:d.objects)if(o.name=="Fashion east roof low greenery" || o.name=="Civic terrace low shrub crown" || o.name=="Civic plaza low planting crown")beds.push_back(o);
 std::erase_if(d.objects,[](const auto&o){return o.name=="Fashion east roof low greenery" || o.name=="Civic terrace low shrub crown" || o.name=="Civic plaza low planting crown";});
 const auto first=unsigned(d.materials.size());
 for(const auto tint:std::array<std::array<float,4>,3>{{{.16F,.28F,.09F,1},{.24F,.36F,.13F,1},{.31F,.41F,.17F,1}}}){
  auto m=d.materials[14];m.name="Protected reference individual shrub foliage "+std::to_string(d.materials.size());m.base_color=tint;d.materials.push_back(m);
 }
 for(const auto& bed:beds){const int count=std::max(3,int(bed.dimensions[0]/1.1F));
  for(int i=0;i<count;++i){const float step=bed.dimensions[0]/float(count);
   auto& leaf=box(d,"Detail reference shrub [shared:foliage]",{bed.position[0]-bed.dimensions[0]*.5F+step*(float(i)+.5F),bed.position[1]+.10F*float(i%3),bed.position[2]+.08F*float(i%2)},
       {step*1.18F,.8F+.12F*float(i%3),bed.dimensions[2]*.95F},first+unsigned(i%3));
   leaf.kind=AssetObjectKind::Sphere;leaf.segments=6;
   box(d,"Detail reference shrub woody branch",{leaf.position[0],bed.position[1]-.25F,leaf.position[2]},{.07F,.48F,.07F},8);
  }
 }
}
inline void fashion(AssetDocument& d,bool far){
 d.materials[0].name="Protected reference Minamo ivory ceramic";d.materials[0].texture="wall_microtile_warm_02";d.materials[0].texture_scale_m=2.5F;d.materials[0].base_color={.97F,.96F,.90F,1};
 d.materials[1].base_color={.20F,.22F,.22F,1};d.materials[4].base_color={.06F,.08F,.09F,1};d.materials[11].base_color={.08F,.10F,.11F,1};
 for(unsigned m:{12U,13U}){d.materials[m].name="Commercial photograph: Minamo apparel sales "+std::to_string(m);d.materials[m].texture="commercial_fashion_sales_floor_v1";d.materials[m].base_color={.95F,.95F,.95F,1};d.materials[m].emission=m==12U?.05F:0.F;}
 if(far)return;
 auto pink=d.materials[11];pink.name="Protected reference fashion rose advertising";pink.base_color={.68F,.31F,.40F,1};pink.emission=.04F;d.materials.push_back(pink); //22
 auto skin=d.materials[7];skin.name="Protected reference illustration warm ivory";skin.base_color={.78F,.65F,.54F,1};d.materials.push_back(skin); //23
 auto mint=pink;mint.name="Protected reference fashion mint advertising";mint.base_color={.53F,.73F,.62F,1};d.materials.push_back(mint); //24
 auto front=d.materials[7];front.name="Commercial photograph: Minamo front spring campaign";front.texture="commercial_fashion_poster_front_v1";front.base_color={1,1,1,1};front.emission=0;const auto front_material=unsigned(d.materials.size());d.materials.push_back(front);
 auto side_ad=front;side_ad.name="Commercial photograph: Minamo side spring campaign";side_ad.texture="commercial_fashion_poster_side_v1";const auto side_material=unsigned(d.materials.size());d.materials.push_back(side_ad);
 auto base=d.materials[4];base.name="Protected reference Minamo charcoal podium";base.base_color={.12F,.13F,.13F,1};const auto base_material=unsigned(d.materials.size());d.materials.push_back(base);
 auto guide=front;guide.name="Commercial photograph: Minamo dedicated floor guide";guide.texture="commercial_minamo_floor_guide_v1";const auto guide_material=unsigned(d.materials.size());d.materials.push_back(guide);
 const auto retail_first=unsigned(d.materials.size());
 for(unsigned cell=0;cell<3;++cell){auto room=d.materials[12];room.name="Commercial photograph: Minamo individual clothing bay [atlas:3:1:"+std::to_string(cell)+"]";d.materials.push_back(room);}
 std::erase_if(d.objects,[](const auto& o){return o.name.starts_with("Fashion poster ");});
 for(auto& o:d.objects){
  if(o.name=="Entrance deep cantilever canopy")o.face_materials.fill(1);
  if(o.position[1]<4.8F)for(auto& material:o.face_materials)if(material==0U)material=std::uint16_t(base_material);
  if(o.name.find("room proxy")!=std::string::npos && o.position[1]>4.8F){const int column=int(std::lround((o.position[0]+15.F)/4.333F));const int floor=int(std::lround((o.position[1]-6.75F)/4.4F));o.face_materials.fill(std::uint16_t(retail_first+unsigned((column+floor+6)%3)));}
 }
 auto& front_ad=box(d,"Fashion reference front photographed seasonal poster",{-12.5F,19.F,8.73F},{5.8F,.01F,9.5F},front_material);front_ad.kind=AssetObjectKind::Plane;front_ad.rotation_degrees={90,0,0};
 auto& side=box(d,"Fashion reference side seasonal poster",{-17.13F,18.F,-1.6F},{11.F,.01F,10.F},side_material);side.kind=AssetObjectKind::Plane;side.rotation_degrees={90,-90,0};
 for(float x:{-2.F,2.F})box(d,"Detail reference atrium hanging seasonal banner",{x,18.6F,8.12F},{2.7F,9.F,.025F},x<0?24U:22U);
 for(int wing=0;wing<2;++wing)for(int floor=0;floor<(wing?5:6);++floor)for(int bay=0;bay<3;++bay){auto& glass=box(d,"Detail reference Minamo real sales glazing",{(wing?10.5F:-10.5F)-4.333F+4.333F*float(bay),7.25F+4.4F*float(floor),8.15F},{3.55F,.01F,2.9F},5);glass.kind=AssetObjectKind::Plane;glass.rotation_degrees={90,0,0};}
 for(const auto panel:std::array<std::array<float,3>,6>{{{14.833F,24.8F,19.F},{10.5F,24.8F,19.F},{14.833F,20.5F,22.F},{10.5F,20.5F,15.F},{6.167F,20.5F,19.F},{-6.167F,20.5F,17.F}}}){
  auto& sign=box(d,"Detail reference Minamo coloured window tenant sign",{panel[0],panel[1],8.19F},{3.6F,.01F,2.2F},unsigned(panel[2]));sign.kind=AssetObjectKind::Plane;sign.rotation_degrees={90,0,0};
 }
 for(float x:{7.8F,3.5F,-.8F})box(d,"Detail reference Minamo individual ground shop plaque",{x,3.2F,8.65F},{3.4F,.45F,.08F},20);
 for(float x:{-15.F,12.F}){
  box(d,"Detail reference fashion sidewalk planter",{x,.50F,12.6F},{5.1F,.72F,1.8F},3);
  for(int i=0;i<4;++i){auto& bush=box(d,"Detail reference sidewalk shrub [shared:foliage]",{x-1.8F+1.2F*float(i),1.05F,12.6F},{1.35F,.85F,1.65F},14);bush.kind=AssetObjectKind::Sphere;bush.segments=6;}
  box(d,"Detail reference fashion spring banner pole",{x,1.65F,10.5F},{.06F,3.F,.06F},9);
  box(d,"Detail reference fashion spring banner",{x+.45F,2.10F,10.5F},{.85F,2.1F,.035F},22);
 }
 box(d,"Detail reference Minamo entrance campaign pole",{-8.5F,1.65F,11.1F},{.06F,3.F,.06F},9);
 box(d,"Detail reference Minamo entrance campaign flag",{-8.05F,2.1F,11.1F},{.85F,2.1F,.035F},22);
 auto& parking=box(d,"Detail reference Minamo bicycle parking apron",{-10.9F,.127F,10.1F},{5.4F,.01F,1.8F},3);parking.kind=AssetObjectKind::Plane;
 auto& bicycles=box(d,"Detail reference Minamo parked cycle [shared:bicycle]",{-9.2F,.14F,10.1F},{1.5F,1.1F,.35F},9);bicycles.rotation_degrees={0,90,0};bicycles.array_count={4,1,1};bicycles.array_spacing={-1.15F,0,0};
 box(d,"Detail reference fashion floor directory casing",{11.6F,1.8F,8.6F},{5.9F,2.9F,.08F},4);
 auto& guide_face=box(d,"Detail reference fashion dedicated floor directory",{11.6F,1.8F,8.66F},{5.6F,.01F,2.8F},guide_material);guide_face.kind=AssetObjectKind::Plane;guide_face.rotation_degrees={90,0,0};
 for(float z:{-3.F,2.F,6.F})box(d,"Detail reference fashion side panel joint",{-17.14F,17.F,z},{.025F,24.F,.035F},4);
 roof_fans(d,31.2F,-11.F,-10.5F);roof_fans(d,26.8F,-11.F,10.5F);
 for(const auto [center,top]:std::array<std::array<float,2>,2>{{{-10.5F,31.2F},{10.5F,26.8F}}}){
  box(d,"Detail reference Minamo rectangular roof ventilation trunk",{center,top+.55F,2.8F},{8.F,.65F,.65F},9);
  box(d,"Detail reference Minamo rectangular roof ventilation return",{center-3.7F,top+.55F,-.9F},{.65F,.65F,8.F},9);
  box(d,"Detail reference Minamo roof ventilation chamber",{center-3.7F,top+.75F,-5.5F},{1.4F,1.2F,1.5F},9);
 }
 for(auto& o:d.objects)if(o.name=="Detail Flash roof supported service pipe" && o.position[0]<-10.F){o.position[0]=-10.5F;o.dimensions[0]=10.5F;}
 auto signs=d.materials[7];signs.name="Commercial graphic: Minamo exact tenant and campaign typography";signs.texture="commercial_minamo_signs_v1";signs.base_color={1,1,1,1};signs.emission=0;signs.alpha_mode=AssetAlphaMode::Mask;signs.alpha_cutoff=.5F;d.materials.push_back(signs); //32
 foliage(d);

 // Minamo's open atrium and mechanical plant are dedicated to this reference.
 // Append materials after the published lettering slot32 and foliage palette.
 auto atrium_wall=d.materials[3];atrium_wall.name="Protected reference Minamo warm atrium plaster";atrium_wall.texture="";atrium_wall.base_color={.84F,.79F,.66F,1};atrium_wall.reflectivity=.03F;atrium_wall.roughness=.88F;
 const auto atrium_wall_slot=unsigned(d.materials.size());d.materials.push_back(atrium_wall);
 auto steel=d.materials[9];steel.name="Protected reference Minamo brushed escalator and duct metal";steel.texture="";steel.base_color={.52F,.56F,.56F,1};steel.reflectivity=.36F;steel.roughness=.40F;
 const auto steel_slot=unsigned(d.materials.size());d.materials.push_back(steel);
 auto rubber=d.materials[4];rubber.name="Protected reference Minamo rubber handrails and fan blades";rubber.base_color={.045F,.055F,.06F,1};rubber.reflectivity=.03F;rubber.roughness=.78F;
 const auto rubber_slot=unsigned(d.materials.size());d.materials.push_back(rubber);
 auto atrium_glass=d.materials[5];atrium_glass.name="Reference clear glazing";atrium_glass.texture="";atrium_glass.base_color={.80F,.86F,.87F,.025F};atrium_glass.reflectivity=.055F;atrium_glass.roughness=.07F;atrium_glass.emission=0;
 const auto atrium_glass_slot=unsigned(d.materials.size());d.materials.push_back(atrium_glass);
 std::erase_if(d.objects,[](const auto& o){
  const bool old_escalator=o.name=="Interior fashion escalator supported diagonal" || o.name=="Interior fashion escalator side guard" || o.name=="Detail fashion escalator bearing pedestal";
  const bool old_duct=o.name.starts_with("Detail reference Minamo rectangular roof ventilation ") || o.name=="Detail reference Minamo roof ventilation chamber";
  const bool left_unit=std::abs(o.position[0]-5.5F)<.01F && (o.name=="Detail plant bearing curb" || o.name=="Detail rooftop air handling unit" || o.name=="Detail rooftop intake grille" || o.name=="Detail Flash rooftop condenser fan" || o.name=="Detail Flash roof condenser pipe branches");
  const bool left_grille=o.name=="Detail Flash condenser grille" && std::abs(o.position[0]-5.5F)<.4F;
  return old_escalator || old_duct || left_unit || left_grille;
 });
 for(auto& o:d.objects){
  if(o.name=="Fashion atrium back wall" || o.name=="Fashion atrium side return" || o.name.starts_with("Fashion atrium subtle wash"))o.face_materials.fill(std::uint16_t(atrium_wall_slot));
  if(o.name=="Fashion atrium clear front"){o.face_materials.fill(std::uint16_t(atrium_glass_slot));reference_batch1::shallow_panel(o);}
  if(o.name=="Detail Flash roof supported service pipe"){o.position[0]=o.position[0]<0?-10.5F:10.5F;o.dimensions[0]=10.5F;}
  // The tall right-hand roof has two rear units and a larger low front fan.
  if(std::abs(o.position[0]+15.5F)<.01F){
   if(o.name=="Detail plant bearing curb"){o.position[2]=3.5F;o.position[1]=31.4F;o.dimensions={2.8F,.20F,2.8F};}
   if(o.name=="Detail rooftop air handling unit"){o.position[2]=3.5F;o.position[1]=31.9F;o.dimensions={2.6F,1.F,2.6F};}
   if(o.name=="Detail rooftop intake grille"){o.position[2]=3.5F;o.position[1]=32.43F;o.dimensions={2.35F,.04F,2.35F};}
   if(o.name=="Detail Flash rooftop condenser fan"){o.position[2]=3.5F;o.position[1]=32.48F;o.dimensions={2.F,.035F,2.F};}
  }
  if(o.name=="Detail Flash condenser grille" && std::abs(o.position[0]+15.5F)<.4F){o.position[2]=3.5F;o.position[1]=32.51F;o.position[0]=-15.5F+(o.position[0]+15.5F)*1.5F;o.dimensions={.035F,.025F,1.85F};}
 }
 // Each flight joins real floor-height landings. The stairs remain behind the
 // curtain wall, while the side landings join the two retail wings.
 constexpr float escalator_run=6.2F,escalator_rise=4.4F,escalator_length=7.602631F,escalator_slope=35.36246F;
 for(int level=0;level<6;++level){const float floor_y=4.8F+escalator_rise*float(level);
  for(float x:{-3.35F,3.35F}){auto& landing=box(d,"Detail Minamo atrium supported floor landing",{x,floor_y,6.45F},{1.15F,.01F,2.0F},3);landing.kind=AssetObjectKind::Plane;}
  if(level>=2 && level<6){auto& floor=box(d,"Detail Minamo atrium rear gallery floor",{0,floor_y,4.9F},{7.6F,.01F,1.3F},3);floor.kind=AssetObjectKind::Plane;}
  if(level>0 && level<6){
   auto& rail=box(d,"Detail Minamo atrium gallery upper handrail",{0,floor_y+.92F,5.57F},{7.4F,.01F,.065F},rubber_slot);rail.kind=AssetObjectKind::Plane;rail.rotation_degrees={90,0,0};
   auto& guard=box(d,"Detail Minamo atrium gallery glass balustrade",{0,floor_y+.48F,5.57F},{7.4F,.01F,.82F},atrium_glass_slot);guard.kind=AssetObjectKind::Plane;guard.rotation_degrees={90,0,0};
  }
 }
 for(int level=0;level<5;++level){const float base_level=4.8F+escalator_rise*float(level);const float direction=level%2?-1.F:1.F;
  auto& truss=box(d,"Detail Minamo continuous escalator enclosed truss",{0,base_level+2.04F,6.5F},{escalator_length,.52F,1.05F},steel_slot);truss.rotation_degrees[2]=direction*escalator_slope;
  for(float z:{5.96F,7.04F}){
   // Rounded return-loop rubber belts are authored in the dedicated OBJ.
   auto& balustrade=box(d,"Detail Minamo escalator enclosed metal skirt",{0,base_level+2.55F,z},{escalator_length,.01F,.60F},steel_slot);balustrade.kind=AssetObjectKind::Plane;balustrade.rotation_degrees={90,0,direction*escalator_slope};
  }
  for(int step=0;step<16;++step){const float progress=(float(step)+.5F)/16.F;
   auto& tread=box(d,"Detail Minamo continuous escalator horizontal tread",{direction*(-escalator_run*.5F+escalator_run*progress),base_level+escalator_rise*progress+.145F,6.5F},{escalator_run/16.F+.015F,.01F,.97F},steel_slot);tread.kind=AssetObjectKind::Plane;
  }
  for(float end:{-1.F,1.F}){const float landing_y=base_level+(end*direction>0?escalator_rise:0.F);
   auto& comb=box(d,"Detail Minamo escalator horizontal comb plate",{end*3.1F,landing_y+.018F,6.5F},{.35F,.01F,1.05F},steel_slot);comb.kind=AssetObjectKind::Plane;
  }
 }
 // Separate duct sections, seam sleeves, elbows and feet preserve the roof's
 // low rectangular equipment silhouette without a single stretched cube.
 for(const auto [roof_center,roof_top]:std::array<std::array<float,2>,2>{{{-10.5F,31.2F},{10.5F,26.8F}}}){
  box(d,"Detail Minamo roof horizontal segmented duct",{roof_center,roof_top+.55F,2.8F},{7.94F,.65F,.65F},steel_slot);
  box(d,"Detail Minamo roof return segmented duct",{roof_center-3.7F,roof_top+.55F,-1.1F},{.65F,.65F,7.44F},steel_slot);
  box(d,"Detail Minamo roof duct corner elbow",{roof_center-3.7F,roof_top+.55F,2.8F},{.9F,.65F,.9F},steel_slot);
  auto& elbow=box(d,"Detail Minamo roof diagonal elbow seam",{roof_center-3.7F,roof_top+.55F,2.8F},{.10F,.75F,1.F},rubber_slot);elbow.rotation_degrees[1]=45;
  for(float dx:{-2.F,0.F,2.F})box(d,"Detail Minamo roof horizontal duct seam sleeve",{roof_center+dx,roof_top+.55F,2.8F},{.065F,.75F,.75F},9);
  for(float z:{-2.35F,.15F})box(d,"Detail Minamo roof return duct seam sleeve",{roof_center-3.7F,roof_top+.55F,z},{.75F,.75F,.065F},9);
  for(float dx:{-2.5F,2.5F})box(d,"Detail Minamo roof grounded duct support",{roof_center+dx,roof_top+.20F,2.8F},{.18F,.30F,1.10F},4);
  box(d,"Detail Minamo roof ventilation transition chamber",{roof_center-3.7F,roof_top+.75F,-5.5F},{1.4F,1.2F,1.5F},steel_slot);
 }
 for(const auto [fan_x,roof_top]:std::array<std::array<float,2>,4>{{{-12.F,31.2F},{-8.5F,31.2F},{9.F,26.8F},{12.5F,26.8F}}}){
  auto& fan=box(d,"Detail Minamo rear condenser visible circular face fan",{fan_x,roof_top+1.3F,-5.77F},{1.05F,.04F,1.05F},rubber_slot);fan.kind=AssetObjectKind::Cylinder;fan.rotation_degrees[0]=90;fan.segments=8;
 }
}
inline void market(AssetDocument& d,bool far){
 d.materials[0].name="Protected reference Civic market ivory tile";d.materials[0].texture="wall_microtile_warm_02";d.materials[0].texture_scale_m=2.5F;d.materials[0].base_color={.94F,.93F,.85F,1};
 d.materials[1].base_color={.22F,.34F,.29F,1};d.materials[11].base_color={.20F,.15F,.09F,1};d.materials[12].base_color={.42F,.34F,.22F,1};d.materials[12].emission=.06F;
 if(far)return;
 auto wood=d.materials[8];wood.name="Commercial reference weathered market cedar screens";wood.base_color={.90F,.83F,.69F,1};d.materials.push_back(wood); //22
 for(auto& o:d.objects){
  if(o.name=="Roof parapet and coping"){o.position[1]-=.45F;o.dimensions[1]=.25F;}
  if(o.name=="Civic podium terrace safe parapet" || o.name=="Civic podium terrace side parapet"){o.position[1]=17.70F;o.dimensions[1]=.25F;}
  if(o.name=="Civic plaza supported market canopy"){o.dimensions[0]=22.F;o.face_materials.fill(1);}
  if(o.name=="Civic market main identity [hours:day] face [retail:sign]")o.face_materials.fill(1);
 }
 auto display=d.materials[7];display.name="Commercial photograph: Civic reused retail display";display.texture="storefront_retail_interior_01";display.base_color={.90F,.90F,.88F,1};const auto display_material=unsigned(d.materials.size());d.materials.push_back(display);
 for(int bay=0;bay<8;++bay){const float x=-17.F+4.85F*float(bay);box(d,"Opening Civic reference second-floor gallery",{x,11.F,8.30F},{4.5F,2.55F,.14F},8);auto& pane=box(d,"Civic reference mezzanine retail depth [retail:task] [hours:day]",{x,11.F,8.39F},{4.25F,.01F,2.30F},display_material);pane.kind=AssetObjectKind::Plane;pane.rotation_degrees={90,0,0};}
 box(d,"Civic reference market canopy sign [retail:sign] [hours:day]",{10.F,3.4F,15.09F},{22.F,.8F,.12F},1);
 for(int bay=0;bay<8;++bay){auto& slat=box(d,"Detail reference market podium horizontal cedar louvre",{-17.F+5.F*float(bay),8.2F,8.48F},{4.3F,.09F,.09F},22);slat.array_count={1,8,1};slat.array_spacing={0,-.22F,0};}
 for(int tier=0;tier<2;++tier){const float top=tier?46.8F:34.2F,front=tier?4.F:6.F,cx=tier?-6.F:-3.F,half=tier?10.F:15.F;
  for(float z:{front+.04F,tier?-10.F:-12.F})rail(d,cx,z,half*2.F,false,top);
  for(float x:{cx-half,cx+half})rail(d,x,(front-12.F)*.5F,tier?14.F:18.F,true,top);
  for(int floor=0;floor<3;++floor)for(float x:{cx-5.F,cx+5.F}){auto& slat=box(d,"Detail reference market upper cedar window screen",{x-.9F,(tier?36.2F:19.6F)+4.2F*float(floor),front+.28F},{.075F,2.4F,.08F},22);slat.array_count={12,1,1};slat.array_spacing={.16F,0,0};}
 }
 for(float x:{-17.F,17.F})rail(d,x,-3.F,22.F,true,17.4F);
 for(float z:{7.9F,-13.9F})rail(d,0,z,39.8F,false,17.4F);
 for(int i=0;i<5;++i){auto& lamp=box(d,"Detail reference market sign downlight",{-8.F+5.F*float(i),15.9F,8.95F},{.4F,.22F,.4F},10);lamp.kind=AssetObjectKind::Cylinder;lamp.segments=8;}
 for(float x:{-8.F,2.F,8.F}){const float menu_x=x<-5.F?x-1.5F:x+2.3F;box(d,"Detail reference market doorway noren",{x,2.5F,8.25F},{2.5F,.75F,.04F},15);box(d,"Detail reference market entrance menu frame",{menu_x,1.1F,9.5F},{.85F,1.7F,.18F},8);box(d,"Detail reference market entrance menu",{menu_x,1.1F,9.61F},{.70F,1.5F,.03F},19);}
 roof_fans(d,46.8F,-10.F,-6.F);foliage(d);
 const auto produce_first=unsigned(d.materials.size());for(unsigned cell=0;cell<6;++cell)d.materials.push_back(grocery_hybrid::produce_material(cell));
 for(int bay=0;bay<3;++bay)for(int tray=0;tray<3;++tray){const float x=6.F+4.F*float(bay)+.64F*float(tray-1);
  box(d,"Detail Civic reference original timber produce tray",{x,1.4F,12.F},{.61F,.26F,.88F},8);
  auto& produce=box(d,"Detail Civic reference shared photographed produce",{x,1.54F,12.F},{.56F,.01F,.81F},produce_first+unsigned((bay*3+tray)%6));produce.kind=AssetObjectKind::Plane;
 }
 for(float x:{-13.F,4.F,18.F}){box(d,"Detail Civic reference market street flag pole",{x,1.55F,11.1F},{.045F,2.8F,.045F},9);box(d,"Detail Civic reference market street flag",{x+.42F,2.1F,11.1F},{.78F,1.8F,.025F},x<0?1U:x<10?17U:18U);}
 for(float x:{-15.5F,15.5F})for(float y:{21.F,29.4F}){box(d,"Detail Civic reference return ceramic panel joint",{x,y,-12.18F},{.035F,.035F,2.F},4);}
}
inline void refine(AssetDocument& d,std::size_t slot,bool far){
 if(slot!=33 && slot!=46)return;
 reference_batch1::palette(d);
 if(slot==33)market(d,far);else fashion(d,far);
 if(slot==46)minamo_detail::refine(d,far);
 if(!far)for(auto& object:d.objects){
  if(object.name=="Detail Flash condenser grille")commercial_reference_geometry::top_panel(object);
  if(object.name.find("room proxy")!=std::string::npos || object.name=="Opening jamb" || object.name=="Opening sill head")reference_batch1::shallow_panel(object);
  if(slot==46 && (object.name.starts_with("Fashion poster ") || object.name=="Fashion reference side seasonal poster" || object.name=="Detail reference fashion directory tenant strip"))reference_batch1::shallow_panel(object);
 }
 reference_batch1::coherent_appearances(d);
 for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
 if(!far)d.mesh_path="models/high_commercial/"+std::to_string(slot)+"_letters_flash_v3.obj";
}
}
