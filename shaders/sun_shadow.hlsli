// Shared ABI with Dx12Renderer's 72-float, per-frame light CBV. All opaque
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
};

float3 sunShadowClip(float3 position, uint cascade) {
    float2 origin = cascade == 0 ? lightOriginXZ :
        (cascade == 1 ? cascadeOrigins.xy : cascadeOrigins.zw);
    float4 p = float4(position.x - origin.x, position.y, position.z - origin.y, 1);
    if (cascade == 0) return float3(dot(lightRow0,p), dot(lightRow1,p), dot(lightRow2,p));
    uint first = (cascade - 1) * 4;
    return float3(dot(cascadeRows[first],p), dot(cascadeRows[first+1],p), dot(cascadeRows[first+2],p));
}

float sampleSunCascade(float3 clip, uint cascade, float3 normal) {
    float2 uv = float2(clip.x*.5+.5, .5-clip.y*.5);
    float span = cascadeSpans[cascade];
    // Orthographic depth range is 9.5 * world span (RoadCamera contract).
    // Bias in metres avoids the former 0.0012 normalized bias moving contact
    // several metres away from tall buildings as the camera zoomed out.
    float texelWorld = span * shadowTexelSize;
    float bias = (.012 + texelWorld * .65) *
        (1 + (1-saturate(dot(normal,sunDirection))) * .7) / (9.5 * span);
    float radius = .85;
    if (shadowQuality > 1.5) {
        float blockerSum = 0, blockers = 0;
        [unroll] for (uint i=0; i<4; ++i) {
            float2 offset = float2((i&1)?2:-2, (i&2)?2:-2);
            int2 pixel = int2(clamp(uv / shadowTexelSize + offset, 0, 1/shadowTexelSize-1));
            float z = directionalShadow.Load(int4(pixel,cascade,0));
            if (z < clip.z-bias) { blockerSum += z; blockers += 1; }
        }
        // Finite solar disk; contact stays tight, detached shadows soften.
        if (blockers > 0) radius = clamp((clip.z-blockerSum/blockers)*9.5*span*
            .00465/max(texelWorld,.001), .85, 2.5);
    }
    float visibility = 0;
    if (shadowQuality < .5) {
        [unroll] for (uint i=0;i<4;++i)
            visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                float3(uv+float2((i&1)?.5:-.5,(i&2)?.5:-.5)*shadowTexelSize,cascade),clip.z-bias);
        return visibility*.25;
    }
    [unroll] for(int y=-1;y<=1;++y) {
        [unroll] for(int x=-1;x<=1;++x) {
            float weight=(x==0?2:1)*(y==0?2:1);
            visibility += directionalShadow.SampleCmpLevelZero(shadowSampler,
                float3(uv+float2(x,y)*shadowTexelSize*radius,cascade),clip.z-bias)*weight;
        }
    }
    return visibility/16;
}

float directionalShadowFactor(float3 position, float3 normal) {
    if (shadowEnabled < .5) return 1;
    [unroll] for (uint cascade=0;cascade<3;++cascade) {
        if (cascade >= uint(cascadeSpans.w)) break;
        // A receiver normal offset covers the filter footprint on grazing
        // walls. Depth bias alone either leaves PCF self-shadow stripes or
        // detaches curb contact by metres in the outer cascade.
        float grazing = sqrt(saturate(1-pow(saturate(dot(normal,sunDirection)),2)));
        float3 receiver = position + normal * (cascadeSpans[cascade] *
            shadowTexelSize * grazing * 1.6);
        float3 clip = sunShadowClip(receiver,cascade);
        float edge = 1-max(abs(clip.x),abs(clip.y));
        if (edge <= .005 || clip.z <= 0 || clip.z >= 1) continue;
        float visibility = sampleSunCascade(clip,cascade,normal);
        float blend = smoothstep(.015,.18,edge);
        if (blend < 1 && cascade+1 < uint(cascadeSpans.w)) {
            float3 nextReceiver = position + normal * (cascadeSpans[cascade+1] *
                shadowTexelSize * grazing * 1.6);
            float3 next = sunShadowClip(nextReceiver,cascade+1);
            visibility = lerp(sampleSunCascade(next,cascade+1,normal),visibility,blend);
        } else if (cascade+1 >= uint(cascadeSpans.w)) visibility=lerp(1,visibility,blend);
        return lerp(1,visibility,shadowStrength);
    }
    return 1;
}
