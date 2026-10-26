#include "natural_terrain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <mutex>
#include <unordered_map>

namespace metroplex::terrain {
namespace {
constexpr int N=NaturalTerrain::grid_size;
constexpr double C=NaturalTerrain::cell_size, H=NaturalTerrain::region_size/2;
std::uint64_t mix(std::uint64_t x) noexcept { x+=0x9e3779b97f4a7c15ULL; x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL; x=(x^(x>>27))*0x94d049bb133111ebULL; return x^(x>>31); }
double unit(std::uint64_t x) noexcept { return double(mix(x)>>11)*0x1.0p-53; }
double smooth(double t) noexcept { return t*t*(3-2*t); }
double lerp(double a,double b,double t) noexcept { return a+(b-a)*t; }
}
double NaturalTerrain::noise(double x,double z,std::uint64_t salt) const noexcept {
    const double fx=std::floor(x), fz=std::floor(z);
    const auto ix=static_cast<std::int64_t>(fx), iz=static_cast<std::int64_t>(fz);
    const auto at=[&](std::int64_t a,std::int64_t b) { return 2*unit(seed_^salt^mix(static_cast<std::uint64_t>(a))^mix(static_cast<std::uint64_t>(b)+0xabc98388ULL))-1; };
    return lerp(lerp(at(ix,iz),at(ix+1,iz),smooth(x-fx)),lerp(at(ix,iz+1),at(ix+1,iz+1),smooth(x-fx)),smooth(z-fz));
}
double NaturalTerrain::base(double x,double z) const noexcept {
    const double u=x*std::cos(angle_)+z*std::sin(angle_);
    const double v=-x*std::sin(angle_)+z*std::cos(angle_);
    // One connected, wandering axial range with a connected subsidiary ridge.
    const double axis=2800*std::sin(v/10500+coast_phase_)+1800*noise(v/9000,0,23);
    const double ridge=std::exp(-std::pow((u-axis)/3000,2));
    const double arm=std::exp(-std::pow((u-axis-0.48*(v+3000))/2100,2))*std::exp(-std::pow((v+4000)/16000,2));
    const double modulation=0.66+0.34*noise(v/4600,1,57);
    const double mountain=1900*ridge*modulation+650*arm;
    // Compact foothills leave extensive natural alluvial lowlands. This is a
    // landscape-wide landform transition, independent of selected start sites.
    const double relief=mountain*smooth(std::clamp((mountain-120)/320,0.0,1.0));
    const double coast=13500+coast_shift_+2600*std::sin(v/7900+coast_phase_)+1700*noise(v/4300,2,91)-u;
    const double continental=std::clamp(coast/6500,-1.0,1.0);
    // The coast closes well inside the square allocation. Angular lobes and
    // broad coherent warps vary bays/headlands while keeping one mainland.
    const double theta=std::atan2(v,u);
    const double radial=std::hypot(u/(H*0.88),v/(H*0.80));
    const double outline=1+0.045*std::sin(3*theta+coast_phase_)+0.035*noise(x/7000,z/7000,991);
    const double edge=std::clamp((outline-radial)/0.24,0.0,1.0);
    return -120+(260+relief+18*noise(x/5200,z/5200,123)+5*noise(x/1800,z/1800,321))*smooth(edge)+180*continental*edge;
}
NaturalTerrain::NaturalTerrain(std::uint64_t seed):seed_(seed),nodes_(N*N),river_bins_((N-1)*(N-1)) {
    angle_=unit(seed^51)*6.283185307179586; coast_phase_=unit(seed^79)*6.283185307179586; coast_shift_=(unit(seed^101)-0.5)*9000;
    using Entry=std::pair<double,int>;
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
    std::vector<unsigned char> visited(N*N,0);
    std::vector<int> order; order.reserve(N*N);
    for(int z=0;z<N;++z) for(int x=0;x<N;++x) {
        int i=z*N+x; auto& n=nodes_[i]; n.ground=base(x*C-H,z*C-H); n.surface=std::max(0.0,n.ground);
        if(x==0||z==0||x==N-1||z==N-1||n.ground<=0) { visited[i]=1; queue.emplace(n.surface,i); }
    }
    // Priority flood sets an acyclic receiver graph. An epsilon gradient makes
    // every inland receiver strictly lower even across filled depressions.
    while(!queue.empty()) {
        int i=queue.top().second; queue.pop(); order.push_back(i);
        int x=i%N,z=i/N;
        for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
            int nx=x+dx,nz=z+dz;
            if((dx==0&&dz==0)||nx<0||nz<0||nx>=N||nz>=N) continue;
            int j=nz*N+nx; if(visited[j]) continue; visited[j]=1;
            nodes_[j].downstream=i;
            nodes_[j].surface=std::max(nodes_[j].ground,nodes_[i].surface+0.002);
            queue.emplace(nodes_[j].surface,j);
        }
    }
    // Approximate Euclidean distance to the actual ocean shoreline. Crossing
    // edges seed subcell distances; Dijkstra extends these through the region.
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> shore_queue;
    for(int i=0;i<N*N;++i) {
        nodes_[i].coast_distance=std::numeric_limits<double>::infinity();
        int x=i%N,z=i/N;
        for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
            int nx=x+dx,nz=z+dz;
            if((dx==0&&dz==0)||nx<0||nz<0||nx>=N||nz>=N) continue;
            const double a=nodes_[i].ground,b=nodes_[nz*N+nx].ground;
            if((a<=0)==(b<=0)) continue;
            double distance=C*std::hypot(double(dx),double(dz))*std::abs(a)/(std::abs(a)+std::abs(b));
            nodes_[i].coast_distance=std::min(nodes_[i].coast_distance,distance);
        }
        if(std::isfinite(nodes_[i].coast_distance)) shore_queue.emplace(nodes_[i].coast_distance,i);
    }
    while(!shore_queue.empty()) {
        auto [distance,i]=shore_queue.top(); shore_queue.pop();
        if(distance>nodes_[i].coast_distance) continue;
        int x=i%N,z=i/N;
        for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
            int nx=x+dx,nz=z+dz;
            if((dx==0&&dz==0)||nx<0||nz<0||nx>=N||nz>=N) continue;
            int j=nz*N+nx;double candidate=distance+C*std::hypot(double(dx),double(dz));
            if(candidate<nodes_[j].coast_distance) {nodes_[j].coast_distance=candidate;shore_queue.emplace(candidate,j);}
        }
    }
    for(auto it=order.rbegin();it!=order.rend();++it) { auto& n=nodes_[*it]; if(n.downstream>=0) nodes_[n.downstream].flow+=n.flow; }
    for(int i=0;i<N*N;++i) {
        const auto& a=nodes_[i]; if(a.downstream<0||a.flow<42||a.ground<=0) continue;
        int j=a.downstream; const auto& b=nodes_[j];
        NaturalTerrainRiver r{(i%N)*C-H,(i/N)*C-H,(j%N)*C-H,(j/N)*C-H,a.surface,b.surface,std::clamp(9+2.5*std::sqrt(a.flow),20.0,155.0)};
        int ri=static_cast<int>(rivers_.size()); rivers_.push_back(r);
        // The bank transition extends 2.5 widths from the centerline.
        double pad=r.width*2.5+C;
        int x0=std::clamp(int((std::min(r.x0,r.x1)-pad+H)/C),0,N-2),x1=std::clamp(int((std::max(r.x0,r.x1)+pad+H)/C),0,N-2);
        int z0=std::clamp(int((std::min(r.z0,r.z1)-pad+H)/C),0,N-2),z1=std::clamp(int((std::max(r.z0,r.z1)+pad+H)/C),0,N-2);
        for(int z=z0;z<=z1;++z) for(int x=x0;x<=x1;++x) river_bins_[z*(N-1)+x].push_back(ri);
    }
    // Search whole naturally formed landscape for a dry, gentle 512m neighborhood.
    double best=std::numeric_limits<double>::infinity();
    for(int z=12;z<N-12;z+=2) for(int x=12;x<N-12;x+=2) {
        double px=x*C-H,pz=z*C-H; auto s=sample_region(px,pz);
        if(s.is_water||s.height<15||s.height>500) continue;
        double lo=s.height,hi=s.height; bool dry=true;
        for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {auto t=sample_region(px+dx*C,pz+dz*C);lo=std::min(lo,t.height);hi=std::max(hi,t.height);dry=dry&&!t.is_water;}
        if(!dry) continue;
        double slope=(hi-lo)/(2*C); double score=slope*10000+s.height*0.015+std::hypot(px,pz)*0.0002;
        if(score<best) {best=score;stats_.start_offset_x=px;stats_.start_offset_z=pz;stats_.start_slope=slope;stats_.start_height=s.height;stats_.start_valid=true;}
    }
    stats_.data_bytes=nodes_.capacity()*sizeof(Node)+rivers_.capacity()*sizeof(NaturalTerrainRiver)+river_bins_.capacity()*sizeof(std::vector<int>);
    for(const auto& bin:river_bins_) stats_.data_bytes+=bin.capacity()*sizeof(int);
    stats_.drainage_nodes=static_cast<std::uint32_t>(nodes_.size());stats_.river_segments=static_cast<std::uint32_t>(rivers_.size());
}
NaturalTerrainSample NaturalTerrain::sample_region(double x,double z) const noexcept {
    NaturalTerrainSample out;
    if(!std::isfinite(x)||!std::isfinite(z)) {out.height=-120;out.river_bank_distance=-C;out.is_water=true;out.water_kind=TerrainWaterKind::Ocean;out.land_cover=TerrainLandCover::Water;return out;}
    if(std::abs(x)>=H||std::abs(z)>=H) {out.height=-120;out.river_bank_distance=-C;out.is_water=true;out.wetness=1;out.water_kind=TerrainWaterKind::Ocean;out.land_cover=TerrainLandCover::Water;return out;}
    const double gx=(x+H)/C,gz=(z+H)/C; int ix=std::clamp(int(gx),0,N-2),iz=std::clamp(int(gz),0,N-2); double tx=gx-ix,tz=gz-iz;
    auto field=[&](bool surface) {auto value=[&](int a,int b){const auto& n=nodes_[b*N+a];return surface?n.surface:n.ground;};return lerp(lerp(value(ix,iz),value(ix+1,iz),tx),lerp(value(ix,iz+1),value(ix+1,iz+1),tx),tz);};
    // Catmull-Rom reconstructs a continuous derivative across grid boundaries.
    // Keep the drainage surface linear: river graph endpoints must stay ordered.
    auto cubic=[](double a,double b,double c,double d,double t) {return b+0.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)));};
    double rows[4];
    for(int j=-1;j<=2;++j) {
        double values[4];
        for(int k=-1;k<=2;++k) values[k+1]=nodes_[std::clamp(iz+j,0,N-1)*N+std::clamp(ix+k,0,N-1)].ground;
        rows[j+1]=cubic(values[0],values[1],values[2],values[3],tx);
    }
    double ground=cubic(rows[0],rows[1],rows[2],rows[3],tz),filled=field(true);
    auto coast_at=[&](int a,int b) {return nodes_[b*N+a].coast_distance;};
    out.river_bank_distance=lerp(lerp(coast_at(ix,iz),coast_at(ix+1,iz),tx),lerp(coast_at(ix,iz+1),coast_at(ix+1,iz+1),tx),tz);
    auto depth_at=[&](int a,int b) {const auto& n=nodes_[b*N+a];return std::max(0.0,n.surface-std::max(0.0,n.ground));};
    double lake_depth=lerp(lerp(depth_at(ix,iz),depth_at(ix+1,iz),tx),lerp(depth_at(ix,iz+1),depth_at(ix+1,iz+1),tx),tz);
    double detail=(3.5*noise(x/330,z/330,701)+1.2*noise(x/105,z/105,702))*std::clamp((H-std::max(std::abs(x),std::abs(z)))/1200,0.0,1.0);
    out.height=ground+detail; out.water_surface_height=0;
    if(lake_depth>0.5&&ground>0) {out.water_kind=TerrainWaterKind::Lake;out.water_surface_height=filled;out.wetness=1;}
    double best=std::numeric_limits<double>::infinity(); const NaturalTerrainRiver* river=nullptr; double rt=0;
    const double uncarved=out.height; double carved=uncarved;
    for(int id:river_bins_[iz*(N-1)+ix]) {
        const auto& r=rivers_[id]; double dx=r.x1-r.x0,dz=r.z1-r.z0; double t=std::clamp(((x-r.x0)*dx+(z-r.z0)*dz)/(dx*dx+dz*dz),0.0,1.0);
        double d=std::hypot(x-lerp(r.x0,r.x1,t),z-lerp(r.z0,r.z1,t))/r.width;
        if(d<2.5) {
            double weight=1-smooth(std::clamp((d-0.55)/1.95,0.0,1.0));
            double bed=lerp(r.surface0,r.surface1,t)-(1.5+r.width*0.035)+d*d*2;
            carved=std::min(carved,lerp(uncarved,std::min(uncarved,bed),weight));
        }
        if(d<best) {best=d;river=&r;rt=t;}
    }
    out.height=carved;
    if(river) out.river_bank_distance=std::min(out.river_bank_distance,(best-0.8)*river->width);
    if(river&&best<2.5) {
        double surface=lerp(river->surface0,river->surface1,rt);
        double weight=1-smooth(std::clamp((best-0.55)/1.95,0.0,1.0));

        out.river_strength=weight;out.wetness=std::max(out.wetness,weight);
        if(best<0.8&&out.height<surface) {out.water_surface_height=surface;out.water_kind=TerrainWaterKind::River;}
    }
    out.is_water=out.height<out.water_surface_height;
    if(out.is_water) {
        out.wetness=1;out.land_cover=TerrainLandCover::Water;
        if(out.water_surface_height==0) out.water_kind=TerrainWaterKind::Ocean;
        out.landform=out.water_kind==TerrainWaterKind::Lake?TerrainLandform::Lake:TerrainLandform::River;
        out.river_bank_distance=-std::max(std::abs(out.river_bank_distance),0.01);
    } else {
        // Dry ground still carries a water datum, never its own elevation:
        // vegetation and shoreline consumers compare ground against this level.
        out.water_surface_height=std::min(out.height,out.water_surface_height);out.water_kind=TerrainWaterKind::None;
        out.landform=out.height>900?TerrainLandform::Mountain:(out.height>420?TerrainLandform::Foothill:(out.river_strength>0.1?TerrainLandform::Floodplain:TerrainLandform::Terrace));
        out.land_cover=out.height>1350?TerrainLandCover::Rock:(out.river_strength>0.1?TerrainLandCover::RiparianForest:(out.height>400?TerrainLandCover::Forest:TerrainLandCover::Grassland));
        out.river_bank_distance=std::max(0.01,out.river_bank_distance);
    }
    return out;
}
NaturalTerrainSample NaturalTerrain::sample(double x,double z) const noexcept {return sample_region(x+stats_.start_offset_x,z+stats_.start_offset_z);}
std::shared_ptr<const NaturalTerrain> shared_natural_terrain(std::uint64_t seed) {
    static std::mutex mutex;
    static std::unordered_map<std::uint64_t,std::weak_ptr<const NaturalTerrain>> cache;
    std::lock_guard<std::mutex> lock(mutex);
    if(auto found=cache.find(seed);found!=cache.end()) {
        if(auto shared=found->second.lock()) return shared;
    }
    // Remove expired keys as well as releasing the large recipe data.
    for(auto it=cache.begin();it!=cache.end();) {
        if(it->second.expired()) it=cache.erase(it);else ++it;
    }
    auto result=std::make_shared<const NaturalTerrain>(seed);
    cache.emplace(seed,result);
    return result;
}

}
