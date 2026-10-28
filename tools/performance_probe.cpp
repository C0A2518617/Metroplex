#include "engine/shipping/city_save.h"
#include "engine/terrain/terrain_heightfield.h"
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) { return std::chrono::duration<double,std::milli>(Clock::now()-start).count(); }
std::string json_string(const std::string& text) {
    std::ostringstream out; out << '"';
    for (unsigned char c : text) {
        if (c=='"' || c=='\\') out << '\\' << static_cast<char>(c);
        else if (c<0x20) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(c) << std::dec;
        else out << static_cast<char>(c);
    }
    return out.str()+'"';
}
std::string session_bytes(const metroplex::shipping::CitySaveState& state,
                          const metroplex::game::SaveMetadata& metadata, const fs::path& temporary) {
    std::string error;
#ifdef METROPLEX_PROBE_LEGACY
    if (!metroplex::game::save_game_session(temporary,state.session,&error,metadata)) throw std::runtime_error(error);
    std::ifstream stream(temporary,std::ios::binary);
    if (!stream) throw std::runtime_error("cannot read temporary session");
    const std::string bytes((std::istreambuf_iterator<char>(stream)),std::istreambuf_iterator<char>());
    stream.close(); fs::remove(temporary); return bytes;
#else
    (void)temporary;
    std::ostringstream stream(std::ios::binary);
    if (!metroplex::game::save_game_session(stream,state.session,&error,metadata)) throw std::runtime_error(error);
    return stream.str();
#endif
}
std::array<float,4> samples(const metroplex::terrain::TerrainHeightfield& terrain) {
    return {terrain.sample_generated_height(0,0),terrain.sample_generated_height(127,359),
        terrain.sample_generated_height(-401,928),terrain.sample_generated_height(2048,-1024)};
}
void natural_probe(std::ostream& out) {
    using namespace metroplex::terrain;
    constexpr std::array<std::uint64_t,3> seeds{0x4D4554524F504C58ULL,0x4D4554524F504C59ULL,0x4D4554524F504C5AULL};
    out << "\"natural\":[";
    for (std::size_t i=0;i<seeds.size();++i) {
        TerrainConfig cfg{}; cfg.fixture=TerrainFixture::Natural;
        cfg.generator_version=terrain_generator_natural_version; cfg.seed=seeds[i];
        auto start=Clock::now(); auto cold=std::make_shared<const TerrainHeightfield>(cfg); const auto cold_ms=elapsed(start);
        const auto first=samples(*cold);
        start=Clock::now(); auto cached=std::make_shared<const TerrainHeightfield>(cfg); const auto hit_ms=elapsed(start);
        if (first!=samples(*cached)) throw std::runtime_error("natural cache samples differ");
        if (i) out << ',';
        out << "{\"seed\":" << seeds[i] << ",\"cold_ms\":" << cold_ms << ",\"cache_hit_ms\":" << hit_ms << ",\"samples\":[";
        for (std::size_t j=0;j<first.size();++j) { if (j) out << ','; if (!std::isfinite(first[j])) throw std::runtime_error("nonfinite terrain sample"); out << first[j]; }
        out << "]}";
    }
    out << "],";
    // A fresh seed requested concurrently exercises same-key single flight.
    TerrainConfig cfg{}; cfg.fixture=TerrainFixture::Natural; cfg.generator_version=terrain_generator_natural_version;
    cfg.seed=0x4D4554524F504C5BULL;
    constexpr std::size_t count=4;
    std::promise<void> release; const auto gate=release.get_future().share();
    std::array<std::future<std::shared_ptr<const TerrainHeightfield>>,count> futures;
    try {
        for (auto& future : futures) future=std::async(std::launch::async,[gate,cfg] { gate.wait(); return std::make_shared<const TerrainHeightfield>(cfg); });
    } catch (...) { release.set_value(); throw; }
    const auto start=Clock::now(); release.set_value();
    std::array<std::shared_ptr<const TerrainHeightfield>,count> concurrent;
    for (std::size_t i=0;i<count;++i) concurrent[i]=futures[i].get();
    const auto concurrent_ms=elapsed(start); const auto reference=samples(*concurrent[0]);
    for (const auto& terrain : concurrent) if (samples(*terrain)!=reference) throw std::runtime_error("concurrent natural samples differ");
    out << "\"singleflight\":{\"seed\":" << cfg.seed << ",\"threads\":" << count << ",\"wall_ms\":" << concurrent_ms << ",\"samples_match\":true},";
    for (auto& terrain : concurrent) terrain.reset();
    std::promise<void> separate_release; const auto separate_gate=separate_release.get_future().share();
    try {
        for (std::size_t i=0;i<count;++i) {
            auto separate=cfg; separate.seed+=1U+i;
            futures[i]=std::async(std::launch::async,[separate_gate,separate] {
                separate_gate.wait(); return std::make_shared<const TerrainHeightfield>(separate);
            });
        }
    } catch (...) { separate_release.set_value(); throw; }
    const auto separate_start=Clock::now(); separate_release.set_value();
    for (std::size_t i=0;i<count;++i) concurrent[i]=futures[i].get();
    const auto separate_ms=elapsed(separate_start);
    for (const auto& terrain : concurrent) for (const auto height : samples(*terrain))
        if (!std::isfinite(height)) throw std::runtime_error("nonfinite concurrent terrain sample");
    out << "\"distinct_seeds\":{\"threads\":" << count << ",\"first_seed\":" << cfg.seed+1U
        << ",\"wall_ms\":" << separate_ms << "}";
}
void save_probe(std::ostream& out,const fs::path& source,const fs::path& output,std::size_t index) {
    using namespace metroplex;
    if (!fs::is_regular_file(source)) throw std::runtime_error("source save is not a regular file: "+source.string());
    const auto copy=output/("input-"+std::to_string(index)+".mplxsave");
    fs::copy_file(source,copy,fs::copy_options::none);
    const auto source_utf8=source.u8string();
    out << "{\"source\":" << json_string(std::string(source_utf8.begin(),source_utf8.end())) << ",\"runs\":[";
    for (unsigned run=0;run<3;++run) {
        auto city=std::make_unique<shipping::CitySaveState>(); game::SaveMetadata metadata; std::string error;
        const auto load_start=Clock::now();
        if (!shipping::load_city(copy,*city,&error,&metadata)) throw std::runtime_error("load failed: "+error);
        const auto load_ms=elapsed(load_start);
        const auto hash=persistence::authoritative_state_hash(city->world);
        const auto session=session_bytes(*city,metadata,output/"session.tmp");
        const auto destination=output/("roundtrip-"+std::to_string(index)+"-"+std::to_string(run)+".mplxsave");
        const auto save_start=Clock::now();
#ifndef METROPLEX_PROBE_LEGACY
        shipping::CitySaveReport report;
        if (!shipping::save_city(destination,*city,metadata,&error,&report)) throw std::runtime_error("save failed: "+error);
#else
        if (!shipping::save_city(destination,*city,metadata,&error)) throw std::runtime_error("save failed: "+error);
#endif
        const auto save_wall_ms=elapsed(save_start);
        auto restored=std::make_unique<shipping::CitySaveState>(); game::SaveMetadata restored_metadata;
        if (!shipping::load_city(destination,*restored,&error,&restored_metadata)) throw std::runtime_error("roundtrip load failed: "+error);
        if (persistence::authoritative_state_hash(restored->world)!=hash || session_bytes(*restored,restored_metadata,output/"session.tmp")!=session ||
            metadata.product_edition!=restored_metadata.product_edition || metadata.game_mode!=restored_metadata.game_mode ||
            metadata.build_version!=restored_metadata.build_version || metadata.save_version!=restored_metadata.save_version)
            throw std::runtime_error("roundtrip world, session or metadata mismatch");
        if (run) out << ',';
        out << "{\"load_wall_ms\":" << load_ms << ",\"save_wall_ms\":" << save_wall_ms
            << ",\"file_bytes\":" << fs::file_size(destination) << ",\"roundtrip_match\":true";
#ifndef METROPLEX_PROBE_LEGACY
        out << ",\"session_ms\":" << report.session_encode_ms << ",\"world_ms\":" << report.world_encode_ms
            << ",\"flush_ms\":" << report.flush_ms << ",\"validation_ms\":" << report.validation_ms
            << ",\"replacement_ms\":" << report.replacement_ms << ",\"total_ms\":" << report.total_ms
            << ",\"reported_file_bytes\":" << report.file_bytes;
#else
        out << ",\"phase_timings_available\":false";
#endif
        out << '}';
    }
    out << "]}";
}
int wmain(int argc,wchar_t** argv) {
    fs::path output; std::vector<fs::path> saves; bool natural_only=false;
    bool created_output=false;
    try {
        for (int i=1;i<argc;++i) {
            const std::wstring arg=argv[i];
            if (arg==L"--output" && i+1<argc) output=fs::path(argv[++i]);
            else if (arg==L"--save" && i+1<argc) saves.emplace_back(argv[++i]);
            else if (arg==L"--natural-only") natural_only=true;
            else throw std::runtime_error("usage: performance_probe --output NEW_DIR [--save PATH ... | --natural-only]");
        }
        if (output.empty() || !output.is_absolute() || fs::exists(output) || (natural_only ? !saves.empty() : saves.empty()))
            throw std::runtime_error("output must be a new absolute directory; specify saves or --natural-only");
        if (!fs::create_directories(output)) throw std::runtime_error("could not create output directory");
        created_output=true;
        std::ostringstream result; result << std::setprecision(12) << "{\"status\":\"pass\",";
        if (natural_only) natural_probe(result);
        else { result << "\"saves\":["; for(std::size_t i=0;i<saves.size();++i) { if(i)result << ','; save_probe(result,saves[i],output,i); } result << ']'; }
        result << "}\n";
        std::ofstream file(output/"results.json",std::ios::binary); file << result.str(); file.close();
        if (!file) throw std::runtime_error("could not write results");
        return 0;
    } catch (const std::exception& error) {
        if (created_output) {
            std::ofstream failure(output/"failure.json",std::ios::binary);
            failure << "{\"status\":\"failure\",\"error\":" << json_string(error.what()) << "}\n";
        }
        std::cerr << error.what() << '\n'; return 1;
    }
}
