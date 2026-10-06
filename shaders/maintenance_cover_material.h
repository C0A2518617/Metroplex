#ifndef METROPLEX_MAINTENANCE_COVER_MATERIAL_H
#define METROPLEX_MAINTENANCE_COVER_MATERIAL_H
// Shared scalar material evaluation for HLSL and the offline CPU mesh review.
// These are shaded marks on an opaque surface, not displacement or open holes.
#ifdef __cplusplus
#include <cmath>
namespace metroplex::graphics {
#define MC_FN inline
#define MC_UINT unsigned
#else
#define MC_FN
#define MC_UINT uint
#endif
struct MaintenanceCoverColor {float r; float g; float b;};
MC_FN float mc_abs(float v) {return v < 0.0f ? -v : v;}
MC_FN float mc_max(float a,float b) {return a>b?a:b;}
MC_FN float mc_min(float a,float b) {return a<b?a:b;}
MC_FN float mc_smooth(float a,float b,float x) {
    const float t=mc_min(1.0f,mc_max(0.0f,(x-a)/(b-a)));
    return t*t*(3.0f-2.0f*t);
}
MC_FN float mc_floor(float x) {
#ifdef __cplusplus
    return std::floor(x);
#else
    return floor(x);
#endif
}
MC_FN float mc_sqrt(float x) {
#ifdef __cplusplus
    return std::sqrt(x);
#else
    return sqrt(x);
#endif
}
MC_FN MaintenanceCoverColor mc_color(float r,float g,float b) {
    MaintenanceCoverColor c;c.r=r;c.g=g;c.b=b;return c;
}
MC_FN MaintenanceCoverColor mc_mix(MaintenanceCoverColor a,MaintenanceCoverColor b,float t) {
    return mc_color(a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t);
}
MC_FN bool maintenance_cover_element(MC_UINT element) {return element==16U || element==23U || element==24U;}
MC_FN float mc_slot(float u,float v,float hu,float hv,float aa) {
    return 1.0f-mc_smooth(-aa,aa,mc_max(mc_abs(u)-hu,mc_abs(v)-hv));
}
MC_FN MaintenanceCoverColor maintenance_cover_color(MC_UINT element,float u,float v,float footprint,float detail) {
    const MaintenanceCoverColor iron=mc_color(.17f,.185f,.18f);
    if(detail<=.0001f)return iron;
    const float aa=mc_max(footprint,.0007f);
    const bool round_cover=element==16U;
    const bool fire=element==24U;
    const float half_u=fire?.19f:.12f,half_v=fire?.25f:.16f;
    // Distance inward from the outer boundary, in metres.
    const float edge=round_cover?.32f-mc_sqrt(u*u+v*v):mc_min(half_u-mc_abs(u),half_v-mc_abs(v));
    const float frame=1.0f-mc_smooth(.022f-aa,.022f+aa,edge);
    const float gap=1.0f-mc_smooth(.003f,.003f+aa,mc_abs(edge-.029f));
    const float inner=mc_smooth(.037f-aa,.037f+aa,edge);
    const float pitch=round_cover?.060f:(fire?.052f:.042f);
    const float x=(u+v)*.70710678f/pitch,y=(u-v)*.70710678f/pitch;
    const float dx=mc_abs((x-mc_floor(x))-.5f)*pitch;
    const float dy=mc_abs((y-mc_floor(y))-.5f)*pitch;
    const float ribs=(1.0f-mc_smooth(.002f,.002f+aa,mc_min(dx,dy)))*inner;
    // Broad enough to read nearby, filtered away before they become moire.
    const float fine=1.0f-mc_smooth(.003f,.018f,footprint);
    MaintenanceCoverColor c=mc_mix(iron,mc_color(.28f,.295f,.285f),ribs*fine);
    MaintenanceCoverColor rim=mc_color(.27f,.285f,.27f);
    if(!round_cover) {
        rim=mc_color(.21f,.40f,.51f);
        if(fire)rim=mc_color(.70f,.54f,.12f);
    }
    c=mc_mix(c,rim,frame);
    c=mc_mix(c,mc_color(.035f,.042f,.04f),gap);
    // Lifting-key recesses; purely albedo shading, never alpha or geometry holes.
    const float slot_v=round_cover?.22f:half_v-.052f;
    float slot=mc_slot(u,v+slot_v,.027f,.008f,aa);
    if(round_cover || fire)slot=mc_max(slot,mc_slot(u,v-slot_v,.027f,.008f,aa));
    else { // Restrained rectangular hinge pad opposite the valve-cover recess.
        const float hinge=mc_slot(u,v-slot_v,.032f,.009f,aa);
        c=mc_mix(c,mc_color(.25f,.265f,.255f),hinge);
    }
    c=mc_mix(c,mc_color(.024f,.03f,.028f),slot);
    return mc_mix(iron,c,detail);
}
#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#undef MC_FN
#undef MC_UINT
#endif
