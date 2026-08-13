struct VertexInput {
    float3 position : POSITION;
    uint traffic : TRAFFIC0;
};

float4 trafficColor(uint value) {
    if (value == 29) return float4(0.08f, 0.42f, 0.90f, 1.0f);
    if (value == 30) return float4(0.02f, 0.16f, 0.72f, 1.0f);
    if (value == 31) return float4(0.82f, 0.10f, 0.10f, 1.0f);
    if (value == 20) return float4(0.07f, 0.22f, 0.42f, 1.0f);
    if (value == 21) return float4(0.66f, 0.30f, 0.88f, 1.0f);
    if (value >= 10 && value <= 16) {
        float t = (value - 10) / 6.0f;
        return float4(0.10f + 0.18f * t, 0.22f + 0.30f * t, 0.12f + 0.12f * t, 1.0f);
    }
    if (value == 255) return float4(0.15f, 0.85f, 1.0f, 1.0f);
    // Normal roads are asphalt; only the congestion bands add restrained
    // color so the network remains legible without a data overlay.
    if (value == 0) return float4(0.13f, 0.15f, 0.18f, 1.0f);
    if (value == 1) return float4(0.28f, 0.34f, 0.24f, 1.0f);
    if (value == 2) return float4(0.78f, 0.55f, 0.18f, 1.0f);
    if (value == 3) return float4(0.78f, 0.24f, 0.16f, 1.0f);
    return float4(0.72f, 0.08f, 0.16f, 1.0f);
}

struct PixelInput {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

cbuffer CameraConstants : register(b0) {
    float4 cameraRow0;
    float4 cameraRow1;
    float4 cameraRow2;
    float4 cameraRow3;
    float2 cameraOriginXZ;
    float2 cameraPad;
};

PixelInput main(VertexInput input) {
    PixelInput output;
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    output.color = trafficColor(input.traffic);
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    return input.color;
}
