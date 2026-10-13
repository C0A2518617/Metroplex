#ifndef METROPLEX_RETAIL_SURFACE_WEAR_H
#define METROPLEX_RETAIL_SURFACE_WEAR_H
// Opaque surface modulation only: no decals, geometry, opacity or lighting.
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace metroplex::graphics {
#define RW_FN inline
#define RW_UINT std::uint32_t
#define RW_ABS std::abs
#define RW_FLOOR std::floor
#define RW_FINITE std::isfinite
#define RW_MIN std::min
#define RW_MAX std::max
#else
#define RW_FN
#define RW_UINT uint
#define RW_ABS abs
#define RW_FLOOR floor
#define RW_FINITE isfinite
#define RW_MIN min
#define RW_MAX max
#endif
struct RetailSurfaceWear { float gain; float roughness_delta; };
RW_FN bool retail_wear_profile(RW_UINT profile,RW_UINT material) {
    return (profile&0xf0000000U)==0x30000000U && (material&0x80000000U)!=0U;
}
RW_FN RW_UINT retail_wear_semantic(RW_UINT profile) {return (profile>>23U)&7U;}
RW_FN float retail_wear_saturate(float x){return RW_MIN(1.0f,RW_MAX(0.0f,x));}
RW_FN float retail_wear_smooth(float a,float b,float x){
    const float t=retail_wear_saturate((x-a)/(b-a));return t*t*(3.0f-2.0f*t);
}
RW_FN float retail_wear_hash(RW_UINT x,RW_UINT z){
    RW_UINT n=x*0x9e3779b9U+z*0x85ebca6bU+0x165667b1U;
    n^=n>>16U;n*=0x7feb352dU;n^=n>>15U;
    return float(n&65535U)/65535.0f;
}
RW_FN float retail_wear_noise(float x,float z){
    // Inputs stay positive in the authored eight-metre coordinate domain.
    const float ix=RW_FLOOR(x),iz=RW_FLOOR(z);
    const float fx=x-ix,fz=z-iz;
    const float u=fx*fx*(3.0f-2.0f*fx),v=fz*fz*(3.0f-2.0f*fz);
    const float a=retail_wear_hash(RW_UINT(ix),RW_UINT(iz));
    const float b=retail_wear_hash(RW_UINT(ix)+1U,RW_UINT(iz));
    const float c=retail_wear_hash(RW_UINT(ix),RW_UINT(iz)+1U);
    const float d=retail_wear_hash(RW_UINT(ix)+1U,RW_UINT(iz)+1U);
    return (a+(b-a)*u)*(1.0f-v)+(c+(d-c)*u)*v;
}
RW_FN float retail_wear_spot(float x,float z,float cx,float cz,float rx,float rz){
    const float u=(x-cx)/rx,v=(z-cz)/rz;
    return 1.0f-retail_wear_smooth(.25f,1.0f,u*u+v*v);
}
RW_FN RetailSurfaceWear retail_surface_wear(RW_UINT semantic,float x,float y,float z,
    float nx,float ny,float nz,float footprint) {
#ifdef __cplusplus
    (void)nz;
#endif
    RetailSurfaceWear result;result.gain=1.0f;result.roughness_delta=0.0f;
    // Reference successors on broad sites: a distinct local coordinate domain
    // keeps older eight-metre shops and the approved Gojo finish unchanged.
    const bool broad_site=semantic==7U;
    if(broad_site){x*=.25f;y*=.25f;z*=.25f;footprint*=.25f;semantic=6U;}
    // Ekimae revision3 only. Its reserved wear semantic retains a 32m local
    // height domain; all earlier wear coordinates and equations stay frozen.
    if(semantic==6U){
        if(!RW_FINITE(x)||!RW_FINITE(y)||!RW_FINITE(z)||!RW_FINITE(footprint)||
            RW_ABS(x)>8.0f||RW_ABS(z)>8.0f||y<0.0f||y>32.0f)return result;
        const float u=RW_ABS(nx)>.7f?z:x;
        const float broad=retail_wear_noise((u+16.f)*1.3f,(y+4.f)*1.7f);
        const float fine=1.f-retail_wear_smooth(.018f,.09f,RW_MAX(0.f,footprint));
        const float grain=retail_wear_noise((u+16.f)*38.f,(y+4.f)*38.f);
        const float chips=retail_wear_smooth(.57f,.82f,grain)*fine;
        const float rain=retail_wear_smooth(.47f,.79f,
            retail_wear_noise((u+16.f)*13.f,(y+4.f)*.20f));
        const float edge=retail_wear_smooth(20.f,26.4f,y);
        const float damp=1.f-retail_wear_smooth(.12f,1.15f,y);
        const float runoff=retail_wear_noise((u+16.f)*6.3f,(y+4.f)*.13f);
        const float tide=retail_wear_smooth(.55f,.78f,runoff)*
            (.35f+.65f*retail_wear_smooth(2.8f,4.3f,y-RW_FLOOR(y/4.2f)*4.2f));
        result.gain=.73f+.48f*broad-.23f*chips-.30f*rain*(.45f+.55f*edge)-.21f*damp-.20f*tide;
        if(RW_ABS(ny)>.7f && y<.25f){
            const float approach=retail_wear_spot(x,z,-1.f,5.9f,2.2f,2.6f);
            const float ground_broad=retail_wear_noise((x+16.f)*1.3f,(z+16.f)*1.3f);
            const float ground_grain=retail_wear_noise((x+16.f)*38.f,(z+16.f)*38.f);
            const float smudge=retail_wear_noise((x+16.f)*3.f,(z+16.f)*3.f);
            result.gain=.82f+.20f*ground_broad-.30f*smudge*approach-.17f*ground_grain*fine;
        }
        if(RW_ABS(ny)>.7f && y>26.f){
            const float roof_broad=retail_wear_noise((x+16.f)*1.4f,(z+16.f)*1.4f);
            const float roof_fine=retail_wear_noise((x+16.f)*28.f,(z+16.f)*28.f);
            result.gain=.67f+.34f*roof_broad-.15f*roof_fine*fine;
        }
        result.gain=RW_MAX(.45f,RW_MIN(1.15f,result.gain));
        result.roughness_delta=.04f+.10f*chips+.06f*rain;
        if(broad_site){result.gain=1.f+(result.gain-1.f)*.28f;result.roughness_delta*=.5f;}
        return result;
    }
    if(!RW_FINITE(x)||!RW_FINITE(y)||!RW_FINITE(z)||!RW_FINITE(footprint)||
        RW_ABS(x)>8.0f||RW_ABS(z)>8.0f||y<0.0f||y>8.0f)return result;
    // Fine wear fades before it becomes unstable subpixel noise.
    const float fine=1.0f-retail_wear_smooth(.008f,.040f,RW_MAX(0.0f,footprint));
    // Cafe revision2: local entry polishing and damp rear/downpipe plaster.
    // No modulation reaches glazing, signage, lamps or protected equipment.
    if(semantic==4U && ny>.70f && y<.18f) {
        const float entry=retail_wear_spot(x,z,1.34f,3.28f,.55f,.70f);
        const float heel=retail_wear_spot(x,z,1.15f,3.38f,.075f,.20f)*fine;
        result.gain=1.0f+.018f*entry-.045f*heel;
        result.roughness_delta=-.035f*entry;
    }
    if(semantic==5U && RW_ABS(ny)<.25f && y<.8f &&
       (z<-2.85f || (RW_ABS(x)>2.25f && z<-2.35f))) {
        const float damp=(1.0f-retail_wear_smooth(.12f,.65f,y))*
            (1.0f-retail_wear_smooth(.1f,.8f,RW_ABS(RW_ABS(x)-2.30f)));
        result.gain=1.0f-.075f*damp;result.roughness_delta=.025f*damp;
    }
    if((semantic==1U || semantic==3U) && ny>.70f && y>.07f && y<.18f) {
        const float noise=footprint>=.25f?.5f:retail_wear_noise((x+16.0f)*5.0f,(z+16.0f)*5.0f);
        const float grain=noise+(.5f-noise)*retail_wear_smooth(.08f,.25f,footprint);
        const float aisle=(1.0f-retail_wear_smooth(.18f,.62f,RW_ABS(x+.08f)))*
            retail_wear_smooth(-1.35f,-.75f,z)*(1.0f-retail_wear_smooth(2.65f,2.94f,z));
        float feet=0.0f;
        if(fine>0.0f)for(RW_UINT i=0U;i<8U;++i){
            const bool left=i<4U;const RW_UINT j=i%4U;
            const float cx=left?(j%2U==0U?-1.73f:-.75f):(j%2U==0U?.64f:1.38f);
            const float cz=left?(j<2U?2.29f:2.79f):(j<2U?2.19f:2.75f);
            feet=RW_MAX(feet,retail_wear_spot(x,z,cx,cz,.105f,.075f));
        }
        float scuff=0.0f;
        if(fine>0.0f)for(RW_UINT i=0U;i<3U;++i){
            // Irregular shoe drags, not regularly spaced circular stamps.
            const float cx=i==0U?-.22f:i==1U?.08f:-.04f;
            const float cz=i==0U?.28f:i==1U?1.13f:2.36f;
            const float cosine=i==0U?.9396926f:i==1U?.9781476f:.8660254f;
            const float sine=i==0U?.3420201f:i==1U?-.2079117f:.5f;
            const float dx=x-cx,dz=z-cz;
            const float edge=1.0f+.25f*(grain-.5f);
            const float width=(i==0U?.026f:i==1U?.040f:.030f)*edge;
            const float length=(i==0U?.18f:i==1U?.13f:.22f)*edge;
            const float strength=(i==0U?.70f:i==1U?.95f:.60f)*(.65f+.35f*grain);
            scuff=RW_MAX(scuff,strength*retail_wear_spot(
                dx*cosine+dz*sine,-dx*sine+dz*cosine,0.0f,0.0f,width,length));
        }
        const float drain=retail_wear_spot(x,z,-2.08f,-1.96f,.25f,.23f);
        // One faint threshold construction seam, not an all-over paving grid.
        const float seam=(1.0f-retail_wear_smooth(.003f,.013f,RW_ABS(z-1.65f)))*
            (1.0f-retail_wear_smooth(.70f,1.50f,RW_ABS(x+.10f)));
        const float crackLine=2.18f+(x+1.7f)*.21f+.012f*(grain-.5f);
        const float crack=(1.0f-retail_wear_smooth(.002f,.009f,RW_ABS(z-crackLine)))*
            retail_wear_smooth(-1.85f,-1.70f,x)*(1.0f-retail_wear_smooth(-1.15f,-.98f,x));
        const float dark=fine*(.065f*feet+.035f*scuff+.045f*seam+.060f*crack)+.060f*drain*(.65f+.35f*grain);
        result.gain=RW_MAX(.88f,RW_MIN(1.025f,1.0f+.018f*aisle*(.7f+.3f*grain)-dark));
        result.roughness_delta=RW_MAX(-.04f,RW_MIN(.04f,-.028f*aisle+.025f*drain+.012f*feet*fine));
        if(semantic==3U) {
            // Rev6 only: 16cm beige tiles, 8mm joints; integrated at distance.
            const float tx=(x+2.24f)/.16f,tz=(z+2.96f)/.16f;
            const float fx=tx-RW_FLOOR(tx),fz=tz-RW_FLOOR(tz);
            const float edge=RW_MIN(RW_MIN(fx,1.0f-fx),RW_MIN(fz,1.0f-fz))*.16f;
            const float aa=RW_MAX(.0005f,RW_MAX(0.0f,footprint)*.5f);
            const float joint=1.0f-retail_wear_smooth(.004f-aa,.004f+aa,edge);
            const float distant=retail_wear_smooth(.025f,.10f,footprint);
            const float coverage=joint+( .0975f-joint)*distant;
            const float variance=(retail_wear_hash(RW_UINT(RW_MAX(0.0f,RW_FLOOR(tx)+64.0f)),
                RW_UINT(RW_MAX(0.0f,RW_FLOOR(tz)+64.0f)))-.5f)*.04f*(1.0f-distant);
            result.gain*=1.0f-.50f*coverage+variance;
            result.roughness_delta+=.06f*coverage;
        }
    }
    if(semantic==2U && RW_ABS(ny)<.25f && RW_ABS(nx)>.70f && y>.07f && y<1.30f) {
        const float noise=footprint>=.25f?.5f:retail_wear_noise((z+16.0f)*6.0f,(y+16.0f)*9.0f);
        const float grain=noise+(.5f-noise)*retail_wear_smooth(.08f,.25f,footprint);
        const float base=(1.0f-retail_wear_smooth(.15f,.47f,y))*(.55f+.45f*grain);
        const float sill=(1.0f-retail_wear_smooth(.60f,.85f,RW_ABS(z+.325f)))*
            retail_wear_smooth(.57f,1.24f,y);
        const float streaks=(1.0f-retail_wear_smooth(.018f,.07f,RW_ABS(z+1.04f)))+
            (1.0f-retail_wear_smooth(.018f,.06f,RW_ABS(z-.40f)));
        const float pipe=x<0.0f?(1.0f-retail_wear_smooth(.06f,.20f,RW_ABS(z+1.96f)))*
            (1.0f-retail_wear_smooth(.18f,.66f,y)):0.0f;
        result.gain=RW_MAX(.88f,1.0f-.10f*base-.055f*sill*(.5f+.5f*grain)-.035f*streaks*sill*fine-.060f*pipe);
        result.roughness_delta=RW_MIN(.04f,.025f*base+.012f*sill);
    }
    return result;
}
#ifdef __cplusplus
} // namespace metroplex::graphics
#endif
#undef RW_FN
#undef RW_UINT
#undef RW_ABS
#undef RW_FLOOR
#undef RW_FINITE
#undef RW_MIN
#undef RW_MAX
#endif
