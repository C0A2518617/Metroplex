// Indices match industrial_interiors::indices; local coordinates remain stable
// under world placement/rotation. Only actual open portal bounds cast spill.
float industrialOpening(uint factory,bool office,float hour) {
    static const float starts[13]={7,6,7,5,6,7,7,5,5,7,6,7,7};
    static const float closes[13]={22,23,22,23,23,23,21,21.5f,23,20.5f,23.5f,22,22};
    const uint i=min(factory,12U);
    const bool dispatch=i==1U||i==3U||i==8U;
    const float start=office?(dispatch?6.0f:7.5f):starts[i];
    const float closing=office?(dispatch?22.5f:20.5f):closes[i];
    return smoothstep(start-.5f,start+.5f,hour)*(1-smoothstep(closing-.5f,closing+.5f,hour));
}
float industrialPortalLight(float3 p,float3 n,float x,float z,float width,float height,float floorY) {
    const float transverse=1-smoothstep(width*.43f,width*.5f+.35f,abs(p.x-x));
    const float vertical=1-smoothstep(height-.18f,height+.05f,p.y-floorY);
    // Raised loading platforms still cast a little light onto the lower yard.
    if(p.y<-.25f || vertical<=0)return 0;
    const float forward=p.z-z;
    float light=0;
    if(forward>=-4 && forward<=0 && p.y>=floorY-.25f)
        light=.16f*(1-smoothstep(1.0f,4.0f,-forward));
    if(forward>0 && forward<4.5f) {
        if(p.y<floorY+.30f)light+=.40f*abs(n.y)*(1-smoothstep(.3f,4.5f,forward))/
            (1+max(0,floorY-p.y)*.35f);
        else if(forward<.30f)light+=.12f*(1-smoothstep(.04f,.30f,forward));
    }
    return light*transverse*vertical;
}
float3 industrialIrradiance(uint factory,float3 p,float3 n) {
    float light=0;
    switch(factory) {
        case 0:light=industrialPortalLight(p,n,-.9f,2.25f,4.2f,3.65f,.1f);break;
        case 1:light=industrialPortalLight(p,n,-4.3f,3.4f,4.8f,4.9f,.1f);break;
        case 2:light=industrialPortalLight(p,n,-5.6f,.89f,3.5f,3.9f,0)+industrialPortalLight(p,n,1.4f,.89f,3.5f,3.9f,0);break;
        case 3:light=industrialPortalLight(p,n,-8,-.11f,3.4f,3.15f,1)+industrialPortalLight(p,n,-2,-.11f,3.4f,3.15f,1)+industrialPortalLight(p,n,4,-.11f,3.4f,3.15f,1);break;
        case 4:light=industrialPortalLight(p,n,-3,7.5f,4.4f,4.5f,.14f)+industrialPortalLight(p,n,9.3f,6.5f,3.7f,3.8f,.14f);break;
        case 5:light=industrialPortalLight(p,n,3.6f,4.5f,5.2f,4.7f,.14f);break;
        case 6:light=industrialPortalLight(p,n,-5.5f,4.2f,3,2.95f,.1f);break;
        case 7:light=industrialPortalLight(p,n,-5.1f,.89f,3.2f,3.5f,0);break;
        case 8:light=industrialPortalLight(p,n,-6.6f,.89f,3.2f,3.15f,1)+industrialPortalLight(p,n,-.3f,.89f,3.2f,3.15f,1);break;
        case 9:light=industrialPortalLight(p,n,-3.9f,1.9f,14,4.8f,0);break;
        case 10:light=industrialPortalLight(p,n,3,4,4.2f,3.9f,.14f);break;
        case 11:light=industrialPortalLight(p,n,-5,6,4.4f,4.4f,.14f)+industrialPortalLight(p,n,9.5f,7.5f,3.8f,3.8f,.14f);break;
        case 12:light=industrialPortalLight(p,n,-6.4f,2.5f,5.4f,4.9f,.14f)+industrialPortalLight(p,n,4.2f,2.5f,5,4.7f,.14f);break;
    }
    const float3 tint=factory==4U?float3(1,.84f,.65f):factory==7U||factory==8U?float3(.82f,.91f,1):float3(.94f,.95f,.87f);
    return tint*min(light,.45f);
}
