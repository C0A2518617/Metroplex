struct VertexInput {
    float2 position : POSITION;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
    float textureMode : TEXMODE0;
    float textureLayer : TEXLAYER0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
    float textureMode : TEXMODE0;
    float textureLayer : TEXLAYER0;
};

Texture2D fontTexture : register(t0);
Texture2DArray iconTexture : register(t1);
Texture2D rgbaTexture : register(t2);
SamplerState fontSampler : register(s0);

PixelInput main(VertexInput input) {
    PixelInput output;
    output.position = float4(input.position, 0.0f, 1.0f);
    output.color = input.color;
    output.texcoord = input.texcoord;
    output.textureMode = input.textureMode;
    output.textureLayer = input.textureLayer;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    // RmlUi submits premultiplied colours and textures. The existing UI PSO
    // uses straight alpha, so unpremultiply exactly once after modulation.
    if (input.textureMode > 2.5f) {
        float4 color = input.color;
        if (input.textureMode < 3.5f) color *= rgbaTexture.Sample(fontSampler, input.texcoord);
        return color.a > 0.00001f ? float4(color.rgb / color.a, color.a) : 0;
    }
    if (input.textureMode > 1.5f) {
        const float alpha = iconTexture.Sample(fontSampler,
            float3(input.texcoord, input.textureLayer)).r;
        return float4(input.color.rgb, input.color.a * alpha);
    }
    if (input.textureMode > 0.5f) {
        const float alpha = fontTexture.Sample(fontSampler, input.texcoord).r;
        return float4(input.color.rgb, input.color.a * alpha);
    }
    return input.color;
}
