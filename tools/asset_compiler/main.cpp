#include "engine/assets/runtime_asset.h"
#include "tools/asset_compiler/ui_icon_compiler.h"

#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void print_usage() {
    std::cout << "Usage: metroplex_asset_compiler <source-file> [output-file]\n"
                 "       metroplex_asset_compiler --inspect <runtime-asset>\n"
                 "       metroplex_asset_compiler --compile-ui-icons <manifest.inc> <source-root> <output.masset>\n"
                 "       metroplex_asset_compiler --verify-ui-icons <manifest.inc> <source-root> <existing.masset>\n"
                 "       metroplex_asset_compiler --inspect-ui-icons <runtime-asset>\n"
                 "       metroplex_asset_compiler --export-web-ui-icons <runtime-asset> <output.png> <output.js>\n";
}

void print_ui_icon_report(const metroplex::tools::ui_icons::UiIconCompileReport& report) {
    std::cout << "icons=" << report.icon_count
              << " entries=" << report.entry_count
              << " atlas=" << report.atlas_width << 'x' << report.atlas_height
              << " pages=" << report.page_count
              << " pixel_bytes=" << report.pixel_bytes
              << " asset_bytes=" << report.asset_bytes
              << " content_hash=" << report.content_hash << '\n';
}
}

int main(int argc, char** argv) {
    using namespace metroplex::assets;
    if (argc < 2) {
        print_usage();
        return 2;
    }
    try {
        const std::string command = argv[1];
        if (command == "--compile-ui-icons" || command == "--verify-ui-icons") {
            if (argc != 5) { print_usage(); return 2; }
            metroplex::tools::ui_icons::UiIconCompileReport report{};
            std::string error;
            const bool success = command == "--compile-ui-icons" ?
                metroplex::tools::ui_icons::compile_ui_icon_asset(argv[2], argv[3], argv[4], &report, &error) :
                metroplex::tools::ui_icons::verify_ui_icon_asset(argv[2], argv[3], argv[4], &report, &error);
            if (!success) throw std::runtime_error(error.empty() ? "UI icon asset operation failed" : error);
            std::cout << (command == "--compile-ui-icons" ? "compiled UI icon atlas " : "verified UI icon atlas ")
                      << argv[4] << '\n';
            print_ui_icon_report(report);
            return 0;
        }
        if (command == "--inspect-ui-icons") {
            if (argc != 3) { print_usage(); return 2; }
            metroplex::tools::ui_icons::UiIconCompileReport report{};
            std::string error;
            if (!metroplex::tools::ui_icons::inspect_ui_icon_asset(argv[2], &report, &error)) {
                throw std::runtime_error(error.empty() ? "UI icon atlas inspection failed" : error);
            }
            print_ui_icon_report(report);
            return 0;
        }
        if (command == "--export-web-ui-icons") {
            if (argc != 5) { print_usage(); return 2; }
            std::string error;
            if (!metroplex::tools::ui_icons::export_web_ui_icon_assets(argv[2], argv[3], argv[4], &error)) {
                throw std::runtime_error(error.empty() ? "Web UI icon export failed" : error);
            }
            std::cout << "exported Web UI icon atlas " << argv[3]
                      << " and metadata " << argv[4] << '\n';
            return 0;
        }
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
