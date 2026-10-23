// Compiled and installed by run_lod_bake_trial.py ONLY in its isolated runtime.
// Slots 177-182 are experiment-local; production manifests/shaders are untouched.
#include "../../shaders/basic.hlsl"
float4 bakedProbePS(PixelInput input) : SV_TARGET {
    const bool extended=(input.assetMaterial&0x40800080U)==0x00800080U;
    const uint id=((input.roadFlags>>24U)&127U)|(extended?128U:0U);
    if(id!=177U && id!=180U) return aerialAuthoredOpaquePS(input);
    const float3 uv=float3(input.roadCoordinates,float(id-1U));
    const float4 base=roadTextures.SampleBias(roadTextureSampler,uv,0);
    clip(base.a-.35f);
    // Normal and emission maps are stored display encoded because the existing
    // shared texture array is sRGB. Hardware decode restores the linear values.
    const float3 normal=normalize(roadTextures.SampleBias(roadTextureSampler,
        float3(uv.xy,uv.z+1),0).rgb*2-1);
    const float3 emission=roadTextures.SampleBias(roadTextureSampler,
        float3(uv.xy,uv.z+2),0).rgb;
    const float shadow=directionalShadowFactor(input.worldPosition,normal);
    const float hemi=saturate(normal.y*.5f+.5f);
    const float3 sun=normalize(sunDirection);
    const float3 moon=normalize(float3(-sun.x,max(.32f,sun.y),-sun.z));
    const float3 lighting=sceneAmbientColor()*lerp(1.0f,.58f,daylight)*(.65f+hemi*.50f)+
        float3(.15f,.20f,.34f)*nightFactor*saturate(dot(normal,moon))*.36f+
        sunColor*saturate(dot(normal,sun))*1.10f*daylight*shadow;
    return float4(saturate(base.rgb*lighting)+emission*nightFactor,1);
}
