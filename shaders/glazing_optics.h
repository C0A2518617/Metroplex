#ifndef METROPLEX_GLAZING_OPTICS_H
#define METROPLEX_GLAZING_OPTICS_H
#ifdef __cplusplus
#include <algorithm>
#include <cmath>
namespace metroplex::graphics {
#define GO_INLINE inline
#define GO_CLAMP(x,a,b) std::clamp(x,a,b)
#define GO_SQRT(x) std::sqrt(x)
#else
#define GO_INLINE
#define GO_CLAMP(x,a,b) clamp(x,a,b)
#define GO_SQRT(x) sqrt(x)
#endif
struct GlazingOptics { float reflectance; float path; };
// Incoherent parallel air/glass/air sheet, IOR 1.5. Refraction bounds the
// absorption path even at grazing incidence; both blend outputs share it.
GO_INLINE GlazingOptics glazingOptics(float cosine) {
    const float c=GO_CLAMP(cosine,0.0f,1.0f);
    const float ct=GO_SQRT(1.0f-(1.0f-c*c)/2.25f);
    const float rs=(c-1.5f*ct)/(c+1.5f*ct);
    const float rp=(1.5f*c-ct)/(1.5f*c+ct);
    const float f=.5f*(rs*rs+rp*rp);
    GlazingOptics result;result.reflectance=2.0f*f/(1.0f+f);result.path=.20f/ct;
    return result;
}
#undef GO_INLINE
#undef GO_CLAMP
#undef GO_SQRT
#ifdef __cplusplus
}
#endif
#endif
