#include "engine/graphics/terrain_render.h"
#include "engine/graphics/hachiyo_surface_mesh.h"
#include "engine/graphics/lake_reflection.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_edit.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

int main() {
    using namespace metroplex;
    {
        graphics::TerrainRenderMesh mesh;
        std::vector<std::uint8_t> visual;
        const auto triangle=[&](float x,float z,float height,float width,
            std::uint8_t kind,float depth,float delta=0.0F) {
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            for(const auto& p:std::array<std::array<float,3>,3>{{
                {{x,height,z}},{{x+width,height,z}},{{x,height+delta,z+width}}}}) {
                graphics::TerrainRenderVertex v{};
                std::copy(p.begin(),p.end(),v.position);v.water_depth=depth;
                mesh.vertices.push_back(v);visual.push_back(static_cast<std::uint8_t>(kind<<6U));
            }
            mesh.indices.insert(mesh.indices.end(),{first,first+1U,first+2U});
        };
        // A large earlier terrain triangle is outside the appended water range.
        triangle(-100,0,99.0F,200.0F,2U,1.0F);
        const auto begin=mesh.indices.size();
        triangle(0,0,123.023F,30.0F,2U,1.0F);
        triangle(30,0,123.023F,10.0F,2U,1.0F); // same plane accumulates
        triangle(100,0,123.043F,25.0F,2U,1.0F); // close but distinct lake
        triangle(300,0,40.0F,100.0F,1U,1.0F); // ocean
        triangle(500,0,50.0F,100.0F,3U,1.0F); // river
        triangle(700,0,60.0F,100.0F,2U,-1.0F); // dry
        triangle(900,0,70.0F,100.0F,2U,1.0F,.1F); // non-planar
        triangle(1100,0,std::numeric_limits<float>::quiet_NaN(),100.0F,2U,1.0F);
        triangle(1200,0,80.0F,0.0F,2U,1.0F); // degenerate
        mesh.indices.insert(mesh.indices.end(),{0xffffffffU,0U,1U});
        const auto lake=graphics::lake_reflection_plane(mesh,visual,begin);
        if(!lake.valid || std::abs(lake.height-123.023F)>.00001F ||
            std::abs(lake.area-500.0)>0.001 || lake.bounds.minimum_x!=0.0 ||
            lake.bounds.maximum_x!=40.0 || lake.bounds.minimum_y!=0.0 ||
            lake.bounds.maximum_y!=30.0) return 50;
        if(graphics::lake_reflection_plane(mesh,visual,mesh.indices.size()).valid ||
            graphics::lake_reflection_plane(mesh,std::span<const std::uint8_t>{},begin).valid)
            return 51;
        graphics::TerrainRenderMesh small;
        small.vertices.assign(mesh.vertices.begin()+3,mesh.vertices.begin()+6);
        small.vertices[1].position[0]=10.0F;small.vertices[2].position[2]=10.0F;
        small.indices={0,1,2};
        const std::array<std::uint8_t,3> lake_visual{128U,128U,128U};
        if(graphics::lake_reflection_plane(small,lake_visual,0).valid) return 52;
    }
    // The same RiverValley sample must not become wet just by switching LOD
    // thresholds or entering the resident hydrology window.
    for (int step = -20; step <= 40; ++step) {
        const float height = static_cast<float>(step) * .1F;
        const auto near = terrain::classify_water_sample(terrain::TerrainFixture::RiverValley, 0, height, 0, 32, 100);
        const auto far = terrain::classify_water_sample(terrain::TerrainFixture::RiverValley, 0, height, 1000000, 256, 100);
        if (near.water != far.water || near.type != far.type || near.surface_level != far.surface_level) return 8;
        if (near.water != (height <= 2.5F)) return 9;
    }
    // A saddle has wet opposite corners and a dry NE--SW diagonal. Water
    // must follow the rendered terrain triangles rather than bridge the dry
    // centre using the other diagonal.
    {
        terrain::TerrainConfig config;
        config.fixture = terrain::TerrainFixture::Coastal;
        config.generator_version = terrain::terrain_generator_current_version;
        config.resolution = 3U;
        config.sample_spacing = 1.0;
        terrain::TerrainHeightfield field(config);
        auto& page = field.ensure_resident({0,0});
        std::fill(page.heights.begin(), page.heights.end(), 4.0F);
        page.heights[0] = -2.0F;
        page.heights[4] = -2.0F;
        page.edited = true;
        ++page.version;
        field.notify_render_content_changed();
        graphics::WaterRenderPageCache water;
        water.upsert(field,{0,0},terrain::HydrologySnapshot{});
        const auto covers = [&](double x,double z) {
            for (const auto* rendered : water.pages()) {
                const auto& mesh=rendered->mesh;
                for(std::size_t i=0;i+2U<mesh.indices.size();i+=3U) {
                    const auto& a=mesh.vertices[mesh.indices[i]].position;
                    const auto& b=mesh.vertices[mesh.indices[i+1U]].position;
                    const auto& c=mesh.vertices[mesh.indices[i+2U]].position;
                    const auto side=[&](const auto& p,const auto& q) {
                        return (q[0]-p[0])*(z-p[2])-(q[2]-p[2])*(x-p[0]);
                    };
                    const double ab=side(a,b),bc=side(b,c),ca=side(c,a);
                    const double area=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
                    if(std::abs(area)>1e-8 && ((ab>=-1e-8 && bc>=-1e-8 && ca>=-1e-8) ||
                        (ab<=1e-8 && bc<=1e-8 && ca<=1e-8))) return true;
                }
            }
            return false;
        };
        // At (.1,.1) and (.9,.9) the ground is -0.8 m; (.2,.2)
        // and (.8,.8) are already +0.4 m above this zero-level sea.
        if (!covers(.1,.1) || !covers(.9,.9) || covers(.5,.5)) return 53;
    }
    {
        // Hachiyo renders water in the terrain mesh itself. A low railway
        // cut must remain ground until an edited channel reaches the river.
        terrain::TerrainConfig config;
        config.fixture=terrain::TerrainFixture::RiverValley;
        config.generator_version=terrain::terrain_generator_hachiyo_version;
        config.resolution=17U;config.sample_spacing=2.0;
        config.water_level=terrain::hachiyo_water_level;
        terrain::TerrainHeightfield field(config);
        const double z=3000.0,river=terrain::hachiyo_river_x(z),cut=river+300.0;
        terrain::TerrainBrush pit;
        pit.operation=terrain::TerrainEditOperation::Flatten;
        pit.center_x=cut;pit.center_z=z;pit.radius=8;pit.strength=1;
        pit.target_height=-5;pit.falloff=terrain::TerrainBrushFalloff::Constant;
        if (!terrain::apply_terrain_brush(field,pit).success ||
            field.sample_authored_surface(cut,z).water) return 54;
        const auto rendered_is_water = [&] {
            graphics::TerrainRenderMesh mesh;
            graphics::TerrainRenderVertex vertex;
            vertex.position[0]=static_cast<float>(cut);
            vertex.position[1]=field.sample_render_height(cut,z);
            vertex.position[2]=static_cast<float>(z);
            mesh.vertices.push_back(vertex);
            std::vector<std::uint8_t> visual(1U);
            graphics::HachiyoSurfaceMesh surface(mesh,visual,field);
            surface.set_height(0U,vertex.position[1]);
            if (!surface.wet(0U) && std::abs(mesh.vertices[0].position[1]-vertex.position[1])>.001F)
                throw std::runtime_error("dry Hachiyo ground was lifted to the water plane");
            return surface.wet(0U);
        };
        if (rendered_is_water()) return 55;
        terrain::TerrainBrush channel;
        channel.operation=terrain::TerrainEditOperation::Slope;
        channel.center_x=river;channel.center_z=z;channel.target_height=-5;
        channel.end_x=cut;channel.end_z=z;channel.end_height=-5;
        channel.radius=5;channel.inner_radius=5;channel.strength=1;
        channel.falloff=terrain::TerrainBrushFalloff::Constant;
        if (!terrain::apply_terrain_brush(field,channel).success ||
            !field.sample_authored_surface(cut,z).water || !rendered_is_water()) return 56;
    }
    // An unauthored sloped bed intersects the local river level away from
    // grid midpoints. The contour must follow heights, not binary wet flags.
    {
        terrain::TerrainConfig config;
        config.generator_version=terrain::terrain_generator_current_version;
        config.fixture=terrain::TerrainFixture::RiverValley;
        config.sample_spacing=4.0;
        config.resolution=9U;
        config.water_level=0;
        terrain::TerrainHeightfield field(config);
        auto& page=field.ensure_resident({0,0});
        for(unsigned z=0;z<page.resolution;++z)
            for(unsigned x=0;x<page.resolution;++x)
                page.heights[z*page.resolution+x]=float(x)*2.8F-3.2F;
        ++page.version;
        graphics::WaterRenderPageCache water;
        (void)water.rebuild_resident(field,terrain::HydrologySnapshot{});
        const float expected_level=terrain::classify_water_sample(field,8,4,
            field.sample_render_height(8,4),0,32,2).surface_level;
        bool checked=false;
        for(const auto* rendered:water.pages()) for(const auto& vertex:rendered->mesh.vertices) {
            if(vertex.position[2]<4 || vertex.position[2]>28 ||
                vertex.position[0]<=8 || vertex.position[0]>=12) continue;
            checked=true;
            if(std::abs(vertex.position[0]-(expected_level+3.2F)/.7F)>.002F) {
                std::cerr<<"sloped shore: "<<vertex.position[0]<<", "<<vertex.position[1]<<", "<<vertex.position[2]<<"\n";
                return 19;
            }
            if(std::abs(vertex.position[1]-expected_level)>.002F) return 20;
        }
        if(!checked) return 21;
    }
    std::size_t wet_cases=0,dry_cases=0;
    bool saw_smoothed_shoreline=false;
    bool checked_shared_page_seam=false;
    double reference_ms=0,streamed_ms=0;
    for (const auto version : {terrain::terrain_generator_current_version,
        terrain::terrain_generator_blueprint_version,
        terrain::terrain_generator_hachiyo_version}) {
        for (double spacing : {1.0,4.0,8.0}) for (int location=0;location<6;++location) {
            terrain::TerrainConfig config;
            config.generator_version=version;
            config.fixture=terrain::TerrainFixture::RiverValley;
            config.sample_spacing=spacing;
            config.water_level=terrain::hachiyo_water_level;
            terrain::TerrainHeightfield field(config);
            const double z=location%2?3000.0:700.0;
            const double x=location<2?terrain::hachiyo_river_x(z):
                location<4?terrain::hachiyo_coast_x(z):3840.0;
            const auto coord=field.page_coord(x,z);
            std::vector<terrain::TerrainPageCoord> halo;
            for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
                halo.push_back({coord.x+dx,coord.z+dz});
                field.ensure_resident(halo.back());
            }
            graphics::WaterRenderPageCache reference,streamed;
            for(int edit=0;edit<3;++edit) {
                if(edit!=0) {
                    const auto result=terrain::apply_terrain_brush(field,
                        {terrain::TerrainEditOperation::Flatten,x,z,spacing*3,1.0,
                            edit==1?8.0:-12.0,terrain::TerrainBrushFalloff::Constant});
                    if(!result.success)return 1;
                }
                auto start=std::chrono::steady_clock::now();
                const auto hydro=terrain::HydrologySnapshot::build(field,halo);
                reference.upsert(field,coord,hydro);
                reference_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                start=std::chrono::steady_clock::now();
                streamed.upsert_streamed(field,coord,halo);
                streamed_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                if(reference.pages().size()!=1||streamed.pages().size()!=1)return 2;
                const auto& a=*reference.pages().front(); const auto& b=*streamed.pages().front();
                if(a.mesh.indices!=b.mesh.indices || a.traffic_values!=b.traffic_values ||
                    a.mesh.structural_values!=b.mesh.structural_values ||
                    a.mesh.vertices.size()!=b.mesh.vertices.size())return 3;
                // Compare every complete vertex, including heights, colours,
                // material defaults, triangle order and shore edge envelopes.
                if(!a.mesh.vertices.empty() && std::memcmp(a.mesh.vertices.data(),b.mesh.vertices.data(),
                    a.mesh.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0)return 4;
                // Boundary vertices lie on an interpolated height/water
                // contour rather than the square heightfield lattice.
                for(const auto& vertex:b.mesh.vertices) {
                    const auto depth = vertex.road_coordinates[0];
                    if (!std::isfinite(depth) || depth < 0.0F) return 16;
                    const float expected_depth = std::max(0.0F, vertex.position[1] -
                        field.sample_render_height(vertex.position[0], vertex.position[2]));
                    if (std::abs(depth - expected_depth) > 0.001F) return 17;
                    const double grid_x=static_cast<double>(vertex.position[0])/spacing;
                    const double grid_z=static_cast<double>(vertex.position[2])/spacing;
                    if(std::abs(grid_x-std::round(grid_x))>1.0e-3 ||
                        std::abs(grid_z-std::round(grid_z))>1.0e-3)
                        saw_smoothed_shoreline=true;
                }
                // Every emitted triangle stays on the local water surface; a
                // shoreline crossing must never be lifted to a dry corner.
                if(b.mesh.indices.size()%3U!=0U)return 14;
                for(std::size_t index=0;index<b.mesh.indices.size();index+=3U) {
                    float minimum=b.mesh.vertices[b.mesh.indices[index]].position[1];
                    float maximum=minimum;
                    for(std::size_t corner=1;corner<3;++corner) {
                        const float y=b.mesh.vertices[b.mesh.indices[index+corner]].position[1];
                        minimum=std::min(minimum,y);
                        maximum=std::max(maximum,y);
                    }
                    if(maximum-minimum>static_cast<float>(spacing*1.5+0.5))return 11;
                }
                if(edit==1) {
                    const auto center_surface=field.sample_authored_surface(x,z);
                    const float center_height=field.sample_render_height(x,z);
                    if(center_surface.available && std::isfinite(center_surface.water_surface) &&
                        center_height>center_surface.water_surface+0.25) {
                        // A raised edit inside an authored river is dry. No
                        // water vertex may survive in the brush's inner core;
                        // this guards the wet flag/scalar-field sign contract.
                        for(const auto& vertex:b.mesh.vertices) {
                            const double dx=static_cast<double>(vertex.position[0])-x;
                            const double dz=static_cast<double>(vertex.position[2])-z;
                            if(dx*dx+dz*dz<spacing*spacing)return 15;
                        }
                    }
                }
                if(edit==0) {
                    // Independently generated neighbouring pages must derive
                    // the same shared waterline from their halo samples.
                    const terrain::TerrainPageCoord south{coord.x,coord.z+1};
                    std::vector<terrain::TerrainPageCoord> south_halo;
                    for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx) {
                        south_halo.push_back({south.x+dx,south.z+dz});
                        field.ensure_resident(south_halo.back());
                    }
                    graphics::WaterRenderPageCache neighbor;
                    neighbor.upsert_streamed(field,south,south_halo);
                    if(!neighbor.pages().empty()) {
                        const auto& c=*neighbor.pages().front();
                        const float seam_z=static_cast<float>((coord.z+1)*
                            static_cast<std::int64_t>(field.config().resolution-1U)*spacing);
                        for(const auto& left:b.mesh.vertices) {
                            if(std::abs(left.position[2]-seam_z)>spacing)continue;
                            for(const auto& right:c.mesh.vertices) {
                                if(left.position[0]==right.position[0]&&
                                    left.position[2]==right.position[2]) {
                                    checked_shared_page_seam=true;
                                    if(left.position[1]!=right.position[1])return 12;
                                    if(left.road_coordinates[0]!=right.road_coordinates[0])return 18;
                                }
                            }
                        }
                    }
                }
                if(a.mesh.vertices.empty())++dry_cases;else ++wet_cases;
                const auto stable=b.source_version;
                streamed.upsert_streamed(field,coord,halo);
                if(streamed.pages().front()->source_version!=stable || streamed.metrics().pages_updated!=0)return 5;
                // A neighbor-only version change must refresh shoreline data,
                // even though the central page did not change.
                ++field.ensure_resident({coord.x+1,coord.z}).version;
                streamed.upsert_streamed(field,coord,halo);
                if(streamed.pages().front()->source_version==stable)return 6;
            }
        }
    }
    if(wet_cases==0||dry_cases==0)return 7;
    if(!saw_smoothed_shoreline)return 10;
    if(!checked_shared_page_seam)return 13;
    std::cout<<"water streaming parity: "<<wet_cases<<" wet, "<<dry_cases<<" dry; reference "
        <<reference_ms<<" ms, streamed "<<streamed_ms<<" ms\n";
}
