#include "engine/graphics/near_grass_worker.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <utility>

int main() {
    using namespace metroplex;
    using namespace graphics;
    try {
        terrain::TerrainConfig config{};
        config.fixture=terrain::TerrainFixture::Flat;
        config.amplitude=0.0;
        config.water_level=-100.0;
        auto terrain=std::make_shared<const terrain::TerrainHeightfield>(config);
        auto mutable_roads=std::make_shared<transport::RoadNetworkSource>();
        if (!mutable_roads->add_node({1U,{-40.0,0.0},{}}) ||
            !mutable_roads->add_node({2U,{40.0,0.0},{}})) throw std::runtime_error("road nodes failed");
        transport::RoadSourceSegment road{}; road.id=1U; road.from_node=1U; road.to_node=2U;
        if (!mutable_roads->add_segment(road)) throw std::runtime_error("road segment failed");
        std::shared_ptr<const transport::RoadNetworkSource> roads=mutable_roads;
        NearGrassJob job;
        job.terrain=terrain; job.roads=roads; job.seed=91U;
        job.request.radius=25.0; job.request.full_density_radius=15.0;
        job.request.edge_weeds=false;
        job.occupied.push_back({8.0,12.0,16.0,9.0,.61});
        job.road_widths.emplace(1U,4.0);
        const std::array<parcel_ground::Point,4> polygon{{{-25.0,10.0},{-12.0,10.0},{-12.0,25.0},{-25.0,25.0}}};
        job.surfaces.reserve_polygon(polygon);
        job.x=3; job.z=4; job.key[0]=7;
        auto synchronous_request=job.request;
        synchronous_request.road_half_width=[&job](auto id) {
            const auto found=job.road_widths.find(id);
            return found==job.road_widths.end() ? 0.0 : found->second;
        };
        synchronous_request.additional_exclusion=[&job](double x,double z) { return job.surfaces.contains(x,z); };
        NearGrassMetrics expected_metrics;
        const auto expected=build_near_grass(*terrain,*roads,job.occupied,job.seed,synchronous_request,&expected_metrics);
        if (expected.tufts.empty() || !expected_metrics.road_rejected || !expected_metrics.parcel_rejected ||
            !expected_metrics.additional_rejected) throw std::runtime_error("exclusions were not exercised");
        NearGrassWorker worker;
        worker.submit(std::move(job));
        terrain.reset(); roads.reset(); mutable_roads.reset();
        if (!worker.busy()) throw std::runtime_error("submitted job not retained");
        bool rejected=false;
        try { worker.submit({}); } catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("overlapping job was accepted");
        std::optional<NearGrassCompleted> result;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!(result=worker.poll()) && std::chrono::steady_clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (!result || worker.busy()) throw std::runtime_error("worker did not complete");
        std::array<std::uint64_t,13U> key{}; key[0]=7;
        if (!result->matches(3,4,key) || result->matches(4,4,key))
            throw std::runtime_error("camera identity was not preserved");
        ++key[0];
        if (result->matches(3,4,key)) throw std::runtime_error("stale content was accepted");
        if (result->grass.tufts.size()!=expected.tufts.size() ||
            result->grass.mesh.indices!=expected.mesh.indices ||
            result->grass.mesh.structural_values!=expected.mesh.structural_values ||
            result->grass.mesh.vertices.size()!=expected.mesh.vertices.size() ||
            result->metrics.tufts!=expected_metrics.tufts ||
            result->metrics.road_rejected!=expected_metrics.road_rejected ||
            result->metrics.parcel_rejected!=expected_metrics.parcel_rejected ||
            result->metrics.additional_rejected!=expected_metrics.additional_rejected)
            throw std::runtime_error("worker result differs from synchronous geometry or exclusions");
        for (std::size_t i=0;i<expected.mesh.vertices.size();++i) {
            const auto& actual=result->grass.mesh.vertices[i];
            const auto& wanted=expected.mesh.vertices[i];
            if (!std::equal(std::begin(actual.position),std::end(actual.position),std::begin(wanted.position)) ||
                !std::equal(std::begin(actual.color),std::end(actual.color),std::begin(wanted.color)) ||
                !std::equal(std::begin(actual.road_coordinates),std::end(actual.road_coordinates),std::begin(wanted.road_coordinates)) ||
                actual.road_profile!=wanted.road_profile || actual.road_flags!=wanted.road_flags ||
                actual.asset_material!=wanted.asset_material)
                throw std::runtime_error("worker vertex differs from synchronous geometry");
        }
        std::cout << "near grass worker ownership, stale identity and geometry passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
