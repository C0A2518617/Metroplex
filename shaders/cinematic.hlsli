// Raster-only helpers. World-space distances are metres.
#include "atmosphere.h"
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
// Physical construction detail shared by catalogue and instanced buildings.
// The joints are millimetres wide and converge to their area average rather
// than becoming stripes when the camera pulls back. Families: mortar 0,
// siding 1, slate 2, kawara 3, corrugated steel 4, concrete blocks 5.
float urbanMaterialJoint(float metres,float spacing,float width) {
    const float phase=frac(metres/spacing)*spacing;
    const float distance=min(phase,spacing-phase);
    const float aa=max(fwidth(metres),.0007f);
    const float resolved=1-smoothstep(width,width+aa,distance);
    return lerp(resolved,min(1.0f,width*2/spacing),smoothstep(spacing*.2f,spacing*.8f,aa));
}
float2 urbanConstructionDetail(float3 p,float3 n,uint family) {
    const float along=abs(n.x)>abs(n.z) ? p.z : p.x;
    const float footprint=max(length(ddx(p)),length(ddy(p)));
    const float fade=1-smoothstep(.10f,.70f,footprint);
    float relief=0, dark=0;
    if(family==1U) {
        const float row=urbanMaterialJoint(p.y,.19f,.0035f);
        const float panel=urbanMaterialJoint(along+floor(p.y/1.8f)*.63f,1.82f,.004f);
        relief=-(row*.003f+panel*.003f)*fade;
        dark=(row*.23f+panel*.14f)*fade;
    } else if(family==2U||family==3U) {
        const float slope=dot(p,float3(n.x,0,n.z))*n.y-p.y*length(n.xz);
        const float row=urbanMaterialJoint(slope,family==3U?.29f:.22f,.009f);
        const float tile=urbanMaterialJoint(along+floor(slope/.29f)*.15f,.31f,.006f);
        relief=family==3U ? sin(along*20.268f)*.010f-row*.004f : -row*.004f;
        relief*=fade;
        dark=(row*.20f+(family==3U?tile*.10f:0))*fade;
    } else if(family==4U) {
        relief=sin(along*41.89f)*.006f*fade;
        dark=(.5f+.5f*sin(along*41.89f))*.07f*fade;
    } else if(family==5U) {
        const float row=urbanMaterialJoint(p.y,.20f,.005f);
        const float block=urbanMaterialJoint(along+fmod(floor(p.y/.20f),2)*.20f,.40f,.005f);
        relief=-max(row,block)*.004f*fade;
        dark=max(row,block)*.26f*fade;
    } else {
        relief=(cinemaNoise(float2(along,p.y)*37.0f)-.5f)*.002f*fade;
    }
    return float2(relief,dark);
}
// GGX / Schlick dielectric BRDF. Reflectivity is not metalness.
// Metric UV gradients on horizontal parcel patches. Normalized UV edge bands
// used to become several metres wide on large lots and vanish on small ones.
float2 urbanUvGradientLengths(float2 uv,float2 xz) {
    float2 x=ddx(xz),y=ddy(xz),u=ddx(uv),v=ddy(uv);
    float determinant=x.x*y.y-x.y*y.x;
    float inverse=abs(determinant)>1.e-10f ? rcp(determinant) : 0;
    return float2(length(float2(u.x*y.y-v.x*x.y,v.x*x.x-u.x*y.x)),
        length(float2(u.y*y.y-v.y*x.y,v.y*x.x-u.y*y.x)))*abs(inverse);
}
float urbanPatchEdgeMetres(float2 uv,float2 xz) {
    float2 distance=min(saturate(uv),1-saturate(uv))/
        max(urbanUvGradientLengths(uv,xz),1.e-5f);
    return min(distance.x,distance.y);
}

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
// Bare steel/zinc only, not painted sheet metal or arbitrary reflectivity.
// Conductors have coloured specular and no diffuse lobe. The environment is
// deliberately broad analytic sky/ground illumination, not scene reflection.
float3 cinemaBareMetal(float3 f0,float3 n,float3 v,float3 l,float roughness,
    float3 sunTint,float day,float night,float wet,float shadow) {
    float3 h=normalize(v+l+1.e-6f);
    float nl=saturate(dot(n,l)), nv=max(.04f,saturate(dot(n,v)));
    float nh=saturate(dot(n,h)), vh=saturate(dot(v,h));
    float a=max(.06f,roughness*roughness),a2=a*a;
    float denominator=nh*nh*(a2-1)+1;
    float distribution=a2/max(3.14159265f*denominator*denominator,1.e-5f);
    float k=(roughness+1)*(roughness+1)*.125f;
    float visibility=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    float3 fresnel=f0+(1-f0)*pow(1-vh,5);
    float3 reflected=reflect(-v,n);
    float sky=smoothstep(-.18f,.52f,reflected.y);
    float3 environment=lerp(float3(.065f,.062f,.055f),float3(.23f,.27f,.32f),sky);
    environment=lerp(environment,float3(.16f,.18f,.20f),wet*.65f);
    float3 envFresnel=f0+(1-f0)*pow(1-nv,5);
    return min(distribution*visibility*fresnel/max(4*nv*nl,.001f),12)*nl*
        sunTint*3.5f*day*shadow+environment*envFresnel*(.88f-roughness*.24f)*day+
        float3(.018f,.022f,.032f)*envFresnel*night;
}
float3 cinemaAmbient(float3 n,float day,float night,float wet) {
    float hemi=saturate(n.y*.5f+.5f);
    // Vertical facades see half the sky as well as ground bounce. Keeping
    // that indirect contribution readable preserves material colour on the
    // shaded side, without lifting undersides or changing the direct sun.
    const float skyAccess=smoothstep(.04f,.96f,hemi);
    float3 clear=lerp(float3(.064f,.061f,.053f),
        float3(.235f,.261f,.294f),skyAccess);
    clear+=float3(.024f,.024f,.021f)*saturate(1.0f-abs(n.y));
    // Wet overcast stays softer than clear daylight, but still preserves an
    // up/down gradient instead of becoming a directionless grey constant.
    float3 overcast=lerp(float3(.082f,.090f,.098f),
        float3(.145f,.162f,.182f),hemi);
    return lerp(clear*.80f,overcast,wet)*day+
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

// Indirect dielectric specular also exists on opaque walls and roofs. Roughness
// broadens the environment lobe; it does not erase all reflected sky energy.
float3 cinemaSurfaceEnvironment(float3 n,float3 v,float3 sun,float3 tint,
    float day,float wet,float roughness,float f0) {
    const float3 reflected=reflect(-v,n);
    float3 environment=cinemaGlazingEnvironment(reflected,sun,tint,day,wet);
    const float sky=saturate(n.y*.5f+.5f);
    const float3 broad=lerp(float3(.12f,.13f,.13f),float3(.23f,.27f,.32f),sky)*day+
        float3(.008f,.013f,.022f)*(1-day);
    environment=lerp(environment,broad,saturate(roughness*roughness));
    const float nv=saturate(abs(dot(n,v)));
    const float fresnel=f0+(1-f0)*pow(1-nv,5);
    return environment*fresnel*(1-.55f*roughness);
}

// Shared daytime response for architectural glazing. Rough panes retain a
// broader sky lobe at normal incidence; smooth panes gain energy toward the
// grazing angle. This returns radiance, not albedo or night emission.
float3 cinemaArchitecturalGlazing(float3 reflected,float3 sun,float3 tint,
    float day,float wet,float roughness,float faceView) {
    float3 environment=cinemaGlazingEnvironment(reflected,sun,tint,day,wet);
    float r=saturate(roughness);
    float3 broadSky=lerp(float3(.18f,.205f,.225f),float3(.16f,.18f,.20f),wet);
    environment=lerp(environment,broadSky*day+float3(.008f,.013f,.022f)*(1-day),
        smoothstep(.18f,.72f,r)*.38f);
    float grazing=pow(1-saturate(abs(faceView)),5);
    float response=lerp(.43f,.30f,smoothstep(.12f,.58f,r))+
        grazing*lerp(.53f,.36f,r);
    return environment*response;
}

float3 cinemaMeadow(float2 worldXZ, float dryness) {
    float broad=cinemaNoise(worldXZ/95.0f);
    float medium=cinemaNoise(worldXZ/19.0f+17.0f);
    // The caller derives dryness from landform and drainage. Broad noise is
    // only a low-contrast residual, not a second unrelated biome map.
    float3 grass=lerp(float3(.133f,.164f,.073f),
        float3(.163f,.174f,.074f),saturate(dryness));
    grass*=.94f+broad*.12f;
    float soil=smoothstep(.65f,.82f,medium)*saturate(dryness)*.18f;
    grass=lerp(grass,float3(.180f,.151f,.102f),soil);
    float footprint=max(length(ddx(worldXZ)),length(ddy(worldXZ)));
    float fine=cinemaNoise(worldXZ/.37f);
    return grass*(.97f+medium*.06f)*(1+(fine-.5f)*.12f*(1-smoothstep(.18f,1.2f,footprint)));
}
// Value and exact analytic derivatives of quintic gradient noise. One lattice
// evaluation replaces four finite-difference evaluations per wave band.
float3 waterGradientNoiseDerivative(float2 p) {
    float2 cell=floor(p), f=frac(p);
    float2 u=f*f*f*(f*(f*6.0f-15.0f)+10.0f);
    float4 angles=frac(sin(float4(dot(cell,float2(127.1f,311.7f)),
        dot(cell+float2(1,0),float2(127.1f,311.7f)),
        dot(cell+float2(0,1),float2(127.1f,311.7f)),
        dot(cell+1,float2(127.1f,311.7f))))*43758.5453f)*6.2831853f;
    float4 gx=cos(angles), gz=sin(angles);
    float4 v=gx*float4(f.x,f.x-1,f.x,f.x-1)+gz*float4(f.y,f.y,f.y-1,f.y-1);
    const float2 du=30.0f*f*f*(f-1.0f)*(f-1.0f);
    const float a=lerp(v.x,v.y,u.x), b=lerp(v.z,v.w,u.x);
    const float dx=lerp(lerp(gx.x,gx.y,u.x),lerp(gx.z,gx.w,u.x),u.y)+
        du.x*lerp(v.y-v.x,v.w-v.z,u.y);
    const float dz=lerp(lerp(gz.x,gz.y,u.x),lerp(gz.z,gz.w,u.x),u.y)+du.y*(b-a);
    return float3(lerp(a,b,u.y),dx,dz);
}
float waterGradientNoise(float2 p) { return waterGradientNoiseDerivative(p).x; }

float3 cinemaWaterNormal(float2 xz,float seconds,float waveDetail,uint quality,float openWater) {
    float2 slope=0;
    const float worldFootprint=max(length(ddx(xz)),length(ddy(xz)));
    // Broad swells remain resolved after capillary ripples fall below a pixel.
    // Without these bands distant water becomes a perfectly flat solar stripe.
    [unroll] for (int band=0;band<2;++band) {
        const float frequency=band==0 ? .013f : .037f;
        const float2 q=xz*frequency+float2(.009f,-.006f)*seconds+float(band)*17.3f;
        const float attenuation=1-smoothstep(.25f,.95f,worldFootprint*frequency);
        [branch] if (attenuation>.001f) {
            const float2 g=waterGradientNoiseDerivative(q).yz;
            slope+=g*(band==0 ? .025f : .014f)*attenuation*lerp(.30f,1.0f,openWater);
        }
    }
    // Independently advected and rotated bands, spanning ripples to broad
    // wind waves. There is no pair of fixed crossing sine waves / repeat grid.
    float2 q=xz*.52f+float2(.041f,-.067f)*seconds;
    float amplitude=.034f;
    float footprint=worldFootprint*.52f;
    const uint octaveCount=quality==0U?1U:quality==1U?2U:quality==2U?3U:4U;
    [loop] for(uint octave=0;octave<octaveCount;++octave) {
        float attenuation=1-smoothstep(.20f,.85f,footprint);
        // Once a band is subpixel all subsequent bands are smaller still.
        if (attenuation<=.001f) break;
        float2 g=waterGradientNoiseDerivative(q).yz;
        // Rotate gradients back from each octave's domain to world XZ.
        float a=float(octave)*.721f, c=cos(a), s=sin(a);
        slope+=float2(c*g.x+s*g.y,-s*g.x+c*g.y)*amplitude*attenuation;
        q=float2(.751f*q.x-.660f*q.y,.660f*q.x+.751f*q.y)*2.137f+
            float2(19.17f,-7.83f)+float2(-.031f,.019f)*seconds;
        amplitude*=.66f;
        footprint*=2.137f;
    }
    return normalize(float3(-slope.x*waveDetail,1,-slope.y*waveDetail));
}
// World-space cloud field shared by visible sky and reflected water. A small
// number of analytic samples gives Low a moving deck too, with no ray march.
float cloudCorner(int2 p) {
    uint h=asuint(p.x)*0x9e3779b9U ^ asuint(p.y)*0x85ebca6bU;
    h^=h>>16U; h*=0x7feb352dU; h^=h>>15U; h*=0x846ca68bU; h^=h>>16U;
    return float(h & 0x00ffffffU)/16777215.0f;
}
float cloudNoise(float2 p) {
    float2 i=floor(p), f=frac(p);
    f=f*f*f*(f*(f*6.0f-15.0f)+10.0f);
    int2 cell=int2(i);
    float4 n=float4(cloudCorner(cell),cloudCorner(cell+int2(1,0)),
        cloudCorner(cell+int2(0,1)),cloudCorner(cell+int2(1,1)));
    return lerp(lerp(n.x,n.y,f.x),lerp(n.z,n.w,f.x),f.y);
}
float3 cinemaCloudColor(float day,float twilight,float morning) {
    float3 color=lerp(float3(.040f,.052f,.083f),float3(.79f,.82f,.85f),day);
    return lerp(color,lerp(float3(.86f,.45f,.30f),float3(.67f,.48f,.43f),morning),
        twilight*.65f);
}
float4 cinemaCloudLayer(float3 ray,float3 eye,float3 sun,float seconds,
    float amount,float wet,uint quality) {
    const float altitude=1365.0f;
    const float visibility=smoothstep(-.015f,.095f,ray.y)*
        (1.0f-smoothstep(1100.0f,1500.0f,eye.y));
    if (visibility<=.001f || amount<=.001f) return 0.0f.xxxx;
    const float travel=max(0.0f,altitude-eye.y)/max(.035f,ray.y);
    const float2 p=(eye.xz+ray.xz*travel+float2(1.3f,.4f)*seconds)/860.0f;
    const float macro=cloudNoise(p*.22f+float2(21.3f,-8.7f));
    const float body=cloudNoise(p);
    float shape=body;
    if (quality>0U) {
        const float detail=cloudNoise(float2(p.x*.82f-p.y*.57f,p.x*.57f+p.y*.82f)*2.31f+13.4f);
        shape=body*.76f+detail*.24f;
    }
    const float cover=saturate(amount*.52f+wet*.35f);
    const float gate=smoothstep(lerp(.58f,.24f,cover),lerp(.77f,.43f,cover),macro);
    const float threshold=lerp(.62f,.35f,cover);
    const float mass=smoothstep(threshold-.08f,threshold+.17f,shape);
    const float coverage=saturate(gate*mass*amount*visibility*lerp(.88f,1.08f,wet));
    // One shifted sample supplies a lit rim and shaded body at High. Lower
    // tiers retain a broad lobe/base contrast using the same density field.
    float sunAccess=.60f+.30f*shape;
    if (quality>=2U) {
        const float towardSun=cloudNoise(p+sun.xz*.28f);
        sunAccess=saturate(.66f+(body-towardSun)*2.8f);
    }
    const float shade=lerp(.98f,.54f+.39f*sunAccess,mass)*lerp(1.0f,.84f,wet);
    return float4(coverage,shade,(1.0f-mass)*sunAccess,macro);
}

float3 cinemaWaterSky(float3 ray,float3 sun,float day,float night,float2 xz,
    float seconds,float wet,float cloudAmount,uint quality) {
    // Match the post-process sky's horizon and celestial bodies. This bounded
    // cloud estimate is stable for both resident and overview water meshes.
    const float twilight=smoothstep(.002f,.12f,day)*
        (1-smoothstep(.45f,.90f,day));
    // Solar azimuth is continuous over the visible day once the morning
    // branch of atan2 is unwrapped. This matches the post clock's 10.8-13.2h
    // morning blend without adding another per-water constant.
    float azimuth=atan2(sun.x,sun.z);
    azimuth-=azimuth>1.5f ? 6.2831853f : 0.0f;
    const float morning=1.0f-smoothstep(-2.761f,-2.133f,azimuth);
    float3 sky=atmosphere_sky_base(ray,sun,day,twilight,morning);
    const float4 cloud=cinemaCloudLayer(ray,float3(xz.x,0,xz.y),sun,seconds,
        cloudAmount,wet,min(quality,1U));
    sky=lerp(sky,cinemaCloudColor(day,twilight,morning)*cloud.y,cloud.x);
    sky+=atmosphere_celestial_radiance(ray,sun,day,night,cloud.x);
    return lerp(sky,lerp(float3(.025f,.040f,.061f),float3(.29f,.33f,.37f),day),wet*.45f);
}
// Shared physical-scale water shading across all LODs, raster only.
float3 cinemaWater(float2 xz, float3 view, float3 sun, float3 sunTint,
    float day,float night,float seconds,float depth,float waveDetail,
    float wet,float cloudAmount,uint quality,uint waterKind) {
    depth=depth<0 ? 4.0f : max(depth,0);
    const float openWater=waterKind==1U?1.0f:waterKind==3U?0.0f:.45f;
    float3 n=cinemaWaterNormal(xz,seconds,waveDetail*(1.0f+wet*.18f),quality,openWater);
    n=normalize(lerp(float3(0,1,0),n,smoothstep(.025f,1.2f,depth)));
    float nv=max(.025f,saturate(dot(n,view)));
    float fresnel=.0204f+.9796f*pow(1-nv,5);
    float3 reflectedDirection=reflect(-view,n);
    const float3 reflected=cinemaWaterSky(reflectedDirection,sun,day,night,xz,
        seconds,wet,cloudAmount,quality);
    const float deepBlend=1.0f-exp(-depth*.10f);
    float3 body=lerp(float3(.014f,.070f,.065f),float3(.009f,.035f,.064f),
        deepBlend*lerp(.28f,1.0f,openWater))*(.20f+day*.92f+night*.10f);
    const float footprint=max(length(ddx(xz)),length(ddy(xz)));
    float grain=0.0f;
    [branch] if (quality>0U && footprint<1.5f && depth<4.0f)
        grain=waterGradientNoise(xz*1.73f)*.06f+waterGradientNoise(xz*.17f)*.04f;
    // A submerged meadow/silt bed reads through the first metres of water.
    // The previous uniform tan bed looked like an opaque brown overlay.
    float3 bed=float3(.105f,.145f,.105f)*(1+grain)*(.16f+day*.80f+night*.06f);
    float3 transmission=exp(-depth*lerp(float3(.90f,.39f,.24f),
        float3(.72f,.25f,.14f),openWater));
    body=lerp(body,bed,transmission);
    const float suspendedLight=(1.0f-exp(-depth*1.1f))*exp(-depth*.48f);
    body+=float3(.004f,.035f,.028f)*suspendedLight*day;
    // The bottom remains readable in the first few metres, then gives way
    // continuously to the deeper green body. Small moving light filaments
    // appear only over the shallow bed and fade before their footprint aliases
    // at distant LODs; they do not change the physical shoreline geometry.
    const float shoal=1.0f-smoothstep(.35f,3.2f,depth);
    [branch] if (quality>0U && shoal>0.0f && footprint<1.8f && day>.02f) {
        const float2 causticUv=xz*.57f+float2(.017f,-.023f)*seconds;
        const float warp=waterGradientNoise(causticUv*.37f+17.0f)*.22f;
        const float filament=1.0f-smoothstep(.025f,.12f,
            abs(waterGradientNoise(causticUv+warp)-.035f));
        const float visibility=shoal*(1.0f-smoothstep(.40f,1.8f,footprint));
        body+=float3(.003f,.008f,.005f)*filament*visibility*day;
    }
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
    // Very restrained foam only where actual shallow water meets a bank.
    // It fades in metres and by footprint; it cannot paint a map-wide stripe.
    float shoreFoam=0.0f;
    [branch] if (quality>=2U && depth<.65f && footprint<.8f) {
        const float wash=waterGradientNoise(xz*.46f+float2(.027f,-.018f)*seconds);
        shoreFoam=(1.0f-smoothstep(.08f,.60f,depth))*smoothstep(.02f,.24f,wash)*
            (1.0f-smoothstep(.25f,.80f,footprint))*lerp(.025f,.080f,openWater);
    }
    return lerp(body,reflected,fresnel)+sunTint*solar*day*(1.0f-wet*.68f)+
        float3(.64f,.73f,.74f)*shoreFoam*(day+.05f*night);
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
