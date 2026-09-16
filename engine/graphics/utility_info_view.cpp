#include "engine/graphics/utility_info_view.h"
#include "engine/terrain/terrain_heightfield.h"
#include <cmath>
#include <stdexcept>

namespace metroplex::graphics {
void UtilityAreaMask::add_patch(double x, double z, double width, double depth,
    double rotation, std::uint64_t district) {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(width) ||
        !std::isfinite(depth) || !std::isfinite(rotation) || width<=0 || depth<=0 ||
        !std::isfinite(cell_size_) || cell_size_<=0) return;
    const auto c=std::cos(rotation), s=std::sin(rotation);
    const auto ex=(std::abs(c)*width+std::abs(s)*depth)*.5;
    const auto ez=(std::abs(s)*width+std::abs(c)*depth)*.5;
    // Bounded callers choose a coarser grid for distant views.
    if (ex/cell_size_>4096 || ez/cell_size_>4096 || std::abs(x/cell_size_)>1e8 || std::abs(z/cell_size_)>1e8) return;
    for(int iz=static_cast<int>(std::floor((z-ez)/cell_size_));iz<static_cast<int>(std::ceil((z+ez)/cell_size_));++iz)
        for(int ix=static_cast<int>(std::floor((x-ex)/cell_size_));ix<static_cast<int>(std::ceil((x+ex)/cell_size_));++ix) {
            const auto dx=(ix+.5)*cell_size_-x, dz=(iz+.5)*cell_size_-z;
            if(std::abs(dx*c+dz*s)>width*.5 || std::abs(-dx*s+dz*c)>depth*.5) continue;
            if(cells_.size()>=250'000 && !cells_.contains({ix,iz})) continue;
            auto [it,added]=cells_.emplace(std::pair{ix,iz},district);
            if(!added) it->second=std::min(it->second,district);
        }
}
std::size_t UtilityAreaMask::boundary_count() const {
    std::size_t n=0;
    for(const auto& [p,d]:cells_) for(auto delta:std::array<std::pair<int,int>,4>{{{-1,0},{1,0},{0,-1},{0,1}}}) {
        const auto it=cells_.find({p.first+delta.first,p.second+delta.second});
        if(it==cells_.end() || it->second!=d) ++n;
    }
    return n;
}
RoadRenderMesh UtilityAreaMask::mesh(const terrain::TerrainHeightfield& terrain) const {
    RoadRenderMesh result;
    terrain::TerrainHeightfield::RenderSampler sampler(terrain);
    result.vertices.reserve(cells_.size()*4);
    result.indices.reserve(cells_.size()*6);
    const auto quad=[&](std::array<std::array<double,2>,4> points, UtilityInfoColor color, double offset) {
        const auto base=static_cast<std::uint32_t>(result.vertices.size());
        for(auto p:points) {
            RoadRenderVertex v{};
            v.position[0]=static_cast<float>(p[0]); v.position[2]=static_cast<float>(p[1]);
            v.position[1]=static_cast<float>(sampler.sample(p[0],p[1])+offset);
            std::copy(color.begin(),color.end(),v.color); v.asset_material=data_overlay_material_marker;
            result.vertices.push_back(v);
        }
        for(auto i:{0U,1U,2U,0U,2U,3U}) result.indices.push_back(base+i);
    };
    for(const auto& [p,d]:cells_) {
        const double x=p.first*cell_size_, z=p.second*cell_size_;
        const std::array<std::array<double,2>,4> corners{{{x,z},{x+cell_size_,z},{x+cell_size_,z+cell_size_},{x,z+cell_size_}}};
        quad(corners,{.18F,.31F,.95F,.11F},.24);
        constexpr std::array<std::pair<int,int>,4> neighbors{{{0,-1},{1,0},{0,1},{-1,0}}};
        for(unsigned k=0;k<4;++k) {
            const auto it=cells_.find({p.first+neighbors[k].first,p.second+neighbors[k].second});
            if(it!=cells_.end() && it->second==d) continue;
            const auto a=corners[k], b=corners[(k+1)%4];
            const double nx=-(b[1]-a[1])/cell_size_*.22, nz=(b[0]-a[0])/cell_size_*.22;
            quad({{{a[0]+nx,a[1]+nz},{b[0]+nx,b[1]+nz},{b[0]-nx,b[1]-nz},{a[0]-nx,a[1]-nz}}},{.10F,.23F,.92F,.88F},.28);
        }
    }
    return result;
}
} // namespace metroplex::graphics
