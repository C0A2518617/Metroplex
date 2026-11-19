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

float buildingWeatherExposure(uint band, uint seed6) {
    // The seed varies buildings in the same condition band. Lifecycle
    // condition controls the larger changes across the city.
    const float variation = float(seed6)/63.0f;
    return .12f + .28f*variation*variation + .20f*float(band);
}

float3 buildingRoofWeather(float3 color, float2 position, float3 normal,
    uint cls, float exposure) {
    const float upward = smoothstep(.25f,.68f,normal.y);
    if (upward <= .001f) return color;
    const float shade = saturate(.48f-.65f*normal.z);
    const float patch = smoothstep(.36f,.72f,cinemaNoise(position*.36f+17.0f));
    const float damp = upward*patch*exposure*(.35f+.65f*shade)*
        lerp(.60f,1.0f,saturate(seasonalGround.z));
    // Tile supports more visible moss. Slate, flat roofs and coated metal
    // share a roof tag, so give them a softer damp and soot response,
    // plus subtle ridge/eave modulation to separate neighbouring roofs.
    const float3 stain = cls==9U ? float3(.59f,.71f,.51f) : float3(.69f,.74f,.68f);
    const float eaveWave = frac(dot(position, float2(.18f, .23f)));
    const float slopeEdge = smoothstep(.15f, .85f, abs(eaveWave - .5f) * 2.0f);
    color *= lerp(.91f, 1.07f, slopeEdge * upward * .65f);
    return lerp(color,color*stain,damp);
}

float3 buildingWeather(float3 color, float3 p, float3 n, float2 uv,
    uint band, uint seed6, uint cls, bool legacyWall, bool lightMode) {
    if (!buildingWeatherSurface(cls,legacyWall)) return color;
    const float exposure = buildingWeatherExposure(band,seed6);
    const float strength = exposure*.48f;
    const float sunExposure = saturate(.5f+.5f*n.z);
    const float fading = exposure*lerp(.12f,.27f,sunExposure);
    const float luma = dot(color,float3(.2126f,.7152f,.0722f));
    const bool painted = cls==1U || cls==2U || cls==5U || cls==11U;
    color = lerp(color,lerp(color,luma.xxx,.68f)*1.07f,fading*(painted?1.0f:.36f));
    if (cls==9U || cls==11U) {
        if (!lightMode)
            color = buildingRoofWeather(color,p.xz,n,cls,exposure);
        return buildingWeatherAerial(color,band);
    }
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
            ground=(1-smoothstep(.12f,1.15f,height))*vertical;
        }
    }
    float dirt=strength*(grime*.78f+ground*.85f);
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
            float shade=saturate(-n.z*.6f+.35f);
            float moss=ground*lerp(.35f,.9f,shade)*smoothstep(.42f,.76f,coarse)*exposure;
            color=lerp(color,color*float3(.60f,.73f,.55f),saturate(moss));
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
