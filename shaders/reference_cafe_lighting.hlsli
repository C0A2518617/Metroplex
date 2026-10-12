// Bounded diffuse approximation for the small authored kissaten only.
// Not a scene light list: it follows the parcel's retained local coordinates.
float cafeOpening(float hour) {
    return smoothstep(7.5f,8.0f,hour)*(1-smoothstep(22.5f,23.0f,hour));
}
float cafeLamp(float3 p,float3 n,float3 source,float power) {
    const float3 delta=source-p;
    const float d2=dot(delta,delta);
    const float3 direction=delta*rsqrt(max(d2,.01f));
    const float down=smoothstep(-.1f,.55f,direction.y);
    return power*(.22f+.78f*abs(dot(n,direction)))*down/(.55f+d2);
}
float3 cafeIrradiance(float3 p,float3 n,float exteriorIntensity) {
    float light=0;
    if(abs(p.x)<2.255f && p.z> -2.96f && p.z<3.005f && p.y>.13f && p.y<2.96f) {
        light=.13f;
        light+=cafeLamp(p,n,float3(-1.86f,2.08f,2.48f),1.2f);
        light+=cafeLamp(p,n,float3(-.96f,2.08f,2.48f),1.2f);
        light+=cafeLamp(p,n,float3(-1.25f,2.17f,-1.58f),1.9f);
    }
    // Entrance sconce and under-visor sign wash cannot illuminate the roof,
    // rear wall or outer sides through the opaque building envelope.
    if(p.z>3.005f && p.y<2.96f) {
        light+=cafeLamp(p,n,float3(1.34f,2.47f,3.20f),1.3f)*
            (1-smoothstep(3.20f,3.8f,p.z));
        if(p.y>2.35f && p.z<3.24f)
            light+=.50f*(1-smoothstep(1.20f,1.50f,abs(p.x+1.00f)));
        if(p.y<.25f) {
            const float aperture=1-smoothstep(1.22f,1.65f,abs(p.x+1.0f));
            light+=.45f*abs(n.y)*aperture*(1-smoothstep(3.10f,3.55f,p.z));
        }
        light*=exteriorIntensity;
    }
    return float3(1.0f,.77f,.51f)*light;
}

// Revision2 only: counter task circuit remains at half power while tidying;
// front pendants, sign and exterior sconce switch off immediately at22:30.
float3 cafeOperationalIrradiance(float3 p,float3 n,float exteriorIntensity,uint state) {
    if(state==1U)return cafeIrradiance(p,n,exteriorIntensity);
    float light=0;
    if(state==2U && abs(p.x)<2.255f && p.z>-2.96f && p.z<3.005f && p.y>.13f && p.y<2.96f)
        light=.065f+cafeLamp(p,n,float3(-1.25f,2.17f,-1.58f),.95f);
    return float3(1.0f,.77f,.51f)*light;
}
