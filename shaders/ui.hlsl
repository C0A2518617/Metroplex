struct VertexInput {
    float2 position : POSITION;
    float4 color : COLOR0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

PixelInput main(VertexInput input) {
    PixelInput output;
    output.position = float4(input.position, 0.0f, 1.0f);
    output.color = input.color;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    return input.color;
}
