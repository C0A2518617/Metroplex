#ifndef METROPLEX_CLOUD_FIELD
#define METROPLEX_CLOUD_FIELD
// One analytic cloud field shared by the sky ray march, ground cloud
// shadows, solar occlusion and crepuscular rays, so every view of the
// weather agrees. It is a pure function of world XZ, the visual clock,
// coverage tuning and wetness: no textures, passes or per-frame state.
//
// A slow weather clock (30 min of visual time per regime, 6 min blends)
// picks one of five regimes; the coverage tuning scales all of them and
// rain forces a low overcast deck.

float cfHash(int2 p) {
    uint h = asuint(p.x) * 0x9e3779b9U ^ asuint(p.y) * 0x85ebca6bU;
    h ^= h >> 16U; h *= 0x7feb352dU; h ^= h >> 15U; h *= 0x846ca68bU; h ^= h >> 16U;
    return float(h & 0x00ffffffU) / 16777215.0f;
}
float cfNoise(float2 p) {
    const float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const int2 c = int2(i);
    return lerp(lerp(cfHash(c), cfHash(c + int2(1, 0)), f.x),
        lerp(cfHash(c + int2(0, 1)), cfHash(c + int2(1, 1)), f.x), f.y);
}

struct CloudRegime {
    float cumulus;  // broken convective cover fraction
    float stratus;  // continuous low deck fraction
    float cirrus;   // high ice veil (also drives halo displays)
    float depth;    // cumulus vertical development in metres
};

CloudRegime cloudRegimeFor(float pick) {
    CloudRegime r;
    // fair cumulus / stratocumulus / cirrostratus / congestus / clear
    if (pick < .34f)      { r.cumulus = .30f; r.stratus = .00f; r.cirrus = .15f; r.depth = 1300.0f; }
    else if (pick < .56f) { r.cumulus = .48f; r.stratus = .30f; r.cirrus = .05f; r.depth = 700.0f; }
    else if (pick < .74f) { r.cumulus = .10f; r.stratus = .00f; r.cirrus = .85f; r.depth = 800.0f; }
    else if (pick < .88f) { r.cumulus = .38f; r.stratus = .00f; r.cirrus = .10f; r.depth = 2700.0f; }
    else                  { r.cumulus = .06f; r.stratus = .00f; r.cirrus = .25f; r.depth = 900.0f; }
    return r;
}

CloudRegime cloudRegime(float amount, float wet, float seconds) {
    const float slot = seconds / 1800.0f;
    const float blend = smoothstep(.80f, 1.0f, frac(slot));
    // Golden-ratio sequence: well spread, and a session opens on fair cumulus.
    const float index = floor(slot);
    const CloudRegime a = cloudRegimeFor(frac(.10f + index * .6180340f));
    const CloudRegime b = cloudRegimeFor(frac(.10f + (index + 1.0f) * .6180340f));
    CloudRegime r;
    r.cumulus = lerp(a.cumulus, b.cumulus, blend);
    r.stratus = lerp(a.stratus, b.stratus, blend);
    r.cirrus = lerp(a.cirrus, b.cirrus, blend);
    r.depth = lerp(a.depth, b.depth, blend);
    const float scale = saturate(amount);
    r.cumulus = saturate(r.cumulus * scale * 1.15f + wet * .45f);
    r.stratus = saturate(r.stratus * scale + wet * .85f);
    r.cirrus *= saturate(amount * 1.5f) * (1.0f - wet);
    r.depth = lerp(r.depth, 1600.0f, wet);
    return r;
}

float2 cloudWind(float seconds) { return float2(1.3f, .4f) * seconds; }

// Column density over a ground position: 0 clear sky, 1 a thick cell.
float cloudColumn(float2 xz, float seconds, CloudRegime r) {
    if (r.cumulus + r.stratus < .005f) return 0.0f;
    const float2 p = (xz + cloudWind(seconds)) / 1000.0f;
    const float warp = (cfNoise(p * .11f + 7.1f) - .5f) * 2.4f;
    // Three octaves (billows in the ray march supply the finest detail).
    const float n = cfNoise(p * .17f + warp) * .62f + cfNoise(p * .52f + 3.7f) * .38f;
    const float cumulus = smoothstep(1.0f - r.cumulus - .10f, 1.0f - r.cumulus + .16f, n);
    const float sheet = r.stratus > .005f ? smoothstep(1.05f - r.stratus, 1.25f - r.stratus,
        n * .55f + cfNoise(p * .07f + 2.3f) * .45f + .20f) : 0.0f;
    return saturate(max(cumulus, sheet * .75f));
}

// Coarse column for soft shadows: the two largest octaves only.
float cloudColumnCoarse(float2 xz, float seconds, CloudRegime r) {
    if (r.cumulus + r.stratus < .005f) return 0.0f;
    const float2 p = (xz + cloudWind(seconds)) / 1000.0f;
    const float warp = (cfNoise(p * .11f + 7.1f) - .5f) * 2.4f;
    const float n = cfNoise(p * .17f + warp) * .62f + .19f;
    const float cumulus = smoothstep(1.0f - r.cumulus - .14f, 1.0f - r.cumulus + .20f, n);
    return saturate(max(cumulus, r.stratus * .75f * smoothstep(.2f, .6f, r.stratus)));
}

// Sun transmittance through the cumulus layer above a world position.
float cloudSunTransmittance(float3 position, float3 sun, float seconds, CloudRegime r) {
    if (sun.y < .02f) return 1.0f;
    const float travel = max(0.0f, 1850.0f - position.y) / sun.y;
    const float c = cloudColumnCoarse(position.xz + sun.xz * min(travel, 30000.0f), seconds, r);
    const float thickness = (.5f + r.depth / 1600.0f) * (1.0f + r.stratus);
    return exp(-c * 4.5f * thickness);
}
// Ground shadows: the same column as the visible cumulus, so shadows have
// the cells' kilometre-scale shapes (the coarse column is ~6 km blobs).
float cloudSunTransmittanceFine(float3 position, float3 sun, float seconds, CloudRegime r) {
    if (sun.y < .02f) return 1.0f;
    const float travel = max(0.0f, 1850.0f - position.y) / sun.y;
    const float c = cloudColumn(position.xz + sun.xz * min(travel, 30000.0f), seconds, r);
    const float thickness = (.5f + r.depth / 1600.0f) * (1.0f + r.stratus);
    return exp(-c * 4.5f * thickness);
}
#endif
