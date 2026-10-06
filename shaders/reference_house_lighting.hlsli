// Only the authored reference townhouse opts into this bounded local field.
// Coordinates remain in house metres after parcel rotation/scaling. There is
// no light list and no additional geometry or scene-wide lighting work.
uint houseRoom(float3 p) {
    if(p.z>2.5f) return p.y<2.7f ? 0U : (p.x<0 ? 1U : 2U);
    if(p.z<-3.1f) return p.y<2.7f ? 3U : 4U;
    return 5U+(p.x>0?4U:0U)+(p.y>2.7f?2U:0U)+(p.z>-.25f?1U:0U);
}
float houseRoomOccupancy(uint room,uint pattern,float hour) {
    const float evening=smoothstep(16.5f,19.0f,hour)*(1-smoothstep(22.0f,24.0f,hour));
    const float morning=smoothstep(5.0f,6.0f,hour)*(1-smoothstep(7.0f,8.0f,hour));
    const float random=float(hash_u32(room*73U+pattern*17U+47U)&65535U)/65535.0f;
    const float rank=room==0U ? .12f : room==3U ? .25f : .18f+random*.75f;
    const float occupancy=.07f+.65f*evening+.30f*morning;
    return smoothstep(rank-.035f,rank+.035f,occupancy)*(.76f+.24f*random);
}
void houseWindow(uint room,out float3 center,out float2 halfSize,out float3 facing) {
    if(room<3U) {
        center=room==0U?float3(.858f,1.42f,2.85f):float3(room==1U?-.975f:.975f,4.28f,2.85f);
        halfSize=room==0U?float2(.7605f,.54f):float2(.624f,.55f);
        facing=float3(0,0,1);
    } else if(room<5U) {
        center=room==3U?float3(.585f,1.66f,-3.35f):float3(0,4.28f,-3.35f);
        halfSize=room==3U?float2(.741f,.325f):float2(.975f,.51f);
        facing=float3(0,0,-1);
    } else {
        uint side=room-5U;
        center=float3(side>=4U?1.95f:-1.95f,(side%4U)>=2U?4.28f:1.5f,side%2U==0U?-1.8f:1.3f);
        halfSize=.45f.xx; facing=float3(side>=4U?1:-1,0,0);
    }
}
float3 houseNightIrradiance(float3 p,float3 normal,uint pattern,float hour) {
    float porch=0;
    if(p.z>2.68f && p.y<2.48f) {
        const float3 delta=float3(-1.092f,2.44f,3.11f)-p;
        const float distanceSquared=dot(delta,delta);
        const float distance=sqrt(distanceSquared);
        const float3 direction=delta/max(distance,.01f);
        const float beam=smoothstep(.18f,.76f,direction.y);
        const float incidence=.12f+.88f*saturate(dot(normal,direction));
        porch=2.7f*beam*incidence/(.55f+distanceSquared)*
            (1-smoothstep(2.6f,4.2f,distance));
    }
    float spill=0;
    // Only the nearest opening contributes: a bounded local field rather
    // than evaluating thirteen lights for every visible house fragment.
    {
        const uint room=houseRoom(p);
        float3 center,facing;float2 halfSize;
        houseWindow(room,center,halfSize,facing);
        const float3 d=p-center;
        const float outward=dot(d,facing);
        // Only the reveal, sill, adjacent exterior and narrow ground strip.
        if(outward>=-.10f && outward<1.2f) {
            const float horizontal=room>=5U?abs(d.z):abs(d.x);
            const float2 edge=max(float2(horizontal,abs(d.y))-halfSize,0.0f);
            const float distance=length(float3(edge,outward));
            // A narrow side opening transmits less total light than a broad
            // living-room window; equal-radius pools made it a spotlight.
            const float aperture=saturate(halfSize.x*halfSize.y/.48f);
            const float fade=1-smoothstep(.03f,.45f+.60f*aperture,distance);
            if(fade>0) spill+=.22f*aperture*fade*fade*houseRoomOccupancy(room,pattern,hour)*
                ((room>=5U?.035f:.32f)+.60f*(1-abs(dot(normal,facing))));
            // Low windows also illuminate upward-facing exterior receivers:
            // gravel, sill and equipment tops. Keep this outside the envelope
            // and beneath the opening, with falloff from the aperture edge.
            if(center.y<2.0f && normal.y>.25f && p.y<center.y-halfSize.y+.10f) {
                const float below=max(center.y-halfSize.y-p.y,0.0f);
                const float lateral=1-smoothstep(halfSize.x,halfSize.x+.45f,horizontal);
                const float depthFade=1-smoothstep(.35f,1.2f,outward);
                spill+=.34f*aperture*normal.y*lateral*depthFade/(1+below*below)*
                    houseRoomOccupancy(room,pattern,hour);
            }
        }
    }
    return float3(1.0f,.76f,.49f)*porch+float3(1.0f,.86f,.67f)*spill;
}
