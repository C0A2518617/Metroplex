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
// Quintic gradient noise: unlike value-noise slopes, lattice corners do not
// all turn into flat mirrors. Used for the nonperiodic capillary spectrum.
float waterGradientNoise(float2 p) {
    float2 cell=floor(p), f=frac(p);
    float2 u=f*f*f*(f*(f*6.0f-15.0f)+10.0f);
    float4 angles=frac(sin(float4(dot(cell,float2(127.1f,311.7f)),
        dot(cell+float2(1,0),float2(127.1f,311.7f)),
        dot(cell+float2(0,1),float2(127.1f,311.7f)),
        dot(cell+1,float2(127.1f,311.7f))))*43758.5453f)*6.2831853f;
    float4 gx=cos(angles), gz=sin(angles);
    float4 v=gx*float4(f.x,f.x-1,f.x,f.x-1)+gz*float4(f.y,f.y,f.y-1,f.y-1);
    return lerp(lerp(v.x,v.y,u.x),lerp(v.z,v.w,u.x),u.y);
}
float3 cinemaWaterNormal(float2 xz,float seconds) {
    float2 slope=0;
    // Independently advected and rotated bands, spanning ripples to broad
    // wind waves. There is no pair of fixed crossing sine waves / repeat grid.
    float2 q=xz*.27f+float2(.041f,-.067f)*seconds;
    float amplitude=.038f;
    [unroll] for(int octave=0;octave<4;++octave) {
        float footprint=max(length(ddx(q)),length(ddy(q)));
        float attenuation=1-smoothstep(.20f,.85f,footprint);
        const float e=.035f;
        float2 g=float2(waterGradientNoise(q+float2(e,0))-waterGradientNoise(q-float2(e,0)),
            waterGradientNoise(q+float2(0,e))-waterGradientNoise(q-float2(0,e)))/(2*e);
        // Rotate gradients back from each octave's domain to world XZ.
        float a=float(octave)*.721f, c=cos(a), s=sin(a);
        slope+=float2(c*g.x+s*g.y,-s*g.x+c*g.y)*amplitude*attenuation;
        q=float2(.751f*q.x-.660f*q.y,.660f*q.x+.751f*q.y)*2.137f+
            float2(19.17f,-7.83f)+float2(-.031f,.019f)*seconds;
        amplitude*=.72f;
    }
    return normalize(float3(-slope.x,1,-slope.y));
}
// Shared physical-scale water shading across all LODs, raster only.
float3 cinemaWater(float2 xz, float3 view, float3 sun, float3 sunTint,
    float day, float night, float seconds, float depth) {
    depth=depth<0 ? 4.0f : max(depth,0);
    float3 n=cinemaWaterNormal(xz,seconds);
    n=normalize(lerp(float3(0,1,0),n,smoothstep(.025f,1.2f,depth)));
    float nv=max(.025f,saturate(dot(n,view)));
    float fresnel=.0204f+.9796f*pow(1-nv,5);
    float3 reflectedDirection=reflect(-view,n);
    float skyHeight=saturate(reflectedDirection.y);
    float cloud=cinemaNoise(reflectedDirection.xz*3.1f+float2(17,9));
    float3 sky=lerp(float3(.42f,.47f,.48f),float3(.13f,.23f,.34f),sqrt(skyHeight));
    sky=lerp(sky,float3(.55f,.57f,.57f),smoothstep(.48f,.75f,cloud)*.32f);
    float3 reflected=lerp(float3(.016f,.023f,.039f),sky,day);
    float3 body=float3(.018f,.065f,.052f)*(.20f+day*.92f+night*.10f);
    float grain=waterGradientNoise(xz*1.73f)*.10f+waterGradientNoise(xz*.17f)*.08f;
    float3 bed=float3(.18f,.155f,.105f)*(1+grain)*(.16f+day*.80f+night*.06f);
    float3 transmission=exp(-depth*float3(.90f,.39f,.24f));
    body=lerp(body,bed,transmission);
    // GGX finite roughness and normal variance preserve the energy of waves
    // too small for a pixel, instead of turning them into bright round stamps.
    float variance=dot(ddx(n),ddx(n))+dot(ddy(n),ddy(n));
    float alpha=clamp(.032f+sqrt(variance)*.35f,.032f,.22f);
    float3 h=normalize(view+sun+1.e-6f);
    float nh=saturate(dot(n,h)), nl=saturate(dot(n,sun));
    float a2=alpha*alpha;
    float d=a2/(3.14159265f*pow(nh*nh*(a2-1)+1,2)+1.e-7f);
    float k=alpha*.5f;
    float geometry=nv/(nv*(1-k)+k)*nl/(nl*(1-k)+k);
    float f=.0204f+.9796f*pow(1-saturate(dot(view,h)),5);
    float solar=min(3.0f,d*geometry*f/max(4*nv,.001f))*.85f;
    return lerp(body,reflected,fresnel)+sunTint*solar*day;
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
