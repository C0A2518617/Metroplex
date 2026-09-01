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
SamplerState linearClamp : register(s0);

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
    float atmosphericStrength;
};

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
    if (nightFactor <= 0.01f) return 0.0f;
    const float2 offset = inverseFullResolution * 0.55f;
    const float3 color = (
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, -offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(-offset.x, offset.y), 0.0f).rgb +
        temporalCurrent.SampleLevel(linearClamp, input.uv + float2(offset.x, offset.y), 0.0f).rgb) * 0.25f;
    const float peak = max(color.r, max(color.g, color.b));
    const float softThreshold = smoothstep(0.88f, 1.75f, peak);
    return float4(max(0.0f, color) * softThreshold * nightFactor, 1.0f);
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

float4 toneMapPS(FullscreenOutput input) : SV_TARGET {
    float3 color = fxaaScene(input.uv);
    if (nightFactor > 0.01f) {
        // Two reduced-resolution scales separate tight window halos from the
        // broader station/street-light falloff without blurring daytime edges.
        const float3 tightBloom = bloomHalf.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        const float3 broadBloom = bloomQuarter.SampleLevel(linearClamp, input.uv, 0.0f).rgb;
        color += (tightBloom * 0.034f + broadBloom * 0.064f) * nightFactor;
    }
    const float sceneDepthValue = sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f);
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
    if (sceneDepthValue < 0.999999f && atmosphericStrength > 0.0f) {
        // View depth includes the camera-to-target distance. Remove that stable
        // baseline so fog measures how far a surface sits behind the focal
        // district rather than making every close isometric view equally hazy.
        const float cameraDistance = cameraWorldHeight /
            max(0.05f, 2.0f * tanHalfFov);
        const float distanceBehindTarget = max(0.0f, centerDepth - cameraDistance);
        // Begin only beyond the focal district, but use a compact enough
        // transition that the far third of a store-page overview actually
        // separates from the foreground. Close station/vehicle shots still
        // have no surface far enough behind the target to enter this range.
        const float fogStart = max(24.0f, cameraWorldHeight * 0.04f);
        const float fogEnd = fogStart + max(180.0f, cameraWorldHeight * 0.72f);
        const float depthFog = smoothstep(fogStart, fogEnd, distanceBehindTarget);
        const float horizonWeight = lerp(0.78f, 1.12f,
            saturate(1.0f - input.uv.y));
        const float3 fogColor = lerp(float3(0.025f, 0.040f, 0.085f),
            float3(0.30f, 0.36f, 0.42f), daylight);
        color = lerp(color, fogColor, depthFog * horizonWeight *
            atmosphericStrength * lerp(0.58f, 1.0f, daylight));
    }
    color = acesFilm(color * exposure);
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    // Keep a small toe in dark scenes and reduce the previous over-contrast
    // push; this preserves material separation under night lighting.
    color += (1.0f - saturate(luminance * 3.0f)) * 0.012f;
    color = lerp(luminance.xxx, color, 1.018f);
    // Restrained split-tone grading makes the time of day coherent while
    // retaining authored road, zoning and transit colors.
    const float3 shadowTint = lerp(float3(0.955f, 0.975f, 1.045f),
        float3(0.975f, 0.995f, 1.025f), daylight);
    const float3 highlightTint = lerp(float3(1.035f, 0.995f, 0.925f),
        float3(1.018f, 1.008f, 0.982f), daylight);
    color *= lerp(shadowTint, highlightTint, smoothstep(0.10f, 0.78f, luminance));
    return float4(saturate(color), 1.0f);
}
