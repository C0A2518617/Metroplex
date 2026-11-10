#ifndef METROPLEX_BUILDING_WEATHERING_HLSLI
#define METROPLEX_BUILDING_WEATHERING_HLSLI

float buildingWeatherHash(float2 p) {
    return frac(sin(dot(p,float2(127.1f,311.7f)))*43758.5453f);
}

// Class numbers match AuthoredBuildingMaterial in road_render.h. Unknown
// historical materials are accepted only when the caller identifies a wall.
bool buildingWeatherSurface(uint cls, bool legacyWall) {
    return (cls>=1U && cls<=5U) || cls==9U || cls==10U || cls==11U || cls==15U ||
        (cls==0U && legacyWall);
}
// Additional facade-only weathering. Heights and facade intervals are world
// aligned approximations; geometry does not expose sill or roof-edge positions.
float3 facadeWeather(float3 color, float3 p, float3 n, float2 uv, float distanceToEye) {
    uint flags = uint(materialResponse.w + .5f);
    if ((flags & 64U) != 0U || materialTuning.w > 1.0f || shadowQuality <= .5f) return color;
    float fade = 1.0f - smoothstep(75.0f, 260.0f, distanceToEye);
    if (fade <= .001f) return color;
    float strength = (flags & 128U) != 0U ? 2.0f : 1.0f;
    float horizontal = abs(n.x) > abs(n.z) ? p.z : p.x;
    float2 cell = floor(float2(horizontal / 1.6f, p.y / 3.2f));
    float3 h = frac(float3(cell.x, cell.y, cell.x) * .1031f);
    h += dot(h, h.yzx + 33.33f);
    float r = frac((h.x + h.y) * h.z);
    float panel = (r - .5f) * .10f;
    float x = frac(horizontal / 1.6f);
    float width = lerp(.025f, .075f, r);
    float streak = (1.0f - smoothstep(width * .5f, width, abs(x - .5f))) * step(.72f, r);
    float run = frac(-p.y / 3.2f);
    streak *= 1.0f - smoothstep(.25f, lerp(.35f, 1.0f, r), run);
    float vertical = 1.0f - smoothstep(.3f, .8f, abs(n.y));
    // Authored wall V is measured from the building ground plane. Recover
    // metres after placement scaling, including on elevated terrain.
    float2 uvx = ddx(uv), uvy = ddy(uv);
    float det = uvx.x * uvy.y - uvx.y * uvy.x;
    float height = abs(det) > 1.e-9f ? max(0.0f, uv.y *
        (-ddx(p.y) * uvy.x + ddy(p.y) * uvx.x) / det) : 20.0f;
    float ground = 1.0f - smoothstep(0.0f, 20.0f, height);
    float topDeposit = saturate(n.y) * (.025f + .025f * r);
    float gain = 1.0f + strength * fade * (panel * vertical - .055f * ground * vertical - .12f * streak * vertical + topDeposit);
    return color * gain;
}
float3 buildingWeatherAerial(float3 color, uint band) {
    float grey=dot(color,float3(.2126f,.7152f,.0722f));
    return lerp(color,grey.xxx,band>=2U?.12f+.08f*float(band-2U):0.0f)*
        (1.0f-.045f*float(band));
}
float3 buildingWeather(float3 color, float3 p, float3 n, float2 uv,
    uint band, uint seed6, uint cls, bool legacyWall, bool lightMode) {
    if (!buildingWeatherSurface(cls,legacyWall)) return color;
    float age=float(seed6)/63.0f;
    // Strongly skew normal buildings toward subtle ageing.
    float strength=.018f+.10f*age*age*age + float(band)*.085f;
    float horizontal=abs(n.x)>abs(n.z) ? p.z : p.x;
    float column=floor(horizontal*5.0f);
    float random=buildingWeatherHash(float2(column,float(seed6)+17.0f));
    float streak=(1-smoothstep(.025f,.13f,abs(frac(horizontal*5.0f)-.5f)))*
        smoothstep(.52f,.92f,random);
    // Face UVs restart at sills and panel edges. Break the downward streaks
    // with independently varied length, avoiding a uniform stripe pattern.
    float run=1-smoothstep(.15f,.8f,frac(uv.y*.36f+random*.47f));
    float vertical=1-smoothstep(.55f,.85f,abs(n.y));
    float grime=streak*run*vertical;
    // Tagged wall UV V is measured from the document ground plane. The UV
    // Jacobian converts it to placed metres, including vertical scaling.
    float ground=0.0f;
    if (cls>=1U && cls<=5U) {
        float2 uvx=ddx(uv), uvy=ddy(uv);
        float det=uvx.x*uvy.y-uvx.y*uvy.x;
        if (abs(det)>1.e-9f) {
            float yPerV=(-ddx(p.y)*uvy.x+ddy(p.y)*uvx.x)/det;
            float height=max(0.0f,uv.y*yPerV);
            ground=(1-smoothstep(.0f,.6f,height))*vertical;
        }
    }
    float dirt=strength*(grime*.70f+ground*.70f);
    if (!lightMode) {
        if (cls==10U)
            color=lerp(color,color*float3(.72f,.45f,.30f),saturate(grime*strength*.8f));
        else if (cls==1U || cls==4U)
            color+=float3(.12f,.12f,.10f)*grime*strength*.18f;
        float coarse=buildingWeatherHash(floor(float2(horizontal,p.y)*2.4f)+float(seed6));
        float seam=1-smoothstep(.015f,.07f,abs(frac(horizontal*.61f)-.5f));
        dirt+=strength*vertical*(seam*.18f+coarse*.12f);
        bool mineral=cls==1U || cls==3U || cls==4U || (cls==0U && legacyWall);
        if (mineral) {
            float shade=saturate(-n.z*.6f+.35f)+saturate(n.y)*.4f;
            float moss=saturate(ground*.8f+shade*.25f)*smoothstep(.42f,.76f,coarse)*strength;
            color=lerp(color,color*float3(.60f,.73f,.55f),saturate(moss));
        }
        // Roofs have tiled UVs, not an absolute roof footprint or drain
        // positions. Bias small deposits to seams and shaded slopes; do not
        // pretend that a repeated texture edge is a real roof boundary.
        if ((cls==9U || cls==10U || cls==11U) && band>0U && n.y>.25f) {
            float seamRoof=1-smoothstep(.025f,.10f,abs(frac(uv.x)-.5f));
            float shade=saturate(.35f-n.z*.65f);
            float spots=buildingWeatherHash(floor(p.xz*2.0f)+float(seed6));
            float amount=(band==1U?.018f:band==2U?.065f:.105f);
            float moss=amount*shade*seamRoof*smoothstep(.55f,.85f,spots);
            color=lerp(color,color*float3(.68f,.77f,.62f),moss);
        }
        if ((cls==1U || cls==4U || (cls==0U && legacyWall)) && band>0U) {
            float2 crackp=float2(horizontal,p.y)*1.25f;
            float zig=abs(frac(crackp.x+floor(crackp.y*2.0f)*.19f+random)-.5f);
            float crack=(1-smoothstep(.008f,.035f,zig))*
                smoothstep(.55f,.8f,coarse)*vertical;
            dirt+=crack*strength*(.35f+.18f*float(band));
            color+=crack*strength*.035f*float3(.8f,.8f,.72f);
        }
    }
    color*=1-saturate(dirt);
    color=buildingWeatherAerial(color,band);
    if (band==3U) color*=.88f;
    return color;
}
#endif
