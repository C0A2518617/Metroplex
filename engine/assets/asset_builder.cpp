#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <atomic>
#include <random>
namespace metroplex::assets { namespace { constexpr std::uintmax_t maximum_asset_document_bytes = 16ULL * 1024ULL * 1024ULL; bool bad(const std::string&s){for(unsigned char c:s)if(c<0x20U||c==0x7fU)return true;return false;} std::uint64_t h(std::string_view s,std::uint64_t x=1469598103934665603ULL)noexcept{for(unsigned char c:s){x^=c;x*=1099511628211ULL;}return x;} void add(std::string&s,std::string_view x){s+=x;s+='\n';}
bool same_bits(float a,float b)noexcept{return std::bit_cast<std::uint32_t>(a)==std::bit_cast<std::uint32_t>(b);}
bool same_document(const AssetDocument&a,const AssetDocument&b)noexcept{
    if(a.id!=b.id||a.revision!=b.revision||a.name!=b.name||a.mesh_path!=b.mesh_path||
        a.provenance!=b.provenance||!same_bits(a.transform.size,b.transform.size)||
        !same_bits(a.transform.ground_offset,b.transform.ground_offset)||
        !same_bits(a.transform.orientation_degrees,b.transform.orientation_degrees)||
        a.preview.camera!=b.preview.camera||a.preview.thumbnail!=b.preview.thumbnail||
        a.materials.size()!=b.materials.size())return false;
    for(std::size_t i=0;i<a.materials.size();++i){const auto&x=a.materials[i];const auto&y=b.materials[i];
        if(x.name!=y.name||x.texture!=y.texture||!same_bits(x.reflectivity,y.reflectivity)||
            !same_bits(x.roughness,y.roughness)||!same_bits(x.emission,y.emission))return false;}
    return true;
}
bool material_line_trailing(std::stringstream&stream)noexcept{return stream.rdbuf()->in_avail()!=0;} }
AssetUuid make_test_asset_uuid(std::uint64_t s)noexcept{return AssetUuid{{(std::uint32_t)s,(std::uint32_t)(s>>32),(std::uint32_t)(s*0x9e3779b9U),(std::uint32_t)((s>>17)^0xa5a5a5a5U)}};}
AssetUuid make_asset_uuid() noexcept { static std::atomic<std::uint64_t> sequence{1}; static const std::uint64_t entropy = [] { try { return (std::uint64_t{std::random_device{}()} << 32) ^ std::random_device{}(); } catch (...) { return 0xD1B54A32D192ED03ULL; } }(); const auto value = entropy ^ sequence.fetch_add(1, std::memory_order_relaxed); auto uuid = make_test_asset_uuid(value); if (uuid == AssetUuid{}) uuid.words[0] = 1; return uuid; }
std::string to_string(const AssetUuid&u){std::ostringstream o;o<<std::hex;for(size_t i=0;i<4;i++){if(i)o<<'-';o.width(8);o.fill('0');o<<u.words[i];}return o.str();}
bool parse_uuid(const std::string& s, AssetUuid& out) { AssetUuid parsed{}; std::stringstream q(s); for (auto& word : parsed.words) { std::string part; if (!std::getline(q, part, '-') || part.size() != 8) return false; try { std::size_t consumed = 0; word = static_cast<std::uint32_t>(std::stoul(part, &consumed, 16)); if (consumed != part.size()) return false; } catch (...) { return false; } } if (q.rdbuf()->in_avail() != 0 || parsed == AssetUuid{}) return false; out = parsed; return true; }
bool validate(const AssetDocument&a,std::string*e){auto f=[&](const char*x){if(e)*e=x;return false;};if(a.id==AssetUuid{}||a.name.empty()||a.mesh_path.empty())return f("missing identity");if(a.revision!=0)return f("editable revision must be zero");if(bad(a.name)||bad(a.mesh_path)||bad(a.provenance))return f("control character");std::filesystem::path p;try{p=std::filesystem::path(a.mesh_path);}catch(...){return f("unsafe mesh path");}if(p.is_absolute()||std::find(p.begin(),p.end(),std::filesystem::path(".."))!=p.end())return f("unsafe mesh path");auto x=p.extension().string();std::transform(x.begin(),x.end(),x.begin(),[](char c){return(char)std::tolower((unsigned char)c);});if(x!=".gltf"&&x!=".glb"&&x!=".obj"&&x!=".fbx")return f("unsupported mesh");if(a.materials.size()>256||!std::isfinite(a.transform.size)||a.transform.size<=0||a.transform.size>10000||!std::isfinite(a.transform.ground_offset)||std::abs(a.transform.ground_offset)>100000||!std::isfinite(a.transform.orientation_degrees))return f("invalid transform");std::vector<std::string>names;for(auto&m:a.materials){if(m.name.empty()||bad(m.name)||bad(m.texture)||std::find(names.begin(),names.end(),m.name)!=names.end()||!std::isfinite(m.reflectivity)||m.reflectivity<0||m.reflectivity>1||!std::isfinite(m.roughness)||m.roughness<0||m.roughness>1||!std::isfinite(m.emission)||std::abs(m.emission)>1000)return f("invalid material");names.push_back(m.name);}if(bad(a.preview.camera)||bad(a.preview.thumbnail))return f("invalid preview");return true;}
std::uint64_t deterministic_hash(const AssetDocument& a) noexcept { std::uint64_t value = 1469598103934665603ULL; auto addValue = [&](std::uint64_t x) { value ^= x; value *= 1099511628211ULL; }; auto text = [&](std::string_view s) { addValue(s.size()); for (unsigned char c : s) addValue(c); }; auto real = [&](float x) { addValue(std::bit_cast<std::uint32_t>(x)); }; for (auto word : a.id.words) addValue(word); text(a.name); text(a.mesh_path); text(a.provenance); real(a.transform.size); real(a.transform.ground_offset); real(a.transform.orientation_degrees); for (const auto& m : a.materials) { text(m.name); text(m.texture); real(m.reflectivity); real(m.roughness); real(m.emission); } text(a.preview.camera); text(a.preview.thumbnail); return value; }
bool save_document(const std::filesystem::path& path, const AssetDocument& document, std::string* error) {
    if (!validate(document, error)) return false;
    auto temporary = path; temporary += L".tmp";
    std::ofstream output(temporary, std::ios::trunc);
    if (!output) { if (error) *error = "open temp failed"; return false; }
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "MPLX_ASSET_BUILDER 2\n" << to_string(document.id) << '\n' << document.name << '\n' << document.mesh_path << '\n' << document.provenance << '\n' << document.transform.size << ' ' << document.transform.ground_offset << ' ' << document.transform.orientation_degrees << '\n' << document.materials.size() << '\n';
    for (const auto& material : document.materials) output << material.name << '\t' << material.texture << '\t' << material.reflectivity << ' ' << material.roughness << ' ' << material.emission << '\n';
    output << document.preview.camera << '\n' << document.preview.thumbnail << '\n'; output.close();
    if (!output) {
        std::error_code cleanup;
        std::filesystem::remove(temporary, cleanup);
        if (error) *error = "write temp failed";
        return false;
    }
    std::error_code cleanup; auto backup = path; backup += L".backup"; std::filesystem::remove(backup, cleanup); cleanup.clear();
    bool hadOriginal = std::filesystem::exists(path, cleanup); cleanup.clear(); std::error_code operation;
    if (hadOriginal) std::filesystem::rename(path, backup, operation);
    if (!operation) std::filesystem::rename(temporary, path, operation);
    if (operation) {
        std::error_code restore; if (hadOriginal) std::filesystem::rename(backup, path, restore);
        std::filesystem::remove(temporary, cleanup);
        if (error) *error = restore ? "atomic replace failed and restore failed" : "atomic replace failed";
        return false;
    }
    std::filesystem::remove(backup, cleanup); return true;
}

bool load_document(const std::filesystem::path& path, AssetDocument& out, std::string* error) {
    std::ifstream input(path);
    if (!input) {
        if (error) *error = "open failed";
        return false;
    }
    std::error_code size_error;
    const auto size = std::filesystem::file_size(path, size_error);
    if (size_error || size > maximum_asset_document_bytes) {
        if (error) *error = "asset document too large or inaccessible";
        return false;
    }
    input.imbue(std::locale::classic());
    AssetDocument document;
    std::string line;
    if (!std::getline(input, line) || line != "MPLX_ASSET_BUILDER 2" ||
        !std::getline(input, line) || !parse_uuid(line, document.id) ||
        !std::getline(input, document.name) || !std::getline(input, document.mesh_path) ||
        !std::getline(input, document.provenance) || !std::getline(input, line)) {
        if (error) *error = "malformed header";
        return false;
    }
    std::stringstream transform(line);
    transform.imbue(std::locale::classic());
    if (!(transform >> document.transform.size >> document.transform.ground_offset >>
            document.transform.orientation_degrees) ||
        transform.rdbuf()->in_avail() != 0 || !std::getline(input, line)) {
        if (error) *error = "malformed transform";
        return false;
    }
    std::size_t material_count = 0;
    try {
        std::size_t consumed = 0;
        material_count = std::stoull(line, &consumed);
        if (consumed != line.size()) {
            if (error) *error = "malformed material count";
            return false;
        }
    } catch (...) {
        if (error) *error = "malformed material count";
        return false;
    }
    if (material_count > 256) {
        if (error) *error = "too many materials";
        return false;
    }
    for (std::size_t index = 0; index < material_count; ++index) {
        if (!std::getline(input, line)) {
            if (error) *error = "truncated material";
            return false;
        }
        std::stringstream material_stream(line);
        material_stream.imbue(std::locale::classic());
        AssetMaterialSlot material;
        if (!std::getline(material_stream, material.name, '\t') ||
            !std::getline(material_stream, material.texture, '\t') ||
            !(material_stream >> material.reflectivity >> material.roughness >> material.emission) ||
            material_line_trailing(material_stream)) {
            if (error) *error = "malformed material";
            return false;
        }
        document.materials.push_back(std::move(material));
    }
    if (!std::getline(input, document.preview.camera) ||
        !std::getline(input, document.preview.thumbnail) || std::getline(input, line) ||
        !validate(document, error)) {
        if (error && error->empty()) *error = "malformed preview or trailing data";
        return false;
    }
    out = std::move(document);
    return true;
}

bool encode_runtime(const AssetDocument& document, AssetRevision ref,
    std::vector<std::byte>& out, std::string* error) {
    if (!validate(document, error)) return false;
    if (ref.id != document.id || ref.revision == 0) {
        if (error) *error = "invalid runtime revision";
        return false;
    }
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "MPLX_RUNTIME 2\n" << to_string(document.id) << ' ' << ref.revision << '\n'
        << document.name << '\n' << document.mesh_path << '\n' << document.provenance << '\n'
        << document.transform.size << ' ' << document.transform.ground_offset << ' '
        << document.transform.orientation_degrees << '\n' << document.materials.size() << '\n';
    for (const auto& material : document.materials) {
        output << material.name << '\t' << material.texture << '\t' << material.reflectivity
            << ' ' << material.roughness << ' ' << material.emission << '\n';
    }
    output << document.preview.camera << '\n' << document.preview.thumbnail << '\n';
    const auto text = output.str();
    std::vector<std::byte> encoded(text.size());
    std::memcpy(encoded.data(), text.data(), text.size());
    out = std::move(encoded);
    return true;
}
bool decode_runtime(std::span<const std::byte> bytes, AssetDocument& out, AssetRevision& outRef, std::string* error) {
    constexpr std::size_t maximum_runtime_bytes = 16U * 1024U * 1024U;
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (bytes.empty()) return fail("missing runtime payload");
    if (bytes.size() > maximum_runtime_bytes) return fail("runtime payload too large");

    AssetDocument document;
    AssetRevision ref{};
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::stringstream input(text);
    input.imbue(std::locale::classic());
    std::string line;
    if (!std::getline(input, line)) return fail("missing runtime header");
    const bool has_editor_metadata = line == "MPLX_RUNTIME 2";
    if (!has_editor_metadata && line != "MPLX_RUNTIME 1")
        return fail("unsupported runtime payload version");
    if (!std::getline(input, line)) return fail("missing runtime revision");
    const auto split = line.find(' ');
    if (split == std::string::npos || !parse_uuid(line.substr(0, split), ref.id))
        return fail("malformed runtime uuid");
    try {
        std::size_t consumed = 0;
        const auto suffix = line.substr(split + 1);
        ref.revision = std::stoull(suffix, &consumed);
        if (consumed != suffix.size() || ref.revision == 0)
            return fail("malformed runtime revision");
    } catch (...) {
        return fail("malformed runtime revision");
    }

    document.id = ref.id;
    if (!std::getline(input, document.name) || !std::getline(input, document.mesh_path))
        return fail("truncated runtime identity");
    if (has_editor_metadata && !std::getline(input, document.provenance))
        return fail("truncated runtime provenance");
    if (!std::getline(input, line)) return fail("missing runtime transform");
    std::stringstream transform(line);
    transform.imbue(std::locale::classic());
    if (!(transform >> document.transform.size >> document.transform.ground_offset >>
            document.transform.orientation_degrees) || transform.rdbuf()->in_avail() != 0)
        return fail("malformed runtime transform");
    if (!std::getline(input, line)) return fail("missing runtime material count");
    std::size_t material_count = 0;
    try {
        std::size_t consumed = 0;
        material_count = std::stoull(line, &consumed);
        if (consumed != line.size()) return fail("malformed runtime material count");
    } catch (...) {
        return fail("malformed runtime material count");
    }
    if (material_count > 256) return fail("too many runtime materials");
    for (std::size_t index = 0; index < material_count; ++index) {
        if (!std::getline(input, line)) return fail("truncated runtime material");
        std::stringstream material_stream(line);
        material_stream.imbue(std::locale::classic());
        AssetMaterialSlot material;
        if (!std::getline(material_stream, material.name, '\t') ||
            !std::getline(material_stream, material.texture, '\t') ||
            !(material_stream >> material.reflectivity >> material.roughness >> material.emission) ||
            material_line_trailing(material_stream))
            return fail("malformed runtime material");
        document.materials.push_back(std::move(material));
    }
    if (has_editor_metadata &&
        (!std::getline(input, document.preview.camera) ||
            !std::getline(input, document.preview.thumbnail)))
        return fail("truncated runtime preview");
    if (std::getline(input, line)) return fail("trailing runtime data");
    if (!validate(document, error)) return false;
    out = std::move(document);
    outRef = ref;
    return true;
}
bool AssetRevisionCatalog::publish(const AssetDocument& document, AssetRevision& out, std::string* error) {
    if (!validate(document, error)) return false;
    const auto contentHash = deterministic_hash(document); std::uint64_t maximum = 0;
    for (const auto& record : records_) { if (record.ref.id != document.id) continue; maximum = std::max(maximum, record.ref.revision); if (record.hash == contentHash && same_document(record.doc, document)) { out = record.ref; return true; } }
    if (maximum == UINT64_MAX) return false; out = {document.id, maximum + 1}; records_.push_back({out, document, contentHash}); return true;
}
const AssetDocument* AssetRevisionCatalog::get(const AssetRevision&r)const noexcept{for(auto&x:records_)if(x.ref==r)return &x.doc;return nullptr;}
bool publish_initial_revision(const AssetDocument& a, AssetRevision& out, RuntimeAsset* runtime, std::string* error) { AssetRevisionCatalog catalog; if (!catalog.publish(a, out, error)) return false; if (runtime) { std::vector<std::byte> bytes; if (!encode_runtime(a, out, bytes, error)) return false; runtime->header = {runtime_asset_magic, runtime_asset_version, static_cast<std::uint16_t>(AssetType::Definition), static_cast<std::uint64_t>(bytes.size())}; runtime->payload = std::move(bytes); } return true; }
}

