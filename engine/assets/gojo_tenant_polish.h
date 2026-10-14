#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::high_commercial::gojo_tenant_polish {
// Overlay only: the published Showa revision3 generator and lettering stay frozen.
inline void refine_far(AssetDocument& d){
 for(auto& o:d.objects){
  if(o.name=="Ekimae vertical sign silhouette"){o.position={-4.75F,14.3F,4.6412F};o.dimensions={1.65F,6.2F,.312F};}
  if(o.name=="Ekimae middle sign silhouette")o.dimensions[0]=6.6F;
 }
}
inline void refine(AssetDocument& d){
 d.provenance+="; Gojo coherent tenants and shared lobby v4;";
 d.mesh_path="models/high_commercial/45_letters_polish_v4.obj";
 // Firing variation within one clay batch. The existing real joints remain.
 for(unsigned i=0;i<5;++i){const float v=float(int(i)-2)*.008F;d.materials[23+i].base_color={.53F+v,.31F+v*.7F,.21F+v*.5F,1};}
 d.materials[28].base_color={.46F,.28F,.20F,1};d.materials[29].base_color={.48F,.30F,.22F,1};
 for(const char* texture:{"commercial_gojo_wayfinding_v4","commercial_gojo_directory_v4"}){
  AssetMaterialSlot m; m.name=std::string("Commercial graphic: Gojo exact tenant wayfinding ")+texture;m.texture=texture;
  m.base_color={1,1,1,1};m.roughness=.8F;m.alpha_mode=AssetAlphaMode::Mask;m.alpha_cutoff=.35F;d.materials.push_back(m);
 }
 // Privacy treatments are non-emissive surfaces, separate from sign materials.
 for(const auto& colour:std::array<std::array<float,4>,3>{{{.12F,.20F,.24F,1},{.72F,.73F,.66F,1},{.36F,.25F,.17F,1}}}){
  AssetMaterialSlot m;m.name="Protected Gojo privacy treatment "+std::to_string(d.materials.size());m.base_color=colour;m.roughness=.9F;d.materials.push_back(m);
 }
 std::erase_if(d.objects,[](const auto& o){
  const auto& n=o.name;
  return n=="Detail Ekimae old tenant blind" || n=="Detail Ekimae dark shop window recess" ||
   n=="Detail Ekimae storefront wood lattice" || n.starts_with("Detail Ekimae tenant directory") ||
   n=="Display narrow stone sill" || n=="Display narrow clear glazing" || n.starts_with("Display narrow closed blind") ||
   n=="Interior narrow shop display" ||
   ((n=="Opening jamb" || n=="Opening sill head") && o.position[0]>0.2F && o.position[1]<3) ||
   n.starts_with("Ekimae blade neon border") || n.starts_with("Ekimae vertical sign") || n.starts_with("Detail Ekimae vertical sign");
 });
 constexpr std::array<float,5> widths{3.5F,5.8F,5.9F,6.6F,5.7F};
 constexpr std::array<float,5> centers{1.1F,.35F,.40F,0.F,.35F};
 for(auto& o:d.objects){
  const auto& n=o.name;
  if(n.starts_with("Ekimae tenant room proxy")){
   const unsigned floor=unsigned(std::lround((o.position[1]-6.1F)/4.2F));
   o.name=std::string("Ekimae tenant room proxy [retail:task] ")+(floor==0?"[hours:day]":floor==2 || floor==3?"[hours:night]":"[hours:extended]");
  }
  if(n=="Ekimae coloured tenant sign casing" || n.starts_with("Ekimae coloured tenant face")){
   const unsigned floor=unsigned(std::lround((o.position[1]-3.8F)/4.2F));
   o.position[0]=centers[floor];o.dimensions[0]=widths[floor]+(n.ends_with("casing")?.30F:0.F);
   if(floor==0)o.dimensions[1]=n.ends_with("casing")?1.1F:.86F;
  }
  if(n.find("lantern")!=std::string::npos && o.position[0]>2.8F)o.position[0]=-.04F;
  // Restaurant pavement menu stays beside its own entrance, clear of the lobby.
  if(n.starts_with("Detail Ekimae menu slate") || n=="Detail Ekimae slate hand lettering" || n.starts_with("Detail Ekimae pavement menu") || n=="Detail Ekimae chalk menu line")o.position[0]=-.1F;
  if(n=="Detail Ekimae parapet weather streak"){
   // Actual parapet runoff, not stochastic tile noise.
   o.dimensions[0]=.055F;
  }
 }
 auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> dim,unsigned m)->AssetObject&{
  AssetObject o;o.name=std::move(name);o.position=p;o.dimensions=dim;o.face_materials.fill(std::uint16_t(m));d.objects.push_back(o);return d.objects.back();
 };
 // Ground shop remains at x=-1. Shared access uses the former right display bay.
 box("Common Gojo lobby flush floor",{1.9F,.14F,3.6F},{3.3F,.04F,3.2F},3);
 box("Common Gojo lobby dividing wall",{.27F,1.475F,3.55F},{.16F,2.65F,2.8F},3);
 box("Common Gojo lobby right pier",{3.1F,1.475F,5.06F},{1.25F,2.65F,.22F},3);
 box("Common Gojo lobby portal left jamb",{.48F,1.47F,5.12F},{.12F,2.64F,.16F},9);
 box("Common Gojo lobby portal right jamb",{2.43F,1.47F,5.12F},{.12F,2.64F,.16F},9);
 box("Common Gojo lobby portal lintel",{1.45F,2.73F,5.12F},{2.07F,.14F,.16F},9);
 box("Common Gojo upper tenant entrance board",{1.45F,3.03F,5.35F},{2.03F,.44F,.08F},15);
 box("Common Gojo tenant directory backing",{3.10F,1.67F,5.20F},{1.07F,1.90F,.035F},19);
 box("Common Gojo elevator surround",{1.37F,1.40F,2.25F},{1.90F,2.5F,.14F},6);
 box("Common Gojo elevator left leaf",{.947F,1.39F,2.34F},{.82F,2.2F,.04F},9);
 box("Common Gojo elevator right leaf",{1.793F,1.39F,2.34F},{.82F,2.2F,.04F},9);
 box("Common Gojo elevator indicator",{1.37F,2.60F,2.35F},{.50F,.19F,.03F},15);
 box("Common Gojo elevator call button",{2.40F,1.18F,2.34F},{.11F,.17F,.035F},7);
 box("Common Gojo lobby wayfinding backing",{1.45F,2.47F,4.70F},{1.68F,.23F,.035F},19);
 for(int i=0;i<3;++i)box("Interior Gojo visible stair tread",{3.03F,.24F+float(i)*.18F,2.7F-float(i)*.28F},{.80F,.18F,.28F},3);
 box("Common Gojo lobby ceiling light",{1.45F,2.70F,3.55F},{.72F,.035F,.14F},10);
 // Upper tenants share floor-specific treatments across both bays.
 for(unsigned floor=0;floor<5;++floor)for(float x:{-2.F,1.65F}){
  const float y=6.1F+4.2F*float(floor);
  if(floor==0){auto& o=box("Detail Gojo 2F office horizontal blind",{x,y+.49F,5.164F},{2.74F,.065F,.025F},7);o.array_count={1,8,1};o.array_spacing={0,-.10F,0};}
  if(floor==1)box("Detail Gojo 3F pharmacy lower privacy panel",{x,y-.38F,5.164F},{2.74F,.68F,.025F},37);
  if(floor==2)for(float dx:{-.92F,.92F})box("Detail Gojo 4F izakaya warm curtain",{x+dx,y,5.164F},{.76F,1.42F,.025F},38);
  if(floor==3)box("Detail Gojo 5F karaoke acoustic shade",{x,y,5.164F},{2.74F,1.42F,.025F},36);
  if(floor==4)box("Detail Gojo 6F ramen half curtain",{x,y-.44F,5.164F},{2.74F,.52F,.025F},7);
 }
 box("Ekimae vertical sign casing",{-4.75F,14.3F,4.54F},{1.65F,6.2F,.312F},4);
 box("Ekimae vertical sign face [retail:sign] [hours:night]",{-4.75F,14.3F,4.83F},{1.43F,5.96F,.035F},15);
 for(float y:{11.6F,14.3F,17.F})box("Detail Ekimae vertical sign bearing bracket",{-4.15F,y,4.46F},{1.35F,.12F,.45F},9);
 for(float y:{11.4F,17.2F})box("Detail Ekimae vertical sign warm border",{-4.75F,y,4.88F},{1.40F,.045F,.035F},22);
 for(float x:{-5.43F,-4.07F})box("Detail Ekimae vertical sign warm border",{x,14.3F,4.88F},{.045F,5.8F,.035F},22);
 // Low-contrast streak on the side at the actual front downpipe junction.
 auto& streak=box("Detail Gojo downpipe runoff",{3.916F,15.F,4.70F},{.055F,21.F,.11F},28);(void)streak;
 for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=std::uint32_t(i+1);
}
}
