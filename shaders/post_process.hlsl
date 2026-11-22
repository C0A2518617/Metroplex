struct FullscreenOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

Texture2D<float4> hdrScene : register(t0);
Texture2D<float> sceneDepth : register(t1);
Texture2D<float4> ambientOcclusion : register(t2); // visibility, depth, view normal XY
Texture2D<float4> temporalHistory : register(t3);
Texture2D<float4> temporalCurrent : register(t4);
Texture2D<float4> lakeReflection : register(t13);
Texture2D<float4> bloomHalf : register(t5);
Texture2D<float4> bloomQuarter : register(t6);
Texture2D<float4> photoPrepared : register(t7); // lit HDR + signed CoC in 1080p pixels
Texture2D<float4> photoFar : register(t8);
Texture2D<uint2> temporalReactiveStencil : register(t10);
#ifdef METROPLEX_GROUND_AIR_LUT
Texture2D<float4> groundAirLut : register(t11);
#endif
Texture2D<float4> photoNear : register(t9); // premultiplied foreground coverage
Texture3D<float4> cloudBaseNoise3D : register(t14);
Texture3D<float4> cloudDetailNoise3D : register(t15);
Texture2D<float4> cloudVolumeLutHistory : register(t16);
SamplerState linearClamp : register(s0);
SamplerState linearWrap : register(s1);

#include "display_transfer.h"
#include "atmosphere.h"
#include "cinematic.hlsli"
#include "optics_sky.hlsli"

cbuffer PostProcessConstants : register(b0) {
    float2 inverseFullResolution;
    float2 inverseAoResolution;
    float projectionA;
    float projectionB;
    float tanHalfFov;
    float aspectRatio;
    float aoRadius;
    float aoBias;
    float aoStrength;
    float exposure;
    float nightFactor;
    float daylight;
    float temporalBlend;
    float historyValid;
    float2 inverseBloomHalfResolution;
    float2 inverseBloomQuarterResolution;
    float4 currentInverseRow0;
    float4 currentInverseRow1;
    float4 currentInverseRow2;
    float4 currentInverseRow3;
    float4 previousClipRow0;
    float4 previousClipRow1;
    float4 previousClipRow2;
    float4 previousClipRow3;
    float2 cameraOriginDeltaXZ;
    float cameraWorldHeight;
    float atmosphericWeatherPacked;
    float4 skySunDirection; // xyz direction, w normalized solar clock
    float photoFocusDepth;
    float photoBlurStrength;
    float photoGradeStrength;
    float photoSharpRange;
    float2 photoCursorUV;
    float photoAutofocus;
    float horizonHaze;
    float4 horizonCityBounds; // min/max XZ relative to the current camera origin
    float4 cinematicCamera; // camera-origin XZ, real seconds, lens bit + orthographic bit
    float4 localLamps[64]; // view-space emitter xyz, physical influence radius
    float4 localLampUpCutoff; // world-up in view space, selection fade distance
    float4 atmosphereEye; // absolute camera eye XYZ, independent of view span
    float4 sceneClearColor; // background RGB before transparent scene overlays
    float4 visualTuning0; // bloom, cloud coverage, screen water reflection, cloud depth
    float4 visualTuning1; // water wave detail, effective post quality, contrast, saturation
    float4 visualTuning2; // color temperature, vignette, film grain, reserved
    float4 smartColorFilter; // RGB gain and saturation, continuous solar/calendar grade
    float4 bloomShape; // threshold scale, knee scale, blur radius scale, low-budget filter opt-in
    float4 detailResponse; // AO minimum, lamp tiling, previous orthographic scale and offset
    uint4 localLampTiles[32]; // two 8x8 screen cells per uint4, lamps in source order
    float4 localLampColors[64];
    float4 vehicleHeadlightPositionRange[32];
    float4 vehicleHeadlightDirectionOuter[32];
    float4 vehicleHeadlightColorInner[32];
    float4 vehicleHeadlightControl;
    float4 lakeReflectionPlane; // actual mesh height, ready, source grid step, grid columns
    float4 lakeReflectionBounds; // camera-relative water body min/max XZ
    float4 currentClipRow0;
    float4 currentClipRow1;
    float4 currentClipRow2;
    float4 currentClipRow3;
    float4 captureSample; // accumulation capture: cos, sin of the per-sample tap rotation
    float4 snowTuning; // cover, snowfall, direct overview post, gameplay DoF
    float4 lookLift; // RGB shadow lift, preset strength (night fades to identity)
    float4 lookGamma; // quadratic midtone lift RGB, contrast
    float4 lookGain; // RGB highlight gain / temperature, saturation
    float4 tiltShift; // strength, centre Y, full sharp width, twilight weight
    float4 motionTuning; // blur fraction, valid camera history, jitter XY (UV)
    float4 aaTuning; // DLAA resolved
};

static const float RAIN_CELL_SIZE = 6.0f;
static const float RAIN_STREAK_LENGTH = .85f;
static const float RAIN_STREAK_RADIUS = .025f;
static const float RAIN_RANGE = 48.0f;
static const float SNOW_FLAKE_RADIUS_MIN = .055f;
static const float SNOW_FLAKE_RADIUS_MAX = .14f;

float2 captureRotate(float2 v) {
    return float2(captureSample.x * v.x - captureSample.y * v.y,
        captureSample.y * v.x + captureSample.x * v.y);
}

float4 lakeClip(float3 p) {
    const float4 v=float4(p,1);
    return float4(dot(currentClipRow0,v),dot(currentClipRow1,v),
        dot(currentClipRow2,v),dot(currentClipRow3,v));
}
float3 lakeSourceWorld(float2 uv,float depth) {
    const float4 clip=float4(uv.x*2-1,1-uv.y*2,depth,1);
    const float4 p=float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
        dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
    return p.xyz/p.w;
}
struct LakeReflectionOutput {
    float4 position : SV_POSITION;
    float3 sourceWorld : TEXCOORD0;
    float valid : TEXCOORD1;
};
float3 sceneAtmosphere(float3 color,float2 uv,float3 world,float3 viewRay,float pathLength,float eyeHeight);
LakeReflectionOutput lakeReflectionVS(uint vertexId : SV_VertexID) {
    LakeReflectionOutput output=(LakeReflectionOutput)0;
    output.position=float4(0,0,-1,1);
    const uint columns=(uint)lakeReflectionPlane.w;
    const uint2 extent=(uint2)round(1.0f/inverseFullResolution);
    const uint2 pixel=min(uint2(vertexId%columns,vertexId/columns)*(uint)lakeReflectionPlane.z,extent-1U);
    const float depth=sceneDepth.Load(int3(pixel,0));
    const float alpha=hdrScene.Load(int3(pixel,0)).a;
    if(depth>=.999999f || alpha<.8f || alpha>=2.0f) return output;
    const float2 uv=(float2(pixel)+.5f)*inverseFullResolution;
    const float3 source=lakeSourceWorld(uv,depth);
    if(source.y<=lakeReflectionPlane.x+.25f) return output;
    float3 mirrored=source;mirrored.y=2.0f*lakeReflectionPlane.x-source.y;
    const float4 clip=lakeClip(mirrored);
    if(clip.w<=.01f) return output;
    output.position=clip;output.sourceWorld=source;output.valid=1.0f;
    return output;
}
float4 lakeReflectionPS(LakeReflectionOutput input) : SV_TARGET {
    clip(input.valid-.9999f);
    const float4 sourceClip=lakeClip(input.sourceWorld);
    const float2 uv=float2(.5f+.5f*sourceClip.x/sourceClip.w,.5f-.5f*sourceClip.y/sourceClip.w);
    clip(min(min(uv.x,uv.y),min(1-uv.x,1-uv.y)));
    const int2 extent=(int2)round(1.0f/inverseFullResolution);
    const int2 pixel=clamp(int2(uv*extent),0,extent-1);
    const float depth=sceneDepth.Load(int3(pixel,0));
    const float alpha=hdrScene.Load(int3(pixel,0)).a;
    clip(.999999f-depth);clip(alpha-.8f);clip(1.999f-alpha);
    const float3 actual=lakeSourceWorld((float2(pixel)+.5f)*inverseFullResolution,depth);
    // Disallow triangles stretched across water, sky or a depth silhouette.
    const float tolerance=max(2.0f,length(ddx(input.sourceWorld))+length(ddy(input.sourceWorld)));
    clip(tolerance-length(actual-input.sourceWorld));
    // Use the same point sample as depth/material validation. Bilinear scene
    // colour can otherwise borrow a bright water/sky texel across the bank.
    float3 radiance=hdrScene.Load(int3(pixel,0)).rgb;
    const float3 eye=atmosphereEye.xyz-float3(cinematicCamera.x,0,cinematicCamera.y);
    // Match the source surface's aerial perspective. Composition of this
    // already attenuated radiance happens after the receiver's own atmosphere.
    radiance=sceneAtmosphere(radiance,uv,actual,normalize(actual-eye),length(actual-eye),eye.y);
    const float sourceBorder=min(min(uv.x,1.0f-uv.x),min(uv.y,1.0f-uv.y));
    const float visibility=smoothstep(.002f,.025f,sourceBorder);
    return float4(radiance*visibility,visibility);
}

// The normal composite variant is selected only when these bound constants
// match. Keep the cbuffer declaration unchanged for the shared ABI.
#ifdef METROPLEX_NORMAL_COMPOSITE
#define photoFocusDepth 0.0f
#define photoBlurStrength 0.0f
#define photoGradeStrength 0.0f
bool cinemaEnabled() { return false; }
#else
bool cinemaEnabled() { return atmosphericWeatherPacked >= 4.0f; }
#endif
// Snow shares the overcast atmospheric response, but scene materials
// use the separate rain bit and therefore do not acquire wet reflections.
float weatherWetness() { return max(fmod(floor(atmosphericWeatherPacked * .5f + .0001f),2.0f), snowTuning.y * .7f); }
uint postQualityTier() {
    return visualTuning1.y >= .90f ? 0U :
        visualTuning1.y >= .70f ? 1U :
        visualTuning1.y >= .50f ? 2U : 3U;
}

// World-direction sky: clouds and the solar aureole stay fixed in the world
// when the camera rotates. Reconstructing two points also supports orthographic
// cameras without treating screen Y as the horizon.
float3 skyRayWithNdc(float2 xy) {
    float4 a = float4(xy, 0.0f, 1.0f);
    // Widely separated interior depths reduce cancellation at high altitudes.
    float4 b = float4(xy, 0.999f, 1.0f);
    float4 p = float4(dot(currentInverseRow0, a), dot(currentInverseRow1, a),
        dot(currentInverseRow2, a), dot(currentInverseRow3, a));
    float4 q = float4(dot(currentInverseRow0, b), dot(currentInverseRow1, b),
        dot(currentInverseRow2, b), dot(currentInverseRow3, b));
    return normalize(q.xyz / q.w - p.xyz / p.w);
}
float3 skyRay(float2 uv) {
    return skyRayWithNdc(float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f));
}
// Unjittered world ray for sky/cloud LUT evaluation and composition, which
// bypass TAA; using the jittered ray shakes un-resolved 1/4-res cloud edges.
float3 skyRayUnjittered(float2 uv) {
    return skyRayWithNdc(float2(uv.x * 2.0f - 1.0f + 2.0f * motionTuning.z,
        1.0f - uv.y * 2.0f - 2.0f * motionTuning.w));
}

// A continuous world-space density field: cell bounds only partition empty
// space. The ray never drops a cloud because a projected candidate cell changed.
// Conservative empty-space distance for the two noisy density envelopes. The
// 1.48 expansion contains the maximum billow displacement, so skipped intervals
// cannot contain wisps. Cell-edge clamping also covers neighbouring clusters.
float cloudPhaseHG(float cosTheta,float g) {
    const float g2=g*g;
    return (1.0f-g2)/(4.0f*3.14159265f*pow(max(1.0e-4f,1.0f+g2-2.0f*g*cosTheta),1.5f));
}
float cloudRemap(float value,float lo,float hi,float newLo,float newHi) {
    return newLo+(value-lo)*(newHi-newLo)/max(1.0e-4f,hi-lo);
}
float cloudShellHit(float3 roLocal,float3 rd,float radius,out float tFar) {
    const float b=dot(roLocal,rd);
    const float c=dot(roLocal,roLocal)-radius*radius;
    const float disc=b*b-c;
    if(disc<0.0f) { tFar=-1.0f; return -1.0f; }
    const float s=sqrt(disc);
    tFar=-b+s;
    return -b-s;
}
float cloudRegimeTopAlt(CloudRegime regime) {
    return clamp(1150.0f + (260.0f + lerp(regime.depth, 560.0f, regime.stratus * .7f)) * 1.09f + 40.0f,
        1800.0f, 4600.0f);
}
bool cloudShellRange(float3 eye,float3 ray,float maxAlt,out float begin,out float end) {
    static const float earthRadius=6371000.0f;
    static const float minAlt=1150.0f;
    begin=0.0f; end=0.0f;
    if(ray.y<-.035f && eye.y<minAlt) return false;
    const float3 ro=float3(0.0f,earthRadius+eye.y,0.0f);
    float farOuter=0.0f;
    const float nearOuter=cloudShellHit(ro,ray,earthRadius+maxAlt,farOuter);
    if(farOuter<=0.0f) return false;
    float farInner=0.0f;
    const float nearInner=cloudShellHit(ro,ray,earthRadius+minAlt,farInner);
    if(eye.y<minAlt) {
        if(farInner<=0.0f) return false;
        begin=max(0.0f,farInner);
        end=min(76000.0f,farOuter);
    } else if(eye.y<maxAlt) {
        begin=0.0f;
        end=(nearInner>0.0f && ray.y<0.0f) ? min(76000.0f,nearInner) : min(76000.0f,farOuter);
    } else {
        if(nearOuter<0.0f) return false;
        begin=max(0.0f,nearOuter);
        end=nearInner>begin ? min(76000.0f,nearInner) : min(76000.0f,farOuter);
    }
    return end>begin;
}
bool cloudShellRange(float3 eye,float3 ray,out float begin,out float end) {
    return cloudShellRange(eye,ray,4600.0f,begin,end);
}
float cumulusDensityAAA(float3 p,float alt,float column,float seconds,CloudRegime regime,
    float distanceToEye,bool sampleDetail,out float outHeightFrac) {
    outHeightFrac=0.0f;
    if(column<.01f) return 0.0f;
    const float topAlt=1150.0f+260.0f+column*lerp(regime.depth,560.0f,regime.stratus*.7f);
    const float h=(alt-1150.0f)/max(1.0f,topAlt-1150.0f);
    outHeightFrac=saturate(h);
    if(h<=0.0f || h>=1.08f) return 0.0f;
    const float baseFade=smoothstep(0.0f,.065f,h);
    const float topFade=1.0f-smoothstep(lerp(.55f,.82f,regime.stratus),1.02f,h);
    const float turretCrown=smoothstep(.58f,.92f,h)*(1.0f-smoothstep(.92f,1.07f,h))*.12f;
    const float profile=saturate(baseFade*topFade+turretCrown);
    const float2 wind=cloudWind(seconds);
    const float heightOffset=max(0.0f,alt-1150.0f);
    const float3 sheared=float3(p.x+wind.x+heightOffset*.14f,alt,p.z+wind.y+heightOffset*.05f);
    const float4 baseN=cloudBaseNoise3D.SampleLevel(linearWrap,sheared/3000.0f,0.0f);
    const float baseFbm=dot(baseN.gba,float3(.625f,.25f,.125f));
    const float baseShape=saturate(cloudRemap(baseN.r,(1.0f-baseFbm)*.56f,1.0f,0.0f,1.0f));
    const float coverageSignal=saturate(column*.92f+.08f)*profile;
    float density=saturate(cloudRemap(baseShape,1.0f-coverageSignal,1.0f,0.0f,1.0f));
    if(sampleDetail && density>.001f) {
        const float3 curlWarp=float3(baseN.g-.5f,baseN.b-.5f,baseN.a-.5f)*220.0f;
        const float3 detailCoord=(sheared+curlWarp)/420.0f+float3(wind.x,0.0f,wind.y)/1800.0f;
        const float4 det=cloudDetailNoise3D.SampleLevel(linearWrap,detailCoord,0.0f);
        const float detailFbm=dot(det.rgb,float3(.625f,.25f,.125f));
        const float detailMod=lerp(detailFbm,1.0f-detailFbm,saturate(h*3.2f));
        const float detailFade=1.0f-smoothstep(26000.0f,54000.0f,distanceToEye);
        const float crownKeep=smoothstep(.38f,.84f,h)*.15f;
        const float erosion=max(0.0f,detailMod*.46f-crownKeep)*detailFade;
        density=saturate(cloudRemap(density,erosion,1.0f,0.0f,1.0f));
    }
    return density*saturate(h*4.8f+.14f);
}
// Volumetric cumulus over the shared cloud field (cloud_field.hlsli) using
// 3D Perlin-Worley/Worley textures, curved-earth shell bounds, directional
// sun-light raymarching, dual-lobe HG phase, Beer-powder, and multi-scattering.
float4 cumulusClusters(float3 eye,float3 ray,float3 sun,float seconds,
    float amount,float wet,float depth,float3 litColor,float3 skyColor,float2 screenUv,out float meanDistance) {
    meanDistance=50000.0f;
    const float altFade=1.0f-smoothstep(6500.0f,18000.0f,eye.y);
    if(amount+wet<=.001f || altFade<=.001f) return 0.0f.xxxx;
    const CloudRegime regime=cloudRegime(amount,wet,seconds);
    if(regime.cumulus+regime.stratus<.005f) return 0.0f.xxxx;
    float begin=0.0f,end=0.0f;
    if(!cloudShellRange(eye,ray,cloudRegimeTopAlt(regime),begin,end)) return 0.0f.xxxx;
    const uint tier=postQualityTier();
    const uint count=tier==0U?144U:tier==1U?112U:84U;
    const float baseStep=tier==0U?78.0f:tier==1U?105.0f:135.0f;
    const float cosTheta=dot(ray,sun);
    const float phase=lerp(cloudPhaseHG(cosTheta,.72f),cloudPhaseHG(cosTheta,-.24f),.25f)*4.0f*3.14159265f;
    const float sunHeight=smoothstep(-.02f,.30f,sun.y);
    const float3 sunTint=lerp(float3(1.0f,.54f,.28f),float3(1.0f,.95f,.88f),sunHeight)*
        smoothstep(-.05f,.05f,sun.y);
    const float3 lightDir=normalize(float3(sun.x,max(sun.y,.08f),sun.z));
    const float3 earthCenter=float3(eye.x,-6371000.0f,eye.z);
    // Spatially varying interleaved gradient noise anchored in LUT texels so
    // cloud silhouettes and rims remain temporally stable without wobbling.
    const float2 dims=1.0f/max(inverseFullResolution,1.0e-5f);
    const float2 noiseCoord=(screenUv.x>0.0f || screenUv.y>0.0f) ? (screenUv*dims*.5f) : (ray.xy*1024.0f);
    const float ign=frac(52.9829189f*frac(dot(floor(noiseCoord),float2(.06711056f,.00583715f))));
    const float marchOrigin=begin+ign*baseStep*.35f;
    float travel=marchOrigin;
    float transmittance=1.0f;
    float3 scattering=0.0f;
    float weightedDistance=0.0f;
    float weightSum=0.0f;
    float lastSkip=0.0f;
    float fineUntil=-1.0f;
    static const float lightOffsets[5]={60.0f,150.0f,290.0f,500.0f,840.0f};
    static const float lightLengths[5]={60.0f,90.0f,140.0f,210.0f,340.0f};
    [loop] for(uint i=0U;i<count;++i) {
        if(travel>=end) break;
        const float remainingBudget=float(max(1U,count-i));
        const float minCoverStep=(end-travel)/remainingBudget;
        const float detailStep=max(baseStep*(1.0f+travel*.000048f),
            minCoverStep*(i<(count>>1U)?.55f:1.02f));
        const float stepSize=min(detailStep,end-travel);
        const float distanceToEye=travel+stepSize*.5f;
        const float3 p=eye+ray*distanceToEye;
        const float column=cloudColumn(p.xz,seconds,regime);
        const float alt=length(p-earthCenter)-6371000.0f;
        const float topAlt=1150.0f+260.0f+column*lerp(regime.depth,560.0f,regime.stratus*.7f);
        const float shellFrac=(alt-1150.0f)/max(1.0f,topAlt-1150.0f);
        if(column<.01f || shellFrac<=0.0f || shellFrac>=1.08f) {
            const float maxSkip=min(detailStep*6.0f,750.0f);
            lastSkip=travel<fineUntil ? detailStep :
                min(maxSkip,max(detailStep,360.0f+travel*.045f));
            travel+=lastSkip;
            continue;
        }
        if(lastSkip>detailStep && (i+2U)<count) {
            fineUntil=travel;
            travel=max(marchOrigin,travel-lastSkip);
            lastSkip=0.0f;
            continue;
        }
        lastSkip=0.0f;
        travel+=stepSize;
        float h=0.0f;
        const float density=cumulusDensityAAA(p,alt,column,seconds,regime,distanceToEye,true,h);
        if(density<.002f) continue;

        float lightOpticalDepth=0.0f;
        [unroll] for(uint s=0U;s<5U;++s) {
            const float3 lp=p+lightDir*lightOffsets[s];
            const float lAlt=length(lp-earthCenter)-6371000.0f;
            const float lCol=s<3U ? cloudColumn(lp.xz,seconds,regime) : column;
            float lh=0.0f;
            const float lDens=cumulusDensityAAA(lp,lAlt,lCol,seconds,regime,distanceToEye,s<3U,lh);
            lightOpticalDepth+=lDens*lightLengths[s]*.023f;
        }
        lightOpticalDepth+=column*(1.0f-h)*(.32f+regime.stratus*.9f)/max(.28f,sun.y+.18f);

        float direct=0.0f;
        [unroll] for(uint o=0U;o<3U;++o) {
            const float a=pow(.50f,float(o)), b=pow(.38f,float(o));
            direct+=a*exp(-lightOpticalDepth*b)*lerp(.34f,phase,pow(.60f,float(o)));
        }
        const float powder=1.0f-.58f*exp(-density*6.8f-lightOpticalDepth*.85f);
        const float bellyShade=smoothstep(0.0f,.42f,h);
        const float3 skyAmbient=lerp(litColor*float3(.17f,.23f,.36f),
            litColor*float3(.72f,.82f,.96f),bellyShade);
        const float3 groundBounce=litColor*float3(.18f,.20f,.21f)*(1.0f-saturate(h*1.4f));
        const float directCompressed=direct/(1.0f+direct*.22f);
        float3 tint=skyAmbient+groundBounce+litColor*sunTint*directCompressed*powder*.96f;
        tint=lerp(litColor,tint,saturate(depth));
        const float haze=1.0f-exp(-distanceToEye*.000024f);
        tint=lerp(tint,skyColor,haze*.78f);

        const float distFade=1.0f-smoothstep(46000.0f,75000.0f,distanceToEye);
        const float sigmaT=density*.0105f*distFade;
        const float stepTrans=exp(-sigmaT*stepSize);
        const float stepAlpha=1.0f-stepTrans;
        scattering+=tint*stepAlpha*transmittance;
        weightedDistance+=distanceToEye*stepAlpha*transmittance;
        weightSum+=stepAlpha*transmittance;
        transmittance*=stepTrans;
        if(transmittance<.020f) break;
    }
    const float alpha=(1.0f-transmittance)*altFade;
    if(weightSum>.0001f) meanDistance=weightedDistance/weightSum;
    return float4(scattering/max(.001f,1.0f-transmittance),alpha);
}

// Coverage/shade-only specialization of cinemaCloudLayer. Keep the shared
// water/material shader unchanged; it also exposes diagnostic Z/W channels.
// The GPU reference path below checks this specialization against that helper.
float2 postCloudLayer(float3 ray,float3 eye,float3 sun,float seconds,
    float amount,float wet,uint quality) {
    const float visibility=smoothstep(-.015f,.095f,ray.y)*
        (1.0f-smoothstep(2800.0f,7000.0f,eye.y));
    if(visibility<=.001f || amount<=.001f)return float2(0,0);
    const float travel=max(0.0f,1365.0f-eye.y)/max(.035f,ray.y);
    const float2 p=(eye.xz+ray.xz*travel+float2(1.3f,.4f)*seconds)/860.0f;
    const float macro=cloudNoise(p*.22f+float2(21.3f,-8.7f));
    const float cover=saturate(amount*.52f+wet*.35f);
    const float gate=smoothstep(lerp(.58f,.24f,cover),lerp(.77f,.43f,cover),macro);
    [branch] if(gate==0.0f)return float2(0,1);
    const float body=cloudNoise(p);
    float shape=body;
    if(quality>0U) {
        const float detail=cloudNoise(float2(p.x*.82f-p.y*.57f,p.x*.57f+p.y*.82f)*2.31f+13.4f);
        shape=body*.76f+detail*.24f;
    }
    const float threshold=lerp(.62f,.35f,cover);
    const float mass=smoothstep(threshold-.08f,threshold+.17f,shape);
    const float coverage=saturate(gate*mass*amount*visibility*lerp(.88f,1.08f,wet));
    float sunAccess=.60f+.30f*shape;
    if(quality>=2U) {
        const float towardSun=cloudNoise(p+sun.xz*.28f);
        sunAccess=saturate(.66f+(body-towardSun)*2.8f);
    }
    const float shade=lerp(.98f,.54f+.39f*sunAccess,mass)*lerp(1.0f,.84f,wet);
    return float2(coverage,shade);
}

#ifdef METROPLEX_CLOUD_VOLUME_LUT
Texture2D<float4> cloudVolumeLut : register(t12);
float4 sampleCloudVolumeCatmullRom(float2 uv) {
    uint w=1U,h=1U;
    cloudVolumeLut.GetDimensions(w,h);
    const float2 texSize=float2(max(w,1U),max(h,1U));
    const float2 invTexSize=1.0f/texSize;
    const float2 samplePos=uv*texSize;
    const float2 texPos1=floor(samplePos-0.5f)+0.5f;
    const float2 f=samplePos-texPos1;
    const float2 f2=f*f;
    const float2 f3=f2*f;
    const float2 w0=f2-.5f*(f3+f);
    const float2 w1=1.5f*f3-2.5f*f2+1.0f;
    const float2 w3=.5f*(f3-f2);
    const float2 w2=1.0f-w0-w1-w3;
    const float2 w12=w1+w2;
    const float2 tc0=(texPos1-1.0f)*invTexSize;
    const float2 tc3=(texPos1+2.0f)*invTexSize;
    const float2 tc12=(texPos1+w2/max(1.0e-4f,w12))*invTexSize;
    const float4 s0=cloudVolumeLut.SampleLevel(linearClamp,float2(tc12.x,tc0.y),0.0f);
    const float4 s1=cloudVolumeLut.SampleLevel(linearClamp,float2(tc0.x,tc12.y),0.0f);
    const float4 s2=cloudVolumeLut.SampleLevel(linearClamp,float2(tc12.x,tc12.y),0.0f);
    const float4 s3=cloudVolumeLut.SampleLevel(linearClamp,float2(tc3.x,tc12.y),0.0f);
    const float4 s4=cloudVolumeLut.SampleLevel(linearClamp,float2(tc12.x,tc3.y),0.0f);
    const float4 result=s0*(w12.x*w0.y)+s1*(w0.x*w12.y)+
        s2*(w12.x*w12.y)+s3*(w3.x*w12.y)+s4*(w12.x*w3.y);
    const float4 nMin=min(s2,min(min(s0,s1),min(s3,s4)));
    const float4 nMax=max(s2,max(max(s0,s1),max(s3,s4)));
    const float4 crisp=clamp(result,nMin,nMax);
    const float4 tent=(s0+s1+s2*2.0f+s3+s4)*(1.0f/6.0f);
    return lerp(crisp,tent,0.38f);
}
#endif
// The optional output contains combined pre-celestial sky radiance and coverage.
// Celestial radiance remains full-resolution; analytic layers are reconstructed.
float3 atmosphericSkyEvaluate(float3 ray,bool visibleSky,float2 screenUv,
    bool sampleCloudLut,out float4 cloudVolume,out float meanCloudDistance) {
    cloudVolume=0.0f;
    meanCloudDistance=50000.0f;
#ifdef METROPLEX_CLOUD_VOLUME_LUT
    if(sampleCloudLut) {
        // This isolated variant caches the combined pre-celestial sky.
        // Sun/moon disks and rain response still evaluate at output resolution.
        const float4 cachedSky=sampleCloudVolumeCatmullRom(screenUv);
        const float3 color=cachedSky.rgb+atmosphere_celestial_radiance(ray,
            skySunDirection.xyz,daylight,nightFactor,cachedSky.a);
        const float3 rainySky=lerp(float3(0.03f,0.05f,0.072f),
            float3(0.245f,0.285f,0.315f),daylight);
        return max(0.0f,lerp(color,rainySky,weatherWetness()*.45f)+
            (visibleSky ? skyOptics(ray,skySunDirection.xyz,daylight,nightFactor,cachedSky.a,visualTuning0.y,
                weatherWetness(),cinematicCamera.z,atmosphereEye.w,postQualityTier()) : 0.0f));
    }
#endif
    float elevation = max(0.0f, ray.y);
    float twilight = smoothstep(.002f,.12f,daylight) *
        (1.0f-smoothstep(.45f,.90f,daylight));
    float morning = 1.0f - smoothstep(0.45f,0.55f,skySunDirection.w);
    float3 color = atmosphere_sky_base(ray,skySunDirection.xyz,daylight,
        twilight,morning);
    const uint postTier=postQualityTier();
    float2 cloud;
    [branch] if(detailResponse.y>.5f)
        cloud=postCloudLayer(ray,atmosphereEye.xyz,skySunDirection.xyz,
            cinematicCamera.z,visualTuning0.y,weatherWetness(),3U-postTier);
    else cloud=cinemaCloudLayer(ray,atmosphereEye.xyz,skySunDirection.xyz,
        cinematicCamera.z,visualTuning0.y,weatherWetness(),3U-postTier).xy;
    float coverage=cloud.x;
    float upperCoverage=0.0f;
    float3 cloudColor=cinemaCloudColor(daylight,twilight,morning);
    cloudColor+=float3(.055f,.018f,.024f)*(1.0f-daylight)*exp2(-elevation*8.0f);
    const float analyticCoverage=coverage;
    const float3 analyticColor=lerp(color,cloudColor*lerp(1.0f,cloud.y,
        saturate(visualTuning0.w)),analyticCoverage);
    // The former shallow 430 m deck disappeared into a flat texture below
    // 14 degrees. Keep that analytic layer faint, with a separate distant bank,
    // and place kilometre-high cumulus clusters in front at all quality tiers.
    const float bank=smoothstep(.012f,.045f,elevation)*
        (1.0f-smoothstep(.075f,.20f,elevation));
    color=lerp(color,analyticColor,lerp(.035f,.11f,bank));
    // A thin, stretched upper deck adds autumn cirrus above the lower cumulus.
    const float cirrusAltFade=1.0f-smoothstep(6500.0f,16000.0f,atmosphereEye.y);
    if (visibleSky && postTier<3U && ray.y>.04f && cirrusAltFade>.001f) {
        const float2 highUv=(atmosphereEye.xz+ray.xz*
            max(0.0f,6200.0f-atmosphereEye.y)/max(.08f,ray.y)+
            float2(3.2f,.7f)*cinematicCamera.z)/6200.0f;
        const float2 curl=cloudBaseNoise3D.SampleLevel(linearWrap,
            float3(highUv.x*.18f,highUv.y*.18f,.37f),0.0f).rg-.5f;
        const float2 warpedUv=highUv+curl*.32f;
        const float streak=cloudDetailNoise3D.SampleLevel(linearWrap,
            float3(warpedUv.x*.55f+warpedUv.y*.18f,warpedUv.y*3.2f-warpedUv.x*.65f,.25f),0.0f).r;
        const float fineStreak=cloudDetailNoise3D.SampleLevel(linearWrap,
            float3(warpedUv.x*1.45f-warpedUv.y*.35f,warpedUv.y*5.4f+warpedUv.x*.40f,.62f),0.0f).g;
        const float cirrusFiber=streak*.68f+fineStreak*.32f;
        const float upperGate=cloudNoise(highUv*.46f+91.0f);
        // The weather regime thickens the deck into a cirrostratus veil.
        const float cirrusRegime=cloudRegime(visualTuning0.y,weatherWetness(),cinematicCamera.z).cirrus;
        const float cirrusPresence=max(.22f,cirrusRegime);
        const float cirrus=lerp(smoothstep(.52f,.76f,cirrusFiber)*smoothstep(.40f,.68f,upperGate),
            .48f+.52f*cirrusFiber,smoothstep(.55f,.9f,cirrusPresence))*
            smoothstep(.04f,.30f,elevation)*lerp(.07f,.32f,cirrusPresence)*(1.0f-weatherWetness()*.8f)*
            cirrusAltFade;
        const float3 cirrusTint=lerp(cloudColor*1.06f,
            lerp(float3(1.12f,.56f,.42f),float3(1.08f,.72f,.52f),morning),twilight*.68f);
        color=lerp(color,cirrusTint,cirrus);
        upperCoverage=cirrus;
    }
    // Surface aerial perspective needs an air colour, not a second visible
    // cloud ray. Constant call-site flags let DXC remove the volume integrator
    // entirely from the terrain/building fog path.
    if(visibleSky) {
        const float4 clusters=cumulusClusters(atmosphereEye.xyz,ray,skySunDirection.xyz,
            cinematicCamera.z,visualTuning0.y,weatherWetness(),visualTuning0.w,
            cloudColor,color,screenUv,meanCloudDistance);
        color=lerp(color,clusters.rgb,clusters.a);
        coverage=1.0f-(1.0f-analyticCoverage*lerp(.035f,.11f,bank))*
            (1.0f-clusters.a)*(1.0f-upperCoverage);
    } else coverage=analyticCoverage*lerp(.035f,.11f,bank);
    cloudVolume=float4(color,coverage);
    color += atmosphere_celestial_radiance(ray,skySunDirection.xyz,daylight,
        nightFactor,coverage);
    float3 rainySky = lerp(float3(0.03f,0.05f,0.072f),
        float3(0.245f,0.285f,0.315f), daylight);
    color=lerp(color,rainySky,weatherWetness()*.45f);
    // Rainbow, halos, parhelia, pillar, corona, iridescence, silver lining.
    if(visibleSky) color=max(0.0f,color+skyOptics(ray,skySunDirection.xyz,daylight,
        nightFactor,coverage,visualTuning0.y,weatherWetness(),cinematicCamera.z,atmosphereEye.w,postTier));
    return color;
}

float3 atmosphericSky(float3 ray,bool visibleSky) {
    float4 unusedVolume;
    float unusedDist;
    return atmosphericSkyEvaluate(ray,visibleSky,float2(0.0f,0.0f),false,unusedVolume,unusedDist);
}
float4 cloudVolumeLutPS(FullscreenOutput input) : SV_TARGET {
    const bool temporalValid=aaTuning.y>.5f;
    // Evaluate at the unjittered LUT texel center matching visibleSkyFromCloudLut
    // and previous-frame reprojection so stationary cloud edges never oscillate.
    const float2 sampleUv=input.uv;
    float4 volume;
    float meanDist=50000.0f;
    atmosphericSkyEvaluate(skyRayUnjittered(sampleUv),true,sampleUv,false,volume,meanDist);
    if(temporalValid) {
        const float3 centerRay=skyRayUnjittered(input.uv);
        const float reprojectDist=volume.a>.02f ? meanDist : 50000.0f;
        const float3 eyeRel=atmosphereEye.xyz-float3(cinematicCamera.x,0.0f,cinematicCamera.y);
        const float4 prevRel=float4(eyeRel.x+centerRay.x*reprojectDist+cameraOriginDeltaXZ.x,
            eyeRel.y+centerRay.y*reprojectDist,
            eyeRel.z+centerRay.z*reprojectDist+cameraOriginDeltaXZ.y,1.0f);
        const float4 prevClip=float4(dot(previousClipRow0,prevRel),dot(previousClipRow1,prevRel),
            dot(previousClipRow2,prevRel),dot(previousClipRow3,prevRel));
        if(prevClip.w>1.0e-4f) {
            const float2 prevUv=float2(.5f,.5f)+prevClip.xy/prevClip.w*float2(.5f,-.5f);
            if(all(prevUv>=0.0f) && all(prevUv<=1.0f)) {
                const float4 prev=cloudVolumeLutHistory.SampleLevel(linearClamp,prevUv,0.0f);
                const float lumaCurr=dot(volume.rgb,float3(.2126f,.7152f,.0722f));
                const float lumaPrev=dot(prev.rgb,float3(.2126f,.7152f,.0722f));
                const float lumaDiff=abs(lumaCurr-lumaPrev)/max(.06f,max(lumaCurr,lumaPrev));
                const float covDiff=abs(volume.a-prev.a);
                const float change=saturate(max(lumaDiff*1.6f,covDiff*2.4f));
                const float historyWeight=lerp(.80f,.20f,change);
                volume=lerp(volume,prev,historyWeight);
            }
        }
    }
    return volume;
}
#ifdef METROPLEX_CLOUD_VOLUME_LUT
float3 visibleSkyFromCloudLut(float3 ray,float2 uv) {
    float4 unusedVolume;
    float unusedDist;
    return atmosphericSkyEvaluate(ray,true,uv,true,unusedVolume,unusedDist);
}
#endif

float4 groundAirLutPS(FullscreenOutput input) : SV_TARGET {
    const float3 ray=skyRayUnjittered(input.uv);
    return float4(atmosphericSky(normalize(float3(ray.x,.035f,ray.z)),false),1.0f);
}

float atmosphericStrengthValue() { return fmod(atmosphericWeatherPacked, 2.0f); }

FullscreenOutput mainVS(uint vertexId : SV_VertexID) {
    FullscreenOutput output;
    output.uv = float2((vertexId << 1) & 2, vertexId & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f),
        0.0f, 1.0f);
    return output;
}

// Only the specialized temporal PS defines this; its caller must select it
// exclusively for the perspective camera encoding (cinematicCamera.w < 2).
#ifdef METROPLEX_PERSPECTIVE_POST
#define POST_ORTHOGRAPHIC false
#else
#define POST_ORTHOGRAPHIC (cinematicCamera.w >= 2.0f)
#endif

float linearViewDepth(float depth) {
    return POST_ORTHOGRAPHIC ? depth*projectionA+projectionB :
        projectionB / max(1.0e-5f, projectionA-depth);
}
float3 reconstructViewPosition(float2 uv, float depth) {
    float z=linearViewDepth(depth);
    float2 xy=float2(uv.x*2-1,1-uv.y*2);
    float scale=POST_ORTHOGRAPHIC ? cameraWorldHeight*.5f : z*tanHalfFov;
    return float3(xy*float2(scale*aspectRatio,scale),z);
}
// Bilinear depth invents surfaces between foreground and background.
float loadSceneDepth(float2 uv) {
    int2 size=int2(round(1/inverseFullResolution));
    return sceneDepth.Load(int3(clamp(int2(uv*size),0,size-1),0));
}
float4 depthNormalConfidence(float2 uv,float3 center) {
    float2 px=inverseFullResolution;
    float3 l=reconstructViewPosition(uv-float2(px.x,0),loadSceneDepth(uv-float2(px.x,0)));
    float3 r=reconstructViewPosition(uv+float2(px.x,0),loadSceneDepth(uv+float2(px.x,0)));
    float3 u=reconstructViewPosition(uv-float2(0,px.y),loadSceneDepth(uv-float2(0,px.y)));
    float3 d=reconstructViewPosition(uv+float2(0,px.y),loadSceneDepth(uv+float2(0,px.y)));
    float l2=linearViewDepth(loadSceneDepth(uv-float2(px.x*2,0)));
    float r2=linearViewDepth(loadSceneDepth(uv+float2(px.x*2,0)));
    float u2=linearViewDepth(loadSceneDepth(uv-float2(0,px.y*2)));
    float d2=linearViewDepth(loadSceneDepth(uv+float2(0,px.y*2)));
    float4 error=abs(float4(2*l.z-l2,2*r.z-r2,2*u.z-u2,2*d.z-d2)-center.z);
    float3 dx=error.x<error.y?center-l:r-center;
    float3 dy=error.z<error.w?center-u:d-center;
    float3 n=normalize(cross(dx,dy)+float3(0,0,1.e-8));
    float tolerance=max(.007f,abs(center.z)*.0002f);
    float confidence=1-smoothstep(tolerance,tolerance*4,
        max(min(error.x,error.y),min(error.z,error.w)));
    // A one-pixel window ledge has no reconstructable surface normal. Do not
    // interpret its foreground/background neighbours as a black micro-cavity.
    return float4(n.z>0?-n:n,confidence);
}
float aoSample(float2 uv,float3 center,float3 normal,float radius) {
    if(any(uv<=0)||any(uv>=1)) return 0;
    // Match the point depth texel's ray. Reconstructing along the unsnapped
    // sample ray creates a false ridge on a perfectly planar sloping surface.
    uv=(floor(uv/inverseFullResolution)+.5f)*inverseFullResolution;
    float depth=loadSceneDepth(uv);
    if(depth>=.999999f) return 0;
    float3 delta=reconstructViewPosition(uv,depth)-center;
    float distance=length(delta);
    float range=saturate(1-distance/radius);
    // Plane-aware: sloping roads do not become dark outlines.
    return saturate(dot(normal,delta/max(distance,.001))-aoBias)*range*range;
}
float4 ssaoPS(FullscreenOutput input) : SV_TARGET {
    float2 uv=(floor(input.uv/inverseFullResolution)+.5)*inverseFullResolution;
    float depth=loadSceneDepth(uv);
    if(depth>=.999999f||aoStrength<=0) return float4(1,60000,0,0);
    float3 p=reconstructViewPosition(uv,depth);
    float4 surface=depthNormalConfidence(uv,p);
    float3 n=surface.xyz;
    float projectedRadius=cinematicCamera.w>=2 ? aoRadius/cameraWorldHeight :
        aoRadius/max(.25,p.z)/(2*tanHalfFov);
    projectedRadius=min(.06,projectedRadius);
    // Fixed cardinal rays with repeated radii reproduced every door frame
    // and railing silhouette as concentric rectangular AO bands. A stratified
    // disk gives each tap a distinct angle and radius; no aligned rings or
    // frame-to-frame jitter, and the high tier retains its 24-tap budget.
    const uint postTier=postQualityTier();
    const uint sampleCount=postTier==0U?24U:postTier==1U?16U:postTier==2U?12U:4U;
    // Precomputed golden-angle unit vectors avoid per-pixel trigonometry.
    static const float2 diskDirections[24]={
        float2(1.000000000f,0.000000000f),
        float2(-0.737368878f,0.675490294f),
        float2(0.087425725f,-0.996171041f),
        float2(0.608438860f,0.793600752f),
        float2(-0.984713485f,-0.174181951f),
        float2(0.843755296f,-0.536728051f),
        float2(-0.259604306f,0.965715074f),
        float2(-0.460907023f,-0.887448430f),
        float2(0.939321296f,0.343038633f),
        float2(-0.924345557f,0.381556406f),
        float2(0.423845998f,-0.905734271f),
        float2(0.299283862f,0.954164121f),
        float2(-0.865211208f,-0.501407584f),
        float2(0.976675774f,-0.214719426f),
        float2(-0.575129432f,0.818062428f),
        float2(-0.128510686f,-0.991708124f),
        float2(0.764648993f,0.644446986f),
        float2(-0.999146054f,0.041317822f),
        float2(0.708829418f,-0.705379938f),
        float2(-0.046191451f,0.998932605f),
        float2(-0.640709141f,-0.767783691f),
        float2(0.991069412f,0.133346993f),
        float2(-0.820858340f,0.571131846f),
        float2(0.219481375f,-0.975616690f)};
    float occlusion=0;
    [loop] for(uint sample=0;sample<sampleCount;++sample) {
        const float radius=sqrt((float(sample)+.5f)/float(sampleCount));
        const float2 direction=captureRotate(diskDirections[sample]);
        const float2 sampleUv=uv+direction*projectedRadius*radius/float2(aspectRatio,1);
        occlusion+=aoSample(sampleUv,p,n,aoRadius);
    }
    // Each sample is a solid-angle contribution. Averaging avoids the old
    // per-ray maximum turning a single thin foreground edge into a broad wall.
    return float4(saturate(1-occlusion*(aoStrength*1.85/float(sampleCount))*surface.w),min(60000,p.z),n.xy);
}
static const float SHADOW_CONTACT_HEIGHT_START = 300.0f;
static const float SHADOW_CONTACT_HEIGHT_END = 900.0f;
static const float SHADOW_CONTACT_STRENGTH = .30f;
float resolvedAmbientOcclusion(float2 uv,float depth) {
    if(depth>=.999999f||aoStrength<=0) return 1;
    float3 p=reconstructViewPosition(uv,depth);
    float4 surface=depthNormalConfidence(uv,p);
    float3 n=surface.xyz;
    // Guide by the stored depth of the actual half-res sample, not a newly
    // filtered full-res depth which can accept AO belonging to another layer.
    float2 grid=uv/inverseAoResolution-.5;
    int2 base=int2(round(grid));
    int2 size=int2(round(1/inverseAoResolution));
    float sum=0,weights=0,spatialWeights=0;
    // A small depth/normal-guided Gaussian removes individual disk-tap
    // silhouettes from flat walls. Its nine taps span four full-res pixels
    // either side; rejected layers still cannot leak AO onto thin frames.
    [unroll] for(int y=-1;y<=1;++y) {
        [unroll] for(int x=-1;x<=1;++x) {
            // Budgeted cross filter keeps the centre and both axes. The
            // original 3x3 guide remains available in the highest tier.
            if(postQualityTier()>=2U && x!=0 && y!=0)continue;
            int2 pixel=clamp(base+int2(x,y)*2,0,size-1);
            float4 tap=ambientOcclusion.Load(int3(pixel,0));
            float2 delta=float2(pixel)-grid;
            float spatial=exp2(-dot(delta,delta)*.35f);
            float3 tapNormal=float3(tap.zw,-sqrt(saturate(1-dot(tap.zw,tap.zw))));
            float samePlane=pow(saturate(dot(n,tapNormal)),8);
            float weight=spatial*samePlane*
                exp2(-abs(tap.y-p.z)/max(.035f,abs(p.z)*.001f));
            sum+=tap.x*weight;weights+=weight;spatialWeights+=spatial;
        }
    }
    // Confidence is relative to the full Gaussian, so almost-rejected
    // neighbours cannot be amplified to a full-strength dark contour.
    float support=weights/max(spatialWeights,1.e-5);
    float broad=lerp(1,sum/max(weights,1.e-5),smoothstep(.10f,.45f,support));
    // Eight bounded full-resolution micro-AO taps preserve wheel/curb/leg
    // contact without allocating a full-resolution broad AO pass.
    const float radius=.75f;
    float projected=POST_ORTHOGRAPHIC ? radius/cameraWorldHeight :
        radius/max(p.z,.25)/(2*tanHalfFov);
    // When the contact radius is subpixel the diagonal taps repeatedly hit
    // the centre. Fade the micro term before quantization can toggle them.
    const float microFade=(1.0f-smoothstep(180.0f,800.0f,p.z)) *
        smoothstep(.75f,2.0f,projected/inverseFullResolution.y);
    if(microFade<=0.0f) return broad;
    projected=min(projected,inverseFullResolution.y*9);
    static const float2 directions[8]={
        float2(1,0),float2(-1,0),float2(0,1),float2(0,-1),
        float2(.4,.4),float2(-.4,.4),float2(.4,-.4),float2(-.4,-.4)};
    const uint postTier=postQualityTier();
    const uint tapCount=postTier==0U?8U:postTier==1U?6U:4U;
    float contact=0;
    [loop] for(uint i=0;i<tapCount;++i) {
        // Reduced tiers retain opposing pairs, avoiding a directional bias.
        const uint direction = tapCount==6U && i==5U ? 7U : i;
        contact+=aoSample(uv+captureRotate(directions[direction])*projected/float2(aspectRatio,1),p,n,radius);
    }
    // Reuse the existing depth-guided contact samples; lowest tier is unchanged.
    const float nearContact = postTier < 3U ?
        (1.0f-smoothstep(SHADOW_CONTACT_HEIGHT_START,SHADOW_CONTACT_HEIGHT_END,cameraWorldHeight)) *
        smoothstep(.08f,.55f,daylight) * (1.0f-saturate(nightFactor)) *
        (1.0f-.55f*weatherWetness()) : 0.0f;
    const float contactStrength = .22f * (1.0f+SHADOW_CONTACT_STRENGTH*nearContact);
    return broad*(1-min(.50f,contact*aoStrength*(contactStrength*8.0f/float(tapCount))*microFade*surface.w));
}

float3 applyAmbientVisibility(float3 color,float visibility) {
    const float ao=max(clamp(detailResponse.x,0,.75f),visibility);
    // Bounded radiance proxy until diffuse and emissive have separate buffers.
    // Pale concrete and painted equipment used to reject almost all AO solely
    // because their lit radiance was high. Retain a bounded contact component
    // on bright receivers; the depth/normal guides above still prevent halos.
    const float brightnessProtection=smoothstep(.45f,1.2f,max(color.r,max(color.g,color.b)));
    const float aoWeight=.82f*(1-.72f*brightnessProtection);
    color*=lerp(1.0f,ao,aoWeight);
    return color;
}

float3 applyAmbientOcclusion(float2 uv,float depth,float3 color) {
    return applyAmbientVisibility(color,resolvedAmbientOcclusion(uv,depth));
}

float3 applyOverviewOcclusion(float2 uv,float depth,float3 color) {
    if(depth>=.999999f||aoStrength<=0) return color;
    const float4 guide=ambientOcclusion.SampleLevel(linearClamp,uv,0);
    const float z=linearViewDepth(depth);
    // Refuse contact shadows from another depth layer at a silhouette.
    const float support=1-smoothstep(.035f,.17f,abs(guide.y-z)/max(1.f,z*.025f));
    return applyAmbientVisibility(color,lerp(1.f,guide.x,support));
}

float3 acesFilm(float3 color) {
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((color * (a * color + b)) / (color * (c * color + d) + e));
}

float2 previousFrameUv(float2 uv, float depth, out bool valid) {
    float4 currentRelative = float4(lakeSourceWorld(uv, depth), 1.0f);
    currentRelative.xz += cameraOriginDeltaXZ;
    const float4 clip = float4(dot(previousClipRow0, currentRelative),
        dot(previousClipRow1, currentRelative), dot(previousClipRow2, currentRelative),
        dot(previousClipRow3, currentRelative));
    const float2 previousUv = float2(.5f, .5f) + clip.xy / max(abs(clip.w), 1.0e-5f) * float2(.5f, -.5f);
    valid = clip.w > 0.0f && all(previousUv >= 0.0f) && all(previousUv <= 1.0f);
    return previousUv;
}

struct DlaaInputs {
    float4 color : SV_TARGET0;
    float2 motion : SV_TARGET1;
    float depth : SV_TARGET2;
    float reactive : SV_TARGET3;
};

DlaaInputs dlaaInputsPS(FullscreenOutput input) {
    DlaaInputs result;
    const int2 pixel = int2(input.position.xy);
    result.depth = sceneDepth.Load(int3(pixel, 0));
    const float3 raw = max(0.0f, hdrScene.Load(int3(pixel, 0)).rgb);
    float3 inputColor = applyAmbientOcclusion(input.uv, result.depth, raw);
    if (result.depth >= .999999f) {
        // The composite pass used to replace every sky-depth pixel with the sky colour *after*
        // DLAA, deciding per pixel from the jittered depth. Skyline and horizon contour pixels
        // flipped between sky and geometry with the 8-phase jitter and crawled. Compose the sky
        // here instead so DLAA anti-aliases the real contour.
        const float4 sceneSample = hdrScene.Load(int3(pixel, 0));
        const float skyCoverage = saturate(sceneSample.a);
#ifdef METROPLEX_CLOUD_VOLUME_LUT
        const float3 skyColor = visibleSkyFromCloudLut(skyRayUnjittered(input.uv), input.uv);
#else
        const float3 skyColor = atmosphericSky(skyRayUnjittered(input.uv), true);
#endif
        inputColor = skyCoverage > .0001f ?
            max(0.0f, sceneSample.rgb - sceneClearColor.rgb * (1 - skyCoverage)) + skyColor * (1 - skyCoverage) :
            skyColor;
    }
    // Aerial perspective belongs here too: the composite pass decided per pixel from the
    // jittered depth whether to apply it, so a contour pixel flashed between hazed and raw
    // colour (a dark horizon line) on every jitter phase.
    if (result.depth < .999999f && (cinemaEnabled() || atmosphericStrengthValue() > 0.0f || weatherWetness() > 0.0f)) {
        const float3 hazeViewPosition = reconstructViewPosition(input.uv, result.depth);
        const float hazePath = cinematicCamera.w >= 2.0f ? linearViewDepth(result.depth) : length(hazeViewPosition);
        const float4 hazeClip = float4(input.uv.x * 2 - 1, 1 - input.uv.y * 2, result.depth, 1);
        float4 hazeWorld = float4(dot(currentInverseRow0, hazeClip), dot(currentInverseRow1, hazeClip),
            dot(currentInverseRow2, hazeClip), dot(currentInverseRow3, hazeClip));
        hazeWorld /= hazeWorld.w;
        const float3 hazeRay = skyRay(input.uv);
        inputColor = sceneAtmosphere(inputColor, input.uv, hazeWorld.xyz, hazeRay, hazePath,
            hazeWorld.y - hazeRay.y * hazePath);
    }
    result.color = float4(inputColor, 1.0f);
    bool valid;
    float2 previous = previousFrameUv(input.uv, result.depth, valid);
    valid = valid && motionTuning.y > 0.5f;
    const int2 last = int2(round(1.0f / inverseFullResolution)) - 1;
    const bool skyPixel = result.depth >= .999999f;
    // Sky has no depth, so reproject its view ray at a far distance (the same method as
    // the cloud LUT history). Zero motion there made skyline and horizon contours,
    // whose neighbours are sky, lose their temporal history and crawl with the jitter.
    bool skyNearGeometry = false;
    if (skyPixel && motionTuning.y > 0.5f) {
        [unroll] for (int sy = -1; sy <= 1; ++sy)
            [unroll] for (int sx = -1; sx <= 1; ++sx)
                skyNearGeometry = skyNearGeometry ||
                    sceneDepth.Load(int3(clamp(pixel + int2(sx,sy), 0, last), 0)) < .999999f;
        const float3 skyDirection = skyRay(input.uv);
        const float3 eyeRel = atmosphereEye.xyz - float3(cinematicCamera.x, 0.0f, cinematicCamera.y);
        const float4 prevRel = float4(eyeRel.x + skyDirection.x * 50000.0f + cameraOriginDeltaXZ.x,
            eyeRel.y + skyDirection.y * 50000.0f,
            eyeRel.z + skyDirection.z * 50000.0f + cameraOriginDeltaXZ.y, 1.0f);
        const float4 prevClip = float4(dot(previousClipRow0, prevRel), dot(previousClipRow1, prevRel),
            dot(previousClipRow2, prevRel), dot(previousClipRow3, prevRel));
        if (prevClip.w > 1.0e-4f) {
            const float2 skyPreviousUv = float2(.5f, .5f) + prevClip.xy / prevClip.w * float2(.5f, -.5f);
            if (all(skyPreviousUv >= 0.0f) && all(skyPreviousUv <= 1.0f)) {
                previous = skyPreviousUv;
                valid = true;
            }
        }
    }
    // Open sky keeps its reactive flag (drifting clouds); sky touching geometry follows history.
    bool reactive = !valid || (skyPixel && !skyNearGeometry);
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            reactive = reactive || (temporalReactiveStencil.Load(
                int3(clamp(pixel + int2(x,y), 0, last), 0)).y & 16U) != 0U;
    // The previous projection is unjittered. Remove the current raster
    // offset from the current pixel before computing current-to-previous motion.
    result.motion = valid ? (previous - input.uv + motionTuning.zw) / inverseFullResolution : 0.0f;
    result.reactive = reactive ? 1.0f : 0.0f;
    return result;
}

float4 temporalResolvePS(FullscreenOutput input) : SV_TARGET {
    const float depth = loadSceneDepth(input.uv);
    const int2 reactivePixel=int2(input.uv / inverseFullResolution);
    bool movingSurface=false;
    [branch] if (temporalBlend>0.0f) {
        // Include the filter footprint around silhouettes. Otherwise a static
        // receiver just beside a moving body can retain its old edge colour.
        [unroll] for(int y=-1;y<=1;++y) [unroll] for(int x=-1;x<=1;++x)
            movingSurface=movingSurface ||
                (temporalReactiveStencil.Load(int3(reactivePixel+int2(x,y),0)).y & 16U)!=0U;
    }
    const float encodedDepth = (movingSurface ? -1.0f : 1.0f)*log2(1.0f + max(0.0f, linearViewDepth(depth)));
    const float3 raw = max(0.0f, hdrScene.SampleLevel(linearClamp, input.uv, 0.0f).rgb);
    const float3 current = applyAmbientOcclusion(input.uv,depth,raw);
    // AO belongs before AA, not painted back over already-antialiased edges.
    // Use the current pixel's occlusion for the local clamp; disocclusion and
    // variance clamping still reject old geometry, without 9 full AO resolves.
    const float3 localVisibility=current/max(raw,1.e-6f);
    if (movingSurface || temporalBlend <= 0.0f || historyValid < 0.5f)
        return float4(current, encodedDepth);

    const float2 ndc = float2(input.uv.x * 2.0f - 1.0f,
        1.0f - input.uv.y * 2.0f);
    const float4 currentClip = float4(ndc, depth, 1.0f);
    float4 currentRelative = float4(dot(currentInverseRow0, currentClip),
        dot(currentInverseRow1, currentClip), dot(currentInverseRow2, currentClip),
        dot(currentInverseRow3, currentClip));
    currentRelative /= max(abs(currentRelative.w), 1.0e-5f);
    currentRelative.xz += cameraOriginDeltaXZ;
    const float4 previousClip = float4(dot(previousClipRow0, currentRelative),
        dot(previousClipRow1, currentRelative), dot(previousClipRow2, currentRelative),
        dot(previousClipRow3, currentRelative));
    const float2 previousNdc = previousClip.xy / max(abs(previousClip.w), 1.0e-5f);
    const float2 previousUv = float2(previousNdc.x * 0.5f + 0.5f,
        0.5f - previousNdc.y * 0.5f);
    const bool validUv = previousClip.w > 0.0f && all(previousUv >= 0.001f) &&
        all(previousUv <= 0.999f);
    if (!validUv) return float4(current, encodedDepth);

    float3 neighborhoodMin = current;
    float3 neighborhoodMax = current;
    float3 neighborhoodSum = current;
    float3 neighborhoodSquareSum = current * current;
    static const float2 clampDirections[8] = {
        float2(-1.0f, 0.0f), float2(1.0f, 0.0f),
        float2(0.0f, -1.0f), float2(0.0f, 1.0f),
        float2(-1.0f, -1.0f), float2(1.0f, -1.0f),
        float2(-1.0f, 1.0f), float2(1.0f, 1.0f)
    };
    float depthMinimum = depth;
    float depthMaximum = depth;
    [unroll] for (uint index = 0U; index < 8U; ++index) {
        const float2 sampleUv = input.uv + clampDirections[index] * inverseFullResolution;
        const float3 sampleColor = max(0.0f,
            hdrScene.SampleLevel(linearClamp, sampleUv, 0.0f).rgb)*localVisibility;
        neighborhoodMin = min(neighborhoodMin, sampleColor);
        neighborhoodMax = max(neighborhoodMax, sampleColor);
        neighborhoodSum += sampleColor;
        neighborhoodSquareSum += sampleColor * sampleColor;
        const float sampleDepth = sceneDepth.SampleLevel(linearClamp, sampleUv, 0.0f);
        depthMinimum = min(depthMinimum, sampleDepth);
        depthMaximum = max(depthMaximum, sampleDepth);
    }
    // History must stay inside the current image's actual colour population.
    // An unconditional +/-0.012 HDR allowance retained a different mean on
    // resident terrain pages indefinitely, even while the current surface
    // was smooth. Use a 3x3 variance box with no fixed radiance expansion.
    const float3 neighborhoodMean = neighborhoodSum / 9.0f;
    const float3 neighborhoodSigma = sqrt(max(0.0f,
        neighborhoodSquareSum / 9.0f - neighborhoodMean * neighborhoodMean));
    const float3 historyMinimum = max(neighborhoodMin,
        neighborhoodMean - neighborhoodSigma * 1.25f);
    const float3 historyMaximum = min(neighborhoodMax,
        neighborhoodMean + neighborhoodSigma * 1.25f);
    uint historyWidth, historyHeight;
    temporalHistory.GetDimensions(historyWidth, historyHeight);
    const int2 historyPixel = clamp(int2(previousUv * float2(historyWidth,historyHeight)),
        int2(0,0), int2(historyWidth-1,historyHeight-1));
    const float4 oldSample = temporalHistory.Load(int3(historyPixel,0));
    const float4 oldDepths=temporalHistory.GatherAlpha(linearClamp,previousUv);
    if (any(oldDepths<0.0f)) return float4(current,encodedDepth);
    const float previousDepth = exp2(oldSample.a)-1.0f;
    // Clip W is linear view depth in perspective. Orthographic reprojection
    // has W=1; its clip Z uses the saved previous affine depth mapping.
    const float expectedDepth = POST_ORTHOGRAPHIC ?
        (previousClip.z / max(abs(previousClip.w),1.e-5f))*detailResponse.z+detailResponse.w : previousClip.w;
    const float tolerance = max(.04f, abs(expectedDepth)*.004f);
    if (abs(previousDepth-expectedDepth)>tolerance) return float4(current,encodedDepth);
    const float3 rawHistory = max(0.0f, temporalHistory.SampleLevel(linearClamp, previousUv, 0.0f).rgb);
    float3 history = rawHistory;
    history = clamp(history, historyMinimum, historyMaximum);

    const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);
    const float currentLuma = dot(current, lumaWeights);
    const float historyLuma = dot(rawHistory, lumaWeights);
    const float reactive = saturate(abs(currentLuma - historyLuma) /
        max(0.06f, max(currentLuma, historyLuma) * 0.32f));
    const float depthEdge = saturate((depthMaximum - depthMinimum) * 1800.0f);
    const float historyWeight = temporalBlend * (1.0f - reactive * 0.82f) *
        (1.0f - depthEdge * 0.38f);
    return float4(lerp(current, history, historyWeight), encodedDepth);
}

static const float3 SKY_FORWARD_AIR = float3(.95f,.36f,.16f);
static const float3 NIGHT_CITY_AIR = float3(.075f,.034f,.019f);
static const float NIGHT_CITY_AIR_STRENGTH = .18f;
static const float NIGHT_BLOOM_THRESHOLD = .58f;
static const float NIGHT_BLOOM_BROAD_STRENGTH = .28f;

float4 bloomExtractPS(FullscreenOutput input) : SV_TARGET {
    if (visualTuning0.x <= 0.0f) return 0.0f;
    const float2 offset = inverseFullResolution * 0.55f;
    const float3 color = (
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, offset.y), 0.0f).rgb) * 0.25f;
    const float peak = max(color.r, max(color.g, color.b));
    // Extract only excess HDR radiance: white pavement must not become fog.
    // Apply the day/night response once in composition, so dusk emission is
    // not attenuated twice and daytime lamps can still produce a small halo.
    const float threshold = lerp(0.95f, NIGHT_BLOOM_THRESHOLD, saturate(nightFactor)) *
        clamp(bloomShape.x, .5f, 2.0f);
    const float knee = lerp(.52f,.34f,saturate(nightFactor)) * clamp(bloomShape.y, .1f, 2.0f);
    float soft = clamp(peak - threshold + knee, 0.0f, 2.0f * knee);
    soft = soft * soft / (4.0f * knee);
    const float contribution = max(peak - threshold, soft) / max(peak, 0.0001f);
    return float4(max(0.0f, color) * contribution, 1.0f);
}

float eveningBloomWeight() {
    // Match the window-source envelope; the solar clock excludes dawn.
    return smoothstep(.35f,.70f,nightFactor)*(1.0f-smoothstep(.90f,1.0f,nightFactor))*
        smoothstep(.45f,.55f,skySunDirection.w);
}

float4 bloomDownsamplePS(FullscreenOutput input) : SV_TARGET {
    const float2 texel = inverseBloomHalfResolution * clamp(bloomShape.z, .25f, 2.0f) *
        lerp(1.0f,3.5f,saturate(nightFactor))*lerp(1.0f,.65f,eveningBloomWeight());
    // Low post budgets use a normalized five-tap cross; High keeps the
    // existing nine-tap kernel. No extra render target or full-resolution pass.
    if (postQualityTier() >= 2U && bloomShape.w > .5f) {
        float3 low = bloomHalf.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        low += bloomHalf.SampleLevel(linearClamp, input.uv + float2(-texel.x, 0), 0.0f).rgb;
        low += bloomHalf.SampleLevel(linearClamp, input.uv + float2(texel.x, 0), 0.0f).rgb;
        low += bloomHalf.SampleLevel(linearClamp, input.uv + float2(0, -texel.y), 0.0f).rgb;
        low += bloomHalf.SampleLevel(linearClamp, input.uv + float2(0, texel.y), 0.0f).rgb;
        return float4(low * .2f, 1.0f);
    }
    float3 color = bloomHalf.SampleLevel(linearClamp, input.uv, 0.0f).rgb * 0.20f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(-texel.x, 0.0f), 0.0f).rgb * 0.12f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(texel.x, 0.0f), 0.0f).rgb * 0.12f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(0.0f, -texel.y), 0.0f).rgb * 0.12f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(0.0f, texel.y), 0.0f).rgb * 0.12f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(-texel.x, -texel.y), 0.0f).rgb * 0.08f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(texel.x, -texel.y), 0.0f).rgb * 0.08f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(-texel.x, texel.y), 0.0f).rgb * 0.08f;
    color += bloomHalf.SampleLevel(linearClamp, input.uv + float2(texel.x, texel.y), 0.0f).rgb * 0.08f;
    return float4(color, 1.0f);
}


// FSR 1 style edge-adaptive upscaling (EASU) of the HDR scene, evaluated in a
// compressed domain so bright sky and lamps do not ring. The 12-tap footprint,
// direction/length estimate and windowed Lanczos approximation follow AMD's
// published FSR 1 algorithm; the result is clamped to the four nearest texels.
// A light, range-limited sharpen (RCAS-like) uses bilinear neighbours.
float3 easuCompress(float3 c) {
    c = max(c, 0.0f);
    return c / (1.0f + max(c.r, max(c.g, c.b)));
}
float3 easuExpand(float3 c) {
    c = max(c, 0.0f);
    return c / max(1.0f - max(c.r, max(c.g, c.b)), 1.0e-3f);
}
float easuLuma(float3 c) { return c.b * 0.5f + (c.r * 0.5f + c.g); }
void easuSet(inout float2 dir, inout float len, float2 pp, bool biS, bool biT, bool biU, bool biV,
    float lA, float lB, float lC, float lD, float lE) {
    float w = 0.0f;
    if (biS) w = (1.0f - pp.x) * (1.0f - pp.y);
    if (biT) w = pp.x * (1.0f - pp.y);
    if (biU) w = (1.0f - pp.x) * pp.y;
    if (biV) w = pp.x * pp.y;
    const float dc = lD - lC, cb = lC - lB;
    float lenX = max(abs(dc), abs(cb));
    lenX = lenX > 1.0e-6f ? 1.0f / lenX : 0.0f;
    const float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = saturate(abs(dirX) * lenX);
    lenX *= lenX;
    len += lenX * w;
    const float ec = lE - lC, ca = lC - lA;
    float lenY = max(abs(ec), abs(ca));
    lenY = lenY > 1.0e-6f ? 1.0f / lenY : 0.0f;
    const float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = saturate(abs(dirY) * lenY);
    lenY *= lenY;
    len += lenY * w;
}
void easuTap(inout float3 accumulation, inout float weightSum, float2 offset, float2 dir, float2 len,
    float lob, float clp, float3 color) {
    float2 v;
    v.x = offset.x * dir.x + offset.y * dir.y;
    v.y = offset.x * (-dir.y) + offset.y * dir.x;
    v *= len;
    float d2 = min(v.x * v.x + v.y * v.y, clp);
    float wB = 0.4f * d2 - 1.0f;
    float wA = lob * d2 - 1.0f;
    wB *= wB;
    wA *= wA;
    wB = 1.5625f * wB - 0.5625f;
    const float w = wB * wA;
    accumulation += color * w;
    weightSum += w;
}
float3 easuLoad(int2 base, int2 offset, int2 size) {
    return easuCompress(temporalCurrent.Load(int3(clamp(base + offset, int2(0, 0), size - 1), 0)).rgb);
}
float3 fsrScene(float2 uv) {
    uint width, height;
    temporalCurrent.GetDimensions(width, height);
    const int2 size = int2(width, height);
    float2 pp = uv * float2(size) - 0.5f;
    const float2 fp = floor(pp);
    pp -= fp;
    const int2 base = int2(fp);
    const float3 b = easuLoad(base, int2(0, -1), size), c = easuLoad(base, int2(1, -1), size);
    const float3 e = easuLoad(base, int2(-1, 0), size), f = easuLoad(base, int2(0, 0), size);
    const float3 g = easuLoad(base, int2(1, 0), size), h = easuLoad(base, int2(2, 0), size);
    const float3 i = easuLoad(base, int2(-1, 1), size), j = easuLoad(base, int2(0, 1), size);
    const float3 k = easuLoad(base, int2(1, 1), size), l = easuLoad(base, int2(2, 1), size);
    const float3 n = easuLoad(base, int2(0, 2), size), o = easuLoad(base, int2(1, 2), size);
    const float lB = easuLuma(b), lC = easuLuma(c), lE = easuLuma(e), lF = easuLuma(f), lG = easuLuma(g),
        lH = easuLuma(h), lI = easuLuma(i), lJ = easuLuma(j), lK = easuLuma(k), lL = easuLuma(l),
        lN = easuLuma(n), lO = easuLuma(o);
    float2 dir = 0.0f;
    float len = 0.0f;
    easuSet(dir, len, pp, true, false, false, false, lB, lE, lF, lG, lJ);
    easuSet(dir, len, pp, false, true, false, false, lC, lF, lG, lH, lK);
    easuSet(dir, len, pp, false, false, true, false, lF, lI, lJ, lK, lN);
    easuSet(dir, len, pp, false, false, false, true, lG, lJ, lK, lL, lO);
    const float2 dir2 = dir * dir;
    float dirR = dir2.x + dir2.y;
    const bool zero = dirR < (1.0f / 32768.0f);
    dirR = zero ? 1.0f : rsqrt(dirR);
    dir.x = zero ? 1.0f : dir.x;
    dir *= dirR;
    len = len * 0.5f;
    len *= len;
    const float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
    const float2 len2 = float2(1.0f + (stretch - 1.0f) * len, 1.0f - 0.5f * len);
    const float lob = 0.5f - 0.29f * len;
    const float clp = 1.0f / lob;
    const float3 min4 = min(min(f, g), min(j, k));
    const float3 max4 = max(max(f, g), max(j, k));
    float3 accumulation = 0.0f;
    float weightSum = 0.0f;
    easuTap(accumulation, weightSum, float2(0.0f, -1.0f) - pp, dir, len2, lob, clp, b);
    easuTap(accumulation, weightSum, float2(1.0f, -1.0f) - pp, dir, len2, lob, clp, c);
    easuTap(accumulation, weightSum, float2(-1.0f, 0.0f) - pp, dir, len2, lob, clp, e);
    easuTap(accumulation, weightSum, float2(0.0f, 0.0f) - pp, dir, len2, lob, clp, f);
    easuTap(accumulation, weightSum, float2(1.0f, 0.0f) - pp, dir, len2, lob, clp, g);
    easuTap(accumulation, weightSum, float2(2.0f, 0.0f) - pp, dir, len2, lob, clp, h);
    easuTap(accumulation, weightSum, float2(-1.0f, 1.0f) - pp, dir, len2, lob, clp, i);
    easuTap(accumulation, weightSum, float2(0.0f, 1.0f) - pp, dir, len2, lob, clp, j);
    easuTap(accumulation, weightSum, float2(1.0f, 1.0f) - pp, dir, len2, lob, clp, k);
    easuTap(accumulation, weightSum, float2(2.0f, 1.0f) - pp, dir, len2, lob, clp, l);
    easuTap(accumulation, weightSum, float2(0.0f, 2.0f) - pp, dir, len2, lob, clp, n);
    easuTap(accumulation, weightSum, float2(1.0f, 2.0f) - pp, dir, len2, lob, clp, o);
    float3 result = min(max4, max(min4, accumulation / max(weightSum, 1.0e-4f)));
    // Range-limited sharpen against the four bilinear neighbours at output-pixel spacing.
    const float sharpness = captureSample.w;
    if (sharpness > 0.0f) {
        const float3 north = easuCompress(temporalCurrent.SampleLevel(linearClamp,
            uv + float2(0.0f, -inverseFullResolution.y), 0.0f).rgb);
        const float3 south = easuCompress(temporalCurrent.SampleLevel(linearClamp,
            uv + float2(0.0f, inverseFullResolution.y), 0.0f).rgb);
        const float3 west = easuCompress(temporalCurrent.SampleLevel(linearClamp,
            uv + float2(-inverseFullResolution.x, 0.0f), 0.0f).rgb);
        const float3 east = easuCompress(temporalCurrent.SampleLevel(linearClamp,
            uv + float2(inverseFullResolution.x, 0.0f), 0.0f).rgb);
        const float3 average = (north + south + west + east) * 0.25f;
        const float3 lowest = min(result, min(min(north, south), min(west, east)));
        const float3 highest = max(result, max(max(north, south), max(west, east)));
        result = clamp(result + (result - average) * (sharpness * 0.8f), lowest, highest);
    }
    return easuExpand(result);
}

float3 fxaaScene(float2 uv) {
    [branch] if (aaTuning.x > 0.5f || postQualityTier() >= 3U) return max(0.0f, temporalCurrent.SampleLevel(linearClamp, uv, 0).rgb);
    [branch] if (captureSample.z > 0.5f) return fsrScene(uv);
    const float3 center = max(0.0f, temporalCurrent.SampleLevel(linearClamp, uv, 0.0f).rgb);
    const float3 north = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv + float2(0.0f, -inverseFullResolution.y), 0.0f).rgb);
    const float3 south = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv + float2(0.0f, inverseFullResolution.y), 0.0f).rgb);
    const float3 west = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv + float2(-inverseFullResolution.x, 0.0f), 0.0f).rgb);
    const float3 east = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv + float2(inverseFullResolution.x, 0.0f), 0.0f).rgb);
    const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);
    const float centerLuma = dot(center, lumaWeights);
    const float northLuma = dot(north, lumaWeights);
    const float southLuma = dot(south, lumaWeights);
    const float westLuma = dot(west, lumaWeights);
    const float eastLuma = dot(east, lumaWeights);
    const float minimumLuma = min(centerLuma,
        min(min(northLuma, southLuma), min(westLuma, eastLuma)));
    const float maximumLuma = max(centerLuma,
        max(max(northLuma, southLuma), max(westLuma, eastLuma)));
    const float range = maximumLuma - minimumLuma;
    // Avoid softening facade photographs and pavement when there is no real
    // silhouette edge. The threshold is relative in bright HDR windows and
    // absolute in dark scenes.
    if (range < max(0.025f, maximumLuma * 0.105f)) return center;
    const float horizontalEdge = abs(northLuma - southLuma);
    const float verticalEdge = abs(westLuma - eastLuma);
    const bool horizontal = horizontalEdge >= verticalEdge;
    const float2 direction = horizontal ? float2(inverseFullResolution.x, 0.0f) :
        float2(0.0f, inverseFullResolution.y);
    const float3 first = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv - direction * 0.55f, 0.0f).rgb);
    const float3 second = max(0.0f, temporalCurrent.SampleLevel(linearClamp,
        uv + direction * 0.55f, 0.0f).rgb);
    const float edgeStrength = saturate((range - max(0.025f, maximumLuma * 0.105f)) /
        max(range, 1.0e-4f));
    return lerp(center, (first + second) * 0.5f, edgeStrength * 0.72f);
}

// Aerial perspective compresses distant facade contrast without sampling
// neighbours: silhouettes and the size of the city remain sharp. Keep the
// camera's focal district clear, independently of cursor/lens focus.
float3 metropolisAerialColor(float3 color, float depth, float cameraDistance,
    float3 airColor, float dayAmount, float enabled) {
    const float distanceBeyondDistrict = max(0.0f, depth - max(450.0f, cameraDistance + 160.0f));
    const float amount = (1.0f - exp(-distanceBeyondDistrict * 0.00065f)) *
        0.46f * smoothstep(0.08f, 0.45f, dayAmount) * enabled;
    const float luma = dot(color, float3(.2126f,.7152f,.0722f));
    const float airLuma = max(.001f,dot(airColor,float3(.2126f,.7152f,.0722f)));
    // Avoid turning sunset streets into a bright salmon-coloured fog bank.
    airColor *= clamp(airLuma,.10f,.24f) / airLuma;
    airColor = lerp(dot(airColor,float3(.2126f,.7152f,.0722f)).xxx,airColor,.35f);
    color = lerp(color,luma.xxx,amount*.45f);
    return lerp(color,airColor,amount);
}

float3 calmMetropolisShadows(float3 color, float dayAmount) {
    const float luma = dot(color,float3(.2126f,.7152f,.0722f));
    const float coolExcess = smoothstep(.01f,.10f,color.b-color.r);
    const float shadow = 1.0f-smoothstep(.16f,.48f,luma);
    // Neutralize only cool shadow chroma. Warm lit facades and night lights
    // are deliberately preserved, including with the photo grade enabled.
    return lerp(color,luma.xxx,coolExcess*shadow*.58f*smoothstep(.08f,.35f,dayAmount));
}

// Assemble all scene-space effects BEFORE the lens; no sharp AO, fog or sky
// may be restored on top of a defocused silhouette.
float localLampDepthSoftness(float receiverDistance) {
    // Depth uncertainty is separate from area-light softness. Keep this small;
    // the five physical emitter samples below move the shadow silhouette.
    return .28f+min(.32f,max(0.0f,receiverDistance)*.016f);
}

float localLampOcclusionVisibility(float maximumOcclusion,float continuousSupport) {
    // A lone depth-layer hit is commonly a silhouette, cable or disocclusion.
    // Two or more adjacent ray samples retain real building shadows. Apply
    // the resulting visibility once; multiplying eight estimates made almost
    // every accepted blocker binary-black.
    const float confidence=smoothstep(.75f,2.5f,continuousSupport);
    return 1.0f-saturate(maximumOcclusion)*confidence*.92f;
}

// HDR alpha >= 2 is reserved for opaque water. Trace in view space against
// the final depth buffer so both resident and overview water can reflect the
// same visible hills, trees and buildings. The material shader remains the
// stable sky/bed fallback for off-screen or occluded rays.
float3 waterPlanarReflection(float2 uv,float3 baseColor,out float confidence) {
    confidence=0;
    if(lakeReflectionPlane.y<.5f || visualTuning0.z<=.001f) return baseColor;
    const float depth=sceneDepth.SampleLevel(linearClamp,uv,0);
    const float3 receiver=lakeSourceWorld(uv,depth);
    if(abs(receiver.y-lakeReflectionPlane.x)>.75f ||
        any(receiver.xz<lakeReflectionBounds.xy) || any(receiver.xz>lakeReflectionBounds.zw)) return baseColor;
    const float2 texel=inverseFullResolution*2.0f;
    const float3 ripple=waterGradientNoiseDerivative((receiver.xz+cinematicCamera.xy)*.035f+
        float2(.021f,-.013f)*cinematicCamera.z);
    const float2 reflectionUv=uv+ripple.yz*inverseFullResolution*(2.0f*visualTuning1.x);
    float4 reflection=0;
    // Source geometry needs contiguous support. A lone reflected leaf/depth
    // crossing cannot turn into the detached black dots of a sparse ray hit.
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x) {
        const float weight=(x==0?2.0f:1.0f)*(y==0?2.0f:1.0f);
        reflection+=lakeReflection.SampleLevel(linearClamp,reflectionUv+texel*float2(x,y)*1.25f,0)*weight;
    }
    reflection/=16.0f;
    confidence=smoothstep(.30f,.85f,reflection.a);
    const float fresnel=.0204f+.9796f*pow(1.0f-saturate(abs(skyRay(uv).y)),5.0f);
    const float3 radiance=reflection.rgb/max(reflection.a,.001f);
    return lerp(baseColor,radiance,saturate(fresnel*confidence*visualTuning0.z));
}
float3 waterCachedSky(float2 uv,float3 baseColor) {
#ifdef METROPLEX_CLOUD_VOLUME_LUT
    if(visualTuning2.w>.5f) {
        const float coefficient=saturate(hdrScene.SampleLevel(linearClamp,uv,0).a-2.0f);
        if(coefficient>.0001f) {
            const float3 reflected=reflect(skyRay(uv),float3(0,1,0));
            const float3 cache=cinemaWaterSkyCacheProjection(reflected,currentClipRow0,
                currentClipRow1,currentClipRow3,1.0f);
            if(cache.z>0.0f) {
                const float3 receiver=lakeSourceWorld(uv,sceneDepth.SampleLevel(linearClamp,uv,0));
                const float3 ripple=waterGradientNoiseDerivative((receiver.xz+cinematicCamera.xy)*.035f+
                    float2(.021f,-.013f)*cinematicCamera.z);
                const float2 sampleUv=clamp(cache.xy-motionTuning.zw+ripple.yz*inverseFullResolution*
                    (2.0f*visualTuning1.x),.001f.xx,.999f.xx);
                baseColor+=visibleSkyFromCloudLut(reflected,sampleUv)*coefficient;
            }
        }
    }
#endif
    return baseColor;
}
float3 waterScreenReflection(float2 uv,float3 p,float3 baseColor) {
    baseColor=waterCachedSky(uv,baseColor);
    // The receiver fade below is exactly zero beyond 420 m. Reject before
    // marching so large distant lakes/oceans use only their analytic fallback.
    if (visualTuning0.z <= .001f || postQualityTier() >= 3U || p.z>=420.0f)
        return baseColor;
    const uint postTier=postQualityTier();
    const uint marchCount=postTier==0U?44U:postTier==1U?30U:18U;
    const uint refineCount=postTier==0U?8U:postTier==1U?5U:3U;
    const float4 clip=float4(uv.x*2.0f-1.0f,1.0f-uv.y*2.0f,
        sceneDepth.SampleLevel(linearClamp,uv,0),1.0f);
    const float4 world=float4(dot(currentInverseRow0,clip),
        dot(currentInverseRow1,clip),dot(currentInverseRow2,clip),
        dot(currentInverseRow3,clip));
    const float3 incoming=skyRay(uv);
    // The water geometry is planar. Trace that exact plane: even a small
    // normal perturbation steers a multi-kilometre ray between bank and sky.
    const float3 reflectedWorld=reflect(incoming,float3(0,1,0));
    const float3 right=normalize(float3(currentInverseRow0.x,
        currentInverseRow1.x,currentInverseRow2.x));
    const float3 up=normalize(float3(currentInverseRow0.y,
        currentInverseRow1.y,currentInverseRow2.y));
    const float3 forward=normalize(cross(right,up));
    const float3 direction=float3(dot(reflectedWorld,right),
        dot(reflectedWorld,up),dot(reflectedWorld,forward));
    const float3 normal=float3(right.y,up.y,forward.y);
    const float fresnel=.0204f+.9796f*pow(1.0f-
        saturate(-incoming.y),5.0f);
    float previousDelta=-1.0f;
    float previousTravel=0.0f;
    [loop] for(uint step=1U;step<=marchCount;++step) {
        const float travel=4.0f*float(step*step);
        const float3 q=p+normal*.16f+direction*travel;
        if(q.z<=.2f) break;
        const float2 sampleUv=float2(.5f+q.x/(2.0f*q.z*tanHalfFov*aspectRatio),
            .5f-q.y/(2.0f*q.z*tanHalfFov));
        if(any(sampleUv<.002f)||any(sampleUv>.998f)) break;
        const float hitDepth=sceneDepth.SampleLevel(linearClamp,sampleUv,0);
        if(hitDepth>=.999999f) {
            previousDelta=-1.0f;
            previousTravel=travel;
            continue;
        }
        const float delta=q.z-linearViewDepth(hitDepth);
        const float thickness=max(1.5f,(travel-previousTravel)*1.35f);
        if(delta>0.0f && previousDelta<=0.0f && delta<thickness) {
            if(hdrScene.SampleLevel(linearClamp,sampleUv,0).a>=2.0f) {
                previousDelta=-1.0f;
                previousTravel=travel;
                continue;
            }
            // Coarse marching may span tens of metres at range. Refine the
            // sign crossing, then require contact with the visible depth;
            // otherwise a steep bank can cast a floating dark reflection.
            float low=previousTravel;
            float high=travel;
            float2 contactUv=sampleUv;
            float contactDelta=delta;
            float contactViewZ=q.z;
            [loop] for(uint refine=0U;refine<refineCount;++refine) {
                const float midpoint=(low+high)*.5f;
                const float3 m=p+normal*.16f+direction*midpoint;
                if(m.z<=.2f) {low=midpoint;continue;}
                const float2 mUv=float2(.5f+m.x/(2.0f*m.z*tanHalfFov*aspectRatio),
                    .5f-m.y/(2.0f*m.z*tanHalfFov));
                if(any(mUv<.002f)||any(mUv>.998f)) {low=midpoint;continue;}
                const float mDepth=sceneDepth.SampleLevel(linearClamp,mUv,0);
                if(mDepth>=.999999f ||
                    hdrScene.SampleLevel(linearClamp,mUv,0).a>=2.0f) {
                    low=midpoint;continue;
                }
                const float mDelta=m.z-linearViewDepth(mDepth);
                if(mDelta>0.0f) {
                    high=midpoint;
                    contactUv=mUv;
                    contactDelta=mDelta;
                    contactViewZ=m.z;
                } else low=midpoint;
            }
            if(contactDelta>max(2.0f,contactViewZ*.002f) ||
                hdrScene.SampleLevel(linearClamp,contactUv,0).a>=2.0f) {
                previousDelta=delta;
                previousTravel=travel;
                continue;
            }
            const float border=min(min(contactUv.x,1.0f-contactUv.x),
                min(contactUv.y,1.0f-contactUv.y));
            const float contactTolerance=max(2.0f,contactViewZ*.002f);
            const float contactConfidence=1.0f-smoothstep(
                contactTolerance*.2f,contactTolerance,contactDelta);
            // Distant screen-space hits lack the off-screen shoreline and
            // depth detail needed to hold a stable reflection. Fade to the
            // material's sky/bed fallback before tree silhouettes become
            // bright broken columns along a low-angle river bank.
            const float receiverFade=1.0f-smoothstep(180.0f,420.0f,p.z);
            const float confidence=smoothstep(.002f,.07f,border)*
                (1.0f-smoothstep(1200.0f,3000.0f,high))*
                contactConfidence*receiverFade;
            if (confidence<=.001f) return baseColor;
            // Reintroduce a small wave distortion only when sampling the
            // accepted radiance. Validate the shifted texel so it cannot jump
            // across a silhouette or back onto water.
            const float2 worldXZ=world.xz/max(world.w,1.e-6f)+cinematicCamera.xy;
            const float3 waveNormal=cinemaWaterNormal(worldXZ,cinematicCamera.z,
                visualTuning1.x,3U-postTier,.45f);
            const float3 waveShift=reflect(incoming,waveNormal)-reflectedWorld;
            const float2 maxShift=inverseFullResolution*(1.25f * (1.0f-float(postTier)*.22f));
            const float2 shiftedUv=contactUv+clamp(float2(
                dot(waveShift,right)/(2.0f*tanHalfFov*aspectRatio),
                -dot(waveShift,up)/(2.0f*tanHalfFov))*.05f,-maxShift,maxShift);
            if(all(shiftedUv>.002f)&&all(shiftedUv<.998f)) {
                const float shiftedDepth=sceneDepth.SampleLevel(linearClamp,shiftedUv,0);
                if(shiftedDepth<.999999f &&
                    hdrScene.SampleLevel(linearClamp,shiftedUv,0).a<2.0f &&
                    abs(linearViewDepth(shiftedDepth)-contactViewZ)<
                        max(3.0f,contactViewZ*.005f))
                    contactUv=shiftedUv;
            }
            // A narrow horizontal footprint softens the discrete depth hit
            // without smearing the shoreline across many metres of water.
            const float2 blur=float2(inverseFullResolution.x*2.0f,0);
            const float3 reflected=(temporalCurrent.SampleLevel(linearClamp,
                contactUv,0).rgb*.5f+
                temporalCurrent.SampleLevel(linearClamp,contactUv-blur,0).rgb*.25f+
                temporalCurrent.SampleLevel(linearClamp,contactUv+blur,0).rgb*.25f);
            return lerp(baseColor,reflected,
                saturate((.10f+fresnel*.55f)*confidence*visualTuning0.z));
        }
        previousDelta=delta;
        previousTravel=travel;
    }
    return baseColor;
}

#include "vehicle_headlights.hlsli"

float3 cinemaScreenLighting(float2 uv,float depth,float3 color,float localOcclusionEnabled) {
    if (depth>=.999999f || cinematicCamera.w>=2.0f) return color;
    const uint postTier=postQualityTier();
    float3 p=reconstructViewPosition(uv,depth);
    const int2 sceneSize=(int2)round(1.0f/inverseFullResolution);
    const int2 scenePixel=clamp((int2)(uv*sceneSize),0,sceneSize-1);
    // Alpha carries discrete surface classes. A filtered sample between
    // pavement and a wall could otherwise be decoded as highly glossy glass.
    const float surfaceAlpha=hdrScene.Load(int3(scenePixel,0)).a;
    if(surfaceAlpha>=2.0f)
        return waterScreenReflection(uv,p,color);
    // In ordinary daytime neither headlights, lamps nor window spill can
    // contribute. Keep the water path above and skip receiver derivatives.
    [branch] if (!cinemaEnabled() && nightFactor<=.001f) return color;
    if (p.z>2500.0f) return color;
    // Derivatives at silhouette discontinuities are rejected below.
    float3 n=normalize(cross(ddx(p),ddy(p))+1.e-8f);
    if (dot(n,p)>0.0f) n=-n;
    float edge=max(length(ddx(p)),length(ddy(p)));
    if (edge>max(3.0f,p.z*.015f)) return color;
    // Wet road receivers reserve opaque alpha 1.75–1.95. The ordinary
    // glass guide stays below this range. Decode it on both sides of the
    // junction and use the same positioned sources as diffuse lighting.
    const bool wetPavement=surfaceAlpha>=wetRoadAlphaBase;
    const float pavementWetness=saturate((surfaceAlpha-wetRoadAlphaBase)/wetRoadAlphaRange);
    const float3 view=normalize(-p);
    color=vehicleHeadlightLighting(uv,p,n,color,localOcclusionEnabled);
    // At/after 220 m the unchanged final receiver fade is exactly zero.
    // Avoid the whole light/occlusion loop, preserving nearer receivers,
    // water, window spill and all original light samples. The reserved
    // constant keeps an unoptimized GPU reference available to tests.
    [branch] if(nightFactor>.001f && (detailResponse.y<.5f || p.z<220.0f)) {
        // Receiver colour is a radiance-derived approximation until a material
        // G-buffer is available. Unlike the former road-UV field, the emitter
        // has a real location and lights walls, vehicles, props and ground alike.
        // Preserve material response without turning every dark receiver into
        // white diffuse paint. This remains an approximation without albedo.
        float3 receiver=min(color/max(.16f,daylight*.35f+nightFactor*.20f),.65f);
        const uint2 tile=min(uint2(saturate(uv)*8.0f),uint2(7,7));
        const uint cell=tile.y*8U+tile.x;
        const uint4 packedMask=localLampTiles[cell/2U];
        uint2 candidates=(cell&1U)!=0U ? packedMask.zw : packedMask.xy;
        [loop] while(any(candidates!=0U)) {
            // Visit original indices in ascending order; preserve FP summation.
            const bool low=candidates.x!=0U;
            const uint lamp=low ? firstbitlow(candidates.x) : 32U+firstbitlow(candidates.y);
            if(low)candidates.x&=candidates.x-1U;
            else candidates.y&=candidates.y-1U;
            const float4 source=localLamps[lamp];
            if(source.w<=0) break;
            float3 delta=source.xyz-p;
            // Conservative cube around the unchanged spherical influence.
            // Outside it the existing distance test would reject the lamp.
            // Keep the sphere, falloff, sample count and accumulation order.
            [branch] if(any(abs(delta)>=source.w)) continue;
            float distance=length(delta);
            if(distance>=source.w) continue;
            const float3 lightDirection=delta/max(.01f,distance);
            const float incidence=saturate(dot(n,lightDirection));
            float falloff=pow(saturate(1-distance/source.w),2)*.42f;
            // Shielded street fixtures light downward, not the treetops/sky.
            falloff*=smoothstep(.02f,.35f,dot(lightDirection,localLampUpCutoff.xyz));
            // A screen-depth ray catches visible walls between lamp and receiver.
            // Off-screen/hidden blockers are a documented limitation, not RT.
            if(localOcclusionEnabled>.5f && falloff*incidence>.001f && postTier<3U) {
                // Five points on a 0.30 m luminaire disk. Each ray uses eight
                // depth taps: 40 fetches total, equal to the former 8x5 cross.
                // Offsetting the emitter endpoint moves the projected blocker
                // silhouette, which depth-difference smoothing alone cannot.
                static const float2 emitterPattern[5]={
                    float2(0,0),float2(1,0),float2(-1,0),float2(0,1),float2(0,-1)};
                static const float2 reducedPattern[3]={
                    float2(1,0),float2(-.5f,.8660254f),float2(-.5f,-.8660254f)};
                const uint emitterCount=postTier==0U?5U:postTier==1U?3U:1U;
                const uint rayStepCount=postTier==0U?8U:postTier==1U?6U:4U;
                const float emitterRadius=.30f;
                // localLampUpCutoff.xyz is world-up transformed into view
                // space. Build the disk in its perpendicular plane, with its
                // otherwise-free azimuth tied to this receiver ray. A circular
                // emitter has no authored azimuth; this choice is invariant to
                // camera rotation and cannot turn the disk into a billboard.
                const float3 emitterNormal=normalize(localLampUpCutoff.xyz+1.e-8f);
                float3 emitterTangent=cross(emitterNormal,delta/max(.01f,distance));
                const float tangentLength=length(emitterTangent);
                emitterTangent=tangentLength>.001f ? emitterTangent/tangentLength :
                    normalize(cross(emitterNormal,abs(emitterNormal.x)<.8f ?
                        float3(1,0,0) : float3(0,0,1)));
                const float3 emitterBitangent=normalize(
                    cross(emitterNormal,emitterTangent));
                float areaVisibility=0.0f;
                [loop] for(uint emitterSample=0;emitterSample<emitterCount;++emitterSample) {
                    float2 emitterOffset=emitterPattern[emitterSample];
                    if (postTier==1U) emitterOffset=reducedPattern[emitterSample];
                    emitterOffset*=emitterRadius;
                    const float3 raySource=source.xyz+emitterTangent*emitterOffset.x+
                        emitterBitangent*emitterOffset.y;
                    const float3 rayDelta=raySource-p;
                    const float rayDistance=length(rayDelta);
                    float maximumOcclusion=0.0f;
                    float continuousSupport=0.0f;
                    float currentSupport=0.0f;
                    float currentMaximum=0.0f;
                    [loop] for(uint step=1;step<=rayStepCount;++step) {
                        const float rayFraction=float(step)/float(rayStepCount+1U);
                        float3 q=p+n*.08f+rayDelta*rayFraction;
                        if(q.z<=.01f) {
                            currentSupport=0.0f; currentMaximum=0.0f; continue;
                        }
                        float2 rUv=float2(.5f+q.x/(2*q.z*tanHalfFov*aspectRatio),
                            .5f-q.y/(2*q.z*tanHalfFov));
                        if(any(rUv<0)||any(rUv>1)) {
                            currentSupport=0.0f; currentMaximum=0.0f; continue;
                        }
                        const float blocker=sceneDepth.SampleLevel(linearClamp,rUv,0);
                        const float difference=q.z-linearViewDepth(blocker);
                        const float thickness=max(.25f,q.z*.002f);
                        float sampleOcclusion=0.0f;
                        if(blocker<.999999f && difference<rayDistance*1.1f)
                            sampleOcclusion=smoothstep(thickness,
                                thickness+localLampDepthSoftness(rayDistance),difference);
                        if(sampleOcclusion>.15f) {
                            currentSupport+=1.0f;
                            currentMaximum=max(currentMaximum,sampleOcclusion);
                        } else {
                            currentSupport=0.0f;
                            currentMaximum=0.0f;
                        }
                        continuousSupport=max(continuousSupport,currentSupport);
                        if(currentSupport>=2.0f)
                            maximumOcclusion=max(maximumOcclusion,currentMaximum);
                    }
                    areaVisibility+=localLampOcclusionVisibility(
                        maximumOcclusion,continuousSupport);
                }
                falloff*=areaVisibility/float(emitterCount);
            }
            float3 response=receiver*float3(1.12f,0.95f,0.76f)*incidence;
            [branch] if (pavementWetness > .01f && incidence > .001f) {
                response+=cinemaSpecularLobe(n,view,lightDirection,
                    lerp(.72f,.39f,pavementWetness),.038f)*pavementWetness*.60f;
            }
            color+=response*localLampColors[lamp].rgb*falloff*1.38f*nightFactor*
                lerp(1.0f,1.30f,tiltShift.w)*
                (1-smoothstep(160.0f,220.0f,p.z));
        }
    }
    const bool nearWindowSpill=nightFactor>.001f && p.z<180.0f && postTier<3U;
    if (!cinemaEnabled() && !nearWindowSpill) return color;
    // Screen-space diffuse colour bleed, not full GI. Nearby visible surfaces
    // only; distance/hemisphere rejection prevents distant roofs bleeding in.
    float3 bounce=0.0f;
    // Standard night spill borrows this pass and final opaque depth: two
    // samples on Medium, four on High, none on Low. Cost depends on visible
    // near pixels, never on the number of lit windows or buildings.
    const float localBounceFade = 1.0f - smoothstep(150.0f, 220.0f, p.z);
    if (localBounceFade <= .001f) return color;
    const uint bounceSampleCount=cinemaEnabled() ? (postTier==0U?16U:postTier==1U?10U:
        postTier==2U?5U:0U) : (postTier==1U?4U:postTier==2U?2U:0U);
    [loop] for (uint j=0;j<bounceSampleCount;++j) {
        const uint sampleIndex=j*16U/max(1U,bounceSampleCount);
        float angle=(float(sampleIndex%8U)+.5f+float(sampleIndex/8U)*.5f)*.78539816f;
        float radius = sampleIndex < 8U ? .7f : 2.0f;
        float2 offset=float2(cos(angle)/aspectRatio,sin(angle))*min(.04f,radius/(p.z*tanHalfFov));
        float2 qUv=uv+offset;
        if (any(qUv<0.0f)||any(qUv>1.0f)) continue;
        float d=sceneDepth.SampleLevel(linearClamp,qUv,0);
        if(d>=.999999f) continue;
        float3 delta=reconstructViewPosition(qUv,d)-p;
        float distance=length(delta);
        float weight=saturate(dot(n,delta/max(.001f,distance)))*
            saturate(1.0f-distance/6.0f);
        if(weight < .001f) continue;
        // Conservative screen-space visibility. Reject rays whose interior
        // passes behind the visible depth layer, not just their endpoints.
        // Off-screen or hidden emitters remain outside this approximation.
        const uint bounceStepCount=postTier==0U?4U:postTier==1U?3U:2U;
        [loop] for(uint step=1;step<=bounceStepCount;++step) {
            float3 q=p+n*.035f+delta*(float(step)/float(bounceStepCount+1U));
            float2 rUv=float2(.5f+q.x/(2*q.z*tanHalfFov*aspectRatio),
                .5f-q.y/(2*q.z*tanHalfFov));
            float blocker=sceneDepth.SampleLevel(linearClamp,rUv,0);
            if(blocker<.999999f && linearViewDepth(blocker)<q.z-max(.06f,distance*.025f)) {
                weight=0.0f;
                // All remaining taps/source radiance are multiplied by zero.
                // Preserve the complete reference ray behind the diagnostic.
                if(detailResponse.y>.5f) break;
            }
        }
        if(detailResponse.y>.5f && weight==0.0f) continue;
        float4 sourceSample=hdrScene.SampleLevel(linearClamp,qUv,0);
        if (sourceSample.a>=2.0f) continue; // water/sun reflections are not room lights
        float3 source=sourceSample.rgb;
        // Bright visible windows/signs contribute at night without lifting
        // every unlit surface. Receiver tint is a bounded radiance proxy,
        // not a new albedo G-buffer or off-screen point-light system.
        float luminous=smoothstep(.40f,1.10f,max(source.r,max(source.g,source.b)));
        if (cinemaEnabled())
            bounce+=min(source,4.5f)*weight*(.55f+luminous*nightFactor*5.2f);
        else
            bounce+=min(source,2.4f)*weight*luminous*nightFactor*2.6f*
                (1.0f-smoothstep(70.0f,180.0f,p.z));
    }
    // Keep mean bounce energy stable when the budget changes sample count.
    color+=min(bounce*(.044f*16.0f/float(max(1U,bounceSampleCount))),
        cinemaEnabled()?.32f:.075f)*
        saturate(color*3.2f+.18f)*localBounceFade;
    if (!cinemaEnabled()) return color;
    // Alpha >1 is written ONLY by opted-in opaque glass / wet road materials.
    float reflectivity=(wetPavement ? pavementWetness*.14f :
        saturate(surfaceAlpha-1.0f))*localBounceFade;
    if (reflectivity<=.02f || postTier>=3U) return color;
    float3 direction=reflect(normalize(p),n);
    float previousDelta=-1.0f;
    float previousTravel=0.0f;
    const uint reflectionSteps=postTier==0U?24U:postTier==1U?16U:10U;
    [loop] for (uint i=1;i<=reflectionSteps;++i) {
        float travel=.18f*float(i*i);
        float3 q=p+n*.16f+direction*travel;
        if(q.z<=.2f) break;
        float2 sampleUv=float2(.5f+q.x/(2*q.z*tanHalfFov*aspectRatio),
            .5f-q.y/(2*q.z*tanHalfFov));
        if(any(sampleUv<.002f)||any(sampleUv>.998f)) break;
        float hitDepth=sceneDepth.SampleLevel(linearClamp,sampleUv,0);
        float delta=q.z-linearViewDepth(hitDepth);
        if (hitDepth<.999999f && delta>0.0f && previousDelta<=0.0f &&
            delta<max(.6f,(travel-previousTravel)*1.25f)) {
            float border=min(min(sampleUv.x,1-sampleUv.x),min(sampleUv.y,1-sampleUv.y));
            float confidence=smoothstep(0.0f,.09f,border)*(1.0f-saturate(travel/110.0f));
            float3 reflected=temporalCurrent.SampleLevel(linearClamp,sampleUv,0).rgb;
            return lerp(color,reflected,reflectivity*confidence*.55f);
        }
        previousDelta=delta; previousTravel=travel;
    }
    return color; // analytic material sky reflection remains when no hit exists
}

float3 cinemaLens(float2 uv,float depth,float3 color) {
    if (!cinemaEnabled() || cinematicCamera.w<.5f || cinematicCamera.w>=2.0f || depth>=.999999f || postQualityTier()>=2U) return color;
    float3 center=temporalCurrent.SampleLevel(linearClamp,uv,0).rgb;
    float2 radial=(uv-.5f)*inverseFullResolution*1.1f;
    // Subpixel lateral chromatic aberration; never offsets HUD or depth.
    color.r+=temporalCurrent.SampleLevel(linearClamp,uv+radial,0).r-center.r;
    color.b+=temporalCurrent.SampleLevel(linearClamp,uv-radial,0).b-center.b;
    return max(0.0f,color);
}

float3 sceneAtmosphere(float3 color,float2 uv,float3 world,float3 viewRay,float pathLength,float eyeHeight) {
    const float atmosphericStrength=atmosphericStrengthValue();
    const float rainWetness=weatherWetness();
    if(!cinemaEnabled() && atmosphericStrength<=0.0f && rainWetness<=0.0f) return color;
    const AtmosphereOpticalDepth air=atmosphere_optical_depth(
        pathLength,eyeHeight,world.y,atmosphericStrength,rainWetness);
    // Low aerosol and high molecular layers separate valleys from ridges.
    // Channel-dependent transmission gently cools the distance while
    // preserving near-surface chroma and silhouettes. No city-edge mask
    // or screen-Y curtain may hide real geography.
    const float clearDay=saturate(daylight)*(1.0f-saturate(rainWetness));
    const float valleyMist=exp(-max(0.0f,world.y)/140.0f)*
        smoothstep(lerp(180.0f,450.0f,clearDay),lerp(1800.0f,2300.0f,clearDay),pathLength)*
        lerp(.18f,.125f,clearDay)*(0.4f+0.6f*atmosphericStrength);
    const float horizonVeil=smoothstep(lerp(650.0f,1100.0f,clearDay),
        lerp(2800.0f,4000.0f,clearDay),pathLength)*
        exp2(-max(0.0f,abs(viewRay.y))*14.0f)*lerp(.82f,.55f,clearDay)*
        (0.4f+0.6f*atmosphericStrength);
    // Warm horizon scatter is directional. The dawn air can glow above the
    // skyline while a shaded street keeps its own dark foreground values.
    const float morning=1.0f-smoothstep(.45f,.55f,skySunDirection.w);
    const float sunCos=saturate(dot(viewRay,skySunDirection.xyz));
    const float facingSun=pow(sunCos,6.5f);
    const float broadMie=pow(sunCos,1.8f);
    const float twilightMist=tiltShift.w*atmosphericStrength*
        lerp(.08f,.17f,morning)*(.34f+.66f*broadMie)*
        smoothstep(250.0f,1600.0f,pathLength)*exp(-max(0.0f,world.y)/500.0f);
    const float3 opticalDepth=air.molecular*1.16f*float3(.64f,1.0f,1.58f)+
        air.aerosol*1.32f+(valleyMist+horizonVeil+twilightMist)*float3(.85f,.96f,1.08f);
    const float3 transmission=exp(-opticalDepth);
#ifdef METROPLEX_GROUND_AIR_LUT
    const float3 horizonAir=groundAirLut.SampleLevel(linearClamp,uv,0).rgb;
#else
    const float3 horizonAir=atmosphericSky(normalize(float3(viewRay.x,.035f,viewRay.z)),false);
#endif
    const float3 molecularAir=lerp(float3(.12f,.235f,.40f),horizonAir,.52f);
    float3 aerosolAir=lerp(float3(.31f,.355f,.39f),
        float3(.62f,.46f,.28f),saturate(broadMie*.36f+facingSun*.56f)*daylight);
    aerosolAir=lerp(aerosolAir,float3(.62f,.63f,.61f),saturate(atmosphereEye.w)*.60f*daylight);
    // Warm low city air gives way to blue haze over distant ridges.
    const float ridgeDistance=smoothstep(600.0f,2400.0f,pathLength);
    const float3 twilightNear=lerp(float3(.72f,.32f,.17f),float3(1.02f,.55f,.40f),morning);
    const float3 twilightAir=lerp(twilightNear,float3(.25f,.24f,.43f),ridgeDistance);
    aerosolAir=lerp(aerosolAir,twilightAir,tiltShift.w*(.32f+.43f*broadMie)*(1.0f-rainWetness));
    const float aerosolShare=(air.aerosol*1.32f+valleyMist+horizonVeil+twilightMist)/
        max(air.molecular*1.16f+air.aerosol*1.32f+valleyMist+horizonVeil+twilightMist,1.e-6f);
    const float3 clearAir=lerp(molecularAir,aerosolAir,aerosolShare*lerp(.68f,.52f,clearDay));
    const float3 duskHorizonAir=lerp(horizonAir,float3(.23f,.22f,.40f),
        tiltShift.w*ridgeDistance*.72f*(1.0f-rainWetness));
    const float3 distantHorizonBlend=lerp(clearAir,duskHorizonAir,
        smoothstep(750.0f,2500.0f,pathLength)*0.68f);
    const float3 rainyAir=lerp(float3(.040f,.055f,.075f),
        float3(.235f,.275f,.305f),daylight);
    const float airDay=saturate(daylight+tiltShift.w*lerp(.19f,.38f,morning));
    float3 activeAir=lerp(lerp(float3(.014f,.025f,.054f),distantHorizonBlend,airDay),
        rainyAir,rainWetness*.78f);
    activeAir+=SKY_FORWARD_AIR*tiltShift.w*broadMie*.10f*(1.0f-rainWetness);
    // A restrained warm aerosol component suggests scattered city light in
    // distant low air; transmission still controls the distance response.
    activeAir+=NIGHT_CITY_AIR*NIGHT_CITY_AIR_STRENGTH*nightFactor*
        exp(-max(world.y,0.0f)/500.0f);
    color=color*transmission+activeAir*(1.0f-transmission);
    // Low sunlight adds a coloured scattering lobe beyond the foreground.
    // Use horizontal alignment so a downward aerial camera can still see
    // backlit air between buildings below the apparent horizon.
    const float horizontalSun=dot(viewRay.xz,skySunDirection.xz) *
        rsqrt(max(dot(viewRay.xz,viewRay.xz),.01f));
    const float forwardScatter=lerp(.26f,1.0f,smoothstep(-.62f,.83f,horizontalSun));
    const float twilightDistance=smoothstep(lerp(220.0f,350.0f,morning),1050.0f,pathLength);
    const float eveningAirlight=1.0f-smoothstep(18.65f,19.65f,skySunDirection.w*24.0f);
    const float twilightAirlight=tiltShift.w*lerp(eveningAirlight,1.0f,morning)*
        (1.0f-exp(-14.0f*atmosphericStrength))*
        (1.0f-rainWetness)*twilightDistance*forwardScatter*exp(-max(world.y,0.0f)/650.0f);
    const float3 glow=lerp(float3(1.04f,.32f,.115f),
        lerp(float3(.69f,.68f,.66f),float3(1.23f,.66f,.46f),forwardScatter),morning);
    color=lerp(color,glow,twilightAirlight*lerp(.31f,.63f,morning));
    return color;
}

#include "optics_screen.hlsli"

float3 litScene(FullscreenOutput input,float localOcclusionEnabled) {
    float3 color = fxaaScene(input.uv);
    const float sceneDepthValue = sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f);
    [branch] if (motionTuning.x > 0.0f && motionTuning.y > .5f && sceneDepthValue < .999999f) {
        bool valid;
        const float2 previous = previousFrameUv(input.uv, sceneDepthValue, valid);
        const float2 motion = (previous - input.uv + motionTuning.zw) / inverseFullResolution;
        const float pixels = length(motion);
        if (valid && pixels > .5f) {
            const float2 offset = motion * min(motionTuning.x, 2.5f / pixels) * inverseFullResolution;
            const float centerDepth = linearViewDepth(sceneDepthValue);
            float weight = 1.0f;
            [unroll] for (int tap = -2; tap <= 2; ++tap) {
                if (tap == 0) continue;
                const float2 uv = input.uv + offset * (tap * .5f);
                const float sampleDepth = linearViewDepth(loadSceneDepth(uv));
                const float w = .25f * (1.0f - smoothstep(.5f, max(1.5f, centerDepth * .04f),
                    abs(sampleDepth - centerDepth)));
                color += w * max(0.0f, temporalCurrent.SampleLevel(linearClamp, uv, 0).rgb);
                weight += w;
            }
            color /= weight;
        }
    }
    if(snowTuning.z>.5f)
        color=applyOverviewOcclusion(input.uv,loadSceneDepth(input.uv),color);
    color=cinemaScreenLighting(input.uv,sceneDepthValue,color,localOcclusionEnabled);
    color=cinemaLens(input.uv,sceneDepthValue,color);
    if (sceneDepthValue >= 0.999999f && aaTuning.x <= .5f) {
        const float4 scene = hdrScene.SampleLevel(linearClamp,input.uv,0);
        const float coverage = saturate(scene.a);
#ifdef METROPLEX_CLOUD_VOLUME_LUT
        const float3 sky = visibleSkyFromCloudLut(skyRayUnjittered(input.uv),input.uv);
#else
        const float3 sky = atmosphericSky(skyRayUnjittered(input.uv),true);
#endif
        // No-depth-write smoke/flames must survive sky replacement. The HDR
        // alpha channel starts at zero and tracks source-over coverage here;
        // opaque material alpha/reflection metadata is unchanged elsewhere.
        color = coverage > .0001f ? max(0.0f,scene.rgb-sceneClearColor.rgb*(1-coverage)) +
            sky*(1-coverage) : sky;
    }
    if (visualTuning0.x > 0.0f) {
        // Two reduced-resolution scales separate tight window halos from the
        // broader station/street-light falloff without blurring daytime edges.
        const float3 tightBloom = bloomHalf.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        float3 broadBloom = bloomQuarter.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        const float bloomNight = saturate(nightFactor);
        const float bloomEvening = eveningBloomWeight();
        // A wide tent from the existing quarter target: two extra reads on
        // Mid/Low, four on High, at night only. No new target or blur pass.
        // The high-energy white core keeps its source hue in the outer halo.
        [branch] if (bloomNight>.001f) {
            const float2 halo = inverseBloomQuarterResolution *
                clamp(bloomShape.z,.25f,2.0f)*2.5f*lerp(1.0f,.65f,bloomEvening);
            const float3 a=bloomQuarter.SampleLevel(linearClamp,input.uv-float2(halo.x,0),0).rgb;
            const float3 b=bloomQuarter.SampleLevel(linearClamp,input.uv+float2(halo.x,0),0).rgb;
            float3 wide=(a+b)*.5f;
            [branch] if (postQualityTier()==0U) {
                const float3 c=bloomQuarter.SampleLevel(linearClamp,input.uv-float2(0,halo.y),0).rgb;
                const float3 d=bloomQuarter.SampleLevel(linearClamp,input.uv+float2(0,halo.y),0).rgb;
                wide=(a+b+c+d)*.25f;
            }
            // Slight red/cyan lens dispersion also colours the rims of white
            // clipped lights. Reuse the same taps; no channel-only reads.
            wide=lerp(wide,float3(a.r,b.g,b.b),.20f);
            const float peak=max(wide.r,max(wide.g,wide.b));
            // Expand source chroma (red/magenta/cyan signs) outside hot cores.
            const float3 haloChroma=max(0.0f,wide*1.35f-peak*.20f);
            broadBloom=lerp(broadBloom,broadBloom*.38f+haloChroma*.85f,bloomNight);
        }
        const float3 bloomTint = lerp(float3(1.05f, 0.99f, 0.91f),
            float3(1.06f, 0.96f, 0.86f), bloomNight);
        // Zero-root-signature night/dusk screen-space light bleed from local windows & signs.
        const float3 surfaceBounce = (sceneDepthValue < 0.999999f) ?
            color * broadBloom * float3(1.22f, 0.92f, 0.62f) * lerp(0.15f, 0.85f, bloomNight) : 0.0f.xxx;
        // Dusk needs small soft lights: restrain the broad halo most strongly
        // before the miniature blur gathers it into foreground light disks.
        color += (tightBloom * lerp(0.046f, 0.12f, bloomNight)*lerp(1.0f,1.25f,bloomEvening) +
            broadBloom * lerp(0.078f, NIGHT_BLOOM_BROAD_STRENGTH, bloomNight)*lerp(1.0f,.40f,bloomEvening) + surfaceBounce) * bloomTint * visualTuning0.x;
    }
    const float centerDepth = linearViewDepth(sceneDepthValue);
    const float atmosphericStrength = atmosphericStrengthValue();
    const float rainWetness = weatherWetness();
    if (sceneDepthValue < 0.999999f && aaTuning.x <= .5f &&
        (cinemaEnabled() || atmosphericStrength > 0.0f || rainWetness > 0.0f)) {
        const float3 viewPosition=reconstructViewPosition(input.uv,sceneDepthValue);
        const float pathLength=cinematicCamera.w>=2.0f ? centerDepth : length(viewPosition);
        const float4 clip=float4(input.uv.x*2-1,1-input.uv.y*2,sceneDepthValue,1);
        float4 world=float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
            dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
        world/=world.w;
        const float3 viewRay=skyRay(input.uv);
        const float eyeHeight=world.y-viewRay.y*pathLength;
        color=sceneAtmosphere(color,input.uv,world.xyz,viewRay,pathLength,eyeHeight);
    }
    if(sceneDepthValue<.999999f && hdrScene.SampleLevel(linearClamp,input.uv,0).a>=2.0f) {
        float planarConfidence;
        color=waterPlanarReflection(input.uv,color,planarConfidence);
    }
    [branch] if (sceneDepthValue < 0.999999f && cinematicCamera.w < 2.0f &&
        atmosphereEye.y > 1600.0f) {
        const float edgePath = length(reconstructViewPosition(input.uv, sceneDepthValue));
        const float highScale = smoothstep(8000.0f, 20000.0f, atmosphereEye.y);
        const float fadeBegin = lerp(96000.0f, 145000.0f, highScale);
        const float fadeEnd = lerp(126000.0f, 295000.0f, highScale);
        const float farEdgeFade = smoothstep(fadeBegin, fadeEnd, edgePath) *
            smoothstep(1600.0f, 4500.0f, atmosphereEye.y);
        [branch] if (farEdgeFade > 0.0001f) {
            const float3 horizonMatchSky = atmosphericSky(skyRayUnjittered(input.uv), false);
            color = lerp(color, horizonMatchSky, farEdgeFade);
        }
    }
#ifdef METROPLEX_CLOUD_VOLUME_LUT
    [branch] if (sceneDepthValue < 0.999999f && cinematicCamera.w < 2.0f &&
        (visualTuning0.y + rainWetness) > 0.001f && atmosphereEye.y < 18000.0f) {
        const float3 fgRay = skyRayUnjittered(input.uv);
        const float fgShellTop = cloudRegimeTopAlt(
            cloudRegime(visualTuning0.y, rainWetness, cinematicCamera.z));
        float fgBegin = 0.0f, fgEnd = 0.0f;
        [branch] if (cloudShellRange(atmosphereEye.xyz, fgRay, fgShellTop, fgBegin, fgEnd)) {
            const float fgPath = length(reconstructViewPosition(input.uv, sceneDepthValue));
            [branch] if (fgPath > fgBegin + 150.0f) {
                const float4 skyLut = sampleCloudVolumeCatmullRom(input.uv);
                [branch] if (skyLut.a > 0.002f) {
                    float4 clearBgVol;
                    float clearBgDist;
                    atmosphericSkyEvaluate(fgRay, false, input.uv, false, clearBgVol, clearBgDist);
                    const float cloudOnlyCov = saturate(1.0f - (1.0f - saturate(skyLut.a)) /
                        max(1.0e-3f, 1.0f - saturate(clearBgVol.a)));
                    [branch] if (cloudOnlyCov > 0.002f) {
                        const float3 cloudScatter = max(0.0f, skyLut.rgb - clearBgVol.rgb * (1.0f - cloudOnlyCov));
                        const float shellSpan = clamp(fgEnd - fgBegin, 800.0f, 14000.0f);
                        const float depthOcc = smoothstep(fgBegin + 150.0f,
                            fgBegin + 150.0f + shellSpan * 0.55f, fgPath);
                        const float3 fgRain = lerp(float3(0.03f, 0.05f, 0.072f),
                            float3(0.245f, 0.285f, 0.315f), daylight);
                        const float3 fgCloud = lerp(cloudScatter, fgRain * cloudOnlyCov, rainWetness * 0.45f);
                        const float fgAlpha = saturate(cloudOnlyCov * depthOcc);
                        color = color * (1.0f - fgAlpha) + fgCloud * depthOcc;
                    }
                }
            }
        }
    }
#endif
    const float3 optics=applyScreenOptics(input.uv,input.position.xy,sceneDepthValue,color);
    // Tint the added shafts, not the scene beneath them, at low evening sun.
    return color+(optics-color)*lerp(1.0f.xxx,float3(1.25f,1.02f,.78f),tiltShift.w);
}

float resolvedPhotoFocus() {
    if (photoAutofocus < 0.5f) return photoFocusDepth;
    // Load the visible surface, not a terrain-plane approximation behind roofs.
    uint width, height;
    sceneDepth.GetDimensions(width, height);
    const uint2 pixel = min(uint2(saturate(photoCursorUV) * float2(width,height)), uint2(width-1,height-1));
    const float depth = sceneDepth.Load(int3(pixel,0));
    // Pointing at sky means optical infinity, never invalid projection depth.
    return depth >= 0.999999f ? 100000.0f : linearViewDepth(depth);
}

float signedPhotoCoC(float viewDepth) {
    const float sharpRange = photoSharpRange > 0.0f ? photoSharpRange : max(14.0f, cameraWorldHeight * 0.22f);
    const float delta = viewDepth - resolvedPhotoFocus();
    const float outsideFocus = max(0.0f, abs(delta) - sharpRange);
    if (snowTuning.w > .5f) {
        // Ease into blur over hundreds of metres to avoid a visible boundary
        // as buildings pass through the edge of the gameplay focus band.
        const float transition = delta < 0.0f ?
            max(160.0f, sharpRange) : max(550.0f, sharpRange * 2.0f);
        return sign(delta) * 8.0f * smoothstep(0.0f, transition, outsideFocus) *
            photoBlurStrength;
    }
    // Reciprocal-depth lens response, with a deliberately broad in-focus
    // district for station photography. Negative is foreground, positive far.
    const float defocus = outsideFocus / max(1.0f, viewDepth);
    return sign(delta) * 8.0f * saturate(defocus * 2.0f) * photoBlurStrength;
}

float miniatureCoC(float2 uv) {
    // Symmetric upper/lower miniature defocus: when focal center sits below screen
    // middle, guarantee a responsive lower feather so foreground edges also blur.
    const float halfWidth=tiltShift.z*.5f;
    const float lowerHalfWidth=min(halfWidth,max(.08f,(1.0f-tiltShift.y)*.48f));
    const float delta=uv.y-tiltShift.y;
    const float activeHalf=delta>=0.0f ? lowerHalfWidth : halfWidth;
    const float feather=delta>=0.0f ? max(.12f,(1.0f-tiltShift.y-lowerHalfWidth)*.85f) : .25f;
    const float edge=max(0.0f,abs(delta)-activeHalf);
    return 8.0f*tiltShift.x*smoothstep(0.0f,feather,edge);
}

float4 photoPreparePS(FullscreenOutput input) : SV_TARGET {
    // Opt-in GPU test chart. Exercises the exact shipping gather/composite,
    // not a CPU reimplementation. Negative focus is never produced by autofocus.
    if (photoFocusDepth < 0.0f) {
        float x = input.uv.x, y = input.uv.y;
        float3 color = float3(.08f, .12f, .20f);
        float coc = 8.0f;
        if (y < .333333f) {
            if (x > .30f && x < .60f) color = .75f.xxx;
        } else if (y < .666667f) {
            coc = 0.0f;
            if (x > .30f && x < .45f) {
                color = float3(.85f, .16f, .04f);
                coc = -8.0f;
            }
        } else {
            if (x > .30f && x < .60f) color = .75f.xxx;
            if (x > .48f && x < .52f) {
                color = float3(.05f, .65f, .10f);
                coc = 0.0f;
            }
        }
        return float4(color, photoFocusDepth < -1.5f ? 0.0f : coc);
    }
    const int2 pixel = int2(input.uv / inverseFullResolution);
    // Never interpolate non-linear depth across a silhouette.
    const float depth = linearViewDepth(sceneDepth.Load(int3(pixel, 0)));
    const float lens=signedPhotoCoC(depth);
    const float miniature=miniatureCoC(input.uv);
    // Screen-band blur has no foreground depth layer. Real lens DoF keeps
    // its signed foreground coverage whenever its radius is larger.
    return float4(litScene(input,1.0f),abs(lens)>=miniature ? lens : miniature);
}

struct PhotoLayers {
    float4 farLayer : SV_TARGET0;
    float4 nearLayer : SV_TARGET1;
};

PhotoLayers photoBokehPS(FullscreenOutput input) {
    const float maxRadius = 8.0f * max(0.05f,max(photoBlurStrength,tiltShift.x));
    const float2 pixelSize = float2(inverseFullResolution.x / inverseFullResolution.y, 1.0f) / 1080.0f;
    const float4 center = photoPrepared.SampleLevel(linearClamp, input.uv, 0);
    float3 farColor = 0.0f, nearColor = 0.0f;
    float farWeight = 0.0f, nearCoverage = 0.0f;
    // Area-uniform, fixed disk: stable while moving, circular rather than a
    // horizontal/vertical box blur. Half-resolution evaluation bounds the cost.
    // Small gameplay radii need only eight taps; the sharp band has no
    // foreground coverage to gather when the screen-only mode is active.
    if(photoBlurStrength<=0.0f && center.a<.05f) {
        PhotoLayers sharp;
        sharp.farLayer=float4(center.rgb,1.0f);
        sharp.nearLayer=0.0f;
        return sharp;
    }
    const uint sampleCount=photoBlurStrength>0.0f ?
        (snowTuning.w>.5f ? (photoBlurStrength<=.5f ? 24U : 48U) : 128U) :
        (tiltShift.x<.25f ? 8U : 32U);
    [loop] for (uint i = 0; i < sampleCount; ++i) {
        const float angle = float(i) * 2.39996323f;
        // Six-blade aperture: map the disk onto a soft-cornered hexagon.
        const float sector = fmod(angle, 1.04719755f) - .52359878f;
        const float blade = lerp(1.0f, .8660254f / cos(sector), .85f);
        const float distance = maxRadius * sqrt((float(i) + .5f) / float(sampleCount)) * blade;
        const float2 uv = input.uv + float2(cos(angle), sin(angle)) * distance * pixelSize;
        const float4 tap = photoPrepared.SampleLevel(linearClamp, uv, 0);
        // Far layers may mix across depth discontinuities. Only focused/near
        // objects are excluded, preventing their colour bleeding into the sky.
        const float farRadius = min(max(center.a, 0.0f), max(tap.a, 0.0f));
        const float fw = center.a < -.5f ?
            smoothstep(-.75f, .75f, -center.a - distance) * step(-.1f, tap.a) :
            smoothstep(-.75f, .75f, farRadius - distance);
        farColor += tap.rgb * fw;
        farWeight += fw;
        // Scatter-as-gather: a NEIGHBOUR's foreground disk covers this pixel
        // even if this pixel is in focus. Area normalization conserves coverage
        // as its radius changes; premultiplication avoids dark fringes.
        const float nearRadius = max(0.0f, -tap.a);
        const float nw = smoothstep(-.75f, .75f, nearRadius - distance) *
            smoothstep(.5f, 1.5f, nearRadius) /
            max(1.0f, nearRadius * nearRadius);
        nearColor += tap.rgb * nw;
        nearCoverage += nw;
    }
    PhotoLayers result;
    result.farLayer = float4(farWeight > .001f ? farColor / farWeight : center.rgb, 1.0f);
    const float coverage = saturate(nearCoverage * maxRadius * maxRadius / float(sampleCount));
    result.nearLayer = float4(nearColor / max(nearCoverage, .00001f) * coverage, coverage);
    return result;
}

float3 photoComposite(float2 uv) {
    const float4 sharp = photoPrepared.SampleLevel(linearClamp, uv, 0);
    // Four bilinear taps smooth the half-resolution disk sampling pattern.
    float4 farLayer = 0.0f, nearLayer = 0.0f;
    [unroll] for (uint i = 0; i < 4; ++i) {
        const float2 offset = float2((i & 1) ? .5f : -.5f, (i & 2) ? .5f : -.5f);
        farLayer += photoFar.SampleLevel(linearClamp, uv + offset * inverseBloomHalfResolution, 0) * .25f;
        nearLayer += photoNear.SampleLevel(linearClamp, uv + offset * inverseBloomHalfResolution, 0) * .25f;
    }
    const float3 background = lerp(sharp.rgb, farLayer.rgb, smoothstep(.5f, 2.0f, abs(sharp.a)));
    return background * (1.0f - nearLayer.a) + nearLayer.rgb;
}

float4 toneMapPS(FullscreenOutput input) : SV_TARGET {
    if (photoFocusDepth == -9.0f) {
        // Same complete camera and lighting path in both halves. Left skips
        // only the local-lamp screen-depth ray; right is production occlusion.
        const uint panel = min(1U,(uint)(input.uv.x*2.0f));
        input.uv.x=frac(input.uv.x*2.0f);
        input.position.xy=input.uv/inverseFullResolution;
        const float3 value=litScene(input,panel==0U ? 0.0f : 1.0f);
        return float4(linear_to_display(value.r),linear_to_display(value.g),
            linear_to_display(value.b),1.0f);
    }
    if (photoFocusDepth == -8.0f) {
        // Four live GPU stages, each covering the complete camera image:
        // TL raw lighting, TR temporal resolve, BL screen lighting, BR all
        // scene effects. Diagnostic only; no files or production pixels edited.
        const uint2 panel = uint2(input.uv * 2);
        input.uv = frac(input.uv * 2);
        input.position.xy = input.uv / inverseFullResolution;
        const float depth=sceneDepth.SampleLevel(linearClamp,input.uv,0);
        const float3 raw=hdrScene.SampleLevel(linearClamp,input.uv,0).rgb;
        const float3 temporal=temporalCurrent.SampleLevel(linearClamp,input.uv,0).rgb;
        float3 value=panel.y==0 ? (panel.x==0 ? raw : temporal) :
            (panel.x==0 ? cinemaScreenLighting(input.uv,depth,temporal,1.0f) : litScene(input,1.0f));
        return float4(linear_to_display(value.r),linear_to_display(value.g),linear_to_display(value.b),1);
    }
    if (photoFocusDepth == -6.0f) {
        const float depth = sceneDepth.Load(int3(int2(input.uv / inverseFullResolution),0));
        float4 clip=float4(input.uv.x*2-1,1-input.uv.y*2,depth,1);
        float4 world=float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
            dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
        // Linear diagnostic channels: red = world elevation [-50,150] m,
        // green = view depth [0,5000] m, blue = material SSR response.
        return float4(saturate((world.y/world.w+50)/200),saturate(linearViewDepth(depth)/5000),
            saturate(hdrScene.Load(int3(int2(input.uv / inverseFullResolution),0)).a-1),1);
    }
    if (photoFocusDepth == -7.0f)
        return float4(resolvedAmbientOcclusion(input.uv,loadSceneDepth(input.uv)).xxx,1);
    // Terrain diagnostics expose scene-linear shader output directly. Do not
    // silently switch the material quality model when diagnosing a seam.
    if (photoFocusDepth == -5.0f) {
        const float3 diagnostic = hdrScene.Load(int3(int2(input.uv / inverseFullResolution),0)).rgb;
        return float4(linear_to_display(diagnostic.r),linear_to_display(diagnostic.g),
            linear_to_display(diagnostic.b),1);
    }
    // Opt-in GPU chart calls the production transforms with known HDR colours
    // and depths. It is never part of an ordinary screenshot or photo mode.
    if (photoFocusDepth == -4.0f) {
        const uint column = min(5U,(uint)(input.uv.x*6.0f));
        const uint row = min(3U,(uint)(input.uv.y*4.0f));
        static const float depths[6] = {200,600,1200,2400,4000,4000};
        if (row<2U) {
            const float value = row==0U ? .035f : .42f;
            return float4(metropolisAerialColor(value.xxx,depths[column],300,
                float3(.18f,.20f,.24f),1,column==5U?0:1),1);
        }
        const float3 patch = row==2U ? float3(.06f,.12f,.28f) : float3(.65f,.35f,.12f);
        return float4(column==0U?patch:calmMetropolisShadows(patch,column==2U?0:1),1);
    }
    // Opt-in regression: encode the actual GPU-selected focus and scene depth
    // independently. Production uses positive focus distances only.
    if (photoFocusDepth == -3.0f) {
        const float depth = linearViewDepth(sceneDepth.Load(int3(int2(input.uv / inverseFullResolution),0)));
        return float4(saturate(resolvedPhotoFocus()/2000.0f),saturate(depth/2000.0f),
            saturate(0.5f+signedPhotoCoC(depth)/32.0f),1.0f);
    }
    float3 color = photoBlurStrength > 0.0f || tiltShift.x > 0.0f ? photoComposite(input.uv) : litScene(input,1.0f);
    if (photoFocusDepth < 0.0f) return float4(color, 1.0f); // linear test chart
    const float atmosphericStrength = atmosphericStrengthValue();
    const float rainWetness = weatherWetness();
    // Recalibrate the legacy exposure for display-encoded SDR; the former
    // settings compensated for direct linear values in an UNORM swapchain.
    color = acesFilm(color * exposure * (cinemaEnabled()? .84f : .72f) * lerp(1.0f,1.20f,photoGradeStrength));
    // Apply the toe to luminance. Independent channel exponents change the
    // hue of orange sunlight and deep blue evening shadows.
    const float mappedLuma=dot(color,float3(.2126f,.7152f,.0722f));
    color*=pow(max(mappedLuma,.001f),lerp(.015f,.15f,daylight));
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    // Display encoding already lifts shadow detail. Only deep night needs a
    // tiny toe; the old constant pedestal flattened clear daylight facades.
    color += (1.0f - saturate(luminance * 3.0f)) * 0.004f * nightFactor;
    const float chroma = max(color.r,max(color.g,color.b))-min(color.r,min(color.g,color.b));
    color = lerp(luminance.xxx,color,lerp(1.16f,1.02f,
        smoothstep(.10f,.42f,chroma)*daylight));
    // Subtle Complementary-inspired split-toning: cool sky-tinted shadows and
    // warm golden-cream sunlit highlights.
    const float highlightWeight = smoothstep(0.18f, 0.72f, luminance);
    color *= lerp(float3(0.975f, 0.992f, 1.025f),
        float3(1.032f, 1.008f, 0.968f), highlightWeight);
    if (cinemaEnabled()) {
        // A restrained photographic print response. No fake detail sharpening.
        color=lerp(dot(color,float3(.2126f,.7152f,.0722f)).xxx,color,.96f);
        // Material/light colour supplies the palette, not a second blue/orange
        // transform layered over the time-of-day and optional Photo grades.
        float2 frame=(input.uv-.5f)*float2(1,.75f);
        color*=1.0f-.12f*smoothstep(.08f,.4f,dot(frame,frame));
    }
    // One environment grade replaces the former overlapping day/dusk tints.
    // Its CPU coefficients stay within a few percent and are neutral in data
    // views. Fade the automatic grade when the explicit Photo grade is used.
    const float smartStrength=(1.0f-saturate(photoGradeStrength)*.75f)*(1.0f-lookLift.w);
    const float smartLuma=dot(color,float3(.2126f,.7152f,.0722f));
    color=lerp(smartLuma.xxx,color,lerp(1.0f,smartColorFilter.w,smartStrength));
    color*=lerp(1.0f.xxx,smartColorFilter.rgb,smartStrength);
    const float hour=skySunDirection.w*24.0f;
    const float quietNight=max(smoothstep(22.0f,23.8f,hour),1.0f-smoothstep(3.0f,4.8f,hour));
    const float nightMidtone=1.0f-smoothstep(.16f,.65f,smartLuma);
    color*=1.0f-.37f*quietNight*nightFactor*nightMidtone;
    // Parametric equivalent of a small colour LUT. SDR-linear lift, gamma
    // approximation, gain and saturation; highlights retain warm window colour.
    [branch] if(lookLift.w>0.0f) {
        float3 graded=saturate(color);
        graded+=lookLift.rgb*(1.0f-graded)*(1.0f-graded);
        // Contrast pivots at mid-grey; scaling it down towards black keeps
        // backlit forest and shaded slopes from clipping to pure black
        // (day contrast 1.25 otherwise zeroes everything below ~0.036).
        graded+=lookGamma.rgb*4.0f*graded*(1.0f-graded)*smoothstep(.0f,.12f,graded);
        graded=(graded-.18f)*lerp(1.0f,lookGamma.w,smoothstep(.02f,.18f,graded))+.18f;
        graded = max(graded, 0.0f);
        graded*=lookGain.rgb;
        const float gradeLuma=dot(graded,float3(.2126f,.7152f,.0722f));
        graded=lerp(gradeLuma.xxx,graded,lookGain.w);
        color=lerp(color,saturate(graded),lookLift.w);
    }
    // Rain reduces saturation and highlight contrast without adding full-screen
    // streaks, so no precipitation can appear through station or building roofs.
    const float rainLuminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    color = lerp(color, rainLuminance.xxx * float3(0.94f, 1.0f, 1.035f),
        rainWetness * 0.16f);
    // R8G8B8A8_UNORM does not perform an sRGB write conversion. ACES and
    if (photoGradeStrength>0.0f) {
        const float luma=dot(color,float3(.2126f,.7152f,.0722f));
        float3 graded=lerp(luma.xxx,color,1.04f);
        graded*=lerp(float3(.97f,.99f,1.025f),float3(1.035f,1.01f,.98f),smoothstep(.05f,.55f,luma));
        graded=(graded-.18f)*1.025f+.18f;
        const float2 frame=(input.uv-.5f)*float2(1.0f,.8f);
        graded*=1.0f-.18f*smoothstep(.12f,.5f,dot(frame,frame));
        color=lerp(color,saturate(graded),photoGradeStrength);
    }
    if (horizonHaze>0.0f && loadSceneDepth(input.uv)<.999999f)
        color=calmMetropolisShadows(color,daylight);
    if (cinemaEnabled() && fmod(cinematicCamera.w,2.0f)>.5f) {
        float grain=frac(sin(dot(floor(input.position.xy),float2(12.9898f,78.233f))+
            floor(cinematicCamera.z*24.0f))*43758.5453f)-.5f;
        color+=grain*.003f*(.3f+sqrt(saturate(luminance)));
    }
    // User-controlled photographic grade. Neutral defaults preserve the existing image.
    const float gradeLuminance = dot(color,float3(.2126f,.7152f,.0722f));
    color = lerp(gradeLuminance.xxx,color,visualTuning1.w);
    color = (color-.18f)*visualTuning1.z+.18f;
    color *= float3(1.0f+visualTuning2.x*.12f,1.0f,1.0f-visualTuning2.x*.12f);
    const float2 gradeFrame = (input.uv-.5f)*float2(1.0f,.8f);
    color *= 1.0f-visualTuning2.y*.65f*smoothstep(.06f,.38f,dot(gradeFrame,gradeFrame));
    [branch] if (visualTuning2.z > .001f) {
        const float gradeGrain = frac(sin(dot(floor(input.position.xy),float2(12.9898f,78.233f))+
            floor(cinematicCamera.z*24.0f))*43758.5453f)-.5f;
        color = saturate(color+gradeGrain*visualTuning2.z*.045f);
    } else {
        color = saturate(color);
    }
    [branch] if (snowTuning.y > .001f) {
        // Traverse four world-space grid planes along the dominant ray axis.
        // Advect the grid upwards relative to the ray: its flakes therefore
        // fall in world Y and drift horizontally, independently of the camera.
        const float3 originOffset = float3(cinematicCamera.x, 0, cinematicCamera.y);
        const float3 nearWorld = lakeSourceWorld(input.uv, 0.0f) + originOffset;
        const float3 farWorld = lakeSourceWorld(input.uv, .999f) + originOffset;
        const float3 ray = normalize(farWorld - nearWorld);
        const float3 origin = POST_ORTHOGRAPHIC ? nearWorld : atmosphereEye.xyz;
        const float sceneDepthValue = loadSceneDepth(input.uv);
        const float sceneDistance = sceneDepthValue >= .999999f ? 100000.0f :
            dot(lakeSourceWorld(input.uv, sceneDepthValue) + originOffset - origin, ray);
        const float3 advectedOrigin = origin - float3(.32f * cinematicCamera.z + .32f * sin(cinematicCamera.z * .55f), -1.25f * cinematicCamera.z, .12f * cinematicCamera.z);
        // Swizzle the dominant axis to Z so even horizontal views remain stable.
        const float3 ar = abs(ray);
        const bool useX = ar.x >= ar.y && ar.x >= ar.z;
        const bool useY = !useX && ar.y >= ar.z;
        const float3 gridOrigin = useX ? advectedOrigin.yzx : (useY ? advectedOrigin.zxy : advectedOrigin.xyz);
        const float3 gridRay = useX ? ray.yzx : (useY ? ray.zxy : ray.xyz);
        const float gridSize = 8.0f;
        const float direction = gridRay.z >= 0.0f ? 1.0f : -1.0f;
        const float firstPlane = floor(gridOrigin.z / gridSize) + .5f;
        // World-space footprint of one pixel, computed before the grid hashes.
        const float pixelOrigin = length(ddx(origin)) + length(ddy(origin));
        const float pixelRay = length(ddx(ray)) + length(ddy(ray));
        const float heightFade = 1.0f - smoothstep(700.0f, 2200.0f, cameraWorldHeight);
        float flakes = 0.0f;
        [unroll] for (uint layer=0U; layer<4U; ++layer) {
            const float plane = firstPlane + direction * float(layer);
            const float t = (plane * gridSize - gridOrigin.z) / gridRay.z;
            const float2 hit = gridOrigin.xy + gridRay.xy * t;
            const float3 cell = float3(floor(hit / gridSize), plane - .5f);
            const float3 hash = frac(sin(float3(dot(cell, float3(127.1f, 311.7f, 74.7f)),
                dot(cell, float3(269.5f, 183.3f, 246.1f)),
                dot(cell, float3(113.5f, 271.9f, 124.6f)))) * 43758.5453f);
            const float2 center = (cell.xy + .2f + .6f * hash.xy) * gridSize;
            const float3 toFlake = float3(center - gridOrigin.xy, plane * gridSize - gridOrigin.z);
            const float flakeDistance = dot(toFlake, gridRay);
            const float separation = length(toFlake - gridRay * flakeDistance);
            const float radius = lerp(SNOW_FLAKE_RADIUS_MIN, SNOW_FLAKE_RADIUS_MAX, hash.z);
            const float footprint = max(.01f, pixelOrigin + max(t, 0.0f) * pixelRay);
            const float filteredRadius = max(radius, footprint * .5f);
            const float coverage = min(1.0f, radius * radius / (filteredRadius * filteredRadius));
            const float flake = 1.0f - smoothstep(filteredRadius * .4f, filteredRadius, separation);
            const float depthGate = saturate((sceneDistance - flakeDistance) / .15f);
            const float rangeFade = 1.0f - smoothstep(20.0f, 40.0f, flakeDistance);
            flakes += flake * coverage * step(.48f, hash.z) * depthGate * rangeFade *
                step(0.0f, flakeDistance) * .72f;
        }
        color = lerp(color, float3(.78f,.84f,.91f), saturate(flakes * heightFade * snowTuning.y));
    }
    // Rain uses the same world-cell traversal and scene-depth occlusion as snow.
    const float rainAmount = fmod(floor(atmosphericWeatherPacked * .5f + .0001f), 2.0f);
    [branch] if (rainAmount > .001f && postQualityTier() < 3U) {
        const float3 offset = float3(cinematicCamera.x, 0.0f, cinematicCamera.y);
        const float3 nearWorld = lakeSourceWorld(input.uv, 0.0f) + offset;
        const float3 farWorld = lakeSourceWorld(input.uv, .999f) + offset;
        const float3 ray = normalize(farWorld-nearWorld);
        const float3 origin = POST_ORTHOGRAPHIC ? nearWorld : atmosphereEye.xyz;
        // This branch depends only on uniform weather and quality constants.
        const float rainPixelOrigin = length(ddx(origin))+length(ddy(origin));
        const float rainPixelRay = length(ddx(ray))+length(ddy(ray));
        const float depth = loadSceneDepth(input.uv);
        const float sceneDistance = depth >= .999999f ? 100000.0f :
            dot(lakeSourceWorld(input.uv,depth)+offset-origin,ray);
        const float3 fall = normalize(float3(.16f,-1.0f,.06f));
        const float3 advected = origin-fall*(cinematicCamera.z*13.0f);
        const float3 ar = abs(ray);
        const bool useX = ar.x >= ar.y && ar.x >= ar.z;
        const bool useY = !useX && ar.y >= ar.z;
        const float3 go = useX ? advected.yzx : (useY ? advected.zxy : advected.xyz);
        const float3 gr = useX ? ray.yzx : (useY ? ray.zxy : ray.xyz);
        const float3 gf = useX ? fall.yzx : (useY ? fall.zxy : fall.xyz);
        const float direction = gr.z >= 0.0f ? 1.0f : -1.0f;
        const float first = floor(go.z/RAIN_CELL_SIZE)+.5f;
        float streaks = 0.0f;
        const uint layers = postQualityTier() == 0U ? 4U : 2U;
        [loop] for (uint layer=0U; layer<layers; ++layer) {
            const float plane = first+direction*float(layer);
            const float t = (plane*RAIN_CELL_SIZE-go.z)/gr.z;
            const float2 hit = go.xy+gr.xy*t;
            const float3 cell = float3(floor(hit/RAIN_CELL_SIZE),plane-.5f);
            const float3 h = frac(sin(float3(dot(cell,float3(127.1f,311.7f,74.7f)),
                dot(cell,float3(269.5f,183.3f,246.1f)),
                dot(cell,float3(113.5f,271.9f,124.6f))))*43758.5453f);
            const float3 centre = float3((cell.xy+.15f+.7f*h.xy)*RAIN_CELL_SIZE,plane*RAIN_CELL_SIZE);
            const float3 toDrop = centre-go;
            const float along = dot(toDrop,gr);
            const float3 perpendicular = toDrop-gr*along;
            const float3 projectedFall = gf-gr*dot(gf,gr);
            const float segment = clamp(-dot(perpendicular,projectedFall)/max(dot(projectedFall,projectedFall),.01f),
                -RAIN_STREAK_LENGTH*.5f,RAIN_STREAK_LENGTH*.5f);
            const float separation = length(perpendicular+projectedFall*segment);
            const float dropDepth = along+segment*dot(gf,gr);
            const float radius = RAIN_STREAK_RADIUS*lerp(1.4f,.7f,saturate(along/RAIN_RANGE));
            const float footprint = max(.001f,rainPixelOrigin+max(0.0f,along)*rainPixelRay);
            const float filteredRadius = max(radius,footprint*.5f);
            const float coverage = saturate(radius/filteredRadius);
            streaks += (1.0f-smoothstep(filteredRadius,filteredRadius*2.5f,separation))*coverage*step(.3f,h.z)*
                step(0.0f,dropDepth)*saturate((sceneDistance-dropDepth)/.2f)*
                (1.0f-smoothstep(12.0f,RAIN_RANGE,dropDepth));
        }
        const float heightFade = 1.0f-smoothstep(700.0f,2200.0f,cameraWorldHeight);
        color = lerp(color,lerp(float3(.65f,.70f,.74f),float3(.90f,.84f,.72f),nightFactor*.3f),
            saturate(streaks*rainAmount*heightFade*.38f));
    }
    // MV chroma key: no scene geometry at this pixel -> flat key colour (set only by the MV renderer).
    if (sceneClearColor.w > .5f &&
        loadSceneDepth(input.uv) >= .999999f)
        return float4(0.0f, 1.0f, 0.0f, 1.0f);
    // lighting above operate before display encoding; encode exactly once.
    return float4(linear_to_display(color.r), linear_to_display(color.g),
        linear_to_display(color.b), 1.0f);
}
