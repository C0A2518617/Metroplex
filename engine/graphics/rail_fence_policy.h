#pragma once

#include "engine/rail/rail_network.h"
#include <algorithm>
#include <cmath>

namespace metroplex::graphics {
// side is relative to the edge's from-to direction.
inline bool rail_fence_bundle_side(const rail::RailBundle& bundle,
    const rail::RailBundleEdge& interval, std::uint8_t lane, double side, double s) {
    const double bundle_side = interval.forward ? side : -side;
    for (const auto& other : bundle.lanes) {
        if ((bundle_side < 0.0 && other.lane_index >= lane) ||
            (bundle_side > 0.0 && other.lane_index <= lane)) continue;
        for (const auto& span : other.edges)
            if (s >= span.s_begin - 1e-7 && s <= span.s_end + 1e-7) return false;
    }
    return true;
}

inline bool rail_fence_near_track(double ax, double az, double bx, double bz,
    double cx, double cz, double dx, double dz, double clearance = 1.8) {
    const auto cross = [](double ux, double uz, double vx, double vz) { return ux*vz-uz*vx; };
    const double rx=bx-ax, rz=bz-az, sx=dx-cx, sz=dz-cz;
    const double den=cross(rx,rz,sx,sz);
    if (std::abs(den)>1e-12) {
        const double t=cross(cx-ax,cz-az,sx,sz)/den;
        const double u=cross(cx-ax,cz-az,rx,rz)/den;
        if (t>=0.0 && t<=1.0 && u>=0.0 && u<=1.0) return true;
    }
    const auto distance = [](double px,double pz,double x0,double z0,double x1,double z1) {
        const double vx=x1-x0,vz=z1-z0, length2=vx*vx+vz*vz;
        const double t=length2>0.0?std::clamp(((px-x0)*vx+(pz-z0)*vz)/length2,0.0,1.0):0.0;
        return std::hypot(px-x0-t*vx,pz-z0-t*vz);
    };
    return std::min({distance(ax,az,cx,cz,dx,dz), distance(bx,bz,cx,cz,dx,dz),
        distance(cx,cz,ax,az,bx,bz), distance(dx,dz,ax,az,bx,bz)}) < clearance;
}
}
