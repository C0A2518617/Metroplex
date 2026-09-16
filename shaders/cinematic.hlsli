// Raster-only helpers. World-space distances are metres.
float cinemaNoise(float2 p) {
    float2 i=floor(p), f=frac(p);
    f=f*f*(3.0f-2.0f*f);
    float4 h=frac(sin(float4(dot(i,float2(127.1f,311.7f)),
        dot(i+float2(1,0),float2(127.1f,311.7f)),
        dot(i+float2(0,1),float2(127.1f,311.7f)),
        dot(i+1,float2(127.1f,311.7f))))*43758.5453f);
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}
float3 cinemaBump(float3 n,float3 p,float height,float metres) {
    float3 dx=ddx(p), dy=ddy(p);
    float3 r1=cross(dy,n), r2=cross(n,dx);
    float det=dot(dx,r1);
    float3 gradient=(ddx(height)*r1+ddy(height)*r2)*(abs(det)>1.e-8f?metres/det:0.0f);
    gradient*=min(1.0f,.22f/max(length(gradient),1.e-5f));
    return normalize(n-gradient);
}
// GGX / Schlick dielectric BRDF. Reflectivity is not metalness.
float3 cinemaDirect(float3 albedo,float3 n,float3 v,float3 l,float roughness,float f0) {
    float3 h=normalize(v+l+1.e-6f);
    float nl=saturate(dot(n,l)), nv=max(.04f,saturate(dot(n,v)));
    float nh=saturate(dot(n,h)), vh=saturate(dot(v,h));
    float a=max(.06f,roughness*roughness), a2=a*a;
    float denom=nh*nh*(a2-1.0f)+1.0f;
    float distribution=a2/max(3.14159265f*denom*denom,1.e-5f);
    float k=(roughness+1.0f)*(roughness+1.0f)*.125f;
    float visibility=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    float fresnel=f0+(1-f0)*pow(1-vh,5);
    float specular=distribution*visibility*fresnel/max(4*nv*nl,.001f);
    return ((1-fresnel)*albedo/3.14159265f+min(specular,12.0f))*nl;
}
float3 cinemaAmbient(float3 n,float day,float night,float wet) {
    float hemi=saturate(n.y*.5f+.5f);
    // Neutral ground bounce plus mildly cool skylight. Strong blue fill on
    // every facade previously turned concrete into blue paint at dusk.
    float3 clear=lerp(float3(.10f,.096f,.088f),float3(.24f,.255f,.275f),hemi);
    float3 overcast=float3(.14f,.155f,.17f)*(.70f+.30f*hemi);
    return lerp(clear,overcast,wet)*day+
        float3(.065f,.074f,.090f)*night;
}

// Stable analytic environment for opaque glass. This is sky illumination,
// not a claim of nearby-building reflection or ray tracing. It remains
// available when screen-space reflection rays leave the screen.
float3 cinemaGlazingEnvironment(float3 reflected,float3 sun,float3 tint,float day,float wet) {
    float sky=smoothstep(-.10f,.58f,reflected.y);
    float3 environment=lerp(float3(.30f,.32f,.31f),float3(.105f,.19f,.29f),sky);
    float cloud=cinemaNoise(reflected.xz*3.7f+reflected.y*float2(2.1f,-1.6f));
    cloud=smoothstep(.40f,.72f,cloud)*smoothstep(-.06f,.28f,reflected.y);
    environment=lerp(environment,float3(.58f,.60f,.60f),cloud*.75f);
    environment=lerp(environment,float3(.28f,.30f,.32f),wet*.65f);
    environment+=tint*pow(saturate(dot(reflected,sun)),160.0f)*.45f;
    return environment*day+float3(.008f,.013f,.022f)*(1-day);
}

float3 cinemaMeadow(float2 worldXZ) {
    float broad=cinemaNoise(worldXZ/95.0f);
    float medium=cinemaNoise(worldXZ/19.0f+17.0f);
    float region=cinemaNoise(worldXZ/360.0f+float2(51,19));
    float dry=smoothstep(.48f,.76f,region*.65f+broad*.35f);
    float soil=smoothstep(.64f,.82f,medium*.60f+broad*.40f)*(1-dry*.35f);
    float3 grass=lerp(float3(.098f,.137f,.055f),float3(.155f,.183f,.080f),broad);
    grass=lerp(grass,float3(.218f,.202f,.118f),dry*.65f);
    grass=lerp(grass,float3(.180f,.151f,.102f),soil*.65f);
    // Fine mottling fades by pixel footprint; the large patches survive LOD.
    float footprint=max(length(ddx(worldXZ)),length(ddy(worldXZ)));
    float fine=cinemaNoise(worldXZ/.37f);
    return grass*(.95f+medium*.10f)*(1+(fine-.5f)*.18f*(1-smoothstep(.18f,1.2f,footprint)));
}
// Shared physical-scale water shading across resident tiles and overview
// ribbons. The surface must not switch palette at a residency rectangle.
float3 cinemaWater(float2 xz, float3 view, float3 sun, float3 sunTint,
    float day, float night, float seconds) {
    // Both representations use the renderer's presentation clock, including
    // while simulation is paused. Fade subpixel waves, not their base color.
    float2 p=xz/6.0f+float2(.035f,-.023f)*seconds;
    float nx=cinemaNoise(p+float2(.08f,0))-cinemaNoise(p-float2(.08f,0));
    float nz=cinemaNoise(p+float2(0,.08f))-cinemaNoise(p-float2(0,.08f));
    float phaseA=dot(xz,float2(2.1f,.7f))-seconds*1.3f;
    float phaseB=dot(xz,float2(-.9f,1.8f))+seconds*.85f;
    float waveA=cos(phaseA)*exp2(-2.0f*fwidth(phaseA));
    float waveB=cos(phaseB)*exp2(-2.0f*fwidth(phaseB));
    float2 ripple=float2(.10f,.034f)*waveA+float2(-.036f,.072f)*waveB;
    float3 n=normalize(float3(nx*.9f+ripple.x,1,nz*.9f+ripple.y));
    float fresnel=.035f+.965f*pow(1-saturate(dot(n,view)),5);
    float skyHeight=saturate(reflect(-view,n).y);
    float3 sky=lerp(float3(.32f,.38f,.39f),float3(.14f,.24f,.31f),skyHeight);
    float3 reflected=lerp(float3(.016f,.027f,.047f),sky,day);
    float3 body=float3(.025f,.092f,.078f)*(.18f+day*.90f+night*.08f)*
        (.94f+.12f*cinemaNoise(p*.7f));
    // A real sun reflection is a finite-width glitter path, not a single
    // sub-pixel Phong dot. Pair a tight disc with a broader wave-broken lobe;
    // both use the same sun direction as the visible sky disc.
    float sunAlignment=saturate(dot(reflect(-sun,n),view));
    float sunDisc=pow(sunAlignment,320.0f)*1.45f;
    float sunGlitter=pow(sunAlignment,42.0f)*(.16f+.18f*cinemaNoise(p*2.3f+seconds*.04f));
    return lerp(body,reflected,saturate(fresnel+.10f))+
        sunTint*(sunDisc+sunGlitter)*day;
}
float cinemaShadowRadius(Texture2D<float> shadowMap,float2 uv,float receiver,float texel) {
    float sum=0.0f, count=0.0f;
    [unroll] for (uint i=0;i<4;++i) {
        float2 offset=float2((i&1)?2.0f:-2.0f,(i&2)?2.0f:-2.0f);
        int2 pixel=int2(clamp(uv/texel+offset,0.0f,1.0f/texel-1.0f));
        float blocker=shadowMap.Load(int3(pixel,0));
        if(blocker<receiver-.0006f) { sum+=blocker; count+=1; }
    }
    // Bounded contact hardening for the existing orthographic sun shadow map.
    return count>0.0f ? clamp((receiver-sum/count)*600.0f,.75f,2.6f) : .75f;
}
