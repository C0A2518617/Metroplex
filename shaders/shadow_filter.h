#ifndef METROPLEX_SHADOW_FILTER_H
#define METROPLEX_SHADOW_FILTER_H
#ifdef __cplusplus
namespace metroplex::graphics {
#define SHADOW_FILTER_INLINE inline
#else
#define SHADOW_FILTER_INLINE
#endif
// D3D GatherCmp order: lower-left, lower-right, upper-right, upper-left.
SHADOW_FILTER_INLINE float shadow_gather_bilinear(float lowerLeft,float lowerRight,
    float upperRight,float upperLeft,float x,float y) {
    const float upper=upperLeft+(upperRight-upperLeft)*x;
    const float lower=lowerLeft+(lowerRight-lowerLeft)*x;
    return upper+(lower-upper)*y;
}
#undef SHADOW_FILTER_INLINE
#ifdef __cplusplus
}
#endif
#endif
