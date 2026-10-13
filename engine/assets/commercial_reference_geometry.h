#pragma once
#include "engine/assets/asset_builder.h"
#include <cmath>

namespace metroplex::assets::commercial_reference_geometry {
// Retain the exact outward face of trim mounted against a backing surface.
// Free-standing posts, furniture and structural walls keep their full volume.
inline bool shallow_panel(AssetObject& object,unsigned face=0){
 if(object.kind!=AssetObjectKind::Box || face>3 || object.rotation_degrees[0]!=0 || object.rotation_degrees[2]!=0)return false;
 const auto old=object.dimensions;const float angle=object.rotation_degrees[1]*.017453292519943295F;
 const float nx=face==2?-1.F:face==3?1.F:0.F,nz=face==0?1.F:face==1?-1.F:0.F;
 const float offset=(face<2?old[2]:old[0])*.5F;
 object.position[0]+=(nx*std::cos(angle)+nz*std::sin(angle))*offset;
 object.position[2]+=(-nx*std::sin(angle)+nz*std::cos(angle))*offset;
 object.kind=AssetObjectKind::Plane;object.dimensions={face<2?old[0]:old[2],.01F,old[1]};object.rotation_degrees[0]=90;
 object.rotation_degrees[1]+=face==1?180.F:face==2?270.F:face==3?90.F:0.F;
 object.face_materials.fill(object.face_materials[face]);return true;
}
inline bool top_panel(AssetObject& object){
 if(object.kind!=AssetObjectKind::Box || object.rotation_degrees!=std::array<float,3>{})return false;
 object.position[1]+=object.dimensions[1]*.5F;object.dimensions[1]=.01F;object.kind=AssetObjectKind::Plane;object.face_materials.fill(object.face_materials[4]);return true;
}
} // namespace metroplex::assets::commercial_reference_geometry
