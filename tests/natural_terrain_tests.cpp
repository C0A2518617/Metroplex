#include "engine/terrain/natural_terrain.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/terrain_world_preview.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/terrain_render.h"
#include "engine/persistence/world_save.h"
#include <chrono>
#include <memory>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace metroplex::terrain;
int failures=0;
void check(bool value,const char* expression,int line) {
    if(!value) { if(failures<40) std::cerr<<"FAIL line "<<line<<": "<<expression<<'\n'; ++failures; }
}
#define CHECK(x) check((x),#x,__LINE__)
TerrainConfig config(std::uint64_t seed=1000) {
    TerrainConfig c; c.fixture=TerrainFixture::Natural;
    c.generator_version=terrain_generator_natural_version; c.seed=seed;
    c.resolution=17; c.sample_spacing=16; return c;
}
void frozen_recipe_contracts() {
    // These samples fix the V17 recipe's compatibility boundary. A future
    // intentional geography change needs a new generator version, not new V17 expectations.
    static_assert(terrain_generator_natural_version==17U);
    static_assert(static_cast<unsigned>(TerrainFixture::Natural)==7U);
    constexpr std::array<std::array<double,6>,3> expected{{
        {{5120,5120,335.108955627678,332.785382134342,348.557146009538,35.6246966395212}},
        {{-512,9728,334.392820357320,332.738797286659,317.964550268853,-56.5508225814473}},
        {{-9728,7168,314.245701744213,314.656626756563,319.743723308401,313.480416484348}}
    }};
    constexpr std::array<std::array<double,2>,4> points{{{{0,0}},{{2048,1024}},{{-4096,-2048}},{{8192,8192}}}};
    const std::array<std::uint64_t,3> seeds{1000,2731,9001};
    for (std::size_t i=0;i<seeds.size();++i) {
        const auto recipe=shared_natural_terrain(seeds[i]);
        CHECK(recipe.get()==shared_natural_terrain(seeds[i]).get());
        CHECK(recipe->stats().start_offset_x==expected[i][0]);
        CHECK(recipe->stats().start_offset_z==expected[i][1]);
        for (std::size_t j=0;j<points.size();++j)
            CHECK(std::abs(recipe->sample(points[j][0],points[j][1]).height-expected[i][j+2])<1e-4);
        const auto start=recipe->sample(0,0);
        CHECK(start.water_surface_height<start.height-15); // A dry ground sample is not its own water datum.
    }
}
void generator_contracts() {
    std::array<double,3> signatures{}; std::size_t seed_index=0;
    for(auto seed:{1000ULL,2731ULL,9001ULL}) {
        NaturalTerrain terrain(seed),repeat(seed);
        const auto& stats=terrain.stats();
        CHECK(stats.start_valid); CHECK(stats.drainage_nodes==193U*193U);
        CHECK(stats.river_segments>0); CHECK(stats.river_segments==terrain.rivers().size());
        CHECK(stats.data_bytes<32U*1024U*1024U);
        double lo=std::numeric_limits<double>::infinity(),hi=-lo;
        std::size_t water=0,dry=0;
        for(int z=-24;z<=24;++z) for(int x=-24;x<=24;++x) {
            // Cover the complete finite region, independently of start translation.
            double px=x*1000.0-stats.start_offset_x,pz=z*1000.0-stats.start_offset_z;
            const auto a=terrain.sample(px,pz),b=repeat.sample(px,pz);
            CHECK(std::isfinite(a.height)); CHECK(std::isfinite(a.water_surface_height));
            CHECK(a.height==b.height && a.water_surface_height==b.water_surface_height);
            CHECK(a.is_water==b.is_water && a.water_kind==b.water_kind);
            CHECK(a.landform==b.landform && a.land_cover==b.land_cover);
            CHECK(a.river_bank_distance==b.river_bank_distance && a.wetness==b.wetness);
            CHECK(a.is_water==(a.height<a.water_surface_height));
            if(a.is_water) {++water;CHECK(a.water_kind!=TerrainWaterKind::None);CHECK(a.land_cover==TerrainLandCover::Water);}
            else ++dry;
            lo=std::min(lo,a.height);hi=std::max(hi,a.height);
            signatures[seed_index]+=a.height*(1.0+x*0.003+z*0.0007);
        }
        CHECK(water>50); CHECK(dry>100); CHECK(hi-lo>900);
        lo=std::numeric_limits<double>::infinity();hi=-lo;
        for(int z=-4;z<=4;++z) for(int x=-4;x<=4;++x) {
            const auto a=terrain.sample(x*64.0,z*64.0);
            CHECK(!a.is_water);lo=std::min(lo,a.height);hi=std::max(hi,a.height);
        }
        CHECK(hi-lo<30); CHECK(hi-lo>0.05); // Natural relief survives start selection.
        CHECK(terrain.sample(0,0).height==stats.start_height);
        std::size_t river_samples=0,uphill=0,dry_channel=0;
        for(const auto& river:terrain.rivers()) {
            CHECK(river.surface1<river.surface0); CHECK(river.width>0);
            double previous=std::numeric_limits<double>::infinity();
            for(int i=0;i<=8;++i) {
                const double t=i/8.0;
                const auto a=terrain.sample(river.x0+(river.x1-river.x0)*t-stats.start_offset_x,
                    river.z0+(river.z1-river.z0)*t-stats.start_offset_z);
                ++river_samples;
                dry_channel+=!a.is_water || !(a.height<a.water_surface_height);
                uphill+=a.water_surface_height>previous+1e-7;
                previous=a.water_surface_height;
            }
        }
        std::cout<<"Natural seed="<<seed<<" relief="<<hi-lo<<" rivers="<<stats.river_segments
            <<" channel_samples="<<river_samples<<" dry="<<dry_channel<<" uphill="<<uphill<<'\n';
        CHECK(dry_channel==0); CHECK(uphill==0);
        ++seed_index;
    }
    CHECK(signatures[0]!=signatures[1]);CHECK(signatures[1]!=signatures[2]);
}
void preview_contracts() {
    const auto first=build_terrain_world_preview(config(),128,128);
    const auto repeat=build_terrain_world_preview(config(),128,128);
    const auto other=build_terrain_world_preview(config(2731),128,128);
    CHECK(first.width==128 && first.height==128);
    CHECK(first.encoded_cells.size()==128U*128U);
    CHECK(first.world_width==NaturalTerrain::region_size);
    CHECK(first.world_height==NaturalTerrain::region_size);
    CHECK(first.start_u>=0 && first.start_u<=1 && first.start_v>=0 && first.start_v<=1);
    CHECK(first.state_hash==repeat.state_hash);
    CHECK(first.encoded_cells==repeat.encoded_cells);
    CHECK(first.state_hash!=other.state_hash);
    CHECK(first.encoded_cells!=other.encoded_cells);
    CHECK(first.maximum_height>first.minimum_height+900);
    CHECK(first.water_fraction>0 && first.water_fraction<1);
}
template<class Mesh> void finite_mesh(const Mesh& mesh) {
    CHECK(mesh.indices.size()%3==0);
    for(auto index:mesh.indices) CHECK(index<mesh.vertices.size());
    for(const auto& v:mesh.vertices) {
        for(auto value:v.position) CHECK(std::isfinite(value));
    }
}
void render_contracts() {
    using namespace metroplex::graphics;
    TerrainHeightfield field(config());NaturalTerrain recipe(config().seed);
    CHECK(!recipe.rivers().empty());if(recipe.rivers().empty()) return;
    const auto& river=recipe.rivers()[recipe.rivers().size()/2];
    const double x=(river.x0+river.x1)*.5-recipe.stats().start_offset_x;
    const double z=(river.z0+river.z1)*.5-recipe.stats().start_offset_z;
    const auto coord=field.page_coord(x,z);
    std::vector<TerrainPageCoord> halo;
    for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx) {
        halo.push_back({coord.x+dx,coord.z+dz});field.ensure_resident(halo.back());
    }
    TerrainRenderPageCache ground;
    ground.synchronize(field,nullptr,1,1,0);
    CHECK(!ground.pages().empty());
    for(const auto* page:ground.pages()) {
        finite_mesh(page->mesh);
        for(const auto& vertex:page->mesh.vertices) {
            double length=0;for(auto n:vertex.normal){CHECK(std::isfinite(n));length+=n*n;}
            CHECK(length>.9 && length<1.1);CHECK(vertex.normal[1]>0);
        }
    }
    WaterRenderPageCache water;
    water.upsert_streamed(field,coord,halo);
    CHECK(water.pages().size()==1);
    if(!water.pages().empty()) {
        CHECK(!water.pages().front()->mesh.indices.empty());finite_mesh(water.pages().front()->mesh);
    }
    auto landscape=build_metro_resident_landscape(field,{x-384,z-384,x+384,z+384},{x,z},true);
    CHECK(landscape.continuous_water_surface);finite_mesh(landscape.terrain);
    const auto continuous=metro_continuous_water_surface(landscape);
    CHECK(!continuous.indices.empty());finite_mesh(continuous);
    // Irregular lakes and sea need actual surface geometry, not river-only ribbons.
    for (const auto kind : {TerrainWaterKind::Ocean,TerrainWaterKind::Lake}) {
        bool found=false;
        for (int gz=-23;gz<=23 && !found;++gz) for (int gx=-23;gx<=23 && !found;++gx) {
            const double px=gx*1000.0-recipe.stats().start_offset_x;
            const double pz=gz*1000.0-recipe.stats().start_offset_z;
            const auto sample=field.sample_authored_surface(px,pz);
            if (!sample.water || sample.water_kind!=kind) continue;
            found=true;
            const auto region=build_metro_resident_landscape(field,{px-128,pz-128,px+128,pz+128},{px,pz},true);
            const auto surface=metro_continuous_water_surface(region);
            finite_mesh(surface);CHECK(!surface.indices.empty());
            const std::uint8_t expected=kind==TerrainWaterKind::Ocean?20U:22U;
            CHECK(std::find(surface.structural_values.begin(),surface.structural_values.end(),expected)!=surface.structural_values.end());
        }
        CHECK(found);
    }
    // Raised terrain must suppress authored water in the edited core.
    TerrainBrush brush;brush.operation=TerrainEditOperation::Flatten;brush.center_x=x;brush.center_z=z;
    brush.radius=96;brush.inner_radius=80;brush.strength=1;
    brush.target_height=field.sample_authored_surface(x,z).water_surface+30;
    CHECK(apply_terrain_brush(field,brush).success);
    water.upsert_streamed(field,coord,halo);
    for(const auto* page:water.pages())for(const auto& vertex:page->mesh.vertices) {
        const double dx=vertex.position[0]-x,dz=vertex.position[2]-z;
        CHECK(dx*dx+dz*dz>=64*64);
        CHECK(vertex.position[1]+.02>=field.sample_render_height(vertex.position[0],vertex.position[2]));
    }
    landscape=build_metro_resident_landscape(field,{x-384,z-384,x+384,z+384},{x,z},true);
    const auto edited_water=metro_continuous_water_surface(landscape);finite_mesh(edited_water);
    for(const auto& vertex:edited_water.vertices) {
        const double dx=vertex.position[0]-x,dz=vertex.position[2]-z;
        CHECK(dx*dx+dz*dz>=64*64);
    }
}
void integration_contracts() {
    TerrainHeightfield terrain(config()); NaturalTerrain recipe(config().seed);
    terrain.ensure_resident({0,0});
    metroplex::graphics::WaterRenderPageCache dry_water;
    dry_water.upsert_streamed(terrain,{0,0},{});
    CHECK(dry_water.pages().empty() || dry_water.pages().front()->mesh.indices.empty());
    CHECK(terrain.suggested_start().available);
    CHECK(terrain.suggested_start().world_x==0 && terrain.suggested_start().world_z==0);
    const auto left=terrain.generate_page_copy({-1,0}),right=terrain.generate_page_copy({0,0});
    CHECK(left.validate() && right.validate());
    CHECK(left.authored_flags.size()==left.heights.size());
    CHECK(right.authored_flags.size()==right.heights.size());
    CHECK(left.authored_water_surfaces.size()==left.heights.size());
    CHECK(right.authored_water_surfaces.size()==right.heights.size());
    for(unsigned z=0;z<config().resolution;++z) {
        const auto li=z*config().resolution+config().resolution-1,ri=z*config().resolution;
        CHECK(left.heights[li]==right.heights[ri]);
        if(li<left.authored_flags.size() && ri<right.authored_flags.size())
            CHECK(left.authored_flags[li]==right.authored_flags[ri]);
        if(li<left.authored_water_surfaces.size() && ri<right.authored_water_surfaces.size())
            CHECK(left.authored_water_surfaces[li]==right.authored_water_surfaces[ri]);
    }
    for(auto p:{std::array<double,2>{0,0},{1200,1700},{-7321,4309}}) {
        const auto a=terrain.sample_authored_surface(p[0],p[1]);
        const auto b=recipe.sample(p[0],p[1]);
        CHECK(a.available); CHECK(a.water==b.is_water);
        CHECK(a.water_surface==b.water_surface_height);
        const double spacing=config().sample_spacing;
        const auto canonical=recipe.sample(static_cast<double>(std::llround(p[0]/spacing))*spacing,
            static_cast<double>(std::llround(p[1]/spacing))*spacing);
        CHECK(terrain.sample_generated_height(p[0],p[1])==static_cast<float>(canonical.height));
    }
    terrain.ensure_resident({0,0});
    const float before=terrain.sample_render_height(64,64);
    TerrainBrush brush;brush.operation=TerrainEditOperation::Raise;brush.center_x=64;brush.center_z=64;
    brush.radius=48;brush.strength=7;
    CHECK(apply_terrain_brush(terrain,brush).success);
    const float edited=terrain.sample_render_height(64,64);CHECK(edited>before);
    const auto saved=terrain.capture_persistent_state();CHECK(!saved.edited_pages.empty());
    TerrainHeightfield restored;std::string error;
    CHECK(restored.restore_persistent_state(saved,&error));CHECK(error.empty());
    CHECK(restored.config()==config());CHECK(restored.sample_render_height(64,64)==edited);
    CHECK(restored.sample_generated_height(1200,1700)==terrain.sample_generated_height(1200,1700));
    CHECK(restored.capture_persistent_state().edited_pages.size()==saved.edited_pages.size());
    const auto path=std::filesystem::temp_directory_path()/
        ("metroplex-natural-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mplxsave");
    auto world=std::make_unique<metroplex::persistence::WorldSaveState>();
    auto loaded=std::make_unique<metroplex::persistence::WorldSaveState>();
    world->terrain=saved;
    metroplex::persistence::SaveError save_error;
    const bool written=metroplex::persistence::save_world(path,*world,nullptr,&save_error);
    CHECK(written);
    if(written) {
        const bool read=metroplex::persistence::load_world(path,*loaded,nullptr,&save_error);
        CHECK(read);
        if(read) {
            TerrainHeightfield from_world;
            CHECK(from_world.restore_persistent_state(loaded->terrain,&error));
            CHECK(from_world.config()==config());
            CHECK(from_world.sample_render_height(64,64)==edited);
            CHECK(from_world.sample_generated_height(1200,1700)==terrain.sample_generated_height(1200,1700));
        }
    }
    std::error_code remove_error;std::filesystem::remove(path,remove_error);
    for(int kind=0;kind<5;++kind) {
        auto invalid=config();
        if(kind==0) invalid.fixture=TerrainFixture::Rolling;
        if(kind==1) invalid.generator_version=terrain_generator_current_version;
        if(kind==2) invalid.water_level=3;
        if(kind==3) invalid.generator_version=terrain_generator_natural_version+1;
        if(kind==4) invalid.fixture=static_cast<TerrainFixture>(255);
        bool rejected=false;try {TerrainHeightfield bad(invalid);}catch(const std::invalid_argument&){rejected=true;}
        CHECK(rejected);
        auto corrupt=saved;corrupt.config=invalid;CHECK(!restored.restore_persistent_state(corrupt,&error));
        CHECK(restored.config()==config());CHECK(restored.sample_render_height(64,64)==edited);
    }
    const auto restored_hash=restored.render_content_hash();
    auto invalid_page=saved;
    invalid_page.edited_pages.back().heights.clear();
    CHECK(!restored.restore_persistent_state(invalid_page,&error));
    CHECK(restored.render_content_hash()==restored_hash);
    CHECK(restored.render_content_hash()==restored.render_content_hash_uncached());
    auto duplicate_page=saved;
    duplicate_page.edited_pages.push_back(duplicate_page.edited_pages.front());
    CHECK(!restored.restore_persistent_state(duplicate_page,&error));
    CHECK(restored.render_content_hash()==restored_hash);
    CHECK(TerrainConfig{}.fixture==TerrainFixture::Rolling);
    CHECK(TerrainConfig{}.generator_version==terrain_generator_current_version);
}
}

void render_hash_cache_contracts() {
    using namespace metroplex::terrain;
    TerrainHeightfield terrain(config());
    terrain.ensure_resident({0,0}); terrain.ensure_resident({1,0});
    CHECK(terrain.render_content_hash()==terrain.render_content_hash_uncached());
    TerrainEditDelta stroke;
    for (int i=0;i<3;++i) {
        TerrainBrush brush;brush.operation=TerrainEditOperation::Raise;brush.center_x=30.0+20.0*i;brush.center_z=40.0;
        brush.radius=40;brush.strength=3+i;
        const auto first=terrain.render_content_hash();
        const auto result=apply_terrain_brush(terrain,brush);
        CHECK(result.success);
        CHECK(terrain.render_content_hash()!=first);
        CHECK(terrain.render_content_hash()==terrain.render_content_hash_uncached());
        merge_terrain_deltas(stroke,result.delta);
    }
    const auto edited=terrain.render_content_hash();
    CHECK(apply_terrain_delta(terrain,stroke,false).success);
    CHECK(terrain.render_content_hash()==terrain.render_content_hash_uncached());
    CHECK(terrain.render_content_hash()!=edited);
    CHECK(apply_terrain_delta(terrain,stroke,true).success);
    CHECK(terrain.render_content_hash()==terrain.render_content_hash_uncached());
    CHECK(terrain.render_content_hash()==edited);
    // An edit after an undo reuses page version numbers; the cache must not return the earlier edit's hash.
    CHECK(apply_terrain_delta(terrain,stroke,false).success);
    TerrainBrush other;other.operation=TerrainEditOperation::Lower;other.center_x=50;other.center_z=40;other.radius=40;other.strength=9;
    CHECK(apply_terrain_brush(terrain,other).success);
    CHECK(terrain.render_content_hash()==terrain.render_content_hash_uncached());
    CHECK(terrain.render_content_hash()!=edited);
    const auto saved=terrain.capture_persistent_state();
    TerrainHeightfield restored;std::string error;
    CHECK(restored.restore_persistent_state(saved,&error));
    CHECK(restored.render_content_hash()==restored.render_content_hash_uncached());
    CHECK(restored.render_content_hash()==terrain.render_content_hash());
    const auto snapshot=terrain.render_world_snapshot();
    CHECK(snapshot->render_content_hash()==terrain.render_content_hash());
    // Mutable access, retained references, eviction and replacement must all
    // invalidate the aggregate cache as well as the individual page hash.
    TerrainHeightfield direct(config());
    (void)direct.render_content_hash();
    auto& page = direct.ensure_resident({0,0});
    page.heights[0] += 1.F; page.edited = true;
    CHECK(direct.render_content_hash()==direct.render_content_hash_uncached());
    page.heights[0] += 2.F; direct.notify_render_content_changed();
    const auto expected=direct.render_content_hash_uncached();
    CHECK(direct.render_content_hash()==expected);
    CHECK(direct.release({0,0}));
    CHECK(direct.render_content_hash()==expected);
    (void)direct.ensure_resident({0,0});
    CHECK(direct.render_content_hash()==expected);
    TerrainHeightfield copied(config()); copied=direct;
    CHECK(copied.render_content_hash()==expected);
    TerrainHeightfield moved(std::move(copied));
    CHECK(moved.render_content_hash()==expected);
}

namespace {
void same_config_bits(const TerrainConfig& a, const TerrainConfig& b) {
    CHECK(a.resolution==b.resolution); CHECK(a.fixture==b.fixture); CHECK(a.seed==b.seed);
    CHECK(a.generator_version==b.generator_version); CHECK(a.blueprint_preset==b.blueprint_preset);
    CHECK(std::bit_cast<std::uint64_t>(a.sample_spacing)==std::bit_cast<std::uint64_t>(b.sample_spacing));
    CHECK(std::bit_cast<std::uint64_t>(a.amplitude)==std::bit_cast<std::uint64_t>(b.amplitude));
    CHECK(std::bit_cast<std::uint64_t>(a.frequency)==std::bit_cast<std::uint64_t>(b.frequency));
    CHECK(std::bit_cast<std::uint64_t>(a.water_level)==std::bit_cast<std::uint64_t>(b.water_level));
}
void same_float_bits(const std::vector<float>& a, const std::vector<float>& b) {
    CHECK(a.size()==b.size());
    for (std::size_t i=0;i<std::min(a.size(),b.size());++i)
        CHECK(std::bit_cast<std::uint32_t>(a[i])==std::bit_cast<std::uint32_t>(b[i]));
}
void same_page_bits(const TerrainPage& a, const TerrainPage& b) {
    CHECK(a.coord==b.coord); CHECK(a.resolution==b.resolution);
    CHECK(std::bit_cast<std::uint64_t>(a.sample_spacing)==std::bit_cast<std::uint64_t>(b.sample_spacing));
    CHECK(a.version==b.version); CHECK(a.dirty==b.dirty); CHECK(a.edited==b.edited);
    same_float_bits(a.heights,b.heights);
    same_float_bits(a.authored_bank_distances,b.authored_bank_distances);
    same_float_bits(a.authored_water_surfaces,b.authored_water_surfaces);
    CHECK(a.authored_land_covers==b.authored_land_covers); CHECK(a.authored_flags==b.authored_flags);
}
void same_world_bits(const TerrainHeightfield& actual, const TerrainHeightfield& reference) {
    same_config_bits(actual.config(),reference.config());
    CHECK(std::bit_cast<std::uint64_t>(actual.page_extent())==std::bit_cast<std::uint64_t>(reference.page_extent()));
    CHECK(actual.resident_pages().size()==reference.resident_pages().size());
    for (const auto* page:reference.resident_pages()) {
        CHECK(page==reference.find_page(page->coord));
        const auto* found=actual.find_page(page->coord);
        CHECK(found!=nullptr);
        if (found) same_page_bits(*found,*page);
    }
    for (const auto* page:actual.resident_pages()) CHECK(page==actual.find_page(page->coord));
    CHECK(actual.stored_edited_pages()==reference.stored_edited_pages());
    const auto a=actual.capture_persistent_state(),b=reference.capture_persistent_state();
    same_config_bits(a.config,b.config);
    CHECK(a.edited_pages.size()==b.edited_pages.size());
    for (std::size_t i=0;i<std::min(a.edited_pages.size(),b.edited_pages.size());++i)
        same_page_bits(a.edited_pages[i],b.edited_pages[i]);
}
void world_snapshot_cache_contracts() {
    TerrainHeightfield terrain(config());
    using Snapshot=std::shared_ptr<const TerrainHeightfield>;
    std::vector<std::pair<Snapshot,Snapshot>> retained;
    const auto verify=[&](Snapshot previous={}) {
        // Reference path deliberately bypasses render_world_snapshot().
        const auto reference=std::make_shared<TerrainHeightfield>(terrain);
        same_world_bits(*reference,terrain);
        const auto snapshot=terrain.render_world_snapshot();
        same_world_bits(*snapshot,*reference);
        CHECK(snapshot==terrain.render_world_snapshot());
        if (previous) CHECK(snapshot!=previous);
        for (const auto* page:snapshot->resident_pages()) CHECK(page!=terrain.find_page(page->coord));
        retained.emplace_back(snapshot,reference);
        return snapshot;
    };
    auto snapshot=verify();
    terrain.update_residency(64,64,1);
    snapshot=verify(snapshot);
    const auto initial_count=terrain.resident_pages().size();
    const auto initial_hash=terrain.render_content_hash();
    terrain.update_residency(terrain.page_extent()*5+64,64,1);
    CHECK(terrain.resident_pages().size()==initial_count); // Same count, different coordinates.
    CHECK(terrain.render_content_hash()==initial_hash);
    snapshot=verify(snapshot);
    terrain.update_residency(64,64,2);
    CHECK(terrain.resident_pages().size()>initial_count);
    snapshot=verify(snapshot);

    TerrainBrush brush; brush.operation=TerrainEditOperation::Raise;
    brush.center_x=64; brush.center_z=64; brush.radius=40; brush.strength=3;
    const auto edit=apply_terrain_brush(terrain,brush);
    CHECK(edit.success); CHECK(!edit.delta.empty());
    snapshot=verify(snapshot);
    CHECK(apply_terrain_delta(terrain,edit.delta,false).success);
    snapshot=verify(snapshot);
    CHECK(apply_terrain_delta(terrain,edit.delta,true).success);
    snapshot=verify(snapshot);
    // Undo and make another edit: page versions can be reused.
    CHECK(apply_terrain_delta(terrain,edit.delta,false).success);
    snapshot=verify(snapshot);
    brush.operation=TerrainEditOperation::Lower; brush.strength=5;
    CHECK(apply_terrain_brush(terrain,brush).success);
    snapshot=verify(snapshot);
    const auto saved=terrain.capture_persistent_state();
    CHECK(!saved.edited_pages.empty());
    CHECK(terrain.release({0,0}));
    CHECK(terrain.stored_edited_pages()>0);
    snapshot=verify(snapshot);
    terrain.update_residency(64,64,0);
    CHECK(terrain.resident_pages().size()==1);
    snapshot=verify(snapshot);
    CHECK(terrain.release({0,0}));
    snapshot=verify(snapshot);
    CHECK(!terrain.release({0,0}));
    CHECK(snapshot==terrain.render_world_snapshot());

    // A mutable borrow also invalidates unedited heights and metadata that
    // render_content_hash() intentionally excludes.
    auto& page=terrain.ensure_resident({0,0});
    snapshot=verify(snapshot);
    page.heights[2]=-0.0F;
    page.dirty=!page.dirty;
    page.authored_bank_distances[2]=-0.0F;
    page.authored_water_surfaces[2]=123.25F;
    page.authored_flags[2]^=1U;
    page.authored_land_covers[2]^=1U;
    terrain.notify_render_content_changed();
    snapshot=verify(snapshot);
    auto& unedited=terrain.ensure_resident({7,0});
    snapshot=verify(snapshot);
    CHECK(!unedited.edited);
    terrain.ensure_resident({7,0}).heights[2]=-0.0F; // No explicit notify for a fresh borrow.
    snapshot=verify(snapshot);
    const auto before_unedited_change=terrain.render_content_hash();
    unedited.heights[3]=-0.0F;
    unedited.authored_water_surfaces[3]=321.5F;
    unedited.dirty=!unedited.dirty;
    terrain.notify_render_content_changed();
    CHECK(terrain.render_content_hash()==before_unedited_change);
    snapshot=verify(snapshot);
    std::array<TerrainPage,1> streamed{terrain.generate_page_copy({8,0})};
    terrain.apply_streaming_pages(terrain.page_extent()*8+64,64,0,streamed);
    CHECK(terrain.resident_pages().size()==1); CHECK(terrain.find_page({8,0})!=nullptr);
    snapshot=verify(snapshot);

    std::string error;
    CHECK(terrain.restore_persistent_state(saved,&error));
    snapshot=verify(snapshot);
    auto changed_config=saved;
    changed_config.config.seed+=1;
    changed_config.config.sample_spacing*=2;
    changed_config.edited_pages.clear();
    CHECK(terrain.restore_persistent_state(changed_config,&error));
    snapshot=verify(snapshot);
    CHECK(terrain.restore_persistent_state(saved,&error));
    snapshot=verify(snapshot);

    // Copies have private views and an empty cache; assignment must discard
    // its old cache even when the incoming revision/config are the same.
    TerrainHeightfield copied(terrain);
    same_world_bits(copied,terrain);
    CHECK(copied.render_world_snapshot()!=snapshot);
    TerrainHeightfield assigned(config());
    const auto before_assignment=assigned.render_world_snapshot();
    assigned=terrain;
    same_world_bits(assigned,terrain);
    CHECK(assigned.render_world_snapshot()!=before_assignment);
    CHECK(assigned.render_world_snapshot()!=snapshot);
    TerrainHeightfield moved(std::move(copied));
    same_world_bits(moved,terrain);
    same_world_bits(*moved.render_world_snapshot(),terrain);
    assigned=std::move(moved);
    same_world_bits(assigned,terrain);
    same_world_bits(*assigned.render_world_snapshot(),terrain);

    // Road activity can request another snapshot on a shared immutable input.
    // Race several first requests; all must publish the same owned copy.
    std::promise<void> start;
    const auto ready=start.get_future().share();
    std::array<std::future<Snapshot>,4> requests;
    for (auto& request:requests) request=std::async(std::launch::async,[snapshot,ready] {
        ready.wait(); return snapshot->render_world_snapshot();
    });
    start.set_value();
    const auto shared=requests.front().get();
    same_world_bits(*shared,*snapshot);
    for (std::size_t i=1;i<requests.size();++i) CHECK(requests[i].get()==shared);
    for (const auto& [old,reference]:retained) same_world_bits(*old,*reference);
}
}

int main() {
    frozen_recipe_contracts();generator_contracts();preview_contracts();integration_contracts();render_contracts();
    render_hash_cache_contracts();
    world_snapshot_cache_contracts();
    std::cout<<"metroplex_natural_terrain_tests: "<<failures<<" failure(s)\n";
    return failures?1:0;
}
