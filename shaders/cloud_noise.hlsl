RWTexture3D<unorm float4> cloudBaseOut : register(u0);
RWTexture3D<unorm float4> cloudDetailOut : register(u1);

cbuffer CloudNoiseConstants : register(b0) {
    uint noiseMode; // 0 = 128^3 base Perlin-Worley, 1 = 32^3 detail Worley
};

int3 wrapCell(int3 c, int period) {
    return ((c % period) + period) % period;
}

uint3 pcg3d(uint3 v) {
    v = v * 1664525U + 1013904223U;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16U;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}

float3 hash33(int3 p) {
    return float3(pcg3d(asuint(p)) & 0x00ffffffU) * (1.0f / 16777215.0f);
}

float perlin3D(float3 uvw, int period) {
    const float3 p = uvw * float(period);
    const int3 i = int3(floor(p));
    const float3 f = frac(p);
    const float3 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);

    float c000 = dot(normalize(hash33(wrapCell(i + int3(0, 0, 0), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(0, 0, 0));
    float c100 = dot(normalize(hash33(wrapCell(i + int3(1, 0, 0), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(1, 0, 0));
    float c010 = dot(normalize(hash33(wrapCell(i + int3(0, 1, 0), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(0, 1, 0));
    float c110 = dot(normalize(hash33(wrapCell(i + int3(1, 1, 0), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(1, 1, 0));
    float c001 = dot(normalize(hash33(wrapCell(i + int3(0, 0, 1), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(0, 0, 1));
    float c101 = dot(normalize(hash33(wrapCell(i + int3(1, 0, 1), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(1, 0, 1));
    float c011 = dot(normalize(hash33(wrapCell(i + int3(0, 1, 1), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(0, 1, 1));
    float c111 = dot(normalize(hash33(wrapCell(i + int3(1, 1, 1), period)) * 2.0f - 1.0f + 1.0e-5f), f - float3(1, 1, 1));

    const float x00 = lerp(c000, c100, u.x);
    const float x10 = lerp(c010, c110, u.x);
    const float x01 = lerp(c001, c101, u.x);
    const float x11 = lerp(c011, c111, u.x);
    const float y0 = lerp(x00, x10, u.y);
    const float y1 = lerp(x01, x11, u.y);
    return saturate(lerp(y0, y1, u.z) * 0.72f + 0.5f);
}

float perlinFbm(float3 uvw, int basePeriod) {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    int period = basePeriod;
    [unroll] for (uint o = 0U; o < 4U; ++o) {
        sum += amp * perlin3D(uvw, period);
        norm += amp;
        amp *= 0.5f;
        period *= 2;
    }
    return sum / norm;
}

float worley3D(float3 uvw, int period) {
    const float3 p = uvw * float(period);
    const int3 i = int3(floor(p));
    const float3 f = frac(p);
    float minDistSq = 4.0f;
    [unroll] for (int dz = -1; dz <= 1; ++dz) {
        [unroll] for (int dy = -1; dy <= 1; ++dy) {
            [unroll] for (int dx = -1; dx <= 1; ++dx) {
                const float3 jitter = hash33(wrapCell(i + int3(dx, dy, dz), period));
                const float3 pt = float3(dx, dy, dz) + (0.08f + 0.84f * jitter) - f;
                minDistSq = min(minDistSq, dot(pt, pt));
            }
        }
    }
    return 1.0f - saturate(sqrt(minDistSq) * 1.12f);
}

[numthreads(8, 8, 8)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID) {
    if (noiseMode == 0U) {
        if (any(dispatchThreadId >= 128U)) return;
        const float3 uvw = (float3(dispatchThreadId) + 0.5f) / 128.0f;
        const float p = perlinFbm(uvw, 4);
        const float w0 = worley3D(uvw, 4);
        const float w1 = worley3D(uvw, 8);
        const float w2 = worley3D(uvw, 16);
        const float worleyBlend = w0 * 0.625f + w1 * 0.25f + w2 * 0.125f;
        const float perlinWorley = lerp(worleyBlend, 1.0f, p * 0.72f);
        cloudBaseOut[dispatchThreadId] = float4(perlinWorley, w0, w1, w2);
    } else {
        if (any(dispatchThreadId >= 32U)) return;
        const float3 uvw = (float3(dispatchThreadId) + 0.5f) / 32.0f;
        const float d0 = worley3D(uvw, 4);
        const float d1 = worley3D(uvw, 8);
        const float d2 = worley3D(uvw, 12);
        const float p0 = perlin3D(uvw, 4);
        cloudDetailOut[dispatchThreadId] = float4(d0, d1, d2, p0);
    }
}
