struct VertexInput {
    float3 position : POSITION;
    float4 color : COLOR0;
};

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

cbuffer CameraConstants : register(b0) {
    float cameraCenterX;
    float cameraCenterY;
    float inverseHalfWidth;
    float inverseHalfHeight;
};

PixelInput main(VertexInput input) {
    PixelInput output;
    output.position = float4(
        (input.position.x - cameraCenterX) * inverseHalfWidth,
        (input.position.z - cameraCenterY) * inverseHalfHeight + input.position.y * 0.03f,
        0.0f,
        1.0f);
    output.color = input.color;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    return input.color;
}
