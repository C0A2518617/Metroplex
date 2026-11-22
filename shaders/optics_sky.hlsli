#ifndef METROPLEX_OPTICS_SKY
#define METROPLEX_OPTICS_SKY
// Analytic sky optics evaluated per sky pixel from the view ray alone: no
// extra passes, textures or ray marches. Angles follow the real phenomena
// (rainbow 42/51 deg about the antisolar point, ice halo 22 deg, parhelia,
// pillars, small cloud corona rings) but the radiance is a restrained,
// art-directed approximation. Ice-crystal displays are weather "moments":
// a slow deterministic event window gates them, thin cloud carries them.

float opticsHash(float n) { return frac(sin(n * 12.9898f) * 43758.5453f); }

// Art-directed urban night: one hemisphere grid, one arithmetic hash, no
// textures/neighbour searches. Stereographic projection has no azimuth seam
// or polar singularity. Coverage alone hides stars; city light never does.
static const float NIGHT_STAR_DENSITY_THRESHOLD = .78f;
float3 denseNightStars(float3 ray, float night, float coverage, float seconds) {
    const float2 uv = ray.xz / max(.01f,1.0f + ray.y) * 230.0f;
    // Derivatives must be evaluated before the per-pixel horizon branch.
    const float aa = max(.012f, length(fwidth(uv)) * .42f);
    [branch] if (night < .38f || ray.y < 0.0f) return 0.0f;
    float3 h = frac(float3(floor(uv).xy, floor(uv).x) * float3(.1031f,.1030f,.0973f));
    h += dot(h, h.yxz + 33.33f);
    h = frac((h.xxy + h.yzz) * h.zyx);
    const float2 d = frac(uv) - (.18f + h.xy * .64f);
    const float bright = step(.935f, h.z);
    const float radius = lerp(.026f, .075f, bright);
    const float core = 1.0f - smoothstep(max(0.0f,radius-aa),radius+aa,length(d));
    const float energy = min(1.0f, radius*radius / (aa*aa));
    const float twinkle = .83f + .17f * sin(seconds * (.40f + h.x*.35f) + h.y*31.0f);
    const float crossStar = step(.994f,h.z) *
        (saturate(1.0f-abs(d.x)/(.014f+aa)) * saturate(1.0f-abs(d.y)/.34f) +
         saturate(1.0f-abs(d.y)/(.014f+aa)) * saturate(1.0f-abs(d.x)/.34f));
    const float3 tint = h.x < .42f ? float3(.66f,.80f,1.0f) :
        h.x < .76f ? float3(1.0f,.97f,.91f) :
        h.x < .94f ? float3(1.0f,.84f,.57f) : float3(1.0f,.61f,.56f);
    const float stars = (core * energy * lerp(.85f,5.0f,bright) + crossStar*.30f) *
        step(NIGHT_STAR_DENSITY_THRESHOLD,h.z) * twinkle;
    const float bandDistance = dot(ray,float3(.32f,.57f,-.757f));
    const float milkyWay = exp2(-bandDistance*bandDistance*42.0f) *
        (.62f+.38f*sin(ray.x*19.0f+ray.z*13.0f));
    const float clearSky=1.0f-saturate(coverage);
    const float transmission=clearSky*clearSky*clearSky;
    return (tint*stars + float3(.010f,.019f,.042f)*milkyWay +
        lerp(float3(.002f,.006f,.018f),float3(.003f,.013f,.036f),saturate(ray.y))) *
        smoothstep(.48f,.92f,night) * smoothstep(.02f,.18f,ray.y) * transmission;
}

// Visible spectrum ramp: 0 = violet ... 1 = red.
float3 opticsSpectrum(float t) {
    return saturate(1.5f - abs(4.0f * saturate(t) - float3(3.3f, 2.1f, 0.9f)));
}


float3 skyOptics(float3 ray, float3 sun, float day, float night, float coverage, float amount,
    float wet, float seconds, float humidity, uint qualityTier) {
    float3 result = qualityTier < 3U ? denseNightStars(ray,night,coverage,seconds) : 0.0f.xxx;
    const float sunCos = dot(ray, sun);
    const float sunAngle = degrees(acos(clamp(sunCos, -1.0f, 1.0f)));
    const float sunElevation = degrees(asin(clamp(sun.y, -1.0f, 1.0f)));
    const float rayElevation = degrees(asin(clamp(ray.y, -1.0f, 1.0f)));
    const float thinCloud = smoothstep(.04f, .20f, coverage) * (1.0f - smoothstep(.45f, .80f, coverage));
    const float3 sunlight = lerp(float3(1.0f, .62f, .34f), float3(1.0f, .93f, .84f),
        smoothstep(2.0f, 25.0f, sunElevation));

    // Silver lining: only the thinnest cloud fringe within ~15 deg of the sun
    // forward-scatters; wider lobes outlined every cumulus like a glow filter.
    const float fringe = smoothstep(.02f, .08f, coverage) * (1.0f - smoothstep(.12f, .30f, coverage));
    result += sunlight * fringe * pow(saturate(sunCos), 40.0f) * day * .60f;

    // Cloud corona: small diffraction rings through thin cloud (sun or moon).
    {
        const float3 moon = atmosphere_moon_direction(sun);
        const float moonAngle = degrees(acos(clamp(dot(ray, moon), -1.0f, 1.0f)));
        const float ringT = saturate((sunAngle - 1.4f) / 4.2f);
        const float ring = exp(-pow((sunAngle - 3.2f) / 1.6f, 2.0f));
        result += opticsSpectrum(ringT) * ring * thinCloud * day * .40f;
        const float moonRing = exp(-pow((moonAngle - 2.6f) / 1.3f, 2.0f));
        result += opticsSpectrum(saturate((moonAngle - 1.2f) / 3.4f)) * moonRing *
            thinCloud * saturate(night) * .05f;
    }

    // Cloud iridescence: pastel bands on thin cloud 6-20 deg from the sun.
    {
        const float band = smoothstep(5.0f, 9.0f, sunAngle) * (1.0f - smoothstep(16.0f, 24.0f, sunAngle));
        const float3 pastel = .5f + .5f * cos(6.2831853f * (coverage * 5.0f + sunAngle * .09f +
            float3(0.0f, .33f, .67f)));
        result += (pastel - .5f) * band * thinCloud * day * .16f;
    }

    // Rainbow: sun shining into rain, primary at 42 deg, reversed secondary at
    // 51 deg, Alexander's dark band between, only while the sun is below 42 deg.
    [branch] if (wet > .0f && day > .05f && sunElevation > 1.0f && sunElevation < 41.0f) {
        const float anti = degrees(acos(clamp(-sunCos, -1.0f, 1.0f)));
        const float primary = saturate((anti - 40.4f) / 2.1f);
        const float primaryMask = smoothstep(40.0f, 40.6f, anti) * (1.0f - smoothstep(42.3f, 42.9f, anti));
        const float secondary = 1.0f - saturate((anti - 50.2f) / 3.4f);
        const float secondaryMask = smoothstep(49.8f, 50.4f, anti) * (1.0f - smoothstep(53.4f, 54.0f, anti));
        const float inside = (1.0f - smoothstep(36.0f, 40.4f, anti)) * smoothstep(0.0f, 30.0f, anti);
        const float dark = smoothstep(42.6f, 43.5f, anti) * (1.0f - smoothstep(49.4f, 50.2f, anti));
        const float ground = smoothstep(-2.0f, 3.0f, rayElevation);
        // Rain droplets sit in front of distant sky but thick cloud hides the bow.
        const float strength = wet * day * ground * (1.0f - coverage * .9f);
        result += opticsSpectrum(primary) * primaryMask * strength * .20f;
        result += opticsSpectrum(secondary) * secondaryMask * strength * .07f;
        result += float3(.10f, .11f, .12f) * inside * strength * .25f;
        result -= float3(.03f, .035f, .04f) * dark * strength;
    }

    // Ice-crystal displays in event windows: 22 deg halo, parhelia, pillar.
    // Ice displays need a cirrostratus regime from the shared cloud field.
    const float ice = smoothstep(.45f, .80f, cloudRegime(amount, wet, seconds).cirrus) *
        (1.0f - wet) * day * (1.0f - humidity * .5f);
    [branch] if (ice > .001f) {
        // The event itself implies a faint cirrostratus veil carrying the
        // crystals; thicker cumulus in front still hides the display.
        const float veil = (.45f + .55f * thinCloud) * (1.0f - smoothstep(.55f, .85f, coverage));
        result += float3(.06f, .065f, .07f) * ice * (1.0f - smoothstep(0.0f, 40.0f, sunAngle)) * veil;
        const float haloT = saturate((sunAngle - 21.2f) / 2.4f);
        const float halo = exp(-pow((sunAngle - 22.2f) / .9f, 2.0f)) +
            .35f * exp(-pow((sunAngle - 23.4f) / 2.6f, 2.0f));
        result += lerp(float3(1.0f, .55f, .35f), float3(.85f, .92f, 1.0f), haloT) *
            halo * veil * ice * .80f;
        // Parhelia sit at the halo's elevation, moving out as the sun climbs.
        [branch] if (sunElevation < 32.0f) {
            const float offset = 22.0f / max(.4f, cos(radians(sunElevation)));
            const float azimuthRay = degrees(atan2(ray.z, ray.x));
            const float azimuthSun = degrees(atan2(sun.z, sun.x));
            float dAz = azimuthRay - azimuthSun;
            dAz = dAz - 360.0f * round(dAz / 360.0f);
            const float dEl = rayElevation - sunElevation;
            [unroll] for (int side = -1; side <= 1; side += 2) {
                const float along = (dAz * side - offset) * cos(radians(sunElevation));
                const float spot = exp(-(along * along) / 1.4f - (dEl * dEl) / 2.2f);
                const float tailT = saturate((along + 1.0f) / 2.5f);
                result += lerp(float3(1.0f, .45f, .25f), float3(1.0f, .97f, .92f), tailT) *
                    spot * veil * ice * .70f;
            }
        }
    }

    // Sun pillar: a vertical column over a sun near the horizon in cold air.
    [branch] if (sunElevation > -4.0f && sunElevation < 9.0f) {
        const float azimuthRay = degrees(atan2(ray.z, ray.x));
        const float azimuthSun = degrees(atan2(sun.z, sun.x));
        float dAz = azimuthRay - azimuthSun;
        dAz = dAz - 360.0f * round(dAz / 360.0f);
        const float above = rayElevation - sunElevation;
        const float pillar = exp(-pow(dAz / .55f, 2.0f)) *
            exp(-max(0.0f, above) / 7.0f) * smoothstep(-1.0f, .5f, above) *
            (1.0f - smoothstep(6.0f, 9.0f, sunElevation));
        result += float3(1.0f, .58f, .30f) * pillar * (.35f + .65f * ice) *
            (1.0f - humidity * .6f) * (1.0f - wet) * .35f;
    }
    return result;
}
#endif
