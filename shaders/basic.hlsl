struct VertexInput {
    float3 position : POSITION;
    uint traffic : TRAFFIC0;
};

float4 trafficColor(uint value) {
    if (value >= 10 && value <= 16) {
        float t = (value - 10) / 6.0f;
        return float4(0.10f + 0.18f * t, 0.22f + 0.30f * t, 0.12f + 0.12f * t, 1.0f);
    }
    if (value == 255) return float4(0.15f, 0.85f, 1.0f, 1.0f);
    if (value == 0) return float4(0.20f, 0.72f, 0.38f, 1.0f);
    if (value == 1) return float4(0.72f, 0.82f, 0.22f, 1.0f);
    if (value == 2) return float4(0.98f, 0.66f, 0.12f, 1.0f);
    if (value == 3) return float4(0.96f, 0.30f, 0.12f, 1.0f);
    return float4(0.72f, 0.08f, 0.16f, 1.0f);
}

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
    output.color = trafficColor(input.traffic);
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    return input.color;
}
