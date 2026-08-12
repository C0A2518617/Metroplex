struct VertexInput {
    float3 position : POSITION;
    float3 instancePosition : INSTANCE_POSITION;
    float2 rotationScale : INSTANCE_ROTATION;
    float3 instanceSize : INSTANCE_SIZE;
    uint assetId : INSTANCE_ASSET;
    uint visualFlags : INSTANCE_FLAGS;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

cbuffer CameraConstants : register(b0) {
    float4 cameraRow0;
    float4 cameraRow1;
    float4 cameraRow2;
    float4 cameraRow3;
};

float4 assetColor(uint assetId) {
    if (assetId == 1) return float4(0.32f, 0.62f, 0.30f, 1.0f);
    if (assetId == 2) return float4(0.56f, 0.52f, 0.30f, 1.0f);
    if (assetId == 3) return float4(0.48f, 0.48f, 0.62f, 1.0f);
    if (assetId >= 10 && assetId <= 12) return float4(0.20f, 0.48f, 0.82f, 1.0f);
    if (assetId >= 20 && assetId <= 22) return float4(0.52f, 0.52f, 0.55f, 1.0f);
    if (assetId >= 30 && assetId <= 31) return float4(0.76f, 0.32f, 0.68f, 1.0f);
    return float4(0.68f, 0.42f, 0.28f, 1.0f);
}

float4 applyVisualState(float4 color, uint flags) {
    const uint valueClass = (flags >> 2) & 3;
    const uint ageClass = (flags >> 4) & 3;
    const uint conditionClass = (flags >> 6) & 3;
    const uint materialVariant = (flags >> 8) & 15;
    const float valueLift = (float)valueClass * 0.035f;
    const float ageTint = (float)ageClass * 0.025f;
    const float conditionFade = 1.0f - (float)conditionClass * 0.08f;
    const float materialTint = (float)(materialVariant & 3) * 0.018f;
    color.rgb = saturate(color.rgb * conditionFade + valueLift + materialTint);
    color.b = saturate(color.b + ageTint);
    return color;
}

PixelInput main(VertexInput input) {
    PixelInput output;
    const float rotation = input.rotationScale.x;
    const float scale = input.rotationScale.y;
    const float c = cos(rotation);
    const float s = sin(rotation);
    const float3 local = input.position * input.instanceSize * scale;
    const float3 rotated = float3(local.x * c - local.z * s, local.y, local.x * s + local.z * c);
    const float4 world = float4(input.instancePosition + rotated, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    output.color = applyVisualState(assetColor(input.assetId), input.visualFlags);
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    return input.color;
}
