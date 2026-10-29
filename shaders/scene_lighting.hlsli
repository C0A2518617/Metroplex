#ifndef METROPLEX_SCENE_LIGHTING
#define METROPLEX_SCENE_LIGHTING
float3 sceneAmbientColor() {
    return lerp(float3(0.105f, 0.120f, 0.150f) * nightAmbientScale(),
        float3(0.255f, 0.305f, 0.375f), daylight) * sceneIndirectScale();
}

#endif
