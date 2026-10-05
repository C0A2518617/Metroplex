#pragma once

#include "station_geometry_probe.h"
#include "engine/ui/font.h"

namespace metroplex::station_geometry_test {

// Reconstruct the 1-pixel source atlas independently of the renderer's run
// helper, then compare real emitted triangles in viewer-screen coordinates.
// This rejects mirrored asymmetric letters and accidentally filled counters.
inline void check_source_text(const std::vector<Triangle>&ink,const std::string&text,
    unsigned horizontal_axis,double horizontal_sign,const std::string&label) {
    require(!ink.empty(),label+" has no actual glyph triangles");
    struct Cell {double x,y;bool filled;};std::vector<Cell> cells;Box source,actual;
    auto&font=ui::UiFontSystem::thread_instance();font.ensure_text(text);const auto atlas=font.atlas();double advance=0;
    for(auto scalar:ui::utf8_to_codepoints(text)){
        const auto*g=font.find(scalar);require(g,label+" missing source glyph");
        const int width=static_cast<int>(g->width),height=static_cast<int>(g->height);
        const int ox=static_cast<int>(std::lround(static_cast<double>(g->u0)*atlas->width)),oy=static_cast<int>(std::lround(static_cast<double>(g->v0)*atlas->height));
        for(int row=0;row<height;++row)for(int col=0;col<width;++col){
            const auto index=static_cast<std::size_t>(oy+row)*atlas->width+ox+col;require(index<atlas->pixels.size(),label+" source glyph escaped atlas");
            const bool filled=atlas->pixels[index]>=128U;const double x=advance+g->bearing_x+col,y=-static_cast<double>(g->bearing_y)-row-1;
            cells.push_back({x+.5,y+.5,filled});if(filled){source.add({x,y,0});source.add({x+1,y+1,0});}
        }
        advance+=g->advance;
    }
    for(const auto&t:ink)for(const auto&p:t.p)actual.add({horizontal_sign*p[horizontal_axis],p[1],0});
    require(source.high[0]>source.low[0]&&source.high[1]>source.low[1],label+" source mask empty");
    const auto triangle_contains=[&](const Triangle&t,double x,double y){
        const double ax=horizontal_sign*t.p[0][horizontal_axis],ay=t.p[0][1],bx=horizontal_sign*t.p[1][horizontal_axis],by=t.p[1][1],cx=horizontal_sign*t.p[2][horizontal_axis],cy=t.p[2][1];
        const double d=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy);if(std::abs(d)<1e-12)return false;
        const double a=((by-cy)*(x-cx)+(cx-bx)*(y-cy))/d,b=((cy-ay)*(x-cx)+(ax-cx)*(y-cy))/d;
        return a>=-1e-4&&b>=-1e-4&&a+b<=1.0001;
    };
    unsigned checked=0;
    for(const auto&cell:cells){
        if(cell.x<source.low[0]||cell.x>source.high[0]||cell.y<source.low[1]||cell.y>source.high[1])continue;
        const double x=actual.low[0]+(cell.x-source.low[0])/(source.high[0]-source.low[0])*(actual.high[0]-actual.low[0]);
        const double y=actual.low[1]+(cell.y-source.low[1])/(source.high[1]-source.low[1])*(actual.high[1]-actual.low[1]);
        bool filled=false;for(const auto&t:ink)if(triangle_contains(t,x,y)){filled=true;break;}
        require(filled==cell.filled,label+" is mirrored, upside down, wrong, or differs from its actual source-font mask");++checked;
    }
    require(checked>=20,label+" insufficient source-mask evidence");
}
} // namespace metroplex::station_geometry_test
