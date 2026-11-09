#include "engine/assets/asset_builder.h"
#include "engine/assets/asset_command.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/assets/procgen/procgen_contract.h"
#include "engine/graphics/asset_preview.h"
#include "tools/asset_cli/export_builtin.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

namespace {

constexpr std::size_t maximum_command_bytes = 1024U * 1024U;

void usage() {
    std::cerr <<
        "Usage:\n"
        "  metroplex_asset_cli apply <commands.json|-> <output.massetproj>"
        " [--input <project.massetproj>] [--asset-root <assets>]\n"
        "  metroplex_asset_cli validate <project.massetproj> [--asset-root <assets>]\n"
        "  metroplex_asset_cli build <project.massetproj> <publish-root>"
        " [--asset-root <assets>]\n"
        "  metroplex_asset_cli inspect <project.massetproj>\n"
        "  metroplex_asset_cli spec [--site-report=<out.jsonl>] <spec.json>...\n"
        "  metroplex_asset_cli export-builtin <index> <output.massetproj>\n";
}

std::string json_escape(std::string_view input) {
    std::string output;
    output.reserve(input.size() + 8U);
    for (const unsigned char character : input) {
        if (character == '"') output += "\\\"";
        else if (character == '\\') output += "\\\\";
        else if (character == '\b') output += "\\b";
        else if (character == '\f') output += "\\f";
        else if (character == '\n') output += "\\n";
        else if (character == '\r') output += "\\r";
        else if (character == '\t') output += "\\t";
        else if (character < 0x20U) {
            constexpr char digits[] = "0123456789abcdef";
            output += "\\u00";
            output.push_back(digits[character >> 4U]);
            output.push_back(digits[character & 0x0fU]);
        } else output.push_back(static_cast<char>(character));
    }
    return output;
}

void print_error(std::string_view error) {
    std::cerr << "{\"ok\":false,\"error\":\"" << json_escape(error) << "\"}\n";
}

bool project_extension(const std::filesystem::path& path) {
    return path.extension() == L".massetproj";
}

bool read_bounded(std::istream& input, std::string& output, std::string& error) {
    output.clear();
    char buffer[16384];
    while (input) {
        input.read(buffer, static_cast<std::streamsize>(sizeof(buffer)));
        const auto count = input.gcount();
        if (count > 0) {
            if (output.size() + static_cast<std::size_t>(count) > maximum_command_bytes) {
                error = "command JSON exceeds 1 MiB";
                return false;
            }
            output.append(buffer, static_cast<std::size_t>(count));
        }
    }
    if (!input.eof()) { error = "failed to read command JSON"; return false; }
    return true;
}

bool read_commands(const std::string& source, std::string& output, std::string& error) {
    if (source == "-") return read_bounded(std::cin, output, error);
    std::ifstream input(source, std::ios::binary);
    if (!input) { error = "failed to open command JSON"; return false; }
    return read_bounded(input, output, error);
}

struct Options {
    std::optional<std::filesystem::path> input;
    std::optional<std::filesystem::path> asset_root;
};

bool parse_options(int argc, char** argv, int first, Options& options, std::string& error) {
    for (int index = first; index < argc; ++index) {
        const std::string option = argv[index];
        if ((option == "--input" || option == "--asset-root") && index + 1 < argc) {
            auto& target = option == "--input" ? options.input : options.asset_root;
            if (target.has_value()) { error = "duplicate option: " + option; return false; }
            target = std::filesystem::path(argv[++index]);
        } else { error = "unknown or incomplete option: " + option; return false; }
    }
    return true;
}

bool validate_for_cli(const metroplex::assets::AssetDocument& document,
    const std::optional<std::filesystem::path>& asset_root, std::string& error,
    std::size_t* vertices = nullptr, std::size_t* triangles = nullptr) {
    if (!metroplex::assets::validate(document, &error)) return false;
    if (!asset_root.has_value()) return true;
    metroplex::graphics::RoadRenderMesh mesh;
    if (!metroplex::graphics::build_asset_preview_mesh(*asset_root, document, mesh, &error)) return false;
    if (vertices != nullptr) *vertices = mesh.vertices.size();
    if (triangles != nullptr) *triangles = mesh.indices.size() / 3U;
    return true;
}

std::uint64_t instance_count(const metroplex::assets::AssetDocument& document) {
    std::uint64_t total = 0U;
    for (const auto& object : document.objects) {
        std::uint64_t count = 1U;
        for (const auto axis : object.array_count) count *= axis;
        total += count;
    }
    return total;
}

void print_summary(std::string_view operation, const std::filesystem::path& project,
    const metroplex::assets::AssetDocument& document, std::size_t commands,
    std::optional<std::size_t> vertices = std::nullopt,
    std::optional<std::size_t> triangles = std::nullopt) {
    std::cout << "{\"ok\":true,\"operation\":\"" << operation
        << "\",\"project\":\"" << json_escape(project.generic_string())
        << "\",\"id\":\"" << metroplex::assets::to_string(document.id)
        << "\",\"name\":\"" << json_escape(document.name)
        << "\",\"commands\":" << commands
        << ",\"materials\":" << document.materials.size()
        << ",\"objects\":" << document.objects.size()
        << ",\"instances\":" << instance_count(document);
    if (vertices.has_value()) std::cout << ",\"vertices\":" << *vertices;
    if (triangles.has_value()) std::cout << ",\"triangles\":" << *triangles;
    std::cout << "}\n";
}

int apply(int argc, char** argv) {
    if (argc < 4) { usage(); return 2; }
    const std::filesystem::path output = argv[3];
    if (!project_extension(output)) { print_error("output must use .massetproj"); return 2; }
    Options options;
    std::string error;
    if (!parse_options(argc, argv, 4, options, error)) { print_error(error); return 2; }
    metroplex::assets::AssetDocument document;
    if (options.input.has_value()) {
        if (!project_extension(*options.input) ||
            !metroplex::assets::load_document(*options.input, document, &error)) {
            print_error(error.empty() ? "invalid input project" : error);
            return 1;
        }
    }
    std::string commands;
    if (!read_commands(argv[2], commands, error)) { print_error(error); return 1; }
    metroplex::assets::AssetCommandReport report;
    if (!metroplex::assets::apply_asset_command_json(commands, document, &report, &error)) {
        print_error(error); return 1;
    }
    std::size_t vertices = 0U, triangles = 0U;
    if (!validate_for_cli(document, options.asset_root, error, &vertices, &triangles)) {
        print_error(error); return 1;
    }
    std::error_code directory_error;
    const auto parent = output.parent_path();
    if (!parent.empty() && !std::filesystem::create_directories(parent, directory_error) && directory_error) {
        print_error(directory_error.message()); return 1;
    }
    if (!metroplex::assets::save_document(output, document, &error)) { print_error(error); return 1; }
    print_summary("apply", output, document, report.commands_applied,
        options.asset_root.has_value() ? std::optional<std::size_t>(vertices) : std::nullopt,
        options.asset_root.has_value() ? std::optional<std::size_t>(triangles) : std::nullopt);
    return 0;
}

int validate_project(int argc, char** argv) {
    if (argc < 3) { usage(); return 2; }
    Options options;
    std::string error;
    if (!parse_options(argc, argv, 3, options, error) || options.input.has_value()) {
        print_error(error.empty() ? "validate does not accept --input" : error); return 2;
    }
    const std::filesystem::path project = argv[2];
    metroplex::assets::AssetDocument document;
    if (!project_extension(project) || !metroplex::assets::load_document(project, document, &error)) {
        print_error(error.empty() ? "invalid project" : error); return 1;
    }
    std::size_t vertices = 0U, triangles = 0U;
    if (!validate_for_cli(document, options.asset_root, error, &vertices, &triangles)) {
        print_error(error); return 1;
    }
    print_summary("validate", project, document, 0U,
        options.asset_root.has_value() ? std::optional<std::size_t>(vertices) : std::nullopt,
        options.asset_root.has_value() ? std::optional<std::size_t>(triangles) : std::nullopt);
    return 0;
}

int build(int argc, char** argv) {
    if (argc < 4) { usage(); return 2; }
    Options options;
    std::string error;
    if (!parse_options(argc, argv, 4, options, error) || options.input.has_value()) {
        print_error(error.empty() ? "build does not accept --input" : error); return 2;
    }
    const std::filesystem::path project = argv[2];
    const std::filesystem::path publish_root = argv[3];
    metroplex::assets::AssetDocument document;
    if (!project_extension(project) || !metroplex::assets::load_document(project, document, &error) ||
        !validate_for_cli(document, options.asset_root, error)) {
        print_error(error.empty() ? "invalid project" : error); return 1;
    }
    metroplex::assets::PublishedAssetCatalog catalog;
    if (!catalog.load_directory(publish_root, &error)) { print_error(error); return 1; }
    metroplex::assets::AssetRevision revision;
    if (!catalog.publish(document, publish_root, revision, &error)) { print_error(error); return 1; }
    const auto runtime = publish_root / "published" /
        (metroplex::assets::to_string(revision.id) + "-" + std::to_string(revision.revision) + ".mplxasset");
    std::cout << "{\"ok\":true,\"operation\":\"build\",\"project\":\""
        << json_escape(project.generic_string()) << "\",\"runtime\":\""
        << json_escape(runtime.generic_string()) << "\",\"id\":\""
        << metroplex::assets::to_string(revision.id) << "\",\"revision\":"
        << revision.revision << "}\n";
    return 0;
}

int export_builtin(int argc, char** argv) {
    if (argc != 4) { usage(); return 2; }
    const std::filesystem::path output = argv[3];
    if (!project_extension(output)) {
        print_error("output must use .massetproj"); return 2;
    }
    std::size_t index = 0U;
    const std::string index_text = argv[2];
    const auto parsed = std::from_chars(index_text.data(),
        index_text.data() + index_text.size(), index);
    if (parsed.ec != std::errc{} || parsed.ptr != index_text.data() + index_text.size()) {
        print_error("built-in index must be a nonnegative integer"); return 2;
    }
    metroplex::assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    const auto document = metroplex::asset_cli::editable_builtin(catalog, index);
    if (!document) { print_error("built-in index is out of range"); return 2; }
    std::string error;
    if (!metroplex::assets::validate(*document, &error)) {
        print_error(error); return 1;
    }
    std::error_code filesystem_error;
    if (std::filesystem::exists(output, filesystem_error)) {
        print_error("output project already exists"); return 1;
    }
    if (filesystem_error) { print_error(filesystem_error.message()); return 1; }
    const auto parent = output.parent_path();
    if (!parent.empty() && !std::filesystem::create_directories(parent, filesystem_error) &&
        filesystem_error) {
        print_error(filesystem_error.message()); return 1;
    }
    if (!metroplex::assets::save_document(output, *document, &error)) {
        print_error(error); return 1;
    }
    std::cout << "{\"ok\":true,\"operation\":\"export-builtin\",\"builtin_index\":"
        << index << ",\"builtin_id\":\""
        << metroplex::assets::to_string(catalog.assets()[index].revision.id)
        << "\",\"project\":\"" << json_escape(output.generic_string())
        << "\",\"id\":\"" << metroplex::assets::to_string(document->id)
        << "\",\"name\":\"" << json_escape(document->name)
        << "\",\"provenance\":\"" << json_escape(document->provenance)
        << "\",\"appearances\":" << document->appearances.size() << "}\n";
    return 0;
}

const char* type_name(metroplex::assets::AssetBuilderType type) {
    using metroplex::assets::AssetBuilderType;
    switch (type) {
    case AssetBuilderType::Building: return "building";
    case AssetBuilderType::StationComponent: return "station_component";
    case AssetBuilderType::Prop: return "prop";
    case AssetBuilderType::Vehicle: return "vehicle";
    case AssetBuilderType::Infrastructure: return "infrastructure";
    }
    return "unknown";
}

const char* kind_name(metroplex::assets::AssetObjectKind kind) {
    using metroplex::assets::AssetObjectKind;
    switch (kind) {
    case AssetObjectKind::Box: return "box";
    case AssetObjectKind::Plane: return "plane";
    case AssetObjectKind::Cylinder: return "cylinder";
    case AssetObjectKind::ImportedMesh: return "imported_mesh";
    }
    return "unknown";
}

const char* growable_use_name(metroplex::assets::GrowableBuildingUse use) {
    using metroplex::assets::GrowableBuildingUse;
    switch (use) {
    case GrowableBuildingUse::Residential: return "residential";
    case GrowableBuildingUse::Commercial: return "commercial";
    case GrowableBuildingUse::Industrial: return "industrial";
    case GrowableBuildingUse::Office: return "office";
    case GrowableBuildingUse::None: return "none";
    }
    return "none";
}

const char* growable_density_name(metroplex::assets::GrowableBuildingDensity density) {
    using metroplex::assets::GrowableBuildingDensity;
    switch (density) {
    case GrowableBuildingDensity::Low: return "low";
    case GrowableBuildingDensity::Medium: return "medium";
    case GrowableBuildingDensity::High: return "high";
    case GrowableBuildingDensity::Unspecified: return "unspecified";
    }
    return "unspecified";
}

int inspect(int argc, char** argv) {
    if (argc != 3) { usage(); return 2; }
    const std::filesystem::path project = argv[2];
    metroplex::assets::AssetDocument document;
    std::string error;
    if (!project_extension(project) || !metroplex::assets::load_document(project, document, &error)) {
        print_error(error.empty() ? "invalid project" : error); return 1;
    }
    std::cout << "{\"ok\":true,\"operation\":\"inspect\",\"id\":\""
        << metroplex::assets::to_string(document.id) << "\",\"name\":\""
        << json_escape(document.name) << "\",\"asset_type\":\""
        << type_name(document.asset_type) << "\",\"growable\":{\"enabled\":"
        << (document.growable.enabled ? "true" : "false") << ",\"use\":\""
        << growable_use_name(document.growable.use) << "\",\"density\":\""
        << growable_density_name(document.growable.density) << "\",\"level\":"
        << static_cast<unsigned>(document.growable.level) << ",\"footprint\":["
        << document.growable.footprint_width << ',' << document.growable.footprint_depth
        << "],\"road_frontage\":" << document.growable.road_frontage
        << ",\"scale_range\":[" << document.growable.minimum_scale << ','
        << document.growable.maximum_scale << "],\"theme\":\""
        << json_escape(document.growable.theme) << "\"},\"materials\":[";
    for (std::size_t index = 0U; index < document.materials.size(); ++index) {
        if (index != 0U) std::cout << ',';
        std::cout << "{\"name\":\"" << json_escape(document.materials[index].name)
            << "\",\"texture\":\"" << json_escape(document.materials[index].texture)
            << "\",\"alpha_mode\":\""
            << (document.materials[index].alpha_mode == metroplex::assets::AssetAlphaMode::Mask ?
                "mask" : "opaque") << "\",\"alpha_cutoff\":"
            << document.materials[index].alpha_cutoff << ",\"double_sided\":"
            << (document.materials[index].double_sided ? "true" : "false") << '}';
    }
    std::cout << "],\"appearances\":[";
    for (std::size_t index = 0U; index < document.appearances.size(); ++index) {
        if (index != 0U) std::cout << ',';
        const auto& appearance = document.appearances[index];
        std::cout << "{\"id\":\"" << json_escape(appearance.id)
            << "\",\"name\":\"" << json_escape(appearance.name)
            << "\",\"weight\":" << appearance.weight << ",\"slots\":[";
        for (std::size_t slot = 0U; slot < appearance.overrides.size(); ++slot) {
            if (slot != 0U) std::cout << ',';
            std::cout << appearance.overrides[slot].slot;
        }
        std::cout << "]}";
    }
    std::cout << "],\"provenance\":\"" << json_escape(document.provenance)
        << "\",\"objects\":[";
    for (std::size_t index = 0U; index < document.objects.size(); ++index) {
        if (index != 0U) std::cout << ',';
        const auto& object = document.objects[index];
        std::cout << "{\"id\":" << object.id << ",\"name\":\""
            << json_escape(object.name) << "\",\"kind\":\"" << kind_name(object.kind) << "\"}";
    }
    std::cout << "]}\n";
    return 0;
}

const char* boundary_name(metroplex::assets::procgen::SiteBoundary value) {
    using B = metroplex::assets::procgen::SiteBoundary;
    switch (value) { case B::Auto: return "auto"; case B::None: return "none";
    case B::CbDecorative: return "cb-decorative"; case B::SlatAluminium: return "slat-aluminium";
    case B::Hedge: return "hedge"; case B::WeldedMesh: return "welded-mesh"; }
    return "unknown";
}

// Validates and generates procgen building specs so spec authors get the
// same errors the game would report, without launching the game.
int check_specs(int argc, char** argv) {
    if (argc < 3) { usage(); return 2; }
    namespace pg = metroplex::assets::procgen;
    std::ofstream report;
    std::vector<std::filesystem::path> paths;
    for (int i=2; i<argc; ++i) {
        const std::string arg=argv[i];
        if (arg.rfind("--site-report=",0)==0) {
            if (report.is_open() || arg.size()==14) { std::cerr << "invalid or duplicate --site-report\n"; return 2; }
            report.open(arg.substr(14),std::ios::binary);
            if (!report) { std::cerr << "cannot open site report\n"; return 2; }
        } else if (arg.rfind("--",0)==0) { std::cerr << "unknown option: " << arg << "\n"; return 2; }
        else paths.emplace_back(arg);
    }
    if (paths.empty()) { usage(); return 2; }
    int failures = 0;
    std::cout << "{\"ok\":";
    std::ostringstream body;
    for (std::size_t index = 0; index < paths.size(); ++index) {
        const auto& path = paths[index];
        std::ifstream input(path, std::ios::binary);
        std::ostringstream text; text << input.rdbuf();
        pg::BuildingSpec spec; std::vector<pg::ValidationIssue> issues;
        bool good = input.good() || input.eof();
        if (!good) issues.push_back({"", "cannot read file"});
        else { good = pg::parse_building_spec(text.str(), spec, issues);
            good = good && pg::validate_building_spec(spec, issues); }
        std::size_t objects = 0, instances = 0, materials = 0;
        float min_x = 0, max_x = 0, min_z = 0, max_z = 0, max_y = 0;
        std::string error;
        if (good) {
            bool first = true;
            try {
            for (unsigned variant = 0; variant < spec.variants_count; ++variant) {
            const auto& resolved = variant == 0 ? spec : spec.resolved_variants.at(variant - 1U);
            pg::SiteDiagnostics diag;
            const auto document = pg::generate_building(resolved, report.is_open() ? &diag : nullptr);
            if (report.is_open()) {
                std::size_t site_objects=0, document_instances=0, leaf_instances=0, hedge_cores=0, hedge_crowns=0; bool lot_plate=false;
                for (const auto& o:document.objects) {
                    const auto object_instances=std::size_t(o.array_count[0])*o.array_count[1]*o.array_count[2];
                    document_instances+=object_instances;
                    if (o.name.find("C detail foliage spray")!=std::string::npos) leaf_instances+=object_instances;
                    if (o.name.find("hedge core")!=std::string::npos && o.name.find("[cond<2]")!=std::string::npos) ++hedge_cores;
                    if (o.name.find("hedge crown")!=std::string::npos && o.name.find("[cond<2]")!=std::string::npos) ++hedge_crowns;
                    auto name=o.name;
                    while (!name.empty() && name.front()=='[') { const auto end=name.find(']'); if (end==std::string::npos) break; name.erase(0,end+1); while (!name.empty() && name.front()==' ') name.erase(0,1); }
                    const auto detail=name.find("C detail ");
                    if (detail!=std::string::npos) name=name.substr(detail+9);
                    if (name.rfind("site ",0)==0 || name.rfind("gate ",0)==0 ||
                        name.rfind("ground ",0)==0 || name.rfind("weed ",0)==0) ++site_objects;
                }
                for (const auto& surface:diag.surfaces) if (surface.name.find("lot gravel")!=std::string::npos && !(resolved.site==pg::SiteKind::Landscaped && (resolved.use==pg::Use::Commercial || resolved.use==pg::Use::Office))) lot_plate=true;
                report << "{\"spec_id\":\"" << json_escape(spec.id) << "\",\"shape_variant\":" << variant
                    << ",\"use\":\"" << growable_use_name(document.growable.use) << "\",\"density\":\"" << growable_density_name(document.growable.density)
                    << "\",\"lot_width\":" << resolved.lot_width << ",\"lot_depth\":" << resolved.lot_depth << ",\"frontage\":" << resolved.frontage
                    << ",\"site.kind\":\"" << (resolved.site==pg::SiteKind::Landscaped ? "landscaped" : "default") << "\",\"boundary_resolved\":";
                if (diag.early_return) report << "null"; else report << "\"" << boundary_name(diag.boundary) << "\"";
                report << ",\"append_site_early_return\":";
                if (diag.early_return) report << "\"" << diag.early_return << "\""; else report << "null";
                report << ",\"gap\":"; if (diag.gap_known) report << diag.gap; else report << "null";
                report << ",\"site_objects\":" << site_objects << ",\"lot_plate\":" << (lot_plate?"true":"false")
                    << ",\"object_count\":" << document.objects.size() << ",\"instance_count\":" << document_instances << ",\"hedge_leaf_instances\":" << leaf_instances << ",\"hedge_cores\":" << hedge_cores << ",\"hedge_crowns\":" << hedge_crowns << ",\"fence\":" << (diag.fence?"true":"false")
                    << ",\"gate\":\"" << (diag.gate==pg::SiteGate::Left?"left":diag.gate==pg::SiteGate::Centre?"centre":diag.gate==pg::SiteGate::Right?"right":"auto")
                    << "\",\"gate_x\":" << diag.gate_x << ",\"parking\":" << (diag.parking?"true":"false") << ",\"carport\":" << (diag.carport?"true":"false") << ",\"budget_omissions\":[";
                for (std::size_t j=0;j<diag.budget_omissions.size();++j) { if(j) report << ','; report << "\"" << json_escape(diag.budget_omissions[j]) << "\""; }
                report << "],\"surfaces\":[";
                for (std::size_t j=0;j<diag.surfaces.size();++j) { const auto& a=diag.surfaces[j]; if(j) report << ',';
                    report << "{\"name\":\"" << json_escape(a.name) << "\",\"width\":" << a.width << ",\"depth\":" << a.depth << ",\"count\":" << a.count << ",\"area_ratio\":" << a.area_ratio << '}'; }
                report << "]}\n";
                if (!report) throw std::runtime_error("cannot write site report");
            }
            objects += document.objects.size(); materials += document.materials.size();
            for (const auto& object : document.objects) {
                instances += std::size_t(object.array_count[0]) * object.array_count[1] * object.array_count[2];
                const float hx = object.dimensions[0] * .5F, hz = object.dimensions[2] * .5F;
                const float x0 = object.position[0] - hx, x1 = object.position[0] + hx +
                    object.array_spacing[0] * float(object.array_count[0] - 1U);
                const float z0 = object.position[2] - hz, z1 = object.position[2] + hz +
                    object.array_spacing[2] * float(object.array_count[2] - 1U);
                const float y1 = object.position[1] + object.dimensions[1] * .5F +
                    object.array_spacing[1] * float(object.array_count[1] - 1U);
                if (first) { min_x = x0; max_x = x1; min_z = z0; max_z = z1; max_y = y1; first = false; }
                min_x = std::min(min_x, x0); max_x = std::max(max_x, x1);
                min_z = std::min(min_z, z0); max_z = std::max(max_z, z1); max_y = std::max(max_y, y1);
            }
            if (!metroplex::assets::validate(document, &error)) { good = false; issues.push_back({"document", error}); }
            }
            } catch (const std::exception& e) { good = false; issues.push_back({"document", e.what()}); }
        }
        if (!good) ++failures;
        if (index > 0) body << ",";
        body << "{\"file\":\"" << json_escape(path.generic_string()) << "\",\"ok\":" << (good ? "true" : "false");
        if (good) body << ",\"id\":\"" << json_escape(spec.id) << "\",\"variants_count\":" << spec.variants_count << ",\"objects\":" << objects
            << ",\"instances\":" << instances << ",\"materials\":" << materials
            << ",\"bounds\":[" << min_x << "," << max_x << "," << min_z << "," << max_z << "," << max_y << "]";
        body << ",\"issues\":[";
        for (std::size_t i = 0; i < issues.size(); ++i) {
            if (i) body << ",";
            body << "{\"path\":\"" << json_escape(issues[i].path) << "\",\"message\":\"" << json_escape(issues[i].message) << "\"}";
        }
        body << "]}";
    }
    std::cout << (failures == 0 ? "true" : "false") << ",\"specs\":[" << body.str() << "]}\n";
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { usage(); return 2; }
    try {
        const std::string operation = argv[1];
        if (operation == "apply") return apply(argc, argv);
        if (operation == "validate") return validate_project(argc, argv);
        if (operation == "build") return build(argc, argv);
        if (operation == "inspect") return inspect(argc, argv);
        if (operation == "export-builtin") return export_builtin(argc, argv);
        if (operation == "spec") return check_specs(argc, argv);
        usage();
        return 2;
    } catch (const std::exception& exception) {
        print_error(exception.what());
        return 1;
    }
}
