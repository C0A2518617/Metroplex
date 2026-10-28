#include "terrain_small_noise_fields.hlsli"
Texture2D<float4> terrainNoisePrefixA:register(t12);
Texture2D<float4> terrainNoisePrefixB:register(t13);
cbuffer NoisePrefixConstants:register(b5) {float4 noisePrefixGrid;uint4 noisePrefixAddress;};
void sampleTerrainNoisePrefix(float2 world,uint seed,out float4 a,out float4 b) {
    const float2 local=(world-noisePrefixGrid.xy)/noisePrefixGrid.z;
    const float extent=noisePrefixGrid.w;
    const float edge=min(min(local.x,local.y),min(extent-local.x,extent-local.y))-.5f;
    [branch] if(noisePrefixAddress.y==0U || noisePrefixAddress.x!=seed || edge<0.0f) {
        evaluatePrefixFields(world,seed,a,b);return;
    }
    const float2 uv=local/extent;
    a=terrainNoisePrefixA.SampleLevel(roadTextureSampler,uv,0);
    b=terrainNoisePrefixB.SampleLevel(roadTextureSampler,uv,0);
    // Join the original analytic field continuously at the allocation edge.
    [branch] if(edge*noisePrefixGrid.z<16.0f) {
        float4 originalA,originalB;evaluatePrefixFields(world,seed,originalA,originalB);
        const float blend=smoothstep(0.0f,16.0f,edge*noisePrefixGrid.z);
        a=lerp(originalA,a,blend);b=lerp(originalB,b,blend);
    }
}
