#include "engine/assets/runtime_asset.h"

#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void print_usage() {
    std::cout << "Usage: metroplex_asset_compiler <source-file> [output-file]\n"
                 "       metroplex_asset_compiler --inspect <runtime-asset>\n";
}
}

int main(int argc, char** argv) {
    using namespace metroplex::assets;
    if (argc < 2) {
        print_usage();
        return 2;
    }
    try {
        if (std::string(argv[1]) == "--inspect") {
            if (argc < 3) { print_usage(); return 2; }
            const auto asset = read_runtime_asset(argv[2]);
            std::cout << "magic=MPLX version=" << asset.header.version
                      << " type=" << asset.header.type
                      << " payload_size=" << asset.header.payload_size << '\n';
            return 0;
        }

        const std::filesystem::path source = argv[1];
        const std::filesystem::path output = argc >= 3
            ? std::filesystem::path(argv[2])
            : std::filesystem::path("assets") / (source.stem().wstring() + L".masset");
        std::ifstream stream(source, std::ios::binary | std::ios::ate);
        if (!stream) throw std::runtime_error("failed to open source asset: " + source.string());
        const auto size = stream.tellg();
        if (size < 0) throw std::runtime_error("failed to determine source asset size");
        stream.seekg(0);
        std::vector<std::byte> payload(static_cast<std::size_t>(size));
        stream.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        write_runtime_asset(output, infer_asset_type(source), std::span<const std::byte>(payload));
        const auto result = read_runtime_asset(output);
        std::cout << "compiled " << source.string() << " -> " << output.string()
                  << " (version " << result.header.version << ", payload " << result.header.payload_size << " bytes)\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "asset compiler error: " << error.what() << '\n';
        return 1;
    }
}
