struct VertexInput {
    float3 position : POSITION;
    uint traffic : TRAFFIC0;
};

float4 trafficColor(uint value) {
    if (value == 29) return float4(0.08f, 0.42f, 0.90f, 1.0f);
    if (value == 30) return float4(0.02f, 0.16f, 0.72f, 1.0f);
    if (value == 31) return float4(0.82f, 0.10f, 0.10f, 1.0f);
    if (value == 20) return float4(0.07f, 0.22f, 0.42f, 1.0f);
    if (value == 22) return float4(0.10f, 0.28f, 0.36f, 1.0f);
    if (value == 23) return float4(0.08f, 0.20f, 0.28f, 1.0f);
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
    float3 worldPosition : TEXCOORD0;
    nointerpolation uint traffic : TEXCOORD1;
};

cbuffer CameraConstants : register(b0) {
    float4 cameraRow0;
    float4 cameraRow1;
    float4 cameraRow2;
    float4 cameraRow3;
    float2 cameraOriginXZ;
    float cameraWorldHeight;
    float waterLevel;
};

PixelInput main(VertexInput input) {
    PixelInput output;
    float3 relative = input.position;
    relative.xz -= cameraOriginXZ;
    const float4 world = float4(relative, 1.0f);
    output.position = float4(dot(cameraRow0, world), dot(cameraRow1, world), dot(cameraRow2, world), dot(cameraRow3, world));
    output.color = trafficColor(input.traffic);
    output.worldPosition = input.position;
    output.traffic = input.traffic;
    return output;
}

float4 mainPS(PixelInput input) : SV_TARGET {
    if (input.traffic != 20 && input.traffic != 22 && input.traffic != 23) return input.color;
    float3 dpdx = ddx(input.worldPosition);
    float3 dpdy = ddy(input.worldPosition);
    float3 normal = normalize(cross(dpdx, dpdy));
    if (normal.y < 0.0f) normal = -normal;
    const float3 sun = normalize(float3(-0.35f, 0.82f, -0.42f));
    const float ndotl = saturate(dot(normal, sun));
    const float hemi = saturate(normal.y * 0.5f + 0.5f);
    const float spec = pow(saturate(dot(normal, normalize(sun + float3(0.0f, 1.0f, 0.0f)))), 32.0f);
    const float lod = saturate((cameraWorldHeight - 48.0f) / 220.0f);
    float3 albedo = input.color.rgb;
    if (input.traffic == 20) albedo = float3(0.06f, 0.20f, 0.40f);
    else if (input.traffic == 22) albedo = float3(0.09f, 0.26f, 0.34f);
    else albedo = float3(0.07f, 0.18f, 0.26f);
    const float lighting = 0.40f + hemi * 0.22f + ndotl * 0.48f;
    float3 lit = saturate(albedo * lighting + spec * (0.18f - lod * 0.14f));
    return float4(lit, 1.0f);
}
