#ifndef METROPLEX_MINAMO_LIGHTING_HLSLI
#define METROPLEX_MINAMO_LIGHTING_HLSLI
#include "minamo_operations.h"
// Fixed-cost, asset-local diffuse pools from the authored ceiling/sign fixtures.
// No dynamic light lists, shadow maps, texture reads or ray loops, including Low.
float3 minamoRetailIrradiance(float3 p,float4 circuits,float night) {
    const float work=circuits.x;
    const float sales=circuits.y;
    float room=0;
    if(abs(p.x)>4.05f && abs(p.x)<16.8f && p.z>4.50f && p.z<7.98f && p.y>5.5f &&
        p.y<(p.x<0?30.3f:25.9f)) {
        const float center=p.x<0?-10.5f:10.5f;
        const float bay=clamp(round((p.x-center)/4.333f),-1.0f,1.0f);
        const float level=floor((p.y-5.5f)/4.4f);
        const float3 d=p-float3(center+bay*4.333f,8.43f+level*4.4f,6.50f);
        room=(abs(bay)<.5f?work:sales)*2.6f/(1.0f+.28f*dot(d,d));
    }
    if(abs(p.x)<3.85f && p.z>3.72f && p.z<7.95f && p.y>4.4f && p.y<30.2f) {
        const float level=clamp(round((p.y-4.8f)/4.4f),0.0f,5.0f);
        const float3 d=p-float3(0,8.5f+level*4.4f,5.25f);
        const float safety=circuits.w==0.0f?.035f:0.0f;
        room+=work*1.1f/(1.0f+.12f*dot(d,d))+safety;
    }
    if(abs(p.x)<16.7f && p.z>5.0f && p.z<8.0f && p.y>.15f && p.y<3.0f)
        room+=work*.75f;
    float sign=0;
    const bool fascia=p.z>8.20f && p.z<8.95f && p.y>3.25f && p.y<4.85f && abs(p.x)<16.9f;
    const bool frontPoster=p.z>8.45f && p.z<8.95f && abs(p.x+12.5f)<3.15f && p.y>14.0f && p.y<24.1f;
    const bool sidePoster=abs(p.x+17.13f)<.40f && p.z>-7.3f && p.z<4.1f && p.y>12.7f && p.y<23.4f;
    if(fascia||frontPoster||sidePoster)sign=.85f*sales*night;
    float entry=0;
    if(p.x>-8.6f && p.x<-1.4f && p.z>7.9f && p.z<10.8f && p.y<3.0f) {
        const float3 d=p-float3(-5,2.95f,9.1f);
        entry=(.08f+.70f*work)*night/(1.0f+.25f*dot(d,d));
    }
    return float3(1.0f,.80f,.57f)*(room*(.25f+.75f*night)+sign+entry);
}
#endif
