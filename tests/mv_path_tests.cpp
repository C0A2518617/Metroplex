#include "engine/app/mv_path.h"
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    namespace fs = std::filesystem;
    const fs::path directory = "out/mv_path_tests";
    fs::create_directories(directory);
    const fs::path path = directory / "path.json";
    const std::string keys = R"("keys":[{"t":0,"x":1,"z":2,"height":100,"pitch":1,"yaw":0,"target_height":0,"fov":0.7},{"t":3,"x":2,"z":3,"height":100,"pitch":1,"yaw":0,"target_height":0,"fov":0.7}])";
    const auto write = [&](const std::string& content) { std::ofstream stream(path, std::ios::binary); stream << content; };
    write("\xef\xbb\xbf{\"fps\":60,\"output_dir\":\"out/mv/cut01\"," + keys + "}");
    const auto config = metroplex::app::read_mv_path(path);
    if (config.frame_count != 180 || config.keys.size() != 2 || config.keys[0].values[0] != 1) return 1;
    const auto rejects = [&](const std::string& content) {
        write(content);
        try { (void)metroplex::app::read_mv_path(path); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    if (!rejects("{\"fps\":0,\"output_dir\":\"out/mv/cut01\"," + keys + "}")) return 2;
    if (!rejects("{\"output_dir\":\"out/../elsewhere\"," + keys + "}")) return 3;
    if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"keys\":[]}")) return 4;
    const std::string decreasing = R"("keys":[{"t":0,"x":1,"z":2,"height":100,"pitch":1,"yaw":0,"target_height":0,"fov":0.7},{"t":0,"x":2,"z":3,"height":100,"pitch":1,"yaw":0,"target_height":0,"fov":0.7}])";
    if (!rejects("{\"output_dir\":\"out/mv/cut01\"," + decreasing + "}")) return 5;
    using namespace metroplex::app;
    if (config.layer != MvLayer::All || config.background != MvBackground::Scene || config.preview != MvPreview::Off) return 6;
    for (const auto& layer : {"train", "road", "building"}) {
        write("{\"output_dir\":\"out/mv/cut01\",\"layer\":\"" + std::string(layer) + "\"," + keys + "}");
        const auto parsed = read_mv_path(path);
        if (parsed.layer == MvLayer::All || parsed.background != MvBackground::Green) return 7;
    }
    write("{\"output_dir\":\"out/mv/cut01\",\"background\":\"transparent\",\"preview\":\"fast\"," + keys + "}");
    const auto options = read_mv_path(path);
    if (options.background != MvBackground::Transparent || options.preview != MvPreview::Fast) return 8;
    write("{\"output_dir\":\"out/mv/cut01\",\"layer\":\"road\",\"background\":\"scene\",\"preview\":\"fast\"," + keys + "}");
    const auto overrides = read_mv_path(path);
    if (overrides.layer != MvLayer::Road || overrides.background != MvBackground::Scene || overrides.preview != MvPreview::Fast) return 9;
    for (const auto& name : {"layer", "background", "preview"}) {
        if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"" + std::string(name) + "\":\"invalid\"," + keys + "}")) return 10;
        if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"" + std::string(name) + "\":42," + keys + "}")) return 11;
    }
    write("{\"output_dir\":\"out/mv/cut01\",\"build_script\":\"scripts/build_scripts/mv_growth_demo.txt\",\"sim_speed\":1000," + keys + "}");
    const auto growth = read_mv_path(path);
    if (growth.build_script.generic_string() != "scripts/build_scripts/mv_growth_demo.txt" || growth.sim_speed != 1000) return 12;
    if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"build_script\":42," + keys + "}")) return 13;
    if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"sim_speed\":1001," + keys + "}")) return 14;
    if (config.frame_step != 1) return 15;
    write("{\"output_dir\":\"out/mv/cut01\",\"frame_step\":10," + keys + "}");
    if (read_mv_path(path).frame_step != 10) return 16;
    if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"frame_step\":0," + keys + "}")) return 17;
    if (!rejects("{\"output_dir\":\"out/mv/cut01\",\"frame_step\":1.5," + keys + "}")) return 18;
    fs::remove(path);
    fs::remove(directory);
    return 0;
}
