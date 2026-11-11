#include "engine/graphics/area_render.h"
#include "engine/land_use/area.h"
#include "engine/persistence/world_save.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace metroplex;
namespace {
using land_use::AreaPoint;
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::uint64_t read(std::span<const std::uint8_t> bytes, std::size_t offset, std::size_t length) {
    require(offset <= bytes.size() && length <= bytes.size()-offset, "fixture bounds");
    std::uint64_t value=0;
    for (std::size_t i=0; i<length; ++i) value |= static_cast<std::uint64_t>(bytes[offset+i]) << (8U*i);
    return value;
}
void write(Bytes& bytes, std::size_t offset, std::uint64_t value, std::size_t length) {
    require(offset <= bytes.size() && length <= bytes.size()-offset, "fixture write bounds");
    for (std::size_t i=0; i<length; ++i) bytes[offset+i]=static_cast<std::uint8_t>(value >> (8U*i));
}
std::uint64_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint64_t h=1469598103934665603ULL;
    for (const auto b:bytes) { h^=b; h*=1099511628211ULL; }
    return h;
}
// Build a real v29 envelope, without the sections added in v30. This tests
// backwards compatibility independently of the new section's decoder.
Bytes legacy_v29(const Bytes& original) {
    struct Section { std::uint64_t id, version; Bytes payload; };
    std::vector<Section> sections;
    const auto count=read(original,20U,4U);
    for (std::size_t i=0; i<static_cast<std::size_t>(count); ++i) {
        const std::size_t entry=40U+i*32U;
        const auto id=read(original,entry,4U), version=read(original,entry+4U,4U);
        const auto offset=static_cast<std::size_t>(read(original,entry+8U,8U));
        const auto length=static_cast<std::size_t>(read(original,entry+16U,8U));
        require(offset<=original.size() && length<=original.size()-offset, "fixture payload bounds");
        if (id == 31U || id == 32U) continue;
        sections.push_back({id,version,Bytes(original.begin()+static_cast<std::ptrdiff_t>(offset),
            original.begin()+static_cast<std::ptrdiff_t>(offset+length))});
    }
    Bytes result(original.begin(),original.begin()+40);
    result.resize(40U+sections.size()*32U);
    write(result,8U,29U,4U); write(result,20U,sections.size(),4U);
    for (std::size_t i=0; i<sections.size(); ++i) {
        const auto entry=40U+i*32U; const auto& section=sections[i];
        write(result,entry,section.id,4U); write(result,entry+4U,section.version,4U);
        write(result,entry+8U,result.size(),8U); write(result,entry+16U,section.payload.size(),8U);
        write(result,entry+24U,checksum(section.payload),8U);
        result.insert(result.end(),section.payload.begin(),section.payload.end());
    }
    write(result,24U,result.size(),8U); write(result,32U,0U,8U); write(result,32U,checksum(result),8U);
    return result;
}
double triangle_area(AreaPoint a, AreaPoint b, AreaPoint c) {
    return std::abs((b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x))*0.5;
}
}

int main() { try {
    const std::vector<AreaPoint> concave{{0,0},{30,0},{30,10},{12,10},{12,26},{0,26}};
    require(land_use::validate_area(concave), "concave boundary valid");
    require(land_use::area_contains_point(concave,{5,20}) && !land_use::area_contains_point(concave,{20,20}), "concavity respected");
    auto reversed=concave; std::reverse(reversed.begin(),reversed.end());
    for (const auto& boundary : {concave,reversed}) {
        const auto triangles=land_use::triangulate_area(boundary);
        double sum=0.0;
        for (const auto& t : triangles) {
            require(t[0]<boundary.size() && t[1]<boundary.size() && t[2]<boundary.size(), "triangle indices");
            sum+=triangle_area(boundary[t[0]],boundary[t[1]],boundary[t[2]]);
        }
        require(!triangles.empty() && std::abs(sum-land_use::area_square_metres(boundary))<1.0e-6, "triangulation covers polygon in both windings");
    }
    const std::vector<AreaPoint> bowtie{{0,0},{20,20},{0,20},{20,0}};
    const std::vector<AreaPoint> folded{{0,0},{20,0},{8,0},{8,10},{0,10}};
    const std::vector<AreaPoint> nonfinite{{0,0},{10,0},{0,std::numeric_limits<double>::infinity()}};
    require(!land_use::validate_area(bowtie) && !land_use::validate_area(folded) &&
        !land_use::validate_area(nonfinite) && land_use::triangulate_area(bowtie).empty(), "invalid polygons rejected");
    const std::vector<AreaPoint> adjacent{{30,0},{40,0},{40,10},{30,10}};
    const std::vector<AreaPoint> separate{{31,0},{40,0},{40,10},{31,10}};
    require(land_use::areas_overlap(concave,adjacent) && !land_use::areas_overlap(concave,separate), "overlap includes touching edges");
    require(land_use::area_intersects_segment(concave,{-2,3},{-2,9},2.0) &&
        !land_use::area_intersects_segment(concave,{-2,3},{-2,9},1.0), "road clearance measured");
    require(land_use::area_intersects_oriented_rect(concave,{11,12},3,4,0.4) &&
        !land_use::area_intersects_oriented_rect(concave,{20,20},3,4,0.4), "rotated footprints respect concavity");
    require(land_use::area_construction_cost(land_use::AreaKind::Parking,concave)>0.0 &&
        std::isinf(land_use::area_construction_cost(land_use::AreaKind::Parking,bowtie)), "cost rejects invalid geometry");

    terrain::TerrainConfig config; config.fixture=terrain::TerrainFixture::Rolling;
    terrain::TerrainHeightfield terrain(config);
    const land_use::PlacedArea parking{7,land_use::AreaKind::Parking,concave};
    const auto mesh=graphics::build_area_mesh(parking,&terrain);
    require(!mesh.vertices.empty() && !mesh.indices.empty(), "valid area has renderable surface");
    for (const auto index:mesh.indices) require(index<mesh.vertices.size(), "render indices valid");
    for (std::size_t i=0; i<3U; ++i) {
        const auto& vertex=mesh.vertices[i];
        const double sampled=terrain.sample_render_height(vertex.position[0],vertex.position[2]);
        require(std::abs(static_cast<double>(vertex.position[1])-sampled-0.045)<0.001, "pavement follows terrain");
    }

    auto state=std::make_unique<persistence::WorldSaveState>();
    state->areas.push_back(parking);
    state->areas.push_back({12,land_use::AreaKind::Waste,{{40,0},{50,0},{50,10},{40,10}}});
    persistence::SaveError error;
    std::ostringstream output(std::ios::binary);
    require(persistence::write_world(output,*state,nullptr,&error),error.message.c_str());
    const auto serialized=output.str();
    std::istringstream input(serialized,std::ios::binary);
    auto restored=std::make_unique<persistence::WorldSaveState>();
    require(persistence::load_world(input,serialized.size(),*restored,nullptr,&error),error.message.c_str());
    require(restored->areas.size()==2U && restored->areas[0].id==7U && restored->areas[1].id==12U &&
        restored->areas[1].kind==land_use::AreaKind::Waste && restored->areas[0].boundary==concave,
        "area identity, kind and boundary survive save");
    require(persistence::authoritative_state_hash(*state)==persistence::authoritative_state_hash(*restored), "area save hash roundtrip");
    state->areas[1].id=7;
    std::ostringstream invalid(std::ios::binary);
    require(!persistence::write_world(invalid,*state,nullptr,&error) && invalid.str().empty(), "duplicate identities cannot be saved");
    state->areas[1].id=12; state->areas[1].boundary=bowtie;
    std::ostringstream invalid_shape(std::ios::binary);
    require(!persistence::write_world(invalid_shape,*state,nullptr,&error), "invalid shape cannot be saved");

    const Bytes bytes(serialized.begin(),serialized.end());
    const auto old=legacy_v29(bytes);
    const std::string old_string(old.begin(),old.end());
    std::istringstream old_input(old_string,std::ios::binary);
    require(!persistence::load_world(old_input,old.size(),*restored,nullptr,&error) &&
        error.code==persistence::SaveErrorCode::UnsupportedVersion, "old facility numbering must not be misread");
    std::cout << "Area tests passed\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; } }
