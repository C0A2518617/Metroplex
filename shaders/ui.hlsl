struct VertexInput {
    float2 position : POSITION;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
    float textureMode : TEXMODE0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
    float textureMode : TEXMODE0;
};

Texture2D fontTexture : register(t0);
SamplerState fontSampler : register(s0);

PixelInput main(VertexInput input) {
    PixelInput output;
    output.position = float4(input.position, 0.0f, 1.0f);
    output.color = input.color;
    output.texcoord = input.texcoord;
    output.textureMode = input.textureMode;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    if (input.textureMode > 0.5f) {
        const float alpha = fontTexture.Sample(fontSampler, input.texcoord).r;
        return float4(input.color.rgb, input.color.a * alpha);
    }
    return input.color;
}
