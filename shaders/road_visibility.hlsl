// Root SRVs contain packed ExecuteIndirect commands and float4 min/max bounds.
// Each lane owns one command, so no counter, atomics or CPU readback is needed.
ByteAddressBuffer commands : register(t0);
StructuredBuffer<float4> bounds : register(t1);
RWByteAddressBuffer outputCommands : register(u0);
cbuffer View : register(b0) { float4 rows[5]; uint commandCount; };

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
        float margin = .25 * (abs(eq.x) + abs(eq.y) + abs(eq.z)) + 1e-4;
        if (isfinite(maximum) && maximum < -margin) visible = false;
    }
    // RoadPageDraw is 72 bytes on the host; InstanceCount is at byte 52.
    uint offset = i * 72;
    [unroll] for (uint word = 0; word < 18; ++word) {
        uint value = commands.Load(offset + word * 4);
        if (word == 13 && !visible) value = 0;
        outputCommands.Store(offset + word * 4, value);
    }
}
