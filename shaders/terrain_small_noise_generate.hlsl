#include "terrain_small_noise_fields.hlsli"
cbuffer NoisePrefixConstants:register(b5) {float4 noisePrefixGrid;uint4 noisePrefixAddress;};
struct PrefixVertex {float4 position:SV_POSITION;};
PrefixVertex noiseGenerateVS(uint id:SV_VertexID) {
    PrefixVertex o;const float2 uv=float2((id<<1)&2,id&2);
    o.position=float4(uv*float2(2,-2)+float2(-1,1),0,1);return o;
}
struct PrefixOutput {float4 a:SV_Target0;float4 b:SV_Target1;};
PrefixOutput noiseGeneratePS(PrefixVertex input) {
    PrefixOutput o;const float2 world=noisePrefixGrid.xy+input.position.xy*noisePrefixGrid.z;
    evaluatePrefixFields(world,noisePrefixAddress.x,o.a,o.b);return o;
}
