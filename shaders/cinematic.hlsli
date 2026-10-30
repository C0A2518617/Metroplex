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
    const float skyAccess=smoothstep(.03f,.95f,hemi);
    float3 clear=lerp(float3(.082f,.076f,.064f),
        float3(.265f,.305f,.365f),skyAccess);
    clear+=float3(.036f,.035f,.030f)*saturate(1.0f-abs(n.y));
    // Wet overcast stays softer than clear daylight, but still preserves an
    // up/down gradient instead of becoming a directionless grey constant.
    float3 overcast=lerp(float3(.095f,.105f,.116f),
        float3(.168f,.188f,.212f),hemi);
    return lerp(clear*.86f,overcast,wet)*day+
        float3(.072f,.086f,.112f)*night;
}

// Stable analytic environment for opaque glass. This is sky illumination,
// not a claim of nearby-building reflection or ray tracing. It remains
// available when screen-space reflection rays leave the screen.
float3 cinemaGlazingEnvironment(float3 reflected,float3 sun,float3 tint,float day,float wet) {
    float sky=smoothstep(-.10f,.58f,reflected.y);
    float3 environment=lerp(float3(.31f,.33f,.32f),float3(.115f,.225f,.365f),sky);
    float cloud=cinemaNoise(reflected.xz*3.7f+reflected.y*float2(2.1f,-1.6f));
    cloud=smoothstep(.38f,.70f,cloud)*smoothstep(-.06f,.28f,reflected.y);
    environment=lerp(environment,float3(.68f,.70f,.72f)+tint*.08f,cloud*.82f);
    environment=lerp(environment,float3(.28f,.30f,.32f),wet*.65f);
    const float sunAlign=saturate(dot(reflected,sun));
    environment+=tint*(pow(sunAlign,140.0f)*.72f+pow(sunAlign,22.0f)*.18f);
    return environment*day+float3(.010f,.016f,.028f)*(1-day);
}

// Indirect dielectric specular also exists on opaque walls and roofs. Roughness
// broadens the environment lobe; it does not erase all reflected sky energy.
float3 cinemaSurfaceEnvironment(float3 n,float3 v,float3 sun,float3 tint,
    float day,float wet,float roughness,float f0) {
    const float3 reflected=reflect(-v,n);
    float3 environment=cinemaGlazingEnvironment(reflected,sun,tint,day,wet);
    const float sky=saturate(n.y*.5f+.5f);
    const float3 broad=lerp(float3(.13f,.14f,.14f),float3(.26f,.31f,.38f),sky)*day+
        float3(.010f,.016f,.028f)*(1-day);
    environment=lerp(environment,broad,saturate(roughness*roughness*.88f));
    const float nv=saturate(abs(dot(n,v)));
    const float fresnel=f0+(1-f0)*pow(1-nv,5);
    return environment*fresnel*(1-.48f*roughness);
}

// Shared daytime response for architectural glazing. Rough panes retain a
// broader sky lobe at normal incidence; smooth panes gain energy toward the
// grazing angle. This returns radiance, not albedo or night emission.
float3 cinemaArchitecturalGlazing(float3 reflected,float3 sun,float3 tint,
    float day,float wet,float roughness,float faceView) {
    float3 environment=cinemaGlazingEnvironment(reflected,sun,tint,day,wet);
    float r=saturate(roughness);
    float3 broadSky=lerp(float3(.20f,.235f,.275f),float3(.16f,.18f,.20f),wet);
    environment=lerp(environment,broadSky*day+float3(.010f,.016f,.028f)*(1-day),
        smoothstep(.18f,.72f,r)*.34f);
    float grazing=pow(1-saturate(abs(faceView)),5);
    float response=lerp(.48f,.33f,smoothstep(.12f,.58f,r))+
        grazing*lerp(.58f,.40f,r);
    return environment*response;
}

float3 cinemaMeadow(float2 worldXZ, float dryness) {
    float broad=cinemaNoise(worldXZ/95.0f);
    float medium=cinemaNoise(worldXZ/19.0f+17.0f);
    float3 lushGrass=float3(.112f,.158f,.064f);
    float3 warmGrass=float3(.168f,.178f,.072f);
    // The caller derives dryness from landform and drainage. Broad noise is
    // only a low-contrast residual, not a second unrelated biome map.
    float3 grass=lerp(lushGrass,warmGrass,saturate(dryness*.85f+broad*.22f));
    grass*=.90f+broad*.20f;
    // Subtle golden-green sunlit meadow patches and deeper cool emerald hollows
    float patch=cinemaNoise(worldXZ/38.0f-9.3f);
    grass=lerp(grass*float3(.90f,.98f,.94f),grass*float3(1.12f,1.06f,.82f),smoothstep(.28f,.74f,patch));
    float soil=smoothstep(.62f,.81f,medium)*saturate(dryness+.12f)*.22f;
    grass=lerp(grass,float3(.175f,.144f,.096f),soil);
    float footprint=max(length(ddx(worldXZ)),length(ddy(worldXZ)));
    float fine=cinemaNoise(worldXZ/.37f);
    return grass*(.94f+medium*.11f)*(1+(fine-.5f)*.16f*(1-smoothstep(.18f,1.4f,footprint)));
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
    // Continuous metric bands; every quality tier keeps swell and wind waves.
    // Filter gradient noise before its shortest features cross a pixel.
    const uint octaveCount=quality==0U?4U:quality==1U?5U:quality==2U?6U:7U;
    // The first, broad octave also controls the energy of smaller wind waves.
    // Reuse its value so patchiness costs no additional noise evaluations.
    float frequency=.0045f, amplitude=.012f, windPatch=1.0f;
    [loop] for(uint octave=0;octave<octaveCount;++octave) {
        const float attenuation=1-smoothstep(.10f,.34f,worldFootprint*frequency);
        if (attenuation<=.001f) break;
        const float angle=float(octave)*.721f;
        const float c=cos(angle), sn=sin(angle);
        const float2 rotated=float2(c*xz.x-sn*xz.y,sn*xz.x+c*xz.y);
        const float2 q=rotated*frequency+float2(.009f,-.006f)*seconds*
            pow(1.18f,float(octave))+float(octave)*17.3f;
        const float3 noiseSample=waterGradientNoiseDerivative(q);
        if(octave==0U)
            windPatch=lerp(1.0f,lerp(.45f,1.50f,smoothstep(-.18f,.18f,noiseSample.x)),attenuation);
        const float patchWeight=octave==0U ? 1.0f : windPatch;
        slope+=float2(c*noiseSample.y+sn*noiseSample.z,-sn*noiseSample.y+c*noiseSample.z)*
            amplitude*attenuation*patchWeight*lerp(.30f,1.0f,openWater);
        if(octave==0U) { frequency=.018f; amplitude=.025f; }
        else { frequency*=2.05f; amplitude*=.72f; }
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

float cloudNoise3(float3 p) {
    float y=floor(p.y), f=frac(p.y);
    f=f*f*(3.0f-2.0f*f);
    return lerp(cloudNoise(p.xz+float2(37.1f,19.7f)*y),
        cloudNoise(p.xz+float2(37.1f,19.7f)*(y+1.0f)),f);
}
float cumulusDensity(float3 p,float2 wind,float amount,float wet,float distanceToEye,float filterWidth=0.0f) {
    const float cellSize=7200.0f;
    float2 field=p.xz+wind;
    int2 cell=int2(floor(field/cellSize));
    float seed=cloudCorner(cell+int2(37,91));
    float gate=smoothstep(seed-.07f,seed+.07f,min(.88f,amount*.65f+wet*.22f));
    if(gate<.001f || p.y<1100.0f || p.y>4400.0f) return 0.0f;
    float2 local=field-(float2(cell)+.5f)*cellSize;
    float2 offset=float2(cloudCorner(cell+13),cloudCorner(cell-29))-.5f;
    local-=offset*650.0f;
    float height=1050.0f+seed*950.0f;
    float3 q=float3(local.x,p.y-1500.0f,local.y);
    float envelope=1.0f-length(q/float3(1950.0f,height,1600.0f));
    float3 tower=q-float3(offset.x*1100.0f,650.0f+seed*550.0f,offset.y*900.0f);
    envelope=max(envelope,1.0f-length(tower/float3(1250.0f,height*.72f,1100.0f)));
    if(envelope<-.48f) return 0.0f;
    // Kilometre bodies, 500 m billows and 150 m wisps coexist. Noise modifies
    // density and silhouettes, not just the colour of an opaque sphere shell.
    // Avoid evaluating octaves that have converged fully to their mean.
    // The visible sky passes zero and retains the original density field.
    float billow=.5f, erosion=.5f;
    [branch] if(filterWidth<700.0f)
        billow=lerp(cloudNoise3(float3(field.x,p.y,field.y)/530.0f),
            .5f,smoothstep(100,700,filterWidth));
    [branch] if(filterWidth<200.0f)
        erosion=lerp(cloudNoise3(float3(field.x,p.y,field.y)/165.0f+19.3f),
            .5f,smoothstep(30,200,filterWidth));
    float detailFade=1.0f-smoothstep(9000.0f,30000.0f,distanceToEye);
    // Stretch existing billow values to separate lobes without expanding the
    // conservative envelope or evaluating another octave. Erosion gives the
    // small-scale wisps more separation from the denser cloud body.
    billow=smoothstep(.10f,.90f,billow);
    float density=saturate((envelope+(billow-.5f)*.95f-
        (1.0f-erosion)*.32f*detailFade)*3.1f);
    // A soft condensation band keeps a common base without a polygon cut face.
    density*=smoothstep(1100.0f,1360.0f,p.y)*
        (1.0f-smoothstep(3950.0f,4400.0f,p.y));
    return density*gate;
}

// Approximate direct-sun visibility through the same drifting cloud field.
// One coarse cloud-column sample skips both fine noise octaves; callers can
// multiply direct light by the result while keeping ambient illumination.
float cinemaCloudShadow(float3 worldPosition,float3 sun,float seconds,float amount,float wet) {
    if(amount<=.001f || sun.y<=.06f || worldPosition.y>=4200.0f) return 1.0f;
    const float sampleHeight=max(2300.0f,worldPosition.y+150.0f);
    const float distanceToCloud=(sampleHeight-worldPosition.y)/max(.06f,sun.y);
    const float3 samplePosition=worldPosition+sun*distanceToCloud;
    const float density=cumulusDensity(samplePosition,float2(1.3f,.4f)*seconds,
        amount,wet,distanceToCloud,700.0f);
    const float solarFade=smoothstep(.06f,.18f,sun.y);
    return lerp(1.0f,exp(-density*1.20f),solarFade);
}

// A continuous world-space density field: cell bounds only partition empty
// space. The ray never drops a cloud because a projected candidate cell changed.
// Conservative empty-space distance for the two noisy density envelopes. The
// 1.48 expansion contains the maximum billow displacement, so skipped intervals
// cannot contain wisps. Cell-edge clamping also covers neighbouring clusters.
float cumulusEmptyDistance(float3 p,float2 wind,float amount,float wet) {
    const float cellSize=7200.0f;
    float2 field=p.xz+wind;
    int2 cell=int2(floor(field/cellSize));
    float2 local=field-(float2(cell)+.5f)*cellSize;
    float boundary=min(3600.0f-abs(local.x),3600.0f-abs(local.y));
    float seed=cloudCorner(cell+int2(37,91));
    float gate=smoothstep(seed-.07f,seed+.07f,min(.88f,amount*.65f+wet*.22f));
    if(gate<.001f) return max(0.0f,boundary);
    float2 offset=float2(cloudCorner(cell+13),cloudCorner(cell-29))-.5f;
    local-=offset*650.0f;
    float height=1050.0f+seed*950.0f;
    float3 q=float3(local.x,p.y-1500.0f,local.y);
    float d=(length(q/float3(1950.0f,height,1600.0f))-1.48f)*min(height,1600.0f);
    float3 tower=q-float3(offset.x*1100.0f,650.0f+seed*550.0f,offset.y*900.0f);
    d=min(d,(length(tower/float3(1250.0f,height*.72f,1100.0f))-1.48f)*
        min(height*.72f,1100.0f));
    return max(0.0f,min(d,boundary));
}

float3 cinemaWaterSky(float3 ray,float3 sun,float day,float night,float2 xz,
    float seconds,float wet,float cloudAmount,uint quality,float3 cloudRay,float3 eye,float blur,float importance) {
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
    const float4 cloud=cinemaCloudLayer(cloudRay,eye,sun,seconds,
        cloudAmount,wet,min(quality,1U));
    const float bank=smoothstep(.012f,.045f,cloudRay.y)*
        (1-smoothstep(.075f,.20f,cloudRay.y));
    float coverage=cloud.x*lerp(.035f,.11f,bank)*(1-blur*.65f);
    sky=lerp(sky,cinemaCloudColor(day,twilight,morning)*cloud.y,coverage);
    // Integrate the shared volume with bounded physical steps and a low-cost
    // lighting approximation. Empty-space skips keep horizon rays bounded.
    if(cloudRay.y>max(.012f,(1100.0f-eye.y)/40000.0f) &&
        eye.y<4400 && cloudAmount>.001f && importance>.001f) {
        const float begin=max(0.0f,(1100-eye.y)/cloudRay.y);
        const float end=min(40000.0f,(4400-eye.y)/cloudRay.y);
        const float detailStep=300.0f;
        float travel=begin;
        const float2 wind=float2(1.3f,.4f)*seconds;
        const float3 litColor=cinemaCloudColor(day,twilight,morning);
        float transmittance=1.0f;
        float3 scattering=0.0f;
        [loop] for(uint sampleIndex=0;sampleIndex<32U;++sampleIndex) {
            if(travel>=end) break;
            const float emptyDistance=cumulusEmptyDistance(eye+cloudRay*travel,
                wind,cloudAmount,wet);
            if(emptyDistance>detailStep) {
                // Keep empty skips on the same integration lattice. Without
                // this, small changes in ray direction shift every subsequent
                // density sample and produce coherent reflected contours.
                const float skipSteps=max(1.0f,floor(min(3000.0f,
                    emptyDistance*.9f)/detailStep));
                travel+=skipSteps*detailStep;
                continue;
            }
            const float stepLength=min(detailStep,end-travel);
            const float sampleTravel=travel+stepLength*.5f;
            travel+=stepLength;
            const float3 p=eye+cloudRay*sampleTravel;
            // Filter unresolved erosion and widen the footprint with water
            // roughness, while retaining some kilometre-scale billow detail.
            const float filterWidth=clamp(250.0f+blur*280.0f,250.0f,650.0f);
            float density=cumulusDensity(p,wind,cloudAmount,wet,sampleTravel,filterWidth);
            if(density<.002f) continue;
            const float altitude=saturate((p.y-1100.0f)/2600.0f);
            // Approximate the sunward optical path from the local density and
            // remaining column height; avoid two more field probes per sample.
            const float shadow=density*lerp(2.1f,.55f,altitude)*
                lerp(1.4f,1.0f,saturate(sun.y));
            const float sunAccess=exp(-shadow);
            const float light=saturate(sunAccess*.90f+altitude*.13f);
            float3 tint=lerp(litColor*float3(.36f,.46f,.62f),
                litColor*float3(1.15f,1.10f,1.02f),light);
            tint+=litColor*pow(saturate(dot(cloudRay,sun)),6.0f)*sunAccess*.16f;
            const float haze=1.0f-exp(-sampleTravel*.000025f);
            tint=lerp(tint,sky,haze*.72f);
            density*=1.0f-smoothstep(28000.0f,40000.0f,sampleTravel);
            const float alpha=1.0f-exp(-density*stepLength*.0048f);
            scattering+=tint*alpha*transmittance;
            transmittance*=1.0f-alpha;
            if(transmittance<.025f) break;
        }
        sky=lerp(sky,sky*transmittance+scattering,importance);
        coverage=saturate(coverage+(1.0f-transmittance)*(1.0f-coverage)*importance);
    }
    sky+=atmosphere_celestial_radiance(ray,sun,day,night,coverage);
    return lerp(sky,lerp(float3(.025f,.040f,.061f),float3(.29f,.33f,.37f),day),wet*.45f);
}
// Project a world direction at infinity into the current perspective sky.
// The border fade makes the cached and analytic paths meet continuously.
float3 cinemaWaterSkyCacheProjection(float3 reflectedRay,float4 row0,float4 row1,
    float4 row3,float enabled) {
    const float w=dot(row3.xyz,reflectedRay);
    if(enabled<=0.0f || w<=.001f) return 0.0f.xxx;
    const float2 uv=float2(.5f+.5f*dot(row0.xyz,reflectedRay)/w,
        .5f-.5f*dot(row1.xyz,reflectedRay)/w);
    if(any(uv<=0.0f)||any(uv>=1.0f)) return float3(uv,0.0f);
    const float border=min(min(uv.x,1.0f-uv.x),min(uv.y,1.0f-uv.y));
    return float3(uv,smoothstep(.01f,.05f,border)*saturate(enabled));
}
// Shared physical-scale water shading across all LODs, raster only.
float4 cinemaWaterAndCache(float2 xz, float3 view, float3 sun, float3 sunTint,
    float day,float night,float seconds,float depth,float waveDetail,
    float wet,float cloudAmount,uint quality,uint waterKind,float3 eye,float3 sceneBed,float sceneWeight,
    float cachedSkyWeight=0.0f) {
    depth=depth<0 ? 4.0f : max(depth,0);
    const float openWater=waterKind==1U?1.0f:waterKind==3U?0.0f:.45f;
    float3 n=cinemaWaterNormal(xz,seconds,waveDetail*(1.0f+wet*.18f),quality,openWater);
    n=normalize(lerp(float3(0,1,0),n,smoothstep(.025f,1.2f,depth)));
    const float footprint=max(length(ddx(xz)),length(ddy(xz)));
    const float variance=dot(ddx(n),ddx(n))+dot(ddy(n),ddy(n));
    // Distant pixels cover many metres of water. Converge their specular
    // normal to the footprint mean instead of magnifying a single slope into
    // full-width bright/dark Fresnel bands. Near resolved waves are unchanged.
    const float normalResolution=1.0f-smoothstep(2.0f,25.0f,footprint);
    const float3 reflectionNormal=normalize(lerp(float3(0,1,0),n,
        normalResolution*(1.0f-saturate(cachedSkyWeight))));
    float nv=max(.025f,saturate(dot(n,view)));
    const float reflectionNv=max(.025f,saturate(dot(reflectionNormal,view)));
    float fresnel=.0204f+.9796f*pow(1-reflectionNv,5);
    const float flatNv=max(.025f,saturate(view.y));
    const float flatFresnel=.0204f+.9796f*pow(1-flatNv,5);
    const float blur=saturate(variance*18+smoothstep(2.0f,80.0f,footprint)*.65f);
    float3 reflectedDirection=reflect(-view,reflectionNormal);
    // Keep the cloud volume on the flat mirror ray. Wave-driven offsets of
    // the sampled volume produce coherent contour ribbons over distant water;
    // the normal still controls Fresnel response and the solar reflection.
    const float3 cloudRay=reflect(-view,float3(0,1,0));
    const float3 reflected=cinemaWaterSky(reflectedDirection,sun,day,night,xz,
        seconds,wet,cloudAmount,quality,cloudRay,eye,blur,
        cachedSkyWeight>=.999f ? 0.0f : smoothstep(.035f,.09f,flatFresnel));
    const float deepBlend=1.0f-exp(-depth*.10f);
    float3 body=lerp(float3(.014f,.070f,.065f),float3(.009f,.035f,.064f),
        deepBlend*lerp(.28f,1.0f,openWater))*(.20f+day*.92f+night*.10f);
    float grain=0.0f;
    [branch] if (quality>0U && footprint<1.5f && depth<4.0f)
        grain=waterGradientNoise(xz*1.73f)*.06f+waterGradientNoise(xz*.17f)*.04f;
    // A submerged meadow/silt bed reads through the first metres of water.
    // The previous uniform tan bed looked like an opaque brown overlay.
    float3 bed=float3(.105f,.145f,.105f)*(1+grain)*(.16f+day*.80f+night*.06f);
    bed=lerp(bed,sceneBed,saturate(sceneWeight));
    const float opticalPath=depth/max(.20f,abs(view.y));
    float3 transmission=exp(-opticalPath*lerp(float3(.90f,.48f,.36f),
        float3(.72f,.35f,.26f),openWater));
    body=lerp(body,bed,transmission);
    const float suspendedLight=(1.0f-exp(-depth*1.1f))*exp(-depth*.48f);
    body+=float3(.004f,.009f,.008f)*suspendedLight*day;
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
    const float edge=smoothstep(0.0f,.25f,depth);
    const float riverResolution=waterKind==3U ?
        lerp(1.0f,saturate(depth*4/max(footprint,.001f)),smoothstep(2,20,footprint)) : 1.0f;
    float3 water=lerp(body,reflected*(1.0f-saturate(cachedSkyWeight)),
        fresnel*edge*riverResolution)+
        sunTint*solar*day*(1-wet*.68f)*edge*riverResolution+
        float3(.64f,.73f,.74f)*shoreFoam*(day+.05f*night);
    return float4(lerp(lerp(bed,sceneBed,sceneWeight),water,edge),
        fresnel*edge*edge*riverResolution*saturate(cachedSkyWeight));
}
float3 cinemaWater(float2 xz,float3 view,float3 sun,float3 sunTint,
    float day,float night,float seconds,float depth,float waveDetail,
    float wet,float cloudAmount,uint quality,uint waterKind,float3 eye,float3 sceneBed,
    float sceneWeight,float cachedSkyWeight=0.0f) {
    return cinemaWaterAndCache(xz,view,sun,sunTint,day,night,seconds,depth,waveDetail,
        wet,cloudAmount,quality,waterKind,eye,sceneBed,sceneWeight,cachedSkyWeight).rgb;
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
