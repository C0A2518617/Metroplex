#ifndef METROPLEX_AUTHORED_TEXTURE_POOL_HLSLI
#define METROPLEX_AUTHORED_TEXTURE_POOL_HLSLI
#include "authored_texture_encoding.h"

// Defined by the including pipeline before this header:
// AUTHORED_LEGACY_TEXTURE, AUTHORED_TEXTURE_SAMPLER,
// AUTHORED_TEXTURE_COUNT_RAW. t24..36 are one shared root-table range.
StructuredBuffer<uint4> authoredTextureRecords : register(t24);
Texture2DArray<float4> authoredTexturePool1 : register(t25);
Texture2DArray<float4> authoredTexturePool2 : register(t26);
Texture2DArray<float4> authoredTexturePool3 : register(t27);
Texture2DArray<float4> authoredTexturePool4 : register(t28);
Texture2DArray<float4> authoredTexturePool5 : register(t29);
Texture2DArray<float4> authoredTexturePool6 : register(t30);
Texture2DArray<float4> authoredTexturePool7 : register(t31);
Texture2DArray<float4> authoredTexturePool8 : register(t32);
Texture2DArray<float4> authoredTexturePool9 : register(t33);
Texture2DArray<float4> authoredTexturePool10 : register(t34);
Texture2DArray<float4> authoredTexturePool11 : register(t35);
Texture2DArray<float4> authoredTexturePool12 : register(t36);

uint2 authoredTextureBinding(uint id) {
    if (id == 0U) return uint2(authored_texture_missing_pool, 0U);
    if (id <= authored_texture_legacy_count &&
        (AUTHORED_TEXTURE_COUNT_RAW & authored_texture_legacy_redirects) == 0U)
        return uint2(0U, id - 1U);
    uint count, stride;
    authoredTextureRecords.GetDimensions(count, stride);
    uint index = id - 1U;
    if (id > authored_texture_legacy_count) {
        uint low = min(authored_texture_legacy_count, count), high = count;
        [loop] while (low < high) {
            const uint middle = low + (high - low) / 2U;
            if (authoredTextureRecords[middle].x < id) low = middle + 1U;
            else high = middle;
        }
        index = low;
    }
    if (index < count) {
        const uint4 record = authoredTextureRecords[index];
        if (record.x == id && record.w == authored_texture_resident_state)
            return record.yz;
    }
    return uint2(authored_texture_missing_pool, 0U);
}

uint2 materialTextureBinding(uint slice) {
    // Ordinary road/vegetation heaps keep their own small, unrelated indices.
    // Healthy legacy building arrays also retain the original direct access.
    // Offline-certified LOD atlases can follow the historical manifest tail.
    // They retain their private direct-array contract, not the new ID registry.
    if (slice >= authored_texture_legacy_count || (AUTHORED_TEXTURE_COUNT_RAW &
        (authored_texture_building_domain | authored_texture_legacy_redirects)) !=
        (authored_texture_building_domain | authored_texture_legacy_redirects))
        return uint2(0U, slice);
    return authoredTextureBinding(slice + 1U);
}

float4 sampleAuthoredTextureBinding(uint2 binding, float2 uv) {
    const float3 coordinates = float3(uv, float(binding.y));
    [branch] switch (binding.x) {
        case 0U: return AUTHORED_LEGACY_TEXTURE.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 1U: return authoredTexturePool1.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 2U: return authoredTexturePool2.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 3U: return authoredTexturePool3.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 4U: return authoredTexturePool4.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 5U: return authoredTexturePool5.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 6U: return authoredTexturePool6.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 7U: return authoredTexturePool7.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 8U: return authoredTexturePool8.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 9U: return authoredTexturePool9.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 10U: return authoredTexturePool10.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 11U: return authoredTexturePool11.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        case 12U: return authoredTexturePool12.Sample(AUTHORED_TEXTURE_SAMPLER, coordinates);
        default: return float4(.5f, .5f, .5f, 1.0f);
    }
}

float4 sampleMaterialTexture(float3 coordinates) {
    return sampleAuthoredTextureBinding(
        materialTextureBinding(uint(coordinates.z)), coordinates.xy);
}

float4 sampleAuthoredTextureBindingBias(uint2 binding, float2 uv, float bias) {
    const float3 coordinates = float3(uv, float(binding.y));
    [branch] switch (binding.x) {
        case 0U: return AUTHORED_LEGACY_TEXTURE.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 1U: return authoredTexturePool1.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 2U: return authoredTexturePool2.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 3U: return authoredTexturePool3.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 4U: return authoredTexturePool4.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 5U: return authoredTexturePool5.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 6U: return authoredTexturePool6.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 7U: return authoredTexturePool7.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 8U: return authoredTexturePool8.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 9U: return authoredTexturePool9.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 10U: return authoredTexturePool10.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 11U: return authoredTexturePool11.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        case 12U: return authoredTexturePool12.SampleBias(AUTHORED_TEXTURE_SAMPLER, coordinates, bias);
        default: return float4(.5f, .5f, .5f, 1.0f);
    }
}

float4 sampleMaterialTextureBias(float3 coordinates, float bias) {
    return sampleAuthoredTextureBindingBias(
        materialTextureBinding(uint(coordinates.z)), coordinates.xy, bias);
}

float4 sampleAuthoredTextureBindingLevel(uint2 binding, float2 uv, float level) {
    const float3 coordinates = float3(uv, float(binding.y));
    [branch] switch (binding.x) {
        case 0U: return AUTHORED_LEGACY_TEXTURE.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 1U: return authoredTexturePool1.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 2U: return authoredTexturePool2.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 3U: return authoredTexturePool3.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 4U: return authoredTexturePool4.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 5U: return authoredTexturePool5.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 6U: return authoredTexturePool6.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 7U: return authoredTexturePool7.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 8U: return authoredTexturePool8.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 9U: return authoredTexturePool9.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 10U: return authoredTexturePool10.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 11U: return authoredTexturePool11.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        case 12U: return authoredTexturePool12.SampleLevel(AUTHORED_TEXTURE_SAMPLER, coordinates, level);
        default: return float4(.5f, .5f, .5f, 1.0f);
    }
}

float4 sampleMaterialTextureLevel(float3 coordinates, float level) {
    return sampleAuthoredTextureBindingLevel(
        materialTextureBinding(uint(coordinates.z)), coordinates.xy, level);
}

float4 sampleAuthoredTextureBindingGrad(uint2 binding, float2 uv, float2 gradientX, float2 gradientY) {
    const float3 coordinates = float3(uv, float(binding.y));
    [branch] switch (binding.x) {
        case 0U: return AUTHORED_LEGACY_TEXTURE.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 1U: return authoredTexturePool1.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 2U: return authoredTexturePool2.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 3U: return authoredTexturePool3.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 4U: return authoredTexturePool4.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 5U: return authoredTexturePool5.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 6U: return authoredTexturePool6.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 7U: return authoredTexturePool7.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 8U: return authoredTexturePool8.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 9U: return authoredTexturePool9.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 10U: return authoredTexturePool10.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 11U: return authoredTexturePool11.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        case 12U: return authoredTexturePool12.SampleGrad(AUTHORED_TEXTURE_SAMPLER, coordinates, gradientX, gradientY);
        default: return float4(.5f, .5f, .5f, 1.0f);
    }
}

float4 sampleMaterialTextureGrad(float3 coordinates, float2 gradientX, float2 gradientY) {
    return sampleAuthoredTextureBindingGrad(
        materialTextureBinding(uint(coordinates.z)), coordinates.xy, gradientX, gradientY);
}

#endif

