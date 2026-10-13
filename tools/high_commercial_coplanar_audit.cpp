#include "engine/assets/growable_buildings.h"
#include <cmath>
#include <iostream>
#include <vector>
struct Face{int quarter;double plane,left,right,bottom,top;bool band;};
int main(){using namespace metroplex::assets;GrowableBuildingCatalog c;c.reset_to_builtins();std::cout<<"[\n";
for(unsigned slot:{32U,46U}){std::vector<Face> faces;const auto&d=c.assets()[slot].document;
for(const auto&o:d.objects){const bool band=o.name.starts_with("Upper bearing "),pier=o.name.starts_with("Upper continuous ");if(!band&&!pier)continue;
 const int q=(int(std::lround(o.rotation_degrees[1]/90.F))%4+4)%4;const double sn=q==1?1:q==3?-1:0,cs=q==0?1:q==2?-1:0;
 for(unsigned x=0;x<o.array_count[0];++x)for(unsigned y=0;y<o.array_count[1];++y)for(unsigned z=0;z<o.array_count[2];++z){
  const double px=o.position[0]+float(x)*o.array_spacing[0],py=o.position[1]+float(y)*o.array_spacing[1],pz=o.position[2]+float(z)*o.array_spacing[2],u=px*cs-pz*sn;
  faces.push_back({q,px*sn+pz*cs+o.dimensions[2]/2,u-o.dimensions[0]/2,u+o.dimensions[0]/2,py-o.dimensions[1]/2,py+o.dimensions[1]/2,band});
 }
}
unsigned count=0;double area=0;for(const auto&a:faces)if(a.band)for(const auto&b:faces)if(!b.band&&a.quarter==b.quarter&&std::abs(a.plane-b.plane)<1.e-5){const double w=std::min(a.right,b.right)-std::max(a.left,b.left),h=std::min(a.top,b.top)-std::max(a.bottom,b.bottom);if(w>1.e-5&&h>1.e-5){++count;area+=w*h;}}
std::cout<<"{\"slot\":"<<slot<<",\"revision\":2,\"expanded_band_pier_front_faces\":"<<faces.size()<<",\"coplanar_positive_area_pairs\":"<<count<<",\"summed_overlap_square_metres\":"<<area<<"}"<<(slot==32?",\n":"\n");
if(slot==46&&count!=0)return 1;
}std::cout<<"]\n";}
