#include "engine/assets/published_asset_catalog.h"
#include <algorithm>
#include <bit>
#include <limits>
#include <sstream>

namespace metroplex::assets {
namespace {
constexpr std::uint64_t max_runtime_bytes = 16ULL * 1024ULL * 1024ULL;
bool inside(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    std::error_code rootError; const auto canonicalRoot = std::filesystem::weakly_canonical(root, rootError);
    std::error_code candidateError; const auto canonicalCandidate = std::filesystem::weakly_canonical(candidate, candidateError);
    if (rootError || candidateError) return false;
    const auto relative = canonicalCandidate.lexically_relative(canonicalRoot);
    if (relative.empty() || relative.is_absolute()) return false;
    for (const auto& component : relative) if (component == std::filesystem::path("..")) return false;
    return true;
}
bool parse_filename(const std::filesystem::path& file, AssetRevision& ref) {
    const auto stem = file.stem().string(); const auto separator = stem.rfind('-');
    if (separator == std::string::npos || !parse_uuid(stem.substr(0, separator), ref.id)) return false;
    try { const auto suffix = stem.substr(separator + 1); std::size_t consumed = 0; ref.revision = std::stoull(suffix, &consumed); if (consumed != suffix.size()) return false; } catch (...) { return false; }
    return ref.revision != 0;
}
bool same_bits(float a, float b) noexcept {
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}
template <std::size_t Size>
bool same_floats(const std::array<float, Size>& a,
    const std::array<float, Size>& b) noexcept {
    for (std::size_t index = 0; index < Size; ++index)
        if (!same_bits(a[index], b[index])) return false;
    return true;
}
bool same_document(const AssetDocument& a, const AssetDocument& b) noexcept {
    if (a.id != b.id || a.revision != b.revision || a.name != b.name ||
        a.mesh_path != b.mesh_path || a.provenance != b.provenance ||
        a.asset_type != b.asset_type || a.growable != b.growable ||
        !same_bits(a.transform.size, b.transform.size) ||
        !same_bits(a.transform.ground_offset, b.transform.ground_offset) ||
        !same_bits(a.transform.orientation_degrees, b.transform.orientation_degrees) ||
        a.preview.camera != b.preview.camera ||
        a.preview.thumbnail != b.preview.thumbnail ||
        a.materials.size() != b.materials.size() || a.objects.size() != b.objects.size()) {
        return false;
    }
    for (std::size_t index = 0; index < a.materials.size(); ++index) {
        const auto& left = a.materials[index];
        const auto& right = b.materials[index];
        if (left.name != right.name || left.texture != right.texture ||
            !same_bits(left.reflectivity, right.reflectivity) ||
            !same_bits(left.roughness, right.roughness) ||
            !same_bits(left.emission, right.emission) ||
            !same_floats(left.base_color, right.base_color) ||
            !same_bits(left.texture_scale_m, right.texture_scale_m) ||
            left.alpha_mode != right.alpha_mode ||
            !same_bits(left.alpha_cutoff, right.alpha_cutoff) ||
            left.double_sided != right.double_sided) {
            return false;
        }
    }
    for (std::size_t index = 0; index < a.objects.size(); ++index) {
        const auto& left = a.objects[index];
        const auto& right = b.objects[index];
        if (left.id != right.id || left.kind != right.kind || left.name != right.name ||
            !same_floats(left.position, right.position) ||
            !same_floats(left.rotation_degrees, right.rotation_degrees) ||
            !same_floats(left.dimensions, right.dimensions) ||
            left.face_materials != right.face_materials ||
            left.array_count != right.array_count ||
            !same_floats(left.array_spacing, right.array_spacing) ||
            left.segments != right.segments) return false;
    }
    return true;
}
}

bool PublishedAssetCatalog::publish(const AssetDocument& document, const std::filesystem::path& root, AssetRevision& out, std::string* error) {
    if (!validate(document, error)) return false;
    const auto contentHash = deterministic_hash(document); std::uint64_t maximum = 0; AssetRevision candidateRef{};
    for (const auto& record : records_) if (record.ref.id == document.id) {
        maximum = std::max(maximum, record.ref.revision);
        if (record.hash == contentHash && same_document(record.document, document)) {
            candidateRef = record.ref;
            const auto existing = root / "published" / (to_string(record.ref.id) + "-" + std::to_string(record.ref.revision) + ".mplxasset");
            if (!std::filesystem::exists(existing)) { if (error) *error = "published file is missing"; return false; }
            out = candidateRef; return true;
        }
    }
    if (maximum == std::numeric_limits<std::uint64_t>::max()) { if (error) *error = "revision overflow"; return false; }
    candidateRef = {document.id, maximum + 1};
    std::vector<std::byte> payload; if (!encode_runtime(document, candidateRef, payload, error)) return false;
    if (payload.size() > max_runtime_bytes) { if (error) *error = "runtime payload too large"; return false; }
    const auto directory = root / "published"; std::error_code ec;
    if (!std::filesystem::create_directories(directory, ec) && ec) { if (error) *error = ec.message(); return false; }
    const auto file = directory / (to_string(candidateRef.id) + "-" + std::to_string(candidateRef.revision) + ".mplxasset");
    if (!inside(root, file) || std::filesystem::exists(file)) { if (error) *error = "unsafe or immutable published path"; return false; }
    auto temporary = file; temporary += L".tmp";
    try { write_runtime_asset(temporary, AssetType::Definition, payload); } catch (const std::exception& ex) { std::filesystem::remove(temporary); if (error) *error = ex.what(); return false; }
    std::filesystem::rename(temporary, file, ec); if (ec) { std::filesystem::remove(temporary); if (error) *error = ec.message(); return false; }
    records_.push_back({candidateRef, document, contentHash}); out = candidateRef; return true;
}

bool PublishedAssetCatalog::load_directory(const std::filesystem::path& root, std::string* error) {
    std::vector<Record> candidate; const auto directory = root / "published"; std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) { if (ec) { if (error) *error = ec.message(); return false; } records_.clear(); return true; }
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(directory, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) if (it->is_regular_file() && it->path().extension() == L".mplxasset") files.push_back(it->path());
    if (ec) { if (error) *error = ec.message(); return false; } std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        AssetRevision filenameRef{}; if (!inside(root, file) || !parse_filename(file, filenameRef)) { if (error) *error = "invalid published filename"; return false; }
        const auto size = std::filesystem::file_size(file, ec); if (ec || size > max_runtime_bytes) { if (error) *error = "published asset too large or inaccessible"; return false; }
        RuntimeAsset runtime; try { runtime = read_runtime_asset(file); } catch (...) { if (error) *error = "corrupt runtime asset"; return false; }
        if (runtime.header.type != static_cast<std::uint16_t>(AssetType::Definition)) { if (error) *error = "published asset type mismatch"; return false; }
        AssetDocument document; AssetRevision payloadRef{}; if (!decode_runtime(runtime.payload, document, payloadRef, error) || payloadRef != filenameRef) { if (error && error->empty()) *error = "filename and payload reference mismatch"; return false; }
        const auto hash = deterministic_hash(document); for (const auto& record : candidate) if (record.ref == payloadRef) { if (error) *error = "duplicate published revision"; return false; }
        candidate.push_back({payloadRef, std::move(document), hash});
    }
    std::sort(candidate.begin(), candidate.end(), [](const Record& a, const Record& b) { return a.ref.id.words != b.ref.id.words ? a.ref.id.words < b.ref.id.words : a.ref.revision < b.ref.revision; });
    records_ = std::move(candidate); return true;
}

const AssetDocument* PublishedAssetCatalog::resolve(const AssetRevision& ref) const noexcept { for (const auto& record : records_) if (record.ref == ref) return &record.document; return nullptr; }
std::vector<AssetRevision> PublishedAssetCatalog::revisions() const { std::vector<AssetRevision> result; for (const auto& record : records_) result.push_back(record.ref); std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.id.words != b.id.words ? a.id.words < b.id.words : a.revision < b.revision; }); return result; }
}
