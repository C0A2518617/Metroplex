#ifndef METROPLEX_SCENE_LIGHTING
#define METROPLEX_SCENE_LIGHTING
float3 sceneAmbientColor() {
    return lerp(float3(0.105f, 0.120f, 0.150f) * nightAmbientScale(),
        float3(0.30f, 0.36f, 0.44f), daylight) * sceneIndirectScale();
}

#endif
