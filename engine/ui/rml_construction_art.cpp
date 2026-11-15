#include "engine/ui/rml_construction_art.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace metroplex::ui {
namespace {
struct Point { float first,second; };
using Color=std::array<float,3>;
constexpr Color white{1,1,1}, road{.24F,.30F,.36F}, edge{.79F,.88F,.94F}, yellow{.96F,.81F,.49F};
class Art {
    int width_,height_;
    float scale_;
public:
    std::vector<std::uint8_t> pixels;
    Art(int width,int height,float units) : width_(width),height_(height),scale_(static_cast<float>(width)/units),pixels(static_cast<std::size_t>(width)*height*4U) {}
    void blend(int x,int y,float alpha,Color color) {
        if(alpha<=0)return;
        auto* pixel=pixels.data()+(static_cast<std::size_t>(y)*width_+x)*4U;
        for(std::size_t c=0;c<3;++c)pixel[c]=static_cast<std::uint8_t>(std::clamp(color[c]*alpha*255.F+pixel[c]*(1-alpha),0.F,255.F));
        pixel[3]=static_cast<std::uint8_t>(std::clamp(alpha*255.F+pixel[3]*(1-alpha),0.F,255.F));
    }
    void line(float x1,float y1,float x2,float y2,float stroke=1.65F,Color color=white) {
        const float dx=x2-x1,dy=y2-y1,length=dx*dx+dy*dy;
        for(int y=0;y<height_;++y)for(int x=0;x<width_;++x) {
            const float px=(static_cast<float>(x)+.5F)/scale_,py=(static_cast<float>(y)+.5F)/scale_;
            const float t=length>0?std::clamp(((px-x1)*dx+(py-y1)*dy)/length,0.F,1.F):0;
            const float distance=std::hypot(px-x1-t*dx,py-y1-t*dy);
            blend(x,y,std::clamp((stroke*.5F-distance)*scale_+.5F,0.F,1.F),color);
        }
    }
    void path(std::initializer_list<Point> points,float stroke=1.65F,Color color=white) {
        if(points.size()<2)return;
        auto previous=*points.begin();
        for(auto it=points.begin()+1;it!=points.end();++it){line(previous.first,previous.second,it->first,it->second,stroke,color);previous=*it;}
    }
    void polygon(std::initializer_list<Point> points,Color color) {
        for(int y=0;y<height_;++y)for(int x=0;x<width_;++x) {
            int coverage=0;
            for(int sy=0;sy<2;++sy)for(int sx=0;sx<2;++sx) {
                const float px=(static_cast<float>(x)+(static_cast<float>(sx)+.5F)*.5F)/scale_;
                const float py=(static_cast<float>(y)+(static_cast<float>(sy)+.5F)*.5F)/scale_;
                bool inside=false;auto previous=*(points.end()-1);
                for(const auto& current:points) {
                    if((current.second>py)!=(previous.second>py) && px<(previous.first-current.first)*(py-current.second)/(previous.second-current.second)+current.first)inside=!inside;
                    previous=current;
                }
                if(inside)++coverage;
            }
            blend(x,y,static_cast<float>(coverage)*.25F,color);
        }
    }
    void rect(float x,float y,float w,float h,Color color){polygon({{x,y},{x+w,y},{x+w,y+h},{x,y+h}},color);}
};
void pictogram(Art& a,std::string_view name) {
    if(name=="ConstructionRoads") {
        a.line(7,3,3,21);a.line(17,3,21,21);
        a.line(12,4,12,7,1.8F);a.line(12,11,12,14,1.8F);a.line(12,18,12,21,1.8F);
    } else if(name=="ConstructionZones") {
        a.path({{3,7},{12,2.5F},{21,7},{21,17},{12,22},{3,17},{3,7},{12,12},{21,7}});
        a.line(12,12,12,22);
    } else if(name=="ConstructionSupply") {
        a.polygon({{13,2},{5,13},{11,13},{9,22},{20,9},{13,9},{15,2}},white);
    } else if(name=="ConstructionEmergency") {
        a.path({{12,2.5F},{21,6},{20,14},{17,18},{12,22},{7,18},{4,14},{3,6},{12,2.5F}});
        a.line(12,8,12,16,2);a.line(8,12,16,12,2);
    } else if(name=="ConstructionTree") {
        a.path({{12,2},{6,9},{9,9},{3,16},{9,16},{9,18},{15,18},{15,16},{21,16},{15,9},{18,9},{12,2}});
        a.line(12,18,12,22);a.line(7,22,17,22);
    } else if(name=="ConstructionTerrain") {
        a.path({{2,20},{9,5},{14,13},{18,7},{23,20},{2,20}});
        a.path({{6.5F,10},{9,11.5F},{11,9}});a.path({{16,11},{18,12},{19.5F,10}});
    } else if(name=="ConstructionArea") {
        a.path({{3,5},{9,2},{15,5},{21,2},{21,19},{15,22},{9,19},{3,22},{3,5}});
        a.line(9,2,9,19);a.line(15,5,15,22);
    } else if(name=="ConstructionSliders") {
        a.line(3,6,21,6);a.line(3,12,21,12);a.line(3,18,21,18);
        a.line(8,3.5F,8,8.5F,3);a.line(16,9.5F,16,14.5F,3);a.line(10,15.5F,10,20.5F,3);
    } else if(name=="ConstructionPin") {
        a.path({{8,3},{16,3},{14,9},{19,14},{5,14},{10,9},{8,3}});a.line(12,14,12,22);
    } else if(name=="ConstructionBus") {
        a.path({{5,7},{6,4},{18,4},{19,7},{19,17},{5,17},{5,7}});
        a.line(6,10,18,10);a.line(12,4,12,10);a.line(7,17,7,20,2);a.line(17,17,17,20,2);
        a.line(7.5F,14,8.5F,14,2);a.line(15.5F,14,16.5F,14,2);
    } else if(name=="ConstructionBusStop") {
        a.line(5,5,19,5,2);a.line(6,5,6,19);a.line(18,5,18,19);
        a.line(8,14,16,14);a.line(9,14,9,18);a.line(15,14,15,18);
        a.line(21,4,21,20);a.line(19.5F,6,22.5F,6,2);
    } else if(name=="ConstructionHarbor") {
        a.path({{3,14},{21,14},{19,18},{6,18},{3,14}});a.path({{8,14},{8,9},{15,9},{17,14}});
        a.line(11,9,11,6);a.line(3,21,8,21);a.line(10,21,15,21);a.line(17,21,22,21);
    } else if(name=="ConstructionAirfield") {
        a.path({{12,2},{13,9},{21,13},{21,15},{13,13},{13,19},{16,21},{16,22},{12,21},{8,22},{8,21},{11,19},{11,13},{3,15},{3,13},{11,9},{12,2}});
    } else if(name=="ConstructionSignal") {
        a.path({{9,21},{12,8},{15,21}});a.line(7,21,17,21);
        a.path({{7,5},{5,8},{7,11}});a.path({{17,5},{19,8},{17,11}});
        a.line(12,4,12,5,3);
    } else if(name=="ConstructionFlame") {
        a.path({{12,2},{9,8},{9,12},{6,9},{4,15},{6,20},{12,22},{18,20},{20,15},{17,9},{16,13},{14,10},{15,6},{12,2}});
        a.path({{12,14},{9,19},{12,21},{15,19},{12,14}},1.3F);
    } else if(name=="ConstructionLock") {
        a.path({{7,10},{7,5},{9,3},{15,3},{17,5},{17,10}});
        a.path({{5,10},{19,10},{19,21},{5,21},{5,10}});a.line(12,14,12,17,2);
    }
}
void road_tile(Art& a,std::string_view name) {
    const int lanes=name=="road.narrow"?1:name=="road.collector"?4:(name=="road.arterial" || name=="road.highway")?6:2;
    const float half=3.F+static_cast<float>(lanes)*1.5F;
    const float left=16-half,right=16+half;
    a.polygon({{left+2,2},{right-2,2},{right,22},{left,22}},road);
    a.line(left+2,2,left,22,.7F,edge);a.line(right-2,2,right,22,.7F,edge);
    for(int lane=1;lane<lanes;++lane) {
        const float t=static_cast<float>(lane)/static_cast<float>(lanes);
        const float top=left+2+(2*half-4)*t,bottom=left+2*half*t;
        for(int dash=0;dash<4;++dash) {
            const float y=3+static_cast<float>(dash)*5;
            const auto x=[&](float py){return top+(bottom-top)*(py-2)/20;};
            a.line(x(y),y,x(y+2.3F),y+2.3F,.65F,lane*2==lanes?yellow:edge);
        }
    }
    if(lanes==1){a.line(16,18,16,7,1.1F);a.path({{13.5F,10},{16,7},{18.5F,10}},1.1F);}
    if(name=="road.highway")a.rect(15.2F,2,1.6F,20,{.43F,.66F,.47F});
}
void rail_tile(Art& a,std::string_view name) {
    const bool double_track=name=="rail.track.double" || name=="rail.station.central" || name=="rail.station.island";
    const auto track=[&](float center){for(int y=3;y<23;y+=3)a.line(center-3.F,static_cast<float>(y),center+3.F,static_cast<float>(y),.7F,{.43F,.55F,.63F});a.line(center-1.8F,2,center-1.8F,22,.7F,edge);a.line(center+1.8F,2,center+1.8F,22,.7F,edge);};
    if(name=="rail.track.subway")a.path({{9,22},{6,18},{6,6},{9,2},{23,2},{26,6},{26,18},{23,22}},2,{.53F,.58F,.70F});
    if(name=="rail.track.elevated"){a.rect(10,1,12,22,{.29F,.43F,.57F});a.line(6,20,26,20,2);}
    if(name=="rail.track.quad") { for(float center : {5.F,12.F,19.F,26.F}) track(center); }
    else { track(double_track?11.F:16.F);if(double_track)track(22); }
    if(name=="rail.station.island") {
        a.rect(13,3,7,18,{.71F,.67F,.57F});
        a.rect(5,10,23,4,{.52F,.73F,.87F});
        a.rect(5,8,4,2,{.68F,.83F,.92F});a.rect(24,14,4,2,{.68F,.83F,.92F});
    } else if(name.starts_with("rail.station")){a.rect(3,5,5,14,{.52F,.73F,.87F});a.rect(24,5,5,14,{.52F,.73F,.87F});a.rect(2,4,28,3,{.68F,.83F,.92F});}
    if(name=="rail.depot"){a.rect(6,3,20,13,{.46F,.61F,.72F});a.path({{3,4},{16,0.5F},{29,4}},1.5F,edge);}
}
} // namespace
bool construction_art(std::string_view name,int& width,int& height,std::vector<std::uint8_t>& pixels) {
    if(name.starts_with("Construction")) {
        width=48;height=48;Art art(width,height,24);pictogram(art,name);pixels=std::move(art.pixels);return true;
    }
    if(!name.starts_with("tile-"))return false;
    name.remove_prefix(5);width=64;height=48;Art art(width,height,32);
    if(name.starts_with("road."))road_tile(art,name);
    else if(name.starts_with("rail."))rail_tile(art,name);
    else if(name.starts_with("zone.")) {
        constexpr std::array<Color,4> colors{{{.32F,.77F,.54F},{.29F,.61F,.87F},{.94F,.69F,.29F},{.66F,.48F,.86F}}};
        const int use=name=="zone.c"?1:name=="zone.i"?2:name=="zone.o"?3:0;
        art.rect(1,2,30,20,{.27F,.35F,.41F});
        for(int y=0;y<2;++y)for(int x=0;x<4;++x)art.rect(2.F+static_cast<float>(x)*7.5F,3.F+static_cast<float>(y)*10.F,6.2F,8.F,colors[static_cast<std::size_t>(name=="zone.rcio"?x:use)]);
    } else if(name.starts_with("terrain.")) {
        art.path({{2,19},{9,14},{15,16},{23,12},{30,16}},2,edge);
        if(name=="terrain.raise" || name=="terrain.lower") {
            const float direction=name=="terrain.raise"?-1.F:1.F;
            art.line(16,8-direction*3,16,8+direction*3,1.6F,yellow);
            art.path({{13,8},{16,8+direction*3},{19,8}},1.6F,yellow);
        } else if(name=="terrain.level")art.line(7,8,25,8,2,yellow);
        else art.path({{5,8},{10,6},{16,8},{22,6},{27,8}},1.6F,yellow);
    } else return false;
    pixels=std::move(art.pixels);return true;
}
} // namespace metroplex::ui
