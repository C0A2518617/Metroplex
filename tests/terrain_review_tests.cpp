#include "shaders/terrain_surface_contract.h"
#include "engine/graphics/broadleaf_tree.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>

#define REQUIRE(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (false)

int main() {
    using namespace metroplex::graphics;
    for (unsigned a=0; a<4; ++a) for (unsigned b=0; b<4; ++b) {
        for (unsigned step=0; step<=1000; ++step) {
            std::array<float,4> w{};
            const float t=static_cast<float>(step)/1000.0f;
            w[a]+=1.0f-t; w[b]+=t;
            const auto kind=terrain_surface_water_kind(w[0],w[1],w[2],w[3]);
            REQUIRE(kind==a || kind==b);
            REQUIRE(w[kind]>0.0f);
        }
    }
    REQUIRE(terrain_surface_water_kind(0,.5f,0,.5f)==1U);
    REQUIRE(terrain_surface_water_kind(0,0,0,0)==0U);
    REQUIRE(terrain_surface_water_kind(0,0,1,0)==2U);
    REQUIRE(terrain_surface_water_kind(0,0,0,1)==3U);
    // Dry/shore interpolation must recover the original land class rather
    // than interpreting the water kind as a different land-cover ordinal.
    for (unsigned cover=0; cover<=7; ++cover) for (unsigned kind=1; kind<=3; ++kind) {
        float previous_weight=0.0f;
        for (unsigned step=0; step<=1000; ++step) {
            const float dry=static_cast<float>(step)/1000.0f;
            const float wet=1.0f-dry;
            const float encoded=-dry*static_cast<float>(cover+1)+wet*static_cast<float>(kind);
            const float decoded=terrain_surface_dry_cover(encoded,dry,
                kind==1 ? wet : 0.0f,kind==2 ? wet : 0.0f,kind==3 ? wet : 0.0f);
            const float weight=terrain_surface_authored_cover_weight(dry,decoded);
            REQUIRE(std::isfinite(decoded) && std::isfinite(weight));
            REQUIRE(weight>=0.0f && weight<=1.0f);
            if (step>0) REQUIRE(std::abs(decoded-static_cast<float>(cover))<.001f);
            REQUIRE(std::abs(weight-previous_weight)<.002f);
            previous_weight=weight;
        }
    }
    // A triangle can contain more than one wet kind as well as dry ground.
    REQUIRE(std::abs(terrain_surface_dry_cover(-.5f*5.0f+.2f+.3f*3.0f,
        .5f,.2f,0.0f,.3f)-4.0f)<.0001f);
    float previous_legacy=1.0f;
    for (unsigned step=0; step<=1000; ++step) {
        const float cover=6.0f+static_cast<float>(step)/1000.0f;
        const float weight=terrain_surface_authored_cover_weight(1.0f,cover);
        REQUIRE(weight<=previous_legacy && previous_legacy-weight<.004f);
        previous_legacy=weight;
    }
    float previous=0.0f;
    for (unsigned i=0; i<=10000; ++i) {
        const float x=static_cast<float>(i)/10000.0f;
        const float w=terrain_surface_photo_weight(x);
        REQUIRE(std::isfinite(w) && w>=0 && w<=1 && w>=previous);
        REQUIRE(w-previous<.002f);
        previous=w;
        REQUIRE(terrain_surface_shore_darkening(x)>=.8199f);
        REQUIRE(terrain_surface_forest_visibility(x)>=.7599f);
    }
    const auto mixed=[](float shore) {
        const float grass=1-shore;
        return grass*(1+.58f*terrain_surface_photo_weight(grass))+
            shore*(1-.48f*terrain_surface_photo_weight(shore));
    };
    REQUIRE(std::abs(mixed(.50001f)-mixed(.49999f))<.0001f);
    REQUIRE(terrain_surface_photo_weight(.01f)==0.0f);
    REQUIRE(terrain_surface_photo_weight(.12f)>.9999f);
    static_assert(terrain_surface_shore_patch_metres==1.2f);
    REQUIRE(terrain_surface_unit(std::numeric_limits<float>::quiet_NaN())==0.0f);
    // Exercise the production generator, not a separate tree mock.
    for (unsigned species=0; species<4; ++species) for (unsigned seed=0; seed<16; ++seed) {
        RoadRenderMesh mesh;
        append_broadleaf_tree(mesh,0,0,0,10.5,3.85,seed,species,
            {.075f,.245f,.075f,1}, {.105f,.325f,.095f,1});
        REQUIRE(mesh.vertices.size()==broadleaf_tree_vertices);
        REQUIRE(mesh.indices.size()==broadleaf_tree_indices);
        for (const auto index:mesh.indices) REQUIRE(index<mesh.vertices.size());
        for (const auto& v:mesh.vertices) {
            for (const auto p:v.position) REQUIRE(std::isfinite(p));
            REQUIRE(v.position[1]>=-.001f && v.position[1]<=10.501f);
            REQUIRE(std::hypot(v.position[0],v.position[2])<=3.851f);
        }
        unsigned cards=0;
        for (std::size_t i=0;i<mesh.vertices.size();) {
            const auto& v=mesh.vertices[i];
            if ((v.asset_material&(1U<<26U))==0) {++i;continue;}
            REQUIRE(i+3<mesh.vertices.size());
            for (unsigned axis=0;axis<3;++axis) {
                const float diagonal=mesh.vertices[i].position[axis]+mesh.vertices[i+2].position[axis]-
                    mesh.vertices[i+1].position[axis]-mesh.vertices[i+3].position[axis];
                REQUIRE(std::abs(diagonal)<.00001f);
            }
            ++cards;i+=4;
        }
        REQUIRE(cards==132U);
    }
    std::cout << "terrain review contracts passed (16016 kind blends, photo continuity, 64 trees)\n";
    return 0;
}
