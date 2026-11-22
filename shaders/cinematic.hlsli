#include "terrain_review_options.hlsli"
// Raster-only helpers. World-space distances are metres.
#include "atmosphere.h"

// Water tuning, in world metres and seconds. Wind direction is a unit XZ vector.
static const float2 WATER_WIND_DIRECTION = float2(.8137f, .5812f);
static const float WATER_GRAVITY = 9.81f;
static const float4 WATER_WAVELENGTHS_A = float4(125.0f, 72.0f, 23.0f, 11.0f);
static const float4 WATER_WAVELENGTHS_B = float4(5.2f, 2.4f, 1.1f, .45f);
static const float4 WATER_AMPLITUDES_A = float4(1.10f, .55f, .34f, .17f);
static const float4 WATER_AMPLITUDES_B = float4(.075f, .032f, .014f, .005f);
static const float WATER_STEEPNESS = .95f;
static const float WATER_WIND_SPEED = 1.0f; // phase-speed multiplier
static const float WATER_FOAM_COMPRESSION = .92f;
static const float WATER_FOAM_STRENGTH = .80f;
static const float3 WATER_OCEAN_ABSORPTION = float3(.45f, .085f, .02f);
static const float WATER_BREAKER_SPACING = 1.35f; // depth metres between bands
static const float WATER_BREAKER_SPEED = .24f;
// Terrain's packed shore value is a water-membership proxy, not bathymetry.
static const float WATER_TERRAIN_DEPTH_MAX = 9.0f; // equals the unknown-depth default below, so the sea has no seam at the resident pages
static const float WATER_TERRAIN_DEPTH_EDGE = .55f;
static const float WATER_TERRAIN_DEPTH_FULL = 1.0f;
static const float WATER_BREAKER_DEPTH_LIMIT = 4.5f;
static const float WATER_BREAKER_STRENGTH = .65f;
static const float WATER_DISTANT_SWELL_LENGTH = 320.0f;
static const float WATER_DISTANT_SWELL_STRENGTH = .13f;
static const float WATER_DISTANT_STREAK_LENGTH = 180.0f;
static const float WATER_DISTANT_STREAK_STRENGTH = .055f;
static const float WATER_SUN_PATH_STRENGTH = .13f;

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
// Normal mips preserve their mean vector length in alpha. Add a bounded
// estimate of the lost slope variance in GGX alpha-squared space.
float cinemaFilteredRoughness(float roughness,float meanNormalLength,float strength) {
    const float unresolved=clamp((1.0f-meanNormalLength)/max(meanNormalLength,.35f),0.0f,.25f);
    const float alpha=roughness*roughness;
    return sqrt(sqrt(min(1.0f,alpha*alpha+unresolved*strength*strength)));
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
// Specular-only GGX for the standard (non-cinematic) presets. Their diffuse
// is albedo*E without 1/pi, so the lobe is scaled by pi to share that
// irradiance unit. Bounded at 1 because those paths are display-range.
float cinemaSpecularLobe(float3 n,float3 v,float3 l,float roughness,float f0) {
    float3 h=normalize(v+l+1.e-6f);
    float nl=saturate(dot(n,l)), nv=max(.04f,saturate(dot(n,v)));
    float nh=saturate(dot(n,h)), vh=saturate(dot(v,h));
    float a=max(.06f,roughness*roughness), a2=a*a;
    float denom=nh*nh*(a2-1.0f)+1.0f;
    float distribution=a2/max(3.14159265f*denom*denom,1.e-5f);
    float k=(roughness+1.0f)*(roughness+1.0f)*.125f;
    float visibility=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
    float fresnel=f0+(1-f0)*pow(1-vh,5);
    return min(distribution*visibility*fresnel/max(4*nv*nl,.001f)*nl*3.14159265f,1.0f);
}
// Opaque HDR alpha: ordinary surfaces are 1, glass guides stay below 1.75,
// wet pavement uses 1.75–1.95, and water starts at 2.
static const float wetRoadAlphaBase=1.75f;
static const float wetRoadAlphaRange=.20f;
float wetRoadReflectionGuide(float wetness) {
    return wetRoadAlphaBase-1.0f+wetRoadAlphaRange*saturate(wetness);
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
        float3(.190f,.225f,.305f)*night;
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

// Analytic Gerstner surface. The horizontal Jacobian also drives whitecaps.
// Each band is filtered by its projected wavelength before evaluating its phase.
void waterGerstner(float2 xz, float seconds, float detail, uint quality,
    float openWater, float footprint, out float3 normal, out float height,
    out float jacobian, out float wakeJacobian, out float2 displacement) {
    float2 gradient=0.0f.xx;
    float jxx=1.0f, jzz=1.0f, jxz=0.0f;
    float wxx=1.0f, wzz=1.0f, wxz=0.0f;
    height=0.0f; displacement=0.0f.xx;
    const uint count=quality==0U ? 2U : quality==1U ? 4U : quality==2U ? 6U : 8U;
    [loop] for (uint i=0U; i<count; ++i) {
        const float wavelength=i<4U ? WATER_WAVELENGTHS_A[i] : WATER_WAVELENGTHS_B[i%4U];
        const float amplitude=i<4U ? WATER_AMPLITUDES_A[i] : WATER_AMPLITUDES_B[i%4U];
        const float spread=sin(float(i)*2.39996f+.43f)*(.18f+.055f*float(i));
        const float cs=cos(spread), sn=sin(spread);
        const float2 direction=float2(cs*WATER_WIND_DIRECTION.x-sn*WATER_WIND_DIRECTION.y,
            sn*WATER_WIND_DIRECTION.x+cs*WATER_WIND_DIRECTION.y);
        // Inland water has no ocean swell; keep low quality's two wind bands.
        const bool swell=i<2U;
        const float inlandWavelength=i==0U ? 18.0f : i==1U ? 7.0f : min(wavelength,5.0f);
        const float inlandAmplitude=i==0U ? .09f : i==1U ? .035f : min(amplitude,.025f);
        const float lambda=lerp(inlandWavelength,wavelength,openWater);
        const float amp=lerp(inlandAmplitude,amplitude,openWater)*(swell ? 1.0f : lerp(.32f,1.0f,openWater));
        const float k=6.2831853f/lambda;
        const float fade=1.0f-smoothstep(.12f,.35f,footprint/lambda);
        const float phase=k*dot(direction,xz)-sqrt(WATER_GRAVITY*k)*seconds*WATER_WIND_SPEED+float(i)*1.71f;
        float sp, cp; sincos(phase,sp,cp);
        const float a=amp*fade*max(0.0f,detail);
        // Modest steepness prevents a globally folded surface.
        const float qa=WATER_STEEPNESS*a;
        height+=a*sp;
        displacement+=qa*direction*cp;
        gradient+=a*k*direction*cp;
        const float compression=qa*k*sp;
        jxx-=compression*direction.x*direction.x;
        jzz-=compression*direction.y*direction.y;
        jxz-=compression*direction.x*direction.y;
        const float wakeCompression=qa*k*sin(phase+sqrt(WATER_GRAVITY*k)*.65f*WATER_WIND_SPEED);
        wxx-=wakeCompression*direction.x*direction.x;
        wzz-=wakeCompression*direction.y*direction.y;
        wxz-=wakeCompression*direction.x*direction.y;
    }
    jacobian=jxx*jzz-jxz*jxz;
    wakeJacobian=wxx*wzz-wxz*wxz;
    // Cross product of the displaced surface tangents, with the same Jacobian.
    normal=normalize(float3(-(gradient.x*jzz-gradient.y*jxz),
        max(.08f,jacobian),-(gradient.y*jxx-gradient.x*jxz)));
}
float3 cinemaWaterNormal(float2 xz,float seconds,float waveDetail,uint quality,float openWater) {
    const float footprint=max(length(ddx(xz)),length(ddy(xz)));
    float3 n; float h, j, wakeJ; float2 displacement;
    waterGerstner(xz,seconds,waveDetail,quality,openWater,footprint,n,h,j,wakeJ,displacement);
    return n;
}

// Rain rings: each jittered cell spawns a drop that expands as a damped ring.
// The slope of a Gaussian-windowed wave is returned, so the rings bend both
// the refracted bed and the reflection. Fades out before a ring is narrower
// than a pixel, and costs nothing in dry weather.
float4 rainRippleHash(float2 cell) {
    uint2 c=asuint(int2(cell));
    uint h=c.x*0x9e3779b9U ^ c.y*0x85ebca6bU;
    h^=h>>16U; h*=0x7feb352dU; h^=h>>15U; h*=0x846ca68bU; h^=h>>16U;
    uint h2=h*0x2c1b3c6dU+0x297a2d39U; h2^=h2>>15U; h2*=0x846ca68bU; h2^=h2>>16U;
    return float4(float(h&0xffffU),float(h>>16U),float(h2&0xffffU),float(h2>>16U))/65535.0f;
}
float2 cinemaRainRippleSlope(float2 xz,float seconds,float wetness) {
    if (wetness<=.01f) return 0.0f.xx;
    const float footprint=max(length(ddx(xz)),length(ddy(xz)));
    const float fade=(1.0f-smoothstep(.05f,.22f,footprint))*wetness;
    if (fade<=.001f) return 0.0f.xx;
    float2 slope=0.0f.xx;
    [unroll] for (uint layer=0U;layer<2U;++layer) {
        const float cellSize=layer==0U?1.9f:3.1f;
        const float2 p=xz/cellSize+float(layer)*17.3f;
        const float2 baseCell=floor(p);
        [unroll] for (int dz=-1;dz<=1;++dz) [unroll] for (int dx=-1;dx<=1;++dx) {
            const float2 cell=baseCell+float2(dx,dz);
            const float4 r=rainRippleHash(cell+float(layer)*131.0f);
            const float period=1.15f+r.z*.95f;
            const float age=frac(seconds/period+r.w)*period;
            const float2 offset=(p-(cell+r.xy))*cellSize;
            const float distanceFromDrop=length(offset);
            const float ring=distanceFromDrop-age*.85f;
            const float window=exp(-ring*ring/(2.0f*.075f*.075f));
            const float wave=cos(ring*34.0f)*window*34.0f-sin(ring*34.0f)*window*ring/(.075f*.075f);
            const float life=smoothstep(0.0f,.06f,age)*exp(-age*2.4f);
            slope+=(offset/max(distanceFromDrop,.001f))*wave*life*.045f;
        }
    }
    return slope*fade;
}
#include "cloud_field.hlsli"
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
static const float3 SKY_CLOUD_DUSK = float3(.66f,.255f,.22f);
static const float3 SKY_CLOUD_DAWN = float3(.72f,.43f,.34f);
float3 cinemaCloudColor(float day,float twilight,float morning) {
    float3 color=lerp(float3(.040f,.052f,.083f),float3(.79f,.82f,.85f),day);
    return lerp(color,lerp(SKY_CLOUD_DUSK,SKY_CLOUD_DAWN,morning),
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
// Cumulus density on the shared cloud field: the column density sets where
// cells grow and how tall they are; billows and erosion shape the edges.
// Cell height fraction for a column; also used as a cheap light-depth proxy.
float cumulusHeightFraction(float y,float c,CloudRegime r) {
    const float top=1150.0f+260.0f+c*lerp(r.depth,520.0f,r.stratus*.7f);
    return (y-1150.0f)/max(1.0f,top-1150.0f);
}
float cumulusDensityC(float3 p,float c,float seconds,CloudRegime r,float distanceToEye,float filterWidth=0.0f) {
    if(c<.01f || p.y<1100.0f || p.y>4400.0f) return 0.0f;
    const float h=cumulusHeightFraction(p.y,c,r);
    if(h<0.0f || h>1.2f) return 0.0f;
    // Flat condensation base, rounded cauliflower top.
    const float profile=saturate(h*7.0f)*saturate((1.0f-h)*2.3f+.12f);
    const float2 field=p.xz+cloudWind(seconds);
    // Kilometre bodies, 500 m billows and 150 m wisps coexist. Reflected
    // cones integrate unresolved billows/erosion to their mean.
    // Filtered (reflection) cones skip octaves they would average to .5.
    float billow=filterWidth>=700.0f ? .5f : cloudNoise3(float3(field.x,p.y,field.y)/530.0f);
    float erosion=filterWidth>=200.0f ? .5f : cloudNoise3(float3(field.x,p.y,field.y)/165.0f+19.3f);
    billow=lerp(billow,.5f,smoothstep(100,700,filterWidth));
    erosion=lerp(erosion,.5f,smoothstep(30,200,filterWidth));
    const float detailFade=1.0f-smoothstep(9000.0f,30000.0f,distanceToEye);
    return saturate((c*profile*1.3f-.16f+(billow-.5f)*.80f-
        (1.0f-erosion)*.24f*detailFade)*3.0f);
}
float cumulusDensityR(float3 p,float seconds,CloudRegime r,float distanceToEye,float filterWidth=0.0f) {
    if(p.y<1100.0f || p.y>4400.0f) return 0.0f;
    return cumulusDensityC(p,cloudColumn(p.xz,seconds,r),seconds,r,distanceToEye,filterWidth);
}
float cumulusDensity(float3 p,float2 wind,float amount,float wet,float distanceToEye,float filterWidth=0.0f) {
    const float seconds=wind.x/1.3f;
    return cumulusDensityR(p,seconds,cloudRegime(amount,wet,seconds),distanceToEye,filterWidth);
}

// Direct-sun visibility from the same weather field as the visible sky.
float cinemaCloudShadow(float3 worldPosition,float3 sun,float seconds,float amount,float wet) {
    if(sun.y<=.02f || worldPosition.y>=4400.0f) return 1.0f;
    const CloudRegime regime=cloudRegime(amount,wet,seconds);
    const float fade=smoothstep(.02f,.18f,sun.y)*
        (1.0f-smoothstep(3950.0f,4400.0f,worldPosition.y));
    return lerp(1.0f,cloudSunTransmittance(worldPosition,sun,seconds,regime),fade);
}

float3 cinemaWaterSky(float3 ray,float3 sun,float day,float night,float2 xz,
    float seconds,float wet,float cloudAmount,uint quality,float3 cloudRay,float3 eye,float blur,
    float importance) {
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
    const float3 dispersedRay=normalize(float3(cloudRay.x+(ray.x-cloudRay.x)*(.35f+.45f*blur),
        max(.012f,cloudRay.y),cloudRay.z+(ray.z-cloudRay.z)*(.35f+.45f*blur)));
    const float4 cloud=cinemaCloudLayer(dispersedRay,eye,sun,seconds,
        cloudAmount,wet,min(quality,1U));
    const float bank=smoothstep(.012f,.045f,dispersedRay.y)*
        (1-smoothstep(.075f,.20f,dispersedRay.y));
    float coverage=cloud.x*lerp(.035f,.11f,bank)*(1-blur*.65f);
    sky=lerp(sky,cinemaCloudColor(day,twilight,morning)*cloud.y,coverage);
    // Integrate the same cloud-column field as the sky along a reflected ray.
    // A sparse march through hard vertical cloud-density profiles creates
    // broad, parallel slabs as successive depth samples enter the layer.
    // Four softly weighted heights integrate the column continuously instead;
    // the same world-space weather and moving wind determine the cloud shapes.
    const float cloudVisibility=smoothstep(.035f,.09f,importance);
    if(cloudVisibility>0.0f && dispersedRay.y>.012f && eye.y<4400 && cloudAmount>.001f) {
        const CloudRegime reflectedRegime=cloudRegime(cloudAmount,wet,seconds);
        float column=0.0f;
        // Each column sample is four value-noise lookups and was a quarter of
        // the whole water shader. The reflection is already blurred, so the
        // lower tiers integrate the same column with fewer heights (the
        // weights still sum to one): Low 1, Medium 2, High and above 4.
        const uint sampleCount=quality==0U ? 1U : quality==1U ? 2U : 4U;
        [loop] for(uint sampleIndex=0U;sampleIndex<sampleCount;++sampleIndex) {
            const float height=sampleCount==1U ? 1850.0f :
                sampleCount==2U ? 1450.0f+800.0f*float(sampleIndex) :
                1250.0f+400.0f*float(sampleIndex);
            const float travel=max(0.0f,height-eye.y)/dispersedRay.y;
            const float reach=1.0f-smoothstep(34000.0f,42000.0f,travel);
            const float weight=sampleCount==1U ? 1.0f : sampleCount==2U ? .5f :
                (sampleIndex==0U || sampleIndex==3U ? .15f : .35f);
            column+=weight*reach*cloudColumn(eye.xz+dispersedRay.xz*min(travel,42000.0f),seconds,reflectedRegime);
        }
        const float mass=(1.0f-exp(-column*lerp(2.2f,1.3f,blur)))*lerp(.44f,.16f,blur)*cloudVisibility;
        sky=lerp(sky,cinemaCloudColor(day,twilight,morning)*.85f,mass);
        coverage=saturate(coverage+mass);
    }
    sky+=atmosphere_celestial_radiance(ray,sun,day,night,coverage);
    return lerp(sky,lerp(float3(.025f,.040f,.061f),float3(.29f,.33f,.37f),day),wet*.45f);
}
// Project a world direction at infinity into the current perspective sky.
// The border fade makes the cached and analytic paths meet continuously.
float3 cinemaWaterSkyCacheProjection(float3 reflectedRay,float4 row0,float4 row1,
    float4 row3,float enabled) {
#if METROPLEX_WATER_DIAGNOSTIC != 0 && METROPLEX_WATER_DIAGNOSTIC != 7
    return 0.0f.xxx;
#endif
    const float w=dot(row3.xyz,reflectedRay);
    if(enabled<=0.0f || w<=.001f) return 0.0f.xxx;
    const float2 uv=float2(.5f+.5f*dot(row0.xyz,reflectedRay)/w,
        .5f-.5f*dot(row1.xyz,reflectedRay)/w);
    if(any(uv<=0.0f)||any(uv>=1.0f)) return float3(uv,0.0f);
    const float border=min(min(uv.x,1.0f-uv.x),min(uv.y,1.0f-uv.y));
    return float3(uv,smoothstep(.01f,.05f,border)*saturate(enabled));
}
// The cache is the current view's sky-only image. Reflected directions just
// above the horizon land on screen pixels covered by terrain, where it holds no
// sky and the reflection would be lost (a black band along every shoreline).
// Use the analytic sky there; the cache keeps the higher reflection angles.
float cinemaWaterSkyCacheHorizonFade(float3 reflectedRay) {
    return smoothstep(.09f,.23f,reflectedRay.y);
}
// Shared physical-scale water shading across all LODs, raster only.
float4 cinemaWaterAndCache(float2 xz, float3 view, float3 sun, float3 sunTint,
    float day,float night,float seconds,float depth,float waveDetail,
    float wet,float cloudAmount,uint quality,uint waterKind,float3 eye,float3 sceneBed,float sceneWeight,
    float humidity,float3 baseNormal,float cachedSkyWeight=0.0f,float shoreEdgeDepth=-1.0f,
    float terrainShoreSlope=0.0f,float terrainDepthFootprint=0.0f) {
#if METROPLEX_WATER_DIAGNOSTIC == 1
    return float4(.08f,.18f,.25f,0.0f);
#elif METROPLEX_WATER_DIAGNOSTIC == 2
    const float diagnosticDepth=saturate(max(depth,0.0f)/8.0f);
    return float4(diagnosticDepth,1.0f-diagnosticDepth,.15f,0.0f);
#endif
    depth=depth<0 ? WATER_TERRAIN_DEPTH_MAX : max(depth,0.0f);
    const float openWater=waterKind==1U?1.0f:waterKind==3U?0.0f:.45f;
    const float waveOpenWater=waterKind==1U?1.0f:0.0f;
    // A caller that already evaluated the wave field at waveDetail passes it
    // (y>0); scaling its slope by the wet factor is exactly the same normal.
    const float wetDetail=1.0f+wet*.18f;
    float3 n=baseNormal.y>0.0f ?
        normalize(float3(baseNormal.x*wetDetail,baseNormal.y,baseNormal.z*wetDetail)) :
        cinemaWaterNormal(xz,seconds,waveDetail*wetDetail,quality,waveOpenWater);
    n=normalize(lerp(float3(0,1,0),n,smoothstep(.025f,1.2f,depth)));
#if METROPLEX_WATER_DIAGNOSTIC == 4 || METROPLEX_WATER_DIAGNOSTIC == 5 || METROPLEX_WATER_DIAGNOSTIC == 6
    n=float3(0,1,0);
#endif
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
    // Slightly tilt the reflected cloud ray with wave normals while clamping above the horizon
    // so Fresnel wave stripes and cloud reflections move together instead of forming flat bands.
    const float3 cloudNormal=normalize(lerp(float3(0,1,0),reflectionNormal,
        (.22f+.14f*openWater)*normalResolution));
    float3 cloudRay=reflect(-view,cloudNormal);
    cloudRay.y=max(.012f,cloudRay.y);
    // Diagnostic 5 keeps the sky and sun but removes reflected clouds. Mode
    // 6 keeps clouds and removes only the direct solar specular term below.
    const float reflectedCloudAmount=METROPLEX_WATER_DIAGNOSTIC==5 ? 0.0f : cloudAmount;
    // Fully cached pixels multiply the analytic sky by zero below; skip it.
    float3 reflected=0.0f.xxx;
    [branch] if(cachedSkyWeight<.999f)
        reflected=cinemaWaterSky(reflectedDirection,sun,day,night,xz,
            seconds,wet,reflectedCloudAmount,quality,cloudRay,eye,blur,
            flatFresnel*smoothstep(0.0f,.25f,depth));
    const float deepBlend=1.0f-exp(-depth*.10f);
    // Japanese waters: open sea is a deep navy-blue, bays and lakes a greener
    // grey-blue, rivers carry silt. Humid summer water is greener and more
    // turbid; dry winter water is clearer and bluer.
    const float season=saturate(humidity);
    float3 shallowTint=waterKind==1U ? float3(.025f,.115f,.125f) :
        waterKind==3U ? float3(.036f,.056f,.040f) : float3(.015f,.051f,.061f);
    float3 deepTint=waterKind==1U ? float3(.006f,.027f,.064f) :
        waterKind==3U ? float3(.022f,.040f,.036f) : float3(.007f,.025f,.047f);
    shallowTint*=lerp(float3(.88f,.98f,1.10f),float3(1.08f,1.08f,.90f),season);
    deepTint*=lerp(float3(.90f,.96f,1.08f),float3(1.05f,1.10f,.92f),season);
    float3 body=lerp(shallowTint,deepTint,
        deepBlend*lerp(.28f,1.0f,openWater))*(.20f+day*.92f+night*.10f);
    float grain=0.0f;
    [branch] if (quality>0U && footprint<1.5f && depth<4.0f) {
        const float bedDetail = 1.0f-smoothstep(.18f,1.5f,footprint);
        grain=(waterGradientNoise(xz*1.73f)*.17f+waterGradientNoise(xz*.17f)*.08f)*bedDetail;
    }
    // Preserve the shallow bed's mineral hue and let water depth establish
    // the blue body. The resolved scene bed still takes priority.
    const float3 bedTint=waterKind==1U ? float3(.24f,.205f,.145f) :
        waterKind==3U ? float3(.105f,.128f,.099f) : float3(.143f,.135f,.110f);
    float3 bed=bedTint*
        (1+grain)*(.16f+day*.80f+night*.06f);
    bed=lerp(bed,sceneBed,saturate(sceneWeight));
    const float opticalPath=depth/max(.20f,abs(view.y));
    float3 transmission=exp(-opticalPath*(waterKind==1U ? WATER_OCEAN_ABSORPTION :
        lerp(float3(.90f,.48f,.36f),float3(.72f,.35f,.26f),openWater))
        *lerp(.80f,1.18f,season)*(waterKind==3U?1.6f:1.0f));
    body=lerp(body,bed,transmission);
    const float suspendedLight=(1.0f-exp(-depth*1.1f))*exp(-depth*.48f);
    // A little diffuse suspended light keeps a dark organic lake bed from
    // becoming a black ribbon. It vanishes at the dry edge and in deep water,
    // so the true bed and the Fresnel reflection still define the shoreline.
    const float3 shallowScatter=waterKind==1U ? float3(.010f,.028f,.026f) :
        waterKind==2U ? float3(.009f,.022f,.023f) : float3(.006f,.013f,.011f);
    body+=shallowScatter*suspendedLight*day;
    // The bottom remains readable in the first few metres, then gives way
    // continuously to the deeper green body. Clear coastal water can resolve
    // caustics; over a turbid lake they looked like a drawing of noise contours
    // over the entire foreground. Inland water keeps the diffuse scatter above.
    const float shoal=1.0f-smoothstep(.35f,3.2f,depth);
    [branch] if (waterKind==1U && quality>0U && shoal>0.0f && footprint<1.8f && day>.02f) {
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
    float solar=min(3.0f,d*geometry*f/max(4*nv,.001f))*1.02f;
    // Resolved short waves catch the sun in moving, irregular flecks. The
    // old screen-sized square cells exposed a second grid and changed identity
    // whenever the camera moved. This field stays anchored in world metres;
    // unresolved wave energy remains in the variance-filtered GGX lobe above.
    const float glitterResolution=1.0f-smoothstep(.18f,1.4f,footprint);
    [branch] if (glitterResolution>.001f && sun.y>.01f && day>.01f) {
        const float3 shortWaveA=waterGradientNoiseDerivative(
            xz*.73f+float2(-.31f,.17f)*seconds);
        const float2 crossUv=float2(.7986f*xz.x-.6018f*xz.y,
            .6018f*xz.x+.7986f*xz.y)*1.31f+float2(.23f,.34f)*seconds;
        const float3 shortWaveB=waterGradientNoiseDerivative(crossUv+19.7f);
        const float2 crossSlope=float2(.7986f*shortWaveB.y+.6018f*shortWaveB.z,
            -.6018f*shortWaveB.y+.7986f*shortWaveB.z);
        const float2 microSlope=(shortWaveA.yz+crossSlope*.62f)*.15f;
        const float3 tilted=normalize(n+float3(microSlope.x,0.0f,microSlope.y));
        const float mirror=dot(reflect(-view,tilted),sun);
        solar+=smoothstep(.9972f,.9995f,mirror)*glitterResolution*
            lerp(.8f,1.8f,openWater)*(1.0f-wet)*smoothstep(.01f,.08f,sun.y);
    }
    float whitecap=0.0f;
    float crestHeight=0.0f;
    [branch] if (waterKind==1U && quality>0U && footprint<6.0f) {
        float3 crestNormal; float jacobian, wakeJacobian; float2 displacement;
        waterGerstner(xz,seconds,waveDetail,quality,1.0f,footprint,
            crestNormal,crestHeight,jacobian,wakeJacobian,displacement);
        // Compression peaks at a crest; a phase-lagged sample leaves a short
        // wake after the breaking crest without a temporal history buffer.
        const float compression=min(jacobian,lerp(1.0f,wakeJacobian,.70f));
        const float patches=cinemaNoise((xz-displacement)*.22f+float2(-.06f,.03f)*seconds);
        const float resolved=1.0f-smoothstep(1.0f,6.0f,footprint);
        whitecap=(1.0f-smoothstep(.55f,WATER_FOAM_COMPRESSION,compression))*
            smoothstep(.32f,.68f,patches)*resolved*WATER_FOAM_STRENGTH;
    }
    // Broken, narrow swash crests, anchored to water depth and moving with the
    // waves. A slow field interrupts the crest over tens of metres; unlike
    // fine two-dimensional noise it does not draw lace across the wet sand.
    float shoreFoam=0.0f;
    [branch] if (((waterKind==1U && quality>=1U) || quality>=2U) && depth<(waterKind==1U?WATER_BREAKER_DEPTH_LIMIT:.30f) && footprint<2.5f) {
        const float patch=waterGradientNoise(xz*.035f+float2(.006f,-.004f)*seconds);
        // Increasing phase moves the crest towards decreasing depth (land).
        const float breakerPhase=waterKind==1U ? depth*(6.2831853f/WATER_BREAKER_SPACING)+seconds*WATER_BREAKER_SPEED : depth*16.0f-seconds*.85f;
        const float cliff=saturate(terrainShoreSlope);
        const float breaker=pow(saturate(.5f+.5f*sin(breakerPhase+patch*lerp(1.2f,2.5f,cliff))),lerp(8.0f,3.5f,cliff));
        const float shallow=waterKind==1U ?
            smoothstep(.015f,.10f,depth)*(1.0f-smoothstep(2.6f,WATER_BREAKER_DEPTH_LIMIT,depth)) :
            smoothstep(.015f,.06f,depth)*(1.0f-smoothstep(.18f,.30f,depth));
        const float interrupted=waterKind==1U ? smoothstep(-.25f,.12f,patch) :
            smoothstep(-.12f,.18f,patch);
        const float phaseResolution=1.0f-smoothstep(.12f,.45f,terrainDepthFootprint/WATER_BREAKER_SPACING);
        shoreFoam=shallow*breaker*interrupted*(1.0f-smoothstep(.35f,2.5f,footprint))*
            (waterKind==1U ? WATER_BREAKER_STRENGTH*phaseResolution : lerp(.020f,.35f,openWater));
    }
    // Low-frequency ocean structure survives overview sampling. Every added
    // field is filtered by its shortest world-space wavelength.
    [branch] if (waterKind==1U && quality>0U && footprint>1.0f) {
        const float distant=smoothstep(1.0f,12.0f,footprint);
        const float swellFilter=1.0f-smoothstep(.12f,.32f,footprint/WATER_DISTANT_SWELL_LENGTH);
        const float swell=sin(dot(xz,WATER_WIND_DIRECTION)*(6.2831853f/WATER_DISTANT_SWELL_LENGTH)-seconds*.12f);
        body*=1.0f+WATER_DISTANT_SWELL_STRENGTH*swell*distant*swellFilter;
        const float streakFilter=1.0f-smoothstep(.10f,.30f,footprint/WATER_DISTANT_STREAK_LENGTH);
        [branch] if (streakFilter>.001f) {
            const float2 across=float2(-WATER_WIND_DIRECTION.y,WATER_WIND_DIRECTION.x);
            const float2 streakUv=float2(dot(xz,WATER_WIND_DIRECTION)/(WATER_DISTANT_STREAK_LENGTH*3.0f),
                dot(xz,across)/WATER_DISTANT_STREAK_LENGTH)+float2(-seconds*.003f,0.0f);
            const float streak=smoothstep(.42f,.72f,waterGradientNoise(streakUv));
            whitecap+=streak*WATER_DISTANT_STREAK_STRENGTH*distant*streakFilter;
        }
        const float sunPath=pow(saturate(dot(reflect(-view,float3(0,1,0)),sun)),32.0f);
        solar+=WATER_SUN_PATH_STRENGTH*sunPath*distant*smoothstep(.01f,.08f,sun.y);
    }
#if METROPLEX_WATER_DIAGNOSTIC == 7
    shoreFoam=0.0f;
#endif
    const float edgeDepth=shoreEdgeDepth>=0.0f ? shoreEdgeDepth : depth;
    const float edgeWidth=max(.25f,min(1.8f,footprint*.12f));
    const float edge=smoothstep(0.0f,edgeWidth,edgeDepth);
    const float riverResolution=waterKind==3U ?
        lerp(1.0f,saturate(depth*4/max(footprint,.001f)),smoothstep(2,20,footprint)) : 1.0f;
#if METROPLEX_WATER_DIAGNOSTIC == 3
    fresnel=0.0f; solar=0.0f; cachedSkyWeight=0.0f;
#elif METROPLEX_WATER_DIAGNOSTIC == 6
    solar=0.0f;
#endif
    float3 water=lerp(body,reflected*(1.0f-saturate(cachedSkyWeight)),
        fresnel*edge*riverResolution)+
        sunTint*solar*day*(1-wet*.68f)*edge*riverResolution+
        float3(.64f,.73f,.74f)*(shoreFoam+whitecap)*(day+.05f*night)+
        float3(.015f,.055f,.035f)*saturate(crestHeight*.4f)*
            pow(saturate(dot(-view,sun)),3.0f)*day;
    // bed already contains sceneBed at sceneWeight; do not blend twice.
    return float4(lerp(bed,water,edge),
        fresnel*edge*edge*riverResolution*saturate(cachedSkyWeight));
}
float3 cinemaWater(float2 xz,float3 view,float3 sun,float3 sunTint,
    float day,float night,float seconds,float depth,float waveDetail,
    float wet,float cloudAmount,uint quality,uint waterKind,float3 eye,float3 sceneBed,
    float sceneWeight,float humidity=0.0f,float3 baseNormal=0.0f.xxx,float cachedSkyWeight=0.0f,
    float shoreEdgeDepth=-1.0f) {
    return cinemaWaterAndCache(xz,view,sun,sunTint,day,night,seconds,depth,waveDetail,
        wet,cloudAmount,quality,waterKind,eye,sceneBed,sceneWeight,humidity,baseNormal,
        cachedSkyWeight,shoreEdgeDepth).rgb;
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
