// Shared ABI with Dx12Renderer's per-frame light CBV. All opaque
// receivers (including fallback buildings) use the same bias/filter/blend.
Texture2DArray<float> directionalShadow : register(t1);
cbuffer SceneLightConstants : register(b3) {
    float4 lightRow0; float4 lightRow1; float4 lightRow2; float4 lightRow3;
    float2 lightOriginXZ; float shadowEnabled; float shadowStrength;
    float3 sunDirection; float shadowTexelSize;
    float shadowQuality; float daylight; float nightFactor; float lightPadding0;
    float3 sunColor; float informationWeatherPacked;
    float4 cascadeRows[8];
    float4 cascadeOrigins;
    float4 cascadeSpans; // xyz world widths in metres, w active cascade count
    float4 materialTuning; // roughness scale, bump scale, shadow bias scale, detail band
    float4 decalTuning; // decal distance/intensity, vegetation LOD scale, terrain macro colour
    float4 disasterShake; // epicentre x/z, radius metres, event strength
    float4 disasterTuning; // phase radians, building sway gain, terrain relief, night windows
    float4 waterTuning; // wave detail, small prop fade distance, signal seconds, visual seconds
    float4 nightDensity0; // residential, commercial, industrial, office
    float4 nightDensity1; // mixed use, near/far emission density, night ambient scale
    float4 disasterWaveGeometry; // centre x/z, front radius, front width
    float4 disasterWaveEffects; // strength, phase, explosion centre x/z
    float4 disasterExplosion; // radius, strength, phase, cached water sky enabled
    float4 vegetationTuning; // tree colour, far blend, environment quality 0..3, cloud coverage
    float4 lightingResponse; // indirect sky, solar penumbra, glass reflection/transmission
    float4 materialResponse; // opaque grain, specular AA, disk shadow filter, reserved
    float4 gpuWorkTuning; // far shadow resolution, distant PCF, terrain detail, output height
    float4 seasonalGround; // turf dormancy, autumn, humidity, billboard shade
    float4 captureSample; // cos, sin of the per-sample tap rotation (accumulation capture), building weathering, paddy year phase
    float4 snowTuning; // cover, snowfall, seasonal winter, Japan 1:1
};
#include "snow_cover.hlsli"

float2 captureRotate(float2 v) {
    return float2(captureSample.x * v.x - captureSample.y * v.y,
        captureSample.y * v.x + captureSample.x * v.y);
}

// Evening only: full at 18:00--18:20, smoothly leaves deep night and dawn alone.
float eveningLightWeight() {
    const float hour = lightPadding0 * 24.0f;
    return smoothstep(16.0f,18.0f,hour) * (1.0f-smoothstep(19.0f,20.0f,hour));
}

// Seasonal turf, applied after any cached terrain material so the season can
// move without rebuilding tiles. Luminance-preserving: winter grass becomes
// dormant straw, autumn gains a golden cast, humid summer deepens the green.
float3 applySeasonalTurf(float3 color, float grass) {
    const float g = saturate(grass);
    const float luma = dot(color, float3(.2126f, .7152f, .0722f));
    // Seasonal hue shifts keep part of the texture's own chroma so mown,
    // lush and dry patches stay distinguishable instead of one straw colour.
    const float3 chroma = color - luma;
    color = lerp(color, luma * float3(1.36f, 1.09f, .80f) + chroma * .45f,
        saturate(seasonalGround.x) * g * .66f);
    // Late-October lowland turf in Japan is still mostly green: a light tint.
    color = lerp(color, luma * float3(1.40f, 1.20f, .52f) + chroma * .55f,
        saturate(seasonalGround.y) * g * .18f);
    color = lerp(color, color * float3(.90f, 1.05f, .84f), saturate(seasonalGround.z) * g * .45f);
    return color;
}

float disasterWaveCrest(float2 worldXZ) {
    if (disasterWaveEffects.x <= 0.0f || disasterWaveGeometry.z <= 0.0f)
        return 0.0f;
    const float radius = length(worldXZ - disasterWaveGeometry.xy);
    const float halfWidth = max(0.1f, disasterWaveGeometry.w) * 0.5f;
    const float across = abs(radius - disasterWaveGeometry.z) / halfWidth;
    const float envelope = 1.0f - smoothstep(0.35f, 1.0f, across);
    const float chop = 0.78f + 0.22f * sin(radius * 0.52f +
        disasterWaveEffects.y * 5.0f + worldXZ.x * 0.13f);
    return envelope * chop * disasterWaveEffects.x;
}

float disasterExplosionLight(float2 worldXZ, float height) {
    if (disasterExplosion.y <= 0.0f) return 0.0f;
    const float radius = max(0.1f, disasterExplosion.x);
    const float3 delta = float3(worldXZ - disasterWaveEffects.zw,
        height * 0.45f);
    const float distance = length(delta);
    const float falloff = 1.0f - smoothstep(radius * 0.12f, radius, distance);
    const float pulse = 0.87f + 0.13f * sin(disasterExplosion.z * 17.0f);
    return falloff * disasterExplosion.y * pulse;
}

float sceneIndirectScale() { return clamp(lightingResponse.x, .25f, 1.5f); }

// Moonlight shares the scene's indirect level during twilight. Keep its
// spectrum closer to neutral so white walls stay dark blue-grey at night.
float3 sceneMoonIrradiance() {
    return float3(.11f,.135f,.19f)*nightFactor*sceneIndirectScale();
}
float paddyYearPhase() { return frac(captureSample.w); }

float nightUseDensity(uint use) {
    return use == 4U ? nightDensity1.x : nightDensity0[min(use, 3U)];
}
float nightNearDensity(uint use) {
    return nightUseDensity(use) * nightDensity1.y;
}

float nightFarDensity(uint use) {
    return nightUseDensity(use) * nightDensity1.z;
}

float nightAmbientScale() {
    // Zero is the old reserved CBV slot; retain the intended default until
    // the renderer populates it, then keep this independent of occupancy.
    return nightDensity1.w > 0.01f ? nightDensity1.w : 0.65f;
}

// Applied only to indirect light on receivers already classified as shadowed.
// Keep the sky hemisphere and a small blue bias while preserving night lighting.
static const float SHADOW_NEAR_HEIGHT_START = 300.0f;
static const float SHADOW_NEAR_HEIGHT_END = 900.0f;
static const float SHADOW_INDIRECT_DEPTH = .20f;
static const float3 SHADOW_INDIRECT_TINT = float3(1.0f, .96f, .90f);
float3 shadowIndirectScale(float visibility, float wet) {
    const float nearFade = 1.0f-smoothstep(SHADOW_NEAR_HEIGHT_START,
        SHADOW_NEAR_HEIGHT_END, cameraWorldHeight);
    const float sunWeight = smoothstep(.08f, .55f, daylight) *
        (1.0f-saturate(nightFactor));
    const float weatherWeight = (1.0f-.55f*saturate(wet)) *
        (1.0f-.45f*saturate(vegetationTuning.w));
    const float amount = SHADOW_INDIRECT_DEPTH * nearFade * sunWeight *
        weatherWeight * (1.0f-saturate(visibility));
    return 1.0f.xxx - amount * SHADOW_INDIRECT_TINT;
}

float3 sunShadowClip(float3 position, uint cascade) {
    float2 origin = cascade == 0 ? lightOriginXZ :
        (cascade == 1 ? cascadeOrigins.xy : cascadeOrigins.zw);
    float4 p = float4(position.x - origin.x, position.y, position.z - origin.y, 1);
    if (cascade == 0) return float3(dot(lightRow0,p), dot(lightRow1,p), dot(lightRow2,p));
    uint first = (cascade - 1) * 4;
    return float3(dot(cascadeRows[first],p), dot(cascadeRows[first+1],p), dot(cascadeRows[first+2],p));
}

float sunCascadeScale(uint cascade) {
    return cascade == 0U || gpuWorkTuning.x < .25f ? 1.0f : gpuWorkTuning.x;
}
float2 sunCascadeUv(float2 uv, uint cascade) {
    float scale=sunCascadeScale(cascade);
    return clamp(uv*scale,shadowTexelSize*.5,scale-shadowTexelSize*.5);
}
float sampleSunCascade(float3 clip, uint cascade, float3 normal) {
    float2 uv = float2(clip.x*.5+.5, .5-clip.y*.5);
    float span = cascadeSpans[cascade];
    float cascadeTexel=shadowTexelSize/sunCascadeScale(cascade);
    bool reducedFilter = cascade > 0U || cameraWorldHeight >= 150.0f;
    // Orthographic depth range is 9.5 * world span (RoadCamera contract).
    // Bias in metres avoids the former 0.0012 normalized bias moving contact
    // several metres away from tall buildings as the camera zoomed out.
    float texelWorld = span * cascadeTexel;
    float bias = (.012 + texelWorld * .65) * materialTuning.z *
        (1 + (1-saturate(dot(normal,sunDirection))) * .7) / (9.5 * span);
#if defined(METROPLEX_AUTHORED_LIGHT) && METROPLEX_AUTHORED_LIGHT
    // Authored opaque budget variant only. Keep receiver offset, depth bias,
    // cascade selection/blending and shadow strength shared with the full PS.
    // No blocker search/PCSS: four stable bilinear comparison taps per cascade.
    float visibility=0;
    [unroll] for(uint i=0;i<4;++i)
        visibility+=directionalShadow.SampleCmpLevelZero(shadowSampler,
            float3(sunCascadeUv(uv+captureRotate(float2((i&1)?.5:-.5,(i&2)?.5:-.5))*cascadeTexel,cascade),cascade),clip.z-bias);
    return visibility*.25f;
#else
    float radius = .85;
    [branch] if (shadowQuality > 1.5 && !reducedFilter && materialResponse.z > .5) {
        // Bounded 6+8 solar-disk filtering on cascade 0 preserves soft contact
        // and penumbra width with lower shadow bandwidth under DLSS.
        static const float2 blockerDisk[6] = {
            float2(.204,.000), float2(-.261,.239), float2(.040,-.455),
            float2(-.603,-.107), float2(.571,-.364), float2(-.191,.710)
        };
        static const float2 pcfDisk[8] = {
            float2(.204,.000), float2(-.261,.239), float2(.329,.429), float2(-.603,-.107),
            float2(.571,-.364), float2(-.191,.710), float2(-.364,-.701), float2(.791,.289)
        };
        const float softness=clamp(lightingResponse.y,.5,3);
        float blockerSum=0, blockers=0;
        [unroll] for(uint i=0;i<6;++i) {
            int2 pixel=int2(clamp(uv*sunCascadeScale(cascade)/shadowTexelSize+captureRotate(blockerDisk[i])*6*softness,
                0,sunCascadeScale(cascade)/shadowTexelSize-1));
            float z=directionalShadow.Load(int4(pixel,cascade,0));
            if(z<clip.z-bias){blockerSum+=z;blockers+=1;}
        }
        if(blockers>0) radius=clamp((clip.z-blockerSum/blockers)*9.5*span*
            .00465*softness/max(texelWorld,.001),.85,6.0);
        float filtered=0;
        [unroll] for(uint i=0;i<8;++i)
            filtered+=directionalShadow.SampleCmpLevelZero(shadowSampler,
                float3(sunCascadeUv(uv+captureRotate(pcfDisk[i])*radius*cascadeTexel,cascade),cascade),clip.z-bias);
        return filtered*.125;
    }
    if (shadowQuality > 1.5 && !reducedFilter) {
        float blockerSum = 0, blockers = 0;
        [unroll] for (uint i=0; i<4; ++i) {
            float2 offset = float2((i&1)?2:-2, (i&2)?2:-2);
            int2 pixel = int2(clamp(uv*sunCascadeScale(cascade) / shadowTexelSize + offset, 0, sunCascadeScale(cascade)/shadowTexelSize-1));
            float z = directionalShadow.Load(int4(pixel,cascade,0));
            if (z < clip.z-bias) { blockerSum += z; blockers += 1; }
        }
        // Finite solar disk; contact stays tight, detached shadows soften.
        if (blockers > 0) radius = clamp((clip.z-blockerSum/blockers)*9.5*span*
            .00465*clamp(lightingResponse.y,.5,3)/max(texelWorld,.001), .85, 2.5);
    }
    float visibility = 0;
    if (shadowQuality < .5 || reducedFilter) {
        [unroll] for (uint i=0;i<4;++i)
            visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                float3(sunCascadeUv(uv+captureRotate(float2((i&1)?.5:-.5,(i&2)?.5:-.5))*cascadeTexel,cascade),cascade),clip.z-bias);
        return visibility*.25;
    }
    [unroll] for(int y=-1;y<=1;++y) {
        [unroll] for(int x=-1;x<=1;++x) {
            float weight=(x==0?2:1)*(y==0?2:1);
            visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                float3(sunCascadeUv(uv+captureRotate(float2(x,y))*cascadeTexel*radius,cascade),cascade),clip.z-bias)*weight;
        }
    }
    return visibility/16;
#endif
}

float directionalShadowFactor(float3 position, float3 normal) {
    if (shadowEnabled < .5) return 1;
    const float facing = saturate(dot(normal,sunDirection));
    const float grazing = sqrt(saturate(1-facing*facing));
    const uint cascadeCount = uint(cascadeSpans.w);
    [unroll] for (uint cascade=0;cascade<3;++cascade) {
        if (cascade >= cascadeCount) break;
        // A receiver normal offset covers the filter footprint on grazing
        // walls. Depth bias alone either leaves PCF self-shadow stripes or
        // detaches curb contact by metres in the outer cascade.
        float3 receiver = position + normal * (cascadeSpans[cascade] *
            shadowTexelSize / sunCascadeScale(cascade) * grazing * 1.6);
        float3 clip = sunShadowClip(receiver,cascade);
        float edge = 1-max(abs(clip.x),abs(clip.y));
        if (edge <= .005 || clip.z <= 0 || clip.z >= 1) continue;
        float visibility = sampleSunCascade(clip,cascade,normal);
        float blend = smoothstep(.015,.18,edge);
        // The adjacent cascade can run another full PCSS filter. Keep that
        // texture work conditional on reaching the actual blend band.
        [branch] if (blend < 1 && cascade+1 < cascadeCount) {
            float3 nextReceiver = position + normal * (cascadeSpans[cascade+1] *
                shadowTexelSize / sunCascadeScale(cascade+1) * grazing * 1.6);
            float3 next = sunShadowClip(nextReceiver,cascade+1);
            visibility = lerp(sampleSunCascade(next,cascade+1,normal),visibility,blend);
        } else if (cascade+1 >= cascadeCount) visibility=lerp(1,visibility,blend);
        return lerp(1,visibility,shadowStrength);
    }
    return 1;
}
float directionalShadowFactorFast(float3 position, float3 normal) {
    if (shadowEnabled < .5) return 1;
    const float facing = saturate(dot(normal,sunDirection));
    const float grazing = sqrt(saturate(1-facing*facing));
    const uint cascadeCount = uint(cascadeSpans.w);
    [unroll] for (uint cascade=0;cascade<3;++cascade) {
        if (cascade >= cascadeCount) break;
        const float span = cascadeSpans[cascade];
        const float cascadeTexel = shadowTexelSize / sunCascadeScale(cascade);
        const float texelWorld = span * cascadeTexel;
        float3 receiver = position + normal * (texelWorld * grazing * 1.6);
        float3 clip = sunShadowClip(receiver,cascade);
        float edge = 1-max(abs(clip.x),abs(clip.y));
        if (edge <= .005 || clip.z <= 0 || clip.z >= 1) continue;
        float2 uv = float2(clip.x*.5+.5, .5-clip.y*.5);
        float bias = (.012 + texelWorld * .65) * materialTuning.z *
            (1 + (1-facing) * .7) / (9.5 * span);
        float visibility = directionalShadow.SampleCmpLevelZero(shadowSampler,
            float3(sunCascadeUv(uv,cascade),cascade),clip.z-bias);
        return lerp(1,visibility,shadowStrength);
    }
    return 1;
}
