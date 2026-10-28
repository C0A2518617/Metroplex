#ifndef METROPLEX_VIRTUAL_MATERIAL_ENCODING
#define METROPLEX_VIRTUAL_MATERIAL_ENCODING
// Y-up full-sphere octahedral encoding: no positive-Y assumption.
float2 virtualOctSign(float2 v) {return float2(v.x>=0?1:-1,v.y>=0?1:-1);}
float2 virtualEncodeNormal(float3 n) {
    n/=max(abs(n.x)+abs(n.y)+abs(n.z),1.e-8f);
    float2 p=n.xz;
    if(n.y<0)p=(1.0f-abs(p.yx))*virtualOctSign(p);
    return p*.5f+.5f;
}
float3 virtualDecodeNormal(float2 encoded) {
    const float2 p=encoded*2.0f-1.0f;
    float3 n=float3(p.x,1.0f-abs(p.x)-abs(p.y),p.y);
    if(n.y<0)n.xz=(1.0f-abs(n.zx))*virtualOctSign(n.xz);
    return normalize(n);
}
#endif
