#ifndef METROPLEX_OPTICS_SCREEN
#define METROPLEX_OPTICS_SCREEN
// Screen-space optics added to the linear HDR scene before tone mapping.
// Always on (cheap): crepuscular rays from the depth sky mask and a night
// lamp corona from the existing bloom pyramid. Lens artefacts (flare ghosts,
// sunstar, star filter, anamorphic streak) only in cinematic or photo modes.

// Sun position on screen. The previous-frame clip transform maps a direction
// (w = 0) independently of translation; one frame of lag is invisible here.
bool opticsSunScreen(out float2 sunUv) {
    sunUv = 0.0f;
    if (cinematicCamera.w >= 2.0f) return false; // orthographic: no sun disc
    const float4 dir = float4(skySunDirection.xyz, 0.0f);
    const float4 clip = float4(dot(previousClipRow0, dir), dot(previousClipRow1, dir),
        dot(previousClipRow2, dir), dot(previousClipRow3, dir));
    if (clip.w <= 1.0e-4f) return false;
    sunUv = float2(clip.x / clip.w * .5f + .5f, .5f - clip.y / clip.w * .5f);
    return true;
}

float opticsSkyMask(float2 uv) {
    if (any(uv < 0.0f) || any(uv > 1.0f)) return 0.0f;
    return sceneDepth.SampleLevel(linearClamp, uv, 0.0f) >= .999999f ? 1.0f : 0.0f;
}

// Fraction of the sun disc not hidden by terrain or buildings.
float opticsSunVisibility(float2 sunUv) {
    const float2 r = float2(inverseFullResolution.x / inverseFullResolution.y, 1.0f) * .006f;
    return (opticsSkyMask(sunUv) + opticsSkyMask(sunUv + float2(r.x, 0.0f)) +
        opticsSkyMask(sunUv - float2(r.x, 0.0f)) + opticsSkyMask(sunUv + float2(0.0f, r.y)) +
        opticsSkyMask(sunUv - float2(0.0f, r.y))) * .2f;
}

// Cloud transmittance toward the sun from the camera (for the disc, glare
// and flare) and along a sky pixel's view ray (for cloud-gap shafts).
float opticsCloudRegimeAmount() { return visualTuning0.y; }
float opticsSunCloudTransmittance() {
    const float eyeY = atmosphereEye.y;
    if (eyeY >= 4400.0f) return 1.0f;
    const CloudRegime r = cloudRegime(visualTuning0.y, weatherWetness(), cinematicCamera.z);
    // Thin cumulus edges in front of the sun still blaze: soften the curve.
    return pow(cloudSunTransmittance(atmosphereEye.xyz, skySunDirection.xyz, cinematicCamera.z, r), .45f);
}
float opticsSkyCloudOcclusion(float2 uv, CloudRegime r) {
    const float3 ray = skyRay(uv);
    if (ray.y <= .01f || atmosphereEye.y >= 1850.0f) return 1.0f;
    const float travel = (1850.0f - atmosphereEye.y) / ray.y;
    const float c = cloudColumnCoarse(atmosphereEye.xz + ray.xz * min(travel, 40000.0f), cinematicCamera.z, r);
    return exp(-c * 3.5f);
}

float3 opticsSunColor() {
    const float elevation = skySunDirection.y;
    return lerp(float3(1.0f, .55f, .26f), float3(1.0f, .90f, .76f), smoothstep(.02f, .35f, elevation));
}

float3 applyScreenOptics(float2 uv, float2 pixel, float depth, float3 color) {
    const float aspect = inverseFullResolution.y / inverseFullResolution.x;
    float2 sunUv;
    const float sunCloudT = opticsSunCloudTransmittance();
    const bool sunProjected = opticsSunScreen(sunUv) && daylight > .02f && skySunDirection.y > -.03f;
    // 0 on screen, fading over half a screen beyond the frame edge.
    const float2 outside = max(0.0f, max(-sunUv, sunUv - 1.0f));
    const float nearScreen = sunProjected ? 1.0f - smoothstep(0.0f, .5f, max(outside.x, outside.y)) : 0.0f;

    // Crepuscular rays: march the depth sky mask toward the sun. Light leaks
    // only through gaps between buildings, ridges and clouds of geometry; the
    // per-pixel dither (static, so captures stay frame-identical) turns the
    // taps into smooth shafts. Pixels
    // whose radial falloff is negligible skip the march entirely.
    const float2 sunOffset = (uv - sunUv) * float2(aspect, 1.0f);
    const float radial = exp(-length(sunOffset) * 2.0f);
    [branch] if (nearScreen > .001f && radial > .06f) {
        const float2 toSun = sunUv - uv;
        const float dither = frac(52.9829189f * frac(dot(pixel, float2(.06711056f, .00583715f))));
        // Light reaches the air along the march only through open sky: gaps
        // between buildings and terrain (depth) and gaps in the shared cloud
        // field along each sample's view ray. Real clouds cast real shafts.
        const CloudRegime regime = cloudRegime(visualTuning0.y, weatherWetness(), cinematicCamera.z);
        float shafts = 0.0f, weight = 0.0f, decay = 1.0f;
        [unroll] for (int i = 0; i < 5; ++i) {
            const float t = (float(i) + dither) / 5.0f;
            const float2 tap = uv + toSun * t * .85f;
            shafts += opticsSkyMask(tap) * opticsSkyCloudOcclusion(tap, regime) * decay;
            weight += decay;
            decay *= .90f;
        }
        shafts /= weight;
        const float lowSun = 1.0f - smoothstep(.08f, .55f, skySunDirection.y);
        const float rays = shafts;
        // A sun hidden behind broken cloud throws the strongest shafts.
        const float hidden = 1.0f - sunCloudT;
        const float strength = (.30f + .55f * lowSun) * (1.0f + hidden * 1.4f) * daylight * nearScreen *
            (1.0f - weatherWetness() * .7f) * (.6f + .4f * saturate(atmosphereEye.w));
        // Only the lit part of the air glows; shadowed foreground stays.
        color += opticsSunColor() * rays * radial * strength;
    }

    // Night lamp corona: the band between the broad and tight bloom scales is
    // a ring around each bright source; tint it like water-droplet diffraction.
    [branch] if (nightFactor > .05f && visualTuning0.x > 0.0f) {
        const float3 tight = bloomHalf.SampleLevel(linearClamp, uv, 0.0f).rgb;
        const float3 broad = bloomQuarter.SampleLevel(linearClamp, uv, 0.0f).rgb;
        const float tightL = dot(tight, float3(.2126f, .7152f, .0722f));
        const float broadL = dot(broad, float3(.2126f, .7152f, .0722f));
        const float ring = max(0.0f, broadL - tightL * .55f);
        const float hue = saturate(tightL / max(broadL, 1.0e-4f));
        const float3 tint = lerp(float3(1.0f, .72f, .48f), float3(.62f, .78f, 1.0f), hue);
        color += tint * ring * saturate(nightFactor) * .18f * (1.0f + atmosphereEye.w * .6f);
    }

    // Sun glare: the sky (and its sun) is composed after bloom extraction,
    // so the sun never bloomed. Add the eye/lens glare analytically: a hot
    // core, a broad halo and veiling glare that lifts and flattens the
    // whole frame, all gated by terrain/buildings and cloud in front.
    float sunGlare = 0.0f;
    [branch] if (nearScreen > .001f) {
        sunGlare = opticsSunVisibility(saturate(sunUv)) * sunCloudT *
            nearScreen * daylight * (1.0f - weatherWetness() * .85f);
        [branch] if (sunGlare > .001f) {
            const float d = length((uv - sunUv) * float2(aspect, 1.0f));
            const float lobe = 1.6f * exp(-d * 34.0f) + .42f * exp(-d * 8.0f) + .10f * exp(-d * 2.2f);
            const float3 glareColor = opticsSunColor();
            color += glareColor * lobe * sunGlare * 1.15f;
            // Veiling glare: scattered light inside the eye/lens.
            const float veil = sunGlare * (.35f + .65f * (1.0f - smoothstep(.10f, .45f, skySunDirection.y)));
            color = lerp(color, color * .86f + glareColor * .09f, saturate(veil * .55f));
        }
    }

    const bool lensMode = cinemaEnabled() || photoGradeStrength > 0.0f || photoBlurStrength > 0.0f;
    if (!lensMode) return color;

    // Sun flare: ghost chain mirrored through the frame centre, a soft halo
    // ring and a six-blade sunstar. Hidden suns produce nothing.
    [branch] if (nearScreen > .001f) {
        const float visible = sunGlare;
        [branch] if (visible > .001f) {
            const float2 axis = .5f - sunUv;
            static const float ghostT[5] = {.45f, .80f, 1.15f, 1.50f, 1.90f};
            static const float ghostR[5] = {.018f, .045f, .028f, .075f, .040f};
            static const float3 ghostC[5] = {float3(.9f, .6f, .3f), float3(.35f, .7f, .55f),
                float3(.7f, .45f, .9f), float3(.3f, .5f, .9f), float3(.95f, .75f, .4f)};
            float3 flare = 0.0f;
            [unroll] for (int g = 0; g < 5; ++g) {
                const float2 center = sunUv + axis * ghostT[g];
                const float dist = length((uv - center) * float2(aspect, 1.0f));
                flare += ghostC[g] * (1.0f - smoothstep(ghostR[g] * .55f, ghostR[g], dist)) *
                    (.35f + .65f * smoothstep(0.0f, ghostR[g], dist));
            }
            const float2 fromCentre = (uv - .5f) * float2(aspect, 1.0f);
            const float haloRadius = .42f;
            const float haloBand = length(fromCentre) - haloRadius;
            flare += opticsSpectrum(saturate(.5f + haloBand * 18.0f)) *
                exp(-pow(haloBand / .018f, 2.0f)) * .45f *
                saturate(dot(normalize(fromCentre + 1.0e-5f), normalize((sunUv - .5f) * float2(aspect, 1.0f) + 1.0e-5f)));
            const float2 d = (uv - sunUv) * float2(aspect, 1.0f);
            const float angle = atan2(d.y, d.x);
            const float star = pow(abs(cos(angle * 3.0f)), 140.0f) * exp(-length(d) * 9.0f) +
                exp(-length(d) * 40.0f) * .6f;
            color += (flare * .11f + opticsSunColor() * star * .55f) * visible;
        }
    }

    // Night lens: star filter (three axes) and a horizontal anamorphic
    // streak, both gathered from the quarter-resolution bloom so every bright
    // source participates at a fixed 24-tap cost. Real night only.
    [branch] if (nightFactor > .5f && visualTuning0.x > 0.0f) {
        const float2 px = inverseBloomQuarterResolution;
        float3 star = 0.0f;
        [unroll] for (int a = 0; a < 3; ++a) {
            const float theta = radians(30.0f + 60.0f * a);
            const float2 dir = float2(cos(theta), sin(theta)) * px;
            [unroll] for (int s = 1; s <= 2; ++s) {
                const float w = exp(-float(s) * .55f);
                star += (bloomQuarter.SampleLevel(linearClamp, uv + dir * s * 3.5f, 0.0f).rgb +
                    bloomQuarter.SampleLevel(linearClamp, uv - dir * s * 3.5f, 0.0f).rgb) * w;
            }
        }
        float3 streak = 0.0f;
        [unroll] for (int s = 1; s <= 6; ++s) {
            const float2 offset = float2(px.x * s * 8.0f, 0.0f);
            streak += (bloomQuarter.SampleLevel(linearClamp, uv + offset, 0.0f).rgb +
                bloomQuarter.SampleLevel(linearClamp, uv - offset, 0.0f).rgb) * exp(-float(s) * .32f);
        }
        const float n = saturate(nightFactor);
        color += star * .06f * n + dot(streak, float3(.2126f, .7152f, .0722f)) *
            float3(.35f, .55f, 1.0f) * .035f * n;
    }
    return color;
}
#endif
