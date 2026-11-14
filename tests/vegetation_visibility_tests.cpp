#include "engine/graphics/vegetation_visibility.h"
#include "engine/graphics/forest_impostor.h"
#include "engine/graphics/vegetation_facility_exclusion.h"
#include "engine/graphics/road_render.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

namespace {
using namespace metroplex::graphics;

void require(bool value,const char* message) {
    if(!value) throw std::runtime_error(message);
}

std::vector<TerrainVegetationInstance> brute_force(
    std::span<const TerrainVegetationInstance> source,const MeshVisibilityFrustum& frustum,
    double camera_x,double camera_z,double minimum_distance,double maximum_distance,
    double radius,double height) {
    std::vector<TerrainVegetationInstance> result;
    for(const auto& instance:source) {
        const double distance=std::hypot(static_cast<double>(instance.position[0])-camera_x,
            static_cast<double>(instance.position[2])-camera_z);
        if(frustum.visible(vegetation_instance_bounds(instance,radius,height))&&
            distance>=minimum_distance&&distance<=maximum_distance)
            result.push_back(instance);
    }
    return result;
}

void require_same(const std::vector<TerrainVegetationInstance>& expected,
    const std::vector<TerrainVegetationInstance>& actual) {
    require(expected.size()==actual.size(),"visible count differs from brute force");
    for(std::size_t index=0U;index<expected.size();++index) {
        require(expected[index].stable_id==actual[index].stable_id,"source order/id changed");
        for(std::size_t axis=0U;axis<3U;++axis)
            require(expected[index].position[axis]==actual[index].position[axis],
                "visible position changed");
    }
}
}

int main() {
    try {
        {
            // A real species mesh with a constant leaf texture isolates the
            // rasterized coverage from the source image and driver.
            const auto tree = build_terrain_tree_mid_prototype(0);
            const auto profile = forest_billboard_profile(0);
            const std::array leaf{std::byte{54},std::byte{105},std::byte{26},std::byte{255}};
            const auto side = bake_forest_impostor(tree,profile,0,0,leaf,1,true);
            const auto top = bake_forest_impostor(tree,profile,0,2,leaf,1,true);
            require(side.size()==forest_impostor_mips && side!=top,
                "bake lost view-dependent coverage or a mip");
            for (const auto& image : {&side,&top}) {
                unsigned covered = 0;
                for (std::size_t i = 3; i < image->front().size(); i += 4)
                    covered += std::to_integer<unsigned>(image->front()[i]);
                const auto terminal = std::to_integer<unsigned>(image->back()[3]);
                const auto pixels = forest_impostor_size * forest_impostor_size;
                require(terminal>0 && terminal<255 &&
                    std::abs(static_cast<double>(covered)/pixels-terminal)<=.51,
                    "forest impostor lost silhouette coverage during mip filtering");
            }
        }
        {
            // An old GPU tile may remain active while the filtered replacement
            // uploads. Only trees in the restored, rotated site disappear.
            constexpr double angle=.7;
            const metroplex::building::ParcelFootprint site{128.,128.,20.,100.,angle};
            const double c=std::cos(angle),s=std::sin(angle);
            const auto at=[&](double x,double z) {
                TerrainVegetationInstance tree{};
                tree.position[0]=static_cast<float>(site.center_x+x*c-z*s);
                tree.position[2]=static_cast<float>(site.center_z+x*s+z*c);
                return tree;
            };
            const std::array trees{at(0.,0.),at(0.,72.),at(32.,0.),
                at(23.,0.),at(-80.,40.),at(0.,-55.)};
            PreparedVegetationTile tile;
            tile.packed_instances.assign(trees.begin(),trees.end());
            tile.packed_instances.push_back(at(35.,0.)); // old stand overlaps site
            tile.packed_instances.push_back(at(140.,0.));
            tile.instances[0]=std::span<const TerrainVegetationInstance>(tile.packed_instances).first(trees.size());
            tile.instances[vegetation_stand_variant]=std::span<const TerrainVegetationInstance>(tile.packed_instances)
                .subspan(trees.size());
            const auto drawn=[&](const VegetationTileExclusionMask& mask,std::size_t variant) {
                std::vector<std::size_t> result;
                const auto count=tile.instances[variant].size();
                // Multiple small visibility chunks exercise intersection with
                // cached runs, including a run spanning a chunk boundary.
                for(std::size_t first=0;first<count;first+=2U)
                    for_each_vegetation_allowed_range(&mask,variant,first,std::min<std::size_t>(2U,count-first),
                        [&](std::size_t begin,std::size_t length) {
                            for(std::size_t i=begin;i<begin+length;++i) result.push_back(i);
                        });
                return result;
            };
            const auto exclusions=vegetation_facility_exclusions(std::span(&site,1U));
            const auto restored=vegetation_tile_exclusion_mask(tile,exclusions);
            require(restored.restricted && drawn(restored,0U)==std::vector<std::size_t>{1U,2U,4U},
                "rotated restored facility did not protect its site or preserve outside trees");
            require(drawn(restored,vegetation_stand_variant)==std::vector<std::size_t>{1U},
                "old stand overlapping the site remained visible or removed a distant stand");
            const metroplex::building::ParcelFootprint whole_tile{128.,128.,1024.,1024.,angle};
            const auto all_sites=vegetation_facility_exclusions(std::span(&whole_tile,1U));
            const auto all=vegetation_tile_exclusion_mask(tile,all_sites);
            require(all.restricted && drawn(all,0U).empty() && drawn(all,vegetation_stand_variant).empty(),
                "fully covered old tile still produced draws");
            const auto removed=vegetation_tile_exclusion_mask(tile,{});
            require(!removed.restricted && drawn(removed,0U)==std::vector<std::size_t>{0U,1U,2U,3U,4U,5U},
                "facility removal did not restore the old tile's trees");
        }
        {
            // Conservative range selection may overdraw a boundary, but must
            // never reject any shader-selected source, including partial readiness.
            for(unsigned mask=1U;mask<8U;++mask) for(unsigned lod=0U;lod<3U;++lod)
            for(double scale:{.5,1.0,2.0}) for(double center:{0.,650.,800.,950.,2200.,2600.,3000.,4000.}) {
                std::array<TerrainVegetationInstance,5> trees{};
                for(unsigned i=0;i<trees.size();++i) {
                    trees[i].position[0]=static_cast<float>(center*scale+(static_cast<int>(i)-2)*16.0);
                    trees[i].position[2]=static_cast<float>(i)*3.0F;
                    trees[i].land_cover=5U|(lod<<8U)|(mask<<16U);
                }
                const auto chunk=vegetation_visibility_chunks(trees,4.85,10.5,trees.size()).front();
                const bool range=vegetation_chunk_has_colour_owner(chunk,lod,0.,0.,scale);
                for(const auto& tree:trees) {
                    const float distance2=tree.position[0]*tree.position[0]+tree.position[2]*tree.position[2];
                    require(range || !vegetation_resident_instance_selected(vegetation_resident_colour_marker,
                        distance2,tree.land_cover,static_cast<float>(scale)),
                        "CPU draw rejection removed a ready shader-selected tree");
                }
            }
            TerrainVegetationInstance tree{};tree.position[0]=4000;tree.land_cover=5U|(7U<<16U);
            auto chunk=vegetation_visibility_chunks(std::span(&tree,1),4.85,10.5).front();
            require(!vegetation_chunk_has_colour_owner(chunk,0U,0.,0.,1.),
                "distant duplicate Near prototype still reaches the GPU");
            chunk.readiness_masks=1U<<1U;
            require(vegetation_chunk_has_colour_owner(chunk,0U,0.,0.,1.),
                "only-ready Near source lost its distant representation");
            RoadCamera overhead{};overhead.center_x=4000.;overhead.center_y=0.;
            overhead.target_height=0.;overhead.pitch=1.5;overhead.world_height=4000.;overhead.distance=4000.;
            overhead.projection=CameraProjection::Perspective;
            const double pixels=vegetation_chunk_projected_pixels(chunk,overhead,1080U);
            require(pixels<12.0 && vegetation_chunk_projected_pixels(chunk,overhead,2160U)>pixels*1.99,
                "overhead pixel LOD ignored altitude or framebuffer resolution");
            overhead.vertical_fov*=.5;
            require(vegetation_chunk_projected_pixels(chunk,overhead,1080U)>pixels,
                "pixel LOD ignored the camera lens");
            RoadCamera zoomed_out=overhead;
            zoomed_out.world_height=25'000.0;
            RoadCamera zoomed_in=overhead;
            zoomed_in.world_height=1600.0;
            const VegetationDrawCoverage distant(camera_root_constants(zoomed_out,16.0/9.0),1080U);
            const VegetationDrawCoverage returned(camera_root_constants(zoomed_in,16.0/9.0),1080U);
            require(distant.projected_pixels(chunk.bounds,10.5)<=vegetation_canopy_fade_start_pixels &&
                returned.projected_pixels(chunk.bounds,10.5)>vegetation_canopy_fade_end_pixels,
                "the same resident crown must return from canopy coverage after a zoom");
            require(distant.projected_pixels(chunk.bounds,48.0)>vegetation_canopy_fade_start_pixels,
                "crown culling incorrectly removed a resolved stand canopy");
            const TerrainVegetationTileId focus{-3,2};
            const auto storage=terrain_vegetation_residency_bounds(focus);
            require(storage.maximum_x-storage.minimum_x==17.0*terrain_vegetation_tile_size &&
                storage.maximum_y-storage.minimum_y==17.0*terrain_vegetation_tile_size &&
                focus.x*terrain_vegetation_tile_size-storage.minimum_x>=vegetation_canopy_distance_end &&
                storage.maximum_y-(focus.z+1.0)*terrain_vegetation_tile_size>=vegetation_canopy_distance_end,
                "fixed forest storage exceeded its window or clipped the live canopy radius");
            for(unsigned lod=0U;lod<3U;++lod) {
                for(double size:{100.,64.,40.,24.,16.,12.,std::numeric_limits<double>::infinity()}) {
                    const auto selected=vegetation_screen_lod(size,lod);
                    require(selected.geometry_lod==lod && selected.plane_weight==0U,
                        "readable crown changed its existing source geometry or coverage");
                }
                unsigned previous_weight=0U;
                for(double size:{12.,11.,10.,9.,8.,6.}) {
                    const auto selected=vegetation_screen_lod(size,lod);
                    require(selected.geometry_lod==lod && selected.plane_weight>=previous_weight,
                        "small-crown transition changed its source or reversed with distance");
                    previous_weight=selected.plane_weight;
                }
                require(vegetation_screen_lod(10.,lod).plane_weight>0U &&
                    vegetation_screen_lod(10.,lod).plane_weight<255U &&
                    vegetation_screen_lod(8.,lod).plane_weight==255U,
                    "small crowns failed to transfer coverage to the silhouette");
            }
        }
        {
            std::array<TerrainVegetationInstance,7U> trees{};
            for(std::size_t i=0;i<trees.size();++i) {
                trees[i].position[0]=5000.0F+static_cast<float>(i);
                trees[i].land_cover=i<3U?(1U<<19U):0U;
            }
            const auto chunks=vegetation_visibility_chunks(trees,4.85,10.5,64U);
            require(chunks.size()==2U && chunks[0].count==3U && chunks[1].count==4U &&
                chunks[0].all_stand_members && !chunks[1].all_stand_members,
                "small mixed species range failed to split stand members from fallback");
            require(vegetation_chunk_tree_pixels(chunks[0],0.0,0.0,1080U,.733,1000.0,true)<6.0 &&
                vegetation_chunk_tree_pixels(chunks[0],4900.0,0.0,1080U,.733,1000.0,true)>6.0 &&
                vegetation_chunk_tree_pixels(chunks[0],0.0,0.0,1080U,.733,1000.0,false)>6.0,
                "tiny tier did not honor projection and conservative nearest distance");
            auto boundary=chunks[0];
            boundary.center_minimum={3440.0F,0.0F};boundary.center_maximum=boundary.center_minimum;
            require(!vegetation_stand_chunk_replaced(boundary,0.0,0.0,1.0),
                "stand members culled at inclusive handoff boundary");
            boundary.center_minimum[0]=3441.0F;boundary.center_maximum=boundary.center_minimum;
            require(vegetation_stand_chunk_replaced(boundary,0.0,0.0,1.0) &&
                !vegetation_stand_chunk_replaced(boundary,0.0,0.0,2.0),
                "stand member culling lost its distance scale");
            require(vegetation_stand_chunk_replaced(chunks[0],0.0,0.0,1.0) &&
                !vegetation_stand_chunk_replaced(chunks[1],0.0,0.0,1.0) &&
                !vegetation_stand_chunk_replaced(chunks[0],0.0,0.0,2.0),
                "distant stand member range did not honor readiness or scale");
        }
        using namespace metroplex::graphics;
        std::vector<TerrainVegetationInstance> instances;
        instances.reserve(8192U);
        std::mt19937 random{0x7e91U};
        std::uniform_real_distribution<float> jitter{-3.0F,3.0F};
        for(std::size_t index=0U;index<8192U;++index) {
            // Contiguous groups are spatial, matching resident tile assembly;
            // negative coordinates and large elevation exercise camera-relative bounds.
            const auto group=index/256U;
            TerrainVegetationInstance instance{};
            instance.position[0]=static_cast<float>(static_cast<int>(group%8U)-4)*720.0F+
                static_cast<float>(index%16U)*18.0F+jitter(random);
            instance.position[2]=static_cast<float>(static_cast<int>(group/8U)-2)*840.0F+
                static_cast<float>((index/16U)%16U)*18.0F+jitter(random);
            instance.position[1]=static_cast<float>((index*73U)%1300U)-120.0F;
            instance.scale=.55F+static_cast<float>((index*17U)%130U)/100.0F;
            instance.stable_id=0x100000000ULL+index;
            instances.push_back(instance);
        }
        constexpr double radius=3.85;
        constexpr double height=10.5;
        const auto chunks=vegetation_visibility_chunks(instances,radius,height);
        require(chunks.size()==32U,"unexpected chunk partition");
        for(const auto& chunk:chunks) {
            float expected_scale=0.0F;
            for(std::size_t i=chunk.first;i<chunk.first+chunk.count;++i)
                expected_scale=std::max(expected_scale,std::abs(instances[i].scale));
            require(chunk.maximum_scale==expected_scale&&chunk.has_shadow_owner,
                "shadow chunk lost its largest tree or raw-source fallback");
        }
        {
            // Entire duplicate chunks can be rejected without scanning their
            // instances per frame. A single Mid-only survivor must preserve
            // the mixed chunk for the shared shader's exact owner selection.
            std::array<TerrainVegetationInstance,4U> overlap{};
            for(auto& tree:overlap) {
                tree.scale=1.0F;
                tree.land_cover=4U|(1U<<8U)|(3U<<16U);
            }
            auto duplicate_chunks=vegetation_visibility_chunks(overlap,radius,height,4U);
            require(!duplicate_chunks.front().has_shadow_owner,
                "overlapping Mid chunk unnecessarily submitted duplicate shadows");
            overlap.back().land_cover=4U|(1U<<8U)|(2U<<16U);
            overlap.back().scale=2.5F;
            duplicate_chunks=vegetation_visibility_chunks(overlap,radius,height,4U);
            require(duplicate_chunks.front().has_shadow_owner&&
                duplicate_chunks.front().maximum_scale==2.5F,
                "missing Near result removed the remaining Mid shadow or undersized its projection");
        }

        for(unsigned camera_index=0U;camera_index<40U;++camera_index) {
            RoadCamera camera{};
            camera.center_x=-2600.0+static_cast<double>((camera_index*977U)%5600U);
            camera.center_y=-2100.0+static_cast<double>((camera_index*613U)%4700U);
            camera.target_height=-80.0+static_cast<double>((camera_index*89U)%900U);
            camera.world_height=180.0+static_cast<double>((camera_index*211U)%2600U);
            camera.distance=std::max(300.0,camera.world_height*1.45);
            camera.yaw=static_cast<double>(camera_index)*.413;
            camera.pitch=.28+static_cast<double>(camera_index%9U)*.105;
            camera.projection=camera_index%3U==0U?CameraProjection::Orthographic:
                CameraProjection::Perspective;
            const MeshVisibilityFrustum frustum(camera_root_constants(camera,1.777));
            for(const auto distances:std::array<std::array<double,2>,4>{
                std::array<double,2>{0.0,1110.0},
                std::array<double,2>{390.0,3160.0},
                std::array<double,2>{1840.0,12160.0},
                // Exact boundary values catch inclusive annulus regressions.
                std::array<double,2>{720.0,720.0}}) {
                const auto expected=brute_force(instances,frustum,camera.center_x,camera.center_y,
                    distances[0],distances[1],radius,height);
                const auto selected=visible_vegetation_instances(instances,chunks,frustum,
                    camera.center_x,camera.center_y,distances[0],distances[1],radius,height);
                require_same(expected,selected.instances);
            }
        }

        // An enclosing orthographic view proves the fast path actually bulk
        // copies chunks rather than merely reproducing brute force internally.
        RoadCamera enclosing{};
        enclosing.projection=CameraProjection::Orthographic;
        enclosing.world_height=20000.0;
        enclosing.distance=25000.0;
        enclosing.pitch=1.5707963267948966;
        const MeshVisibilityFrustum enclosing_frustum(camera_root_constants(enclosing,1.0));
        const auto bulk=visible_vegetation_instances(instances,chunks,enclosing_frustum,
            0.0,0.0,0.0,50000.0,radius,height);
        require_same(brute_force(instances,enclosing_frustum,0.0,0.0,0.0,50000.0,
            radius,height),bulk.instances);
        require(bulk.exact_tests<instances.size(),"no chunk was bulk accepted");
        std::vector<TerrainVegetationInstance> retained;
        const auto first_stats=append_visible_vegetation_instances(instances,chunks,
            enclosing_frustum,0.0,0.0,0.0,50000.0,radius,height,retained);
        const auto retained_capacity=retained.capacity();
        require_same(bulk.instances,retained);
        const auto second_stats=append_visible_vegetation_instances(instances,chunks,
            enclosing_frustum,0.0,0.0,0.0,50000.0,radius,height,retained);
        require(retained.capacity()==retained_capacity,"retained selection reallocated");
        require(first_stats.bulk_chunks+first_stats.rejected_chunks+
            first_stats.boundary_chunks==chunks.size(),"chunk diagnostics incomplete");
        require(first_stats.exact_tests==second_stats.exact_tests,
            "reused selection changed diagnostics");
        const auto light_constants=camera_root_constants(enclosing,1.0);
        const auto active_key=vegetation_shadow_visibility_key(light_constants,true);
        require(active_key==vegetation_shadow_visibility_key(light_constants,true),
            "stable light camera changed shadow key");
        require(active_key!=vegetation_shadow_visibility_key(light_constants,false),
            "active transition did not invalidate shadow key");
        auto moved_constants=light_constants;
        moved_constants[16]=std::nextafter(moved_constants[16],
            std::numeric_limits<float>::infinity());
        require(active_key!=vegetation_shadow_visibility_key(moved_constants,true),
            "quantized light-camera change did not invalidate shadow key");

        // Async readiness, not camera distance alone, owns the representation.
        // A missing desired ring must fall back without selecting two meshes.
        require(terrain_vegetation_ready_lod(100.0,0b001U)==0U,
            "ready Near was not selected");
        require(terrain_vegetation_ready_lod(100.0,0b110U)==1U,
            "missing Near did not fall back to Mid");
        require(terrain_vegetation_ready_lod(1200.0,0b101U)==2U,
            "Mid tie did not prefer cheaper Far fallback");
        require(terrain_vegetation_ready_lod(4000.0,0b011U)==1U,
            "missing Far did not fall back to Mid");
        require(terrain_vegetation_ready_lod(100.0,0U)==3U,
            "empty readiness unexpectedly selected an LOD");
        require(terrain_vegetation_ready_draw_mask(800.0,0b111U)==0b011U,
            "two-ready Near/Mid transition lost complementary pair");
        require(terrain_vegetation_ready_draw_mask(2600.0,0b111U)==0b110U,
            "two-ready Mid/Far transition lost complementary pair");
        require(terrain_vegetation_ready_draw_mask(800.0,0b101U)==0b001U,
            "missing Mid transition did not retain one fallback");
        require(terrain_vegetation_ready_draw_mask(800.0,0b110U)==0b010U,
            "missing Near transition did not retain Mid fallback");
        require(terrain_vegetation_ready_draw_mask(2600.0,0b010U)==0b010U,
            "missing Far transition clipped the only ready fallback");
        require(terrain_vegetation_ready_draw_mask(2600.0,0b101U)==0b100U,
            "missing Mid transition did not retain Far fallback");
        for(const double blend:{0.0,0.125,0.5,0.875,1.0})
        for(const double threshold:{0.5/65536.0,32767.5/65536.0,65535.5/65536.0}) {
            const bool finer=threshold>=blend;
            const bool coarser=threshold<blend;
            require(finer!=coarser,"complementary transition made a gap or duplicate");
        }
        for(const double distance:{0.0,799.9,800.0,2599.9,2600.0,12000.0}) {
            const std::uint8_t mask=0b111U;
            const auto selected=terrain_vegetation_ready_draw_mask(distance,mask);
            require(selected!=0U&&(selected&~mask)==0U&&std::popcount(selected)<=2,
                "rapid-move policy selected a missing or excessive LOD set");
        }
        return 0;
    } catch(const std::exception& exception) {
        std::cerr<<exception.what()<<'\n';
        return 1;
    }
}
