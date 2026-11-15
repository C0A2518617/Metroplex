#pragma once
// Procedural building generator: shared contract.
//
// Pipeline:  spec JSON (AI-authored, assets_source/buildings/specs/*.json)
//            -> BuildingSpec (parse + validate, procgen/spec_json.*)
//            -> generate_building() (procgen/generate.*) calls the kits below
//            -> AssetDocument (same format as the hand-authored builders)
//            -> existing catalog / mesh / LOD / render path.
//
// Ownership (parallel work; do not edit another owner's files):
//   A  spec_json.*, generate.*, facade.*, procgen_document.*, catalog hook in
//      growable_buildings.cpp, CMake embedding of specs, spec README.
//   B  storefront.*, signs.*, scripts/generate_procgen_signs.py, sign textures.
//   C  roof.*, attachments.*.
//   D  condition/weathering plumbing (growable_building_mesh.cpp,
//      asset_preview.cpp) and shaders (basic.hlsl building path, new .hlsli).
//   E  crevice grass + road weathering (near_grass*, road shader include).
// This header is owned by the integrator. If a kit needs a contract change,
// stop and report it instead of editing this file.
//
// Units: metres. Local frame: +X right along the street frontage, +Y up,
// +Z towards the street (the front facade is the +Z face, at z = depth/2).
// The lot footprint is centred on the origin: x in [-w/2, w/2], z in [-d/2, d/2].

#include "engine/assets/asset_builder.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::assets::procgen {

// ---------------------------------------------------------------------------
// Condition bands (SC4-style decay). Presentation only.
//   0 Normal     lifecycle Active and condition >= 0.55
//   1 Worn       Declining, or condition < 0.55
//   2 Abandoned  lifecycle Abandoned
//   3 Ruined     Abandoned and condition < 0.08 (the existing full-collapse
//                path at condition <= 0 still wins)
// Kits express condition variants with object-name tags, which the mesh path
// (owner D) filters per building:
//   "[cond>=N]"  object exists only when band >= N  (e.g. boards, broken glass)
//   "[cond<N]"   object exists only when band <  N  (e.g. intact glass, signs)
// Untagged objects always exist. Tags may be combined with existing tags such
// as "[retail:closed]". Continuous weathering (grime, moss, cracks, streaks)
// is shader work (D) driven by band + a per-building age seed; kits do not
// model it as geometry, except moss/ivy clumps and crevice grass meshes.
enum class ConditionBand : std::uint8_t { Normal = 0, Worn = 1, Abandoned = 2, Ruined = 3 };
inline constexpr std::string_view kCondAtLeast[4] = {"[cond>=0]", "[cond>=1]", "[cond>=2]", "[cond>=3]"};
inline constexpr std::string_view kCondBelow[4] = {"[cond<0]", "[cond<1]", "[cond<2]", "[cond<3]"};

// ---------------------------------------------------------------------------
// LOD ownership tags (object-name prefixes, filtered by the mesh path):
//   "[lod:body]"    permanent shell, always in CompactBase (default if untagged)
//   "[lod:near]"    small detail, NearDetails only (< ~120 m)
//   "[lod:mid]"     medium detail, Near + Mid
// Keep every building readable with [lod:body] alone.
inline constexpr std::string_view kLodBody = "[lod:body]";
inline constexpr std::string_view kLodNear = "[lod:near]";
inline constexpr std::string_view kLodMid = "[lod:mid]";

// ---------------------------------------------------------------------------
// Material semantics. Every material slot created by the generator has a name
// beginning with one of these tags; D maps them to weathering behaviour and
// interior mapping. Never rely on the remainder of the name.
enum class Semantic : std::uint8_t {
    WallPlaster,    // mortar / sprayed plaster / stucco
    WallSiding,     // fibre-cement, metal siding, board
    WallTile,       // ceramic tile, brick
    WallConcrete,   // exposed concrete, precast
    WallWood,       // timber cladding, shitami-ita
    Trim,           // frames, sills, fascia, railings
    WindowGlass,    // glazing that receives interior mapping (one pane = one Plane, UV 0..1)
    ShopGlass,      // storefront glazing (interior mapping with shop room type)
    Door,
    RoofTile,       // kawara
    RoofMetal,      // folded metal, corrugated
    RoofSlate,      // colonial / slate
    RoofFlat,       // waterproof membrane, concrete
    Metal,          // equipment, pipes, ducts
    Sign,           // sign faces (B)
    Fabric,         // noren, awnings
    Emissive,       // lamps, lit sign boxes
    Ground,         // apron, paving, foundation
    Vegetation,     // moss/ivy/crevice grass clumps
    Boards,         // plywood boarding for abandoned buildings
    Count
};
inline constexpr std::string_view kSemanticTag[static_cast<int>(Semantic::Count)] = {
    "[pg:wall-plaster]", "[pg:wall-siding]", "[pg:wall-tile]", "[pg:wall-concrete]",
    "[pg:wall-wood]", "[pg:trim]", "[pg:window-glass]", "[pg:shop-glass]", "[pg:door]",
    "[pg:roof-tile]", "[pg:roof-metal]", "[pg:roof-slate]", "[pg:roof-flat]", "[pg:metal]",
    "[pg:sign]", "[pg:fabric]", "[pg:emissive]", "[pg:ground]", "[pg:vegetation]", "[pg:boards]"};

// Reserved texture manifest id ranges for new textures (assets_source/textures/buildings).
inline constexpr std::uint32_t kSignTextureIdFirst = 1100, kSignTextureIdLast = 1199;       // B
inline constexpr std::uint32_t kWeatherTextureIdFirst = 1200, kWeatherTextureIdLast = 1249; // D
inline constexpr std::uint32_t kGroundTextureIdFirst = 1250, kGroundTextureIdLast = 1299;   // E

// ---------------------------------------------------------------------------
// Spec. Mirrors the JSON 1:1 (see assets_source/buildings/specs/README.md).

enum class Use : std::uint8_t { Residential, Commercial, Office, Industrial };
enum class Density : std::uint8_t { Low, Medium, High };

enum class WallFinish : std::uint8_t { Mortar, SprayedPlaster, FibreSiding, MetalSiding, Board,
    CeramicTile, Brick, ExposedConcrete, Precast, Curtain /* office curtain wall */, StandingSeam, Cedar };

enum class WindowKind : std::uint8_t {
    Sliding,        // 引き違い (aluminium two-leaf)
    SlidingGrille,  // 引き違い + 面格子
    Fixed,          // FIX
    Ribbon,         // 連窓 (office / factory)
    Tall,           // 掃き出し (to balcony)
    Small,          // 小窓 (bath/toilet), frosted
    Louvre          // ジャロジー / 工場ガラリ
};

enum class BalconyKind : std::uint8_t { None, Railing, SolidParapet, PerforatedPanel, Continuous /* 片廊下 */ };
enum class GuardMaterial : std::uint8_t { Default, Glass, Perforated, Lattice, Solid };
enum class CrownKind : std::uint8_t { Default, Parapet, Louvres, Penthouse };
enum class SiteKind : std::uint8_t { Default, Landscaped, DanchiCourt };
inline constexpr float raised_lobby_opening_width = 7.8F;
enum class RoofKind : std::uint8_t { Gable, Hip, Shed, Flat, FlatParapet, Sawtooth, Mansard, Butterfly, RearShed };
enum class RoofMaterial : std::uint8_t { Kawara, Slate, FoldedMetal, Corrugated, Membrane, MetalDark };

enum class GroundFloorKind : std::uint8_t {
    Residential,    // entrance + windows, maybe parking bay
    Shop,           // storefront (B)
    ShopHouse,      // 店舗併用住宅: shop front + residential above
    Lobby,          // office / mansion entrance hall
    Pilotis,        // open parking under building
    Loading,        // industrial shutters / loading dock
    OpenGallery,   // residential wall with an external column-supported gallery
};

enum class SignKind : std::uint8_t {
    None,
    Fascia,         // 正面の横長看板 (帯看板)
    Projecting,     // 袖看板 (縦)
    Rooftop,        // 屋上看板
    Noren,          // 暖簾
    Awning,         // テント (with text)
    Standing,       // A型 / 置き看板
    Enamel,         // ホーロー看板 (small, on wall)
    WallLettering,  // 切り文字 (office/factory name)
    LitBox          // 内照式ボックス
};

struct SignSpec {
    SignKind kind = SignKind::None;
    std::string text;          // must exist in the sign atlas (B); otherwise generic fallback
    std::string style;         // B-defined style id, e.g. "ink-white", "red-gothic", "navy-mincho"
    std::optional<std::uint8_t> roof_mass; // omitted retains the street-facing mass
};

struct StorefrontSpec {
    std::string type;          // B-defined: "glass-sash", "shutter", "open-stall", "cafe", "izakaya", ...
    std::uint8_t bays = 1;     // number of storefront bays across the frontage
    std::vector<SignSpec> signs;
};

struct StoreySpec {             // one entry applies to `count` storeys
    std::uint8_t count = 1;
    float height = 2.9F;
    WallFinish finish = WallFinish::Mortar;
    std::string color;          // palette id (A) or "#rrggbb"
    WindowKind window = WindowKind::Sliding;
    float window_width = 1.6F, window_height = 1.1F, sill = 0.9F;
    bool window_frame = false, window_surround = false, window_grille = false, window_shutter = false, window_header = false;
    bool window_sill_wall = false, siding_seams = false;
    float sill_wall_width_extra = .12F, sill_wall_depth = .15F;
    std::string sill_wall_color;
    float frame_width = .05F, frame_depth = .11F, surround_width = .08F;
    float grille_spacing = .25F, grille_width = .04F, shutter_open = 1.F, header_depth = .2F;
    std::string frame_color, surround_color, grille_color, grille_kind = "bars", shutter_color, shutter_kind = "storm", header_color;
    BalconyKind balcony = BalconyKind::None;
    float balcony_depth = 0.9F;
    bool cornice = false;        // horizontal band above these storeys
    bool pilasters = false, emphasized_mullions = false, side_tall_windows = false;
    bool gallery_solid = false, highside_ribbon = false, gallery_front = false;
    bool balcony_boxes = false, box_slab = true, window_sill_rail = false;
    bool balcony_rear = false, opposite_balcony = false;
    float box_pitch = 2.4F, box_width = 0.F, box_depth = 1.F, box_ac_probability = 0.F, box_laundry_probability = 0.F;
    std::string box_divider_color, gallery_pillar_color, gallery_guard_color, divider_color, rail_frame_color;
    float divider_pitch = 0.F, standing_seam_width = 0.F;
    std::string balcony_side_kind = "none", balcony_side_color, box_rail_kind;
    float balcony_side_height = 1.1F, divider_height = 1.5F;
    float gallery_pillar_spacing = 0.F, gallery_pillar_width = .1F;
    GuardMaterial guard_material = GuardMaterial::Default;
    std::string spandrel_color;
    bool tower_facade = false, tower_balcony = false;
    bool tower_balcony_long_faces = false;
    std::string slab_color, guard_color;
    float fin_spacing = 0.F;
    std::uint8_t spandrel_every = 1;
    std::string tenant_window_text, tenant_projecting_text, tenant_style;
};

struct LoadingEntranceSpec {
    std::uint8_t side = 0;      // front, back, left, right = 0..3
    float position = 0;        // local coordinate relative to mass centre along the face
    std::uint8_t count = 1;
    float width = 2.5F;
    std::optional<float> height; // clear opening from the threshold to the lintel
    bool personnel = false;
};

struct TowerTexture { std::string id, tint; float scale_m = 2.F; };
struct TowerTextures { TowerTexture wall, slab, spandrel, balcony_floor, balcony_ceiling, louver, interior, podium; };
struct FrontRecess { float width = 0.F, depth = 0.F; };
struct ApartmentEntry {
    float x = 0.F;              // offset from the centre of the mass
    float width = 1.1F;
    bool rear = false;
};
struct MassSpec {               // one box volume; multiple masses allowed (setbacks, wings)
    TowerTextures tower_textures;
    float width = 8, depth = 10;  // metres; must fit the lot
    float x = 0, z = 0;           // centre offset inside the lot
    float base = 0;               // start height (setback masses sit on lower ones)
    std::vector<StoreySpec> storeys;
    RoofKind roof = RoofKind::Gable;
    RoofMaterial roof_material = RoofMaterial::Kawara;
    float roof_pitch_deg = 25, eave = 0.45F;
    std::optional<float> eave_gable;
    std::string roof_ridge, roof_edge_color, wall_sign_side, wall_sign_color;
    float roof_edge_depth = 0.F, wall_sign_width = 1.2F, wall_sign_height = 8.F;
    float span = 0;               // window bay width; 0 = generator picks (~3.0 m)
    std::optional<WallFinish> podium_finish;
    std::string podium_color;
    std::uint8_t podium_storeys = 0;
    CrownKind crown = CrownKind::Default;
    float corner_cut = 0;
    std::optional<FrontRecess> front_recess;
    std::optional<int> service_side;
    bool corner_windows = false, roof_follow_footprint = false;
    bool terrace_rail = false, terrace_planters = false;
    bool soffit = false;
    std::optional<std::vector<ApartmentEntry>> apartment_entries;
    std::uint8_t windowless_sides = 0;
    std::uint8_t gallery_stairs = 0; // bit 0 left, bit 1 right, when facing the front
    std::vector<LoadingEntranceSpec> loading_entrances;
    std::uint8_t gallery_units = 0; // 0 retains legacy automatic layout
};

struct OuterStairSpec {
    int side = 2;
    float width = 1.F, rail_height = 1.F;
    unsigned floors = 2;
};

struct AttachmentSpec {         // C; counts are "up to", placement is generator-chosen
    std::uint8_t ac_units = 0, water_heaters = 0, meters = 1, downpipes = 2;
    bool laundry_poles = false, rooftop_tank = false, rooftop_cooling = false,
         ducts = false, ladder = false, antenna = false, satellite_dish = false,
         planters = false, bicycle = false, vending_machine = false;
    std::uint8_t loading_shutters = 0, garden_trees = 0;
    bool truck_yard = false, external_stair = false, tank = false, silo = false,
         cooling_tower = false, pipe_rack = false, garden_shed = false,
         bicycle_shelter = false, entrance_canopy = false, entrance_arch = false, porch_column = false, house_details = false;
    bool auto_ac_units = false, auto_water_heaters = false, auto_meters = false;
    std::optional<OuterStairSpec> outer_stair;
    unsigned water_tanks = 0;
    bool perforated_screen = false, roof_sign_box = false;
    std::string roof_fence_kind;
    float roof_fence_height = 1.2F;
};

enum class SiteBoundary : std::uint8_t { Auto, None, CbDecorative, SlatAluminium, Hedge, WeldedMesh };
enum class SiteLife : std::uint8_t { None, Light, Normal, Rich };
enum class SiteGate : std::uint8_t { Auto, Left, Centre, Right };

constexpr std::size_t kStandardObjectLimit = 512U;
constexpr std::size_t kTowerObjectLimit = 768U;

struct TowerPalette {
    std::string id, name;
    std::string main, accent, podium, glass, roof;
    float weight = 1.F;
    float glass_reflectivity = .27F;
};

struct PlantingBed {
    float x = 0.F, z = 0.F, width = 1.F, depth = 1.F;
};

struct BuildingSpec {
    bool tower_budget = false; // opt-in, high density level 3 towers only
    bool office_curtain_wall = false;
    std::string id;              // stable slug, e.g. "res-low-mokuzo-01"
    std::uint32_t revision = 1;  // bump when the generated result changes for saves
    std::string name;
    Use use = Use::Residential;
    Density density = Density::Low;
    std::uint8_t level = 1;       // 1..3 wealth level as in GrowableBuildingMetadata
    float lot_width = 10, lot_depth = 15, frontage = 10;
    std::uint64_t seed = 1;      // all small random choices derive from this
    std::vector<MassSpec> masses;
    GroundFloorKind ground = GroundFloorKind::Residential;
    StorefrontSpec storefront;   // used for Shop/ShopHouse/Lobby/Loading
    AttachmentSpec attachments;
    std::uint8_t variants = 3;   // palette/appearance variants emitted
    std::vector<TowerPalette> tower_palettes; // first entry is the editable base appearance
    SiteKind site = SiteKind::Default;
    std::string court_paving = "brick-red";
    float court_grass_ratio = .25F;
    unsigned court_bicycles = 10;
    bool court_shelter = true, court_slide = true;
    // Optional site-object overrides; absent values retain automatic selection.
    SiteBoundary site_boundary = SiteBoundary::Auto;
    std::optional<float> site_wall_height; // absent: seed-selected block courses
    SiteGate site_gate = SiteGate::Auto;
    SiteLife site_life = SiteLife::Normal;
    std::string site_yard; // empty preserves legacy house grounds
    std::optional<bool> site_carport;
    bool street_wall = false;
    bool raised_forecourt = false;
    bool park_forecourt = false;
    bool forecourt_benches = false;
    bool entrance_planting_left = false;
    std::vector<PlantingBed> planting_beds;
    // Resolved shape variants after the first; each has variant_index set.
    std::uint16_t variants_count = 1, variant_index = 0;
    std::vector<BuildingSpec> resolved_variants;
};

[[nodiscard]] inline float ground_foundation_height(const BuildingSpec& spec) noexcept {
    if (spec.raised_forecourt) return .60F;
    return spec.use == Use::Residential && spec.density == Density::Low ? .40F : .15F;
}

struct ValidationIssue { std::string path, message; };

// ---------------------------------------------------------------------------
// Builder shared by all kits (A implements procgen_document.cpp).
class DocumentBuilder {
public:
    explicit DocumentBuilder(AssetDocument& document);
    DocumentBuilder(AssetDocument& document, std::uint64_t seed, std::size_t object_limit = kStandardObjectLimit);
    [[nodiscard]] std::size_t object_limit() const noexcept { return object_limit_; }
    // Returns a material slot index, deduplicated by (semantic, name, texture, color).
    std::uint16_t material(Semantic semantic, std::string_view name, std::string_view texture,
        std::array<float, 4> color, float roughness = .8F, float reflectivity = .02F,
        float emission = 0, float texture_scale_m = 2.F);
    // Axis-aligned box; `name` should include LOD/condition tags where relevant.
    AssetObject& box(std::string name, std::array<float, 3> centre, std::array<float, 3> size,
        std::uint16_t material);
    // Vertical plane facing +Z when rotation_y_deg = 0 (UV 0..1 across the plane).
    AssetObject& pane(std::string name, std::array<float, 3> centre, float width, float height,
        float rotation_y_deg, std::uint16_t material);
    AssetObject& cylinder(std::string name, std::array<float, 3> centre, float radius,
        float height, std::uint16_t material, std::uint32_t segments = 10);
    // Rotated box (yaw/pitch/roll degrees) for roof planes, signs, poles.
    AssetObject& oriented_box(std::string name, std::array<float, 3> centre,
        std::array<float, 3> size, std::array<float, 3> rotation_deg, std::uint16_t material);
    [[nodiscard]] AssetDocument& document() noexcept { return document_; }
    [[nodiscard]] std::uint64_t random(std::uint64_t salt) const noexcept; // deterministic
private:
    AssetDocument& document_;
    std::uint64_t seed_ = 0;
    std::size_t object_limit_ = kStandardObjectLimit;
};

// Facade facts produced by A and consumed by B/C, so kits never re-derive geometry.
struct FacadeSide { int side = 0; /* 0 front +Z, 1 back -Z, 2 left -X, 3 right +X */
    float u0 = 0, u1 = 0;       // horizontal extent along the side (local x or z)
    float plane = 0;            // the side's outer coordinate (z for 0/1, x for 2/3)
};
struct BuildingFrame {
    const BuildingSpec* spec = nullptr;
    const MassSpec* mass = nullptr;  // the street-facing mass
    float ground_floor_height = 3.2F;
    float eave_height = 6.F;         // top of the wall of the street-facing mass
    float roof_top = 8.F;
    std::array<FacadeSide, 4> sides{};
    std::vector<std::array<float, 2>> bays;    // front ground-floor bay x-ranges
    std::vector<std::array<float, 3>> free_wall_spots; // wall points free of openings (for meters, AC, downpipes)
    struct Opening { int side = 0; float u0 = 0, u1 = 0, y0 = 0, y1 = 0; bool ground = false; };
    std::vector<Opening> openings;   // every window/door opening A created (for ivy, stains, boards)
    struct Balcony { int side = 0; float u0 = 0, u1 = 0, floor_y = 0, outer = 0; };
    std::vector<Balcony> balconies;  // balcony slabs (top surface y, outer edge coordinate)
    ConditionBand max_band = ConditionBand::Ruined;
};

struct SiteSurfaceDiagnostic { std::string name; float width = 0, depth = 0, area_ratio = 0; unsigned count = 1; };
struct SiteDiagnostics {
    SiteBoundary boundary = SiteBoundary::Auto;
    SiteGate gate = SiteGate::Auto;
    float gate_x = 0, gap = 0;
    bool gap_known = false, parking = false, carport = false, fence = false;
    const char* early_return = nullptr;
    std::vector<std::string> budget_omissions;
    std::vector<SiteSurfaceDiagnostic> surfaces;
};

// Kits. Each appends objects only; none edits objects created by another kit.
void append_massing_and_facade(DocumentBuilder&, const BuildingSpec&, BuildingFrame& out, SiteDiagnostics* = nullptr); // A
void append_storefront(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&);       // B
void append_roof(DocumentBuilder&, const BuildingSpec&, const MassSpec&, const BuildingFrame&); // C
void append_attachments(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&, SiteDiagnostics* = nullptr);      // C
void append_site(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&, SiteDiagnostics* = nullptr);
void append_site_life(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&, SiteDiagnostics* = nullptr);
void append_gallery_stairs(DocumentBuilder&, const BuildingSpec&);
void append_hedge_cards(DocumentBuilder&);
void append_decay_overlays(DocumentBuilder&, const BuildingSpec&, const BuildingFrame&);   // C: ivy, debris, fallen gutters ([cond>=N])

// Spec I/O and generation (A).
[[nodiscard]] bool parse_building_spec(std::string_view json, BuildingSpec& out,
    std::vector<ValidationIssue>& issues);
[[nodiscard]] bool validate_building_spec(const BuildingSpec&, std::vector<ValidationIssue>& issues);
[[nodiscard]] BuildingSpec prepare_building_site(const BuildingSpec&);
[[nodiscard]] AssetDocument generate_building(const BuildingSpec&, SiteDiagnostics* = nullptr);
// Presentation-only floor count; zero means use the original specification.
[[nodiscard]] std::uint8_t presentation_storey_bucket(std::uint16_t floors) noexcept;
[[nodiscard]] BuildingSpec presentation_storeys(const BuildingSpec&, std::uint16_t floors);
// All specs embedded at build time (plus METROPLEX_BUILDING_SPECS_DIR override in dev).
[[nodiscard]] std::vector<BuildingSpec> load_builtin_specs(std::vector<ValidationIssue>* issues = nullptr);
[[nodiscard]] std::vector<BuildingSpec> load_archived_specs();

} // namespace metroplex::assets::procgen
