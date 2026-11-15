#pragma once
#include "engine/graphics/virtual_material_ranges.h"
#include "engine/graphics/virtual_material_atlas.h"
#include <array>
#include <span>
namespace metroplex::graphics::virtual_material_cache {
struct ProjectionFrame {
    std::array<float,20> camera{};
    unsigned width=0,height=0;
    std::array<double,4> determinant{};
};
inline ProjectionFrame prepare_projection(std::span<const float,20> c,unsigned width,unsigned height) {
    ProjectionFrame frame;std::copy(c.begin(),c.end(),frame.camera.begin());frame.width=width;frame.height=height;
    // For y=a*x+b*z+d the homogeneous projection determinant is affine in
    // (a,b,d). Interval evaluation bounds every triangle, including perspective
    // interiors; it is not merely an eight-corner Jacobian sample.
    const auto determinant=[&](double a,double b,double d) {
        std::array<double,9> m{};const unsigned rows[3]={0,4,12};
        const double relative_d=d+a*c[16]+b*c[17];
        for(unsigned i=0;i<3;++i){const unsigned j=rows[i];m[i*3]=c[j]+c[j+1]*a;
            m[i*3+1]=c[j+2]+c[j+1]*b;m[i*3+2]=c[j+3]+c[j+1]*relative_d;}
        return m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+m[2]*(m[3]*m[7]-m[4]*m[6]);
    };
    const double base=determinant(0,0,0);
    frame.determinant={base,determinant(1,0,0)-base,determinant(0,1,0)-base,determinant(0,0,1)-base};
    return frame;
}
// Conservative upper bound on projected pixels/metre over the range AABB.
// 1.25 is an explicit artistic texel-density tolerance, not an equality claim.
inline int choose_level(const TerrainRange& r,const ProjectionFrame& frame,unsigned* rejection=nullptr,double base_metres=16.,bool screen_density_only=false) {
    const auto& c=frame.camera;const unsigned width=frame.width,height=frame.height;
    if(rejection)*rejection=0;
    const auto reject=[&](unsigned reason){if(rejection)*rejection=reason;return -1;};
    if(!virtual_material_atlas::valid_base(base_metres) || !r.material_safe || r.may_water || !width || !height || r.min_y<=-65535 || r.max_y>=65535)return reject(1);
    const std::array<double,3> endpoints0{r.bounds.min_x-c[16],r.min_y,r.bounds.min_z-c[17]};
    const std::array<double,3> endpoints1{r.bounds.max_x-c[16],r.max_y,r.bounds.max_z-c[17]};
    for(unsigned axis=0;axis<3;++axis)
        if(!std::isfinite(endpoints0[axis]) || !std::isfinite(endpoints1[axis]))return reject(2);
    const auto extrema=[&](unsigned row) {
        double low=0,high=0;
        for(unsigned axis=0;axis<3;++axis) {
            const double lo=std::min(endpoints0[axis],endpoints1[axis]);
            const double hi=std::max(endpoints0[axis],endpoints1[axis]);
            // Each sum retains the original j=0..3 accumulation order.
            low+=c[row+axis]*(c[row+axis]>=0?lo:hi);
            high+=c[row+axis]*(c[row+axis]>=0?hi:lo);
        }
        low+=c[row+3]*1.;high+=c[row+3]*1.;
        return std::array<double,2>{low,high};
    };
    const auto x=extrema(0),y=extrema(4),w=extrema(12);
    for(const auto& interval:{x,y,w})for(const auto value:interval)
        if(!std::isfinite(value))return reject(2);
    if(w[0]<=.001)return reject(2);
    const double minw=std::min(1.e300,w[0]),maxw=std::max(0.,w[1]);
    const double maxx=std::max(std::abs(x[0]),std::abs(x[1])),maxy=std::max(std::abs(y[0]),std::abs(y[1]));
    const auto bound=[&](unsigned row,unsigned axis,double slope,double clip,unsigned pixels) {
        return ((std::abs(c[row+axis])+std::abs(c[row+1])*slope)*maxw+
            clip*(std::abs(c[12+axis])+std::abs(c[13])*slope))/(minw*minw)*(pixels*.5);
    };
    const double ax=bound(0,0,r.max_abs_slope_x,maxx,width),az=bound(0,2,r.max_abs_slope_z,maxx,width),
        bx=bound(4,0,r.max_abs_slope_x,maxy,height),bz=bound(4,2,r.max_abs_slope_z,maxy,height);
    const double norm=std::sqrt(ax*ax+az*az+bx*bx+bz*bz);
    if(!std::isfinite(norm)||norm<=0)return reject(3);
    if(screen_density_only) {
        if(std::max(r.max_abs_slope_x,r.max_abs_slope_z)>1.5)return reject(6);
        // Bound against the finer screen axis so oblique terrain never upscales
        // coarse baked texels over native pixels.
        const double max_axis=std::max(std::hypot(ax,az),std::hypot(bx,bz));
        const double resolved=1.25/max_axis;
        constexpr double max_screen_density_texel=0.25;
        for(int level=2;level>=0;--level) {
            const double texel=base_metres*double(1U<<level)/256.;
            if(texel<=resolved && texel<=max_screen_density_texel)return level;
        }
        return reject(5);
    }
    const auto& coefficients=frame.determinant;
    const double base=coefficients[0],da=coefficients[1],db=coefficients[2],dd=coefficients[3];
    double lower=base,upper=base;
    const auto add=[&](double coefficient,double lo,double hi){lower+=std::min(coefficient*lo,coefficient*hi);upper+=std::max(coefficient*lo,coefficient*hi);};
    add(da,r.slope_x_min,r.slope_x_max);add(db,r.slope_z_min,r.slope_z_max);add(dd,r.plane_d_min,r.plane_d_max);
    if(!std::isfinite(lower)||!std::isfinite(upper)|| (lower<=0 && upper>=0))return reject(4);
    const double det_lower=std::min(std::abs(lower),std::abs(upper))*double(width)*height*.25/(maxw*maxw*maxw);
    if(!(det_lower>1e-12))return reject(4);
    const double major_world_upper=norm/det_lower;
    const double minor_world_upper=1./std::sqrt(det_lower);
    // The atlas stores already-composited material, including screen-footprint
    // fades. Filtering that material cannot reproduce a different fade weight.
    // .18m is the earliest normal-mode footprint fade (aerialPhotoWeight).
    // Keep native and bake footprints below it; unproven ranges shade natively.
    constexpr double material_fade_begin=.18;
    const double surface_stretch=std::sqrt(1.+r.max_abs_slope_x*r.max_abs_slope_x+
        r.max_abs_slope_z*r.max_abs_slope_z);
    if(!std::isfinite(surface_stretch) || major_world_upper*surface_stretch>material_fade_begin)
        return reject(6);
    const double bake_stretch=std::sqrt(1.+std::max(r.max_abs_slope_x*r.max_abs_slope_x,
        r.max_abs_slope_z*r.max_abs_slope_z));
    // Anisotropy 8 limits the filter LOD by max(minor,major/8).
    // Three texels (rather than mip2's four) reserve filtering margin:
    // major support <=24 base texels, inside the 32-texel gutter.
    // Hardware filtering is approximate; this remains a visual-validation gate.
    const double filter_world_upper=std::max(minor_world_upper,major_world_upper/8.);
    const double permitted=1.25/norm;
    for(int level=2;level>=0;--level) {
        const double texel=base_metres*double(1U<<level)/256.;
        if(texel<=permitted && filter_world_upper<=texel*3. && texel*bake_stretch<=material_fade_begin)return level;
    }
    return reject((base_metres/256.)>permitted ? 5U : 6U);
}
inline int choose_level(const TerrainRange& r,std::span<const float,20> c,unsigned width,unsigned height,unsigned* rejection=nullptr) {
    return choose_level(r,prepare_projection(c,width,height),rejection);
}
}
