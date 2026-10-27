#include "engine/graphics/gpu_work_reduction.h"
#include "engine/graphics/empty_pass_policy.h"
#include "engine/graphics/terrain_material_cache.h"
#include "shaders/terrain_material_cache_layout.h"
#include "engine/graphics/contiguous_mesh_visibility.h"
#include "engine/graphics/continuous_water_visibility.h"
#include "engine/graphics/mesh_visibility.h"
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

int main() {
    using namespace metroplex::graphics;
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
    for (const auto projection : {CameraProjection::Perspective, CameraProjection::Orthographic}) {
        camera.projection = projection;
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
    // Verify phase on actual near/far viewport grids across XY and height
    // cell boundaries; arbitrary far ratios must expose fractional shifts.
    {
        constexpr unsigned map=2048U, far=1024U, snap=128U;
        if(!coarse_shadow_snap_allowed(map,far,false) ||
            coarse_shadow_snap_allowed(map,1495U,false) ||
            coarse_shadow_snap_allowed(map,far,true) || coarse_shadow_snap_allowed(0U,0U,false))return 177;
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
}
