#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_photo_details.h"
#include "shaders/station_lighting.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using namespace metroplex::graphics;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 1.e-5F) {
    return std::abs(a - b) <= tolerance;
}
std::string read_source(const std::filesystem::path& path) {
    auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(root / "shaders/basic.hlsl"))
        root = std::filesystem::current_path();
    for (unsigned depth = 0; depth < 10 && !std::filesystem::exists(root / "shaders/basic.hlsl"); ++depth) {
        if (root == root.root_path()) break;
        root = root.parent_path();
    }
    std::ifstream file(root / path, std::ios::binary);
    require(file.good(), "shader source unavailable");
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}
std::string block(const std::string& source, const std::string& anchor) {
    const auto anchorPosition = source.find(anchor);
    require(anchorPosition != std::string::npos, "shader integration anchor missing");
    const auto begin = source.find('{', anchorPosition);
    require(begin != std::string::npos, "shader integration block missing");
    unsigned depth = 0;
    for (auto index = begin; index < source.size(); ++index) {
        if (source[index] == '{') ++depth;
        if (source[index] == '}' && --depth == 0U) return source.substr(begin, index - begin + 1U);
    }
    throw std::runtime_error("unclosed shader integration block");
}

void surface_routing() {
    constexpr std::array surfaces{rail_station_edge_plate_surface,
        rail_station_weathered_concrete_surface, rail_station_asphalt_surface,
        rail_station_mirror_surface, rail_station_roof_panel_surface, rail_station_corrugated_steel_surface};
    for (std::size_t i = 0; i < surfaces.size(); ++i) {
        require(surfaces[i] == 12U + i, "station finish surface ID changed");
        require(surfaces[i] < 256U, "station finish exceeds its surface byte");
        const auto flags = surfaces[i] << road_render_surface_shift;
        for (std::uint32_t code = 0; code < 256U; ++code)
            require(is_station_photo_material(code, 0U, flags, 0U) == (code == rail_station_visual_code),
                "station material leaked into road, rail, train, depot or actor");
        require(!is_station_photo_material(29U, 1U, flags, 0U), "road profile sampled station finish");
        require(!is_station_photo_material(29U, 0U, flags | 0x80000000U, 0U),
            "authored material sampled station finish");
        require(!is_station_photo_material(29U, 0U, flags, 0x40000000U),
            "parcel ground sampled station finish");
        require(!is_station_photo_material(29U, 0U, flags, 0x40000080U),
            "authored clear pane sampled station finish");
        // Existing station bits, including the light pool and variation byte,
        // must survive unchanged and cannot be appropriated as new markers.
        require(is_station_photo_material(29U, 0U, flags, 0x3fffffffU),
            "ordinary station marker interfered with material routing");
    }
    for (std::uint32_t surface = 0; surface < 256U; ++surface) {
        const bool expected = surface == 9U || surface == 10U || surface == 20U || (surface >= 12U && surface <= 17U);
        require(is_station_photo_material(29U, 0U, surface << road_render_surface_shift, 0U) == expected,
            "finish overwrote legacy tactile, glazing, light, sign or unknown surface");
    }
}

// Independent midpoint integration of an ideal physical slot, used only to
// check the shared production box filter. This never duplicates that filter.
float reference_band(float position, float spacing, float halfWidth, float footprint) {
    constexpr unsigned steps = 8192;
    unsigned covered = 0;
    for (unsigned i = 0; i < steps; ++i) {
        const double sample = position + (static_cast<double>(i) + .5) * footprint / steps - footprint * .5;
        const double cycle = sample / spacing;
        const double phase = (cycle - std::floor(cycle)) * spacing;
        if (std::min(phase, spacing - phase) < halfWidth) ++covered;
    }
    return static_cast<float>(covered) / steps;
}

void coverage_filtering() {
    constexpr float period = .065F, width = .007F;
    require(near(station_material_band(0.F, period, width, .001F), 1.F), "slot center vanished");
    require(near(station_material_band(period * .5F, period, width, .001F), 0.F), "plate land became a slot");
    for (const float footprint : {.0004F, .001F, .009F, .032F, .061F}) {
        for (const float phase : {-.146F, -.06F, -.003F, 0.F, .004F, .019F, .061F, .083F}) {
            const auto actual = station_material_band(phase, period, width, footprint);
            require(near(actual, reference_band(phase, period, width, footprint), .0008F),
                "production slot filtering differs from numerical area coverage");
            require(near(actual, station_material_band(phase + period * 12.F, period, width, footprint), .0005F),
                "groove coverage changed at a repeated construction bay");
        }
        double total = 0.;
        constexpr unsigned samples = 8192;
        for (unsigned i = 0; i < samples; ++i)
            total += station_material_band((static_cast<float>(i) + .5F) * period / samples,
                period, width, footprint);
        require(std::abs(total / samples - width * 2.F / period) < .0002,
            "filtered slots do not preserve their mean coverage");
    }
    for (const float footprint : {.065F, .30F, 4.F, 100.F})
        for (const float phase : {-12.F, -.019F, .041F, 280.F})
            require(near(station_material_band(phase, period, width, footprint), width * 2.F / period),
                "subpixel grooves shimmer instead of converging to area coverage");
    require(near(station_material_band(.13F, .06F, 0.F, .01F), 0.F), "zero-width joint has coverage");
    require(near(station_material_band(.13F, .06F, 1.F, .01F), 1.F), "overwide joint is unbounded");
}

void bounded_materials() {
    for (const auto surface : {9U, 10U, 12U, 13U, 14U, 15U, 16U, 17U, 20U}) {
        for (const float footprint : {.0001F, .005F, .04F, .2F, 1.F, 20.F}) {
            for (int i = -128; i <= 128; ++i) {
                const float along = static_cast<float>(i) * .117F;
                for (const float across : {-.4F, -.01F, 0.F, .045F, .1F, .4F, 1.3F, 3.2F}) {
                    for (const float normalY : {-1.F, 0.F, .2F, 1.F}) {
                        const auto sample = station_material_sample(surface, along, across,
                            footprint, footprint * .7F, normalY);
                        require(std::isfinite(sample.albedoScale) && std::isfinite(sample.roughness) &&
                            std::isfinite(sample.reliefMetres), "station finish produced nonfinite output");
                        require(sample.albedoScale >= .61F && sample.albedoScale <= 1.126F,
                            "station finish has excessive dirt/brightness");
                        require(sample.roughness >= .17F && sample.roughness <= .94F,
                            "station finish roughness left physical bounds");
                        require(std::abs(sample.reliefMetres) <= .00171F,
                            "station finish displaced a millimetre-scale finish excessively");
                        if (footprint >= .20F)
                            require(sample.reliefMetres == 0.F, "unresolved micro-relief survived its derivative fade");
                    }
                }
            }
        }
    }
    const auto plain = station_material_sample(0U, .2F, .4F, .001F, .001F, 1.F);
    require(plain.albedoScale == 1.F && plain.reliefMetres == 0.F, "plain station finish changed");
    const auto paint = station_material_sample(9U, 0.F, 0.F, .001F, .001F, 1.F);
    const auto wood = station_material_sample(10U, 0.F, 0.F, .001F, .001F, 1.F);
    const auto asphalt = station_material_sample(14U, 0.F, 0.F, .001F, .001F, 1.F);
    require(paint.roughness > .4F && paint.roughness < wood.roughness && wood.roughness < asphalt.roughness,
        "coated steel, timber, and asphalt lost distinct matte responses");
}

void timber_face_mapping() {
    for(const double heading : {0., .73, 1.5707963267948966}) {
        RoadRenderMesh mesh;
        station_photo::Builder{mesh,100.,4.,-60.,heading}.box(2.,3.,1.,
            1.85,.055,.38,station_photo::timber,rail_station_wood_surface);
        require(mesh.vertices.size()==24 && mesh.indices.size()==36,
            "timber box did not retain six complete faces");
        for(std::size_t first=0;first<mesh.vertices.size();first+=4) {
            const auto& a=mesh.vertices[first].road_coordinates;
            const auto& b=mesh.vertices[first+1].road_coordinates;
            const auto& c=mesh.vertices[first+2].road_coordinates;
            const float uvArea=std::abs((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]));
            require(uvArea>.001F,"timber grain collapsed to a single row on a box face");
        }
    }
}

void tactile_and_metal_response() {
    for(unsigned surface=0;surface<32;++surface) {
        const bool expected=surface==9U||surface==10U||surface==17U||surface==20U;
        require(is_station_fixture_bounce(29U,0U,(surface<<16U)|(1U<<26U),0U)==expected,
            "fixture bounce discriminator accepted an unrelated surface");
        require(!is_station_fixture_bounce(29U,1U,(surface<<16U)|(1U<<26U),0U),
            "road furniture flag was mistaken for station fixture lighting");
        require(!is_station_fixture_bounce(29U,0U,surface<<16U,1U<<23U),
            "gate detail marker was mistaken for fixture bounce");
        require(!is_station_fixture_bounce(21U,0U,(surface<<16U)|(1U<<26U),1U<<28U),
            "crossing track marker was mistaken for fixture bounce");
    }
    for(const auto surface : {3U,4U}) {
        require(station_tactile_relief(surface,.03F,.03F,.001F,.001F)>.0019F,
            "tactile dot/bar crown has no physical relief");
        require(station_tactile_relief(surface,0.F,0.F,.001F,.001F)==0.F,
            "tactile tile corners became raised");
        require(station_tactile_relief(surface,.03F,.03F,.2F,.2F)==0.F,
            "unresolved tactile relief survived filtering");
    }
    const auto metal=station_material_sample(20U,.3F,.03F,.001F,.001F,1.F);
    const auto floor=station_material_sample(14U,.3F,.03F,.001F,.001F,1.F);
    require(metal.roughness>=.35F && metal.roughness<.50F && floor.roughness>.85F,
        "stair nosing and walking surface lost distinct satin/matte responses");
    require(is_station_photo_material(29U,0U,20U<<road_render_surface_shift,0U) &&
        !is_station_photo_material(31U,0U,20U<<road_render_surface_shift,0U),
        "brushed stair metal leaked into train materials");
}

void irregular_aggregate() {
    for(const float x : {-6.37F,-.001F,0.F,.999F,1.F,32.8F}) {
        const auto n=station_material_noise(x,.317F);
        require(n>=0.F && n<=1.F && std::isfinite(n),"aggregate value noise escaped bounds");
    }
    require(std::abs(station_material_noise(.9999F,.317F)-station_material_noise(1.0001F,.317F))<.00001F,
        "aggregate has a visible discontinuity at cell boundaries");
    float difference=0.F;
    for(int i=0;i<32;++i)
        difference+=std::abs(station_material_noise(i*.37F,.317F)-station_material_noise(i*.37F+1.F,1.317F));
    require(difference>3.F,"aggregate repeats as a regular diagonal checker");
}

void construction_finish_readability() {
    const auto rib = station_material_sample(17U, .01875F, .1F, .001F, .001F, 1.F);
    const auto valley = station_material_sample(17U, .05625F, .1F, .001F, .001F, 1.F);
    require(rib.albedoScale > valley.albedoScale + .10F && rib.reliefMetres > valley.reliefMetres,
        "corrugated canopy lost its rolled rib cross-section");
    const auto distant = station_material_sample(17U, .01875F, .1F, .2F, .2F, 1.F);
    require(distant.reliefMetres == 0.F, "distant canopy ribs shimmer");
    const auto fineWood = station_material_sample(10U, .3F, .03F, .001F, .001F, 1.F);
    const auto distantWood = station_material_sample(10U, .3F, .03F, 1.F, 1.F, 1.F);
    require(std::abs(fineWood.albedoScale - 1.F) > .03F && distantWood.albedoScale == 1.F,
        "bench grain is invisible nearby or aliases at a distance");
}

void coping_relative_weathering() {
    for (const float along : {-.17F, .05F, .3F, 1.63F, 19.8F}) {
        for (const float across : {-.1F, 0.F, 1.2F, 2.F}) {
            const auto sample = station_material_sample(13U, along, across, .001F, .001F, 0.F);
            require(near(sample.albedoScale, 1.F), "stain appeared above coping or far below it");
        }
        for (const float normalY : {-1.F, .5F, 1.F}) {
            const auto sample = station_material_sample(13U, along, .15F, .001F, .001F, normalY);
            require(sample.albedoScale == 1.F, "coping deposit dirtied a horizontal deck/roof");
        }
    }
    const auto streak = station_material_sample(13U, -.17F, .15F, .001F, .001F, 0.F);
    const auto clean = station_material_sample(13U, .70F, .15F, .001F, .001F, 0.F);
    const auto lower = station_material_sample(13U, -.17F, .90F, .001F, .001F, 0.F);
    require(streak.albedoScale < clean.albedoScale && lower.albedoScale > streak.albedoScale,
        "concrete deposit does not originate at and taper below coping joints");
    require(streak.albedoScale > .80F && streak.reliefMetres == 0.F,
        "weathering became blanket dirt or new geometry");
}

void shader_contract() {
    const auto source = read_source("shaders/basic.hlsl");
    require(source.find("#include \"station_material.h\"") != std::string::npos,
        "pixel shader does not use tested production material helpers");
    const auto rail = block(source, "if (!waterSurface && !authoredAssetMaterial && railSurface)");
    require(source.find("output.color.a=1.0f")!=std::string::npos &&
        source.find("output.materialTint = input.vertexColor")!=std::string::npos,
        "fixture bounce lost opaque alpha restoration or its separate lighting payload");
    require(rail.find("lit += stationSurfaceAlbedo * float3(1.0f,.88f,.70f)")!=std::string::npos,
        "station floor light became an emissive swatch instead of illuminating its material");
    const auto material = block(rail, "if (photoStationFinish)");
    require(rail.find("is_station_photo_material(input.traffic,") != std::string::npos,
        "station material lacks its tested semantic discriminator");
    require(material.find("fwidth(finishUv.x), fwidth(finishUv.y)") != std::string::npos,
        "station material is missing physical derivative filtering");
    require(material.find("input.roadCoordinates.yx : input.roadCoordinates") != std::string::npos,
        "asphalt reinterpreted the established station light-pool UV contract");
    require(material.find("stationFinish.reliefMetres, saturate(materialTuning.y)") != std::string::npos,
        "station finish normal response is not bounded");
    require(rail.find("if (photoStationFinish) roughness = stationFinish.roughness") != std::string::npos,
        "rail shading ignored the tested material roughness");
    require(rail.find("if (stationSurface == 1U || stationSurface == station_material_asphalt)") != std::string::npos,
        "asphalt platform lost existing nighttime pools");
    const auto mirror = block(rail, "if (photoStationFinish && stationSurface == station_material_mirror)");
    require(mirror.find("cinemaGlazingEnvironment(") != std::string::npos &&
        mirror.find("load_opaque_scene(") == std::string::npos &&
        mirror.find("trace_water_reflection(") == std::string::npos &&
        mirror.find(".Sample(") == std::string::npos,
        "station mirror ceased to be an honest analytic environment approximation");
    const auto panel = block(rail, "if (photoStationFinish && stationSurface == station_material_roof_panel)");
    require(panel.find("daylight *") != std::string::npos && panel.find("nightFactor") == std::string::npos &&
        panel.find("clip(") == std::string::npos && panel.find(".a =") == std::string::npos,
        "opal roof panel became night-emissive or changed the opaque coverage contract");
    // Existing glazing, tactile, train-light and actor branches must remain.
    for (const auto* anchor : {"if (input.traffic == 29U && stationSurface == 6U)",
            "stationSurface >= 1U && stationSurface <= 4U", "if (runningSteel)",
            "if (input.traffic == 31U && stationSurface == 4U", "is_vehicle_clear_glazing(input.traffic,input.roadFlags)"})
        require(source.find(anchor) != std::string::npos, "unrelated material route was removed");
}
}

int main() {
    try {
        surface_routing();
        coverage_filtering();
        bounded_materials();
        timber_face_mapping();
        tactile_and_metal_response();
        irregular_aggregate();
        construction_finish_readability();
        coping_relative_weathering();
        shader_contract();
        std::cout << "Station material scalar bounds, coverage and shader routing passed; DX12 visual QA is separate\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
