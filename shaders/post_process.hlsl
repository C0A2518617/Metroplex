struct FullscreenOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

Texture2D<float4> hdrScene : register(t0);
Texture2D<float> sceneDepth : register(t1);
Texture2D<float> ambientOcclusion : register(t2);
Texture2D<float4> temporalHistory : register(t3);
Texture2D<float4> temporalCurrent : register(t4);
Texture2D<float4> bloomHalf : register(t5);
Texture2D<float4> bloomQuarter : register(t6);
Texture2D<float4> photoPrepared : register(t7); // lit HDR + signed CoC in 1080p pixels
Texture2D<float4> photoFar : register(t8);
Texture2D<float4> photoNear : register(t9); // premultiplied foreground coverage
SamplerState linearClamp : register(s0);

#include "display_transfer.h"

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
};

bool cinemaEnabled() { return atmosphericWeatherPacked >= 4.0f; }
float weatherWetness() { return fmod(floor(atmosphericWeatherPacked * .5f + .0001f),2.0f); }

// World-direction sky: clouds and the solar aureole stay fixed in the world
// when the camera rotates. Reconstructing two points also supports orthographic
// cameras without treating screen Y as the horizon.
float3 skyRay(float2 uv) {
    float2 xy = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 a = float4(xy, 0.0f, 1.0f);
    // Widely separated interior depths reduce cancellation at high altitudes.
    float4 b = float4(xy, 0.999f, 1.0f);
    float4 p = float4(dot(currentInverseRow0, a), dot(currentInverseRow1, a),
        dot(currentInverseRow2, a), dot(currentInverseRow3, a));
    float4 q = float4(dot(currentInverseRow0, b), dot(currentInverseRow1, b),
        dot(currentInverseRow2, b), dot(currentInverseRow3, b));
    return normalize(q.xyz / q.w - p.xyz / p.w);
}

float cloudCorner(int2 p) {
    uint h=asuint(p.x)*0x9e3779b9U ^ asuint(p.y)*0x85ebca6bU;
    h^=h>>16U; h*=0x7feb352dU; h^=h>>15U; h*=0x846ca68bU; h^=h>>16U;
    return float(h & 0x00ffffffU)/16777215.0f;
}
float cloudNoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    int2 cell=int2(i);
    float4 n=float4(cloudCorner(cell),cloudCorner(cell+int2(1,0)),
        cloudCorner(cell+int2(0,1)),cloudCorner(cell+int2(1,1)));
    return lerp(lerp(n.x, n.y, f.x), lerp(n.z, n.w, f.x), f.y);
}

float cloudVolume(float3 p) {
    float layer=floor(p.y), f=frac(p.y);
    f=f*f*(3-2*f);
    return lerp(cloudNoise(p.xz+layer*float2(51.7f,29.3f)),
        cloudNoise(p.xz+(layer+1)*float2(51.7f,29.3f)),f);
}

float3 atmosphericSky(float3 ray) {
    float elevation = max(0.0f, ray.y);
    float horizon = exp2(-elevation * 10.0f);
    float solarElevation = sin((skySunDirection.w * 24.0f - 6.0f) * 0.261799388f);
    float twilight = smoothstep(-0.30f, -0.03f, solarElevation) *
        (1.0f - smoothstep(0.08f, 0.60f, solarElevation));
    float morning = 1.0f - smoothstep(0.45f,0.55f,skySunDirection.w);
    float facingSun = pow(saturate(dot(ray, skySunDirection.xyz)), 5.0f);
    float3 zenith = lerp(float3(0.008f,0.014f,0.035f),
        float3(0.045f,0.19f,0.42f), daylight);
    zenith = lerp(zenith, lerp(float3(0.12f,0.085f,0.23f),
        float3(0.045f,0.08f,0.18f),morning), twilight * 0.65f);
    float3 horizonColor = lerp(float3(0.028f,0.040f,0.070f),
        float3(0.38f,0.56f,0.72f), daylight);
    float3 twilightHorizon = lerp(float3(0.84f,0.32f,0.16f),
        float3(0.40f,0.32f,0.34f),morning);
    horizonColor = lerp(horizonColor, twilightHorizon,
        twilight * (0.48f + 0.42f * facingSun));
    float3 color = lerp(zenith, horizonColor, horizon);
    // A high, thin cloud layer with a stable multiscale pattern. The fade at
    // the horizon prevents aliasing where the plane tends to infinity.
    float2 p = ray.xz / max(0.12f, elevation + 0.12f) * 1.8f;
    float cloud = cloudNoise(p) * 0.50f + cloudNoise(p * 2.07f + 7.1f) * 0.27f +
        cloudNoise(p * 4.13f - 3.7f) * 0.15f + cloudNoise(p * 8.21f + 2.4f) * 0.08f;
    float coverage = smoothstep(0.52f, 0.75f, cloud) *
        smoothstep(0.01f, 0.16f, elevation) * 0.72f;
    float3 cloudColor = lerp(float3(0.07f,0.085f,0.14f),
        float3(0.73f,0.77f,0.80f), daylight);
    cloudColor = lerp(cloudColor, lerp(float3(0.80f,0.39f,0.26f),
        float3(0.54f,0.39f,0.43f),morning), twilight * 0.72f);
    if (cinemaEnabled() && ray.y > .04f) {
        // Integrate a continuous 3D density, not repeated 2D cloud sheets.
        // Closely spaced samples avoid the visible strata of the initial slab.
        float transmittance=1.0f;
        float3 scattering=0.0f;
        float3 eye=float3(cinematicCamera.x,cameraWorldHeight,cinematicCamera.y);
        float2 wind=float2(1.3f,.4f)*cinematicCamera.z;
        [loop] for (uint layer=0;layer<24; ++layer) {
            float altitude=1200.0f+(float(layer)+.5f)*15.0f;
            float distanceToLayer=(altitude-eye.y)/max(ray.y,.025f);
            float3 p=eye+ray*max(0.0f,distanceToLayer);
            float3 uv=float3((p.x+wind.x)/420.0f,(altitude-1200)/230.0f,(p.z+wind.y)/420.0f);
            float density=cloudVolume(uv)*.72f+cloudVolume(uv*2.13f+7.1f)*.28f;
            density=saturate((density-.54f)*4.0f)*sin((float(layer)+.5f)*.13089969f);
            density*=smoothstep(.025f,.13f,ray.y)*(distanceToLayer>0.0f?1.0f:0.0f);
            float towardSun=cloudVolume(uv+skySunDirection.xyz*.32f);
            float lighting=.45f+.55f*saturate(1.0f-(towardSun-.45f)*2.8f);
            float extinction=1.0f-exp(-density*.14f/max(ray.y,.2f));
            scattering+=cloudColor*lighting*extinction*transmittance;
            transmittance*=1.0f-extinction;
        }
        color=color*transmittance+scattering;
        coverage=1.0f-transmittance;
    } else color = lerp(color, cloudColor, coverage);
    float sunDot = saturate(dot(ray, skySunDirection.xyz));
    color += float3(1.0f,0.65f,0.32f) * pow(sunDot, 80.0f) * daylight * 0.24f;
    color += float3(2.6f,1.7f,0.95f) * smoothstep(0.99990f,0.99998f,sunDot) *
        smoothstep(0.0f,0.035f,solarElevation) * (1.0f - coverage);
    float3 rainySky = lerp(float3(0.03f,0.05f,0.072f),
        float3(0.245f,0.285f,0.315f), daylight);
    return lerp(color, rainySky, weatherWetness() * 0.68f);
}

float atmosphericStrengthValue() { return fmod(atmosphericWeatherPacked, 2.0f); }

FullscreenOutput mainVS(uint vertexId : SV_VertexID) {
    FullscreenOutput output;
    output.uv = float2((vertexId << 1) & 2, vertexId & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f),
        0.0f, 1.0f);
    return output;
}

float linearViewDepth(float depth) {
    return projectionB / max(1.0e-5f, projectionA - depth);
}

float3 reconstructViewPosition(float2 uv, float depth) {
    const float viewDepth = linearViewDepth(depth);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    return float3(ndc.x * viewDepth * tanHalfFov * aspectRatio,
        ndc.y * viewDepth * tanHalfFov, viewDepth);
}

float ssaoPS(FullscreenOutput input) : SV_TARGET {
    const float centerDepth = sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f);
    if (centerDepth >= 0.999999f || aoStrength <= 0.0f) return 1.0f;

    const float3 center = reconstructViewPosition(input.uv, centerDepth);
    const float3 dx = ddx(center);
    const float3 dy = ddy(center);
    float3 normal = normalize(cross(dx, dy));
    if (normal.z > 0.0f) normal = -normal;

    static const float2 sampleDirections[12] = {
        float2(1.0000f, 0.0000f), float2(0.4330f, 0.7500f),
        float2(-0.2500f, 0.4330f), float2(-1.0000f, 0.0000f),
        float2(-0.4330f, -0.7500f), float2(0.2500f, -0.4330f),
        float2(0.6235f, 0.7818f), float2(-0.7818f, 0.6235f),
        float2(-0.6235f, -0.7818f), float2(0.7818f, -0.6235f),
        float2(0.0000f, 0.5200f), float2(0.0000f, -0.8200f)
    };
    const float projectedRadius = min(0.075f,
        aoRadius / max(center.z, 0.25f) / max(0.25f, 2.0f * tanHalfFov));

    float occlusion = 0.0f;
    float weightSum = 0.0f;
    [unroll] for (uint index = 0U; index < 12U; ++index) {
        // A screen-space random rotation made stationary materials look grainy
        // and caused the pattern to crawl whenever the camera moved.  The
        // symmetric fixed kernel is temporally stable; the composite pass below
        // removes the remaining low-resolution quantisation.
        const float2 direction = sampleDirections[index];
        const float radiusScale = 0.32f + 0.68f * (float(index) + 0.5f) / 12.0f;
        const float2 sampleUv = input.uv + direction * projectedRadius * radiusScale /
            float2(max(aspectRatio, 0.25f), 1.0f);
        const float sampleDepth = sceneDepth.SampleLevel(linearClamp, sampleUv, 0.0f);
        if (sampleDepth >= 0.999999f) continue;
        const float3 samplePosition = reconstructViewPosition(sampleUv, sampleDepth);
        const float3 delta = samplePosition - center;
        const float distanceToSample = length(delta);
        const float rangeWeight = saturate(1.0f - distanceToSample / max(aoRadius, 0.01f));
        const float hemisphere = saturate(dot(normal, delta / max(distanceToSample, 1.0e-4f)) - aoBias);
        const float weight = rangeWeight * rangeWeight;
        occlusion += hemisphere * weight;
        weightSum += weight;
    }
    const float normalized = weightSum > 0.0f ? occlusion / weightSum : 0.0f;
    // The broad twelve-tap term anchors whole masses. A second sub-two-pixel
    // term supplies restrained contact at wheels, curbs and building feet
    // without increasing the directional shadow-map resolution.
    static const float2 contactDirections[4] = {
        float2(-1.0f, 0.0f), float2(1.0f, 0.0f),
        float2(0.0f, -1.0f), float2(0.0f, 1.0f)
    };
    float contact = 0.0f;
    [unroll] for (uint contactIndex = 0U; contactIndex < 4U; ++contactIndex) {
        const float2 sampleUv = input.uv + contactDirections[contactIndex] *
            inverseFullResolution * 1.65f;
        const float sampleDepth = sceneDepth.SampleLevel(linearClamp, sampleUv, 0.0f);
        if (sampleDepth >= 0.999999f) continue;
        const float sampleViewDepth = linearViewDepth(sampleDepth);
        const float frontDelta = center.z - sampleViewDepth;
        const float contactRange = max(0.10f, center.z * 0.0045f);
        contact += smoothstep(0.006f, contactRange, frontDelta) *
            (1.0f - smoothstep(contactRange, contactRange * 3.5f, frontDelta));
    }
    return saturate(1.0f - normalized * aoStrength -
        contact * 0.04f * aoStrength);
}

float3 acesFilm(float3 color) {
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((color * (a * color + b)) / (color * (c * color + d) + e));
}

float4 temporalResolvePS(FullscreenOutput input) : SV_TARGET {
    const float3 current = max(0.0f, hdrScene.SampleLevel(linearClamp, input.uv, 0.0f).rgb);
    if (temporalBlend <= 0.0f || historyValid < 0.5f)
        return float4(current, 1.0f);

    const float depth = sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f);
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
    if (!validUv) return float4(current, 1.0f);

    float3 neighborhoodMin = current;
    float3 neighborhoodMax = current;
    static const float2 clampDirections[4] = {
        float2(-1.0f, 0.0f), float2(1.0f, 0.0f),
        float2(0.0f, -1.0f), float2(0.0f, 1.0f)
    };
    float depthMinimum = depth;
    float depthMaximum = depth;
    [unroll] for (uint index = 0U; index < 4U; ++index) {
        const float2 sampleUv = input.uv + clampDirections[index] * inverseFullResolution;
        const float3 sampleColor = max(0.0f,
            hdrScene.SampleLevel(linearClamp, sampleUv, 0.0f).rgb);
        neighborhoodMin = min(neighborhoodMin, sampleColor);
        neighborhoodMax = max(neighborhoodMax, sampleColor);
        const float sampleDepth = sceneDepth.SampleLevel(linearClamp, sampleUv, 0.0f);
        depthMinimum = min(depthMinimum, sampleDepth);
        depthMaximum = max(depthMaximum, sampleDepth);
    }
    const float3 neighborhoodExtent = max(float3(0.012f, 0.012f, 0.012f),
        (neighborhoodMax - neighborhoodMin) * 0.08f);
    float3 history = max(0.0f,
        temporalHistory.SampleLevel(linearClamp, previousUv, 0.0f).rgb);
    history = clamp(history, neighborhoodMin - neighborhoodExtent,
        neighborhoodMax + neighborhoodExtent);

    const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);
    const float currentLuma = dot(current, lumaWeights);
    const float historyLuma = dot(history, lumaWeights);
    const float reactive = saturate(abs(currentLuma - historyLuma) /
        max(0.06f, max(currentLuma, historyLuma) * 0.32f));
    const float depthEdge = saturate((depthMaximum - depthMinimum) * 1800.0f);
    const float historyWeight = temporalBlend * (1.0f - reactive * 0.82f) *
        (1.0f - depthEdge * 0.38f);
    return float4(lerp(current, history, historyWeight), 1.0f);
}

float4 bloomExtractPS(FullscreenOutput input) : SV_TARGET {
    if (nightFactor <= 0.01f && !cinemaEnabled()) return 0.0f;
    const float2 offset = inverseFullResolution * 0.55f;
    const float3 color = (
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, offset.y), 0.0f).rgb) * 0.25f;
    const float peak = max(color.r, max(color.g, color.b));
    const float softThreshold = smoothstep(0.88f, 1.75f, peak);
    return float4(max(0.0f, color) * softThreshold * (cinemaEnabled()?1.0f:nightFactor), 1.0f);
}

float4 bloomDownsamplePS(FullscreenOutput input) : SV_TARGET {
    const float2 texel = inverseBloomHalfResolution;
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

float3 fxaaScene(float2 uv) {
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
float3 cinemaScreenLighting(float2 uv,float depth,float3 color) {
    if (depth>=.999999f || cinematicCamera.w>=2.0f) return color;
    float3 p=reconstructViewPosition(uv,depth);
    if (p.z>2500.0f) return color;
    // Derivatives at silhouette discontinuities are rejected below.
    float3 n=normalize(cross(ddx(p),ddy(p))+1.e-8f);
    if (dot(n,p)>0.0f) n=-n;
    float edge=max(length(ddx(p)),length(ddy(p)));
    if (edge>max(3.0f,p.z*.015f)) return color;
    if(nightFactor>.001f) {
        // Receiver colour is a radiance-derived approximation until a material
        // G-buffer is available. Unlike the former road-UV field, the emitter
        // has a real location and lights walls, vehicles, props and ground alike.
        // Preserve material response without turning every dark receiver into
        // white diffuse paint. This remains an approximation without albedo.
        float3 receiver=min(color/max(.16f,daylight*.35f+nightFactor*.20f),.65f);
        [loop] for(uint lamp=0;lamp<64;++lamp) {
            const float4 source=localLamps[lamp];
            if(source.w<=0) break;
            float3 delta=source.xyz-p;
            float distance=length(delta);
            if(distance>=source.w) continue;
            float weight=saturate(dot(n,delta/max(.01f,distance)))*
                pow(saturate(1-distance/source.w),2)*.42f;
            // Shielded street fixtures light downward, not the treetops/sky.
            weight*=smoothstep(.02f,.35f,dot(delta/max(.01f,distance),localLampUpCutoff.xyz));
            // A screen-depth ray catches visible walls between lamp and receiver.
            // Off-screen/hidden blockers are a documented limitation, not RT.
            [unroll] for(uint step=1;step<=8 && weight>.001f;++step) {
                float3 q=p+n*.08f+delta*(float(step)/9);
                if(q.z<=.01f) continue;
                float2 rUv=float2(.5f+q.x/(2*q.z*tanHalfFov*aspectRatio),.5f-q.y/(2*q.z*tanHalfFov));
                if(any(rUv<0)||any(rUv>1)) continue;
                // Thin foreground wires are not a reliable occluder in a
                // single-layer depth image. Require a solid, pixel-wide
                // neighbourhood, then soften the visibility transition.
                float blocker=sceneDepth.SampleLevel(linearClamp,rUv,0);
                blocker=max(blocker,sceneDepth.SampleLevel(linearClamp,rUv+float2(inverseFullResolution.x,0),0));
                blocker=max(blocker,sceneDepth.SampleLevel(linearClamp,rUv-float2(inverseFullResolution.x,0),0));
                blocker=max(blocker,sceneDepth.SampleLevel(linearClamp,rUv+float2(0,inverseFullResolution.y),0));
                blocker=max(blocker,sceneDepth.SampleLevel(linearClamp,rUv-float2(0,inverseFullResolution.y),0));
                float difference=q.z-linearViewDepth(blocker);
                float thickness=max(.25f,q.z*.002f);
                if(blocker<.999999f && difference<distance*1.1f)
                    weight*=1-smoothstep(thickness,thickness+.65f,difference);
            }
            color+=receiver*float3(1,.79f,.52f)*weight*nightFactor*
                (1-smoothstep(160.0f,220.0f,p.z));
        }
    }
    if (!cinemaEnabled()) return color;
    // Screen-space diffuse colour bleed, not full GI. Nearby visible surfaces
    // only; distance/hemisphere rejection prevents distant roofs bleeding in.
    float3 bounce=0.0f;
    [loop] for (uint j=0;j<16;++j) {
        float angle=(float(j%8)+.5f+float(j/8)*.5f)*.78539816f;
        float radius = j < 8U ? .7f : 2.0f;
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
        [unroll] for(uint step=1;step<=4;++step) {
            float3 q=p+n*.035f+delta*(float(step)/5.0f);
            float2 rUv=float2(.5f+q.x/(2*q.z*tanHalfFov*aspectRatio),
                .5f-q.y/(2*q.z*tanHalfFov));
            float blocker=sceneDepth.SampleLevel(linearClamp,rUv,0);
            if(blocker<.999999f && linearViewDepth(blocker)<q.z-max(.06f,distance*.025f))
                weight=0.0f;
        }
        float3 source=hdrScene.SampleLevel(linearClamp,qUv,0).rgb;
        // Bright visible windows/signs contribute at night without lifting
        // every unlit surface. Receiver tint is a bounded radiance proxy,
        // not a new albedo G-buffer or off-screen point-light system.
        float luminous=smoothstep(.35f,1.15f,max(source.r,max(source.g,source.b)));
        bounce+=min(source,4.0f)*weight*(.5f+luminous*nightFactor*4.0f);
    }
    color+=min(bounce*.035f,.24f)*saturate(color*3.0f+.16f);
    // Alpha >1 is written ONLY by opted-in opaque glass / wet road materials.
    float reflectivity=saturate(hdrScene.SampleLevel(linearClamp,uv,0).a-1.0f);
    if (reflectivity<=.02f) return color;
    float3 direction=reflect(normalize(p),n);
    float previousDelta=-1.0f;
    float previousTravel=0.0f;
    [loop] for (uint i=1;i<=24;++i) {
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
    if (!cinemaEnabled() || cinematicCamera.w<.5f || cinematicCamera.w>=2.0f || depth>=.999999f) return color;
    float3 center=temporalCurrent.SampleLevel(linearClamp,uv,0).rgb;
    float2 radial=(uv-.5f)*inverseFullResolution*1.1f;
    // Subpixel lateral chromatic aberration; never offsets HUD or depth.
    color.r+=temporalCurrent.SampleLevel(linearClamp,uv+radial,0).r-center.r;
    color.b+=temporalCurrent.SampleLevel(linearClamp,uv-radial,0).b-center.b;
    if (historyValid<.5f || photoBlurStrength>0.0f) return max(0.0f,color);
    float4 clip=float4(uv.x*2-1,1-uv.y*2,depth,1);
    float4 world=float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
        dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
    world/=world.w; world.xz+=cameraOriginDeltaXZ;
    float4 previous=float4(dot(previousClipRow0,world),dot(previousClipRow1,world),
        dot(previousClipRow2,world),dot(previousClipRow3,world));
    if(previous.w<=0) return max(0.0f,color);
    float2 oldUv=float2(previous.x/previous.w*.5f+.5f,.5f-previous.y/previous.w*.5f);
    float2 velocity=(oldUv-uv)*.3f;
    float pixels=length(velocity/inverseFullResolution);
    if(pixels<1.0f) return max(0.0f,color); // ignore TAA jitter
    velocity*=min(1.0f,6.0f/max(1.0f,pixels));
    float3 blurred=center; float weight=1;
    [unroll] for(uint i=1;i<=4;++i) {
        float2 sampleUv=uv+velocity*(float(i)/4-.5f);
        if(any(sampleUv<0)||any(sampleUv>1)) continue;
        float sampledDepth=sceneDepth.SampleLevel(linearClamp,sampleUv,0);
        if(abs(linearViewDepth(sampledDepth)-linearViewDepth(depth))>max(.25f,linearViewDepth(depth)*.01f)) continue;
        blurred+=temporalCurrent.SampleLevel(linearClamp,sampleUv,0).rgb; weight+=1;
    }
    return max(0.0f,color+(blurred/weight-center)*.65f);
}

float3 litScene(FullscreenOutput input) {
    float3 color = fxaaScene(input.uv);
    const float sceneDepthValue = sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f);
    color=cinemaScreenLighting(input.uv,sceneDepthValue,color);
    color=cinemaLens(input.uv,sceneDepthValue,color);
    if (nightFactor > 0.01f || cinemaEnabled()) {
        // Two reduced-resolution scales separate tight window halos from the
        // broader station/street-light falloff without blurring daytime edges.
        const float3 tightBloom = bloomHalf.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        const float3 broadBloom = bloomQuarter.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        color += (tightBloom * 0.034f + broadBloom * 0.064f) * (cinemaEnabled()?1.0f:nightFactor);
    }
    if (sceneDepthValue >= 0.999999f) {
        color = atmosphericSky(skyRay(input.uv));
    }
    const float centerDepth = linearViewDepth(sceneDepthValue);
    float ao = 0.0f;
    float aoWeight = 0.0f;
    static const float2 aoOffsets[9] = {
        float2(-1.0f, -1.0f), float2(0.0f, -1.0f), float2(1.0f, -1.0f),
        float2(-1.0f, 0.0f), float2(0.0f, 0.0f), float2(1.0f, 0.0f),
        float2(-1.0f, 1.0f), float2(0.0f, 1.0f), float2(1.0f, 1.0f)
    };
    [unroll] for (uint index = 0U; index < 9U; ++index) {
        const float2 sampleUv = input.uv + aoOffsets[index] * inverseAoResolution;
        const float sampleViewDepth = linearViewDepth(sceneDepth.SampleLevel(linearClamp, sampleUv, 0.0f));
        const float depthWeight = abs(sampleViewDepth - centerDepth) <= max(0.08f, centerDepth * 0.006f) ? 1.0f : 0.0f;
        const float spatialWeight = index == 4U ? 2.0f :
            ((index & 1U) != 0U ? 1.0f : 0.72f);
        const float weight = depthWeight * spatialWeight;
        ao += ambientOcclusion.SampleLevel(linearClamp, sampleUv, 0.0f) * weight;
        aoWeight += weight;
    }
    ao /= max(aoWeight, 1.0e-4f);
    color *= ao;
    if (cinemaEnabled() && sceneDepthValue < .999999f) {
        float4 clip=float4(input.uv.x*2-1,1-input.uv.y*2,sceneDepthValue,1);
        float4 world=float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
            dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
        world/=world.w;
        float lowAir=exp(-max(0.0f,world.y)*.0035f);
        float haze=(1-exp(-max(0.0f,centerDepth-80.0f)*.00014f))*lowAir;
        float facingSun=pow(saturate(dot(skyRay(input.uv),skySunDirection.xyz)),8);
        float3 air=lerp(float3(.22f,.30f,.40f),float3(.56f,.39f,.22f),facingSun*.6f);
        color=lerp(color,air*daylight+float3(.015f,.025f,.055f)*nightFactor,haze);
    }
    const float atmosphericStrength = atmosphericStrengthValue();
    const float rainWetness = weatherWetness();
    if (sceneDepthValue < 0.999999f &&
        (atmosphericStrength > 0.0f || rainWetness > 0.0f)) {
        // Extinction follows camera-to-surface distance, not the zoom target.
        // A fixed clear foreground keeps street views crisp without making
        // distant haze jump whenever the camera's target distance changes.
        const float distanceBehindTarget = max(0.0f, length(reconstructViewPosition(input.uv,sceneDepthValue)) - 80.0f);
        // All limits are in metres and independent of the zoom level.
        const float fogStart = 120.0f;
        const float fogEnd = 1800.0f;
        const float depthFog = smoothstep(fogStart, fogEnd, distanceBehindTarget);
        const float horizonWeight = lerp(0.78f, 1.12f,
            saturate(1.0f - input.uv.y));
        const float3 viewRay = skyRay(input.uv);
        const float3 fogColor = atmosphericSky(normalize(float3(viewRay.x, 0.025f, viewRay.z)));
        const float3 rainyFog = lerp(float3(0.045f, 0.060f, 0.080f),
            float3(0.29f, 0.32f, 0.34f), daylight);
        const float3 activeFog = lerp(fogColor, rainyFog, rainWetness);
        // Keep depth separation in clear weather without laying a bright
        // veil across every street. Rain retains its separate haze term.
        const float clearAir = 0.65f;
        const float weatherHaze = atmosphericStrength * clearAir + rainWetness * 0.24f;
        const float aerialDepth = 1.0f - exp(-distanceBehindTarget * 0.0010f);
        const float aerialHaze = aerialDepth * saturate(atmosphericStrength * 3.0f) * 0.60f * clearAir;
        color = lerp(color, activeFog, saturate((depthFog * horizonWeight *
            weatherHaze + aerialHaze) * lerp(0.58f, 1.0f, daylight)));
    }
    // Fade the actual distant world into the SAME sky used above. Applies to
    // all surfaces (including safety terrain) and not just a screen-Y strip.
    // No fictitious population/buildings or transparent ground are introduced.
    if (horizonHaze > 0.0f && sceneDepthValue < 0.999999f) {
        const float3 ray = skyRay(input.uv);
        color = metropolisAerialColor(color,centerDepth,
            cameraWorldHeight/max(.05f,2.0f*tanHalfFov),
            atmosphericSky(normalize(float3(ray.x,.06f,ray.z))),daylight,horizonHaze);
        const float lowView = (1.0f - smoothstep(1200.0f, 3200.0f, cameraWorldHeight)) *
            (1.0f - smoothstep(0.35f,0.65f,abs(ray.y)));
        const float4 clip = float4(input.uv.x*2.0f-1.0f,1.0f-input.uv.y*2.0f,sceneDepthValue,1.0f);
        const float4 position = float4(dot(currentInverseRow0,clip),dot(currentInverseRow1,clip),
            dot(currentInverseRow2,clip),dot(currentInverseRow3,clip));
        const float2 worldXZ = position.xz / position.w;
        const float2 outside = max(horizonCityBounds.xy-worldXZ,worldXZ-horizonCityBounds.zw);
        const float edgeDistance = max(outside.x,outside.y);
        // Only distant outskirts disappear into haze; nearby land at the city
        // boundary stays readable. Overview maps keep their real geography.
        const float outskirts = smoothstep(-180.0f,280.0f,edgeDistance) * smoothstep(350.0f,1400.0f,centerDepth);
        const float haze = max(smoothstep(2200.0f,6800.0f,centerDepth),outskirts) * lowView;
        color = lerp(color, atmosphericSky(ray), haze);
    }
    return color;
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
    // Reciprocal-depth lens response, with a deliberately broad in-focus
    // district for station photography. Negative is foreground, positive far.
    const float defocus = max(0.0f, abs(delta) - sharpRange) /
        max(1.0f, viewDepth);
    return sign(delta) * 8.0f * saturate(defocus * 2.0f) * photoBlurStrength;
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
    const int2 pixel = int2(input.position.xy);
    // Never interpolate non-linear depth across a silhouette.
    const float depth = linearViewDepth(sceneDepth.Load(int3(pixel, 0)));
    return float4(litScene(input), signedPhotoCoC(depth));
}

struct PhotoLayers {
    float4 farLayer : SV_TARGET0;
    float4 nearLayer : SV_TARGET1;
};

PhotoLayers photoBokehPS(FullscreenOutput input) {
    const float maxRadius = 8.0f * max(0.05f,photoBlurStrength);
    const float2 pixelSize = float2(inverseFullResolution.x / inverseFullResolution.y, 1.0f) / 1080.0f;
    const float4 center = photoPrepared.SampleLevel(linearClamp, input.uv, 0);
    float3 farColor = 0.0f, nearColor = 0.0f;
    float farWeight = 0.0f, nearCoverage = 0.0f;
    // Area-uniform, fixed disk: stable while moving, circular rather than a
    // horizontal/vertical box blur. Half-resolution evaluation bounds the cost.
    [loop] for (uint i = 0; i < 128; ++i) {
        const float angle = float(i) * 2.39996323f;
        const float distance = maxRadius * sqrt((float(i) + .5f) / 128.0f);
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
    const float coverage = saturate(nearCoverage * maxRadius * maxRadius / 128.0f);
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
        const float depth = linearViewDepth(sceneDepth.Load(int3(int2(input.position.xy),0)));
        return float4(saturate(resolvedPhotoFocus()/2000.0f),saturate(depth/2000.0f),
            saturate(0.5f+signedPhotoCoC(depth)/32.0f),1.0f);
    }
    float3 color = photoBlurStrength > 0.0f ? photoComposite(input.uv) : litScene(input);
    if (photoFocusDepth < 0.0f) return float4(color, 1.0f); // linear test chart
    const float atmosphericStrength = atmosphericStrengthValue();
    const float rainWetness = weatherWetness();
    // Recalibrate the legacy exposure for display-encoded SDR; the former
    // settings compensated for direct linear values in an UNORM swapchain.
    color = acesFilm(color * exposure * (cinemaEnabled()? .79f : .68f) * lerp(1.0f,1.20f,photoGradeStrength));
    // A gentle SDR midtone curve restores separation after display encoding.
    // Preserve deep-night visibility; daytime pale walls need a firmer toe.
    color = pow(saturate(color), lerp(1.0f, 1.18f, daylight));
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    // Display encoding already lifts shadow detail. Only deep night needs a
    // tiny toe; the old constant pedestal flattened clear daylight facades.
    color += (1.0f - saturate(luminance * 3.0f)) * 0.003f * nightFactor;
    color = lerp(luminance.xxx, color, 1.12f);
    if (cinemaEnabled()) {
        // A restrained photographic print response. No fake detail sharpening.
        color=lerp(dot(color,float3(.2126f,.7152f,.0722f)).xxx,color,.92f);
        // Material/light colour supplies the palette, not a second blue/orange
        // transform layered over the time-of-day and optional Photo grades.
        float2 frame=(input.uv-.5f)*float2(1,.75f);
        color*=1.0f-.14f*smoothstep(.08f,.4f,dot(frame,frame));
    }
    // Restrained split-tone grading makes the time of day coherent while
    // retaining authored road, zoning and transit colors.
    const float3 shadowTint = lerp(float3(0.955f, 0.975f, 1.045f),
        float3(0.975f, 0.995f, 1.025f), daylight);
    const float3 highlightTint = lerp(float3(1.035f, 0.995f, 0.925f),
        float3(1.018f, 1.008f, 0.982f), daylight);
    color *= lerp(shadowTint, highlightTint, smoothstep(0.10f, 0.78f, luminance));
    // A restrained dusk-only grade ties warm glazing to violet ambient shade.
    // Daylight, deep night and diagnostic material views retain their palette.
    const float duskGrade = smoothstep(0.12f, 0.40f, daylight) *
        (1.0f - smoothstep(0.70f, 0.98f, daylight)) *
        saturate(atmosphericStrength * 5.0f) *
        smoothstep(0.5f,0.6f,skySunDirection.w);
    const float3 duskTint = lerp(float3(1.045f,0.90f,1.075f),
        float3(1.055f,0.985f,0.945f), smoothstep(0.08f,0.65f,luminance));
    color *= lerp(1.0f.xxx, duskTint, duskGrade);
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
    if (horizonHaze>0.0f && sceneDepth.Load(int3(int2(input.position.xy),0))<.999999f)
        color=calmMetropolisShadows(color,daylight);
    if (cinemaEnabled() && fmod(cinematicCamera.w,2.0f)>.5f) {
        float grain=frac(sin(dot(floor(input.position.xy),float2(12.9898f,78.233f))+
            floor(cinematicCamera.z*24.0f))*43758.5453f)-.5f;
        color+=grain*.003f*(.3f+sqrt(saturate(luminance)));
    }
    // lighting above operate before display encoding; encode exactly once.
    return float4(linear_to_display(color.r), linear_to_display(color.g),
        linear_to_display(color.b), 1.0f);
}
