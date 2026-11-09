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
    fs::remove(path);
    fs::remove(directory);
    return 0;
}
