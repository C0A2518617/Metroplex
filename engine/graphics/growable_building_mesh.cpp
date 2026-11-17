#include "engine/graphics/shared_mesh_cache.h"
#include "engine/graphics/townhouse_lot.h"
#include "engine/assets/piloti_house.h"
#include "engine/graphics/photo_detached_lot.h"
#include "engine/graphics/staged_building_geometry.h"
#include "engine/graphics/building_surface_texture.h"
#include "engine/graphics/rooftop_equipment.h"
#include "engine/graphics/tenant_storefront.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/night_signage_mesh.h"
#include "engine/graphics/night_signage_exposure.h"
#include "engine/graphics/growable_building_presentation.h"
#include "shaders/retail_operations.h"
#include "engine/graphics/building_visual_event.h"
#include "engine/graphics/building_condition_band.h"
#include "engine/graphics/building_material_palette.h"

#include "engine/graphics/asset_preview.h"
#include "engine/graphics/reference_batch/shrine.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/assets/business_identity.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/terrain/terrain_footprint.h"
#include "engine/core/log.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <numbers>
#include <unordered_map>

namespace metroplex::graphics {

IndustrialActivityVisualProfile industrial_activity_visual_profile(
    const building::BuildingEntity& building) noexcept {
    if (!(building.industrial_capacity > 0.0) ||
        !std::isfinite(building.industrial_capacity) ||
        !(building.industrial_occupancy > 0.0) ||
        !std::isfinite(building.industrial_occupancy)) return {};
    const auto ratio = std::clamp(building.industrial_occupancy /
        building.industrial_capacity, 0.0, 1.0);
    const auto band = ratio < 0.12 ? 0U : ratio < 0.42 ? 1U :
        ratio < 0.76 ? 2U : 3U;
    if (band == 0U) return {};
    const auto phase = static_cast<std::uint8_t>(
        (building.variation_seed == 0U ? building.id : building.variation_seed) % 3U);
    return {static_cast<std::uint8_t>(band),
        static_cast<std::uint8_t>(std::min(3U, band + (phase == 2U ? 1U : 0U))),
        band >= 1U};
}

namespace {

// The 10M megaregion is still an aggregate simulation, but carries roughly
// 2.5 times the physical authored lots of the 1M fixture. Keep a hard ceiling
// while allowing its camera-visible districts to survive static assembly.
// Bounded headroom for the eight-city fixture. Ordinary cities retain their
// existing body budget below; this is not an unlimited allocation policy.
constexpr std::size_t maximum_vertices = 24'000'000U;
constexpr std::size_t maximum_indices = 72'000'000U;
constexpr std::uint64_t revision_offset = 1469598103934665603ULL;

std::uint64_t mix_revision(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

struct BuildingVisualVariation {
    std::uint64_t hash = 0U;
    float height_factor = 1.0F;
    std::uint32_t roof_variant = 0U;
};

BuildingVisualVariation building_visual_variation(std::uint64_t seed,
    assets::GrowableBuildingUse use) noexcept {
    const auto hash = splitmix64(seed ^
        (static_cast<std::uint64_t>(use) * 0xD6E8FEB86659FD93ULL));
    // Four readable height bands break the cloned skyline while retaining
    // believable floor proportions on the deliberately low-poly facades.
    constexpr std::array<float, 4U> urban_heights{0.86F, 0.96F, 1.07F, 1.18F};
    constexpr std::array<float, 4U> industrial_heights{0.94F, 0.99F, 1.04F, 1.10F};
    const auto band = static_cast<std::size_t>((hash >> 20U) & 3U);
    return {hash,
        use == assets::GrowableBuildingUse::Industrial ?
            industrial_heights[band] : urban_heights[band],
        static_cast<std::uint32_t>((hash >> 34U) & 3U)};
}

std::array<float, 3U> building_material_tint(
    const building::ParcelRecord& parcel, std::uint64_t building_hash,
    assets::GrowableBuildingUse use,
    assets::GrowableBuildingDensity density) noexcept {
    if (density != assets::GrowableBuildingDensity::Low)
        return {1.0F, 1.0F, 1.0F};
    // Keep the established whole-mesh tint only for approved low buildings.
    // Medium/high buildings use material-specific colors below so roofs,
    // glazing and signs cannot all acquire the same brown cast.
    const auto cell_x = static_cast<std::int64_t>(std::floor(
        parcel.footprint.center_x / 64.0));
    const auto cell_z = static_cast<std::int64_t>(std::floor(
        parcel.footprint.center_z / 64.0));
    const auto spatial_key = static_cast<std::uint64_t>(cell_x) *
        0x9E3779B97F4A7C15ULL ^ static_cast<std::uint64_t>(cell_z) *
        0xBF58476D1CE4E5B9ULL ^ static_cast<std::uint64_t>(use) *
        0xD6E8FEB86659FD93ULL;
    auto profile = static_cast<std::size_t>((splitmix64(spatial_key) >> 22U) & 3U);
    if ((building_hash & 7U) == 0U)
        profile = (profile + static_cast<std::size_t>((building_hash >> 28U) & 3U)) & 3U;
    if (use == assets::GrowableBuildingUse::Residential)
        profile = static_cast<std::size_t>((building_hash >> 28U) & 3U);

    constexpr std::array<std::array<float, 3U>, 4U> residential{{
        {1.08F, 1.04F, 0.98F}, {0.88F, 0.94F, 1.03F},
        {0.86F, 0.80F, 0.73F}, {1.03F, 1.07F, 1.08F}}};
    constexpr std::array<std::array<float, 3U>, 4U> commercial{{
        {1.045F, 1.005F, 0.935F}, {0.780F, 0.850F, 0.955F},
        {0.795F, 0.655F, 0.535F}, {0.970F, 1.000F, 1.025F}}};
    constexpr std::array<std::array<float, 3U>, 4U> industrial{{
        {0.940F, 0.985F, 1.025F}, {0.945F, 1.005F, 0.950F},
        {1.025F, 0.985F, 0.925F}, {0.980F, 0.980F, 0.965F}}};
    constexpr std::array<std::array<float, 3U>, 4U> office{{
        {0.725F, 0.815F, 0.945F}, {1.040F, 1.005F, 0.955F},
        {0.780F, 0.825F, 0.875F}, {0.925F, 0.795F, 0.680F}}};
    const auto& palette = use == assets::GrowableBuildingUse::Residential ? residential :
        use == assets::GrowableBuildingUse::Commercial ? commercial :
        use == assets::GrowableBuildingUse::Industrial ? industrial : office;
    auto tint = palette[profile];
    const auto local_hash = splitmix64(building_hash ^ 0x54494E544D494352ULL);
    for (std::size_t component = 0U; component < tint.size(); ++component) {
        const auto value = static_cast<float>((local_hash >> (component * 8U)) & 0xFFU) /
            255.0F;
        tint[component] *= 0.985F + value * 0.030F;
    }
    return tint;
}

struct RevisionHash {
    std::size_t operator()(const assets::AssetRevision& revision) const noexcept {
        std::size_t value = static_cast<std::size_t>(revision.revision);
        for (const auto word : revision.id.words)
            value ^= static_cast<std::size_t>(word) + 0x9e3779b9U + (value << 6U) + (value >> 2U);
        return value;
    }
};

struct ConstructionMeshKey {
    assets::AssetRevision revision{};
    std::uint8_t step = 0U;

    bool operator==(const ConstructionMeshKey&) const noexcept = default;
};

struct ConstructionMeshKeyHash {
    std::size_t operator()(const ConstructionMeshKey& key) const noexcept {
        auto value = RevisionHash{}(key.revision);
        value ^= static_cast<std::size_t>(key.step) + 0x9e3779b9U +
            (value << 6U) + (value >> 2U);
        return value;
    }
};

struct AppearanceMeshKey {
    assets::AssetRevision revision{};
    std::string id;
    std::uint8_t band = 0U;
    bool mid = false;
    bool operator==(const AppearanceMeshKey&) const noexcept = default;
};

struct AppearanceMeshKeyHash {
    std::size_t operator()(const AppearanceMeshKey& key) const noexcept {
        auto value=RevisionHash{}(key.revision);
        for (const auto character:key.id)
            value=(value^static_cast<unsigned char>(character))*1099511628211ULL;
        return (value * 5U + key.band) * 2U + static_cast<std::size_t>(key.mid);
    }
};

struct MeshTemplateCache {
    SharedMeshCache<AppearanceMeshKey, AppearanceMeshKeyHash> authored, compact, detail, far;
    SharedMeshCache<ConstructionMeshKey, ConstructionMeshKeyHash> construction;
    SharedMeshCache<AppearanceMeshKey, AppearanceMeshKeyHash> appearance_authored,
        appearance_compact, appearance_detail, appearance_far, far_house_shell;
    void retain_appearance(SharedMeshCache<AppearanceMeshKey,AppearanceMeshKeyHash>& cache,
        const AppearanceMeshKey& key, const RoadRenderMesh& mesh) { cache.emplace(key,mesh); }
};

std::shared_ptr<MeshTemplateCache> mesh_template_cache(const std::filesystem::path& asset_root) {
    static std::mutex mutex;
    static std::filesystem::path root;
    static std::shared_ptr<MeshTemplateCache> cache;
    std::lock_guard lock(mutex);
    const auto normalized = asset_root.lexically_normal();
    if (!cache || root != normalized) {
        cache = std::make_shared<MeshTemplateCache>();
        root = normalized;
    }
    return cache;
}

// A process-wide override makes reproducible condition sheets possible.
std::uint8_t display_condition_band(const building::BuildingEntity& building) noexcept {
    static const int override_band = [] {
#if defined(_MSC_VER)
        char buffer[3]{};
        std::size_t length=0;
        if (getenv_s(&length, buffer, sizeof(buffer), "METROPLEX_DEBUG_CONDITION_BAND") != 0) return -1;
        const char* value=buffer;
#else
        const char* value=std::getenv("METROPLEX_DEBUG_CONDITION_BAND");
#endif
        return value && value[0]>='0' && value[0]<='3' && value[1]=='\0' ? value[0]-'0' : -1;
    }();
    return override_band >= 0 ? static_cast<std::uint8_t>(override_band) : building_condition_band(building);
}

constexpr std::uint64_t construction_steps = 16U;
constexpr std::uint32_t window_schedule_marker = 1U << 22U;
constexpr std::uint32_t window_use_shift = 16U;
constexpr std::uint32_t window_pattern_shift = 18U;
constexpr std::uint32_t authored_material_marker = 0x80000000U;
// Growable body materials use bits 16..26 for lighting/glazing. Bits 28..29
// encode three active damage bands; 27..29 == 111 means a burned-out shell.
// These bits have other meanings on ground/vegetation, so only body vertices
// receive the marker.
constexpr std::uint32_t fire_damage_shift = 28U;
constexpr std::uint32_t burned_shell_marker = 7U << 27U;

std::uint32_t fire_damage_band(const building::BuildingFireState* fire) noexcept {
    if (fire == nullptr) return 0U;
    if (fire->phase == building::BuildingFirePhase::Burned) return 7U;
    if (fire->phase == building::BuildingFirePhase::FullyDeveloped ||
        fire->phase == building::BuildingFirePhase::Dying || fire->intensity >= .75F) return 3U;
    return fire->intensity >= .35F ? 2U : 1U;
}

bool quake_destroyed_body(const building::BuildingEntity& building,
    const building::BuildingFireState* fire) noexcept {
    return building.lifecycle == building::BuildingLifecycleState::Abandoned &&
        building.condition <= 0.0 &&
        (fire == nullptr || fire->phase != building::BuildingFirePhase::Burned);
}

void mark_fire_damage_on_body(RoadRenderMesh& mesh, std::size_t first_vertex,
    std::size_t first_index, std::uint32_t damage_band, float ground) {
    if (damage_band == 0U || first_vertex >= mesh.vertices.size()) return;
    // Asset bodies can include a concrete lot pad and shallow foundation.
    // Asset Preview emits face-local vertices, so eligibility can be decided
    // per triangle without darkening those ground-contact faces. A vertical
    // wall crossing the cutoff remains marked across its whole face.
    std::vector<std::uint8_t> eligible(mesh.vertices.size()-first_vertex,0U);
    constexpr float foundation_clearance = 1.0F;
    for (auto i=first_index; i+2U<mesh.indices.size(); i+=3U) {
        const auto a=mesh.indices[i], b=mesh.indices[i+1U], c=mesh.indices[i+2U];
        if (a<first_vertex || b<first_vertex || c<first_vertex ||
            a>=mesh.vertices.size() || b>=mesh.vertices.size() || c>=mesh.vertices.size()) continue;
        const auto top=std::max({mesh.vertices[a].position[1],
            mesh.vertices[b].position[1],mesh.vertices[c].position[1]});
        if (top<=ground+foundation_clearance) continue;
        eligible[a-first_vertex]=eligible[b-first_vertex]=eligible[c-first_vertex]=1U;
    }
    const auto marker=damage_band==7U ? burned_shell_marker :
        damage_band<<fire_damage_shift;
    for (auto i=first_vertex; i<mesh.vertices.size(); ++i)
        if (eligible[i-first_vertex] != 0U) mesh.vertices[i].asset_material |= marker;
}

std::uint32_t window_use_code(assets::GrowableBuildingUse use) noexcept {
    switch (use) {
    case assets::GrowableBuildingUse::Residential: return 0U;
    case assets::GrowableBuildingUse::Commercial: return 1U;
    case assets::GrowableBuildingUse::Industrial: return 2U;
    case assets::GrowableBuildingUse::Office: return 3U;
    default: return 0U;
    }
}

std::uint8_t construction_step(const building::BuildingEntity& building,
    std::uint64_t tick) noexcept {
    const auto elapsed = tick > building.construction_started_tick ?
        tick - building.construction_started_tick : 0U;
    const auto duration = std::max<std::uint64_t>(1U, building.construction_duration);
    return static_cast<std::uint8_t>(std::min(construction_steps,
        static_cast<std::uint64_t>(static_cast<long double>(elapsed) *
            construction_steps / duration)));
}

assets::AssetDocument construction_proxy(const assets::AssetDocument& source,
    std::uint8_t step) {
    assets::AssetDocument proxy;
    proxy.id = assets::make_test_asset_uuid(0x434F4E5354525543ULL);
    proxy.name = "Construction proxy";
    proxy.asset_type = assets::AssetBuilderType::Building;
    proxy.materials = {
        {"Concrete", "concrete001", 0.02F, 0.92F, 0.0F, {0.48F,0.50F,0.52F,1.0F}, 2.0F},
        {"Structure", "totan", 0.12F, 0.62F, 0.0F, {0.34F,0.38F,0.42F,1.0F}, 3.0F},
        {"Safety", "", 0.03F, 0.82F, 0.0F, {0.96F,0.48F,0.08F,1.0F}, 4.0F},
        {"Scaffold", "", 0.16F, 0.58F, 0.0F, {0.48F,0.56F,0.58F,1.0F}, 3.0F},
        {"Enclosure", "concrete001", 0.04F, 0.86F, 0.0F, {0.68F,0.70F,0.68F,1.0F}, 3.0F},
    };
    const auto progress = std::clamp(static_cast<float>(step) /
        static_cast<float>(construction_steps), 0.08F, 1.0F);
    // Four semantic phases remain legible even when simulation updates skip
    // several of the 16 cache steps: ground works, structural frame, envelope,
    // and fit-out. Temporary geometry is owned by this proxy and disappears as
    // soon as the authoritative lifecycle becomes Active.
    const auto phase = std::min<std::uint8_t>(3U,
        static_cast<std::uint8_t>(step * 4U / (construction_steps + 1U)));
    float full_height = 3.0F;
    for (const auto& object : source.objects)
        full_height = std::max(full_height, object.position[1] + object.dimensions[1] * 0.5F);
    assets::AssetObject foundation;
    foundation.id = 1U;
    foundation.name = "Foundation";
    foundation.position = {0.0F, 0.15F, 0.0F};
    const bool photo_site=assets::photo_building_sites::owns_lot(source);
    foundation.dimensions = {photo_site ? source.growable.footprint_width-.04F : source.growable.footprint_width * 1.04F, 0.3F,
        photo_site ? source.growable.footprint_depth-.04F : source.growable.footprint_depth * 1.04F};
    foundation.face_materials.fill(0U);
    proxy.objects.push_back(foundation);
    const auto built_height = phase == 0U ? std::min(1.1F, full_height * 0.10F) :
        std::max(1.2F, full_height * progress);
    const auto frame_width = std::max(0.8F, source.growable.footprint_width * 0.82F);
    const auto frame_depth = std::max(0.8F, source.growable.footprint_depth * 0.82F);
    const auto column_width = std::clamp(std::min(frame_width, frame_depth) * 0.055F,
        0.14F, 0.32F);
    std::uint32_t object_id = 2U;
    const auto add_box = [&proxy, &object_id](std::string name,
        std::array<float, 3> position, std::array<float, 3> dimensions,
        std::uint16_t material) {
        assets::AssetObject object;
        object.id = object_id++;
        object.name = std::move(name);
        object.position = position;
        object.dimensions = dimensions;
        object.face_materials.fill(material);
        proxy.objects.push_back(std::move(object));
    };
    const auto half_x = frame_width * 0.5F - column_width * 0.5F;
    const auto half_z = frame_depth * 0.5F - column_width * 0.5F;
    // Complete sites reserve the full lot already; their temporary works also
    // remain inside that reservation throughout all construction phases.
    const auto site_half_x = photo_site ? source.growable.footprint_width*.5F-.06F : source.growable.footprint_width * 0.54F;
    const auto site_half_z = photo_site ? source.growable.footprint_depth*.5F-.06F : source.growable.footprint_depth * 0.54F;
    // A compact Japanese-style temporary perimeter gives the construction
    // footprint a readable boundary without paving the complete parcel.
    // The street-facing gate must remain open throughout construction. A
    // sealed orange rectangle implied a site with no delivery/worker access.
    const auto gate_width=std::min(3.2F,site_half_x*.80F);
    const auto fence_width=site_half_x-gate_width*.5F;
    for(const auto side:{-1.F,1.F})
        add_box("Site fence beside gate", {side*(gate_width*.5F+fence_width*.5F),.78F,site_half_z},
            {fence_width,1.55F,.08F},2U);
    add_box("Site delivery threshold", {0,.035F,site_half_z-.30F},
        {gate_width,.07F,.70F},0U);
    add_box("Site fence back", {0.0F, 0.78F, -site_half_z},
        {site_half_x * 2.0F, 1.55F, 0.08F}, 2U);
    add_box("Site fence left", {-site_half_x, 0.78F, 0.0F},
        {0.08F, 1.55F, site_half_z * 2.0F}, 2U);
    add_box("Site fence right", {site_half_x, 0.78F, 0.0F},
        {0.08F, 1.55F, site_half_z * 2.0F}, 2U);

    if (phase == 0U) {
        // Rebar starters and a lowered central pad distinguish ground works
        // from a miniature completed building.
        for (const auto x : {-half_x, half_x}) {
            for (const auto z : {-half_z, half_z})
                add_box("Rebar starter", {x, 0.34F, z},
                    {0.10F, 0.68F, 0.10F}, 1U);
        }
    }
    if(site_half_x>2.0F && site_half_z>2.0F) {
        // Deliveries move from reinforcing steel to stacked finish panels as
        // construction advances. They stay beside, never across, the gate.
        const auto stack_x=-site_half_x*.72F;
        const auto stack_z=site_half_z*.62F;
        const auto stack_count=phase<2U?4U:2U;
        for(unsigned item=0;item<stack_count;++item)
            add_box(phase<2U?"Rebar delivery bundle":"Finish panel stack",
                {stack_x,.10F+item*.085F,stack_z},{.70F,.065F,1.15F},phase<2U?1U:4U);
        add_box("Site material pallet",{stack_x,.045F,stack_z},{.82F,.09F,1.24F},3U);
    }
    if(phase>=1U && phase<=2U && full_height>15.F && site_half_x>3.F && site_half_z>3.F) {
        const auto crane_x=site_half_x*.72F, crane_z=-site_half_z*.65F;
        const auto crane_height=built_height+2.6F;
        add_box("Temporary crane mast",{crane_x,crane_height*.5F,crane_z},{.24F,crane_height,.24F},2U);
        add_box("Temporary crane jib",{0,crane_height,crane_z},{site_half_x*1.6F,.17F,.22F},2U);
        add_box("Crane hoist cable",{-site_half_x*.55F,crane_height-1.2F,crane_z},{.025F,2.4F,.025F},1U);
        add_box("Crane hoist hook",{-site_half_x*.55F,crane_height-2.4F,crane_z},{.12F,.16F,.09F},2U);
    }
    for (const auto x : {-half_x, half_x}) {
        for (const auto z : {-half_z, half_z}) {
            add_box("Steel column", {x, built_height * 0.5F + 0.3F, z},
                {column_width, built_height, column_width}, 1U);
        }
    }
    constexpr float floor_height = 3.0F;
    const auto slab_count = std::clamp(static_cast<unsigned>(
        std::ceil(built_height / floor_height)), 1U, 6U);
    for (unsigned floor = 0U; floor < slab_count; ++floor) {
        const auto floor_y = slab_count == 1U ? 0.45F :
            0.45F + (built_height - 0.45F) * static_cast<float>(floor) /
                static_cast<float>(slab_count - 1U);
        add_box("Floor slab", {0.0F, floor_y + 0.3F, 0.0F},
            {frame_width, 0.16F, frame_depth}, 0U);
    }
    if (phase <= 1U) {
        // Orange top beams make the structural phase unmistakable.
        add_box("Safety beam front", {0.0F, built_height + 0.3F, half_z},
            {frame_width, 0.13F, column_width}, 2U);
        add_box("Safety beam back", {0.0F, built_height + 0.3F, -half_z},
            {frame_width, 0.13F, column_width}, 2U);
        add_box("Safety beam left", {-half_x, built_height + 0.3F, 0.0F},
            {column_width, 0.13F, frame_depth}, 2U);
        add_box("Safety beam right", {half_x, built_height + 0.3F, 0.0F},
            {column_width, 0.13F, frame_depth}, 2U);
        if(phase==1U) {
            // Opaque temporary sheeting encloses structural work. Large worlds
            // can open with many real construction sites; their floors should
            // not resemble missing finished-building meshes or wire cages.
            add_box("Structural work enclosure",{0.0F,built_height*.5F+.3F,0.0F},
                {frame_width-.08F,built_height,frame_depth-.08F},4U);
            add_box("Temporary weather roof",{0.0F,built_height+.32F,0.0F},
                {frame_width,.10F,frame_depth},0U);
        }
    } else {
        const auto enclosure_height = built_height * (phase == 2U ? 0.58F : 0.92F);
        add_box("Envelope front", {0.0F, enclosure_height * 0.5F + 0.3F, half_z},
            {frame_width, enclosure_height, 0.12F}, 4U);
        add_box("Envelope back", {0.0F, enclosure_height * 0.5F + 0.3F, -half_z},
            {frame_width, enclosure_height, 0.12F}, 4U);
        add_box("Envelope left", {-half_x, enclosure_height * 0.5F + 0.3F, 0.0F},
            {0.12F, enclosure_height, frame_depth}, 4U);
        add_box("Envelope right", {half_x, enclosure_height * 0.5F + 0.3F, 0.0F},
            {0.12F, enclosure_height, frame_depth}, 4U);
        add_box("Temporary weather roof",{0.0F,built_height+.32F,0.0F},
            {frame_width,.10F,frame_depth},0U);
        // Four corner scaffold masts are enough to read as temporary works at
        // street distance without becoming a dense moire cage at Block LOD.
        for (const auto x : {-site_half_x, site_half_x}) {
            for (const auto z : {-site_half_z, site_half_z})
                add_box("Scaffold mast", {x, built_height * 0.5F + 0.2F, z},
                    {0.08F, built_height, 0.08F}, 3U);
        }
    }

    const bool crane_site = phase < 3U &&
        (full_height >= 14.0F || frame_width * frame_depth >= 120.0F);
    if (crane_site) {
        const auto mast_height = std::max(8.0F, built_height + 3.0F);
        const auto crane_x = site_half_x * 0.72F;
        const auto crane_z = -site_half_z * 0.72F;
        add_box("Tower crane mast", {crane_x, mast_height * 0.5F, crane_z},
            {0.24F, mast_height, 0.24F}, 2U);
        add_box("Tower crane jib", {crane_x - frame_width * 0.18F,
            mast_height, crane_z}, {frame_width * 1.25F, 0.20F, 0.20F}, 2U);
        add_box("Tower crane counterweight", {crane_x + frame_width * 0.42F,
            mast_height - 0.18F, crane_z}, {0.75F, 0.58F, 0.58F}, 0U);
        add_box("Tower crane hook", {crane_x - frame_width * 0.42F,
            mast_height - 1.45F, crane_z}, {0.07F, 2.8F, 0.07F}, 1U);
    }
    return proxy;
}

constexpr std::uint32_t far_facade_cutoff_mask = 0xff00U;
constexpr std::uint32_t far_facade_cutoff = 0x5a00U;
// Far massing houses: same shader window grid, dimmer night rooms.
constexpr std::uint32_t far_facade_cutoff_low_rise = 0x5b00U;

bool ordinary_opaque_building_vertex(const RoadRenderVertex& vertex) noexcept {
    return (vertex.road_flags & authored_material_marker) != 0U &&
        (vertex.asset_material & 0x40000001U) == 0U &&
        (vertex.asset_material & 0x08000000U) == 0U;
}

// Overview massing prototype switch; read once per process like
// hidden_box_faces_enabled() in asset_preview.cpp.
bool far_massing_enabled() {
    static const bool enabled = [] {
#ifdef _MSC_VER
        std::size_t size = 0;
        char value[2]{};
        return getenv_s(&size, value, sizeof(value), "METROPLEX_EXPERIMENTAL_FAR_MASSING") == 0 &&
            size == 2U && value[0] == '1';
#else
        const auto* value = std::getenv("METROPLEX_EXPERIMENTAL_FAR_MASSING");
        return value && std::string_view(value) == "1";
#endif
    }();
    return enabled;
}

// Walls, roofs, floor bands and opening closures keep the shell watertight;
// exposed glazing is Plane kind and survives the Box filter below with them.
bool far_massing_keeps_silhouette(const assets::AssetObject& object) {
    const auto& name = object.name;
    if (object.kind != assets::AssetObjectKind::Box) return true;
    return name.find("wall") != std::string::npos || name.find("roof") != std::string::npos ||
        name.find("ridge") != std::string::npos || name.find("soffit") != std::string::npos ||
        name.find("fascia") != std::string::npos || name.find("opening") != std::string::npos ||
        name.find("shutter") != std::string::npos;
}

// Mirrors rotate_xyz() in asset_preview.cpp so merged roof strips land exactly
// on the planes the procedural generators emitted.
std::array<float, 3> far_massing_rotate(const std::array<float, 3>& point,
    const std::array<float, 3>& degrees) noexcept {
    constexpr float rad = 3.14159265358979323846F / 180.F;
    const float cx = std::cos(degrees[0] * rad), sx = std::sin(degrees[0] * rad);
    const float cy = std::cos(degrees[1] * rad), sy = std::sin(degrees[1] * rad);
    const float cz = std::cos(degrees[2] * rad), sz = std::sin(degrees[2] * rad);
    const std::array<float, 3> x{point[0], point[1] * cx - point[2] * sx,
        point[1] * sx + point[2] * cx};
    const std::array<float, 3> y{x[0] * cy + x[2] * sy, x[1], -x[0] * sy + x[2] * cy};
    return {y[0] * cz - y[1] * sz, y[0] * sz + y[1] * cz, y[2]};
}

float far_massing_dot(const std::array<float, 3>& a, const std::array<float, 3>& b) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Object-local axes of the roof strip families: step direction along the roof
// line, constant across dimension, the dimension that follows the roof line,
// and the thin plate axis. Slope plates tile hip and mansard rings (the
// across extent shrinks ring by ring); infill strips tile gable attics and
// shed cheeks (their height shrinks toward the eaves).
struct FarMassingStrip {
    unsigned step, across, changing, plate;
    bool slope;
};

bool far_massing_strip_axes(const std::string& name, FarMassingStrip& strip) {
    if (name.find("thick pitched roof") != std::string::npos) {
        strip = {0U, 2U, 2U, 1U, true};
        return true;
    }
    if (name.find("thick end roof") != std::string::npos) {
        strip = {2U, 0U, 0U, 1U, true};
        return true;
    }
    if (name.find("closed gable infill") != std::string::npos ||
        name.find("shed end infill") != std::string::npos ||
        name.find("butterfly end closure") != std::string::npos) {
        strip = {0U, 2U, 1U, 2U, false};
        return true;
    }
    if (name.find("sawtooth end cheek") != std::string::npos ||
        name.find("rear shed cheek infill") != std::string::npos) {
        strip = {2U, 0U, 1U, 0U, false};
        return true;
    }
    return false;
}

// Coarsen the fine roof strip staircases: runs of coplanar neighbouring strips
// merge into one box. The shrinking dimension takes the run's smallest value,
// so a merged strip never rises above the roof line and never reaches past a
// hip edge. Runs stop once the shrink crosses the tolerance the hip corner
// flashings, eave boards and roof overhang can still hide.
void far_massing_merge_roof_strips(assets::AssetDocument& document) {
    struct Part {
        std::size_t index{};
        FarMassingStrip strip{};
        std::array<float, 3> position{}, step{}, across{}, normal{};
        float u{}, du{}, changing{}, plate{}, base{};
    };
    struct Group {
        const std::string* name{};
        std::array<float, 3> rotation{};
        std::vector<Part> parts;
    };
    std::vector<Group> groups;
    for (std::size_t i = 0U; i < document.objects.size(); ++i) {
        const auto& object = document.objects[i];
        Part part;
        part.index = i;
        if (object.kind != assets::AssetObjectKind::Box ||
            !far_massing_strip_axes(object.name, part.strip)) continue;
        std::array<std::array<float, 3>, 3> basis{};
        for (unsigned ax = 0U; ax < 3U; ++ax) {
            std::array<float, 3> local{};
            local[ax] = 1.F;
            basis[ax] = far_massing_rotate(local, object.rotation_degrees);
        }
        // Infill strips rise from one shared base, so strip height must map to world Y.
        if (!part.strip.slope && (std::abs(basis[1][0]) > .001F || std::abs(basis[1][2]) > .001F))
            continue;
        part.position = object.position;
        part.step = basis[part.strip.step];
        part.across = basis[part.strip.across];
        part.normal = basis[part.strip.plate];
        part.u = far_massing_dot(part.step, part.position);
        part.du = object.dimensions[part.strip.step];
        part.changing = object.dimensions[part.strip.changing];
        part.plate = object.dimensions[part.strip.plate];
        part.base = part.position[1] - part.changing * .5F;
        Group* target = nullptr;
        for (auto& group : groups) {
            if (group.parts.empty() || *group.name != object.name ||
                group.rotation != object.rotation_degrees) continue;
            const Part& head = group.parts[0];
            const std::array<float, 3> delta{part.position[0] - head.position[0],
                part.position[1] - head.position[1], part.position[2] - head.position[2]};
            if (std::abs(far_massing_dot(head.normal, delta)) > .05F) continue;
            if (part.strip.slope) {
                // Ring plates must share the roof plane and its across line.
                if (std::abs(far_massing_dot(head.across, delta)) > .05F) continue;
                if (std::abs(part.plate - head.plate) > .01F) continue;
            } else {
                if (std::abs(part.plate - head.plate) > .005F) continue;
                if (std::abs(part.base - head.base) > .05F) continue;
            }
            target = &group;
            break;
        }
        if (target == nullptr) {
            groups.emplace_back();
            groups.back().name = &object.name;
            groups.back().rotation = object.rotation_degrees;
            groups.back().parts.push_back(part);
        } else {
            target->parts.push_back(part);
        }
    }
    std::vector<assets::AssetObject> merged;
    std::vector<char> merged_away(document.objects.size(), 0);
    for (auto& group : groups) {
        auto& parts = group.parts;
        std::sort(parts.begin(), parts.end(),
            [](const Part& a, const Part& b) { return a.u < b.u; });
        for (std::size_t p = 0U; p < parts.size();) {
            std::size_t last = p;
            float run_high = parts[p].changing, run_low = parts[p].changing;
            const float budget = parts[p].strip.slope ? .9F : .6F;
            while (last + 1U < parts.size() && last + 1U - p < 8U) {
                const Part& next = parts[last + 1U];
                const auto& first = document.objects[parts[p].index];
                const auto& neighbour = document.objects[next.index];
                if (std::abs((next.u - parts[last].u) -
                        (parts[last].du + next.du) * .5F) > .06F) break;
                if (first.array_count != neighbour.array_count ||
                    first.array_spacing != neighbour.array_spacing) break;
                const float high = std::max(run_high, next.changing);
                const float low = std::min(run_low, next.changing);
                if (high - low > budget) break;
                run_high = high;
                run_low = low;
                ++last;
            }
            if (last == p) {
                ++p;
                continue;
            }
            const Part& a = parts[p];
            const Part& b = parts[last];
            assets::AssetObject glue = document.objects[a.index];
            const float low = a.u - a.du * .5F, high = b.u + b.du * .5F;
            const float shift = (low + high) * .5F - a.u;
            for (unsigned ax = 0U; ax < 3U; ++ax) glue.position[ax] += shift * a.step[ax];
            glue.dimensions[a.strip.step] = high - low;
            glue.dimensions[a.strip.changing] = run_low;
            if (!a.strip.slope) {
                float base = a.base;
                for (std::size_t q = p; q <= last; ++q) base = std::min(base, parts[q].base);
                glue.position[1] = base + run_low * .5F;
            }
            merged.push_back(std::move(glue));
            for (std::size_t q = p; q <= last; ++q) merged_away[parts[q].index] = 1;
            p = last + 1U;
        }
    }
    if (merged.empty()) return;
    std::uint32_t next_id = 1U;
    for (const auto& object : document.objects) next_id = std::max(next_id, object.id + 1U);
    for (auto& object : merged) object.id = next_id++;
    std::vector<assets::AssetObject> coarser;
    coarser.reserve(document.objects.size());
    for (std::size_t i = 0U; i < document.objects.size(); ++i)
        if (merged_away[i] == 0) coarser.push_back(std::move(document.objects[i]));
    for (auto& object : merged) coarser.push_back(std::move(object));
    document.objects = std::move(coarser);
}

// Drop the small parts a distant overview camera cannot resolve, then replace
// the hole-cut "aperture wall" fragments of each facade plane with one solid
// slab. Windows become painted wall; roof shapes and colors stay untouched.
void far_massing_document(assets::AssetDocument& document) {
    std::erase_if(document.objects, [](const assets::AssetObject& object) {
        const auto& name = object.name;
        // Glazing panes and boards behind the merged slabs stay occluded.
        if (object.kind == assets::AssetObjectKind::Plane &&
            (name.find("recessed window") != std::string::npos ||
                name.find("entrance door") != std::string::npos ||
                name.find("dark broken opening") != std::string::npos)) return true;
        // Sash frames and opening boards too thin to resolve at range.
        if (object.kind == assets::AssetObjectKind::Box &&
            name.find("opening") != std::string::npos) {
            auto spans = object.dimensions;
            std::sort(spans.begin(), spans.end());
            if (spans[0] <= .06F) return true;
        }
        if (far_massing_keeps_silhouette(object)) return false;
        auto spans = object.dimensions;
        std::sort(spans.begin(), spans.end());
        return spans[1] <= .6F || spans[1] * spans[2] <= 4.F;
    });
    far_massing_merge_roof_strips(document);
    const auto aperture_wall = [](const assets::AssetObject& object) {
        return object.kind == assets::AssetObjectKind::Box &&
            object.rotation_degrees == std::array<float, 3>{} &&
            object.name.find("aperture wall") != std::string::npos;
    };
    struct FacadePart { float low_u, high_u, low_y, high_y; std::uint16_t material; };
    struct FacadePlane { unsigned axis; float plane, depth; std::vector<FacadePart> parts; };
    std::vector<FacadePlane> planes;
    for (const auto& object : document.objects) {
        if (!aperture_wall(object)) continue;
        const unsigned axis = object.dimensions[0] <= object.dimensions[2] ? 0U : 2U;
        const unsigned u = axis == 0U ? 2U : 0U;
        FacadePlane* target = nullptr;
        for (auto& candidate : planes)
            if (candidate.axis == axis && std::abs(candidate.plane - object.position[axis]) < .01F) {
                target = &candidate;
                break;
            }
        if (target == nullptr) {
            target = &planes.emplace_back();
            target->axis = axis;
            target->plane = object.position[axis];
            target->depth = object.dimensions[axis];
        }
        target->depth = std::max(target->depth, object.dimensions[axis]);
        for (std::uint32_t ax = 0; ax < object.array_count[0]; ++ax)
            for (std::uint32_t ay = 0; ay < object.array_count[1]; ++ay)
                for (std::uint32_t az = 0; az < object.array_count[2]; ++az) {
                    const std::array<float, 3> offset{static_cast<float>(ax) * object.array_spacing[0],
                        static_cast<float>(ay) * object.array_spacing[1],
                        static_cast<float>(az) * object.array_spacing[2]};
                    const float center_u = object.position[u] + offset[u];
                    const float center_y = object.position[1] + offset[1];
                    target->parts.push_back({center_u - object.dimensions[u] * .5F,
                        center_u + object.dimensions[u] * .5F,
                        center_y - object.dimensions[1] * .5F,
                        center_y + object.dimensions[1] * .5F,
                        object.face_materials[0]});
                }
    }
    if (planes.empty()) return;
    std::erase_if(document.objects, [](const assets::AssetObject& object) {
        return object.kind == assets::AssetObjectKind::Box &&
            object.name.find("aperture wall") != std::string::npos;
    });
    std::uint32_t next_id = 1U;
    for (const auto& object : document.objects) next_id = std::max(next_id, object.id + 1U);
    // Merge fragments into slabs; gaps wider than a window opening stay open
    // so separate wings of the same facade plane remain separate.
    constexpr float wing_gap = 1.5F;
    for (auto& plane : planes) {
        std::sort(plane.parts.begin(), plane.parts.end(), [](const FacadePart& a, const FacadePart& b) {
            return a.low_u < b.low_u;
        });
        std::size_t first = 0U;
        while (first < plane.parts.size()) {
            std::size_t last = first;
            float high_u = plane.parts[first].high_u;
            while (last + 1U < plane.parts.size() && plane.parts[last + 1U].low_u <= high_u + wing_gap) {
                ++last;
                high_u = std::max(high_u, plane.parts[last].high_u);
            }
            float low_y = plane.parts[first].low_y, high_y = plane.parts[first].high_y;
            for (std::size_t i = first; i <= last; ++i) {
                low_y = std::min(low_y, plane.parts[i].low_y);
                high_y = std::max(high_y, plane.parts[i].high_y);
            }
            const float low_u = plane.parts[first].low_u;
            const float span_u = high_u - low_u, span_y = high_y - low_y;
            if (span_u > .01F && span_y > .01F && plane.depth > .01F) {
                assets::AssetObject facade;
                facade.id = next_id++;
                facade.name = "[lod:body] far massing wall";
                facade.position[plane.axis] = plane.plane;
                facade.position[plane.axis == 0U ? 2U : 0U] = (low_u + high_u) * .5F;
                facade.position[1] = (low_y + high_y) * .5F;
                facade.dimensions[plane.axis] = plane.depth;
                facade.dimensions[plane.axis == 0U ? 2U : 0U] = span_u;
                facade.dimensions[1] = span_y;
                facade.face_materials.fill(plane.parts[first].material);
                document.objects.push_back(std::move(facade));
            }
            first = last + 1U;
        }
    }
}

void normalize_far_facade_cutoff(RoadRenderVertex& vertex) noexcept {
    if (ordinary_opaque_building_vertex(vertex) &&
        ((vertex.asset_material & far_facade_cutoff_mask) == far_facade_cutoff ||
         (vertex.asset_material & far_facade_cutoff_mask) == far_facade_cutoff_low_rise))
        vertex.asset_material = (vertex.asset_material & ~far_facade_cutoff_mask) | 0x8000U;
}

// The authored distant variants replace some high-rise window grids with a
// single wall. The aerial shader can restore their appearance without putting
// the individual openings back into the mesh. On opaque authored material the
// alpha-cutoff byte is unused; 0x5a is reserved here for those broad walls.
// Keep texture IDs, UVs, retail/window metadata and the remaining bits intact.
// low_rise relaxes the size limits so the merged wall slabs of far massing
// houses also get the shader-rebuilt window grid (dark openings, lit rooms at night).
void mark_far_facades(RoadRenderMesh& mesh, assets::GrowableBuildingUse use, bool low_rise = false) {
    // A user-authored opaque cutoff happens to quantize to 0x5a sometimes.
    // It has no alpha-test meaning on these ordinary surfaces, so normalize it
    // before applying the marker to the selected triangles below.
    for (auto& vertex : mesh.vertices) normalize_far_facade_cutoff(vertex);
    if (use == assets::GrowableBuildingUse::Industrial) return;
    const auto eligible = [&](const RoadRenderVertex& vertex) {
        const auto texture = authored_texture_index(vertex);
        const auto roughness = (vertex.road_flags >> 8U) & 255U;
        const auto reflectivity = vertex.road_flags & 255U;
        const auto emission = (vertex.road_flags >> 16U) & 255U;
        const auto minimum = std::min({vertex.color[0], vertex.color[1], vertex.color[2]});
        const auto maximum = std::max({vertex.color[0], vertex.color[1], vertex.color[2]});
        return ordinary_opaque_building_vertex(vertex) && vertex.color[3] >= .999F && vertex.color[3] < 1.01F &&
            (vertex.asset_material & storefront_glazing_material_marker) == 0U &&
            !(texture >= 15U && texture <= 22U) && roughness >= 140U &&
            reflectivity <= 90U && emission <= 6U && maximum >= .24F && maximum - minimum <= .35F;
    };
    for (std::size_t i = 0; i + 2U < mesh.indices.size(); i += 3U) {
        const auto ia = mesh.indices[i], ib = mesh.indices[i + 1U], ic = mesh.indices[i + 2U];
        if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) continue;
        auto& a = mesh.vertices[ia];
        auto& b = mesh.vertices[ib];
        auto& c = mesh.vertices[ic];
        if (!eligible(a) || !eligible(b) || !eligible(c) ||
            a.road_flags != b.road_flags || a.road_flags != c.road_flags ||
            authored_texture_index(a) != authored_texture_index(b) ||
            authored_texture_index(a) != authored_texture_index(c)) continue;
        const float abx = b.position[0] - a.position[0], aby = b.position[1] - a.position[1],
            abz = b.position[2] - a.position[2];
        const float acx = c.position[0] - a.position[0], acy = c.position[1] - a.position[1],
            acz = c.position[2] - a.position[2];
        const float nx = aby * acz - abz * acy, ny = abz * acx - abx * acz,
            nz = abx * acy - aby * acx;
        const float normal_length_squared = nx * nx + ny * ny + nz * nz;
        const float height = std::max({a.position[1], b.position[1], c.position[1]}) -
            std::min({a.position[1], b.position[1], c.position[1]});
        const auto horizontal_span_squared = [](const RoadRenderVertex& p, const RoadRenderVertex& q) {
            const auto dx = p.position[0] - q.position[0], dz = p.position[2] - q.position[2];
            return dx * dx + dz * dz;
        };
        const auto width_squared = std::max({horizontal_span_squared(a,b),
            horizontal_span_squared(a,c), horizontal_span_squared(b,c)});
        if (normal_length_squared < 1.e-6F || ny * ny > normal_length_squared * .01F ||
            height < (low_rise ? 2.6F : 9.F) || width_squared < (low_rise ? 9.F : 36.F)) continue;
        for (auto* vertex : {&a, &b, &c})
            vertex->asset_material = (vertex->asset_material & ~far_facade_cutoff_mask) |
                (low_rise ? far_facade_cutoff_low_rise : far_facade_cutoff);
    }
}

bool append_transformed(RoadRenderMesh& destination, const RoadRenderMesh& source,
    const building::ParcelRecord& parcel, float scale, float ground_height,
    std::uint64_t visual_seed, assets::GrowableBuildingUse use,
    assets::GrowableBuildingDensity density,
    float vertical_scale = 1.0F,
    const BuildingDataOverlayColor* overlay_color = nullptr,
    bool explicit_appearance = false,
    bool far_facade_tags = false) {
    if (destination.vertices.size() + source.vertices.size() > maximum_vertices ||
        destination.indices.size() + source.indices.size() > maximum_indices) return false;
    const auto base = static_cast<std::uint32_t>(destination.vertices.size());
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    const auto variation = building_visual_variation(visual_seed, use);
    const auto lighting_pattern = static_cast<std::uint32_t>(variation.hash & 0x0FU);
    const auto lighting_metadata = window_schedule_marker |
        (window_use_code(use) << window_use_shift) |
        (lighting_pattern << window_pattern_shift);
    const auto tint = building_material_tint(parcel, variation.hash, use, density);
    const auto district_x = static_cast<std::int64_t>(std::floor(parcel.footprint.center_x / 64.0));
    const auto district_z = static_cast<std::int64_t>(std::floor(parcel.footprint.center_z / 64.0));
    const auto district_seed = splitmix64(static_cast<std::uint64_t>(district_x) *
        0x9E3779B97F4A7C15ULL ^ static_cast<std::uint64_t>(district_z) *
        0xBF58476D1CE4E5B9ULL ^ static_cast<std::uint64_t>(use) *
        0xD6E8FEB86659FD93ULL);
    // Roofs vary from building to building; upper bits keep each district's
    // wall family coherent. All values come from stable parcel/visual identity.
    const auto palette_key = (district_seed & ~0x1FFULL) |
        (splitmix64(variation.hash) & 0x1FFULL);
    const bool automatic_signs=assets::procgen::automatic_building_signage_enabled();
    const auto generic_storefront_texture = automatic_signs &&
        use==assets::GrowableBuildingUse::Commercial ?
        select_japanese_sign_texture(
            density==assets::GrowableBuildingDensity::High ?
                JapaneseSignRole::UrbanStorefront : JapaneseSignRole::RuralStorefront,
            static_cast<std::int64_t>(std::floor(parcel.footprint.center_x/64.0)),
            static_cast<std::int64_t>(std::floor(parcel.footprint.center_z/64.0)),
            visual_seed) : 46U;
    const auto required_vertices = destination.vertices.size() + source.vertices.size();
    if (required_vertices > destination.vertices.capacity()) {
        // Exact-size reserve on every building repeatedly copies the entire
        // accumulated city. Grow geometrically while retaining the hard cap.
        destination.vertices.reserve(std::min(maximum_vertices,
            std::max(required_vertices, destination.vertices.capacity() +
                destination.vertices.capacity() / 2U)));
    }
    const auto sign_centers=japanese_sign_face_centers(source);
    std::size_t source_index=0;
    for (auto vertex : source.vertices) {
        if (!far_facade_tags) normalize_far_facade_cutoff(vertex);
        const auto x = vertex.position[0] * scale;
        const auto z = vertex.position[2] * scale;
        vertex.position[0] = static_cast<float>(parcel.footprint.center_x) + x * cosine - z * sine;
        const float sign_center=sign_centers[source_index++];
        vertex.position[1] = japanese_sign_world_height(vertex.position[1],sign_center,
            scale,variation.height_factor,vertical_scale,ground_height);
        vertex.position[2] = static_cast<float>(parcel.footprint.center_z) + x * sine + z * cosine;
        if (overlay_color != nullptr) {
            std::copy(overlay_color->begin(), overlay_color->end(), vertex.color);
            vertex.road_coordinates[0] = 0.0F;
            vertex.road_coordinates[1] = 0.0F;
            vertex.road_profile = 0U;
            vertex.road_flags = 0U;
            vertex.asset_material = data_overlay_material_marker;
            vertex.authored_texture_id = 0U;
        } else if((vertex.asset_material&0x0c000000U)==0x0c000000U && (vertex.asset_material&(1U<<29U))!=0U && vertex.road_profile==0U){
            // Shared landscape leaf cards retain their mask/normal metadata;
            // building window schedules must not overwrite those packed bits.
        } else {
            // ID 46 is the generic storefront placeholder authored into the
            // reusable catalogue. Resolve it once per building, never per
            // vertex/face. Dedicated identities and office/wayfinding signs
            // have distinct IDs and deliberately remain untouched.
            if (automatic_signs && authored_texture_index(vertex)==46U &&
                !(retail_profile(vertex.road_profile,vertex.asset_material) && (vertex.asset_material&4U)!=0U)) {
                vertex.road_flags=(vertex.road_flags&~(0x7fU<<24U))|
                    ((generic_storefront_texture&0x7fU)<<24U);
            }
            const auto texture_id = authored_texture_index(vertex);
            if (!explicit_appearance) {
                const auto material_color = authored_building_material_color(
                    {vertex.color[0], vertex.color[1], vertex.color[2]}, texture_id,
                    use, density, palette_key);
                vertex.color[0] = std::clamp(material_color[0] * tint[0], 0.0F, 1.0F);
                vertex.color[1] = std::clamp(material_color[1] * tint[1], 0.0F, 1.0F);
                vertex.color[2] = std::clamp(material_color[2] * tint[2], 0.0F, 1.0F);
            }
            vertex.asset_material |= lighting_metadata;
        }
        destination.vertices.push_back(vertex);
    }
    const auto required_indices = destination.indices.size() + source.indices.size();
    if (required_indices > destination.indices.capacity()) {
        destination.indices.reserve(std::min(maximum_indices,
            std::max(required_indices, destination.indices.capacity() +
                destination.indices.capacity() / 2U)));
    }
    for (const auto index : source.indices) destination.indices.push_back(base + index);
    return true;
}

void mark_building_weathering(RoadRenderMesh& mesh, std::size_t first,
    const building::BuildingEntity& building, std::uint8_t band) noexcept {
    const auto seed=building_weathering_seed(building) >> 2U;
    for (auto i=first;i<mesh.vertices.size();++i) {
        auto& word=mesh.vertices[i].authored_texture_id;
        word=pack_authored_building_metadata(word,band,authored_building_material(word),seed);
    }
}

std::uint32_t authored_material_flags(float reflectivity, float roughness,
    float emission = 0.0F) noexcept {
    const auto encode = [](float value) noexcept {
        return static_cast<std::uint32_t>(std::lround(
            std::clamp(value, 0.0F, 1.0F) * 255.0F));
    };
    return authored_material_marker | encode(reflectivity) |
        (encode(roughness) << 8U) | (encode(emission) << 16U);
}

bool append_local_box(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float center_y, float center_z, float width, float height, float depth,
    const std::array<float, 4>& color, std::uint32_t material,
    std::uint32_t asset_metadata = 0U) {
    if (mesh.vertices.size() + 8U > maximum_vertices ||
        mesh.indices.size() + 36U > maximum_indices || width <= 0.0F ||
        height <= 0.0F || depth <= 0.0F) return false;
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    const auto half_width = width * 0.5F;
    const auto half_depth = depth * 0.5F;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t upper = 0U; upper < 2U; ++upper) {
        for (std::uint32_t corner = 0U; corner < 4U; ++corner) {
            const auto local_x = center_x +
                ((corner == 0U || corner == 3U) ? -half_width : half_width);
            const auto local_z = center_z + (corner < 2U ? -half_depth : half_depth);
            RoadRenderVertex vertex{};
            vertex.position[0] = static_cast<float>(parcel.footprint.center_x) +
                local_x * cosine - local_z * sine;
            vertex.position[1] = center_y + static_cast<float>(upper) * height;
            vertex.position[2] = static_cast<float>(parcel.footprint.center_z) +
                local_x * sine + local_z * cosine;
            std::copy(color.begin(), color.end(), vertex.color);
            vertex.road_flags = material;
            // Keep the authored-building metadata contract uniform across the
            // main asset and its inexpensive lot dressing. Emission is still
            // zero unless the material explicitly requests it.
            vertex.asset_material = asset_metadata | window_schedule_marker;
            mesh.vertices.push_back(vertex);
        }
    }
    constexpr std::uint32_t faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
    return true;
}

// Small vertical cylinders provide a useful organic/industrial silhouette for
// tanks, gas bottles, masts and downpipes without introducing authored prop
// assets or a costly high-segment primitive.  Like append_local_box, the
// cylinder is specified in parcel-local coordinates and is rotated with its
// building, so dressing remains stable when a lot is turned.
bool append_local_cylinder(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    float center_x, float center_y, float center_z, float radius, float height,
    std::uint32_t segments, const std::array<float, 4>& color,
    std::uint32_t material, std::uint32_t asset_metadata = 0U) {
    // Keep the chord near 0.3 m so larger tanks and columns read round; tiny
    // props keep the caller's minimum.
    segments = std::clamp(std::max(segments, static_cast<std::uint32_t>(
        std::ceil(6.2831853F * radius / 0.30F))), 6U, 24U);
    const auto vertex_count = static_cast<std::size_t>(segments) * 2U + 2U;
    const auto index_count = static_cast<std::size_t>(segments) * 12U;
    if (mesh.vertices.size() + vertex_count > maximum_vertices ||
        mesh.indices.size() + index_count > maximum_indices || radius <= 0.0F ||
        height <= 0.0F) return false;
    const auto sine = static_cast<float>(std::sin(parcel.footprint.rotation));
    const auto cosine = static_cast<float>(std::cos(parcel.footprint.rotation));
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto append_vertex = [&](float local_x, float y, float local_z) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(parcel.footprint.center_x) +
            local_x * cosine - local_z * sine;
        vertex.position[1] = y;
        vertex.position[2] = static_cast<float>(parcel.footprint.center_z) +
            local_x * sine + local_z * cosine;
        std::copy(color.begin(), color.end(), vertex.color);
        vertex.road_flags = material;
        vertex.asset_material = asset_metadata | window_schedule_marker;
        mesh.vertices.push_back(vertex);
    };
    constexpr auto tau = std::numbers::pi_v<float> * 2.0F;
    for (std::uint32_t cap = 0U; cap < 2U; ++cap) {
        const auto y = center_y + static_cast<float>(cap) * height;
        for (std::uint32_t segment = 0U; segment < segments; ++segment) {
            const auto angle = tau * static_cast<float>(segment) /
                static_cast<float>(segments);
            append_vertex(center_x + radius * std::cos(angle), y,
                center_z + radius * std::sin(angle));
        }
    }
    // Separate cap centre vertices keep the winding and material contract
    // simple; this costs only two vertices per prop.
    append_vertex(center_x, center_y, center_z);
    append_vertex(center_x, center_y + height, center_z);
    const auto bottom_center = base + segments * 2U;
    const auto top_center = bottom_center + 1U;
    for (std::uint32_t segment = 0U; segment < segments; ++segment) {
        const auto next = (segment + 1U) % segments;
        const auto bottom = base + segment;
        const auto bottom_next = base + next;
        const auto top = base + segments + segment;
        const auto top_next = base + segments + next;
        mesh.indices.insert(mesh.indices.end(),
            {bottom, top, top_next, bottom, top_next, bottom_next,
             bottom_center, bottom_next, bottom,
             top_center, top, top_next});
    }
    return true;
}

// The fixture does not carry a presentation-only district enum through the
// renderer. Quantizing parcel coordinates gives nearby factory lots a shared
// visual tendency while the building seed still supplies local variation. A
// 48-metre cell is intentionally coarser than a parcel, so a production strip
// reads as a district at overview distance instead of as unrelated props.
std::uint32_t industrial_district_profile(const building::ParcelRecord& parcel,
    std::uint64_t building_hash) noexcept {
    const auto cell_x = static_cast<std::int64_t>(std::floor(
        parcel.footprint.center_x / 48.0));
    const auto cell_z = static_cast<std::int64_t>(std::floor(
        parcel.footprint.center_z / 48.0));
    const auto spatial_key = static_cast<std::uint64_t>(cell_x) *
        0x9E3779B97F4A7C15ULL ^ static_cast<std::uint64_t>(cell_z) *
        0xBF58476D1CE4E5B9ULL;
    const auto cell_hash = splitmix64(spatial_key ^ 0x1D157A1AULL);
    const auto cell_profile = static_cast<std::uint32_t>((cell_hash >> 18U) & 3U);
    // Keep the cell's character dominant (three out of four lots), but let
    // roughly one quarter of the result vary with the lot seed so the
    // district is not a repeated stamp.
    if ((building_hash & 3U) != 0U) return cell_profile;
    return (cell_profile + static_cast<std::uint32_t>((building_hash >> 24U) & 3U)) & 3U;
}

enum class LotDressingLayer { All, PermanentGround, OptionalDetails };

void append_lot_dressing(RoadRenderMesh& mesh, const building::ParcelRecord& parcel,
    const assets::AssetDocument& document, float scale, float ground_height,
    float foundation_depth,
    const building::BuildingEntity& building, std::uint64_t* prop_count = nullptr,
    GrowableBuildingMeshMetrics* phase2_metrics = nullptr,
    LotDressingLayer layer = LotDressingLayer::All,
    building::TenantAppearance tenant_appearance=building::TenantAppearance::Unspecified) {
    if (shrine::owns(document)) return;
    const CityDetailTuningScope tuning_scope;
    const auto detail_tuning = city_detail_tuning();
    const auto prop_chance = [detail_tuning](std::uint64_t value, std::uint64_t salt,
        std::uint32_t threshold) noexcept {
        return (splitmix64(value ^ salt) & 0xFFFFU) <
            static_cast<std::uint32_t>(std::min(65536.F,threshold*detail_tuning.service_density*detail_tuning.optional_density));
    };
    const auto seed = building.variation_seed == 0U ? building.id : building.variation_seed;
    const auto use = document.growable.use;
    const auto visual_variation = building_visual_variation(seed, use);
    const auto industrial_activity = use == assets::GrowableBuildingUse::Industrial ?
        industrial_activity_visual_profile(building) : IndustrialActivityVisualProfile{};
    const auto industrial_profile = use == assets::GrowableBuildingUse::Industrial ?
        industrial_district_profile(parcel, visual_variation.hash) : 0U;
    const auto parcel_width = static_cast<float>(parcel.footprint.width);
    const auto parcel_depth = static_cast<float>(parcel.footprint.depth);
    const auto building_width = std::min(parcel_width,
        std::max(1.0F, document.growable.footprint_width * scale));
    const auto building_depth = std::min(parcel_depth,
        std::max(1.0F, document.growable.footprint_depth * scale));
    const auto completed = building.lifecycle !=
        building::BuildingLifecycleState::UnderConstruction;
    // Generated documents own their complete lot and all service equipment.
    // Legacy dressing uses the lot dimensions as building dimensions and would
    // place a second entrance and facade fittings at the parcel boundary.
    if (completed && document.provenance.starts_with("Metroplex procedural building: ")) return;
    const auto append_box = [&](float x, float y, float z, float width, float height,
        float depth, const std::array<float, 4>& color, std::uint32_t material,
        std::uint32_t metadata = 0U) {
        const auto appended = append_local_box(mesh, parcel, x, y, z, width, height,
            depth, color, material, metadata);
        if (appended && prop_count != nullptr) ++*prop_count;
        return appended;
    };
    const auto add_box = [&](float x, float y, float z, float width, float height,
        float depth, const std::array<float, 4>& color, std::uint32_t material,
        std::uint32_t metadata = 0U) {
        return layer != LotDressingLayer::PermanentGround &&
            append_box(x,y,z,width,height,depth,color,material,
                metadata | (std::max({width,height,depth})<=2.F ? optional_city_prop_material_marker : 0U));
    };
    const auto add_ground_box = [&](float x, float y, float z, float width, float height,
        float depth, const std::array<float, 4>& color, std::uint32_t material,
        std::uint32_t metadata = 0U) {
        return layer != LotDressingLayer::OptionalDetails &&
            append_box(x,y,z,width,height,depth,color,material,metadata);
    };
    const auto add_cylinder = [&](float x, float y, float z, float radius, float height,
        std::uint32_t segments, const std::array<float, 4>& color,
        std::uint32_t material, std::uint32_t metadata = 0U) {
        if(layer==LotDressingLayer::PermanentGround)return false;
        const auto appended = append_local_cylinder(mesh, parcel, x, y, z, radius,
            height, segments, color, material,
            metadata | (std::max(radius*2.F,height)<=2.F ? optional_city_prop_material_marker : 0U));
        if (appended && prop_count != nullptr) ++*prop_count;
        return appended;
    };
    const auto count_balcony = [&](bool appended) {
        if (appended && phase2_metrics != nullptr)
            ++phase2_metrics->residential_balcony_props;
    };
    const auto count_sign = [&](bool appended) {
        if (appended && phase2_metrics != nullptr)
            ++phase2_metrics->commercial_sign_props;
    };
    const auto count_mullion = [&](bool appended) {
        if (appended && phase2_metrics != nullptr)
            ++phase2_metrics->office_mullion_props;
    };
    const auto count_pipe_bridge = [&](bool appended) {
        if (appended && phase2_metrics != nullptr)
            ++phase2_metrics->industrial_pipe_bridge_props;
    };

    if(assets::photo_building_sites::owns_lot(document)) {
        foundation_depth=std::max(.18F,foundation_depth);
        add_ground_box(0,ground_height-foundation_depth,0,
            (document.growable.footprint_width-.04F)*scale,foundation_depth+.02F,
            (document.growable.footprint_depth-.04F)*scale,
            {.40F,.41F,.39F,1},authored_material_flags(.03F,.90F));
        // A complete factory owns its yard and equipment. Only the foundry's
        // authored exhaust outlet emits the existing occupancy-driven plume;
        // no random roof stack is added to clean assembly/food/printing halls.
        if(completed && layer!=LotDressingLayer::PermanentGround && industrial_activity.band &&
            assets::industrial_rebuilds::index(document)==20) {
            const auto outlet=std::find_if(document.objects.begin(),document.objects.end(),
                [](const auto& o){return o.name=="Baghouse rain cowl";});
            if(outlet!=document.objects.end() && mesh.vertices.size()+48U<=maximum_vertices && mesh.indices.size()+72U<=maximum_indices) {
                const auto cs=static_cast<float>(std::cos(parcel.footprint.rotation));
                const auto sn=static_cast<float>(std::sin(parcel.footprint.rotation));
                const float x=outlet->position[0]*scale,z=outlet->position[2]*scale;
                append_industrial_smoke(mesh,
                    static_cast<float>(parcel.footprint.center_x)+cs*x-sn*z,
                    ground_height+(outlet->position[1]+outlet->dimensions[1]*.5F+.01F)*scale,
                    static_cast<float>(parcel.footprint.center_z)+sn*x+cs*z,
                    static_cast<std::uint32_t>(seed),industrial_activity.plume_count);
                if(phase2_metrics)phase2_metrics->industrial_exhaust_props+=industrial_activity.plume_count;
            }
        }
        return; // completed site or construction proxy owns its bounded entries
    }
    if(assets::piloti_house::owns_lot(document) && completed) {
        foundation_depth=std::max(.18F,foundation_depth);
        add_ground_box(0,ground_height-foundation_depth,0,
            6.16F*scale,foundation_depth+.02F,10.36F*scale,
            {.40F,.41F,.39F,1},authored_material_flags(.03F,.90F));
        return; // entire apron/site already authored; no random blocking props
    }
    if(owns_townhouse_lot(document) && completed) {
        // Keep slope support beneath the house, not a display base outside
        // the lot. Authored site gravel remains a thin drainage layer.
        foundation_depth=std::max(.18F,foundation_depth);
        add_ground_box(0,ground_height-foundation_depth,-.25F*scale,
            3.98F*scale,foundation_depth+.02F,6.28F*scale,
            {.40F,.41F,.39F,1},authored_material_flags(.03F,.90F));
        return;
    }
    // A slightly oversized plinth removes the floating-box look and gives a
    // stable material transition even when the terrain slopes between samples.
    const auto plinth_color = use == assets::GrowableBuildingUse::Industrial ?
        std::array<float, 4>{0.30F,0.31F,0.30F,1.0F} :
        std::array<float, 4>{0.40F,0.41F,0.39F,1.0F};
    foundation_depth = std::max(0.18F, foundation_depth);
    add_ground_box(0.0F, ground_height - foundation_depth, 0.0F,
        std::min(parcel_width + 0.34F, building_width + 0.70F),
        foundation_depth + 0.02F,
        std::min(parcel_depth + 0.30F, building_depth + 0.62F), plinth_color,
        authored_material_flags(0.03F, 0.90F));

    const auto front_z = building_depth * 0.5F + 0.18F;
    if (!completed) {
        const std::array<float, 4> barrier{0.96F,0.48F,0.06F,1.0F};
        add_box(0.0F, ground_height + 0.14F, front_z,
            std::max(1.5F, building_width * 0.55F), 0.34F, 0.12F, barrier,
            authored_material_flags(0.04F, 0.76F));
        const std::array<float, 4> materials{0.34F,0.37F,0.39F,1.0F};
        add_box(building_width * 0.30F,
            ground_height + 0.08F, front_z + 0.22F, building_width * 0.22F,
            0.16F, 0.65F, materials, authored_material_flags(0.10F, 0.70F));
        return;
    }

    // Built-in 8 owns its entire open shopfront, shelter, display and service
    // fittings. The generic commercial entrance would cover its clear aisle.
    // Match both the published identity and this revision's provenance so a
    // user asset or older saved revision keeps its normal lot dressing.
    if (document.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL + 8ULL) &&
        document.provenance.starts_with("Metroplex Aoba greengrocer ")) return;
    // Built-in 9 likewise contains its own recessed entry, window awning,
    // menu and seating. A generic entrance slab would block that clear door.
    if (document.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL + 9ULL) &&
        document.provenance.starts_with("Metroplex Komorebi retro kissaten ")) return;

    const auto variant = static_cast<std::uint32_t>((seed ^ (seed >> 32U)) & 3U);
    // These authored recesses own the complete entrance assembly. Their floor
    // markers replace the legacy external threshold; absence of that old part
    // must not manufacture a second door/deck/canopy in front of the recess.
    const bool authored_recessed_entrance=std::any_of(document.objects.begin(),document.objects.end(),
        [](const auto& object) {return object.name=="Reference shopfront floor" ||
            object.name=="Reference lobby landing";});
    const bool kansa_authored_site=document.provenance.starts_with("Metroplex kansa architecture rebuild ");
    if (document.provenance.starts_with("Metroplex urban block architecture ") ||
        document.provenance.starts_with("Metroplex metropolitan architecture ")) return;
    if (kansa_authored_site && use != assets::GrowableBuildingUse::Industrial) return;
    if (kansa_authored_site) {
        // The complete factory already owns its loading docks and safety fittings.
        // Continue only to the occupancy-driven smoke/work-light pass below.
    } else if (use == assets::GrowableBuildingUse::Residential) {
        // Only these built-in revisions own a complete narrow-lot boundary.
        // Names/theme can be reused by user assets, so match published IDs.
        bool finished_house_site=false;
        for(const std::uint64_t catalog_index:{0ULL,1ULL,2ULL,36ULL,37ULL,38ULL,43ULL,44ULL})
            finished_house_site|=document.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+catalog_index);
        const std::array<float, 4> planter{0.20F,0.29F,0.15F,1.0F};
        const auto side = std::max(0.65F, building_width * 0.34F);
        if(!finished_house_site) add_box(-side, ground_height + 0.10F, front_z,
            0.72F, 0.24F, 0.52F, planter, authored_material_flags(0.02F, 0.96F));
        if (!finished_house_site && variant != 0U) {
            add_box(side, ground_height + 0.10F, front_z,
                0.72F, 0.24F, 0.52F, planter, authored_material_flags(0.02F, 0.96F));
        }
        // Give detached homes and apartment slabs an actual street-facing
        // entrance instead of relying on a facade texture to imply one. The
        // seed-selected side prevents a full row of perfectly centered doors.
        const auto entrance_x = variant == 1U ? -building_width * 0.20F :
            variant == 2U ? building_width * 0.20F : 0.0F;
        const bool authored_entrance = std::any_of(document.objects.begin(),
            document.objects.end(), [](const auto& object) {
                return object.name.find("entrance door") != std::string::npos ||
                    object.name.find("Entrance door") != std::string::npos;
            });
        const std::array<std::array<float, 4U>, 4U> residential_doors{{
            {0.24F,0.18F,0.13F,1.0F}, {0.16F,0.24F,0.30F,1.0F},
            {0.32F,0.29F,0.22F,1.0F}, {0.20F,0.28F,0.20F,1.0F}}};
        if (!authored_entrance && !authored_recessed_entrance) {
            add_box(entrance_x, ground_height + 0.06F,
                building_depth * 0.5F + 0.025F,
                std::min(1.15F, building_width * 0.18F), 2.05F, 0.07F,
                residential_doors[variant], authored_material_flags(0.08F, 0.54F));
            add_ground_box(entrance_x, ground_height + 0.025F,
                building_depth * 0.5F + 0.30F,
                std::min(1.45F, building_width * 0.23F), 0.055F, 0.62F,
                plinth_color, authored_material_flags(0.03F, 0.88F));
        }
    } else if (use == assets::GrowableBuildingUse::Industrial) {
        const std::array<float, 4> dock{0.28F,0.29F,0.30F,1.0F};
        add_ground_box(0.0F, ground_height + 0.08F, front_z,
            building_width * 0.62F, 0.16F, 1.10F, dock,
            authored_material_flags(0.02F, 0.94F));
        const std::array<float, 4> safety{0.86F,0.62F,0.08F,1.0F};
        add_box(-building_width * 0.31F,
            ground_height + 0.03F, front_z + 0.58F, 0.16F, 0.06F, 1.15F,
            safety, authored_material_flags(0.03F, 0.84F));
    } else if (!authored_recessed_entrance && !std::any_of(document.objects.begin(), document.objects.end(),
        [](const auto& object) { return object.name == "Street entrance threshold"; })) {
        const auto entrance_x = variant == 1U ? -building_width * 0.19F :
            variant == 2U ? building_width * 0.19F : 0.0F;
        const std::array<std::array<float, 4U>, 4U> canopies{{
            {0.48F,0.51F,0.54F,1.0F}, {0.38F,0.45F,0.50F,1.0F},
            {0.52F,0.47F,0.40F,1.0F}, {0.43F,0.50F,0.44F,1.0F}}};
        const auto entrance_width = std::min(3.8F, building_width *
            (variant == 3U ? 0.50F : 0.38F));
        add_box(entrance_x, ground_height + 2.55F, front_z,
            entrance_width, 0.16F, 0.85F, canopies[variant],
            authored_material_flags(0.18F, 0.42F));
        const std::array<float, 4> entrance{0.82F,0.64F,0.35F,1.0F};
        add_ground_box(entrance_x, ground_height + 0.025F,
            front_z + 0.42F, std::min(3.2F, building_width * 0.34F), 0.05F,
            1.15F, entrance, authored_material_flags(0.05F, 0.82F, 0.22F),
            window_schedule_marker | (window_use_code(use) << window_use_shift) |
                (static_cast<std::uint32_t>(seed & 0x0FU) << window_pattern_shift));
        const std::array<float, 4> entrance_glass{0.18F,0.27F,0.31F,1.0F};
        add_box(entrance_x, ground_height + 0.08F,
            building_depth * 0.5F + 0.025F,
            std::min(2.35F, building_width * 0.27F), 2.32F, 0.07F,
            entrance_glass, authored_material_flags(0.22F, 0.28F, 0.30F),
            window_schedule_marker | (window_use_code(use) << window_use_shift) |
                (static_cast<std::uint32_t>((seed >> 4U) & 0x0FU) <<
                    window_pattern_shift));
    }

    // Required foundations, thresholds and loading slabs are now complete.
    // Roof/facade equipment and activity remain independently streamed details.
    if (detail_tuning.service_density <= 0.F ||
        (layer==LotDressingLayer::OptionalDetails && detail_tuning.optional_density<=0.F)) return;
    float authored_roof = 0.0F;
    bool has_sloped_roof = false;
    bool has_sawtooth_roof = false;
    const auto is_roof_service_object = [](const auto& object) {
        return object.name.find("equipment") != std::string::npos ||
            object.name.find("Equipment") != std::string::npos ||
            object.name.find("stack") != std::string::npos ||
            object.name.find("Stack") != std::string::npos ||
            object.name.find("tank") != std::string::npos ||
            object.name.find("Tank") != std::string::npos;
    };
    for (const auto& object : document.objects) {
        has_sloped_roof = has_sloped_roof ||
            object.name.find("Gable roof") != std::string::npos ||
            object.name.find("Hip roof") != std::string::npos ||
            object.name.find("Mono-pitch roof") != std::string::npos;
        has_sawtooth_roof = has_sawtooth_roof ||
            object.name.find("Sawtooth roof") != std::string::npos;
        // Find the structural roof, not the top of an already-authored HVAC
        // box, stack, or tank. Using the latter as a base made the additional
        // deterministic equipment float one storey above some buildings.
        if (is_roof_service_object(object))
            continue;
        authored_roof = std::max(authored_roof,
            object.position[1] + object.dimensions[1] * 0.5F);
    }
    const auto roof_height = authored_roof * scale * visual_variation.height_factor;
    const auto roof_y = ground_height + roof_height + 0.02F;

    // Operating factories expose a bounded, occupancy-driven activity layer.
    // Immutable emitters feed a dedicated translucent pass. Never represent
    // smoke as solid cylinders or rebuild the complete city for its animation.
    // Work lights are emissive only at night through the authored shader path.
    if (layer != LotDressingLayer::PermanentGround && use == assets::GrowableBuildingUse::Industrial &&
        industrial_activity.band != 0U) {
        auto active_stack_x = -building_width * 0.12F;
        auto active_stack_z = -building_depth * 0.17F;
        auto smoke_y=roof_y+.78F;
        const auto authored_stack=kansa_authored_site ? std::find_if(document.objects.begin(),document.objects.end(),
            [](const auto& o){return o.name=="Factory activity stack";}) : document.objects.end();
        if(authored_stack!=document.objects.end()) {
            active_stack_x=authored_stack->position[0]*scale;
            active_stack_z=authored_stack->position[2]*scale;
            smoke_y=ground_height+(authored_stack->position[1]+authored_stack->dimensions[1]*.5F)*scale*visual_variation.height_factor;
            if(phase2_metrics) ++phase2_metrics->industrial_stack_props;
        }
        if (authored_stack==document.objects.end() && add_cylinder(active_stack_x, roof_y, active_stack_z,
                0.13F, 0.78F, 6U,
                std::array<float, 4>{0.31F,0.33F,0.33F,1.0F},
                authored_material_flags(0.24F, 0.48F)) &&
            phase2_metrics != nullptr)
            ++phase2_metrics->industrial_stack_props;
        const auto cs=static_cast<float>(std::cos(parcel.footprint.rotation));
        const auto sn=static_cast<float>(std::sin(parcel.footprint.rotation));
        if(mesh.vertices.size()+48U<=maximum_vertices && mesh.indices.size()+72U<=maximum_indices) {
            append_industrial_smoke(mesh,
                static_cast<float>(parcel.footprint.center_x)+cs*active_stack_x-sn*active_stack_z,
                smoke_y,
                static_cast<float>(parcel.footprint.center_z)+sn*active_stack_x+cs*active_stack_z,
                static_cast<std::uint32_t>(seed),industrial_activity.plume_count);
            if(phase2_metrics) phase2_metrics->industrial_exhaust_props+=industrial_activity.plume_count;
        }
        if (industrial_activity.yard_lights) {
            const std::array<float, 4> work_light{1.00F,0.74F,0.42F,1.0F};
            const auto work_light_material = authored_material_flags(
                0.12F, 0.34F, 0.72F);
            for (const auto x : {-building_width * 0.28F,
                                 building_width * 0.28F}) {
                if (add_box(x, ground_height + (kansa_authored_site ? 2.70F*scale*visual_variation.height_factor : 2.45F),
                        kansa_authored_site ? (document.growable.footprint_depth*.5F-.55F)*scale : building_depth * 0.5F + 0.30F,
                        0.34F, 0.20F, 0.08F, work_light,
                        work_light_material) && phase2_metrics != nullptr)
                    ++phase2_metrics->industrial_activity_light_props;
            }
        }
    }

    // These catalogue models own their roof supports, sashes and services.
    // Generic lot-envelope equipment/mullions would float beside setback wings.
    if (kansa_authored_site || std::any_of(document.objects.begin(), document.objects.end(),
        [](const auto& object) { return object.name == "Urban roof service plinth" ||
            object.name == "Factory rear service door" ||
            object.name == "Reference terrace deck"; })) return;
    float roof_min_x = std::numeric_limits<float>::max();
    float roof_max_x = std::numeric_limits<float>::lowest();
    float roof_min_z = std::numeric_limits<float>::max();
    float roof_max_z = std::numeric_limits<float>::lowest();
    bool has_roof_bounds = false;
    for (const auto& object : document.objects) {
        if (is_roof_service_object(object)) continue;
        const auto object_top = object.position[1] +
            object.dimensions[1] * 0.5F;
        // The highest structural mass owns the usable flat roof. Objects more
        // than 20 cm below it are terraces or podiums and must not receive a
        // floating coping at the main roof elevation.
        if (authored_roof - object_top > 0.20F) continue;
        roof_min_x = std::min(roof_min_x,
            (object.position[0] - object.dimensions[0] * 0.5F) * scale);
        roof_max_x = std::max(roof_max_x,
            (object.position[0] + object.dimensions[0] * 0.5F) * scale);
        roof_min_z = std::min(roof_min_z,
            (object.position[2] - object.dimensions[2] * 0.5F) * scale);
        roof_max_z = std::max(roof_max_z,
            (object.position[2] + object.dimensions[2] * 0.5F) * scale);
        has_roof_bounds = true;
    }
    // Pitched gable/hip and sawtooth roofs own their upper silhouette. Roof
    // accessories are kept off these surfaces so they cannot bury the ridge,
    // punch through a slope, or make a factory sawtooth read as flat.
    const auto roof_accessory_allowed = authored_roof * scale > 5.0F &&
        building_width > 4.0F && building_depth > 4.0F &&
        !has_sloped_roof && !has_sawtooth_roof;

    const auto density = document.growable.density;
    const auto structured_urban_mass =
        density != assets::GrowableBuildingDensity::Low &&
        (use == assets::GrowableBuildingUse::Residential ||
            use == assets::GrowableBuildingUse::Commercial ||
            use == assets::GrowableBuildingUse::Office);
    if (structured_urban_mass && roof_height > 7.0F) {
        // Most authored podiums are full-footprint boxes. A single broad
        // cornice at their upper edge creates an actual shadow break between
        // street frontage and tower mass. This survives 1080p downsampling far
        // better than adding another row of tiny facade props.
        const auto podium_height = density ==
            assets::GrowableBuildingDensity::High ? 4.0F :
            (use == assets::GrowableBuildingUse::Commercial ? 4.0F : 3.2F);
        const std::array<float, 4> cornice_color =
            use == assets::GrowableBuildingUse::Residential ?
                std::array<float, 4>{0.52F, 0.49F, 0.45F, 1.0F} :
            use == assets::GrowableBuildingUse::Commercial ?
                std::array<float, 4>{0.43F, 0.44F, 0.42F, 1.0F} :
                std::array<float, 4>{0.45F, 0.48F, 0.52F, 1.0F};
        if (add_box(0.0F, ground_height + podium_height - 0.10F,
                building_depth * 0.5F + 0.055F,
                building_width * 0.90F, 0.20F, 0.16F,
                cornice_color, authored_material_flags(0.08F, 0.76F)) &&
            phase2_metrics != nullptr)
            ++phase2_metrics->facade_cornice_props;
    }

    if (roof_accessory_allowed && visual_variation.roof_variant != 3U &&
        has_roof_bounds) {
        const auto roof_span_x = roof_max_x - roof_min_x;
        const auto roof_span_z = roof_max_z - roof_min_z;
        if (roof_span_x > 2.5F && roof_span_z > 2.5F) {
            // Use the actual highest structural object's bounds. Applying the
            // parcel or nominal building envelope here made copings float
            // around paired/setback towers whose top storey is much narrower.
            const auto roof_center_x = (roof_min_x + roof_max_x) * 0.5F;
            const auto roof_center_z = (roof_min_z + roof_max_z) * 0.5F;
            const auto coping_depth = std::clamp(
                std::min(roof_span_x, roof_span_z) * 0.012F, 0.075F, 0.12F);
            const float coping_height = visual_variation.roof_variant == 1U ? 0.14F : 0.10F;
            const std::array<float, 4> coping_color{0.37F, 0.39F, 0.40F, 1.0F};
            const auto coping_material = authored_material_flags(0.10F, 0.70F);
            for (const auto z : {roof_min_z + coping_depth * 0.5F,
                                 roof_max_z - coping_depth * 0.5F}) {
                if (add_box(roof_center_x, roof_y, z, roof_span_x,
                        coping_height, coping_depth, coping_color, coping_material) &&
                    phase2_metrics != nullptr)
                    ++phase2_metrics->roof_coping_props;
            }
            for (const auto x : {roof_min_x + coping_depth * 0.5F,
                                 roof_max_x - coping_depth * 0.5F}) {
                if (add_box(x, roof_y, roof_center_z, coping_depth,
                        coping_height, roof_span_z, coping_color, coping_material) &&
                    phase2_metrics != nullptr)
                    ++phase2_metrics->roof_coping_props;
            }
        }
    }
    // Generic equipment needs a genuinely flat service roof.  Using only the
    // building height put HVAC boxes at ridge height on gable assets, where
    // their offset footprints hung unsupported beside the roof slopes.
    if (roof_accessory_allowed && has_roof_bounds && visual_variation.roof_variant != 3U) {
        const auto tone = 0.32F + static_cast<float>(
            (visual_variation.hash >> 48U) & 0x0FU) * (0.10F / 15.0F);
        const std::array<float, 4> equipment{tone, tone + 0.015F, tone + 0.025F, 1.0F};
        const auto equipment_material = authored_material_flags(0.16F, 0.62F);
        const auto core_box=[&](float x,float y,float z,float w,float h,float d,
            const std::array<float,4>&,std::uint32_t material) {
            if(layer!=LotDressingLayer::OptionalDetails && mesh.vertices.size()+24<=maximum_vertices &&
               mesh.indices.size()+36<=maximum_indices) {
                if(append_rooftop_equipment_core(mesh,parcel,x,y,z,w,h,d,material,h<.2F) && prop_count)++*prop_count;
            }
            // Near adds raised louvers to the baked side panel; the equipment
            // volume itself exists only once in the permanent city mesh.
            if(layer!=LotDressingLayer::PermanentGround && w>.5F && h>.3F) {
                const auto fins=static_cast<unsigned>(std::clamp(std::lround(3.F*detail_tuning.service_density*detail_tuning.optional_density),1L,6L));
                for(unsigned fin=0;fin<fins;++fin)
                    add_box(x,y+h*(.20F+.60F*(static_cast<float>(fin)+.5F)/static_cast<float>(fins)),z+d*.5F+.015F,w*.72F,.018F,.035F,
                        {.22F,.24F,.25F,1.F},material);
            }
        };
        // Equipment belongs to the top structural roof, not the nominal lot.
        // Setback and offset towers otherwise acquired HVAC floating in air.
        const auto service_width = roof_max_x-roof_min_x;
        const auto service_depth = roof_max_z-roof_min_z;
        const auto service_x = (roof_max_x+roof_min_x)*.5F;
        const auto service_z = (roof_max_z+roof_min_z)*.5F;
        const auto width = service_width * 0.18F;
        const auto depth = service_depth * 0.16F;
        if(service_width>4.F && service_depth>4.F &&
            (splitmix64(visual_variation.hash^0x524F4F4653455256ULL)&0xFFFFU)<
                static_cast<std::uint32_t>(std::min(65536.F,28000.F*detail_tuning.service_density))) {
            const auto x=service_x-service_width*.32F, z=service_z-service_depth*.32F;
            const auto radius=std::min(.48F,std::min(service_width,service_depth)*.08F);
            // Header tank on a slab, with vent and hatch. Every support stays
            // on the highest structural roof, including setback towers.
            core_box(x,roof_y,z,radius*2.25F,.10F,radius*2.25F,equipment,equipment_material);
            if(layer!=LotDressingLayer::OptionalDetails && mesh.vertices.size()+36<=maximum_vertices &&
                mesh.indices.size()+96<=maximum_indices) {
                if(append_local_cylinder(mesh,parcel,x,roof_y+.10F,z,radius,.65F,8U,
                    {.67F,.69F,.65F,1.F},equipment_material) && prop_count)++*prop_count;
            }
            add_cylinder(x,roof_y+.75F,z,.04F,.22F,8U,equipment,equipment_material);
            core_box(service_x+service_width*.30F,roof_y+.02F,service_z+service_depth*.30F,
                .65F,.10F,.75F,equipment,equipment_material);
        }
        if (visual_variation.roof_variant == 0U) {
            core_box(service_x-service_width * 0.20F, roof_y,
                service_z+service_depth * 0.08F, width, 0.62F, depth, equipment,
                equipment_material);
            core_box(service_x+service_width * 0.20F, roof_y,
                service_z-service_depth * 0.10F, width * 0.82F, 0.48F, depth,
                equipment, equipment_material);
        } else if (visual_variation.roof_variant == 1U) {
            core_box(service_x, roof_y, service_z,
                service_width * 0.38F, 0.94F, service_depth * 0.28F,
                equipment, equipment_material);
        } else if (visual_variation.roof_variant == 2U) {
            core_box(service_x-service_width * 0.16F, roof_y,
                service_z, width * 0.72F, 0.50F, depth * 1.45F, equipment,
                equipment_material);
            core_box(service_x+service_width * 0.16F, roof_y,
                service_z, width * 0.72F, 0.50F, depth * 1.45F, equipment,
                equipment_material);
            const std::array<float, 4> mast{0.22F,0.23F,0.25F,1.0F};
            core_box(service_x+service_width * 0.29F,
                roof_y, service_z-service_depth * 0.18F, 0.12F, 2.15F, 0.12F,
                mast, authored_material_flags(0.22F, 0.42F));
        }
    }
    if(layer==LotDressingLayer::PermanentGround)return;


    // Usage-specific Japanese building vocabulary.  These are intentionally
    // biased toward service/rear elevations and correlated by one visual seed:
    // a home gets a sparse lived-in hint, while a shop or factory gets a
    // recognisable service cluster.  No prop is required on every lot.
    // Narrow-lot authored homes already place services against their actual
    // walls. Generic lot-edge pipes otherwise stand apart and exceed the eave.
    if (document.growable.density == assets::GrowableBuildingDensity::Low &&
        std::any_of(document.objects.begin(), document.objects.end(),
            [](const auto& object) { return object.name == "Rain downpipes"; }) &&
        std::any_of(document.objects.begin(), document.objects.end(),
            [](const auto& object) { return object.name == "Condenser"; })) return;
    const auto facade_y = ground_height +
        std::clamp(roof_height * 0.38F, 1.25F, 6.0F);
    const auto rear_z = -building_depth * 0.5F + 0.12F;
    const auto side_x = std::max(0.20F, building_width * 0.5F - 0.14F);
    const std::array<float, 4> air_conditioner{0.68F,0.71F,0.70F,1.0F};
    const std::array<float, 4> service_metal{0.34F,0.37F,0.38F,1.0F};
    const std::array<float, 4> pipe_metal{0.23F,0.25F,0.26F,1.0F};
    const std::array<float, 4> gas_bottle{0.72F,0.76F,0.70F,1.0F};
    const std::array<float, 4> sign_color{0.78F,0.30F,0.12F,1.0F};
    const auto service_material = authored_material_flags(0.12F, 0.70F);
    const auto pipe_material = authored_material_flags(0.28F, 0.46F);

    if (use == assets::GrowableBuildingUse::Residential) {
        const auto ac_threshold = density == assets::GrowableBuildingDensity::Low ?
            18000U : density == assets::GrowableBuildingDensity::High ? 47000U : 32000U;
        // Rear-mounted split AC: one unit on detached homes, a compact pair on
        // denser apartments.  The side choice is seed-stable but not uniform.
        if (prop_chance(visual_variation.hash, 0xAC010001ULL, ac_threshold)) {
            const auto ac_x = (visual_variation.hash & 1U) != 0U ?
                -side_x * 0.72F : side_x * 0.72F;
            add_box(ac_x, facade_y, rear_z, 0.62F, 0.44F, 0.18F,
                air_conditioner, service_material);
            if (density != assets::GrowableBuildingDensity::Low &&
                prop_chance(visual_variation.hash, 0xAC010002ULL, 36000U)) {
                add_box(-ac_x, facade_y + 0.62F, rear_z, 0.62F, 0.44F, 0.18F,
                    air_conditioner, service_material);
            }
        }
        // LP gas / hot-water / meter trio is a particularly readable low-rise
        // cue.  Keep it at ground level and use cylinders for the bottles.
        if (density != assets::GrowableBuildingDensity::High &&
            prop_chance(visual_variation.hash, 0x6A500001ULL,
                density == assets::GrowableBuildingDensity::Low ? 39000U : 24000U)) {
            const auto gas_x = -side_x * 0.72F;
            add_cylinder(gas_x, ground_height + 0.04F, rear_z, 0.14F, 0.58F,
                6U, gas_bottle, service_material);
            add_box(gas_x + 0.30F, ground_height + 0.08F, rear_z,
                0.34F, 0.56F, 0.18F, service_metal, service_material);
            add_box(gas_x + 0.57F, ground_height + 0.34F, rear_z + 0.01F,
                0.22F, 0.30F, 0.10F, gas_bottle, service_material);
            // Vented casing, glazed meter and connected pipes distinguish
            // services from anonymous boxes on the rear wall.
            for(unsigned slat=0;slat<4;++slat)
                add_box(gas_x+.30F,ground_height+.43F+slat*.035F,rear_z-.096F,
                    .23F,.012F,.015F,pipe_metal,pipe_material);
            add_box(gas_x+.57F,ground_height+.44F,rear_z-.046F,.14F,.11F,.012F,
                {.13F,.20F,.21F,1.F},authored_material_flags(.12F,.22F));
            for(const auto x:{gas_x+.22F,gas_x+.38F})
                add_cylinder(x,ground_height+.02F,rear_z,.018F,.15F,6U,pipe_metal,pipe_material);
            add_cylinder(gas_x+.57F,ground_height+.02F,rear_z,.016F,.32F,6U,pipe_metal,pipe_material);
        }
        // A slim round downpipe breaks the facade's box rhythm; it is more
        // common on detached/medium homes than on tower slabs.
        if (prop_chance(visual_variation.hash, 0xD0A0F1E0ULL,
                density == assets::GrowableBuildingDensity::High ? 20000U : 38000U)) {
            add_cylinder(side_x, ground_height + 0.02F, building_depth * 0.32F,
                0.035F, std::clamp(roof_height, 2.2F, 8.0F), 6U,
                pipe_metal, pipe_material);
            const auto gutter_y=ground_height+std::clamp(roof_height,2.2F,8.F);
            add_box(side_x,gutter_y,0,.09F,.075F,building_depth*.70F,
                pipe_metal,pipe_material);
        }
        if (roof_accessory_allowed && roof_height > 5.0F &&
            prop_chance(visual_variation.hash,
                0xA17E0001ULL, density == assets::GrowableBuildingDensity::High ?
                    30000U : 17000U)) {
            add_cylinder(-building_width * 0.18F, roof_y, -building_depth * 0.12F,
                0.045F, 0.95F, 6U, pipe_metal, pipe_material);
            add_cylinder(-building_width * 0.18F, roof_y + 0.95F,
                -building_depth * 0.12F, 0.22F, 0.08F, 8U,
                service_metal, service_material);
        }
        // Mid/high-rise Japanese apartments read as homes when a few slab
        // balconies interrupt the otherwise abstract window bands. Keep them
        // on the street elevation, with one level on medium buildings and two
        // on towers. Each level is a slab plus a single guardrail, so the
        // silhouette survives an overview camera without a per-window mesh.
        if (density != assets::GrowableBuildingDensity::Low &&
            building_width > 3.0F && building_depth > 4.0F) {
            const auto level_count = density == assets::GrowableBuildingDensity::High ?
                2U : 1U;
            const auto balcony_width = std::min(3.4F, building_width * 0.30F);
            const auto balcony_z = building_depth * 0.5F + 0.34F;
            const auto balcony_x = (visual_variation.hash & 1U) != 0U ?
                -building_width * 0.16F : building_width * 0.16F;
            const std::array<float, 4> balcony_slab{0.47F,0.45F,0.42F,1.0F};
            const std::array<float, 4> balcony_rail{0.26F,0.30F,0.31F,1.0F};
            const auto balcony_material = authored_material_flags(0.08F, 0.72F);
            const auto rail_material = authored_material_flags(0.18F, 0.52F);
            for (std::uint32_t level = 0U; level < level_count; ++level) {
                const auto level_y = ground_height + 3.55F +
                    static_cast<float>(level) * 3.35F;
                count_balcony(add_box(balcony_x, level_y, balcony_z,
                    balcony_width, 0.12F, 0.68F, balcony_slab,
                    balcony_material));
                count_balcony(add_box(balcony_x, level_y + 0.12F,
                    balcony_z + 0.27F, balcony_width, 0.05F, 0.06F,
                    balcony_rail, rail_material));
            }
        }
    } else if (use == assets::GrowableBuildingUse::Commercial) {
        // Street-facing display furniture stays inside the spare frontage;
        // dense zero-setback shops must not acquire props across the road.
        const float frontage=(parcel_depth-building_depth)*.5F;
        if (frontage > .85F && building_width > 3.5F) {
            const float z=building_depth*.5F+std::min(frontage*.5F,.65F);
            const std::array<float,4> timber{.28F,.18F,.105F,1};
            const std::array<float,4> frame{.14F,.17F,.16F,1};
            const std::array<float,4> goods{.58F,.28F,.12F,1};
            add_box(-building_width*.27F,ground_height+.08F,z,
                .72F,.62F,.42F,timber,authored_material_flags(.03F,.84F));
            add_box(-building_width*.27F,ground_height+.70F,z,
                .66F,.14F,.36F,goods,authored_material_flags(.02F,.90F));
            add_box(building_width*.29F,ground_height+.10F,z,
                .40F,.90F,.12F,frame,authored_material_flags(.08F,.68F));
            const std::array<float,4> chalk{.76F,.73F,.60F,1};
            for (unsigned line=0;line<3;++line)
                add_box(building_width*.29F,ground_height+.43F+line*.13F,z+.066F,
                    .24F,.025F,.01F,chalk,authored_material_flags(.01F,.92F));
        }
        // Shops expose their mechanical clutter to the rear/service alley.
        if (prop_chance(visual_variation.hash, 0xAC020001ULL, 50000U)) {
            const auto count = 2U + static_cast<std::uint32_t>(
                (visual_variation.hash >> 8U) & 1U);
            for (std::uint32_t index = 0U; index < count; ++index) {
                const auto x = (static_cast<float>(index) -
                    static_cast<float>(count - 1U) * 0.5F) * 0.78F;
                add_box(x, facade_y + static_cast<float>(index & 1U) * 0.54F,
                    rear_z, 0.66F, 0.44F, 0.20F, air_conditioner,
                    service_material);
            }
        }
        // One seed-selected sleeve sign gives an otherwise generic mixed-use
        // block a storefront reading from a three-quarter camera angle.
        const bool automatic_signs=assets::procgen::automatic_building_signage_enabled();
        if (automatic_signs &&
            prop_chance(visual_variation.hash, 0x51DE0001ULL, 36000U)) {
            add_box(side_x, ground_height + 1.45F, front_z - 0.55F,
                0.12F, 0.92F, 0.58F, sign_color,
                authored_material_flags(0.05F, 0.64F, 0.08F));
        }
        if (roof_accessory_allowed && roof_height > 8.0F &&
            prop_chance(visual_variation.hash,
                0xC0AA0001ULL, 28000U)) {
            add_cylinder(building_width * 0.22F, roof_y,
                -building_depth * 0.16F, 0.38F, 0.52F, 8U,
                service_metal, service_material);
            add_cylinder(building_width * 0.22F, roof_y + 0.52F,
                -building_depth * 0.16F, 0.045F, 0.80F, 6U,
                pipe_metal, pipe_material);
        }
        // A shallow fascia above the street frontage keeps medium/high retail
        // identifiable after the authored window texture is mipmapped away.
        // The strip is deliberately quiet and material-only: no logo texture
        // or extra asset dependency is needed for a readable shop band.
        if (automatic_signs &&
            density != assets::GrowableBuildingDensity::Low &&
            assets::primary_business_identity(document) == nullptr) {
            const auto sign_y = ground_height +
                (density == assets::GrowableBuildingDensity::High ? 3.95F : 3.35F);
            const std::array<float, 4> sign_band{0.62F,0.47F,0.30F,1.0F};
            const float sign_width=std::min(building_width*.62F,3.6F);
            const float sign_height=sign_width*.25F;
            const auto sign_appended = add_box(0.0F, sign_y,
                building_depth * 0.5F + 0.27F,
                sign_width+.08F, sign_height+.08F, 0.08F, sign_band,
                authored_material_flags(0.06F, 0.70F));
            count_sign(sign_appended);
            if (sign_appended && mesh.vertices.size() + 4U <= maximum_vertices &&
                mesh.indices.size() + 6U <= maximum_indices) {
                const auto local_z = building_depth * 0.5F + 0.316F;
                const auto sine = std::sin(parcel.footprint.rotation);
                const auto cosine = std::cos(parcel.footprint.rotation);
                const auto world_x = parcel.footprint.center_x - local_z * sine;
                const auto world_z = parcel.footprint.center_z + local_z * cosine;
                const auto district_x = static_cast<std::int64_t>(std::floor(
                    parcel.footprint.center_x / 64.0));
                const auto district_z = static_cast<std::int64_t>(std::floor(
                    parcel.footprint.center_z / 64.0));
                append_japanese_sign_face(mesh, world_x, sign_y + 0.04F,
                    world_z, sign_width, sign_height,
                    parcel.footprint.rotation,
                    tenant_appearance!=building::TenantAppearance::Unspecified ? tenant_sign_texture(tenant_appearance,building.id) :
                    select_japanese_sign_texture(density==assets::GrowableBuildingDensity::High ?
                        JapaneseSignRole::UrbanStorefront : JapaneseSignRole::RuralStorefront,
                        district_x, district_z, building.id));
                if (phase2_metrics != nullptr)
                    ++phase2_metrics->localized_sign_props;
            }
        }
    } else if (use == assets::GrowableBuildingUse::Industrial) {
        const auto count_loading_yard = [&](bool appended) {
            if (appended && phase2_metrics != nullptr)
                ++phase2_metrics->industrial_loading_yard_props;
        };
        const auto count_tank = [&](bool appended) {
            if (appended && phase2_metrics != nullptr)
                ++phase2_metrics->industrial_tank_props;
        };
        const auto count_stack = [&](bool appended) {
            if (appended && phase2_metrics != nullptr)
                ++phase2_metrics->industrial_stack_props;
        };
        // Industrial parcels in the same coarse spatial cell share a yard
        // language. Logistics cells get visible cargo blocks and lane marks;
        // process cells reserve that space for tanks and pipework. The seed
        // remains in the profile so adjacent lots vary without losing the
        // district-level read.
        const auto yard_count = industrial_profile == 0U ? 3U :
            industrial_profile == 3U ? 2U : 1U;
        const std::array<float, 4> yard_cargo{0.39F,0.30F,0.22F,1.0F};
        const std::array<float, 4> yard_marking{0.86F,0.63F,0.08F,1.0F};
        for (std::uint32_t index = 0U; index < yard_count; ++index) {
            const auto x = (static_cast<float>(index) -
                static_cast<float>(yard_count - 1U) * 0.5F) *
                std::min(1.05F, building_width * 0.22F);
            count_loading_yard(add_box(x, ground_height + 0.18F,
                front_z - 0.42F, std::min(1.0F, building_width * 0.20F),
                0.28F, 0.70F, yard_cargo, service_material));
        }
        count_loading_yard(add_box(-building_width * 0.24F,
            ground_height + 0.045F, front_z - 0.24F,
            std::min(1.9F, building_width * 0.34F), 0.055F, 0.09F,
            yard_marking, authored_material_flags(0.04F, 0.78F)));

        // Exhaust stacks are deliberately sparse, but process-oriented cells
        // get a small bank that remains legible in an elevated overview.
        const auto stack_candidate = industrial_profile == 1U ||
            industrial_profile == 2U || prop_chance(visual_variation.hash,
                0x57000001ULL, density == assets::GrowableBuildingDensity::Low ?
                    34000U : 42000U);
        if (stack_candidate) {
            const auto stack_count = industrial_profile == 2U ? 3U :
                1U + static_cast<std::uint32_t>((visual_variation.hash >> 11U) & 1U);
            for (std::uint32_t index = 0U; index < stack_count; ++index) {
                const auto x = (static_cast<float>(index) -
                    static_cast<float>(stack_count - 1U) * 0.5F) * 0.84F;
                count_stack(add_cylinder(x, roof_y, -building_depth * 0.18F,
                    0.13F, 0.85F + static_cast<float>(index & 1U) * 0.28F,
                    6U, pipe_metal, pipe_material));
            }
        }

        // Tall tanks are a process-district cue. Keep the count bounded to two
        // cylinders and place them on the rear/service side so they stay
        // inside the lot contract and do not obscure the loading frontage.
        const auto tank_candidate = industrial_profile == 1U ||
            (industrial_profile == 3U && density != assets::GrowableBuildingDensity::Low);
        if (tank_candidate && building_width > 5.0F) {
            const auto tank_count = industrial_profile == 1U &&
                density != assets::GrowableBuildingDensity::Low ? 2U : 1U;
            for (std::uint32_t index = 0U; index < tank_count; ++index) {
                const auto x = building_width * (0.24F +
                    static_cast<float>(index) * 0.16F);
                const auto tank_height = std::clamp(roof_height * 0.46F,
                    2.8F, density == assets::GrowableBuildingDensity::High ? 7.2F : 5.2F);
                count_tank(add_cylinder(x, ground_height + 0.10F,
                    -building_depth * 0.24F, std::clamp(building_width * 0.07F,
                        0.42F, 0.72F), tank_height, 8U, service_metal,
                    service_material));
            }
        }

        // One pipe riser is retained as a less conspicuous warehouse/factory
        // variant. It is spatially correlated, rather than present on every
        // industrial lot, and complements the larger tank silhouette above.
        if (industrial_profile != 1U && prop_chance(visual_variation.hash,
                0x1AD57001ULL, industrial_profile == 2U ? 48000U : 28000U)) {
            add_box(side_x, ground_height + 0.10F, rear_z,
                0.18F, std::clamp(roof_height * 0.46F, 1.4F, 4.5F),
                0.22F, service_metal, service_material);
            add_box(side_x - 0.48F, ground_height + 0.10F,
                rear_z - 0.02F, 0.74F, 0.16F, 0.18F,
                pipe_metal, pipe_material);
        }
        if (building_width > 8.0F && (industrial_profile == 1U ||
                prop_chance(visual_variation.hash, 0x7AAB0001ULL, 24000U))) {
            add_cylinder(-building_width * 0.25F, ground_height + 0.10F,
                -building_depth * 0.24F, 0.48F, 1.15F, 8U,
                service_metal, service_material);
        }
        // Process cells get one compact pipe bridge between the rear tank
        // risers. The horizontal member is a strong industrial cue at block
        // scale, while the single segment keeps the prop budget bounded.
        if (industrial_profile == 1U && building_width > 5.0F) {
            const auto bridge_height = std::clamp(roof_height * 0.24F,
                1.55F, 3.6F);
            const std::array<float, 4> bridge_color{0.26F,0.29F,0.29F,1.0F};
            count_pipe_bridge(add_box(building_width * 0.32F,
                ground_height + bridge_height, -building_depth * 0.24F,
                building_width * 0.18F, 0.12F, 0.12F, bridge_color,
                pipe_material));
        }
    } else if (use == assets::GrowableBuildingUse::Office) {
        // Offices keep equipment mostly on the roof, with a restrained mast
        // silhouette rather than residential clutter on every floor.
        if (roof_accessory_allowed && roof_height > 9.0F &&
            prop_chance(visual_variation.hash,
                0x0FF1CE01ULL, 24000U)) {
            add_cylinder(-building_width * 0.22F, roof_y,
                -building_depth * 0.16F, 0.46F, 0.66F, 8U,
                service_metal, service_material);
        }
        if (roof_accessory_allowed && roof_height > 7.0F &&
            prop_chance(visual_variation.hash,
                0xA17E0002ULL, 26000U)) {
            add_cylinder(building_width * 0.29F, roof_y,
                -building_depth * 0.14F, 0.045F, 1.45F, 6U,
                pipe_metal, pipe_material);
        }
        if (building_width > 6.0F && prop_chance(visual_variation.hash,
                0xF1A00001ULL, 22000U)) {
            add_box(-side_x, ground_height + 1.05F,
                front_z - 0.10F, 0.16F, std::clamp(roof_height * 0.62F,
                2.8F, 8.0F), 0.22F, service_metal, service_material);
        }
        // Vertical curtain-wall mullions give offices a structural rhythm at a
        // real ~1.8 m module. They sit over the upper glazing only and stay
        // below the roofline; each strip is one box (12 vertices).
        if (density != assets::GrowableBuildingDensity::Low &&
            building_width > 5.0F && roof_height > 7.0F) {
            const auto mullion_span = std::min(building_width * 0.62F,
                building_width - 0.80F);
            const auto mullion_count = std::clamp(static_cast<std::uint32_t>(
                std::lround(mullion_span / 1.8F)) + 1U, 2U,
                density == assets::GrowableBuildingDensity::High ? 12U : 8U);
            const auto mullion_height = std::min(roof_height - 3.35F,
                std::max(3.5F, roof_height * 0.58F));
            const auto mullion_width = std::clamp(building_width * 0.018F,
                0.08F, 0.16F);
            const auto mullion_z = building_depth * 0.5F + 0.17F;
            const std::array<float, 4> mullion_color{0.17F,0.24F,0.29F,1.0F};
            const auto mullion_material = authored_material_flags(0.24F, 0.38F);
            for (std::uint32_t index = 0U; index < mullion_count; ++index) {
                const auto fraction = mullion_count == 1U ? 0.5F :
                    static_cast<float>(index) / static_cast<float>(mullion_count - 1U);
                count_mullion(add_box(-mullion_span * 0.5F +
                    mullion_span * fraction, ground_height + 3.25F,
                    mullion_z, mullion_width, mullion_height, 0.08F,
                    mullion_color, mullion_material));
            }
        }
    }

    // Phase-2 rooftop vocabulary.  These families deliberately share one
    // clear, flat service zone and are never stamped onto the authored gable,
    // hip, or sawtooth roof planes detected above.  The footprint margins also
    // keep the new silhouettes inside the parcel when a stale save scale is
    // clamped by the runtime selector.
    const auto count_solar = [&](bool appended) {
        if (appended && phase2_metrics != nullptr) ++phase2_metrics->solar_panel_props;
    };
    const auto count_fence = [&](bool appended) {
        if (appended && phase2_metrics != nullptr) ++phase2_metrics->roof_fence_props;
    };
    const auto count_stair = [&](bool appended) {
        if (appended && phase2_metrics != nullptr) ++phase2_metrics->emergency_stair_props;
    };
    const std::array<float, 4> solar_panel{0.12F,0.20F,0.22F,1.0F};
    const std::array<float, 4> safety_rail{0.52F,0.56F,0.57F,1.0F};
    const std::array<float, 4> stair_metal{0.30F,0.32F,0.34F,1.0F};
    const auto solar_material = authored_material_flags(0.34F, 0.28F, 0.02F);
    const auto safety_material = authored_material_flags(0.18F, 0.54F);
    const auto stair_material = authored_material_flags(0.22F, 0.58F);
    if (roof_accessory_allowed) {
        const auto solar_threshold = use == assets::GrowableBuildingUse::Industrial ?
            (density == assets::GrowableBuildingDensity::Low ? 26000U : 42000U) :
            density == assets::GrowableBuildingDensity::High ? 48000U : 30000U;
        const auto solar_candidate = use != assets::GrowableBuildingUse::None &&
            prop_chance(visual_variation.hash, 0x501A0001ULL, solar_threshold);
        if (solar_candidate) {
            const auto panel_count = use == assets::GrowableBuildingUse::Industrial ?
                3U : 1U + static_cast<std::uint32_t>((visual_variation.hash >> 14U) & 1U);
            const auto panel_width = std::min(1.55F, building_width * 0.17F);
            const auto panel_depth = std::min(0.92F, building_depth * 0.15F);
            const auto panel_z = building_depth * 0.31F;
            for (std::uint32_t index = 0U; index < panel_count; ++index) {
                const auto x = (static_cast<float>(index) -
                    static_cast<float>(panel_count - 1U) * 0.5F) *
                    (panel_width + 0.16F);
                count_solar(add_box(x, roof_y + 0.06F, panel_z, panel_width,
                    0.055F, panel_depth, solar_panel, solar_material));
            }
        }

        // A partial guardrail supplies a thin rooftop silhouette while avoiding
        // duplicate geometry on the pre-existing parapet roof variant.
        const auto fence_candidate = visual_variation.roof_variant != 3U &&
            prop_chance(visual_variation.hash, 0xF3CE0001ULL,
                use == assets::GrowableBuildingUse::Residential &&
                    density == assets::GrowableBuildingDensity::High ? 36000U : 25000U);
        if (fence_candidate) {
            const auto fence_width = std::min(building_width * 0.62F, building_width - 0.60F);
            const auto fence_z = building_depth * 0.38F;
            count_fence(add_box(0.0F, roof_y + 0.52F, fence_z, fence_width,
                0.08F, 0.08F, safety_rail, safety_material));
            count_fence(add_box(0.0F, roof_y + 0.26F, fence_z, fence_width,
                0.07F, 0.07F, safety_rail, safety_material));
            for (const auto x : {-fence_width * 0.5F, 0.0F, fence_width * 0.5F}) {
                count_fence(add_box(x, roof_y, fence_z, 0.08F, 0.62F, 0.08F,
                    safety_rail, safety_material));
            }
        }

        // Service stairs are a compact external fire-escape cue. They are
        // reserved for taller non-residential buildings and use four tread
        // slabs, keeping the cost bounded while still reading from a block
        // camera. The guardrail family remains the alternative on most lots.
        const auto stair_candidate = (use == assets::GrowableBuildingUse::Commercial ||
            use == assets::GrowableBuildingUse::Industrial ||
            use == assets::GrowableBuildingUse::Office) && roof_height > 8.0F &&
            building_width > 5.0F && building_depth > 5.0F &&
            prop_chance(visual_variation.hash, 0x57A10001ULL, 18000U);
        if (stair_candidate && !fence_candidate) {
            const auto stair_x = -side_x + 0.38F;
            const auto tread_count = 4U;
            const auto rise = std::min(2.5F, roof_height /
                static_cast<float>(tread_count + 1U));
            for (std::uint32_t index = 0U; index < tread_count; ++index) {
                const auto step = static_cast<float>(index);
                count_stair(add_box(stair_x, ground_height + 0.10F + step * rise,
                    rear_z + 0.24F + step * 0.18F, 0.76F, 0.10F, 0.34F,
                    stair_metal, stair_material));
            }
            count_stair(add_box(stair_x - 0.32F, ground_height + 0.10F,
                rear_z + 0.36F, 0.07F, rise * static_cast<float>(tread_count) +
                    0.42F, 0.07F, safety_rail, safety_material));
        }
    }
}

} // namespace

struct GrowableRevisionCache::State {
    struct Entry {
        std::array<double, 5> footprint;
        BuildingGroundingSample grounding;
        std::uint64_t terrain_dependency = 0U, checked_epoch = 0U;
    };
    std::unordered_map<building::BuildingId, Entry> entries;
    // References to unordered_map elements survive rehash. Clear the matching
    // slot before eviction; this is only a lookup shortcut, not a second cache.
    std::array<Entry*, 32768U> dense_entries{};
    std::deque<building::BuildingId> order;
    std::uint64_t terrain_hash = 0U, terrain_epoch = 0U;
    bool has_terrain = false, valid = false;
    bool body_valid = false;
    const building::ParcelBuildingSystem* body_system = nullptr;
    std::size_t body_parcel_count = 0U, body_building_count = 0U, body_fire_count = 0U;
    std::uint64_t body_revision_token = 0U, body_tenant_revision = 0U;
    std::uint64_t body_terrain_hash = 0U, body_tuning_revision = 0U;
    bool body_has_terrain = false, body_automatic_signs = false, body_only_generated = false;
    bool body_has_catalog = false;
    assets::GrowableBuildingCatalog body_catalog;
    std::uint64_t body_tick_begin = 0U, body_tick_end = 0U, body_revision_value = 0U;
};
GrowableRevisionCache::GrowableRevisionCache() : state_(std::make_unique<State>()) {}
GrowableRevisionCache::~GrowableRevisionCache() = default;
std::size_t GrowableRevisionCache::size() const noexcept { return state_->entries.size(); }
void GrowableRevisionCache::prepare(const terrain::TerrainHeightfield* terrain) {
    const auto hash = terrain != nullptr ? terrain->render_content_hash() : 0U;
    const bool changed = !state_->valid || state_->has_terrain != (terrain != nullptr) || state_->terrain_hash != hash;
    if (!changed) return;
    // Retain unaffected footprints when any other page is edited. A wrap or
    // transition to/from no terrain clears everything conservatively.
    if (!state_->valid || state_->has_terrain != (terrain != nullptr) ||
        state_->terrain_epoch == std::numeric_limits<std::uint64_t>::max()) {
        state_->entries.clear();
        state_->dense_entries.fill(nullptr);
        state_->order.clear();
        state_->terrain_epoch = 0U;
    } else {
        ++state_->terrain_epoch;
    }
    state_->terrain_hash = hash;
    state_->has_terrain = terrain != nullptr;
    state_->valid = true;
}
BuildingGroundingSample GrowableRevisionCache::sample(const terrain::TerrainHeightfield* terrain,
    building::BuildingId id, const building::ParcelFootprint& footprint) {
    const std::array key{footprint.center_x, footprint.center_z, footprint.rotation,
        footprint.width, footprint.depth};
    auto* entry = id < state_->dense_entries.size() ?
        state_->dense_entries[static_cast<std::size_t>(id)] : nullptr;
    if (entry == nullptr) {
        const auto found = state_->entries.find(id);
        if (found != state_->entries.end()) entry = &found->second;
    }
    if (entry != nullptr && entry->footprint == key &&
        entry->checked_epoch == state_->terrain_epoch) return entry->grounding;
    const auto dependency = terrain != nullptr ? metroplex::terrain::footprint_render_height_dependency_hash(
        *terrain, {footprint.center_x,footprint.center_z,footprint.width,footprint.depth,footprint.rotation}) : 0U;
    if (entry != nullptr && entry->footprint == key && entry->terrain_dependency == dependency) {
        entry->checked_epoch = state_->terrain_epoch;
        return entry->grounding;
    }
    const auto sample = sample_building_grounding(terrain, key[0], key[1], key[2], key[3], key[4]);
    if (entry != nullptr) *entry = {key, sample, dependency, state_->terrain_epoch};
    else {
        if (state_->entries.size() >= 32768U) {
            const auto expired = state_->order.front();
            if (expired < state_->dense_entries.size())
                state_->dense_entries[static_cast<std::size_t>(expired)] = nullptr;
            state_->entries.erase(expired);
            state_->order.pop_front();
        }
        const auto [inserted, unused] = state_->entries.emplace(id, State::Entry{key, sample, dependency, state_->terrain_epoch});
        if (id < state_->dense_entries.size())
            state_->dense_entries[static_cast<std::size_t>(id)] = &inserted->second;
        state_->order.push_back(id);
    }
    return sample;
}

struct GrowableRevisionCacheAccess {
    static GrowableRevisionCache::State& get(GrowableRevisionCache& cache) noexcept { return *cache.state_; }
};

static std::uint64_t building_mesh_revision(
    const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick, GrowableRevisionCache* cache,
    std::vector<GrowableBuildingTileRevision>* tile_revisions = nullptr,
    const assets::GrowableBuildingCatalog* snapshot_catalog = nullptr) {
    if (cache != nullptr) cache->prepare(terrain);
    const auto tuning_revision = city_detail_tuning_revision();
    const bool automatic_signs = assets::procgen::automatic_building_signage_enabled();
    const auto* catalog = snapshot_catalog ? snapshot_catalog : system.growable_asset_catalog();
    const bool only_generated = generated_buildings_only();
    const auto body_revision = cache != nullptr && tile_revisions == nullptr && snapshot_catalog == nullptr
        ? system.body_revision()
        : std::optional<std::uint64_t>{};
    const bool can_use_body_cache = body_revision.has_value();
    const auto tenant_revision = can_use_body_cache ? system.tenant_appearance_revision() : 0U;
    const auto parcel_count = can_use_body_cache ? system.parcels().size() : 0U;
    const auto building_count = can_use_body_cache ? system.buildings().size() : 0U;
    const auto fire_count = can_use_body_cache ? system.fires().size() : 0U;
    if (can_use_body_cache) {
        const auto& cached = GrowableRevisionCacheAccess::get(*cache);
        const bool catalog_matches = catalog != nullptr
            ? (cached.body_has_catalog && catalog->shares_snapshot_with(cached.body_catalog))
            : !cached.body_has_catalog;
        if (cached.body_valid && cached.body_system == &system &&
            cached.body_parcel_count == parcel_count &&
            cached.body_building_count == building_count &&
            cached.body_fire_count == fire_count &&
            cached.body_revision_token == *body_revision &&
            cached.body_tenant_revision == tenant_revision &&
            cached.body_terrain_hash == cached.terrain_hash &&
            cached.body_has_terrain == cached.has_terrain &&
            cached.body_tuning_revision == tuning_revision &&
            cached.body_automatic_signs == automatic_signs &&
            cached.body_only_generated == only_generated &&
            catalog_matches &&
            tick >= cached.body_tick_begin && tick < cached.body_tick_end) {
            return cached.body_revision_value;
        }
    }
    auto global_hash = mix_revision(revision_offset, 0x4255494C44564155ULL); // visual variation v5
    global_hash = mix_revision(global_hash, tuning_revision);
    std::unordered_map<std::uint64_t, std::uint64_t> tile_hashes;
    const auto bindings = system.asset_bindings();
    const auto* sign_exposure=automatic_signs
        ? &night_sign_exposure_index(system) : nullptr;
    global_hash = mix_revision(global_hash, automatic_signs);
    std::size_t binding_index = 0;
    std::uint64_t valid_tick_begin = 0U;
    std::uint64_t valid_tick_end = std::numeric_limits<std::uint64_t>::max();
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* parcel = system.find(building.parcel);
        if (parcel == nullptr) continue;
        // Buildings and bindings are both ordered by building id. Merge once
        // instead of binary-searching the binding array for every city building.
        while (binding_index < bindings.size() && bindings[binding_index].building_id < building.id)
            ++binding_index;
        const auto* binding = binding_index < bindings.size() && bindings[binding_index].building_id == building.id ? &bindings[binding_index] : nullptr;
        std::optional<building::BuildingAssetBinding> presentation;
        if (catalog) {
            presentation = resolve_presentation_binding(*catalog, building, *parcel, binding, only_generated);
            binding = presentation ? &*presentation : nullptr;
        }
        const building::BuildingAssetBinding missing_binding{building.id};
        if (!binding) binding=&missing_binding;
        auto* destination = &global_hash;
        if (tile_revisions != nullptr) {
            const auto x = static_cast<std::int32_t>(std::floor(parcel->footprint.center_x / 128.0));
            const auto z = static_cast<std::int32_t>(std::floor(parcel->footprint.center_z / 128.0));
            const auto key = (std::uint64_t(static_cast<std::uint32_t>(x)) << 32U) |
                static_cast<std::uint32_t>(z);
            destination = &tile_hashes.try_emplace(key, global_hash).first->second;
        }
        auto& hash = *destination;
        hash = mix_revision(hash, building.id);
        hash = mix_revision(hash,static_cast<std::uint8_t>(system.tenant_appearance(building.id)));
        hash = mix_revision(hash, building.floor_count);
        hash = mix_revision(hash, display_condition_band(building));
        // Condition bands affect authored variants, but age_ticks only changes
        // parcel-life dressing. Its independent revision avoids rebuilding the
        // city's body at a site-maturity boundary.
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.width));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.depth));
        for (const auto word : binding->revision.id.words) hash = mix_revision(hash, word);
        hash = mix_revision(hash, binding->revision.revision);
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(binding->scale));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(binding->offset_x));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(binding->offset_z));
        hash = mix_revision(hash, static_cast<std::uint8_t>(binding->surface_override));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.center_x));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.center_z));
        hash = mix_revision(hash, std::bit_cast<std::uint64_t>(parcel->footprint.rotation));
        hash = mix_revision(hash, building.variation_seed);
        // Side clearance can change across a tile boundary. Hash the actual
        // local result, so neighbouring parcel edits invalidate this tile too.
        const auto* sign_catalog=snapshot_catalog ? snapshot_catalog : system.growable_asset_catalog();
        if (tile_revisions && terrain) {
            const auto terrain_dependency = [&](const building::ParcelFootprint& footprint) {
                return terrain::footprint_render_height_dependency_hash(*terrain,
                    {footprint.center_x, footprint.center_z, footprint.width, footprint.depth, footprint.rotation});
            };
            hash = mix_revision(hash, terrain_dependency(parcel->footprint));
            const auto* document = catalog ? catalog->resolve(binding->revision) : nullptr;
            if (document) {
                const auto fitted_scale = std::max(.05F, std::min({binding->scale,
                    static_cast<float>(parcel->footprint.width) / std::max(.01F, document->growable.footprint_width),
                    static_cast<float>(parcel->footprint.depth) / std::max(.01F, document->growable.footprint_depth)}));
                const auto fitted = building::fitted_building_occupancy_footprint(parcel->footprint,
                    document->growable.footprint_width, document->growable.footprint_depth, fitted_scale,
                    binding->offset_x, binding->offset_z);
                hash = mix_revision(hash, terrain_dependency(fitted));
            }
        }
        const bool sign_use=building.land_use==building::BuildingUse::Commercial ||
            building.land_use==building::BuildingUse::Office || building.land_use==building::BuildingUse::Mixed;
        if (sign_exposure && sign_catalog && sign_use) if (const auto* doc=sign_catalog->resolve(binding->revision)) {
            const float fit=std::max(.05F,std::min({binding->scale,
                static_cast<float>(parcel->footprint.width)/std::max(.01F,doc->growable.footprint_width),
                static_cast<float>(parcel->footprint.depth)/std::max(.01F,doc->growable.footprint_depth)}));
            const auto exposure=sign_exposure->exposure(*parcel,*doc,fit,binding->offset_x,binding->offset_z);
            hash=mix_revision(hash,exposure.known);
            hash=mix_revision(hash,std::bit_cast<std::uint32_t>(exposure.open_until_x_m));
        }
        const auto* fire = system.fire_state({building.id, building.generation});
        hash = mix_revision(hash, fire_damage_band(fire));
        hash = mix_revision(hash, quake_destroyed_body(building, fire) ? 1U : 0U);
        const auto grounding = cache != nullptr ? cache->sample(terrain, building.id, parcel->footprint) : sample_building_grounding(terrain,
            parcel->footprint.center_x, parcel->footprint.center_z,
            parcel->footprint.rotation, parcel->footprint.width,
            parcel->footprint.depth);
        hash = mix_revision(hash, grounding.valid ? 1U : 0U);
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(grounding.minimum_height));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(grounding.maximum_height));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(grounding.placement_height));
        hash = mix_revision(hash, std::bit_cast<std::uint32_t>(grounding.foundation_depth));
        const bool constructing =
            building.lifecycle == building::BuildingLifecycleState::UnderConstruction;
        hash = mix_revision(hash, constructing ? 1U : 0U);
        if (constructing) {
            hash = mix_revision(hash, building.construction_started_tick);
            hash = mix_revision(hash, building.construction_duration);
            const auto step = construction_step(building, tick);
            hash = mix_revision(hash, step);
            if (can_use_body_cache) {
                if (step > 0U) valid_tick_begin = std::max(valid_tick_begin, tick);
                if (step < construction_steps) {
                    const auto duration = std::max<std::uint64_t>(1U, building.construction_duration);
                    const auto delta = static_cast<std::uint64_t>(std::ceil(
                        static_cast<long double>(step + 1U) * static_cast<long double>(duration) /
                        static_cast<long double>(construction_steps)));
                    std::uint64_t next_tick = building.construction_started_tick <=
                        std::numeric_limits<std::uint64_t>::max() - delta
                        ? building.construction_started_tick + delta
                        : std::numeric_limits<std::uint64_t>::max();
                    if (next_tick <= tick) next_tick = tick < std::numeric_limits<std::uint64_t>::max() ? tick + 1U : tick;
                    while (next_tick > tick + 1U && construction_step(building, next_tick - 1U) > step)
                        --next_tick;
                    while (next_tick < std::numeric_limits<std::uint64_t>::max() &&
                        construction_step(building, next_tick) == step)
                        ++next_tick;
                    valid_tick_end = std::min(valid_tick_end, next_tick);
                }
            }
        }
    }
    if (tile_revisions != nullptr) {
        tile_revisions->reserve(tile_hashes.size());
        for (const auto& [key, revision] : tile_hashes)
            tile_revisions->push_back({std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(key >> 32U)),
                std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(key)), revision});
        std::sort(tile_revisions->begin(), tile_revisions->end(), [](const auto& a, const auto& b) {
            return a.x != b.x ? a.x < b.x : a.z < b.z;
        });
    } else if (can_use_body_cache) {
        auto& cached = GrowableRevisionCacheAccess::get(*cache);
        cached.body_valid = true;
        cached.body_system = &system;
        cached.body_parcel_count = parcel_count;
        cached.body_building_count = building_count;
        cached.body_fire_count = fire_count;
        cached.body_revision_token = *body_revision;
        cached.body_tenant_revision = tenant_revision;
        cached.body_terrain_hash = cached.terrain_hash;
        cached.body_has_terrain = cached.has_terrain;
        cached.body_tuning_revision = tuning_revision;
        cached.body_automatic_signs = automatic_signs;
        cached.body_only_generated = only_generated;
        cached.body_has_catalog = catalog != nullptr;
        if (catalog != nullptr) cached.body_catalog = *catalog;
        else cached.body_catalog = {};
        cached.body_tick_begin = valid_tick_begin;
        cached.body_tick_end = valid_tick_end;
        cached.body_revision_value = global_hash;
    }
    return global_hash;
}

std::vector<GrowableBuildingTileRevision> growable_building_tile_revisions(
    const building::ParcelBuildingSystem& system, const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick, GrowableRevisionCache* cache, const assets::GrowableBuildingCatalog* catalog) {
    std::vector<GrowableBuildingTileRevision> result;
    (void)building_mesh_revision(system, terrain, tick, cache, &result, catalog);
    return result;
}

std::uint64_t growable_building_mesh_revision(const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick) {
    return growable_building_revisions(system, terrain, tick).scene;
}

std::uint64_t growable_building_body_revision(const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick, GrowableRevisionCache* cache,
    const assets::GrowableBuildingCatalog* catalog) {
    return building_mesh_revision(system, terrain, tick, cache, nullptr, catalog);
}

GrowableBuildingRevisions growable_building_revisions(const building::ParcelBuildingSystem& system,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick, GrowableRevisionCache* cache,
    const assets::GrowableBuildingCatalog* catalog) {
    GrowableBuildingRevisions result;
    result.body = building_mesh_revision(system, terrain, tick, cache, nullptr, catalog);
    result.scene = result.body;
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        if (const auto* parcel = system.find(building.parcel))
            result.scene = mix_revision(result.scene, parcel_life_dressing_revision(*parcel, building));
    }
    return result;
}

static GrowableRevisionCache& fitted_grounding_cache(const terrain::TerrainHeightfield* terrain) {
    thread_local GrowableRevisionCache cache;
    cache.prepare(terrain);
    return cache;
}

bool capture_growable_building_physical_bounds(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick,
    std::vector<GrowableBuildingPhysicalBounds>& output,
    GrowablePhysicalBoundsMetrics* output_metrics, std::string* error, std::stop_token stop_token, bool* cancelled) {
    if (cancelled) *cancelled = false;
    const auto bounds_capture_observed_stop = [&] {
        if (!stop_token.stop_requested()) return false;
        if (cancelled) *cancelled = true;
        return true;
    };
    if (bounds_capture_observed_stop()) return false;
    std::string preview_error = error ? *error : std::string{};
    AssetPreviewTextureScope texture_scope;
    struct HeightRange { float center, minimum, maximum; };
    struct LocalBounds {
        float min_x = std::numeric_limits<float>::infinity(), min_z = min_x;
        float max_x = -std::numeric_limits<float>::infinity(), max_z = max_x;
        float min_y = std::numeric_limits<float>::infinity(), max_y = -min_y;
        float authored_height = 3.0F;
        std::vector<HeightRange> signs;
        BuildingFireSurfaceSources fire_sources{};
        bool valid = false;
    };
    struct BoundsKey {
        assets::AssetRevision revision{};
        std::string appearance_id;
        std::uint8_t step=255U;
        std::uint8_t band=0U;
        bool operator==(const BoundsKey&) const noexcept = default;
    };
    struct BoundsKeyHash {
        std::size_t operator()(const BoundsKey& key) const noexcept {
            const AppearanceMeshKey appearance{key.revision,key.appearance_id,key.band};
            auto value=AppearanceMeshKeyHash{}(appearance);
            return value^static_cast<std::size_t>(key.step);
        }
    };
    struct Cache {
        std::filesystem::path root;
        std::unordered_map<BoundsKey,LocalBounds,BoundsKeyHash> entries;
        std::size_t bytes = 0;
    };
    thread_local Cache bounds_cache;
    constexpr std::size_t byte_limit = 4U * 1024U * 1024U;
    constexpr std::size_t entry_limit = 512U;
    const auto root = asset_root.lexically_normal();
    if (bounds_cache.root != root) { bounds_cache = {}; bounds_cache.root = root; }
    auto& grounding_cache = fitted_grounding_cache(terrain);
    const auto templates_owner = mesh_template_cache(asset_root);
    auto& templates = *templates_owner;
    GrowablePhysicalBoundsMetrics metrics;
    std::vector<GrowableBuildingPhysicalBounds> result;
    result.reserve(system.buildings().size());
    for (const auto& entity : system.buildings()) {
        if (bounds_capture_observed_stop()) return false;
        if (entity.lifecycle == building::BuildingLifecycleState::Vacant ||
            entity.lifecycle == building::BuildingLifecycleState::Planned ||
            entity.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* parcel = system.find(entity.parcel);
        const auto* binding = system.asset_binding(entity.id);
        if (!parcel) continue;
        const auto presentation = resolve_presentation_binding(catalog, entity, *parcel, binding, generated_buildings_only());
        if (!presentation) continue;
        binding = &*presentation;
        const auto* document = catalog.resolve(binding->revision);
        if (!document) continue;
        const bool constructing = entity.lifecycle == building::BuildingLifecycleState::UnderConstruction;
        const bool full_generated = !constructing && is_procedural_building(*document);
        const auto seed=entity.variation_seed==0U ? entity.id : entity.variation_seed;
        const auto* appearance=constructing ? nullptr :
            assets::select_asset_appearance(*document,seed);
        const BoundsKey key{binding->revision,
            appearance!=nullptr ? appearance->id : std::string{},
            constructing ? construction_step(entity,tick) : std::uint8_t{255U}, display_condition_band(entity)};
        auto found = bounds_cache.entries.find(key);
        LocalBounds scratch;
        const LocalBounds* local = nullptr;
        if (found != bounds_cache.entries.end()) { local = &found->second; ++metrics.cache_hits; }
        else {
            RoadRenderMesh generated;
            const RoadRenderMesh* source = nullptr;
            if (constructing) {
                const ConstructionMeshKey construction_key{key.revision,key.step};
                const auto existing = templates.construction.find(construction_key);
                if (existing != templates.construction.end()) { generated = existing->second; source = &generated; }
                else {
                    ++metrics.template_builds;
                    if (bounds_capture_observed_stop()) return false;
                    const bool preview_ok = build_asset_preview_mesh(asset_root, construction_proxy(*document, key.step), generated, error ? &preview_error : nullptr);
                    if (!preview_ok) { if (error) *error = preview_error; return false; }
                    if (bounds_capture_observed_stop()) return false;
                    source = &generated;
                }
            } else if (appearance!=nullptr) {
                const AppearanceMeshKey template_key{binding->revision,appearance->id,key.band};
                auto& bounds_templates=full_generated ? templates.appearance_authored : templates.appearance_compact;
                const auto existing=bounds_templates.find(template_key);
                if (existing!=bounds_templates.end()) { generated=existing->second; source=&generated; }
                else {
                    ++metrics.template_builds;
                    const auto resolved=assets::resolve_asset_appearance(*document,seed);
                    AssetPreviewLimits limits; limits.compact_facade_panels=!full_generated; limits.condition_band=key.band;
                    if (bounds_capture_observed_stop()) return false;
                    const bool preview_ok = build_asset_preview_mesh(asset_root,resolved.document,generated,
                        error ? &preview_error : nullptr,limits);
                    if (!preview_ok) { if (error) *error = preview_error; return false; }
                    if (bounds_capture_observed_stop()) return false;
                    source=&generated;
                    templates.retain_appearance(bounds_templates, template_key,generated);
                }
            } else {
                auto& bounds_templates = full_generated ? templates.authored : templates.compact;
                const auto existing = bounds_templates.find(AppearanceMeshKey{binding->revision,{},key.band});
                if (existing != bounds_templates.end()) { generated = existing->second; source = &generated; }
                else {
                    ++metrics.template_builds;
                    AssetPreviewLimits limits; limits.compact_facade_panels = !full_generated; limits.condition_band=key.band;
                    if (bounds_capture_observed_stop()) return false;
                    const bool preview_ok = build_asset_preview_mesh(asset_root, *document, generated, error ? &preview_error : nullptr, limits);
                    if (!preview_ok) { if (error) *error = preview_error; return false; }
                    if (bounds_capture_observed_stop()) return false;
                    source = &generated;
                }
            }
            ++metrics.template_scans;
            if (bounds_capture_observed_stop()) return false;
            scratch.fire_sources = building_fire_surface_sources(*source);
            if (bounds_capture_observed_stop()) return false;
            const auto centers = japanese_sign_face_centers(*source);
            if (bounds_capture_observed_stop()) return false;
            std::unordered_map<std::uint32_t, HeightRange> signs;
            for (std::size_t i = 0; i < source->vertices.size(); ++i) {
                if ((i & 1023U) == 0U && bounds_capture_observed_stop()) return false;
                const auto& p = source->vertices[i].position;
                if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
                    if (error) *error = "non-finite authored building bounds";
                    return false;
                }
                scratch.valid = true;
                scratch.min_x = std::min(scratch.min_x, p[0]); scratch.max_x = std::max(scratch.max_x, p[0]);
                scratch.min_z = std::min(scratch.min_z, p[2]); scratch.max_z = std::max(scratch.max_z, p[2]);
                if (std::isfinite(centers[i])) {
                    auto [range, inserted] = signs.try_emplace(std::bit_cast<std::uint32_t>(centers[i]),
                        HeightRange{centers[i], p[1], p[1]});
                    (void)inserted;
                    range->second.minimum = std::min(range->second.minimum, p[1]);
                    range->second.maximum = std::max(range->second.maximum, p[1]);
                } else {
                    scratch.min_y = std::min(scratch.min_y, p[1]); scratch.max_y = std::max(scratch.max_y, p[1]);
                }
            }
            for (const auto& [unused, range] : signs) { (void)unused; scratch.signs.push_back(range); }
            for (const auto& object : document->objects)
                scratch.authored_height = std::max(scratch.authored_height,
                    object.position[1] + object.dimensions[1] * 0.5F);
            const auto bytes = sizeof(LocalBounds) + scratch.signs.capacity() * sizeof(HeightRange);
            if (bounds_capture_observed_stop()) return false;
            if (bytes <= byte_limit) {
                if (bounds_cache.entries.size() >= entry_limit || bounds_cache.bytes + bytes > byte_limit) {
                    bounds_cache.entries.clear(); bounds_cache.bytes = 0;
                }
                const auto inserted = bounds_cache.entries.emplace(key, std::move(scratch));
                bounds_cache.bytes += bytes; local = &inserted.first->second;
            } else local = &scratch;
        }
        if (!local->valid) continue;
        const auto parcel_fit_scale = std::min(
            static_cast<float>(parcel->footprint.width) / std::max(0.01F, document->growable.footprint_width),
            static_cast<float>(parcel->footprint.depth) / std::max(0.01F, document->growable.footprint_depth));
        const auto scale = std::max(0.05F, std::min(binding->scale, parcel_fit_scale));
        auto footprint = building::fitted_building_occupancy_footprint(parcel->footprint,
            document->growable.footprint_width,document->growable.footprint_depth,scale,
            binding->offset_x,binding->offset_z);
        if (bounds_capture_observed_stop()) return false;
        const auto grounding = grounding_cache.sample(terrain, entity.id, footprint);
        if (bounds_capture_observed_stop()) return false;
        const auto maximum_foundation = std::max(0.8F, local->authored_height * scale * 0.30F);
        if (!grounding.valid || grounding.footprint_slope > 0.30 || grounding.foundation_depth > maximum_foundation) continue;
        const auto variation = building_visual_variation(seed, document->growable.use);
        const auto vertical = growable_authored_vertical_scale(entity.floor_count,
            local->authored_height,scale,variation.height_factor,
            document->provenance.starts_with("Metroplex metropolitan architecture "),
            (document->provenance.ends_with("Japanese large facilities") || assets::piloti_house::owns_lot(*document) ||
                assets::photo_building_sites::owns_lot(*document)),
            is_procedural_building(*document));
        const auto ground = grounding.placement_height;
        float bottom = std::numeric_limits<float>::infinity(), top = -bottom;
        if (std::isfinite(local->min_y)) {
            bottom = japanese_sign_world_height(local->min_y, std::numeric_limits<float>::quiet_NaN(),
                scale, variation.height_factor, vertical, ground);
            top = japanese_sign_world_height(local->max_y, std::numeric_limits<float>::quiet_NaN(),
                scale, variation.height_factor, vertical, ground);
        }
        for (const auto& sign : local->signs) {
            bottom = std::min(bottom, japanese_sign_world_height(sign.minimum, sign.center,
                scale, variation.height_factor, vertical, ground));
            top = std::max(top, japanese_sign_world_height(sign.maximum, sign.center,
                scale, variation.height_factor, vertical, ground));
        }
        const float cx = (local->min_x * scale + local->max_x * scale) * 0.5F;
        const float cz = (local->min_z * scale + local->max_z * scale) * 0.5F;
        const auto sine = static_cast<float>(std::sin(footprint.rotation));
        const auto cosine = static_cast<float>(std::cos(footprint.rotation));
        GrowableBuildingPhysicalBounds bounds{entity.id,
            static_cast<float>(footprint.center_x) + cx * cosine - cz * sine,
            static_cast<float>(footprint.center_z) + cx * sine + cz * cosine,
            (local->max_x - local->min_x) * scale, (local->max_z - local->min_z) * scale,
            footprint.rotation, bottom, double(top) - bottom, seed, entity.land_use};
        bounds.fire_surface_source_count = local->fire_sources.count;
        for (std::uint8_t i=0; i<bounds.fire_surface_source_count; ++i) {
            const auto& source = local->fire_sources.points[i];
            const auto x = source[0] * scale, z = source[2] * scale;
            bounds.fire_surface_sources[i] = {
                static_cast<float>(footprint.center_x) + x * cosine - z * sine,
                japanese_sign_world_height(source[1], std::numeric_limits<float>::quiet_NaN(),
                    scale, variation.height_factor, vertical, ground),
                static_cast<float>(footprint.center_z) + x * sine + z * cosine};
        }
        result.push_back(bounds);
    }
    if (bounds_capture_observed_stop()) return false;
    output = std::move(result);
    if (output_metrics) *output_metrics = metrics;
    if (error) *error = std::move(preview_error);
    return true;
}

bool build_growable_building_mesh(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog, const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain, std::uint64_t tick, RoadRenderMesh& output,
    GrowableBuildingMeshMetrics* output_metrics, std::string* error, GrowableDetailFocus detail_focus,
    GrowableMeshLayer layer, const RoadRenderBounds* region, building::BuildingId only_building,
    bool include_destroyed_body, std::span<const building::BuildingEntity* const> tile_members,
    std::vector<GrowableBuildingBodySpan>* output_body_spans, bool experimental_far_house_shell) {
    AssetPreviewTextureScope texture_scope;
    // Construction changes geometry, not terrain. Retain fitted footprint
    // samples across batches; each worker owns its own cache.
    auto& fitted_grounding=fitted_grounding_cache(terrain);
    struct TransformedBody { std::uint64_t revision=0; RoadRenderMesh mesh; };
    struct BodyCache {
        std::filesystem::path root;
        std::unordered_map<building::BuildingId,TransformedBody> entries;
        std::size_t bytes=0;
    };
    thread_local BodyCache body_cache;
    constexpr std::size_t cache_limit=64U*1024U*1024U;
    if(body_cache.root!=asset_root) {body_cache.entries.clear();body_cache.bytes=0;body_cache.root=asset_root;}
    GrowableBuildingMeshMetrics metrics;
    const bool profile_mesh = [] {
#ifdef _MSC_VER
        std::size_t length = 0;
        return getenv_s(&length, nullptr, 0, "METROPLEX_PROFILE_BUILDING_MESH") == 0 && length > 0;
#else
        return std::getenv("METROPLEX_PROFILE_BUILDING_MESH") != nullptr;
#endif
    }();
    using ProfileClock = std::chrono::steady_clock;
    const auto profile_start = profile_mesh ? ProfileClock::now() : ProfileClock::time_point{};
    double selection_ms = 0, template_ms = 0, preview_ms = 0;
    std::size_t template_hits = 0, template_misses = 0;
    // Temporary overview diagnostics for the far massing prototype (triangles per category).
    std::size_t diag_massing = 0, diag_massing_count = 0, diag_procedural = 0, diag_procedural_count = 0,
        diag_authored = 0, diag_authored_count = 0, diag_building_extras = 0;
    RoadRenderMesh generated;
    // Appending one authored template per building used to reserve exactly the
    // next size on every iteration. A synchronized construction wave therefore
    // copied the accumulated city mesh hundreds of times. Built-in authored
    // buildings plus their bounded industrial lot dressing stay below these
    // conservative template estimates; hard limits still protect unusually
    // large imported assets.
    auto render_buildings=system.buildings();
    if(only_building!=0) {
        const auto* found = system.find_building_id(only_building);
        render_buildings = found ? std::span<const building::BuildingEntity>{found, 1U} :
            std::span<const building::BuildingEntity>{};
    }
    const auto selected=only_building==0 ? tile_members : std::span<const building::BuildingEntity* const>{};
    const auto count=selected.empty()?render_buildings.size():selected.size();
    const auto building_count = region ? std::min<std::size_t>(64U, count) : count;
    metrics.rendered_building_ids.reserve(building_count);
    std::vector<GrowableBuildingBodySpan> body_spans;
    if (output_body_spans != nullptr) body_spans.reserve(building_count);
    const std::size_t estimated_vertices = layer == GrowableMeshLayer::FarBase ? 80U : 320U;
    const std::size_t estimated_indices = layer == GrowableMeshLayer::FarBase ? 256U : 1024U;
    generated.vertices.reserve(std::min(maximum_vertices,
        building_count > maximum_vertices / estimated_vertices ? maximum_vertices :
            building_count * estimated_vertices));
    generated.indices.reserve(std::min(maximum_indices,
        building_count > maximum_indices / estimated_indices ? maximum_indices :
            building_count * estimated_indices));
    const auto templates_owner = mesh_template_cache(asset_root);
    auto& templates = *templates_owner;
    struct DressingRequest {
        const building::BuildingEntity* building;
        building::ParcelRecord parcel;
        const assets::AssetDocument* document;
        float scale, ground, foundation;
        building::TenantAppearance tenant_appearance;
    };
    std::vector<DressingRequest> dressing_requests;
    dressing_requests.reserve(building_count);
    std::vector<DressingRequest> permanent_ground_requests;
    permanent_ground_requests.reserve(building_count);
    struct SignRequest { assets::procgen::NightSignLayout layout; building::ParcelRecord parcel; float ground; };
    std::vector<SignRequest> sign_requests;
    const bool automatic_signs=assets::procgen::automatic_building_signage_enabled();
    const auto* sign_exposure=automatic_signs
        ? &night_sign_exposure_index(system) : nullptr;
    for(std::size_t building_index=0;building_index<count;++building_index) {
        const auto& building=selected.empty()?render_buildings[building_index]:*selected[building_index];
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* fire_state = system.fire_state({building.id, building.generation});
        if (!include_destroyed_body && quake_destroyed_body(building, fire_state)) continue;
        const auto* parcel = system.find(building.parcel);
        if (region && (parcel == nullptr || parcel->footprint.center_x < region->minimum_x ||
            parcel->footprint.center_x >= region->maximum_x ||
            parcel->footprint.center_z < region->minimum_y ||
            parcel->footprint.center_z >= region->maximum_y)) continue;
        const auto* binding = system.asset_binding(building.id);
        if (parcel == nullptr) { ++metrics.missing_revisions; continue; }
        const auto selection_start = profile_mesh ? ProfileClock::now() : ProfileClock::time_point{};
        const auto presentation = resolve_presentation_binding(catalog, building, *parcel, binding, generated_buildings_only());
        if (profile_mesh) selection_ms += std::chrono::duration<double, std::milli>(ProfileClock::now()-selection_start).count();
        if (!presentation) { if (!binding) ++metrics.unbound; ++metrics.no_candidate; continue; }
        binding = &*presentation;
        const auto* document = catalog.resolve(binding->revision);
        if (document == nullptr) { ++metrics.missing_revisions; ++metrics.no_candidate; continue; }
        const auto visual_seed = building.variation_seed == 0U ?
            building.id : building.variation_seed;
        const auto damage_band = fire_damage_band(fire_state);
        const auto condition_band = display_condition_band(building);
        const auto* appearance=assets::select_asset_appearance(*document,visual_seed);
        const bool explicit_appearance=appearance!=nullptr &&
            building.lifecycle!=building::BuildingLifecycleState::UnderConstruction;
        const AppearanceMeshKey appearance_key{binding->revision,
            explicit_appearance ? appearance->id : std::string{}, condition_band,
            layer == GrowableMeshLayer::MidDetails};
        const bool compact = layer == GrowableMeshLayer::CompactBase || layer == GrowableMeshLayer::FarBase ||
            (layer == GrowableMeshLayer::Combined && detail_focus.enabled && std::hypot(
            parcel->footprint.center_x - detail_focus.x,
            parcel->footprint.center_z - detail_focus.z) > detail_focus.radius);
        RoadRenderMesh owned_mesh;
        const auto template_start = profile_mesh ? ProfileClock::now() : ProfileClock::time_point{};
        // Aliasing ownership pins immutable cache geometry across eviction by
        // other workers, without copying every template for every building.
        std::shared_ptr<const RoadRenderMesh> pinned_mesh;
        if (building.lifecycle == building::BuildingLifecycleState::UnderConstruction) {
            const ConstructionMeshKey key{binding->revision,
                construction_step(building, tick)};
            const auto found = templates.construction.find(key);
            if (found == templates.construction.end()) {
                const auto proxy = construction_proxy(*document, key.step);
                if (!build_asset_preview_mesh(asset_root, proxy, owned_mesh, error)) return false;
                templates.construction.emplace(key, owned_mesh);
            } else pinned_mesh = {found.entry, &found->second};
            ++metrics.construction_proxies;
            // The construction proxy is already complete in the base layer.
            if ((layer == GrowableMeshLayer::NearDetails || layer == GrowableMeshLayer::MidDetails)) {
                pinned_mesh.reset();
                owned_mesh = {};
            }
        } else {
            auto& cache = (layer == GrowableMeshLayer::NearDetails || layer == GrowableMeshLayer::MidDetails) ? templates.detail :
                (compact ? templates.compact : templates.authored);
            auto& appearance_cache=(layer==GrowableMeshLayer::NearDetails || layer==GrowableMeshLayer::MidDetails) ?
                templates.appearance_detail : compact ?
                templates.appearance_compact : templates.appearance_authored;
            if (explicit_appearance) {
                const auto found=appearance_cache.find(appearance_key);
                if (found==appearance_cache.end()) {
                    ++template_misses;
                    const auto preview_start=profile_mesh ? ProfileClock::now() : ProfileClock::time_point{};
                    const auto resolved=assets::resolve_asset_appearance(*document,visual_seed);
                    AssetPreviewLimits limits;
                    limits.compact_facade_panels=compact;
                    limits.condition_band=condition_band;
                    limits.mid_detail_only=layer==GrowableMeshLayer::MidDetails;
                    limits.facade_detail_only=(layer==GrowableMeshLayer::NearDetails || layer==GrowableMeshLayer::MidDetails);
                    if (!build_asset_preview_mesh(asset_root,resolved.document,owned_mesh,error,limits)) return false;
                    if (profile_mesh) preview_ms += std::chrono::duration<double, std::milli>(ProfileClock::now()-preview_start).count();
                    templates.retain_appearance(appearance_cache,appearance_key,owned_mesh);
                } else { ++template_hits; pinned_mesh = {found.entry, &found->second}; }
            } else {
                const auto found = cache.find(appearance_key);
                if (found == cache.end()) {
                    ++template_misses;
                    const auto preview_start=profile_mesh ? ProfileClock::now() : ProfileClock::time_point{};
                    AssetPreviewLimits limits;
                    limits.compact_facade_panels = compact;
                    limits.condition_band=condition_band;
                    limits.mid_detail_only=layer==GrowableMeshLayer::MidDetails;
                    limits.facade_detail_only = (layer == GrowableMeshLayer::NearDetails || layer == GrowableMeshLayer::MidDetails);
                    if (!build_asset_preview_mesh(asset_root, *document, owned_mesh, error, limits)) return false;
                    if (profile_mesh) preview_ms += std::chrono::duration<double, std::milli>(ProfileClock::now()-preview_start).count();
                    cache.emplace(appearance_key, owned_mesh);
                } else { ++template_hits; pinned_mesh = {found.entry, &found->second}; }
            }
        }
        if (profile_mesh) template_ms += std::chrono::duration<double, std::milli>(ProfileClock::now()-template_start).count();
        // Current catalogue revisions have purpose-authored distant documents.
        // Unlike a height field these preserve their separate walls, roof
        // planes and ridges. Keep imported/custom and unknown historical assets
        // on CompactBase, and keep construction proxies unchanged. Rebuild a
        // variant from its resolved appearance so material overrides survive.
        bool far_facade_tags = false;
        const bool house_shell = experimental_far_house_shell && building.floor_count <= 3U &&
            document->growable.use == assets::GrowableBuildingUse::Residential &&
            document->growable.density == assets::GrowableBuildingDensity::Low && document->mesh_path.empty();
        const bool far_massing = far_massing_enabled() && experimental_far_house_shell &&
            document->mesh_path.empty() && is_procedural_building(*document);
        if ((layer == GrowableMeshLayer::FarBase || house_shell || far_massing) &&
            building.lifecycle != building::BuildingLifecycleState::UnderConstruction &&
            ((house_shell && is_procedural_building(*document)) || far_massing ||
                assets::piloti_house::owns_lot(*document) ||
                assets::photo_building_sites::owns_lot(*document) ||
                assets::reference_batch::owns_candidate(*document))) {
            const auto compact_mesh = pinned_mesh ? pinned_mesh.get() : &owned_mesh;
            const auto build_far = [&]() {
                auto source = explicit_appearance ?
                    assets::resolve_asset_appearance(*document, visual_seed).document : *document;
                const bool procedural = is_procedural_building(source);
                auto distant = procedural ? source : assets::piloti_house::owns_lot(source) ?
                    assets::piloti_house::distant_document(source) :
                    assets::photo_building_sites::distant_document(source);
                AssetPreviewLimits limits;
                limits.compact_facade_panels = true;
                limits.condition_band = condition_band;
                RoadRenderMesh candidate;
                std::string far_error;
                std::size_t massing_objects = 0U;
                bool massing_built = false;
                if (!procedural && !build_asset_preview_mesh(asset_root, distant, candidate, &far_error, limits))
                    return RoadRenderMesh{};
                if (far_massing) {
                    massing_objects = distant.objects.size();
                    far_massing_document(distant);
                    RoadRenderMesh massing;
                    if (build_asset_preview_mesh(asset_root, distant, massing, &far_error, limits) &&
                        !massing.indices.empty() && massing.indices.size() < compact_mesh->indices.size()) {
                        candidate = std::move(massing);
                        massing_built = true;
                        mark_far_facades(candidate, document->growable.use, true);
                    }
                } else if (house_shell) {
                    // Preserve the authored roof and glazing. Strip small opaque
                    // fittings and trim from the already authored far model.
                    const auto removed = std::erase_if(distant.objects, [&](const assets::AssetObject& object) {
                        const std::string_view name = object.name;
                        if (object.kind != assets::AssetObjectKind::Box ||
                            name.find("roof") != name.npos || name.find("ridge") != name.npos ||
                            name.find("glass") != name.npos || name.find("glazing") != name.npos) return false;
                        if (std::any_of(object.face_materials.begin(), object.face_materials.end(), [&](auto slot) {
                                return slot >= distant.materials.size() || distant.materials[slot].emission > 0.F ||
                                    distant.materials[slot].alpha_mode != assets::AssetAlphaMode::Opaque;
                            })) return false;
                        auto spans = object.dimensions;
                        std::sort(spans.begin(), spans.end());
                        return spans[0] <= .25F && spans[1] <= .45F &&
                            (name.find("trim") != name.npos || name.find("rail") != name.npos ||
                             name.find("fascia") != name.npos || name.find("jamb") != name.npos ||
                             name.find("sill") != name.npos || name.find("mullion") != name.npos ||
                             name.find("gutter") != name.npos || name.find("pipe") != name.npos ||
                             name.find("post") != name.npos || name.find("fence") != name.npos ||
                             name.find("course") != name.npos || name.find("flashing") != name.npos ||
                             name.find("skirting") != name.npos);
                    });
                    RoadRenderMesh shell;
                    if (removed && build_asset_preview_mesh(asset_root, distant, shell, &far_error, limits) &&
                        !shell.indices.empty() && shell.indices.size() <
                            (procedural ? compact_mesh->indices.size() : candidate.indices.size())) {
                        candidate = std::move(shell);
                    }
                }
                if (candidate.indices.empty() || candidate.indices.size() >= compact_mesh->indices.size() ||
                    candidate.vertices.size() >= compact_mesh->vertices.size()) return RoadRenderMesh{};
                if (massing_built) core::log_format(core::LogLevel::Info,
                    "Far massing: {} objects {} -> {} triangles {} -> {}",
                    source.name, massing_objects, distant.objects.size(),
                    compact_mesh->indices.size() / 3U, candidate.indices.size() / 3U);
                if (house_shell && !massing_built) core::log_format(core::LogLevel::Info,
                    "Far house shell: {} triangles {} -> {}",
                    source.name, compact_mesh->indices.size() / 3U, candidate.indices.size() / 3U);
                if (!procedural) mark_far_facades(candidate, document->growable.use);
                return candidate;
            };
            auto& far_cache = (house_shell || far_massing) ? templates.far_house_shell :
                explicit_appearance ? templates.appearance_far : templates.far;
            if (explicit_appearance || house_shell || far_massing) {
                const auto found = far_cache.find(appearance_key);
                if (found != far_cache.end()) pinned_mesh = {found.entry, &found->second};
                else {
                    auto candidate = build_far();
                    if (!candidate.indices.empty()) {
                        templates.retain_appearance(far_cache, appearance_key, candidate);
                        pinned_mesh.reset();
                        owned_mesh = std::move(candidate);
                    } else {
                        candidate = *compact_mesh;
                        if (!is_procedural_building(*document) || far_massing)
                            for (auto& vertex : candidate.vertices) normalize_far_facade_cutoff(vertex);
                        templates.retain_appearance(far_cache, appearance_key, candidate);
                        pinned_mesh.reset();
                        owned_mesh = std::move(candidate);
                    }
                }
            } else {
                const auto found = templates.far.find(appearance_key);
                if (found != templates.far.end()) pinned_mesh = {found.entry, &found->second};
                else {
                    auto candidate = build_far();
                    if (!candidate.indices.empty()) {
                        templates.far.emplace(appearance_key, candidate);
                        pinned_mesh.reset();
                        owned_mesh = std::move(candidate);
                    } else {
                        candidate = *compact_mesh;
                        for (auto& vertex : candidate.vertices) normalize_far_facade_cutoff(vertex);
                        templates.far.emplace(appearance_key, candidate);
                        pinned_mesh.reset();
                        owned_mesh = std::move(candidate);
                    }
                }
            }
            // Far massing meshes carry the facade marker (or were normalised), so the
            // shader may rebuild their window grid.
            far_facade_tags = !is_procedural_building(*document) || far_massing;
        }
        const RoadRenderMesh& mesh = pinned_mesh ? *pinned_mesh : owned_mesh;
        // Built-in authored geometry can improve between executable versions
        // while an older save still carries the scale selected for the previous
        // footprint. Never let that stale scale push a widened building across
        // its legacy parcel boundary.
        const auto parcel_fit_scale = std::min(
            static_cast<float>(parcel->footprint.width) /
                std::max(0.01F, document->growable.footprint_width),
            static_cast<float>(parcel->footprint.depth) /
                std::max(0.01F, document->growable.footprint_depth));
        const auto effective_scale = std::max(0.05F,
            std::min(binding->scale, parcel_fit_scale));
        auto fitted_footprint = building::fitted_building_occupancy_footprint(parcel->footprint,
            document->growable.footprint_width,document->growable.footprint_depth,effective_scale,
            binding->offset_x,binding->offset_z);
        auto placed_parcel=*parcel;
        placed_parcel.footprint.center_x=fitted_footprint.center_x;
        placed_parcel.footprint.center_z=fitted_footprint.center_z;
        const auto grounding = fitted_grounding.sample(terrain, building.id, fitted_footprint);
        float authored_height = 3.0F;
        for (const auto& object : document->objects)
            authored_height = std::max(authored_height,
                object.position[1] + object.dimensions[1] * 0.5F);
        const auto maximum_foundation = std::max(0.8F,
            authored_height * effective_scale * 0.30F);
        if (!grounding.valid || grounding.footprint_slope > 0.30 ||
            grounding.foundation_depth > maximum_foundation) {
            ++metrics.skipped_steep_terrain;
            continue;
        }
        const auto ground = grounding.placement_height;
        // Keep metre-authored facade storeys proportional; the generic legacy
        // skyline multiplier alone ignored each selected model's real height.
        // Bounds/picking and data overlays use this exact same correction.
        const auto vertical_scale = growable_authored_vertical_scale(building.floor_count,
            authored_height,effective_scale,
            building_visual_variation(visual_seed,document->growable.use).height_factor,
            document->provenance.starts_with("Metroplex metropolitan architecture "),
            (document->provenance.ends_with("Japanese large facilities") || assets::piloti_house::owns_lot(*document) ||
                assets::photo_building_sites::owns_lot(*document)),
            is_procedural_building(*document));
        const auto vertex_budget = growable_combined_body_vertex_budget(
            building_count, detail_focus.enabled);
        const auto append_body=[&]() {
            if(layer!=GrowableMeshLayer::CompactBase || house_shell || far_massing || system.buildings().size()>2048U) {
                const auto first = generated.vertices.size();
                const auto first_index = generated.indices.size();
                const auto appended = append_transformed(generated,mesh,placed_parcel,effective_scale,ground,
                    visual_seed,document->growable.use,document->growable.density,
                    vertical_scale,nullptr,explicit_appearance,far_facade_tags);
                if (appended) {
                    mark_building_weathering(generated,first,building,condition_band);
                    mark_fire_damage_on_body(generated,first,first_index,damage_band,ground);
                }
                return appended;
            }
            auto revision=revision_offset;
            for(const auto word:binding->revision.id.words) revision=mix_revision(revision,word);
            revision=mix_revision(revision,binding->revision.revision);
            revision=mix_revision(revision,std::bit_cast<std::uint32_t>(binding->offset_x));
            revision=mix_revision(revision,std::bit_cast<std::uint32_t>(binding->offset_z));
            revision=mix_revision(revision,visual_seed);
            revision=mix_revision(revision,building_weathering_seed(building));
            revision=mix_revision(revision,static_cast<std::uint8_t>(system.tenant_appearance(building.id)));
            revision=mix_revision(revision,damage_band);
            revision=mix_revision(revision,condition_band);
            for (const auto character:appearance_key.id)
                revision=mix_revision(revision,static_cast<unsigned char>(character));
            revision=mix_revision(revision,static_cast<unsigned>(document->growable.use));
            for(const double value:{parcel->footprint.center_x,parcel->footprint.center_z,parcel->footprint.rotation,
                static_cast<double>(effective_scale),static_cast<double>(ground),static_cast<double>(vertical_scale)})
                revision=mix_revision(revision,std::bit_cast<std::uint64_t>(value));
            revision=mix_revision(revision,building.lifecycle==building::BuildingLifecycleState::UnderConstruction ?
                1U+construction_step(building,tick):0U);
            auto found=body_cache.entries.find(building.id);
            if(found==body_cache.entries.end() || found->second.revision!=revision) {
                RoadRenderMesh transformed;
                if(!append_transformed(transformed,mesh,placed_parcel,effective_scale,ground,
                    visual_seed,document->growable.use,document->growable.density,
                    vertical_scale,nullptr,explicit_appearance,far_facade_tags))return false;
                mark_building_weathering(transformed,0U,building,condition_band);
                mark_fire_damage_on_body(transformed,0U,0U,damage_band,ground);
                const auto bytes=transformed.vertices.size()*sizeof(RoadRenderVertex)+transformed.indices.size()*sizeof(std::uint32_t);
                if(bytes>cache_limit) {
                    const auto first = generated.vertices.size();
                    const auto first_index = generated.indices.size();
                    const auto appended = append_transformed(generated,mesh,placed_parcel,effective_scale,
                        ground,visual_seed,document->growable.use,document->growable.density,
                        vertical_scale,nullptr,explicit_appearance,far_facade_tags);
                    if (appended) {
                        mark_building_weathering(generated,first,building,condition_band);
                        mark_fire_damage_on_body(generated,first,first_index,damage_band,ground);
                    }
                    return appended;
                }
                if(found!=body_cache.entries.end()) body_cache.bytes-=found->second.mesh.vertices.size()*sizeof(RoadRenderVertex)+found->second.mesh.indices.size()*sizeof(std::uint32_t);
                if(body_cache.bytes+bytes>cache_limit) {body_cache.entries.clear();body_cache.bytes=0;}
                body_cache.entries[building.id]={revision,std::move(transformed)};
                body_cache.bytes+=bytes;found=body_cache.entries.find(building.id);
            }
            const auto& cached=found->second.mesh;
            if(generated.vertices.size()+cached.vertices.size()>maximum_vertices || generated.indices.size()+cached.indices.size()>maximum_indices)return false;
            const auto base=static_cast<std::uint32_t>(generated.vertices.size());
            generated.vertices.insert(generated.vertices.end(),cached.vertices.begin(),cached.vertices.end());
            for(const auto index:cached.indices)generated.indices.push_back(base+index);
            return true;
        };
        const auto tenant_body_first=generated.vertices.size();
        const auto diag_body_first = generated.indices.size();
        if (generated.vertices.size() + mesh.vertices.size() > vertex_budget || !append_body()) {
            ++metrics.skipped_limits;
            continue;
        }
        const auto diag_body_end = generated.indices.size();
        {
            const auto body = (diag_body_end - diag_body_first) / 3U;
            if (far_massing) { diag_massing += body; ++diag_massing_count; }
            else if (is_procedural_building(*document)) { diag_procedural += body; ++diag_procedural_count; }
            else { diag_authored += body; ++diag_authored_count; }
        }
        if (building.lifecycle != building::BuildingLifecycleState::UnderConstruction &&
            condition_band < 2U && damage_band == 0U &&
            layer != GrowableMeshLayer::NearDetails && layer != GrowableMeshLayer::MidDetails &&
            building.land_use == building::BuildingUse::Commercial &&
            assets::procgen::supports_building_signs(*document)) {
            RoadRenderMesh signs;
            if (append_building_signs(signs,*document,building.id,
                    maximum_vertices-generated.vertices.size(),maximum_indices-generated.indices.size()) &&
                !signs.vertices.empty()) {
                if (append_transformed(generated,signs,placed_parcel,effective_scale,ground,
                        visual_seed,document->growable.use,document->growable.density,vertical_scale,
                        nullptr,true)) ++metrics.night_sign_props;
            }
        }
        const auto tenant_appearance=system.tenant_appearance(building.id);
        if (output_body_spans != nullptr)
            body_spans.push_back({building.id, tenant_body_first, generated.vertices.size() - tenant_body_first});
        if (automatic_signs) {
            const bool tenant_panel_found=apply_tenant_signage(generated,tenant_body_first,tenant_appearance,building.id);
            if(!shrine::owns(*document) && !tenant_panel_found &&
                (layer!=GrowableMeshLayer::NearDetails && layer!=GrowableMeshLayer::MidDetails) &&
                generated.vertices.size()+4<=maximum_vertices && generated.indices.size()+6<=maximum_indices &&
                building.lifecycle!=building::BuildingLifecycleState::UnderConstruction) {
                append_tenant_identity_plaque(generated,placed_parcel.footprint,
                    static_cast<float>(document->growable.footprint_width)*effective_scale,
                    static_cast<float>(document->growable.footprint_depth)*effective_scale,
                    ground+std::min(3.F,std::max(1.5F,authored_height*effective_scale*vertical_scale*.35F)),
                    tenant_appearance,building.id);
            }
        }
        if ((layer != GrowableMeshLayer::NearDetails && layer != GrowableMeshLayer::MidDetails))
            permanent_ground_requests.push_back({&building, placed_parcel, document,
                effective_scale, ground, grounding.foundation_depth,tenant_appearance});
        if (layer != GrowableMeshLayer::CompactBase && !compact)
            dressing_requests.push_back({&building, placed_parcel, document,
            effective_scale, ground, grounding.foundation_depth,tenant_appearance});
        if (compact) ++metrics.compact_buildings;
        if (sign_exposure && building.lifecycle != building::BuildingLifecycleState::UnderConstruction &&
            condition_band < 2U && damage_band == 0U && layer != GrowableMeshLayer::MidDetails &&
            (building.land_use == building::BuildingUse::Commercial || building.land_use == building::BuildingUse::Office ||
             building.land_use == building::BuildingUse::Mixed)) {
            const auto use = building.land_use == building::BuildingUse::Office ? assets::GrowableBuildingUse::Office :
                assets::GrowableBuildingUse::Commercial;
            const auto sy=effective_scale*vertical_scale*building_visual_variation(visual_seed,document->growable.use).height_factor;
            sign_requests.push_back({assets::procgen::make_night_sign_layout(*document,use,
                document->growable.density,visual_seed,effective_scale,sy,
                sign_exposure->exposure(*parcel,*document,effective_scale,binding->offset_x,binding->offset_z)),placed_parcel,ground});
        }
        diag_building_extras += (generated.indices.size() - diag_body_end) / 3U;
        metrics.rendered_building_ids.push_back(building.id);
        ++metrics.authored_buildings;
    }
    const auto diag_sign_first = generated.indices.size();
    // Required city silhouettes precede optional roof/lot details. Previously
    // the first few districts consumed the budget with accessories and left
    // later districts completely empty despite valid authored bindings.
    metrics.body_vertices = generated.vertices.size();
    // Bodies have first claim on the finite mesh budget. Distant signs are
    // permanent in CompactBase/FarBase, tiny tenant panels only in NearDetails.
    for (const bool near_pass : {false,true})
      for (const auto& request : sign_requests) for (const auto& panel : request.layout.panels) {
        if (panel.near_only!=near_pass) continue;
        const bool detail=layer==GrowableMeshLayer::NearDetails;
        if (layer!=GrowableMeshLayer::Combined && detail!=panel.near_only) continue;
        if (layer==GrowableMeshLayer::Combined && panel.near_only && detail_focus.enabled &&
            std::hypot(request.parcel.footprint.center_x-detail_focus.x,
                request.parcel.footprint.center_z-detail_focus.z)>detail_focus.radius) continue;
        if (append_night_sign_panel(generated,panel,request.parcel.footprint.center_x,
            request.parcel.footprint.center_z,request.parcel.footprint.rotation,request.ground,
            maximum_vertices,maximum_indices)) ++metrics.night_sign_props;
    }
    const auto first_lot_vertex = generated.vertices.size();
    const auto diag_ground_first = generated.indices.size();
    for (const auto& request : permanent_ground_requests)
        append_lot_dressing(generated, request.parcel, *request.document,
            request.scale, request.ground, request.foundation, *request.building,
            &metrics.dressed_props, &metrics, LotDressingLayer::PermanentGround,request.tenant_appearance);
    const auto diag_dressing_first = generated.indices.size();
    for (const auto& request : dressing_requests)
        append_lot_dressing(generated, request.parcel, *request.document,
            request.scale, request.ground, request.foundation, *request.building,
            &metrics.dressed_props, &metrics, LotDressingLayer::OptionalDetails,request.tenant_appearance);
    if (far_massing_enabled()) core::log_format(core::LogLevel::Info,
        "Far massing breakdown: shell={} layer={} massing {}/{} procedural {}/{} authored {}/{} extras {} signs {} ground {} dressing {} total {}",
        experimental_far_house_shell, static_cast<unsigned>(layer), diag_massing, diag_massing_count, diag_procedural, diag_procedural_count,
        diag_authored, diag_authored_count, diag_building_extras, (diag_ground_first - diag_sign_first) / 3U,
        (diag_dressing_first - diag_ground_first) / 3U, (generated.indices.size() - diag_dressing_first) / 3U,
        generated.indices.size() / 3U);
    if(layer==GrowableMeshLayer::MidDetails)flatten_optional_props(generated);
    fill_building_surface_images(generated,surface_concrete,
        layer==GrowableMeshLayer::MidDetails ? 0U : first_lot_vertex);
    output = std::move(generated);
    if (output_metrics != nullptr) *output_metrics = metrics;
    if (output_body_spans != nullptr) *output_body_spans = std::move(body_spans);
    if (error != nullptr) error->clear();
    if (profile_mesh) std::fprintf(stderr, "building mesh layer=%u count=%zu total=%.3f selection=%.3f template=%.3f preview=%.3f hits=%zu misses=%zu\n", static_cast<unsigned>(layer), count, std::chrono::duration<double, std::milli>(ProfileClock::now()-profile_start).count(), selection_ms, template_ms, preview_ms, template_hits, template_misses);
    return true;
}

bool capture_growable_building_body_mesh(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,std::uint64_t tick,
    building::BuildingId building_id,RoadRenderMesh& output,std::string* error) {
    output={};
    if(building_id==0) {if(error)*error="invalid building id for debris capture";return false;}
    GrowableBuildingMeshMetrics metrics;
    if(!build_growable_building_mesh(system,catalog,asset_root,terrain,tick,output,&metrics,error,
        {},GrowableMeshLayer::Combined,nullptr,building_id,true))return false;
    if(metrics.body_vertices==0) {
        output={};if(error)*error="building body/binding unavailable before destruction";return false;
    }
    output.vertices.resize(static_cast<std::size_t>(metrics.body_vertices));
    output.structural_values.resize(output.vertices.size());
    const auto end=std::find_if(output.indices.begin(),output.indices.end(),
        [&](auto index){return index>=output.vertices.size();});
    output.indices.erase(end,output.indices.end());
    return true;
}

bool build_growable_building_data_overlay_mesh(
    const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    const terrain::TerrainHeightfield* terrain,
    std::uint64_t tick,
    std::span<const BuildingDataOverlayChunk> chunk_colors,
    std::optional<building::BuildingUse> use_override,
    RoadRenderMesh& output,
    std::string* error,
    const std::unordered_map<std::uint64_t, BuildingDataOverlayColor>* road_colors,
    const RoadRenderBounds* region) {
    AssetPreviewTextureScope texture_scope;
    auto& overlay_grounding=fitted_grounding_cache(terrain);
    RoadRenderMesh generated;
    // Region-limited info views must not reserve memory for the whole metropolis.
    const auto building_count = region ? std::min<std::size_t>(system.buildings().size(),1024U) : system.buildings().size();
    generated.vertices.reserve(std::min(maximum_vertices,
        building_count > maximum_vertices / 240U ? maximum_vertices :
            building_count * 240U));
    generated.indices.reserve(std::min(maximum_indices,
        building_count > maximum_indices / 720U ? maximum_indices :
            building_count * 720U));
    const auto templates_owner = mesh_template_cache(asset_root);
    auto& templates = *templates_owner;
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) continue;
        const auto* binding = system.asset_binding(building.id);
        const auto* parcel = system.find(building.parcel);
        if (parcel == nullptr ||
            parcel->chunk_index >= chunk_colors.size()) continue;
        if (region && (parcel->footprint.center_x < region->minimum_x || parcel->footprint.center_x > region->maximum_x ||
            parcel->footprint.center_z < region->minimum_y || parcel->footprint.center_z > region->maximum_y)) continue;
        const auto presentation = resolve_presentation_binding(catalog, building, *parcel, binding, generated_buildings_only());
        if (!presentation) continue;
        binding = &*presentation;
        const auto* document = catalog.resolve(binding->revision);
        if (document == nullptr) continue;
        const auto visual_seed=building.variation_seed==0U ?
            building.id : building.variation_seed;
        const auto* appearance=building.lifecycle==building::BuildingLifecycleState::UnderConstruction ?
            nullptr : assets::select_asset_appearance(*document,visual_seed);

        RoadRenderMesh body;
        if (building.lifecycle == building::BuildingLifecycleState::UnderConstruction) {
            const ConstructionMeshKey key{binding->revision,
                construction_step(building, tick)};
            const auto found = templates.construction.find(key);
            if (found == templates.construction.end()) {
                const auto proxy = construction_proxy(*document, key.step);
                if (!build_asset_preview_mesh(asset_root, proxy, body, error)) return false;
                templates.construction.emplace(key, body);
            } else body = found->second;
        } else if (appearance!=nullptr) {
            const AppearanceMeshKey key{binding->revision,appearance->id,display_condition_band(building)};
            const auto found=templates.appearance_compact.find(key);
            if (found==templates.appearance_compact.end()) {
                const auto resolved=assets::resolve_asset_appearance(*document,visual_seed);
                AssetPreviewLimits limits; limits.compact_facade_panels=true; limits.condition_band=key.band;
                if (!build_asset_preview_mesh(asset_root,resolved.document,body,error,
                    limits)) return false;
                templates.retain_appearance(templates.appearance_compact,key,body);
            } else body=found->second;
        } else {
            // Info views need building silhouettes, not individual window
            // mullions, facade seams and accessories duplicated in the overlay.
            const AppearanceMeshKey key{binding->revision,{},display_condition_band(building)};
            const auto found = templates.compact.find(key);
            if (found == templates.compact.end()) {
                AssetPreviewLimits limits;
                limits.compact_facade_panels = true; limits.condition_band=key.band;
                if (!build_asset_preview_mesh(asset_root, *document, body, error, limits)) return false;
                templates.compact.emplace(key, body);
            } else body = found->second;
        }

        const auto parcel_fit_scale = std::min(
            static_cast<float>(parcel->footprint.width) /
                std::max(0.01F, document->growable.footprint_width),
            static_cast<float>(parcel->footprint.depth) /
                std::max(0.01F, document->growable.footprint_depth));
        const auto effective_scale = std::max(0.05F,
            std::min(binding->scale, parcel_fit_scale));
        auto fitted_footprint = building::fitted_building_occupancy_footprint(parcel->footprint,
            document->growable.footprint_width,document->growable.footprint_depth,effective_scale,
            binding->offset_x,binding->offset_z);
        auto placed_parcel=*parcel;
        placed_parcel.footprint.center_x=fitted_footprint.center_x;
        placed_parcel.footprint.center_z=fitted_footprint.center_z;
        const auto grounding = overlay_grounding.sample(terrain, building.id, fitted_footprint);
        float authored_height = 3.0F;
        for (const auto& object : document->objects)
            authored_height = std::max(authored_height,
                object.position[1] + object.dimensions[1] * 0.5F);
        const auto maximum_foundation = std::max(0.8F,
            authored_height * effective_scale * 0.30F);
        if (!grounding.valid || grounding.footprint_slope > 0.30 ||
            grounding.foundation_depth > maximum_foundation) continue;

        const auto vertical_scale = growable_authored_vertical_scale(building.floor_count,
            authored_height,effective_scale,
            building_visual_variation(visual_seed,document->growable.use).height_factor,
            document->provenance.starts_with("Metroplex metropolitan architecture "),
            (document->provenance.ends_with("Japanese large facilities") || assets::piloti_house::owns_lot(*document) ||
                assets::photo_building_sites::owns_lot(*document)),
            is_procedural_building(*document));
        const auto use = use_override.value_or(parcel->land_use);
        const auto use_index = std::min<std::size_t>(
            static_cast<std::size_t>(use), building::BuildingUseCount - 1U);
        auto color = chunk_colors[parcel->chunk_index][use_index];
        if (road_colors) {
            const auto found = road_colors->find(parcel->road_id);
            color = found != road_colors->end() ? found->second : BuildingDataOverlayColor{.87F,.12F,.16F,1.F};
        }
        if (!append_transformed(generated, body, placed_parcel, effective_scale,
                grounding.placement_height, visual_seed, document->growable.use,
                document->growable.density,
                vertical_scale, &color)) break;
    }
    output = std::move(generated);
    if (error != nullptr) error->clear();
    return true;
}

namespace {

bool build_growable_building_gallery_range_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t first_asset,
    std::size_t maximum_buildings, std::size_t requested_columns,
    bool align_to_capture_camera, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error,
    bool repeated_street = false, bool operating_industrial = false,
    std::span<const std::size_t> mixed_indices = {},
    std::string_view appearance_id = {}, std::uint64_t reference_revision = 0U) {
    AssetPreviewTextureScope texture_scope;
    double spacing_x = 18.0;
    double spacing_z = 18.0;
    const auto assets = catalog.assets();
    if (assets.empty() || maximum_buildings == 0U ||
        (mixed_indices.empty() && first_asset >= assets.size()) ||
        std::any_of(mixed_indices.begin(),mixed_indices.end(),
            [&](const auto index) { return index>=assets.size(); })) {
        if (error != nullptr) *error = "growable building gallery range is empty";
        return false;
    }
    if (repeated_street) {
        spacing_x=assets[first_asset].document.growable.footprint_width+1.2;
        spacing_z=assets[first_asset].document.growable.footprint_depth+7.0;
    }
    const auto building_count = !mixed_indices.empty() ? mixed_indices.size() :
        repeated_street ? maximum_buildings :
        std::min(maximum_buildings, assets.size() - first_asset);
    const auto columns = std::min(std::max<std::size_t>(1U, requested_columns), building_count);
    const auto rows = (building_count + columns - 1U) / columns;

    RoadRenderMesh generated;
    generated.vertices.reserve(std::min(maximum_vertices, building_count * 128U));
    generated.indices.reserve(std::min(maximum_indices, building_count * 192U));
    GrowableBuildingGalleryLayout layout{};
    layout.building_count = building_count;
    auto minimum_x = std::numeric_limits<double>::max();
    auto minimum_z = std::numeric_limits<double>::max();
    auto maximum_x = std::numeric_limits<double>::lowest();
    auto maximum_z = std::numeric_limits<double>::lowest();

    const auto templates_owner = mesh_template_cache(asset_root);
    auto& templates = *templates_owner;
    for (std::size_t local_index = 0U; local_index < building_count; ++local_index) {
        const auto asset_index = !mixed_indices.empty() ? mixed_indices[local_index] :
            first_asset + (repeated_street ? 0U : local_index);
        const auto& current_asset = assets[asset_index];
        assets::PublishedBuildingAsset historical_asset;
        if(reference_revision!=0U) {
            const assets::AssetRevision revision{current_asset.revision.id,reference_revision};
            const auto* document=catalog.resolve(revision);
            if(maximum_buildings!=1U || document==nullptr) {
                if(error!=nullptr)*error="single historical gallery revision could not be resolved";
                return false;
            }
            historical_asset={revision,*document};
        }
        const auto& asset=reference_revision!=0U?historical_asset:current_asset;
        assets::AssetDocument materialized;
        const assets::AssetDocument* display_document=&asset.document;
        if (!appearance_id.empty()) {
            const auto found=std::find_if(asset.document.appearances.begin(),
                asset.document.appearances.end(),[&](const auto& variant) {
                    return variant.id==appearance_id;
                });
            if (found==asset.document.appearances.end()) {
                if (error!=nullptr) *error="unknown growable appearance ID";
                return false;
            }
            materialized=asset.document;
            for (const auto& override:found->overrides) {
                if (override.slot>=materialized.materials.size()) {
                    if (error!=nullptr) *error="growable appearance has invalid material slot";
                    return false;
                }
                materialized.materials[override.slot]=override.material;
            }
            materialized.appearances.clear();
            display_document=&materialized;
        }
        RoadRenderMesh mesh;
        const auto gallery_band=display_condition_band(building::BuildingEntity{});
        AssetPreviewLimits gallery_limits; gallery_limits.condition_band=gallery_band;
        if (!appearance_id.empty()) {
            const AppearanceMeshKey key{asset.revision,std::string(appearance_id),gallery_band};
            const auto found=templates.appearance_authored.find(key);
            if (found==templates.appearance_authored.end()) {
                if (!build_asset_preview_mesh(asset_root,*display_document,mesh,error,gallery_limits)) return false;
                templates.retain_appearance(templates.appearance_authored,key,mesh);
            } else mesh=found->second;
        } else {
            const auto found=templates.authored.find(AppearanceMeshKey{asset.revision,{},gallery_band});
            if (found==templates.authored.end()) {
                if (!build_asset_preview_mesh(asset_root,asset.document,mesh,error,gallery_limits)) return false;
                templates.authored.emplace(AppearanceMeshKey{asset.revision,{},gallery_band},mesh);
            } else mesh=found->second;
        }

        const auto column = local_index % columns;
        const auto row = local_index / columns;
        const auto local_x =
            (static_cast<double>(column) - static_cast<double>(columns - 1U) * 0.5) * spacing_x;
        const auto local_z =
            (static_cast<double>(row) - static_cast<double>(rows - 1U) * 0.5) * spacing_z;
        building::ParcelRecord parcel{};
        if (align_to_capture_camera) {
            constexpr double inverse_root_two = 0.70710678118654752440;
            parcel.footprint.center_x = (local_x + local_z) * inverse_root_two;
            parcel.footprint.center_z = (-local_x + local_z) * inverse_root_two;
        } else {
            parcel.footprint.center_x = local_x;
            parcel.footprint.center_z = local_z;
        }
        parcel.footprint.width = asset.document.growable.footprint_width;
        parcel.footprint.depth = asset.document.growable.footprint_depth;
        // The fixed capture camera looks toward +X/+Z, so its eye is on the
        // -X/-Z side of the gallery.  Built assets define local +Z as their
        // road frontage; turn detail-page buildings around to expose that
        // authored front together with one side in the 45-degree review shot.
        parcel.footprint.rotation = align_to_capture_camera ? std::numbers::pi : 0.0;
        if (repeated_street) parcel.footprint.rotation = row==0 ? 0.0 : std::numbers::pi;
        const auto gallery_seed = static_cast<std::uint64_t>((repeated_street ? local_index : asset_index) + 1U) *
            0x9E3779B97F4A7C15ULL;
        const auto photo_index=asset.revision.revision>=1 ?
            assets::photo_building_sites::index(*display_document) : -1;
        const auto gallery_vertical=photo_index>=0 ? growable_authored_vertical_scale(2,1.F,1.F,
            building_visual_variation(gallery_seed,asset.document.growable.use).height_factor,false,true) : 1.F;
        const auto gallery_first=generated.vertices.size();
        if (!append_transformed(generated, mesh, parcel, 1.0F, 0.0F,
                gallery_seed, asset.document.growable.use,
                asset.document.growable.density,gallery_vertical,nullptr,
                !appearance_id.empty() || photo_index>=0)) {
            if (error != nullptr) *error = "growable building gallery exceeded mesh limits";
            return false;
        }
        building::BuildingEntity gallery_building{};
        gallery_building.id = static_cast<std::uint64_t>(asset_index + 1U);
        // Body and lot dressing must share the same variation seed. Different
        // height bands made roof equipment hover above the capture specimen
        // even though normal simulation already used a consistent seed.
        gallery_building.variation_seed = gallery_seed;
        mark_building_weathering(generated,gallery_first,gallery_building,gallery_band);
        if (gallery_band<2U && assets::procgen::supports_building_signs(*display_document)) {
            RoadRenderMesh signs;
            if (!append_building_signs(signs,*display_document,gallery_seed,
                    maximum_vertices-generated.vertices.size(),maximum_indices-generated.indices.size()) ||
                !append_transformed(generated,signs,parcel,1.F,0.F,gallery_seed,
                    display_document->growable.use,display_document->growable.density,gallery_vertical,
                    nullptr,true)) {
                if (error != nullptr) *error = "growable building gallery sign mesh exceeded limits";
                return false;
            }
        }
        if (assets::procgen::automatic_building_signage_enabled() && gallery_band<2U) {
            const auto signs=assets::procgen::make_night_sign_layout(*display_document,
                display_document->growable.use,display_document->growable.density,gallery_seed,1.F,
                gallery_vertical*building_visual_variation(gallery_seed,display_document->growable.use).height_factor,
                {}); // No neighbouring-parcel snapshot in the gallery: front only.
            for(const auto& p:signs.panels) (void)append_night_sign_panel(generated,p,
                parcel.footprint.center_x,parcel.footprint.center_z,parcel.footprint.rotation,0.F,
                maximum_vertices,maximum_indices);
        }
        gallery_building.lifecycle = building::BuildingLifecycleState::Active;
        if(operating_industrial && asset.document.growable.use==assets::GrowableBuildingUse::Industrial) {
            gallery_building.industrial_capacity=100;
            gallery_building.industrial_occupancy=80;
        }
        append_lot_dressing(generated, parcel, *display_document, 1.0F, 0.0F,
            0.18F, gallery_building);
        if (is_procedural_building(*display_document)) {
            ParcelLifeDressingContext yard{};
            yard.authored_complete_site = true;
            yard.building_occupancy = parcel.footprint;
            collect_yard_plants(yard, *display_document, 1.F, 0.F, 0.F);
            if (!yard.yard_plants.empty()) {
                ParcelLifeDressingBudget yard_budget{};
                yard_budget.family_filter = ParcelLifePropFamily::Tree;
                (void)append_parcel_life_dressing(generated, parcel, gallery_building, gallery_seed, yard_budget, 0.F, yard);
                yard_budget.family_filter = ParcelLifePropFamily::Shrub;
                (void)append_parcel_life_dressing(generated, parcel, gallery_building, gallery_seed, yard_budget, 0.F, yard);
                for (const auto vehicle : {ParcelLifePropFamily::ParkedKei, ParcelLifePropFamily::ParkedSedan}) {
                    yard_budget.family_filter = vehicle;
                    (void)append_parcel_life_dressing(generated, parcel, gallery_building, gallery_seed, yard_budget, 0.F, yard);
                }
            }
        }
        if(photo_index>=0) {
            ParcelLifeDressingContext context;
            context.photo_detached_index=photo_index;context.photo_detached_house_height=0.F;
            context.building_occupancy=parcel.footprint;
            photo_detached_lot::append(generated,parcel,context,0,gallery_seed);
        }
        const auto half_width = static_cast<double>(parcel.footprint.width) * 0.5;
        const auto half_depth = static_cast<double>(parcel.footprint.depth) * 0.5;
        minimum_x = std::min(minimum_x, parcel.footprint.center_x - half_width);
        maximum_x = std::max(maximum_x, parcel.footprint.center_x + half_width);
        minimum_z = std::min(minimum_z, parcel.footprint.center_z - half_depth);
        maximum_z = std::max(maximum_z, parcel.footprint.center_z + half_depth);
        for (const auto& object : display_document->objects) {
            layout.maximum_height = std::max(layout.maximum_height,
                static_cast<double>(object.position[1] + object.dimensions[1] * 0.5F));
        }
    }
    layout.center_x = (minimum_x + maximum_x) * 0.5;
    layout.center_z = (minimum_z + maximum_z) * 0.5;
    layout.width = maximum_x - minimum_x;
    layout.depth = maximum_z - minimum_z;
    if(!generated.structural_values.empty())generated.structural_values.resize(generated.vertices.size(),0);
    fill_building_surface_images(generated);
    output = std::move(generated);
    if (output_layout != nullptr) *output_layout = layout;
    if (error != nullptr) error->clear();
    return true;
}

} // namespace

bool build_growable_building_gallery_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error) {
    return build_growable_building_gallery_range_mesh(catalog, asset_root, 0U,
        catalog.size(), 6U, false, output, output_layout, error);
}

bool build_growable_building_gallery_page_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t first_asset,
    std::size_t maximum_buildings, RoadRenderMesh& output,
    GrowableBuildingGalleryLayout* output_layout, std::string* error,
    bool operating_industrial, std::string_view appearance_id, std::uint64_t reference_revision) {
    return build_growable_building_gallery_range_mesh(catalog, asset_root,
        first_asset, maximum_buildings, 6U, true, output, output_layout, error,
        false,operating_industrial,{},appearance_id,reference_revision);
}

bool build_growable_building_street_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root, std::size_t asset_index,
    RoadRenderMesh& output, std::string* error) {
    return build_growable_building_gallery_range_mesh(catalog,asset_root,
        asset_index,12U,6U,false,output,nullptr,error,true);
}

bool build_growable_building_mixed_street_mesh(
    const assets::GrowableBuildingCatalog& catalog,
    const std::filesystem::path& asset_root,
    std::span<const std::size_t> asset_indices,
    RoadRenderMesh& output, std::string* error) {
    if (asset_indices.empty()) {
        output={};
        if (error != nullptr) *error="mixed growable street requires at least one asset";
        return false;
    }
    return build_growable_building_gallery_range_mesh(catalog,asset_root,
        0U,asset_indices.size(),asset_indices.size(),false,output,nullptr,error,
        false,false,asset_indices);
}

} // namespace metroplex::graphics
