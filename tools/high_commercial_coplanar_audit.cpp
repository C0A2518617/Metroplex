#include "engine/assets/growable_buildings.h"
#include <cmath>
#include <iostream>
#include <vector>
#include "engine/assets/high_commercial.h"
#include "engine/graphics/storefront_pedestrians.h"
#include <stdexcept>
struct Face{int quarter;double plane,left,right,bottom,top;bool band;};
int main()try{using namespace metroplex::assets;GrowableBuildingCatalog c;c.reset_to_builtins();std::cout<<"[\n";
for(auto pair:std::array<std::array<unsigned,2>,3>{{{32,2},{32,3},{46,2}}}){const auto slot=pair[0],revision=pair[1];std::vector<Face> faces;const auto*doc=c.resolve({high_commercial::id(slot),revision});if(!doc)return 2;const auto&d=*doc;
for(const auto&o:d.objects){const bool band=o.name.starts_with("Upper bearing "),pier=o.name.starts_with("Upper continuous ");if(!band&&!pier)continue;
 const int q=(int(std::lround(o.rotation_degrees[1]/90.F))%4+4)%4;const double sn=q==1?1:q==3?-1:0,cs=q==0?1:q==2?-1:0;
 for(unsigned x=0;x<o.array_count[0];++x)for(unsigned y=0;y<o.array_count[1];++y)for(unsigned z=0;z<o.array_count[2];++z){
  const double px=o.position[0]+float(x)*o.array_spacing[0],py=o.position[1]+float(y)*o.array_spacing[1],pz=o.position[2]+float(z)*o.array_spacing[2],u=px*cs-pz*sn;
  faces.push_back({q,px*sn+pz*cs+o.dimensions[2]/2,u-o.dimensions[0]/2,u+o.dimensions[0]/2,py-o.dimensions[1]/2,py+o.dimensions[1]/2,band});
 }
}
unsigned count=0;double area=0;for(const auto&a:faces)if(a.band)for(const auto&b:faces)if(!b.band&&a.quarter==b.quarter&&std::abs(a.plane-b.plane)<1.e-5){const double w=std::min(a.right,b.right)-std::max(a.left,b.left),h=std::min(a.top,b.top)-std::max(a.bottom,b.bottom);if(w>1.e-5&&h>1.e-5){++count;area+=w*h;}}
std::cout<<"{\"slot\":"<<slot<<",\"revision\":"<<revision<<",\"expanded_band_pier_front_faces\":"<<faces.size()<<",\"coplanar_positive_area_pairs\":"<<count<<",\"summed_overlap_square_metres\":"<<area<<"}"<<(slot==46?"\n":",\n");
if((slot==46 || revision==3)&&count!=0)return 1;
if(slot==32 && revision==2 && count!=468)return 1;
}std::cout<<"]\n";
const auto& old=*c.resolve({high_commercial::id(32),2});auto restored=*c.resolve({high_commercial::id(32),3});
if(old.objects.size()!=restored.objects.size())return 3;unsigned shifted=0;
for(std::size_t i=0;i<old.objects.size();++i){const auto& a=old.objects[i];auto& b=restored.objects[i];if(a.name.starts_with("Upper continuous ")){
 const int q=(int(a.rotation_degrees[1]/90.F)%4+4)%4;auto expected=a.position;
 expected[0]-=q==1?.03F:q==3?-.03F:0.F;expected[2]-=q==0?.03F:q==2?-.03F:0.F;
 if(b.position!=expected)return 3;b.position=a.position;++shifted;
}}
restored.provenance=old.provenance;
if(shifted!=24 || deterministic_hash(restored)!=deterministic_hash(old))return 3;
const auto a=metroplex::graphics::storefront_route({old.id,2},old),b=metroplex::graphics::storefront_route(c.assets()[32].revision,c.assets()[32].document);
if(!a || !b || a->schedule!=b->schedule || a->waypoints.size()!=b->waypoints.size())return 4;
return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 5;}
