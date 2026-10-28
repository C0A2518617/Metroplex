#include "engine/graphics/color_space.h"
#include "shaders/parcel_material.h"
#include "shaders/atmosphere.h"
#include "shader_source_contract.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

void atmospheric_columns() {
    using metroplex::graphics::atmosphere_height_optical_length;
    using metroplex::graphics::atmosphere_optical_depth;
    require(atmosphere_height_optical_length(0.0F,0.0F,1000.0F,420.0F)==0.0F,
        "zero air path has extinction");
    require(atmosphere_height_optical_length(-10.0F,0.0F,1000.0F,420.0F)==0.0F,
        "negative air path has extinction");
    require(std::abs(atmosphere_height_optical_length(1000.0F,420.0F,420.0F,420.0F)-
        1000.0F/std::exp(1.0F))<0.001F,"horizontal column has wrong density");
    // Compare the closed-form production shader function to independent
    // numerical integration, including a nearly horizontal and a long climb.
    for(const auto heights:std::array<std::array<float,2>,4>{{
            {5.0F,5.01F},{80.0F,620.0F},{1800.0F,0.0F},{-20.0F,12000.0F}}}) {
        double integrated=0.0;
        constexpr unsigned steps=4096U;
        for(unsigned i=0;i<steps;++i) {
            const double t=(static_cast<double>(i)+.5)/steps;
            integrated+=std::exp(-(heights[0]+(heights[1]-heights[0])*t)/420.0);
        }
        integrated*=7500.0/steps;
        const float forward=atmosphere_height_optical_length(7500.0F,heights[0],heights[1],420.0F);
        const float reverse=atmosphere_height_optical_length(7500.0F,heights[1],heights[0],420.0F);
        require(std::isfinite(forward)&&std::abs(forward-integrated)<std::max(.002,integrated*.0001),
            "height fog differs from its physical air column");
        require(std::abs(forward-reverse)<.001F,"air path depends on camera direction");
    }
    // Shared endpoint preparation must preserve each independent layer even
    // for clipped high-altitude, underground and nearly horizontal paths.
    for(float eye:{-250.0F,-20.0F,0.0F,50.0F,12000.0F,1000000.0F})
    for(float surface:{-250.0F,0.0F,50.0001F,1000.0F,13000.0F})
    for(float wet:{0.0F,.5F,1.0F}) {
        const auto shared=atmosphere_optical_depth(7500.0F,eye,surface,.5F,wet);
        require(shared.molecular==atmosphere_height_optical_length(7500.0F,eye,surface,8000.0F)*
            (0.000010F+.5F*0.000007F),"shared molecular column changed");
        require(shared.aerosol==atmosphere_height_optical_length(7500.0F,eye,surface,420.0F+wet*380.0F)*
            (0.000029F+.5F*0.000027F+wet*0.000190F),"shared aerosol column changed");
    }
    const auto near=atmosphere_optical_depth(100.0F,20.0F,20.0F,.5F,0.0F);
    const auto far=atmosphere_optical_depth(10000.0F,20.0F,20.0F,.5F,0.0F);
    const auto high=atmosphere_optical_depth(10000.0F,1800.0F,1800.0F,.5F,0.0F);
    const auto rain=atmosphere_optical_depth(10000.0F,20.0F,20.0F,.5F,1.0F);
    require(std::exp(-near.molecular-near.aerosol)>.99F,"clear foreground is washed out");
    require(far.molecular>near.molecular&&far.aerosol>near.aerosol,"distance does not add depth");
    require(high.aerosol<far.aerosol*.02F&&high.molecular>far.molecular*.7F,
        "mountaintops have the same haze as valleys");
    require(rain.aerosol>far.aerosol&&rain.molecular==far.molecular,
        "rain does not affect the low aerosol layer independently");
    const auto orbital=atmosphere_height_optical_length(1'000'000.0F,
        1'000'000.0F,0.0F,8000.0F);
    require(orbital>6000.0F&&orbital<6500.0F,
        "national camera integrates empty space above the atmosphere as fog");
}

std::string read_workspace_file(const std::filesystem::path& relative) {
    auto root=std::filesystem::current_path();
    const auto is_source_root=[](const std::filesystem::path& candidate) {
        return std::filesystem::is_regular_file(candidate/"shaders"/"terrain.hlsl")&&
            std::filesystem::is_regular_file(candidate/"shaders"/"basic.hlsl");
    };
    for(unsigned depth=0U;depth<7U && !is_source_root(root);++depth) {
        if(root==root.root_path()) break;
        root=root.parent_path();
    }
    std::ifstream stream(root/relative,std::ios::binary);
    return {std::istreambuf_iterator<char>{stream},std::istreambuf_iterator<char>{}};
}
}

int main() {
    try {
        atmospheric_columns();
        using namespace metroplex::graphics;
        for (const auto traffic : {254U,21U,29U,30U}) {
            require(is_parcel_ground_surface(traffic,0U,0x40000028U),"civil ground tag retained");
            require(!is_parcel_ground_surface(traffic,1U,0x40000028U),"road profile is not parcel ground");
        }
        for (const auto traffic : {31U,50U,51U,52U})
            require(!is_parcel_ground_surface(traffic,0U,0xc0170002U),
                "actor lamp segment parity must never sample parcel/brick textures");
        const std::array<std::byte,16> pixels{
            std::byte{255},std::byte{0},std::byte{0},std::byte{255},
            std::byte{0},std::byte{255},std::byte{0},std::byte{128},
            // Non-black fully transparent RGB must have zero influence.
            std::byte{0},std::byte{0},std::byte{255},std::byte{0},
            std::byte{255},std::byte{255},std::byte{255},std::byte{0}};
        const auto terminal=alpha_weighted_terminal_mip(pixels);
        require(terminal[3]==96U,"mean alpha coverage");
        const float alpha=static_cast<float>(terminal[3])/255.0F;
        const float visible_red=srgb_to_linear(
            static_cast<float>(terminal[0])/255.0F)/alpha;
        const float visible_green=srgb_to_linear(
            static_cast<float>(terminal[1])/255.0F)/alpha;
        const float visible_blue=srgb_to_linear(
            static_cast<float>(terminal[2])/255.0F)/alpha;
        require(std::abs(visible_red-0.666F)<0.015F,"opaque alpha weighting");
        require(std::abs(visible_green-0.334F)<0.015F,"semtransparent alpha weighting");
        require(visible_blue<0.002F,"transparent RGB ignored");

        const std::array<std::byte,4> transparent{
            std::byte{255},std::byte{127},std::byte{63},std::byte{0}};
        require(alpha_weighted_terminal_mip(transparent)==
            std::array<std::uint8_t,4>{0U,0U,0U,0U},
            "fully transparent colour contributes nothing");
        require(alpha_weighted_terminal_mip(std::span<const std::byte>{})==
            std::array<std::uint8_t,4>{},"empty input");

        const auto terrain_shader=read_workspace_file("shaders/terrain.hlsl");
        const auto basic_shader=read_workspace_file("shaders/basic.hlsl");
        require(!terrain_shader.empty()&&!basic_shader.empty(),"material shaders available");
        require(basic_shader.find("is_parcel_ground_surface(input.traffic,")!=std::string::npos,
            "GPU uses the tested semantic ground discriminator");
        using metroplex::test_shader_contract::scalar_after;
        using metroplex::test_shader_contract::tokens;
        require(tokens("float x = /* misleading x=4 */ .9f; // ignored\n") == "floatx=.9f;",
            "shader contract ignores comments and whitespace");
        require(!scalar_after("// scale=2.6f\n", "scale="),
            "comment cannot satisfy shader contract");
        require(metroplex::test_shader_contract::scalar_cbuffer_words(
            "cbuffer Test : register(b2) { uint a; /* ignored */ float b; }", "Test")==2U,
            "root scalar layout counts DWORDs");
        require(!metroplex::test_shader_contract::scalar_cbuffer_words(
            "cbuffer Test : register(b2) { float3 vector; }", "Test"),
            "root vectors require explicit packing review");
        // Terrain keeps the authored 3 m photograph via .90 m interior patches.
        // 3cb07945 intentionally tightened parcel turf to a 2.6 m repeat;
        // these are separate material paths, not a promise of equal UV scale.
        const auto patch=scalar_after(terrain_shader,"const float meadowPatchMetres =");
        const auto parcel=scalar_after(basic_shader,
            "const float groundScale = encodedGroundTexture == 41U ?");
        require(patch && std::abs(*patch/.30F-3.0F)<1.0e-6F,
            "cinematic meadow retains authored 3 m scale");
        require(parcel && std::abs(*parcel-2.6F)<1.0e-6F,
            "parcel turf retains the reviewed 2.6 m repeat");
        require(tokens(basic_shader).find("groundUv=input.worldPosition.xz/groundScale;")!=std::string::npos,
            "parcel texture repeat uses world metres rather than lot-relative UV");
        // Measured over terrain_meadow_lowland_03.png after sRGB decoding.
        constexpr std::array<float,3> meadow_linear_mean{.151850F,.152097F,.060331F};
        require(terrain_shader.find("float3(.151850f, .152097f, .060331f)")!=std::string::npos &&
            meadow_linear_mean[0]>.14F&&meadow_linear_mean[0]<.17F &&
            meadow_linear_mean[1]>.14F&&meadow_linear_mean[1]<.17F &&
            meadow_linear_mean[2]>.05F&&meadow_linear_mean[2]<.07F,
            "cinematic meadow normalization matches v03 linear mean");
        require(basic_shader.find("encodedTexture >= 78U && encodedTexture <= 87U")!=std::string::npos &&
            basic_shader.find("encodedTexture >= 74U && encodedTexture <= 81U")==std::string::npos,
            "commercial signs exclude storefront interior slices");
        return 0;
    } catch (const std::exception& exception) {
        std::cerr<<exception.what()<<'\n';
        return 1;
    }
}
