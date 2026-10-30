#ifndef METROPLEX_VEGETATION_BILLBOARD_H
#define METROPLEX_VEGETATION_BILLBOARD_H
#ifdef __cplusplus
#include <cmath>
namespace metroplex::graphics {
#define VEGETATION_BILLBOARD_INLINE inline
#define VEGETATION_BILLBOARD_SQRT std::sqrt
#else
#define VEGETATION_BILLBOARD_INLINE
#define VEGETATION_BILLBOARD_SQRT sqrt
#endif

// Intersect p + t*v with the fitted ellipsoid, where a=dot(v/r,v/r),
// b=dot(p/r,v/r), c=dot(p/r,p/r)-1 and v points toward the viewer/light.
// The positive root selects the front surface. At an outline corner just
// outside the ellipse, use its tangent depth without expanding its coverage.
VEGETATION_BILLBOARD_INLINE float vegetation_billboard_front_depth(float a,float b,float c) {
    const float discriminant=b*b-a*c;
    return (-b+VEGETATION_BILLBOARD_SQRT(discriminant>0.0f?discriminant:0.0f)) /
        (a>1e-8f?a:1e-8f);
}

#undef VEGETATION_BILLBOARD_INLINE
#undef VEGETATION_BILLBOARD_SQRT
#ifdef __cplusplus
}
#endif
#endif
