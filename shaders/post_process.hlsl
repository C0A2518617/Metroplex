struct FullscreenOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

Texture2D<float4> hdrScene : register(t0);
Texture2D<float> sceneDepth : register(t1);
Texture2D<float> ambientOcclusion : register(t2);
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
    return saturate(1.0f - normalized * aoStrength);
}

float3 acesFilm(float3 color) {
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((color * (a * color + b)) / (color * (c * color + d) + e));
}

float3 fxaaScene(float2 uv) {
    const float3 center = max(0.0f, hdrScene.SampleLevel(linearClamp, uv, 0.0f).rgb);
    const float3 north = max(0.0f, hdrScene.SampleLevel(linearClamp,
        uv + float2(0.0f, -inverseFullResolution.y), 0.0f).rgb);
    const float3 south = max(0.0f, hdrScene.SampleLevel(linearClamp,
        uv + float2(0.0f, inverseFullResolution.y), 0.0f).rgb);
    const float3 west = max(0.0f, hdrScene.SampleLevel(linearClamp,
        uv + float2(-inverseFullResolution.x, 0.0f), 0.0f).rgb);
    const float3 east = max(0.0f, hdrScene.SampleLevel(linearClamp,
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
    const float3 first = max(0.0f, hdrScene.SampleLevel(linearClamp,
        uv - direction * 0.55f, 0.0f).rgb);
    const float3 second = max(0.0f, hdrScene.SampleLevel(linearClamp,
        uv + direction * 0.55f, 0.0f).rgb);
    const float edgeStrength = saturate((range - max(0.025f, maximumLuma * 0.105f)) /
        max(range, 1.0e-4f));
    return lerp(center, (first + second) * 0.5f, edgeStrength * 0.72f);
}

float4 toneMapPS(FullscreenOutput input) : SV_TARGET {
    float3 color = fxaaScene(input.uv);
    if (nightFactor > 0.01f) {
        // Four stable taps are enough to make HDR lamp heads and windows read
        // as light sources without a costly full-resolution blur chain.
        static const float2 bloomDirections[4] = {
            float2(-1.0f, 0.0f), float2(1.0f, 0.0f),
            float2(0.0f, -1.0f), float2(0.0f, 1.0f)
        };
        float3 bloom = 0.0f;
        [unroll] for (uint bloomIndex = 0U; bloomIndex < 4U; ++bloomIndex) {
            const float3 sampleColor = max(0.0f, hdrScene.SampleLevel(linearClamp,
                input.uv + bloomDirections[bloomIndex] * inverseFullResolution * 3.5f, 0.0f).rgb);
            const float samplePeak = max(sampleColor.r, max(sampleColor.g, sampleColor.b));
            bloom += sampleColor * smoothstep(0.82f, 1.65f, samplePeak);
        }
        color += bloom * (nightFactor * 0.045f);
    }
    const float centerDepth = linearViewDepth(sceneDepth.SampleLevel(linearClamp, input.uv, 0.0f));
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
    color = acesFilm(color * exposure);
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    // Keep a small toe in dark scenes and reduce the previous over-contrast
    // push; this preserves material separation under night lighting.
    color += (1.0f - saturate(luminance * 3.0f)) * 0.012f;
    color = lerp(luminance.xxx, color, 1.015f);
    return float4(saturate(color), 1.0f);
}
