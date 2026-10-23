#ifndef METROPLEX_VEHICLE_HEADLIGHTS_HLSLI
#define METROPLEX_VEHICLE_HEADLIGHTS_HLSLI

// Include after linearViewDepth/reconstructViewPosition and the post constants.
// The CPU supplies view-space xyz/range, view-space direction/outer cosine,
// linear RGB/inner cosine and control=(count,receiver fade begin/end,enabled).
// A screen-depth trace cannot see hidden geometry. Unverifiable offscreen or
// behind-camera paths therefore contribute no light, keeping closed walls dark.
float vehicleHeadlightVisibility(float3 receiver,float3 normal,float3 source,uint tier) {
    const float3 start=receiver+normal*.045f;
    const float3 path=source-start;
    const float distance=length(path);
    const uint steps=tier==0U?12U:tier==1U?10U:tier==2U?8U:6U;
    [loop] for(uint step=1U;step<=steps;++step) {
        // Include the emitter endpoint: a hidden car cannot project a beam
        // through a foreground building merely because intermediate taps miss it.
        const float3 q=start+path*(float(step)/float(steps));
        if(q.z<=.01f) return 0.0f;
        const float2 rayUv=float2(.5f+q.x/(2.0f*q.z*tanHalfFov*aspectRatio),
            .5f-q.y/(2.0f*q.z*tanHalfFov));
        if(any(rayUv<=0.0f)||any(rayUv>=1.0f)) return 0.0f;
        const float blocker=sceneDepth.SampleLevel(linearClamp,rayUv,0);
        if(blocker>=.999999f) continue;
        const float difference=q.z-linearViewDepth(blocker);
        // A thin positive depth layer is enough to reject this narrow beam.
        // The small bias prevents the road itself from shadowing a grazing ray.
        const float bias=.10f+min(.12f,distance*.004f);
        if(difference>bias) return 0.0f;
    }
    return 1.0f;
}

float3 vehicleHeadlightLighting(float2 uv,float3 p,float3 n,float3 color,float occlusionEnabled) {
    if(vehicleHeadlightControl.w<.5f || nightFactor<=.001f ||
        p.z>=vehicleHeadlightControl.z) return color;
    const float3 worldUp=normalize(localLampUpCutoff.xyz+1.e-8f);
    const float groundFacing=smoothstep(.55f,.85f,dot(n,worldUp));
    if(groundFacing<=.001f) return color;
    const float receiverFade=1.0f-smoothstep(vehicleHeadlightControl.y,
        vehicleHeadlightControl.z,p.z);
    const float3 receiver=min(color/max(.16f,daylight*.35f+nightFactor*.20f),.65f);
    const uint count=min(32U,(uint)max(0.0f,vehicleHeadlightControl.x));
    const uint tier=postQualityTier();
    [loop] for(uint lamp=0U;lamp<count;++lamp) {
        const float4 source=vehicleHeadlightPositionRange[lamp];
        if(source.w<=0.0f) continue;
        const float3 fromSource=p-source.xyz;
        if(any(abs(fromSource)>=source.w)) continue;
        const float distance=length(fromSource);
        if(distance<.25f || distance>=source.w) continue;
        const float3 ray=fromSource/distance;
        const float4 aim=vehicleHeadlightDirectionOuter[lamp];
        const float4 tint=vehicleHeadlightColorInner[lamp];
        const float cone=smoothstep(aim.w,tint.w,dot(ray,aim.xyz));
        if(cone<=.001f) continue;
        // Receivers above the low beam cannot become a second street lamp.
        const float downward=1.0f-smoothstep(.0f,.12f,dot(fromSource,worldUp));
        float weight=cone*downward*groundFacing*saturate(dot(n,-ray))*
            pow(saturate(1.0f-distance/source.w),2.0f)*5.5f;
        if(weight<=.001f) continue;
        // Vehicle headlights always retain wall rejection, including Low. The
        // diagnostic occlusion switch affects the reference view only.
        if(occlusionEnabled>.5f)
            weight*=vehicleHeadlightVisibility(p,n,source.xyz,tier);
        color+=receiver*tint.rgb*weight*nightFactor*receiverFade;
    }
    return color;
}

#endif
