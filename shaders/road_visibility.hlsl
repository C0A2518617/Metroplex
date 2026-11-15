// Root SRVs contain packed ExecuteIndirect commands and float4 min/max bounds.
// Each lane owns one command, so no counter, atomics or CPU readback is needed.
ByteAddressBuffer commands : register(t0);
StructuredBuffer<float4> bounds : register(t1);
Texture2D<float> sceneDepth : register(t2);
RWByteAddressBuffer outputCommands : register(u0);
RWByteAddressBuffer compactCommands : register(u1);
cbuffer View : register(b0) {
    float4 rows[5]; uint commandCount; uint depthWidth; uint depthHeight; uint useOcclusion;
};

// Reject only if every depth pixel covering the projected AABB is strictly
// closer. Near-plane crossings, large rectangles and invalid values fail open.
bool fullyOccluded(float3 lo, float3 hi, float3 origin) {
    float2 minPixel = float2(depthWidth, depthHeight), maxPixel = 0;
    float nearestDepth = 1;
    [unroll] for (uint c = 0; c < 8; ++c) {
        float3 p = float3((c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y,
                          (c & 4) ? hi.z : lo.z) - origin;
        float4 v = float4(p, 1);
        float4 clipPosition = float4(dot(rows[0],v), dot(rows[1],v),
                                     dot(rows[2],v), dot(rows[3],v));
        if (!all(isfinite(clipPosition)) || clipPosition.w <= 1e-5 || clipPosition.z <= 0)
            return false;
        float3 ndc = clipPosition.xyz / clipPosition.w;
        float2 pixel = float2((ndc.x * .5 + .5) * depthWidth,
                              (.5 - ndc.y * .5) * depthHeight);
        minPixel = min(minPixel, pixel); maxPixel = max(maxPixel, pixel);
        nearestDepth = min(nearestDepth, ndc.z);
    }
    if (nearestDepth <= 0 || nearestDepth >= 1 ||
        maxPixel.x < 0 || maxPixel.y < 0 || minPixel.x >= depthWidth || minPixel.y >= depthHeight)
        return false;
    minPixel = clamp(minPixel, 0, float2(depthWidth - 1,depthHeight - 1));
    maxPixel = clamp(maxPixel, 0, float2(depthWidth - 1,depthHeight - 1));
    int2 first = max(int2(0,0), int2(floor(minPixel)) - 1);
    int2 last = min(int2(depthWidth - 1,depthHeight - 1), int2(ceil(maxPixel)) + 1);
    int2 extent = last - first + 1;
    if (extent.x <= 0 || extent.y <= 0 || extent.x > 16 || extent.y > 16) return false;
    [loop] for (int y = first.y; y <= last.y; ++y)
        [loop] for (int x = first.x; x <= last.x; ++x) {
            float z = sceneDepth.Load(int3(x,y,0));
            if (!isfinite(z) || z >= nearestDepth - .0001) return false;
        }
    return true;
}

[numthreads(64, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID) {
    uint i = thread.x;
    if (i >= commandCount) return;
    float3 lo = bounds[i * 2].xyz;
    float3 hi = bounds[i * 2 + 1].xyz;
    float3 origin = float3(rows[4].x, 0, rows[4].y);
    bool visible = true;
    [unroll] for (uint p = 0; p < 6; ++p) {
        uint row = p / 2;
        float sign = (p & 1) == 0 ? 1.0 : -1.0;
        float4 eq = (p == 4 ? float4(0,0,0,0) : rows[3]) + sign * rows[row];
        float3 corner = float3(eq.x >= 0 ? hi.x : lo.x,
                              eq.y >= 0 ? hi.y : lo.y,
                              eq.z >= 0 ? hi.z : lo.z) - origin;
        float maximum = eq.w + dot(corner, eq.xyz);
        // Match the CPU's world-space guard, with extra float roundoff room.
        float margin = .25 * (abs(eq.x) + abs(eq.y) + abs(eq.z)) + 1e-4 +
            2e-6 * dot(abs(corner),abs(eq.xyz));
        if (isfinite(maximum) && maximum < -margin) visible = false;
    }
    if (visible && useOcclusion != 0 && fullyOccluded(lo, hi, origin)) visible = false;
    // RoadPageDraw is 72 bytes on the host; InstanceCount is at byte 52.
    uint offset = i * 72;
    [unroll] for (uint word = 0; word < 18; ++word) {
        uint value = commands.Load(offset + word * 4);
        if (word == 13 && !visible) value = 0;
        outputCommands.Store(offset + word * 4, value);
    }
}

// Preserve submission order, including equal-depth road overlaps. Each group
// scans its own flags in parallel; lane zero adds the preceding groups' flags.
// The second dispatch follows a UAV barrier after the visibility dispatch.
groupshared uint prefix[64];
groupshared uint preceding;
[numthreads(64, 1, 1)]
void compact(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint i = group.x * 64 + lane;
    uint flag = 0;
    if (i < commandCount) flag = outputCommands.Load(i * 72 + 52) != 0 ? 1 : 0;
    prefix[lane] = flag;
    if (lane == 0) {
        preceding = 0;
        for (uint prior = 0; prior < group.x * 64; ++prior)
            preceding += outputCommands.Load(prior * 72 + 52) != 0 ? 1 : 0;
    }
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint step = 1; step < 64; step *= 2) {
        uint add = lane >= step ? prefix[lane - step] : 0;
        GroupMemoryBarrierWithGroupSync();
        prefix[lane] += add;
        GroupMemoryBarrierWithGroupSync();
    }
    if (flag != 0) {
        uint source = i * 72;
        uint destination = (preceding + prefix[lane] - 1) * 72;
        [unroll] for (uint word = 0; word < 18; ++word)
            compactCommands.Store(destination + word * 4, outputCommands.Load(source + word * 4));
    }
    if (lane == 0 && group.x == (commandCount - 1) / 64)
        compactCommands.Store(commandCount * 72, preceding + prefix[63]);
}
