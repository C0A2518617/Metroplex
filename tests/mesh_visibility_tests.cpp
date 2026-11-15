#include "engine/graphics/terrain_small_noise_prefix.h"
#include "engine/graphics/virtual_material_seam_graph.h"
#include "engine/graphics/virtual_material_union.h"
#include "engine/graphics/virtual_material_coverage.h"
#include "engine/graphics/virtual_material_local_dry.h"
#include "engine/graphics/virtual_material_ranges.h"
#include "engine/graphics/virtual_material_cache.h"
#include "engine/graphics/virtual_material_atlas.h"
#include "engine/graphics/virtual_material_projection.h"
#include "engine/graphics/gpu_work_reduction.h"
#include "engine/graphics/empty_pass_policy.h"
#include "engine/graphics/terrain_material_cache.h"
#include "shaders/terrain_material_cache_layout.h"
#include "engine/graphics/contiguous_mesh_visibility.h"
#include "engine/graphics/continuous_water_visibility.h"
#include "engine/graphics/mesh_visibility.h"
#include "engine/graphics/spatial_visibility_index.h"
#include "engine/graphics/transparent_ranges.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/photo_effects.h"
#include "engine/graphics/sun_shadow.h"
#include "shaders/shadow_filter.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include <limits>
#include <bit>
#include <algorithm>
#include <iostream>
#include <random>

static_assert(metroplex::graphics::glass_far_unsorted_mode(L"") == metroplex::graphics::GlassFarUnsortedMode::automatic);
static_assert(metroplex::graphics::glass_far_unsorted_mode(L"0") == metroplex::graphics::GlassFarUnsortedMode::disabled);
static_assert(metroplex::graphics::glass_far_unsorted_mode(L"1") == metroplex::graphics::GlassFarUnsortedMode::forced);
static_assert(metroplex::graphics::glass_far_unsorted_mode(L"yes") == metroplex::graphics::GlassFarUnsortedMode::disabled);
static_assert(metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::automatic,false,false,false));
static_assert(!metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::automatic,true,false,false));
static_assert(!metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::automatic,false,true,false));
static_assert(!metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::automatic,false,false,true));
static_assert(metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::forced,true,true,true));
static_assert(!metroplex::graphics::glass_far_unsorted_enabled(metroplex::graphics::GlassFarUnsortedMode::disabled,false,false,false));
static_assert(metroplex::graphics::max_distant_glass_allowed(true,metroplex::graphics::GlassFarUnsortedMode::automatic,false,false,true));
static_assert(!metroplex::graphics::max_distant_glass_allowed(true,metroplex::graphics::GlassFarUnsortedMode::automatic,true,false,true));
static_assert(!metroplex::graphics::max_distant_glass_allowed(true,metroplex::graphics::GlassFarUnsortedMode::automatic,false,true,true));
static_assert(!metroplex::graphics::max_distant_glass_allowed(true,metroplex::graphics::GlassFarUnsortedMode::automatic,false,false,false));
static_assert(!metroplex::graphics::max_distant_glass_allowed(false,metroplex::graphics::GlassFarUnsortedMode::automatic,false,false,true));
static_assert(!metroplex::graphics::max_distant_glass_allowed(true,metroplex::graphics::GlassFarUnsortedMode::disabled,false,false,true));

namespace metroplex::graphics::virtual_material_cache {
inline int reference_choose_level(const TerrainRange& r,std::span<const float,20> c,unsigned width,unsigned height,unsigned* rejection=nullptr) {
    if(rejection)*rejection=0;
    const auto reject=[&](unsigned reason){if(rejection)*rejection=reason;return -1;};
    if(!r.material_safe || r.may_water || !width || !height || r.min_y<=-65535 || r.max_y>=65535)return reject(1);
    double minw=1e300,maxw=0,maxx=0,maxy=0;
    for(double x:{r.bounds.min_x,r.bounds.max_x})for(double z:{r.bounds.min_z,r.bounds.max_z})for(double y:{r.min_y,r.max_y}) {
        const std::array<double,4> p{x-c[16],y,z-c[17],1};
        double cx=0,cy=0,w=0;for(unsigned j=0;j<4;++j){cx+=c[j]*p[j];cy+=c[4+j]*p[j];w+=c[12+j]*p[j];}
        if(!std::isfinite(w)||!std::isfinite(cx)||!std::isfinite(cy)||w<=.001)return reject(2);
        minw=std::min(minw,w);maxw=std::max(maxw,w);maxx=std::max(maxx,std::abs(cx));maxy=std::max(maxy,std::abs(cy));
    }
    const auto bound=[&](unsigned row,unsigned axis,double slope,double clip,unsigned pixels) {
        return ((std::abs(c[row+axis])+std::abs(c[row+1])*slope)*maxw+
            clip*(std::abs(c[12+axis])+std::abs(c[13])*slope))/(minw*minw)*(pixels*.5);
    };
    const double ax=bound(0,0,r.max_abs_slope_x,maxx,width),az=bound(0,2,r.max_abs_slope_z,maxx,width),
        bx=bound(4,0,r.max_abs_slope_x,maxy,height),bz=bound(4,2,r.max_abs_slope_z,maxy,height);
    const double norm=std::sqrt(ax*ax+az*az+bx*bx+bz*bz);
    if(!std::isfinite(norm)||norm<=0)return reject(3);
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
    const double base=determinant(0,0,0),da=determinant(1,0,0)-base,
        db=determinant(0,1,0)-base,dd=determinant(0,0,1)-base;
    double lower=base,upper=base;
    const auto add=[&](double coefficient,double lo,double hi){lower+=std::min(coefficient*lo,coefficient*hi);upper+=std::max(coefficient*lo,coefficient*hi);};
    add(da,r.slope_x_min,r.slope_x_max);add(db,r.slope_z_min,r.slope_z_max);add(dd,r.plane_d_min,r.plane_d_max);
    if(!std::isfinite(lower)||!std::isfinite(upper)|| (lower<=0 && upper>=0))return reject(4);
    const double det_lower=std::min(std::abs(lower),std::abs(upper))*double(width)*height*.25/(maxw*maxw*maxw);
    if(!(det_lower>1e-12))return reject(4);
    const double major_world_upper=norm/det_lower;
    const double minor_world_upper=1./std::sqrt(det_lower);
    const double slope_x_squared=r.max_abs_slope_x*r.max_abs_slope_x;
    const double slope_z_squared=r.max_abs_slope_z*r.max_abs_slope_z;
    const double native_stretch=std::sqrt(1.+slope_x_squared+slope_z_squared);
    if(!std::isfinite(native_stretch) || major_world_upper*native_stretch>.18)return reject(6);
    const double bake_stretch=std::sqrt(1.+std::max(slope_x_squared,slope_z_squared));
    // Anisotropy 8 limits the filter LOD by max(minor,major/8).
    // Three texels (rather than mip2's four) reserve filtering margin:
    // major support <=24 base texels, inside the 32-texel gutter.
    // Hardware filtering is approximate; this remains a visual-validation gate.
    const double filter_world_upper=std::max(minor_world_upper,major_world_upper/8.);
    const double permitted=1.25/norm;
    for(int level=2;level>=0;--level) {
        const double texel=double(16U<<level)/256.;
        if(texel<=permitted && filter_world_upper<=texel*3. && texel*bake_stretch<=.18)return level;
    }
    return reject((16./256.)>permitted ? 5U : 6U);
}
}

int main() {
    {
        // A spatial query must never hide a visible building, including tall
        // bounds crossing cell boundaries and shadow frusta without depth clip.
        using namespace metroplex::graphics;
        std::mt19937 random{78123};
        std::uniform_real_distribution<float> position(-10000.F,10000.F), size(1.F,600.F);
        std::vector<MeshVisibilityRange> tiles(4096);
        for (auto& tile : tiles) {
            tile.minimum = {position(random),0.F,position(random)};
            tile.maximum = {tile.minimum[0]+size(random),size(random),tile.minimum[2]+size(random)};
        }
        SpatialVisibilityIndex index;
        std::vector<std::size_t> actual, expected;
        for (unsigned publication=0;publication<3;++publication) {
            if (publication) {
                // Model a moved/removed tile followed by a different city load.
                tiles.resize(tiles.size()/2);
                for (auto& tile : tiles) { tile.minimum[0]+=3000.F;tile.maximum[0]+=3000.F; }
            }
            index.reset(tiles);
            for (unsigned view=0;view<80;++view) for (bool depth : {false,true}) {
                std::array<float,20> camera{};
                const auto angle = position(random)*.001F;
                const float scale = 1.F/(size(random)+25.F);
                camera[0]=std::cos(angle)*scale;camera[2]=std::sin(angle)*scale;
                camera[4]=std::sin(angle)*scale*.5F;camera[5]=scale;
                camera[6]=-std::cos(angle)*scale*.5F;
                camera[9]=.00001F;camera[10]=.0001F;camera[11]=.5F;
                camera[15]=1.F;
                if(view%2) {camera[12]=camera[2]*.5F;camera[14]=-camera[0]*.5F;}
                camera[16]=position(random);camera[17]=position(random);
                const MeshVisibilityFrustum frustum(camera,depth);
                expected.clear();
                for (std::size_t i=0;i<tiles.size();++i) if(frustum.visible(tiles[i])) expected.push_back(i);
                index.query(frustum,actual);
                if(actual!=expected) {std::cerr<<"Spatial tile query lost visibility or draw order\n";return 1;}
            }
        }
        index.reset({});
        std::array<float,20> camera{};camera[15]=1.F;
        index.query(MeshVisibilityFrustum(camera),actual);
        if(!actual.empty()) {std::cerr<<"Spatial tile query retained a cleared city\n";return 1;}
    }
    {
        // CPU reference of the compact shader's Y-up full-sphere oct encoding.
        // This bounds individual UNORM8 texel error, not filtered GPU/image error.
        using OctVector=std::array<double,3>;
        const auto unit=[](OctVector v) {
            const double length=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
            for(auto& component:v)component/=length;
            return v;
        };
        const auto sign=[](double v){return v>=0.?1.:-1.;};
        const auto encode=[&](OctVector v) {
            const double length=std::abs(v[0])+std::abs(v[1])+std::abs(v[2]);
            double x=v[0]/length,z=v[2]/length;
            if(v[1]<0.) {const double original_x=x;x=(1.-std::abs(z))*sign(x);z=(1.-std::abs(original_x))*sign(z);}
            return std::array<double,2>{x*.5+.5,z*.5+.5};
        };
        const auto decode=[&](std::array<double,2> uv) {
            const double x=uv[0]*2.-1.,z=uv[1]*2.-1.;
            OctVector v{x,1.-std::abs(x)-std::abs(z),z};
            if(v[1]<0.) {v[0]=(1.-std::abs(z))*sign(x);v[2]=(1.-std::abs(x))*sign(z);}
            return unit(v);
        };
        if(decode({.5,.5})!=OctVector{0.,1.,0.})return 285;
        const std::array<OctVector,6> axes{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
        for(const auto& axis:axes) {
            const auto restored=decode(encode(axis));
            for(unsigned component=0;component<3;++component)
                if(std::abs(restored[component]-axis[component])>1.e-12)return 285;
        }
        constexpr double pi=3.14159265358979323846;
        for(unsigned latitude=0;latitude<128;++latitude)for(unsigned longitude=0;longitude<128;++longitude) {
            const double y=-1.+2.*(double(latitude)+.5)/128.;
            const double angle=2.*pi*(double(longitude)+.5)/128.;
            const double radial=std::sqrt(1.-y*y);
            const OctVector original{radial*std::cos(angle),y,radial*std::sin(angle)};
            auto uv=encode(original);
            for(auto& component:uv)component=std::round(component*255.)/255.;
            const auto restored=decode(uv);
            double cosine=0.;for(unsigned component=0;component<3;++component)cosine+=original[component]*restored[component];
            if(!std::isfinite(cosine) || std::acos(std::clamp(cosine,-1.,1.))*180./pi>1.0)return 285;
        }
        // Mip normals are averaged as decoded vectors, not folded coordinates.
        const auto a=unit(OctVector{.15,-1,.1}),b=unit(OctVector{-.15,-1,-.1});
        const auto da=decode(encode(a)),db=decode(encode(b));
        const auto averaged=unit(OctVector{da[0]+db[0],da[1]+db[1],da[2]+db[2]});
        if(decode(encode(averaged))[1]>-.999999)return 285;
        for(unsigned i=0;i<=1024;++i) {
            const double value=double(i)/1024.;
            if(std::abs(std::round(value*255.)/255.-value)>1./510.+1.e-12)return 285;
        }
    }

    using namespace metroplex::graphics;
    {
        using namespace virtual_material_atlas;
        const std::array<TileRequest,3> requests{{{{0,0,0},3.},{{1,0,0},2.},{{2,0,0},1.}}};
        for(unsigned budget:{1U,2U}) {
            Atlas atlas;unsigned completed=0;
            for(unsigned frame_index=0;frame_index<3;++frame_index) {
                const auto fills=atlas.plan(requests,budget);
                if(fills.size()>budget)return 261;
                for(const auto slot:fills) {
                    if(atlas.slots[slot].ready)return 262;
                    atlas.publish(slot,{1});++completed;
                }
                unsigned ready=0;
                for(const auto& slot:atlas.slots)if(slot.ready)++ready;
                if(ready!=completed)return 263;
                for(const auto& request:requests) {
                    const auto slot=atlas.find(request.tile);
                    if(!slot)return 264;
                    // Assignment alone never makes an unfinished tile visible.
                    if(!atlas.slots[*slot].ready && atlas.ready_level(
                        {request.tile.x*16.+1.,1.,request.tile.x*16.+2.,2.},0))return 265;
                }
            }
            if(completed!=3 || !atlas.plan(requests,budget).empty())return 266;
        }
    }
    {
        using namespace virtual_material_atlas;
        Atlas atlas;
        if(atlas.base_metres()!=16. || atlas.metres(2)!=64. || atlas.filter_radius(0)!=2.)return 256;
        if(select_base(30.,16.)!=4. || select_base(145.,16.)!=16. || select_base(1800.,16.)!=128. ||
            select_base(150.,16.)!=16. || select_base(217.5,16.)!=16. || select_base(217.5,32.)!=32. ||
            select_base(std::numeric_limits<double>::quiet_NaN(),16.)!=16.)return 257;
        const std::array<TileRequest,1> request{{{{0,0,0},1}}};
        auto fills=atlas.plan(request);if(fills.size()!=1)return 258;
        atlas.publish(fills[0],{7});if(!atlas.ready_level({1,1,2,2},0))return 259;
        if(atlas.set_base(3.) || atlas.set_base(16.) || !atlas.set_base(4.) || atlas.find({0,0,0}) ||
            atlas.metres(2)!=16. || atlas.filter_radius(0)!=.5 || atlas.ready_level({1,1,2,2},0))return 260;
        if(Atlas::coordinate(8.,0,4.)!=2 || Atlas::coordinate(8.,0,3.))return 261;
        for(const double base : {4.,128.}) {
            Atlas translated; translated.set_base(base);
            const double cx=100.25*base,cz=-100.25*base;
            const auto inside=[&](int dx,int dz) {
                const double x=(100+dx+.25)*base,z=(-101+dz+.25)*base;
                return translated.in_metadata_window({x,z,x,z},0,cx,cz);
            };
            if(!inside(-32,-32) || !inside(31,31) || inside(-33,0) || inside(32,0) ||
                inside(0,-33) || inside(0,32))return 267;
        }
        fills=atlas.plan(request);atlas.publish(fills[0],{8});
        if(!atlas.ready_level({1,1,2,2},0) || atlas.metadata(0,0,0)[32*64+32]!=fills[0]+1U)return 262;
    }
    {
        TerrainSmallNoisePrefixPolicy policy;
        static_assert(policy.allocation_bytes==16ULL*1024ULL*1024ULL);
        if(!policy.needs_fill(0,0,10))return 243;
        policy.begin_fill(-.01,-128.01,10);
        if(policy.ready || !policy.filling || policy.origin[0]!=-640.F || policy.origin[1]!=-768.F)return 244;
        for(unsigned i=0;i<8;++i) {
            if(policy.needs_fill(10000,10000,10) || policy.fill_end()!=(i+1)*128U)return 245;
            policy.complete_rows(policy.fill_end());
            if(policy.ready!=(i==7))return 246;
        }
        if(!policy.needs_fill(10000,10000,10) || policy.filling || !policy.ready)return 247;
        policy.begin_fill(10000,10000,10);
        policy.complete_rows(policy.fill_end());
        if(!policy.needs_fill(10000,10000,11) || policy.needs_fill(std::numeric_limits<double>::quiet_NaN(),0,11))return 248;
        policy.begin_fill(10000,10000,11);
        if(policy.seed!=11 || policy.next_row!=0 || policy.ready)return 249;
        const auto expected=policy.fill_end();policy.complete_rows(expected-1);
        if(policy.next_row!=0)return 250;
    }
    {
        using namespace virtual_material_cache;
        SeamGraphCache graph;
        auto first=std::make_shared<Coverage>();first->valid=true;first->bounds={0,0,1,1};
        auto second=std::make_shared<Coverage>();second->valid=true;second->bounds={1,0,2,1};
        std::vector<SeamGraphOwner> owners{{first,first->bounds,0},{second,second->bounds,0}};
        if(!graph.update(owners) || graph.update(owners) || graph.neighbours().size()!=2)return 236;
        std::swap(owners[0],owners[1]);
        if(!graph.update(owners) || graph.update(owners))return 237;
        owners[0].bounds.max_x+=1;
        if(!graph.update(owners) || graph.update(owners))return 238;
        ++owners[0].priority;
        if(!graph.update(owners) || graph.update(owners))return 239;
        auto replacement=std::make_shared<Coverage>(*second);
        owners[0].coverage=replacement;
        if(!graph.update(owners) || graph.update(owners))return 240;
        std::weak_ptr<const Coverage> retained=first;
        first.reset();owners.clear();
        if(retained.expired())return 241;
        graph.clear();
        if(!retained.expired() || !graph.neighbours().empty() || !graph.update(owners))return 242;
    }
    {
        using namespace virtual_material_cache;
        std::mt19937 rng(0x23a51U);
        std::uniform_real_distribution<double> offset(-1000.,1000.), size(.01,30.), slope(-.5,.5);
        for(unsigned i=0;i<4000;++i) {
            RoadCamera cam;cam.projection=i%2?CameraProjection::Perspective:CameraProjection::Orthographic;
            cam.center_x=offset(rng);cam.center_y=offset(rng);cam.world_height=30.+size(rng)*10;
            cam.distance=80.+size(rng)*8;cam.pitch=.3+size(rng)*.035;cam.yaw=offset(rng)*.003;
            auto camera=camera_root_constants(cam,16.0/9.0);
            TerrainRange r;r.bounds={cam.center_x+offset(rng),cam.center_y+offset(rng),0,0};
            r.bounds.max_x=r.bounds.min_x+size(rng);r.bounds.max_z=r.bounds.min_z+size(rng);
            r.min_y=offset(rng)*.1;r.max_y=r.min_y+size(rng);
            const double sx=slope(rng),sz=slope(rng);
            r.slope_x_min=r.slope_x_max=sx;r.slope_z_min=r.slope_z_max=sz;
            r.max_abs_slope_x=std::abs(sx);r.max_abs_slope_z=std::abs(sz);
            r.plane_d_min=r.plane_d_max=r.min_y-sx*r.bounds.min_x-sz*r.bounds.min_z;
            if(i%31==0)r.may_water=true;
            if(i%37==0)r.material_safe=false;
            if(i%41==0)camera[15]=std::numeric_limits<float>::quiet_NaN();
            if(i%43==0)camera[0]=std::numeric_limits<float>::infinity();
            if(i%47==0) {camera[12]=camera[13]=camera[14]=0.F;camera[15]=0.F;}
            const unsigned width=i%53==0?0U:1920U,height=i%59==0?0U:1080U;
            unsigned expected_reason=999,actual_reason=999;
            const int expected=reference_choose_level(r,camera,width,height,&expected_reason);
            const int actual=choose_level(r,camera,width,height,&actual_reason);
            if(expected!=actual || expected_reason!=actual_reason)return 235;
        }
    }
    {
        using namespace virtual_material_cache;
        std::array<Coverage,4> pages{};
        for(unsigned i=0;i<4;++i) {
            pages[i].valid=true;
            const double x=double(i%2),z=double(i/2);
            pages[i].bounds={x,z,x+1,z+1};
        }
        std::array<const Coverage*,4> views{&pages[0],&pages[1],&pages[2],&pages[3]};
        std::array<std::array<int,4>,4> graph{{
            {{-1,1,-1,2}},{{0,-1,-1,3}},{{-1,3,0,-1}},{{2,-1,1,-1}}}};
        if(!union_supports(views,graph,0,{.2,.2,.8,.8},0).valid)return 228;
        const auto joined=union_supports(views,graph,0,{.8,.2,1.2,.8},0);
        if(!joined.valid || joined.count!=2 || !joined.contains(1))return 229;
        const auto corner=union_supports(views,graph,0,{.8,.8,1.2,1.2},0);
        if(!corner.valid || corner.count!=4)return 230;
        auto missing=graph;missing[1][3]=-1;
        if(union_supports(views,missing,0,{.8,.8,1.2,1.2},0).valid)return 231;
        if(union_supports(views,graph,0,{.8,.2,2.1,.8},0).valid ||
            union_supports(views,graph,0,{.8,.2,1.2,.8},std::numeric_limits<double>::quiet_NaN()).valid)return 232;
        pages[1].bounds.min_x=.9;
        if(union_supports(views,graph,0,{.8,.2,1.2,.8},0).valid)return 233;
        std::array<Coverage,65> chain{};
        std::array<const Coverage*,65> chain_views{};
        std::array<std::array<int,4>,65> chain_graph{};
        for(int i=0;i<65;++i) {
            chain[i].valid=true;chain[i].bounds={double(i),0,double(i+1),1};chain_views[i]=&chain[i];
            chain_graph[i]={i?i-1:-1,i<64?i+1:-1,-1,-1};
        }
        if(union_supports(chain_views,chain_graph,0,{.5,.2,64.5,.8},0).valid)return 234;
    }
    {
        // Power-of-two bucket selection is used by the Windows standard
        // library. A large aligned flat grid must not collapse to one bucket.
        // Check distribution, not elapsed time, so this regression is stable.
        using namespace virtual_material_cache::coverage_detail;
        std::vector<unsigned> buckets(65536U);
        const auto bits=[](float value) { return std::bit_cast<std::uint32_t>(value); };
        for(unsigned z=0;z<128U;++z)for(unsigned x=0;x<128U;++x) {
            const EdgeKey edge{{bits(float(x*32U)),0U,bits(float(z*32U))},
                {bits(float((x+1U)*32U)),0U,bits(float((z+1U)*32U))}};
            ++buckets[EdgeHash{}(edge)&65535U];
        }
        if(*std::max_element(buckets.begin(),buckets.end())>16U ||
            std::count_if(buckets.begin(),buckets.end(),[](unsigned n){return n!=0U;})<8192U)
            return 228;
    }
    {
        using namespace virtual_material_cache;
        std::vector<TerrainRenderVertex> a(4),b(4);
        const std::array<std::array<float,2>,4> xy{{{0,0},{0,1},{1,0},{1,1}}};
        for(unsigned i=0;i<4;++i) {
            a[i].position[0]=xy[i][0];a[i].position[2]=xy[i][1];
            b[i]=a[i];b[i].position[0]+=1;
        }
        const std::vector<std::uint32_t> indices{0,1,2,2,1,3};
        std::vector<std::uint8_t> visual(4,0U);
        auto ca=build_coverage(a,indices,6),cb=build_coverage(b,indices,6);
        if(!populate_seams(ca,a,indices,6,visual) || !populate_seams(cb,b,indices,6,visual) ||
            !seams_match(ca,1,cb,0) || seams_match(ca,0,cb,1))return 224;
        b[0].normal[0]=.1F;cb=build_coverage(b,indices,6);
        if(!populate_seams(cb,b,indices,6,visual) || seams_match(ca,1,cb,0))return 225;
        b[0].normal[0]=0.F;visual[0]=8U;cb=build_coverage(b,indices,6);
        if(!populate_seams(cb,b,indices,6,visual) || seams_match(ca,1,cb,0))return 226;
        if(populate_seams(cb,b,indices,6,{}))return 227;
    }
    {
        using namespace virtual_material_cache;
        std::vector<TerrainRenderVertex> v(4);
        v[0].position[0]=0;v[0].position[2]=0;v[1].position[0]=10;v[1].position[2]=0;
        v[2].position[0]=0;v[2].position[2]=10;v[3].position[0]=10;v[3].position[2]=10;
        std::vector<std::uint32_t> indices{0,2,1,1,2,3};
        const auto coverage=build_coverage(v,indices,6);
        if(!coverage.valid || coverage.boundary.size()!=4 ||
           !coverage_supports(coverage,{4,4,6,6},1) ||
           coverage_supports(coverage,{.5,4,1,6},1) ||
           coverage_supports(coverage,{20,20,21,21},1))return 174;
        auto skirt_vertices=v;skirt_vertices.resize(6);
        skirt_vertices[4]=v[0];skirt_vertices[4].position[1]=-10;
        skirt_vertices[5]=v[1];skirt_vertices[5].position[1]=-10;
        auto skirt_indices=indices;skirt_indices.insert(skirt_indices.end(),{0,1,4,1,5,4});
        const auto with_core_proof=build_ranges(skirt_vertices,skirt_indices,{},12,6);
        const auto whole_mesh_proof=build_ranges(skirt_vertices,skirt_indices,{},12);
        if(!with_core_proof.valid || !with_core_proof.coverage || !with_core_proof.coverage->valid ||
            whole_mesh_proof.coverage->valid || with_core_proof.ranges.back().first+
                with_core_proof.ranges.back().count!=skirt_indices.size())return 220;
        auto fan=v;fan.resize(5);fan[4].position[0]=5;fan[4].position[2]=5;
        const std::vector<std::uint32_t> fan_indices{4,0,2,4,2,3,4,3,1,4,1,0};
        if(!build_coverage(fan,fan_indices,12).valid)return 179;
        fan[4].position[0]=std::numeric_limits<float>::quiet_NaN();
        if(build_coverage(fan,fan_indices,12).valid)return 180;
        // Left coarse rectangle meets two finer rectangles at a T junction.
        std::vector<TerrainRenderVertex> junction(8);
        const std::array<std::array<float,3>,8> xyz{{
            {0,0,0},{2,0,0},{0,2,2},{2,2,2},
            {2,1,1},{4,0,0},{4,1,1},{4,2,2}}};
        for(std::size_t i=0;i<xyz.size();++i)
            for(unsigned j=0;j<3;++j)junction[i].position[j]=xyz[i][j];
        const std::vector<std::uint32_t> joined{0,2,1,1,2,3,1,4,5,5,4,6,4,3,6,6,3,7};
        if(!build_coverage(junction,joined,18).valid)return 221;
        junction[4].position[1]=1.01F;
        if(build_coverage(junction,joined,18).valid)return 222;
        auto overlap=joined;overlap.insert(overlap.end(),joined.begin(),joined.begin()+6);
        junction[4].position[1]=1.F;
        if(build_coverage(junction,overlap,24).valid)return 223;
        indices.insert(indices.end(),{0,2,1});
        if(build_coverage(v,indices,9).valid)return 175;
        indices={0,2,1,1,3,2};
        if(build_coverage(v,indices,6).valid)return 176;
        indices={0,2,4};if(build_coverage(v,indices,3).valid)return 177;
        v[0].position[0]=std::numeric_limits<float>::quiet_NaN();indices={0,2,1};
        if(build_coverage(v,indices,3).valid)return 178;
    }
    // Fixed 32-triangle ranges preserve all indices and ordering. Coverage
    // certificates remain independent of how the draw intervals are grouped.
    for(unsigned cells:{16U,32U,64U}) {
        using namespace virtual_material_cache;
        std::vector<TerrainRenderVertex> vertices((cells+1U)*(cells+1U));
        for(unsigned z=0;z<=cells;++z)for(unsigned x=0;x<=cells;++x) {
            auto& v=vertices[z*(cells+1U)+x];v.position[0]=float(x);v.position[2]=float(z);v.water_depth=-2;
        }
        std::vector<std::uint32_t> indices;
        for(unsigned z=0;z<cells;++z)for(unsigned x=0;x<cells;++x) {
            const auto a=z*(cells+1U)+x,b=a+1U,c=a+cells+1U,d=c+1U;
            indices.insert(indices.end(),{a,c,b,b,c,d});
        }
        const auto land_count=static_cast<std::uint32_t>(indices.size());
        indices.insert(indices.end(),{0,cells+1U,1});
        const auto ranges=build_ranges(vertices,indices,{},land_count);
        if(!ranges.valid || !ranges.coverage->valid)return 221;
        std::uint32_t next=0;unsigned full_interiors=0;
        const double epsilon=virtual_material_atlas::bounds_epsilon(ranges.coverage->bounds);
        const auto mask=[&](BoundsXZ b) {
            unsigned result=0;
            for(unsigned level=0;level<3;++level)
                if(coverage_supports(*ranges.coverage,b,virtual_material_atlas::Layout::filter_radius(level)+epsilon))
                    result|=1U<<level;
            return result;
        };
        for(const auto& r:ranges.ranges) {
            if(r.first!=next || !r.count || r.count>96U || r.count%3U)return 222;
            next+=r.count;
            if(r.first>=land_count) {if(!r.may_water)return 223;continue;}
            if(r.count!=std::min(96U,land_count-r.first))return 226;
            const unsigned range_mask=mask(r.bounds);
            full_interiors+=range_mask==7U && r.count==96U;
            for(unsigned i=r.first;i<r.first+r.count;i+=3U) {
                BoundsXZ b{1.e30,1.e30,-1.e30,-1.e30};
                for(unsigned j=0;j<3;++j) {
                    const auto& p=vertices[indices[i+j]].position;
                    b.min_x=std::min(b.min_x,double(p[0]));b.max_x=std::max(b.max_x,double(p[0]));
                    b.min_z=std::min(b.min_z,double(p[2]));b.max_z=std::max(b.max_z,double(p[2]));
                }
                if(b.min_x<r.bounds.min_x || b.max_x>r.bounds.max_x ||
                    b.min_z<r.bounds.min_z || b.max_z>r.bounds.max_z)return 224;
            }
        }
        if(next!=indices.size() || ranges.ranges.size()!=(land_count+95U)/96U+1U ||
            (cells==64U && !full_interiors))return 225;
    }
    {
        const auto bits=[](float v){return std::bit_cast<std::uint32_t>(v);};
        std::vector<std::uint32_t> words(8+3*100,0U);
        words[0]=bits(-10.F);words[1]=bits(-10.F);words[2]=bits(1.F);words[3]=bits(2.F);
        words[4]=10;words[5]=10;
        for(unsigned i=0;i<100;++i)words[8+3*i]=0x100U;
        words[8+3*(8*10+8)]=0x140U;
        const LocalDryProof proof(words);
        if(!proof.valid || !proof.dry(-8,-8,-7,-7,true) || proof.dry(-3,-3,-3,-3,true) ||
           proof.dry(-11,-8,-8,-7,true) || proof.dry(-8,-8,-7,-7,false))return 171;
        words[8+3*(2*10+2)]=0;
        if(LocalDryProof(words).dry(-8,-8,-7,-7,true))return 172;
        words[2]=bits(0.F);
        if(LocalDryProof(words).valid || LocalDryProof().dry(0,0,1,1,true))return 173;
    }
    {
        using namespace virtual_material_atlas;
        Atlas atlas;
        const std::vector<TileRequest> tiles{{{0,0,0},0},{{1,0,0},0},{{0,1,0},0},{{1,1,0},0}};
        const auto first=atlas.plan(tiles);
        if(first.size()!=2U || !atlas.find({0,0,0}) || atlas.slots[first[0]].ready)return 182;
        const metroplex::graphics::virtual_material_cache::BoundsXZ crossing{15,15,17,17};
        if(atlas.ready_level(crossing,0) || atlas.metadata(0,0,0)[32U*64U+32U]!=0U)return 183;
        for(auto slot:first) atlas.publish(slot,{1,2});
        if(atlas.ready_level(crossing,0) || atlas.metadata(0,0,0)[32U*64U+32U]==0U)return 184;
        const auto second=atlas.plan(tiles);
        if(second.size()!=2U || second[0]==first[0] || second[0]==first[1])return 185;
        for(auto slot:second)atlas.publish(slot,{1,2});
        if(!atlas.ready_level(crossing,0) || atlas.ready_level({15,15,33,17},0))return 186;
        atlas.invalidate(first[0]);
        if(atlas.ready_level(crossing,0) || atlas.metadata(0,0,0)[32U*64U+32U]!=0U)return 187;
        if(atlas.metadata(0,100000,100000)[32U*64U+32U]!=0U)return 188;
        if(Atlas::coordinate(-.01,0,16.)!=-1 || Atlas::coordinate(16.,0,16.)!=1 ||
            Atlas::coordinate(std::numeric_limits<double>::infinity(),0,16.))return 189;

        // Any level may occupy the entire shared array; metadata is absolute.
        for(unsigned level=0;level<3U;++level) {
            Atlas boundaries;
            std::vector<TileRequest> requests;
            for(unsigned i=0;i<Layout::slot_count;++i)
                requests.push_back({{static_cast<int>(i%16U),static_cast<int>(i/16U),level},0});
            const auto filled=boundaries.plan(requests,Layout::slot_count);
            if(filled.size()!=Layout::slot_count || filled.front()!=0U ||
                filled.back()!=Layout::slot_count-1U)return 199;
            for(auto slot:filled)boundaries.publish(slot,{4});
            const auto& last=requests.back().tile;
            const auto words=boundaries.metadata(level,0,0);
            if(words[static_cast<std::size_t>(last.z+32)*Layout::metadata_extent+last.x+32]!=filled.back()+1U)return 200;
        }

        // Observed near/far distributions fill the shared pool in priority order;
        // any excess must remain absent rather than alias a resident tile.
        for(const auto counts: {std::array<unsigned,3>{204,38,0},
                std::array<unsigned,3>{118,163,18}}) {
            Atlas shared;std::vector<TileRequest> demand;
            for(unsigned level=0;level<3U;++level)for(unsigned i=0;i<counts[level];++i)
                demand.push_back({{static_cast<int>(i%16U),static_cast<int>(i/16U),level},0});
            const auto pending=shared.plan(demand,Layout::slot_count);
            const auto admitted=std::min<std::size_t>(demand.size(),Layout::slot_count);
            if(pending.size()!=admitted)return 199;
            for(auto slot:pending)shared.publish(slot,{8});
            for(std::size_t i=0;i<demand.size();++i) {
                const auto& request=demand[i];
                const auto slot=shared.find(request.tile);
                if(i>=admitted) {if(slot)return 199;continue;}
                if(!slot || !shared.slots[*slot].ready)return 199;
                const auto words=shared.metadata(request.tile.level,0,0);
                const auto offset=std::size_t(request.tile.z+32)*64U+std::size_t(request.tile.x+32);
                if(words[offset]!=*slot+1U)return 200;
            }
            if(!shared.set_base(4.) || shared.find(demand.front().tile))return 199;
            for(const auto& slot:shared.slots)if(slot.assigned || slot.ready)return 199;
        }
        // Overflow preserves priority, deduplicates across the whole input,
        // protects a later requested ready tile before cross-level eviction,
        // and never publishes an evicted slot until its new bake completes.
        {
            Atlas shared;std::vector<TileRequest> original;
            for(unsigned i=0;i<Layout::slot_count;++i)
                original.push_back({{static_cast<int>(i%16U),static_cast<int>(i/16U),0},0});
            for(auto slot:shared.plan(original,Layout::slot_count))shared.publish(slot,{9});
            const auto retained=shared.find(original.front().tile);
            std::vector<TileRequest> next{{{0,0,1},10},{{0,0,1},9},original.front()};
            for(unsigned i=1;i<Layout::slot_count;++i)
                next.push_back({{static_cast<int>(i%16U),static_cast<int>(i/16U),1},0});
            next.push_back({{0,0,3},0}); // invalid level cannot consume capacity
            const auto pending=shared.plan(next,1);
            if(!retained || pending.size()!=1U || shared.find(original.front().tile)!=retained ||
                !shared.slots[*retained].ready || shared.find({static_cast<int>((Layout::slot_count-1U)%16U),
                    static_cast<int>((Layout::slot_count-1U)/16U),1}))return 199;
            const auto new_slot=shared.find({0,0,1});
            if(!new_slot || *new_slot==*retained || shared.slots[*new_slot].ready ||
                !shared.slots[*new_slot].geometry_key.empty() ||
                shared.metadata(1,0,0)[32U*64U+32U]!=0U ||
                shared.metadata(0,0,0)[32U*64U+33U]!=0U)return 200;
            shared.publish(*new_slot,{10});
            if(shared.metadata(1,0,0)[32U*64U+32U]!=*new_slot+1U)return 200;
        }

        // Hash lookup must agree with the old exact linear search through
        // negative coordinates, level aliases, churn, invalidation and reset.
        {
            Atlas indexed;
            const auto reference=[&](Tile tile)->std::optional<std::size_t> {
                for(std::size_t i=0;i<indexed.slots.size();++i)
                    if(indexed.slots[i].assigned && indexed.slots[i].tile==tile)return i;
                return std::nullopt;
            };
            for(unsigned round=0;round<12U;++round) {
                std::vector<TileRequest> demand;
                for(unsigned i=0;i<Layout::slot_count+27U;++i)
                    demand.push_back({{static_cast<int>(i%23U)-12+static_cast<int>(round),
                        static_cast<int>(i/23U)-9, i%3U},0});
                for(auto slot:indexed.plan(demand,2))indexed.publish(slot,{round});
                for(const auto& request:demand)
                    if(indexed.find(request.tile)!=reference(request.tile))return 199;
                for(const auto& slot:indexed.slots)if(slot.assigned)
                    if(indexed.find(slot.tile)!=reference(slot.tile))return 199;
                for(int x=-15;x<40;++x)for(unsigned level=0;level<4U;++level) {
                    const Tile tile{x,-9,level};
                    if(indexed.find(tile)!=reference(tile))return 199;
                }
                if(const auto slot=indexed.find(demand.front().tile)) {
                    indexed.invalidate(*slot);
                    if(indexed.find(demand.front().tile)!=slot)return 199;
                }
            }
            indexed.set_base(32.);
            for(int x=-15;x<40;++x)for(unsigned level=0;level<3U;++level)
                if(indexed.find({x,-9,level}))return 199;
            const std::array<TileRequest,3> extremes{{
                {{std::numeric_limits<int>::min(),std::numeric_limits<int>::max(),0},0},
                {{std::numeric_limits<int>::min(),std::numeric_limits<int>::max(),1},0},
                {{-1,-1,2},0}}};
            indexed.plan(extremes);
            for(const auto& request:extremes)
                if(!indexed.find(request.tile) || indexed.find(request.tile)!=reference(request.tile))return 199;
            // Deliberate full hash collision, not merely a shared bucket:
            // packed(x,z) equals the level-1 salt, so both mixer inputs are zero.
            const Tile collision_a{0,0,0},collision_b{-1640531527,2135587861,1};
            if(TileHash{}(collision_a)!=TileHash{}(collision_b))return 199;
            const std::array<TileRequest,2> collisions{{{collision_a,0},{collision_b,0}}};
            indexed.plan(collisions);
            const auto ca=indexed.find(collision_a),cb=indexed.find(collision_b);
            if(!ca || !cb || ca==cb)return 199;
        }

        // Fill a complete level, then retain tile 0 while replacing an
        // unselected tile. Its old metadata and readiness must be revoked.
        Atlas replacement;std::vector<TileRequest> full;
        for(unsigned x=0;x<Layout::slot_count;++x)full.push_back({{static_cast<int>(x),0,0},double(x)});
        const auto all=replacement.plan(full,Layout::slot_count);
        if(all.size()!=Layout::slot_count)return 190;
        for(auto slot:all)replacement.publish(slot,{3});
        const auto kept=replacement.find({0,0,0});const auto old=replacement.find({1,0,0});
        const std::vector<TileRequest> changed{{{0,0,0},0},{{static_cast<int>(Layout::slot_count),0,0},1}};
        const auto fills=replacement.plan(changed);
        if(!kept || !old || replacement.find({0,0,0})!=kept || replacement.find({1,0,0}) ||
            fills.size()!=1U || fills[0]!=*old || replacement.slots[*old].ready ||
            !replacement.slots[*old].geometry_key.empty())return 191;
    }
    {
        using namespace virtual_material_cache;
        std::vector<TerrainRenderVertex> vertices(3);
        vertices[0].position[0]=1;vertices[0].position[2]=1;
        vertices[1].position[0]=2;vertices[1].position[2]=1;
        vertices[2].position[0]=1;vertices[2].position[2]=2;
        for(auto& vertex:vertices)vertex.water_depth=-2;
        const std::array<std::uint32_t,3> triangle{0,1,2};
        auto ranges=build_ranges(vertices,triangle,{},3U);
        if(!ranges.valid || ranges.ranges.size()!=1U)return 192;
        std::array<float,20> projection{};
        projection[0]=.015F;projection[6]=.015F;projection[15]=1.F;
        if(choose_level(ranges.ranges[0],projection,1920,1080)<0)return 193;
        auto unsafe=ranges.ranges[0];unsafe.may_water=true;
        if(choose_level(unsafe,projection,1920,1080)!=-1)return 194;
        auto near=projection;near[15]=0.F;
        if(choose_level(ranges.ranges[0],near,1920,1080)!=-1)return 195;
        // A fine native footprint and bake texel stay below the first fade.
        unsigned footprint_rejection=0;
        if(choose_level(ranges.ranges[0],projection,1920,1080,&footprint_rejection)!=0 ||
            footprint_rejection!=0U)return 218;
        // Coarser or highly oblique native footprints must stay native.
        auto coarse=projection;coarse[0]=.01F;coarse[6]=.01F;
        if(choose_level(ranges.ranges[0],coarse,1920,1080,&footprint_rejection)!=-1 ||
            footprint_rejection!=6U)return 219;
        auto oblique=ranges.ranges[0];oblique.max_abs_slope_x=2.;
        if(choose_level(oblique,projection,1920,1080,&footprint_rejection)!=-1 ||
            footprint_rejection!=6U)return 281;
        const auto prepared=prepare_projection(projection,1920,1080);
        if(choose_level(ranges.ranges[0],prepared,&footprint_rejection,128.)!=-1 ||
            footprint_rejection!=5U)return 282;
        // A nearly vertical face cannot safely map a 2D material atlas.
        vertices[2].position[0]=1;vertices[2].position[2]=1;
        vertices[2].position[1]=1000;
        ranges=build_ranges(vertices,triangle,{},3U);
        if(!ranges.valid || choose_level(ranges.ranges[0],projection,1920,1080)!=-1)return 196;
    }
    {
        using namespace virtual_material_cache;
        std::vector<TerrainRenderVertex> vertices(3);
        vertices[0].position[0]=1; vertices[0].position[2]=1;
        vertices[1].position[0]=2; vertices[1].position[2]=1;
        vertices[2].position[0]=1; vertices[2].position[2]=2;
        for(auto& v:vertices) v.water_depth=-2;
        std::vector<std::uint32_t> indices;
        for(unsigned i=0;i<70;++i) indices.insert(indices.end(),{0,1,2});
        const auto ranges=build_ranges(vertices,indices,{},120);
        if(!ranges.valid || ranges.ranges.size()!=3U || ranges.ranges[0].count!=96U ||
            ranges.ranges[1].first!=96U || ranges.ranges[1].count!=24U ||
            ranges.ranges[2].first!=120U || ranges.ranges[2].count!=90U) return 166;
        std::uint32_t next_index=0;
        for(const auto& range:ranges.ranges) {
            if(range.first!=next_index || range.count>96 || range.count%3)return 191;
            next_index+=range.count;
        }
        if(next_index!=indices.size())return 192;
        vertices[0].water_depth=-1;
        if(!build_ranges(vertices,indices,{},120).ranges[0].may_water) return 168;
        std::vector<std::uint8_t> dry_visual(vertices.size(),0);
        const auto legacy=build_ranges(vertices,indices,dry_visual,120);
        if(!legacy.ranges[0].may_water || !legacy.ranges[0].mesh_dry ||
            !dry_with_field_proof(legacy.ranges[0],true,7,7) ||
            dry_with_field_proof(legacy.ranges[0],false,7,7) ||
            dry_with_field_proof(legacy.ranges[0],true,7,8) ||
            dry_with_field_proof(legacy.ranges[2],true,7,7))return 193;
        dry_visual[0]=0x40;
        if(build_ranges(vertices,indices,dry_visual,120).ranges[0].mesh_dry)return 194;
        std::vector<std::uint32_t> field(20,0);field[4]=2;field[5]=2;
        for(unsigned i=8;i<20;i+=3)field[i]=0x100;
        if(!terrain_field_all_dry({}) || !terrain_field_all_dry(field))return 195;
        field[17]=0x140;if(terrain_field_all_dry(field))return 196;
        field[17]=0x40;if(!terrain_field_all_dry(field))return 197;
        field.resize(19);if(terrain_field_all_dry(field))return 198;

        indices[0]=3;
        if(build_ranges(vertices,indices,{},120).valid || build_ranges(vertices,indices,{},121).valid ||
            build_ranges(vertices,indices,std::vector<std::uint8_t>(1),120).valid) return 169;
        indices[0]=0; vertices[0].position[0]=std::numeric_limits<float>::quiet_NaN();
        if(build_ranges(vertices,indices,{},120).valid) return 170;
    }
    for(unsigned type=0;type<4;++type)
    for(std::uint32_t bits: {0U,1U,0x007fffffU,0x00800000U,0x3eaaaaabU,0x3f7fffffU,0x3f800000U}) {
        const auto first=terrain_aux_pack(bits,type,0U);
        const auto second=terrain_aux_pack(0x3f800000U-bits,type,1U);
        if(terrain_aux_magnitude(first)!=bits || terrain_aux_magnitude(second)!=0x3f800000U-bits ||
            terrain_aux_type(first,second)!=type)return 100;
    }
    {
        TerrainMaterialCachePolicy cache;
        using Action=TerrainMaterialCachePolicy::Action;
        const std::vector<std::uint64_t> original{1,2,3}, edited{1,2,4};
        if(cache.select(true,original)!=Action::Fallback || cache.select(true,original)!=Action::Fill)return 94;
        // A failed/interrupted fill may not authorize reads.
        if(cache.select(true,original)!=Action::Fill)return 95;
        cache.published(original);
        if(cache.select(true,original)!=Action::Reuse || cache.select(true,edited)!=Action::Fallback)return 96;
        if(cache.select(true,original)!=Action::Fallback || cache.select(true,original)!=Action::Fill)return 97;
        cache.published(original);
        if(cache.select(false,original)!=Action::Fallback || !cache.ready.empty() || !cache.previous.empty())return 98;
        if(cache.select(true,original)!=Action::Fallback || cache.select(true,{})!=Action::Fallback)return 99;
    }
    if(!validated_render_feature_enabled(0U,L'\0') ||
        validated_render_feature_enabled(1U,L'0') ||
        !validated_render_feature_enabled(1U,L'1') ||
        !validated_render_feature_enabled(1U,L'x') ||
        !validated_render_feature_enabled(2U,L'0') ||
        !validated_render_feature_enabled(100U,L'0'))return 93;

    {
        const auto eligible=[](float packed,float focus,float blur,float grade) {
            return normal_composite_allowed(true,true,packed,focus,blur,grade);
        };
        const float nan=std::numeric_limits<float>::quiet_NaN();
        const float inf=std::numeric_limits<float>::infinity();
        if(!eligible(0.F,0.F,0.F,0.F) || !eligible(3.F,1.F,0.F,0.F) ||
            eligible(4.F,0.F,0.F,0.F) || eligible(0.F,-1.F,0.F,0.F) ||
            eligible(0.F,0.F,.1F,0.F) || eligible(0.F,0.F,0.F,.1F) ||
            eligible(nan,0.F,0.F,0.F) || eligible(0.F,nan,0.F,0.F) ||
            eligible(0.F,0.F,inf,0.F) || eligible(0.F,0.F,0.F,nan) ||
            normal_composite_allowed(false,true,0.F,0.F,0.F,0.F) ||
            normal_composite_allowed(true,false,0.F,0.F,0.F,0.F)) return 101;
    }

    for(float camera_mode: {0.F,1.F,1.999F,2.F,3.F}) {
        if(perspective_temporal_allowed(true,true,camera_mode)!=(camera_mode<2.F) ||
            perspective_temporal_allowed(false,true,camera_mode) ||
            perspective_temporal_allowed(true,false,camera_mode))return 85;
    }

    for(std::uint64_t serial=0;serial<64;++serial) {
        if(!water_query_probe_due(false,false,serial) ||
            !water_query_probe_due(false,true,serial) ||
            !water_query_probe_due(true,true,serial) ||
            water_query_probe_due(true,false,serial)!=(serial%16U==0U))return 92;
    }
    // Same-frame water predication is valid only with all resources and a
    // resident pass. A disaster pass shares snapshots and must never inherit
    // a zero resident-water result. Every incomplete setup uses normal draws.
    for(unsigned bits=0;bits<16;++bits) {
        const bool enabled=bits&1U,ready=bits&2U,resident=bits&4U,disaster=bits&8U;
        if(water_predication_allowed(enabled,ready,resident,disaster)!=(bits==7U))return 83;
    }
    if(water_query_has_samples(0U) || !water_query_has_samples(1U) ||
        !water_query_has_samples(std::numeric_limits<std::uint64_t>::max()))return 84;

    // Eligibility uses the actual packed light/debug values, including rain
    // and information overlays. Positive sub-4 values are still non-cinema.
    for(float packed: {0.F,.5F,1.F,2.F,3.F,3.999F,4.F,4.5F,6.F})
    for(unsigned debug=0;debug<=21;++debug) {
        if(specialized_terrain_allowed(true,packed,debug)!=(packed<4.F && debug==0U) ||
            specialized_terrain_allowed(false,packed,debug))return 82;
    }

    // Exact zero-weather elision must keep arbitrarily small nonzero weights.
    // Compare the original three sequential blends with the guarded path.
    for(float a: {0.F,1.e-12F,.25F,1.F})for(float b: {0.F,1.e-12F,.5F,1.F})
    for(float c: {0.F,1.e-12F,.75F,1.F}) {
        const auto blend=[](float x,float y,float weight){return x+(y-x)*weight;};
        const float original=blend(blend(blend(.31F,.17F,a),.43F,b),.22F,c);
        const float guarded=(a>0.F || b>0.F || c>0.F) ? original : .31F;
        if(std::bit_cast<std::uint32_t>(original)!=std::bit_cast<std::uint32_t>(guarded))return 81;
    }

    // Enumerate all actor routes across all three cascades, including an
    // inactive third cascade. A single possible caster forbids direct static.
    for(unsigned mask=0;mask<512;++mask)for(unsigned active=1;active<=3;++active) {
        const std::array<std::uint8_t,3> routes{std::uint8_t(mask&7U),
            std::uint8_t((mask>>3U)&7U),std::uint8_t((mask>>6U)&7U)};
        const bool empty=(mask&((1U<<(active*3U))-1U))==0U;
        if(static_shadow_source_allowed(true,true,active,routes)!=empty ||
            static_shadow_source_allowed(false,true,active,routes) ||
            static_shadow_source_allowed(true,false,active,routes))return 75;
    }
    if(static_shadow_source_allowed(true,true,0,{}) ||
        static_shadow_source_allowed(true,true,4,{}))return 76;
    // 0 -> dynamic -> 0 -> dynamic, even if keys compare equal after a gap.
    bool live_valid=false;
    for(bool static_source: {true,false,true,false}) {
        const bool refresh=shadow_live_refresh_required(true,static_source,false,live_valid,false,true);
        if(refresh==static_source)return 77;
        live_valid=!static_source;
    }
    if(!shadow_live_refresh_required(true,false,true,true,false,true) ||
        !shadow_live_refresh_required(true,false,false,true,false,false) ||
        shadow_live_refresh_required(false,false,true,false,true,false) ||
        shadow_live_refresh_required(true,false,false,true,false,true))return 78;
    // Gating only removes a page-selected pass whose actual page draws are
    // all empty. It must not resurrect legacy water or hide disaster water
    // (the latter is selected independently by the renderer).
    for(unsigned bits=0;bits<32;++bits) {
        const bool continuous=bits&1U,detailed=bits&2U,pages=bits&4U,
            visible=bits&8U,legacy=bits&16U;
        const bool old=continuous || (detailed&&(pages||legacy));
        const bool gated=resident_water_draw_candidate(true,continuous,detailed,pages,visible,legacy);
        if(resident_water_draw_candidate(false,continuous,detailed,pages,visible,legacy)!=old)return 79;
        const bool removable=!continuous&&detailed&&pages&&!visible;
        if(gated!=(old&&!removable))return 80;
    }

    // Exhaust all 4-texel static/dynamic occluder masks. The union's exact
    // area coverage must equal per-texel comparison folding BEFORE bilinear.
    for(unsigned fixed=0U;fixed<16U;++fixed)for(unsigned moving=0U;moving<16U;++moving)
    for(unsigned x=0U;x<=4U;++x)for(unsigned y=0U;y<=4U;++y) {
        float visible[4]{};
        for(unsigned tap=0U;tap<4U;++tap)
            visible[tap]=((fixed|moving)&(1U<<tap))==0U ? 1.0F:0.0F;
        const unsigned weights[4]{(4U-x)*y,x*y,x*(4U-y),(4U-x)*(4U-y)};
        unsigned covered=0U;
        for(unsigned tap=0U;tap<4U;++tap)if(visible[tap])covered+=weights[tap];
        if(shadow_gather_bilinear(visible[0],visible[1],visible[2],visible[3],x*.25F,y*.25F)!=
            covered/16.0F)return 71;
    }
    // Filtering separately then taking min loses complementary occluders.
    if(shadow_gather_bilinear(0,1,1,0,.5F,.5F)!=.5F ||
        shadow_gather_bilinear(1,0,0,1,.5F,.5F)!=.5F ||
        shadow_gather_bilinear(0,0,0,0,.5F,.5F)!=0.F)return 72;
    // Raster-copy admission contract: static generation clears the entire
    // slice and writes only the active viewport. Copying that viewport over a
    // full depth=1 clear must preserve every finite D32 bit, including edges,
    // before the unchanged dynamic LESS-depth union. Hardware SV_Depth output
    // equivalence still requires the opt-in GPU comparison.
    for(unsigned active: {1U,4U,8U}) {
        std::array<float,64> source;source.fill(1.0F);
        std::array<float,64> raster;raster.fill(1.0F);
        for(unsigned y=0;y<active;++y)for(unsigned x=0;x<active;++x)
            source[y*8+x]=float((x*17+y*29)%65)/64.0F;
        for(unsigned y=0;y<active;++y)for(unsigned x=0;x<active;++x) {
            const auto load_x=static_cast<unsigned>(float(x)+.5F);
            const auto load_y=static_cast<unsigned>(float(y)+.5F);
            raster[y*8+x]=source[load_y*8+load_x];
        }
        for(unsigned pixel=0;pixel<64;++pixel) {
            if(std::bit_cast<std::uint32_t>(raster[pixel])!=
                std::bit_cast<std::uint32_t>(source[pixel]))return 73;
            for(float dynamic_depth: {0.0F,.25F,.75F,1.0F})
                if(std::min(raster[pixel],dynamic_depth)!=
                    std::min(source[pixel],dynamic_depth))return 74;
        }
    }
    // Complete fades must use the nearest point of the whole cluster. Mixed
    // geometry, lights, and subpixel-but-long silhouettes must survive.
    MeshVisibilityRange optional{0,3,{319,0,0},{321,1,1},320};
    if(optional_range_faded(optional,0,0,1))return 60;
    optional.minimum[0]=321;
    if(!optional_range_faded(optional,0,0,1) || optional_range_faded(optional,0,0,2))return 61;
    optional.minimum[0]=280;
    if(optional_range_nearly_faded(optional,0,0,1))return 100;
    optional.minimum[0]=290;
    if(!optional_range_nearly_faded(optional,0,0,1))return 101;
    optional.optional_fade_end=0;
    if(optional_range_faded(optional,0,0,1))return 62;
    if(gpu_render_scale(1,.7F,3,true,false)!=.7F ||
       gpu_render_scale(.8F,.7F,0,false,false)!=.8F ||
       gpu_render_scale(.5F,.5F,3,true,true)!=1.F)return 63;
    std::array<float,20> test_light{};test_light[0]=test_light[5]=test_light[10]=test_light[15]=1;
    if(!subpixel_shadow_range({0,3,{0,0,0},{.0001F,.0001F,.0001F}},test_light,2048,.5F) ||
        subpixel_shadow_range({0,3,{0,0,0},{1,.0001F,.0001F}},test_light,2048,.5F))return 64;
    RoadRenderMesh optional_mesh;optional_mesh.vertices.resize(6);
    optional_mesh.indices={0,1,2,3,4,5};
    for(auto& v:optional_mesh.vertices)v.asset_material=0x80000040U;
    auto optional_ranges=contiguous_mesh_visibility_ranges(optional_mesh,1);
    if(optional_ranges.size()!=2 || optional_ranges[0].optional_fade_end!=320)return 65;
    optional_mesh.vertices[3].asset_material=0;
    optional_ranges=contiguous_mesh_visibility_ranges(optional_mesh,1);
    if(optional_ranges[1].optional_fade_end!=0)return 66;
    // The bicycle's fade is evaluated from its anchor, which can be closer to
    // the camera than any vertex in its current index block.
    for(auto& v:optional_mesh.vertices) {
        v.asset_material=0x80000040U;v.road_profile=0xe5000000U;
        v.position[0]=400.F;v.road_coordinates[0]=300.F;
    }
    optional_ranges=contiguous_mesh_visibility_ranges(optional_mesh,1);
    if(optional_range_faded(optional_ranges[0],0,0,1))return 95;
    std::array<float,20> projected_camera{};
    projected_camera[0]=projected_camera[5]=projected_camera[15]=1.F;
    MeshVisibilityRange tiny{0,3,{0,0,0},{.0001F,.0001F,0},320};
    if(!subpixel_optional_range(tiny,projected_camera,1920,1080,.25F))return 96;
    tiny.maximum[0]=.1F;
    if(subpixel_optional_range(tiny,projected_camera,1920,1080,.25F))return 97;
    tiny.maximum[0]=.0001F;tiny.optional_fade_end=0;
    if(subpixel_optional_range(tiny,projected_camera,1920,1080,.25F))return 98;
    tiny.optional_fade_end=320;projected_camera[15]=0.F;projected_camera[14]=1.F;
    if(subpixel_optional_range(tiny,projected_camera,1920,1080,.25F))return 99;
    optional_mesh.vertices[3].asset_material=0;
    optional_ranges=contiguous_mesh_visibility_ranges(optional_mesh,1);
    std::vector<std::pair<unsigned,unsigned>> draws;
    draw_selected_ranges(optional_ranges,[](const auto& r){return r.optional_fade_end==0;},
        [&](unsigned first,unsigned count){draws.emplace_back(first,count);});
    if(draws!=std::vector<std::pair<unsigned,unsigned>>{{3,3}})return 67;
    std::array<float, 20> identity{};
    identity[0] = identity[5] = identity[10] = identity[15] = 1;
    const auto box = [](float x, float y, float z, float size) {
        return MeshVisibilityRange{0, 3, {x,y,z}, {x+size,y+size,z+size}};
    };
    // Preserve original triangle order and retain gaps between visible groups.
    // Each 256-triangle block is a separate source-index range; ranges 1 and
    // 4 lie wholly outside the horizontal and far clip planes respectively.
    RoadRenderMesh continuous;
    continuous.vertices.resize(15U);
    continuous.structural_values.resize(15U);
    for (std::size_t group=0;group<5U;++group) {
        const float x=group==1U ? 4.F : 0.F;
        const float z=group==4U ? 4.F : .5F;
        for (std::size_t corner=0;corner<3U;++corner) {
            auto& vertex=continuous.vertices[group*3U+corner];
            vertex.position[0]=x + (corner==1U ? .1F : 0.F);
            vertex.position[1]=corner==2U ? .1F : 0.F;
            vertex.position[2]=z;
            continuous.structural_values[group*3U+corner]=
                static_cast<std::uint8_t>(corner==0U ? 20U : corner==1U ? 22U : 23U);
        }
        for (unsigned triangle=0;triangle<256U;++triangle)
            for (std::uint32_t corner=0;corner<3U;++corner)
                continuous.indices.push_back(static_cast<std::uint32_t>(group*3U)+corner);
    }
    const auto water_ranges=continuous_water_ranges(continuous);
    if(water_ranges.size()!=5U)return 101;
    for(std::size_t i=0;i<water_ranges.size();++i)
        if(water_ranges[i].first!=i*768U || water_ranges[i].count!=768U)return 102;
    const auto visible_water=continuous_water_visible_ranges(water_ranges,identity);
    if(visible_water.size()!=2U || visible_water[0].first!=0U || visible_water[0].count!=768U ||
        visible_water[1].first!=1536U || visible_water[1].count!=1536U)return 103;

    // Near-plane intersection, non-positive W and nonfinite bounds are never
    // grounds for rejecting water, even when horizontally outside the view.
    auto conservative_water=box(4.F,0.F,-.05F,.1F);
    if(continuous_water_visible_ranges({conservative_water},identity).size()!=1U)return 104;
    // Fully behind near or W=0 can be culled; a crossing or rounding-close
    // range stays visible. These cases exercise both sides of each plane.
    if(!continuous_water_visible_ranges({box(0.F,0.F,-2.F,.1F)},identity).empty())return 112;
    auto negative_w=identity;negative_w[15]=-1.F;
    if(!continuous_water_visible_ranges({box(4.F,0.F,.5F,.1F)},negative_w).empty())return 105;
    auto crossing_w=identity;crossing_w[12]=1.F;crossing_w[15]=0.F;
    if(continuous_water_visible_ranges({box(-.05F,0.F,.5F,.1F)},crossing_w).size()!=1U)return 113;
    if(continuous_water_visible_ranges({box(0.F,0.F,-.00001F,.000001F)},identity).size()!=1U)return 114;
    conservative_water.minimum[0]=std::numeric_limits<float>::quiet_NaN();
    if(continuous_water_visible_ranges({conservative_water},identity).size()!=1U)return 106;

    // Empty ranges trigger the renderer's full-draw fallback. Unknown tags or
    // vertex attributes could enter animated VS paths and must not be culled.
    auto invalid_water=continuous;
    invalid_water.structural_values[0]=254U;
    if(!continuous_water_ranges(invalid_water).empty())return 107;
    invalid_water=continuous;invalid_water.vertices[0].asset_material=0x534d4b45U;
    if(!continuous_water_ranges(invalid_water).empty())return 108;
    invalid_water=continuous;invalid_water.vertices[0].road_profile=1U;
    if(!continuous_water_ranges(invalid_water).empty())return 109;
    invalid_water=continuous;invalid_water.vertices[0].road_flags=1U;
    if(!continuous_water_ranges(invalid_water).empty())return 110;
    invalid_water=continuous;invalid_water.indices[0]=999999U;
    if(!continuous_water_ranges(invalid_water).empty())return 111;
    if (!mesh_range_visible(box(-.5f,-.5f,.1f,1), identity) ||
        mesh_range_visible(box(2,0,0,1), identity) ||
        mesh_range_visible(box(0,0,-2,.5f), identity) ||
        !mesh_range_visible(box(0,0,-2,.5f), identity, false) ||
        !mesh_range_visible(box(-2,-2,-2,4), identity)) return 1;
    // Independent homogeneous clip-plane oracle: if a finite triangle's
    // enclosing range is rejected, all three vertices must lie outside the
    // same actual clip plane. Exercise both projections and translated origins.
    {
        std::mt19937 rng(81723);
        std::uniform_real_distribution<float> d(-500.F,500.F);
        for(auto projection:{CameraProjection::Perspective,CameraProjection::Orthographic}) {
            RoadCamera view; view.projection=projection; view.center_x=100000; view.center_y=-200000;
            view.world_height=145; view.distance=220; view.pitch=.72; view.yaw=.4;
            const auto c=camera_root_constants(view,16.0/9.0);
            const MeshVisibilityFrustum frustum(c);
            for(int n=0;n<4000;++n) {
                MeshVisibilityRange bounds;
                bounds.minimum.fill(std::numeric_limits<float>::infinity());
                bounds.maximum.fill(-std::numeric_limits<float>::infinity());
                std::array<std::array<double,4>,3> clips{};
                for(auto& clip:clips) {
                    const std::array<float,3> p{static_cast<float>(view.center_x)+d(rng),d(rng),
                        static_cast<float>(view.center_y)+d(rng)};
                    for(unsigned a=0;a<3;++a) { bounds.minimum[a]=std::min(bounds.minimum[a],p[a]); bounds.maximum[a]=std::max(bounds.maximum[a],p[a]); }
                    const std::array<double,4> rel{double(p[0])-c[16],p[1],double(p[2])-c[17],1};
                    for(unsigned row=0;row<4;++row) for(unsigned col=0;col<4;++col) clip[row]+=double(c[row*4+col])*rel[col];
                }
                if(!frustum.visible(bounds)) {
                    bool outside=false;
                    for(unsigned plane=0;plane<6;++plane) {
                        bool all=true;
                        for(const auto& q:clips) {
                            const double v=plane==0?q[3]+q[0]:plane==1?q[3]-q[0]:plane==2?q[3]+q[1]:plane==3?q[3]-q[1]:plane==4?q[2]:q[3]-q[2];
                            all &= v<0;
                        }
                        outside |= all;
                    }
                    if(!outside)return 185;
                }
            }
        }
        // The 0.1m margin keeps a just-outside range and invalid coordinates.
        if(!mesh_range_visible(box(1.05F,0,.5F,0),identity))return 186;
        auto invalid=box(0,0,.5F,0);invalid.minimum[0]=invalid.maximum[0]=std::numeric_limits<float>::quiet_NaN();
        if(!mesh_range_visible(invalid,identity))return 187;
    }
    // A near-cascade static dependency must not invalidate the two unchanged
    // outer slices. Shrinking the active quality tier discards inactive keys,
    // while disabling caching forces every active slice to redraw.
    std::array<std::vector<std::uint64_t>,3> shadow_cached{},shadow_keys{
        std::vector<std::uint64_t>{1,10,1,7},
        std::vector<std::uint64_t>{2,20,0},
        std::vector<std::uint64_t>{3,30,0}};
    const std::vector<std::uint64_t> dependency_old{1,2,3,4,5};
    const std::array<std::size_t,5> dependency_ends{1,2,3,4,5};
    if(sun_shadow_dependency_changes(dependency_old,dependency_ends,
        dependency_old,dependency_ends,true)!=0U)return 68;
    for(std::size_t segment=0U;segment<5U;++segment) {
        auto changed=dependency_old;changed[segment]+=10U;
        if(sun_shadow_dependency_changes(dependency_old,dependency_ends,
            changed,dependency_ends,true)!=(2U<<segment))return 73;
    }
    if(sun_shadow_dependency_changes(dependency_old,dependency_ends,
        dependency_old,{1,2,3,4,4},true)!=1U)return 74;
    // A larger static segment must not report unchanged later segments.
    const std::vector<std::uint64_t> dependency_new{1,2,3,30,4,5};
    if(sun_shadow_dependency_changes(dependency_old,dependency_ends,
        dependency_new,{1,2,4,5,6},true)!=8U)return 69;
    if(sun_shadow_dependency_changes({}, {},dependency_new,{1,2,4,5,6},true)!=1U ||
        sun_shadow_dependency_changes(dependency_old,dependency_ends,
            dependency_old,dependency_ends,false)!=1U)return 70;
    std::array<float,20> projection{};
    projection[0]=projection[5]=projection[10]=projection[15]=1.F;
    std::array<std::int32_t,4> projected{};
    if (!sun_shadow_project_bounds(projection,{-0.5F,-0.5F,0.F},{0.5F,0.5F,1.F},100U,projected) ||
        projected[0]>25 || projected[1]>25 || projected[2]<75 || projected[3]<75) return 179;
    projection[15]=0.F;
    if (sun_shadow_project_bounds(projection,{-0.5F,-0.5F,0.F},{0.5F,0.5F,1.F},100U,projected)) return 180;
    auto redraw=update_shadow_cascade_cache_keys(shadow_cached,shadow_keys,3,true);
    if(!redraw[0]||!redraw[1]||!redraw[2])return 34;
    shadow_keys={std::vector<std::uint64_t>{1,11,1,8},shadow_cached[1],shadow_cached[2]};
    redraw=update_shadow_cascade_cache_keys(shadow_cached,shadow_keys,3,true);
    if(!redraw[0]||redraw[1]||redraw[2])return 35;
    shadow_keys={std::vector<std::uint64_t>{1,11,0},shadow_cached[1],shadow_cached[2]};
    redraw=update_shadow_cascade_cache_keys(shadow_cached,shadow_keys,3,true);
    if(!redraw[0]||redraw[1]||redraw[2])return 36;
    shadow_keys={shadow_cached[0],shadow_cached[1],shadow_cached[2]};
    redraw=update_shadow_cascade_cache_keys(shadow_cached,shadow_keys,2,true);
    if(redraw[0]||redraw[1]||!shadow_cached[2].empty())return 37;
    shadow_keys={shadow_cached[0],shadow_cached[1],std::vector<std::uint64_t>{}};
    redraw=update_shadow_cascade_cache_keys(shadow_cached,shadow_keys,2,false);
    if(!redraw[0]||!redraw[1]||!shadow_cached[2].empty())return 38;
    identity[16] = 10000; identity[17] = 20000;
    if (!mesh_range_visible(box(10000,0,20000,.5f), identity)) return 2;
    RoadRenderMesh mesh;
    for (int i = 0; i < 2000; ++i) {
        RoadRenderVertex vertex;
        vertex.position[0] = static_cast<float>(i);
        mesh.vertices.push_back(vertex);
        mesh.indices.insert(mesh.indices.end(), {static_cast<unsigned>(i),static_cast<unsigned>(i),static_cast<unsigned>(i)});
    }
    const auto spatial = spatial_mesh_ranges(mesh);
    const auto& ranges = spatial.ranges;
    std::size_t total = 0;
    for (const auto& range : ranges) {
        if (range.first != total || range.count % 3 != 0) return 3;
        for (auto i = range.first; i < range.first + range.count; ++i) {
            const auto x = mesh.vertices[spatial.indices[i]].position[0];
            if (x < range.minimum[0] || x > range.maximum[0]) return 4;
        }
        total += range.count;
    }
    if (total != mesh.indices.size() || !spatial_mesh_ranges({}).ranges.empty()) return 5;
    // Hash-table insertion order must never leak into the authored index
    // stream. Tiles are emitted in the same lexicographic order as the old
    // ordered map, while triangles within a tile retain their source order.
    RoadRenderMesh deterministic;
    const auto add_point = [&](float x, float z) {
        RoadRenderVertex vertex{};
        vertex.position[0] = x;
        vertex.position[1] = x * .01F;
        vertex.position[2] = z;
        deterministic.vertices.push_back(vertex);
        return static_cast<std::uint32_t>(deterministic.vertices.size() - 1U);
    };
    const auto positive_z = add_point(0.0F, 256.0F);   // key (0, 2)
    const auto negative_x = add_point(-256.0F, 0.0F);  // key (-2, 0)
    const auto origin_a = add_point(1.0F, 1.0F);       // key (0, 0)
    const auto origin_b = add_point(2.0F, 2.0F);       // same tile, later triangle
    deterministic.indices = {
        positive_z, positive_z, positive_z,
        origin_a, origin_a, origin_a,
        negative_x, negative_x, negative_x,
        origin_b, origin_b, origin_b};
    const std::vector<std::pair<int,int>> expected_keys{{-2,0},{0,0},{0,2}};
    const std::vector<std::uint32_t> expected_indices{
        negative_x,negative_x,negative_x,
        origin_a,origin_a,origin_a,origin_b,origin_b,origin_b,
        positive_z,positive_z,positive_z};
    const auto deterministic_spatial = spatial_mesh_ranges(deterministic);
    const auto position_equals = [&](const std::array<float,3>& bounds, std::uint32_t vertex) {
        return std::equal(bounds.begin(), bounds.end(), deterministic.vertices[vertex].position);
    };
    if (deterministic_spatial.keys != expected_keys ||
        deterministic_spatial.indices != expected_indices ||
        deterministic_spatial.ranges.size() != 3U ||
        deterministic_spatial.ranges[0].first != 0U || deterministic_spatial.ranges[0].count != 3U ||
        !position_equals(deterministic_spatial.ranges[0].minimum, negative_x) ||
        !position_equals(deterministic_spatial.ranges[0].maximum, negative_x) ||
        deterministic_spatial.ranges[1].first != 3U || deterministic_spatial.ranges[1].count != 6U ||
        !position_equals(deterministic_spatial.ranges[1].minimum, origin_a) ||
        !position_equals(deterministic_spatial.ranges[1].maximum, origin_b) ||
        deterministic_spatial.ranges[2].first != 9U || deterministic_spatial.ranges[2].count != 3U ||
        !position_equals(deterministic_spatial.ranges[2].minimum, positive_z) ||
        !position_equals(deterministic_spatial.ranges[2].maximum, positive_z))
        return 39;
    SpatialMeshCache deterministic_cache;
    const auto cached_first = deterministic_cache.update(deterministic, {});
    const auto deterministic_bytes = std::as_bytes(
        std::span<const RoadRenderVertex>(deterministic.vertices));
    const auto cached_second = deterministic_cache.update(deterministic, deterministic_bytes);
    const auto ranges_equal = [](const auto& left, const auto& right) {
        if (left.size() != right.size()) return false;
        for (std::size_t i = 0; i < left.size(); ++i)
            if (left[i].first != right[i].first || left[i].count != right[i].count ||
                left[i].minimum != right[i].minimum || left[i].maximum != right[i].maximum)
                return false;
        return true;
    };
    if (cached_first.keys != expected_keys || cached_first.indices != expected_indices ||
        cached_second.keys != expected_keys || cached_second.indices != expected_indices ||
        !ranges_equal(cached_first.ranges, deterministic_spatial.ranges) ||
        !ranges_equal(cached_second.ranges, deterministic_spatial.ranges) ||
        deterministic_cache.rebuilt != 0U || deterministic_cache.reused != 1U)
        return 40;
    // Reordering must preserve all complete triangles, including winding and duplicates.
    const auto triangles = [](const auto& indices) {
        std::vector<std::array<std::uint32_t,3>> result;
        for (std::size_t i=0; i<indices.size(); i+=3) result.push_back({indices[i],indices[i+1],indices[i+2]});
        std::sort(result.begin(),result.end());
        return result;
    };
    // Deliberately span tiles with nondegenerate triangles.
    for (std::size_t i=0; i<mesh.indices.size(); ++i) mesh.indices[i] = static_cast<std::uint32_t>((i*71)%mesh.vertices.size());
    const auto spanning = spatial_mesh_ranges(mesh);
    if (triangles(mesh.indices) != triangles(spanning.indices)) return 7;
    for (const auto& range : spanning.ranges) for (auto i=range.first; i<range.first+range.count; ++i) {
        const auto x = mesh.vertices[spanning.indices[i]].position[0];
        if (x<range.minimum[0] || x>range.maximum[0]) return 8;
    }
    // Real camera: every vertex known inside clip space must survive its range
    // test, including elevated geometry and perspective near-plane crossings.
    RoadCamera camera;
    for (const auto camera_projection : {CameraProjection::Perspective, CameraProjection::Orthographic}) {
        camera.projection = camera_projection;
        for (int turn = 0; turn < 12; ++turn) {
            camera.yaw = turn * .5;
            const auto constants = camera_root_constants(camera, 1.777);
            for (int i = 0; i < 2000; ++i) {
                const auto bounds = box(static_cast<float>((i*31)%1000-500),
                    static_cast<float>((i*17)%300),static_cast<float>((i*71)%1000-500), 25);
                for (int corner = 0; corner < 8; ++corner) {
                    double point[4]{}, clip[4]{};
                    for (int axis=0; axis<3; ++axis) point[axis] = (corner & (1<<axis)) ? bounds.maximum[axis] : bounds.minimum[axis];
                    point[0] -= constants[16]; point[2] -= constants[17]; point[3]=1;
                    for (int row=0; row<4; ++row) for(int axis=0; axis<4; ++axis) clip[row] += constants[row*4+axis]*point[axis];
                    if (clip[0]>=-clip[3] && clip[0]<=clip[3] && clip[1]>=-clip[3] && clip[1]<=clip[3] && clip[2]>=0 && clip[2]<=clip[3] && !mesh_range_visible(bounds,constants)) return 6;
                }
            }
        }
    }
    SpatialMeshCache cache;
    std::vector<std::byte> previous;
    // Multiple cache blocks; compare exact output with full repartition after
    // topology changes, moves, material edits, growth, shrink, and clear/rebuild.
    mesh.indices.resize(60000);
    for (std::size_t i=0; i<mesh.indices.size(); ++i) mesh.indices[i] = static_cast<std::uint32_t>(i % mesh.vertices.size());
    for (int step=0; step<12; ++step) {
        if (step == 2) mesh.vertices[1700].position[0] += 250;
        if (step == 3) mesh.indices[30000] = 1;
        if (step == 4) mesh.vertices[5].color[0] = .5f;
        if (step == 5) mesh.indices.resize(30000);
        if (step == 6) mesh.indices.insert(mesh.indices.end(), {1,2,3});
        if (step == 7) mesh.indices.clear();
        if (step == 8) mesh.indices = {0,1,2};
        if (step == 9) { cache.clear(); previous.clear(); }
        const auto cached = cache.update(mesh,previous);
        const auto full = spatial_mesh_ranges(mesh);
        if (cached.indices != full.indices || cached.keys != full.keys || cached.ranges.size() != full.ranges.size()) return 9;
        for (std::size_t i=0; i<full.ranges.size(); ++i) {
            const auto& a=cached.ranges[i]; const auto& b=full.ranges[i];
            if (a.first!=b.first || a.count!=b.count || a.minimum!=b.minimum || a.maximum!=b.maximum) return 10;
        }
        if (step == 1 && (cache.rebuilt != 0 || cache.reused != 3)) return 11;
        const auto bytes=std::as_bytes(std::span<const RoadRenderVertex>(mesh.vertices));
        previous.assign(bytes.begin(),bytes.end());
    }
    StableSpatialIndices stable;
    std::vector<std::uint32_t> prior_offsets;
    for (int step=0; step<100; ++step) {
        RoadRenderMesh changing;
        for (int tile=0; tile<40; ++tile) {
            if (step % 7 == 0 && tile == 3) continue;
            const unsigned first = static_cast<unsigned>(changing.vertices.size());
            RoadRenderVertex v;
            v.position[0] = float(tile * 128 - 2500); v.position[2] = float(tile * 512 - 8000);
            changing.vertices.push_back(v);
            const int copies = tile == 0 ? 1 + step * 40 : 30;
            for (int n=0; n<copies; ++n) changing.indices.insert(changing.indices.end(), {first,first,first});
        }
        const auto full = spatial_mesh_ranges(changing);
        auto allocated = full;
        const auto storage = stable.update(allocated);
        std::vector<std::uint32_t> drawn;
        draw_visible_mesh_ranges(allocated.ranges, identity, true, [&](auto first, auto count) {
            if (std::size_t(first) + count > storage.size()) std::abort();
            drawn.insert(drawn.end(),storage.begin()+first,storage.begin()+first+count);
        }, false);
        if (drawn != full.indices) return 12;
        // Capacity is bounded despite repeated group relocation/deletion.
        if (storage.size() > std::max<std::size_t>(131072, full.indices.size()*4)) return 13;
        if (step == 50) stable.clear();
    }
    // An edit inside one strip must not move another strip.
    StableSpatialIndices positions;
    SpatialMeshRanges strips;
    strips.keys = {{0,0},{1,0}};
    strips.indices = {0,1,2,3,4,5};
    strips.ranges = {{0,3},{3,3}};
    positions.update(strips);
    const auto unaffected = strips.ranges[1].first;
    strips.indices = {0,1,2,0,1,2,3,4,5};
    strips.ranges = {{0,6},{6,3}};
    positions.update(strips);
    if (strips.ranges[1].first != unaffected) return 14;
    strips = {}; positions.update(strips);
    camera = RoadCamera{};
    camera.world_height=30; camera.pitch=1.4; camera.allow_horizon=true;
    const auto landscape=camera_root_constants(camera,16.0/9.0);
    const auto normal=camera_root_constants(camera,16.0/9.0,true);
    camera.high_resolution=true;
    const auto extended=camera_root_constants(camera,16.0/9.0,true);
    if (camera_root_constants(camera,16.0/9.0)!=landscape) return 23;
    // Forward building beyond the old near-camera 1km clip must be retained;
    // the back of the camera and horizontal field of view remain culled.
    bool gained=false;
    for(int z=-3500;z<=3500;z+=100) {
        const auto b=box(-5,0,static_cast<float>(z),10);
        gained |= !mesh_range_visible(b,normal) && mesh_range_visible(b,extended);
    }
    if (!gained || camera.detail_distance_scale()!=4.0) return 15;
    camera.high_resolution=false;
    if (camera_root_constants(camera,16.0/9.0,true)!=normal) return 16;
    // Elevated vegetation at shallow pitch is tested as an XYZ volume, not as
    // a base point projected onto y=0. The actual camera matrix retains the
    // 300 m hilltop in front while rejecting volumes behind and far sideways.
    camera = RoadCamera{};
    camera.world_height = 1'200.0;
    camera.target_height = 0.0;
    camera.pitch = 1.30;
    camera.yaw = 0.0;
    camera.allow_horizon = true;
    camera.projection = CameraProjection::Perspective;
    const auto shallow = camera_root_constants(camera,16.0/9.0,false);
    double ray_origin[3]{},ray_direction[3]{};
    camera.screen_ray(960.0,1070.0,1920U,1080U,ray_origin,ray_direction);
    const double elevated_t = (300.0 - ray_origin[1]) / ray_direction[1];
    const float elevated_x = static_cast<float>(ray_origin[0] + ray_direction[0] * elevated_t);
    const float elevated_z = static_cast<float>(ray_origin[2] + ray_direction[2] * elevated_t);
    const MeshVisibilityRange hilltop{0U,3U,{elevated_x-16.0F,300.0F,elevated_z-16.0F},
        {elevated_x+16.0F,332.0F,elevated_z+16.0F}};
    const MeshVisibilityRange behind{0U,3U,
        {static_cast<float>(ray_origin[0]-ray_direction[0]*500.0-16.0),
         static_cast<float>(ray_origin[1]-ray_direction[1]*500.0),
         static_cast<float>(ray_origin[2]-ray_direction[2]*500.0-16.0)},
        {static_cast<float>(ray_origin[0]-ray_direction[0]*500.0+16.0),
         static_cast<float>(ray_origin[1]-ray_direction[1]*500.0+32.0),
         static_cast<float>(ray_origin[2]-ray_direction[2]*500.0+16.0)}};
    const MeshVisibilityRange side_volume{0U,3U,{99'984.0F,300.0F,-16.0F},
        {100'016.0F,332.0F,16.0F}};
    const auto old_ground = metro_camera_ground_footprint(camera,1920U,1080U,0.0,true);
    double ground_orientation=0.0;
    for(std::size_t i=0;i<old_ground.corners.size();++i) {
        const auto& a=old_ground.corners[i];const auto& b=old_ground.corners[(i+1)%4];
        ground_orientation+=a.x*b.y-a.y*b.x;
    }
    const auto old_ground_keeps=[&](double x,double z) {
        const double sign=ground_orientation>=0?1.0:-1.0;
        for(std::size_t i=0;i<old_ground.corners.size();++i) {
            const auto& a=old_ground.corners[i];const auto& b=old_ground.corners[(i+1)%4];
            const double dx=b.x-a.x,dz=b.y-a.y;
            if(sign*(dx*(z-a.y)-dz*(x-a.x)) < -160.0*std::hypot(dx,dz))return false;
        }
        return true;
    };
    const bool hilltop_visible=mesh_range_visible(hilltop,shallow);
    const bool behind_visible=mesh_range_visible(behind,shallow);
    const bool side_visible=mesh_range_visible(side_volume,shallow);
    const bool old_ground_kept_hilltop=old_ground.valid&&old_ground_keeps(elevated_x,elevated_z);
    if (!hilltop_visible || behind_visible || side_visible || old_ground_kept_hilltop) {
        std::cerr<<"shallow elevated cull hilltop="<<hilltop_visible<<" behind="<<behind_visible<<
            " side="<<side_visible<<" oldGround="<<old_ground_kept_hilltop<<
            " elevated="<<elevated_x<<','<<elevated_z<<" groundBounds="<<
            old_ground.bounds.minimum_x<<','<<old_ground.bounds.minimum_y<<".."<<
            old_ground.bounds.maximum_x<<','<<old_ground.bounds.maximum_y<<'\n';
        return 24;
    }
    std::cout << "mesh visibility and Hi-Res passed\n";
    camera=RoadCamera{};
    camera.world_height=100; camera.pitch=1.15; camera.allow_horizon=true;
    const std::array<double,3> focus{0,0,0};
    const auto photo=photo_focus_parameters(camera,focus,true);
    if (photo[0]<=0 || photo[1]!=1 || photo[2]!=1 ||
        photo_focus_parameters(camera,focus,false)!=std::array<float,3>{}) return 17;
    // Moving a subject sideways in the focal plane does not change view depth.
    const auto sideways_focus=photo_focus_parameters(camera,{30,0,0},true);
    if (std::abs(sideways_focus[0]-photo[0])>.001F) return 18;
    if (photo_focus_parameters(camera,{std::numeric_limits<double>::quiet_NaN(),0,0},true)!=std::array<float,3>{}) return 19;
    camera.projection=CameraProjection::Orthographic;
    if (photo_focus_parameters(camera,focus,true)!=std::array<float,3>{}) return 20;
    // Frozen pre-optimization reference; prepared planes must make exactly
    // the same decision for both color and depth-unclipped shadow passes.
    const auto reference_visible = [](const MeshVisibilityRange& bounds,
        const std::array<float,20>& c, bool depth) {
        for (int plane=0;plane<(depth?6:4);++plane) {
            const int row=plane/2; const double sign=plane%2==0?1.0:-1.0;
            std::array<double,4> e{};
            for(int axis=0;axis<4;++axis) e[axis]=(plane==4?0.0:c[12+axis])+sign*c[row*4+axis];
            double maximum=e[3];
            for(int axis=0;axis<3;++axis) {
                double value=e[axis]>=0?bounds.maximum[axis]:bounds.minimum[axis];
                if(axis==0)value-=c[16]; if(axis==2)value-=c[17];
                maximum+=value*e[axis];
            }
            const double margin=.1*(std::abs(e[0])+std::abs(e[1])+std::abs(e[2]))+1e-5;
            if(std::isfinite(maximum)&&maximum < -margin)return false;
        }
        return true;
    };
    for(int view=0;view<48;++view) {
        camera.projection=view%2?CameraProjection::Perspective:CameraProjection::Orthographic;
        camera.center_x=3840; camera.center_y=3072;
        camera.world_height=20+view*30; camera.pitch=.3+(view%10)*.12;
        camera.yaw=view*.3; camera.allow_horizon=true;
        auto constants=camera_root_constants(camera,16.0/9.0);
        // Include jittered color transforms used by the high-quality path.
        for(int axis=0;axis<4;++axis) constants[axis]+=.0007F*constants[12+axis];
        for(bool depth:{false,true}) {
            const MeshVisibilityFrustum prepared(constants,depth);
            for(int i=0;i<2000;++i) {
                const auto bounds=box(float((i*97)%12000-2000),float((i*17)%1000-100),
                    float((i*151)%10000-2000),float(i%120+1));
                if(prepared.visible(bounds)!=reference_visible(bounds,constants,depth))return 21;
            }
        }
    }
    RoadRenderMesh elevated;
    for(const auto position:std::array<std::array<float,3>,4>{{{-20,-40,60},{100,80,0},{0,200,-100},{500,0,40}}}) {
        RoadRenderVertex vertex{}; std::copy(position.begin(),position.end(),vertex.position);
        elevated.vertices.push_back(vertex);
    }
    const auto bounds=mesh_vertex_bounds(elevated.vertices);
    if(bounds.minimum!=std::array<float,3>{-20,-40,-100}||bounds.maximum!=std::array<float,3>{500,200,60})return 22;
    elevated.vertices.front().position[1]=std::numeric_limits<float>::quiet_NaN();
    if(!mesh_range_visible(mesh_vertex_bounds(elevated.vertices),identity))return 23;
    std::cout << "prepared frustum equivalence: 192000 bounds passed\n";
    // Production cascade matrices: nested coverage, light-space snapping,
    // stable scale steps, target elevation, and the shared depth ABI.
    for (double height : {10.0, 100.0, 600.0, 1400.0, 5000.0, 11000.0}) {
        for (float elevation : {.04F, .3F, .8F}) {
            camera=RoadCamera{};
            camera.center_x=3840; camera.center_y=-3072;
            camera.target_height=170; camera.world_height=height;
            const float horizontal=std::sqrt(1-elevation*elevation);
            const std::array<float,3> sun{horizontal*.6F,elevation,horizontal*.8F};
            const auto cascades=sun_shadow_cameras(camera,sun);
            for (std::size_t i=0;i<cascades.size();++i) {
                const auto& light=cascades[i];
                if (light.projection!=CameraProjection::Orthographic ||
                    light.target_height!=camera.target_height ||
                    (i>0 && std::abs(light.world_height/cascades[i-1].world_height-3)>1.e-8)) return 24;
                const auto constants=camera_root_constants(light,1.0);
                for (float value:constants) if(!std::isfinite(value))return 25;
                if(!mesh_range_visible(box(3839,169,-3073,2),constants))return 26;
                const auto rows=light.clip_rows(1.0);
                const double lightX=(rows[0]*light.center_x+rows[2]*light.center_y)*1024;
                const double lightY=(rows[4]*light.center_x+rows[6]*light.center_y-rows[7])*1024;
                if(std::abs(lightX-std::round(lightX))>1.e-6 ||
                    std::abs(lightY-std::round(lightY))>1.e-6)return 27;
                const double depthSlope=std::hypot(std::hypot(rows[8],rows[9]),rows[10]);
                if(std::abs(depthSlope*light.world_height*9.5-1)>1.e-6)return 28;
                // A point at 40% of an inner map must also be in its parent.
                if(i+1<cascades.size()) {
                    const float x=static_cast<float>(light.center_x+rows[0]*light.world_height*light.world_height*.20);
                    const float z=static_cast<float>(light.center_y+rows[2]*light.world_height*light.world_height*.20);
                    if(!mesh_range_visible(box(x,169,z,1),camera_root_constants(cascades[i+1],1.0)))return 29;
                }
            }
            camera.center_x=cascades[0].center_x;
            camera.center_y=cascades[0].center_y;
            const auto stable_cascades=sun_shadow_cameras(camera,sun);
            camera.center_x+=1.e-6;
            camera.center_y+=1.e-6;
            const auto shifted=sun_shadow_cameras(camera,sun);
            if(camera_root_constants(stable_cascades[0],1.0)!=camera_root_constants(shifted[0],1.0))return 30;
            // Repeated reconstruction from an already-snapped centre must be
            // bitwise idempotent; cache identity cannot depend on cancelled
            // low bits from the original view coordinate.
            camera.center_x=stable_cascades[0].center_x;
            camera.center_y=stable_cascades[0].center_y;
            const auto resnapped=sun_shadow_cameras(camera,sun);
            if(camera_root_constants(stable_cascades[0],1.0)!=
                camera_root_constants(resnapped[0],1.0))return 38;
        }
    }
    // Diagnostic coarse grid: target movement inside a quantization cell must
    // retain all cascade camera constants. Height displacement is <= half a
    // grid cell, but this is not a visual-equivalence or coverage proof.
    {
        RoadCamera view{}; view.center_x=0; view.center_y=0;
        view.world_height=145; view.target_height=0;
        const std::array<float,3> light{.6F,.8F,0.F};
        const auto initial=sun_shadow_cameras(view,light,128U,3.0,true);
        const double step=initial[0].world_height/128.0;
        view.target_height=step*.1;
        const auto within=sun_shadow_cameras(view,light,128U,3.0,true);
        for(std::size_t i=0;i<initial.size();++i) {
            if(camera_root_constants(initial[i],1.0)!=camera_root_constants(within[i],1.0))return 126;
            if(std::abs(within[i].target_height-view.target_height)>
                within[i].world_height/128.0*.5+1.e-9)return 127;
        }
        view.target_height=step*.6;
        const auto next=sun_shadow_cameras(view,light,128U,3.0,true);
        if(initial[0].target_height==next[0].target_height)return 128;
        if(std::abs(next[0].target_height-view.target_height)>step*.5+1.e-9)return 129;
    }
    {
        // Standard view (145 m): near/mid cascades keep moving casters, the
        // 1.35 m-texel outer cascade does not; disabling restores all three.
        RoadCamera view{};view.world_height=145;
        const auto cascades=sun_shadow_cameras(view,{.6F,.8F,0.F},2048U,3.0);
        const auto single=sun_shadow_cameras(view,{.6F,.8F,0.F},2048U,3.0,false,1U,1U);
        const auto pair=sun_shadow_cameras(view,{.6F,.8F,0.F},2048U,3.0,false,1U,2U);
        const auto extended_cascades=sun_shadow_cameras(view,{.6F,.8F,0.F},2048U,3.0,false,1U,3U,2.0,2.0);
        if(single[0].world_height!=cascades[2].world_height || pair[1].world_height!=cascades[2].world_height ||
            extended_cascades[2].world_height!=cascades[2].world_height*2.0 || extended_cascades[0].pitch<=cascades[0].pitch)return 7001;
        const unsigned resolutions[3]{2048U,1024U,1024U};
        for(unsigned c=0;c<3;++c)
            if(dynamic_shadow_cascade_allowed(true,cascades[c].world_height,resolutions[c])!=(c<2U) ||
                !dynamic_shadow_cascade_allowed(false,cascades[c].world_height,resolutions[c]))return 286;
        if(!dynamic_shadow_cascade_allowed(true,std::numeric_limits<double>::quiet_NaN(),1024U) ||
            !dynamic_shadow_cascade_allowed(true,600.0,0U))return 287;
    }
    {
        // Max keeps the exact near projection. Outside it the stable zoom
        // bands are conservative supersets and switch fewer times.
        std::array<double, 3> previous_legacy{}, previous_stable{};
        std::array<unsigned, 3> legacy_changes{}, stable_changes{};
        RoadCamera view{};
        const std::array<float, 3> sun{.6F,.8F,0.F};
        for (unsigned height = 40; height <= 3000; ++height) {
            view.world_height = height;
            const auto legacy = sun_shadow_cameras(view, sun, 512U, 3.0, true);
            const auto stable_cameras = sun_shadow_cameras(view, sun, 512U, 3.0, true, 1U, 3U, 1., 1., true);
            for (std::size_t i = 0; i < stable_cameras.size(); ++i) {
                const auto old_span = legacy[i].world_height;
                const auto new_span = stable_cameras[i].world_height;
                if (new_span < old_span || new_span > old_span * 1.267 ||
                    (i == 0 && camera_root_constants(stable_cameras[i],1.0) != camera_root_constants(legacy[i],1.0)))
                    return 7002;
                legacy_changes[i] += (old_span != previous_legacy[i]);
                stable_changes[i] += (new_span != previous_stable[i]);
                previous_legacy[i] = old_span;
                previous_stable[i] = new_span;
            }
        }
        if (stable_changes[1] >= legacy_changes[1] || stable_changes[2] >= legacy_changes[2]) return 7003;
    }
    // Verify phase on actual near/far viewport grids across XY and height
    // cell boundaries; arbitrary far ratios must expose fractional shifts.
    for(unsigned step:{16U,32U}) {
        constexpr unsigned map=2048U, far=1024U;
        const unsigned snap=map/step;
        if(!shadow_snap_preserves_texel_phase(4096U,4096U,8U) ||
            shadow_snap_preserves_texel_phase(4096U,3073U,8U) ||
            !coarse_shadow_snap_allowed(map,far,false,step) ||
            coarse_shadow_snap_allowed(map,1495U,false,step) ||
            coarse_shadow_snap_allowed(map,far,true,step) || coarse_shadow_snap_allowed(0U,0U,false,step) ||
            coarse_shadow_snap_allowed(map,far,false,0U) || coarse_shadow_snap_allowed(map,far,false,64U))return 177;
        RoadCamera view{};view.center_x=0;view.center_y=0;view.target_height=0;view.world_height=145;
        const std::array<float,3> sun{.6F,.8F,0.F};
        const auto initial=sun_shadow_cameras(view,sun,snap,3.0,true);
        const auto clip_at=[](const RoadCamera& c,unsigned row) {
            const auto m=camera_root_constants(c,1.0);
            return double(m[row])*(13.0-double(m[16])) + double(m[row+1])*7.0 +
                double(m[row+2])*(21.0-double(m[17])) + double(m[row+3]);
        };
        const auto delta=[&](const RoadCamera& a,const RoadCamera& b,unsigned row,unsigned size) {
            return (clip_at(b,row)-clip_at(a,row))*double(size)*.5;
        };
        bool moved_cell=false, noninteger_far=false;
        for(unsigned i=1U;i<=32U;++i) {
            auto moved=view;moved.center_x=double(i)*.8;moved.center_y=double(i)*.31;
            const auto next=sun_shadow_cameras(moved,sun,snap,3.0,true);
            for(std::size_t cascade=0;cascade<3U;++cascade)for(unsigned row: {0U,4U}) {
                const unsigned size=cascade==0U?map:far;
                const double d=delta(initial[cascade],next[cascade],row,size);
                if(std::abs(d)>.5)moved_cell=true;
                if(std::abs(d-std::round(d))>.03)return 178;
                if(cascade>0U) {
                    const double bad=delta(initial[cascade],next[cascade],row,1495U);
                    if(std::abs(bad-std::round(bad))>.03)noninteger_far=true;
                }
            }
        }
        if(!moved_cell || !noninteger_far)return 179;
        auto raised=view;raised.target_height=initial[2].world_height/snap*.6;
        const auto lifted=sun_shadow_cameras(raised,sun,snap,3.0,true);
        bool height_changed=false;
        for(std::size_t cascade=0;cascade<3U;++cascade) {
            height_changed |= initial[cascade].target_height!=lifted[cascade].target_height;
            const unsigned size=cascade==0U?map:far;
            for(unsigned row: {0U,4U}) {
                const double d=delta(initial[cascade],lifted[cascade],row,size);
                if(std::abs(d-std::round(d))>.03)return 180;
            }
        }
        if(!height_changed)return 181;
    }
    camera.world_height=std::numeric_limits<double>::quiet_NaN();
    camera.center_x=std::numeric_limits<double>::infinity();
    camera.target_height=std::numeric_limits<double>::quiet_NaN();
    for(const auto& light:sun_shadow_cameras(camera,{.6F,.8F,0.F},0))
        for(float value:camera_root_constants(light,1.0))if(!std::isfinite(value))return 31;
    std::cout << "cascaded sun coverage, metric depth and texel stability passed\n";
    RoadRenderMesh authored;
    authored.vertices.resize(8);
    authored.structural_values={0,254,30,31,50,52,2,255};
    if(authored_surface_tags(authored)!=std::vector<std::uint8_t>{254,254,30,31,50,52,254,254})return 32;
    authored.structural_values.pop_back();
    if(authored_surface_tags(authored)!=std::vector<std::uint8_t>(8,254))return 33;
    bool marker_present=true;
    const auto without_marker=authored_surface_tags(authored,industrial_smoke_marker,&marker_present);
    if(marker_present || without_marker!=std::vector<std::uint8_t>(8,254))return 41;
    authored.vertices[6].asset_material=industrial_smoke_marker;
    const auto with_marker=authored_surface_tags(authored,industrial_smoke_marker,&marker_present);
    if(!marker_present || with_marker!=std::vector<std::uint8_t>(8,254))return 42;
    {
        RoadRenderMesh pane;
        pane.vertices.resize(3);
        pane.vertices[0].position[0]=0; pane.vertices[0].position[1]=0;
        pane.vertices[1].position[0]=1; pane.vertices[1].position[1]=0;
        pane.vertices[2].position[0]=0; pane.vertices[2].position[1]=1;
        pane.indices={0,1,2};
        const auto pane_ranges=[&] { return transparent_mesh_ranges(pane,pane.indices,[](auto){return true;}); };
        if(pane_ranges().size()!=1 || !pane_ranges()[0].glass_cull_safe)return 182;
        for(auto material : {0x08000000U,0x57495245U,0x534d4b45U,0x46495210U,0x46495211U,0x46495212U}) {
            pane.vertices[1].asset_material=material;
            if(pane_ranges().empty() || pane_ranges()[0].glass_cull_safe)return 183;
        }
        pane.vertices[1].asset_material=0;
        // An invalid vertex must never result in a range marked safe.
        pane.vertices[1].position[0]=std::numeric_limits<float>::infinity();
        for(const auto& range:pane_ranges()) if(range.glass_cull_safe)return 184;
    }
    {
        // Compare the exact per-slot selection for varied cameras and boxes,
        // including partial blocks, unsafe children and invalid bounds.
        std::mt19937 rng(7291);
        std::uniform_real_distribution<float> coord(-4.F,4.F), extent(0.F,1.F);
        std::vector<MeshVisibilityRange> glass_test_ranges(401);
        for (auto& r:glass_test_ranges) {
            r.glass_cull_safe=true;
            for (unsigned a=0;a<3;++a) { r.minimum[a]=coord(rng); r.maximum[a]=r.minimum[a]+extent(rng); }
        }
        for (unsigned scenario=0;scenario<7;++scenario) {
            auto input=glass_test_ranges;
            // Exercise whole inside/outside blocks, boundary crossings and tail.
            if (scenario<3) for (std::size_t i=0;i<128;++i) {
                const float x=scenario==0 ? 0.F : (scenario==1 ? 10.F : .99F);
                input[i].minimum={x,0.F,.2F}; input[i].maximum={x+.02F,.02F,.22F};
            }
            if (scenario==3) input[3].glass_cull_safe=false;
            if (scenario==4) input[4].minimum[0]=std::numeric_limits<float>::quiet_NaN();
            if (scenario==5) input[129].maximum[1]=std::numeric_limits<float>::infinity();
            if (scenario==6) input.back().minimum[2]=input.back().maximum[2]+1.F;
            const auto blocks=glass_range_blocks(input);
            if (blocks.size()!=4 || blocks.back().count!=17) return 185;
            for (unsigned block_camera=0;block_camera<8;++block_camera) {
                std::array<float,20> c{};
                c[0]=1.F; c[5]=1.F; c[10]=1.F; c[15]=1.F;
                c[16]=float(int(block_camera%4)-2)*.35F; c[17]=float(int(block_camera/4))*.2F;
                const MeshVisibilityFrustum frustum(c,true);
                for (const auto& block:blocks) {
                    const auto classification=glass_block_visibility(block,frustum);
                    if (block_camera==0 && block.first==0 && scenario==0 && classification!=GlassBlockVisibility::inside) return 188;
                    if (block_camera==0 && block.first==0 && scenario==1 && classification!=GlassBlockVisibility::outside) return 189;
                    for (std::size_t i=block.first;i<block.first+block.count;++i) {
                        const auto& r=input[i];
                        const bool flat=!r.glass_cull_safe || frustum.visible(r);
                        const bool hierarchical=!r.glass_cull_safe ||
                            classification==GlassBlockVisibility::inside ||
                            (classification==GlassBlockVisibility::partial && frustum.visible(r));
                        if (flat!=hierarchical) return 186;
                    }
                }
            }
            if (scenario>=3 && glass_block_visibility(blocks[scenario==5 ? 1 : scenario==6 ? 3 : 0],
                MeshVisibilityFrustum(std::array<float,20>{}))!=GlassBlockVisibility::partial) return 187;
        }
    }
    {
        std::vector<MeshVisibilityRange> far_glass_ranges(3);
        for (std::size_t far_glass_i=0;far_glass_i<far_glass_ranges.size();++far_glass_i) {
            far_glass_ranges[far_glass_i].first=static_cast<std::uint32_t>(far_glass_i*6);
            far_glass_ranges[far_glass_i].count=6;
            far_glass_ranges[far_glass_i].glass_cull_safe=true;
            far_glass_ranges[far_glass_i].minimum={-2.F,1.F,4.F};
            far_glass_ranges[far_glass_i].maximum={3.F,5.F,9.F};
        }
        auto far_glass_block=glass_range_blocks(far_glass_ranges).front();
        const auto far_glass_span=glass_block_contiguous_range(far_glass_block,far_glass_ranges,18);
        if (!far_glass_span || far_glass_span->first!=0 || far_glass_span->count!=18) return 190;
        auto far_glass_gap=far_glass_ranges; far_glass_gap[1].first=7;
        if (glass_block_contiguous_range(glass_range_blocks(far_glass_gap).front(),far_glass_gap,18)) return 191;
        auto far_glass_descending=far_glass_ranges; far_glass_descending[0].first=9; far_glass_descending[1].first=3;
        if (glass_block_contiguous_range(glass_range_blocks(far_glass_descending).front(),far_glass_descending,18)) return 192;
        auto far_glass_unsafe=far_glass_ranges; far_glass_unsafe[1].glass_cull_safe=false;
        if (glass_block_contiguous_range(glass_range_blocks(far_glass_unsafe).front(),far_glass_unsafe,18)) return 193;
        if (glass_block_contiguous_range(far_glass_block,far_glass_ranges,17)) return 194;
        GlassRangeBlock far_glass_empty;
        if (glass_block_contiguous_range(far_glass_empty,far_glass_ranges,18) || glass_block_min_depth(far_glass_empty,0,0,std::array<float,4>{})) return 195;
        const std::array<float,4> far_glass_row{2.F,-3.F,4.F,7.F};
        const auto far_glass_depth=glass_block_min_depth(far_glass_block,10.0,20.0,far_glass_row);
        double far_glass_expected=std::numeric_limits<double>::infinity();
        for (unsigned far_glass_corner=0;far_glass_corner<8;++far_glass_corner) {
            const double far_glass_x=(far_glass_corner&1 ? 3.0 : -2.0)-10.0;
            const double far_glass_y=far_glass_corner&2 ? 5.0 : 1.0;
            const double far_glass_z=(far_glass_corner&4 ? 9.0 : 4.0)-20.0;
            far_glass_expected=std::min(far_glass_expected,2*far_glass_x-3*far_glass_y+4*far_glass_z+7);
        }
        if (!far_glass_depth || *far_glass_depth!=far_glass_expected) return 196;
        far_glass_block.valid_bounds=false;
        if (glass_block_min_depth(far_glass_block,0,0,far_glass_row) || glass_block_contiguous_range(far_glass_block,far_glass_ranges,18)) return 197;
    }
    {
        std::mt19937 bulk_proof_rng(9182);
        std::uniform_real_distribution<float> bulk_proof_coord(-1.e12F,1.e12F);
        std::uniform_real_distribution<float> bulk_proof_coeff(-1.e6F,1.e6F);
        std::uniform_real_distribution<double> bulk_proof_camera(-1.e12,1.e12);
        std::vector<MeshVisibilityRange> bulk_proof_ranges(glass_range_block_size);
        for (std::size_t bulk_proof_i=0;bulk_proof_i<bulk_proof_ranges.size();++bulk_proof_i) {
            auto& bulk_proof_range=bulk_proof_ranges[bulk_proof_i];
            bulk_proof_range.first=static_cast<std::uint32_t>(bulk_proof_i*3);
            bulk_proof_range.glass_cull_safe=true;
            for (unsigned bulk_proof_axis=0;bulk_proof_axis<3;++bulk_proof_axis) {
                const float bulk_proof_a=bulk_proof_coord(bulk_proof_rng), bulk_proof_b=bulk_proof_coord(bulk_proof_rng);
                bulk_proof_range.minimum[bulk_proof_axis]=std::min(bulk_proof_a,bulk_proof_b);
                bulk_proof_range.maximum[bulk_proof_axis]=std::max(bulk_proof_a,bulk_proof_b);
            }
        }
        const auto bulk_proof_block=glass_range_blocks(bulk_proof_ranges)[0];
        const std::array<float,4> bulk_proof_zero{};
        if (!bulk_proof_block.strictly_increasing_first || !glass_block_depth_proven(bulk_proof_block,0,0,bulk_proof_zero)) return 190;
        for (unsigned bulk_proof_sample=0;bulk_proof_sample<1000;++bulk_proof_sample) {
            const std::array<float,4> bulk_proof_row{bulk_proof_coeff(bulk_proof_rng),bulk_proof_coeff(bulk_proof_rng),
                bulk_proof_coeff(bulk_proof_rng),bulk_proof_coeff(bulk_proof_rng)};
            const double bulk_proof_cx=bulk_proof_camera(bulk_proof_rng), bulk_proof_cy=bulk_proof_camera(bulk_proof_rng);
            if (!glass_block_depth_proven(bulk_proof_block,bulk_proof_cx,bulk_proof_cy,bulk_proof_row)) return 191;
            for (const auto& bulk_proof_range:bulk_proof_ranges) {
                const double bulk_proof_x=(double(bulk_proof_range.minimum[0])+bulk_proof_range.maximum[0])*.5-bulk_proof_cx;
                const double bulk_proof_y=(double(bulk_proof_range.minimum[1])+bulk_proof_range.maximum[1])*.5;
                const double bulk_proof_z=(double(bulk_proof_range.minimum[2])+bulk_proof_range.maximum[2])*.5-bulk_proof_cy;
                if (!std::isfinite(bulk_proof_row[0]*bulk_proof_x+bulk_proof_row[1]*bulk_proof_y+
                    bulk_proof_row[2]*bulk_proof_z+bulk_proof_row[3])) return 192;
            }
        }
        for (double bulk_proof_bad:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),1.01e12,std::numeric_limits<double>::max()})
            if (glass_block_depth_proven(bulk_proof_block,bulk_proof_bad,0,bulk_proof_zero) ||
                glass_block_depth_proven(bulk_proof_block,0,bulk_proof_bad,bulk_proof_zero)) return 193;
        for (float bulk_proof_bad:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),1.01e6F,std::numeric_limits<float>::max()}) {
            for (unsigned bulk_proof_i=0;bulk_proof_i<4;++bulk_proof_i) {
                auto bulk_proof_row=bulk_proof_zero; bulk_proof_row[bulk_proof_i]=bulk_proof_bad;
                if (glass_block_depth_proven(bulk_proof_block,0,0,bulk_proof_row)) return 194;
            }
        }
        for (float bulk_proof_bad:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),1.01e12F,std::numeric_limits<float>::max()}) {
            auto bulk_proof_input=bulk_proof_ranges; bulk_proof_input[0].minimum[0]=bulk_proof_bad;
            if (glass_block_depth_proven(glass_range_blocks(bulk_proof_input)[0],0,0,bulk_proof_zero)) return 195;
        }
        auto bulk_proof_input=bulk_proof_ranges;
        bulk_proof_input[0].minimum[0]=bulk_proof_input[0].maximum[0]=1.01e12F;
        if (glass_block_depth_proven(glass_range_blocks(bulk_proof_input)[0],0,0,bulk_proof_zero)) return 199;
        const std::array<float,4> bulk_proof_boundary{1.e6F,-1.e6F,1.e6F,-1.e6F};
        if (!glass_block_depth_proven(bulk_proof_block,1.e12,-1.e12,bulk_proof_boundary)) return 200;
        bulk_proof_input=bulk_proof_ranges; bulk_proof_input[1].first=bulk_proof_input[0].first;
        const auto bulk_proof_duplicate=glass_range_blocks(bulk_proof_input)[0];
        if (bulk_proof_duplicate.strictly_increasing_first || !glass_block_depth_proven(bulk_proof_duplicate,0,0,bulk_proof_zero)) return 196;
        bulk_proof_input=bulk_proof_ranges; bulk_proof_input[2].first=bulk_proof_input[1].first-1U;
        if (glass_range_blocks(bulk_proof_input)[0].strictly_increasing_first) return 201;
        bulk_proof_input=bulk_proof_ranges; bulk_proof_input[3].glass_cull_safe=false;
        if (glass_block_depth_proven(glass_range_blocks(bulk_proof_input)[0],0,0,bulk_proof_zero)) return 197;
        bulk_proof_input=bulk_proof_ranges; bulk_proof_input[3].minimum[1]=bulk_proof_input[3].maximum[1]+1.e12F;
        if (glass_block_depth_proven(glass_range_blocks(bulk_proof_input)[0],0,0,bulk_proof_zero)) return 198;
        auto bulk_proof_empty=bulk_proof_block; bulk_proof_empty.count=0;
        if (glass_block_depth_proven(bulk_proof_empty,0,0,bulk_proof_zero)) return 202;
    }

}
