// Preserve the merged shadow texture and the existing hardware PCF receivers.
Texture2DArray<float> staticDirectionalShadow : register(t11);
cbuffer CopyConstants : register(b0) { float copyCascade; };
float4 shadowDepthCopyVS(uint vertex : SV_VertexID) : SV_Position {
    // Oversized triangle covers each pixel center exactly once; no vertex buffer.
    float2 corner=float2((vertex << 1U) & 2U, vertex & 2U);
    return float4(corner*float2(2,-2)+float2(-1,1),0,1);
}
float shadowDepthCopyPS(float4 position : SV_Position) : SV_Depth {
    // SV_Position is pixel-center based. Integer conversion maps x+.5 to x;
    // Load reads the original D32 depth, with no filtering or UV round trip.
    return staticDirectionalShadow.Load(int4(int2(position.xy),int(copyCascade),0));
}
