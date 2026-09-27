#pragma once
#include "engine/assets/kansa_building_rebuild.h"
#include <string_view>

namespace metroplex::assets::raised_lettering {
// Original monoline capitals. These are disconnected, solid letter strokes,
// not a textured rectangle. Coordinates use a 0.6 x 1 cap-height cell.
struct Stroke { float x0,y0,x1,y1; };
inline std::vector<Stroke> glyph(char c) {
    switch(c) {
    case 'A': return {{0,0,.3F,1},{.3F,1,.6F,0},{.14F,.43F,.46F,.43F}};
    case 'C': return {{.6F,.88F,.48F,1},{.48F,1,.12F,1},{.12F,1,0,.85F},{0,.85F,0,.15F},{0,.15F,.12F,0},{.12F,0,.48F,0},{.48F,0,.6F,.12F}};
    case 'E': return {{0,0,0,1},{0,1,.6F,1},{0,.5F,.48F,.5F},{0,0,.6F,0}};
    case 'H': return {{0,0,0,1},{.6F,0,.6F,1},{0,.5F,.6F,.5F}};
    case 'I': return {{.3F,0,.3F,1},{.08F,1,.52F,1},{.08F,0,.52F,0}};
    case 'K': return {{0,0,0,1},{0,.45F,.6F,1},{.15F,.58F,.6F,0}};
    case 'L': return {{0,1,0,0},{0,0,.6F,0}};
    case 'M': return {{0,0,0,1},{0,1,.3F,.5F},{.3F,.5F,.6F,1},{.6F,1,.6F,0}};
    case 'N': return {{0,0,0,1},{0,1,.6F,0},{.6F,0,.6F,1}};
    case 'O': return {{.12F,0,.48F,0},{.48F,0,.6F,.14F},{.6F,.14F,.6F,.86F},{.6F,.86F,.48F,1},{.48F,1,.12F,1},{.12F,1,0,.86F},{0,.86F,0,.14F},{0,.14F,.12F,0}};
    case 'P': return {{0,0,0,1},{0,1,.46F,1},{.46F,1,.6F,.82F},{.6F,.82F,.6F,.66F},{.6F,.66F,.46F,.52F},{.46F,.52F,0,.52F}};
    case 'R': return {{0,0,0,1},{0,1,.46F,1},{.46F,1,.6F,.8F},{.6F,.8F,.46F,.55F},{.46F,.55F,0,.55F},{.28F,.55F,.6F,0}};
    case 'S': return {{.6F,1,.12F,1},{.12F,1,0,.83F},{0,.83F,.1F,.56F},{.1F,.56F,.5F,.44F},{.5F,.44F,.6F,.17F},{.6F,.17F,.48F,0},{.48F,0,0,0}};
    case 'T': return {{0,1,.6F,1},{.3F,1,.3F,0}};
    case 'U': return {{0,1,0,.15F},{0,.15F,.12F,0},{.12F,0,.48F,0},{.48F,0,.6F,.15F},{.6F,.15F,.6F,1}};
    case 'V': return {{0,1,.3F,0},{.3F,0,.6F,1}};
    case 'X': return {{0,0,.6F,1},{0,1,.6F,0}};
    case 'Y': return {{0,1,.3F,.5F},{.6F,1,.3F,.5F},{.3F,.5F,.3F,0}};
    default: return {};
    }
}
enum class Treatment { Metal, Channel, PinMounted };
// face_x means the right (+X) elevation. RoadCamera's outside view has
// screen-right -X on the +Z wall, and +Z on the +X wall. Apply this to both
// glyph order and strokes, so asymmetric capitals are not mirror-written.
// origin is on the physical mounting wall, at the word's horizontal centre.
inline void word(kansa_buildings::Author& a,std::string_view text,
    std::array<float,3> origin,float height,Treatment treatment,bool face_x=false) {
    const bool channel=treatment==Treatment::Channel;
    const unsigned body=a.material("Raised letter metal","",channel?std::array<float,4>{.20F,.25F,.28F,1}:std::array<float,4>{.80F,.72F,.47F,1});
    a.d.materials[body].reflectivity=.65F;
    const unsigned light=a.material("Channel letter luminous face","",{.98F,.87F,.60F,1});
    // Later metal/pin words may reuse this slot; never extinguish an earlier
    // channel word's face when adding non-luminous lettering to the same asset.
    if(channel)a.d.materials[light].emission=.7F;
    const float pitch=height*(treatment==Treatment::PinMounted?.98F:.82F);
    const float width=(static_cast<float>(text.size())-1.F)*pitch+.6F*height;
    const float depth=channel?.20F:.12F,gap=treatment==Treatment::PinMounted?.10F:.045F;
    for(std::size_t n=0;n<text.size();++n)for(const auto& s:glyph(text[n])) {
        const float x=width*.5F-static_cast<float>(n)*pitch-(s.x0+s.x1)*height*.5F;
        const float y=(s.y0+s.y1-.999F)*height*.5F;
        const float dx=(s.x0-s.x1)*height,dy=(s.y1-s.y0)*height;
        const float length=std::sqrt(dx*dx+dy*dy)+.055F*height;
        auto stroke=[&](const char* name,float offset,float thickness,unsigned material) {
            auto& o=a.box(name,origin[0]+(face_x?offset:x),origin[1]+y,
                origin[2]+(face_x?-x:offset),face_x?thickness:.085F*height,length,
                face_x?.085F*height:thickness,material);
            if(face_x)o.rotation_degrees[0]=std::atan2(-dx,dy)*57.29578F;
            else o.rotation_degrees[2]=-std::atan2(dx,dy)*57.29578F;
        };
        // Every stroke has its own physical fixing back to the wall.
        a.box("Letter mounting pin",origin[0]+(face_x?gap*.5F:x),origin[1]+y,
            origin[2]+(face_x?-x:gap*.5F),face_x?gap+.02F:.05F*height,
            .05F*height,face_x?.05F*height:gap+.02F,body);
        stroke(channel?"Extruded channel letter body":treatment==Treatment::PinMounted?
            "Pin mounted entrance letter":"Raised sidewall metal letter",gap+depth*.5F,depth,body);
        if(channel)stroke("Channel letter face",gap+depth+.013F,.026F,light);
    }
}
} // namespace metroplex::assets::raised_lettering
