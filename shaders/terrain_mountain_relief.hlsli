// Presentation only: no vertex displacement, new resource, or physical height.
// Evaluate after material-cache publication, identically on native/resident/
// virtual reads. Pixel derivatives here must describe the view, not a bake tile.
float3 mountainValueGradient(float2 p, uint salt) {
    const int2 cell = int2(floor(p));
    const float2 f = frac(p);
    const float2 t = f * f * (3.0f - 2.0f * f);
    const float2 dt = 6.0f * f * (1.0f - f);
    const float a = hash_corner(cell.x, cell.y, salt);
    const float b = hash_corner(cell.x + 1, cell.y, salt);
    const float c = hash_corner(cell.x, cell.y + 1, salt);
    const float d = hash_corner(cell.x + 1, cell.y + 1, salt);
    return float3(lerp(lerp(a, b, t.x), lerp(c, d, t.x), t.y),
        lerp(b - a, d - c, t.y) * dt.x,
        lerp(c - a, d - b, t.x) * dt.y);
}

// A world-anchored drainage domain uses elevation as its longitudinal axis.
// Blend X/elevation and Z/elevation fields by the macro slope direction. This
// stretches creases down the fall line without rotating absolute coordinates
// by a varying normal (which would make patterns swim at LOD boundaries).
float4 mountainDrainage(float3 world, float3 macroNormal, float footprint, uint seed) {
    const float2 slope = abs(macroNormal.xz);
    const float westWeight = smoothstep(.20f, .80f,
        slope.x / max(.001f, slope.x + slope.y));
    const float3 warp = mountainValueGradient(world.xz / 520.0f, seed ^ 0x4d544e31U);
    float ridge = 0.0f, total = 0.0f;
    float3 gradient = 0.0f.xxx;
    [unroll] for (uint octave = 0U; octave < 3U; ++octave) {
        const float scale = octave == 0U ? 180.0f : octave == 1U ? 72.0f : 28.0f;
        const float amplitude = octave == 0U ? 32.0f : octave == 1U ? 14.0f : 5.0f;
        const float weight = octave == 0U ? .57f : octave == 1U ? .28f : .15f;
        const float filter = 1.0f - smoothstep(scale * .055f, scale * .22f, footprint);
        [branch] if (filter > 0.0f) {
            // Across-slope / elevation coordinates keep branching gullies
            // continuous as each representation changes its tessellation.
            const float2 offset = float2((warp.x - .5f) * 95.0f, 0.0f);
            const uint salt = seed ^ (0x52494447U + octave * 1013U);
            float3 west = 0.0f.xxx, north = 0.0f.xxx;
            [branch] if (westWeight > 0.0f)
                west = mountainValueGradient((float2(world.z, world.y * .38f) + offset) / scale, salt);
            [branch] if (westWeight < 1.0f)
                north = mountainValueGradient((float2(world.x, world.y * .38f) + offset) / scale, salt ^ 0x85ebca6bU);
            const float value = lerp(north.x, west.x, westWeight);
            const float r = 1.0f - abs(value * 2.0f - 1.0f);
            const float derivative = -6.0f * r * r * sign(value - .5f);
            const float across = lerp(north.y, west.y, westWeight);
            const float3 warpGradient = float3(warp.y, 0.0f, warp.z) * (95.0f / 520.0f);
            const float3 fieldGradient = (lerp(float3(north.y, north.z * .38f, 0.0f),
                float3(0.0f, west.z * .38f, west.y), westWeight) + across * warpGradient) / scale;
            gradient += fieldGradient * derivative * amplitude * filter;
            ridge += r * r * r * weight * filter;
            total += weight * filter;
        }
    }
    // A filtered field converges to neutral shelter, never subpixel glitter.
    return float4(gradient, ridge + (1.0f - total) * .48f);
}

float mountainSurfaceWeight(float altitude, float3 macroNormal) {
    return smoothstep(45.0f, 170.0f, altitude) *
        smoothstep(.10f, .42f, length(macroNormal.xz));
}

void applyMountainMaterial(float3 world, float3 macroNormal, float footprint,
    uint seed, float weight, inout float3 normal, inout float3 color,
    inout float roughness, out float ridge) {
    const float4 relief = mountainDrainage(world, macroNormal, footprint, seed);
    ridge = relief.w;
    const float3 tangent = relief.xyz - macroNormal * dot(relief.xyz, macroNormal);
    // Limit the tilt, retaining the DEM/heightfield's dominant slope.
    normal = normalize(normal - tangent * (weight * .85f / max(1.0f, length(tangent))));
    const float mineral = mountainValueGradient(world.xz / 310.0f + 17.0f, seed ^ 0x524f434bU).x;
    const float3 rock = lerp(float3(.105f, .135f, .175f),
        float3(.205f, .178f, .148f), mineral);
    const float talus = saturate((1.0f - ridge) * smoothstep(.16f, .54f, macroNormal.y) *
        smoothstep(.10f, .38f, length(macroNormal.xz)));
    const float3 rockWithTalus = lerp(rock, float3(.245f, .222f, .188f), talus * .58f);
    const float crestLichen = smoothstep(.62f, .92f, ridge) * smoothstep(.20f, .70f, normal.y);
    const float3 weatheredRock = lerp(rockWithTalus, float3(.265f, .275f, .250f), crestLichen * .34f);
    // Thin high-altitude deposits break up exposed rock. The seasonal snow
    // system runs afterwards and retains control over regional winter cover.
    const float snow = smoothstep(650.0f, 1450.0f, world.y - waterLevel) *
        smoothstep(.38f, .75f, ridge) * smoothstep(.25f, .78f, normal.y);
    const float3 alpine = lerp(weatheredRock, float3(.52f, .59f, .66f), snow * .72f);
    color = lerp(color, alpine * lerp(.32f, 1.16f, ridge), weight * .88f);
    roughness = lerp(roughness, lerp(.96f, .78f, smoothstep(.25f, .82f, ridge)), weight);
}
