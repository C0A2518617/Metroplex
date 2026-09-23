#include "engine/graphics/terrain_rocks.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    using namespace metroplex;
    using namespace graphics;
    try {
        for (std::uint64_t seed = 0U; seed < 16U; ++seed) {
            const auto mesh = build_terrain_rock_specimen(seed);
            const auto repeated = build_terrain_rock_specimen(seed);
            require(!mesh.vertices.empty() && mesh.indices.size() % 3U == 0U,
                "rock must contain a triangle mesh");
            require(mesh.structural_values.size() == mesh.vertices.size(),
                "rock material metadata must cover all vertices");
            bool buried = false, raised = false;
            for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                const auto& v = mesh.vertices[i];
                require(mesh.structural_values[i] == terrain_rock_visual_code &&
                    v.road_profile == 0U && v.road_flags == 0U,
                    "rock must use opaque physical material without station detail");
                for (unsigned axis = 0U; axis < 3U; ++axis)
                    require(std::isfinite(v.position[axis]) &&
                        v.position[axis] == repeated.vertices[i].position[axis],
                        "rock geometry must be finite and deterministic");
                buried |= v.position[1] < -.2F;
                raised |= v.position[1] > .2F;
            }
            require(buried && raised, "rock needs buried contact and exposed crown");
            for (std::size_t i = 0; i < mesh.indices.size(); i += 3U) {
                const auto& a = mesh.vertices[mesh.indices[i]].position;
                const auto& b = mesh.vertices[mesh.indices[i+1U]].position;
                const auto& c = mesh.vertices[mesh.indices[i+2U]].position;
                const double ux=b[0]-a[0], uy=b[1]-a[1], uz=b[2]-a[2];
                const double vx=c[0]-a[0], vy=c[1]-a[1], vz=c[2]-a[2];
                const double nx=uy*vz-uz*vy, ny=uz*vx-ux*vz, nz=ux*vy-uy*vx;
                require(nx*nx+ny*ny+nz*nz > 1.0e-8,
                    "fracture planes must not contain degenerate triangles");
                if (i >= 96U) require(ny > 0.0, "crown winding must face upward");
            }
        }
        MetroOverviewStructure parcel{};
        parcel.width = 40.0; parcel.depth = 12.0; parcel.rotation = .7853981633974483;
        const std::array parcels{parcel};
        require(!terrain_rock_detail::parcel_clear(parcels, 10.0, 10.0, 2.0),
            "rotated building footprint must exclude rocks");
        require(terrain_rock_detail::parcel_clear(parcels, 80.0, 80.0, 2.0),
            "distant building must not exclude countryside");
        terrain::TerrainConfig config{};
        config.amplitude = 0.0;
        terrain::TerrainHeightfield flat(config);
        RoadRenderMesh empty;
        require(append_terrain_rocks(empty, flat, nullptr, {}, {-150,-150,150,150},
                0.0,0.0,17U) == 0U && empty.vertices.empty(),
            "flat grass must not acquire random boulders");
        require(append_terrain_rocks(empty, flat, nullptr, {}, {-150,-150,150,150},
                std::numeric_limits<double>::infinity(),0.0,17U) == 0U,
            "invalid focus must be rejected before cell conversion");
        terrain::TerrainConfig rocky_config{};
        rocky_config.fixture = terrain::TerrainFixture::Ridge;
        rocky_config.amplitude = 12.0;
        terrain::TerrainHeightfield rocky(rocky_config);
        const transport::RoadWorldPosition rock_focus{0.0,0.0};
        // A horizon-expanded District mesh still carries rocks for an actual
        // Close/Block camera, and the range contains only opaque rock faces.
        const auto with_rocks = build_metro_overview(rocky,nullptr,nullptr,
            MetroZoomBand::District,nullptr,{0.0,0.0},false,{},false,rock_focus);
        require(with_rocks.rock_index_count > 0U &&
            with_rocks.rock_index_first + with_rocks.rock_index_count <=
                with_rocks.overlay.indices.size() &&
            with_rocks.rock_index_count % 3U == 0U,
            "expanded overview must publish a bounded local rock range");
        for (std::size_t i=with_rocks.rock_index_first;
                i<with_rocks.rock_index_first+with_rocks.rock_index_count;++i)
            require(with_rocks.overlay.structural_values[
                with_rocks.overlay.indices[i]] == terrain_rock_visual_code,
                "rock range must contain only physical rock triangles");
        const auto without_rocks = build_metro_overview(rocky,nullptr,nullptr,
            MetroZoomBand::District,nullptr,{0.0,0.0},false);
        require(without_rocks.rock_index_count == 0U,
            "distant District request must not generate local rocks");
        const auto coarse = build_metro_overview(rocky,nullptr,nullptr,
            MetroZoomBand::District,nullptr,{0.0,0.0},false,{},true,rock_focus);
        require(coarse.rock_index_count == 0U,
            "coarse ground fallback must never generate rock props");
        std::cout << "terrain rock geometry and placement contracts passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
