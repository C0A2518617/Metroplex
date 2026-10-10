// Bounded light for slot 15's authored workshop; local metre coordinates are
// retained in roadProfile (top bits 01, asset-material bit 31) and decoded by VS.
float workshopOpening(float hour) {
    return smoothstep(6.5f,7.5f,hour)*(1-smoothstep(22.0f,23.0f,hour));
}
float3 workshopIrradiance(float3 p,float3 n) {
    float light=0;
    // The open loading bay illuminates its real floor and tools. The roof,
    // office storey and rear/side exterior cannot receive light through walls.
    if(abs(p.x)<4.42f && p.z> -6.25f && p.z<1.92f && p.y>.08f && p.y<3.49f)
        light=.15f+.10f*(1-smoothstep(0.0f,4.5f,abs(p.x+.9f)));
    if(p.z>1.92f && p.z<6.7f && p.y<3.6f) {
        const float aperture=1-smoothstep(1.6f,2.65f,abs(p.x+.9f));
        if(p.y<.22f)light+=.48f*abs(n.y)*aperture*(1-smoothstep(2.1f,6.5f,p.z));
        else if(p.z<2.45f)light+=.20f*aperture*(1-smoothstep(2.0f,3.6f,p.y));
    }
    return float3(1.0f,.86f,.66f)*light;
}
