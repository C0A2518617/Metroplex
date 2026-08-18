#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>
#include <fstream>
#include <sstream>
#include <atomic>
#include <random>
namespace metroplex::assets { namespace { bool bad(const std::string&s){return s.find('\n')!=std::string::npos||s.find('\r')!=std::string::npos||s.find('\t')!=std::string::npos;} std::uint64_t h(std::string_view s,std::uint64_t x=1469598103934665603ULL)noexcept{for(unsigned char c:s){x^=c;x*=1099511628211ULL;}return x;} void add(std::string&s,std::string_view x){s+=x;s+='\n';} }
AssetUuid make_test_asset_uuid(std::uint64_t s)noexcept{return AssetUuid{{(std::uint32_t)s,(std::uint32_t)(s>>32),(std::uint32_t)(s*0x9e3779b9U),(std::uint32_t)((s>>17)^0xa5a5a5a5U)}};}
AssetUuid make_asset_uuid() noexcept { static std::atomic<std::uint64_t> sequence{1}; static const std::uint64_t entropy = [] { try { return (std::uint64_t{std::random_device{}()} << 32) ^ std::random_device{}(); } catch (...) { return 0xD1B54A32D192ED03ULL; } }(); const auto value = entropy ^ sequence.fetch_add(1, std::memory_order_relaxed); auto uuid = make_test_asset_uuid(value); if (uuid == AssetUuid{}) uuid.words[0] = 1; return uuid; }
std::string to_string(const AssetUuid&u){std::ostringstream o;o<<std::hex;for(size_t i=0;i<4;i++){if(i)o<<'-';o.width(8);o.fill('0');o<<u.words[i];}return o.str();}
bool parse_uuid(const std::string& s, AssetUuid& out) { AssetUuid parsed{}; std::stringstream q(s); for (auto& word : parsed.words) { std::string part; if (!std::getline(q, part, '-') || part.size() != 8) return false; try { std::size_t consumed = 0; word = static_cast<std::uint32_t>(std::stoul(part, &consumed, 16)); if (consumed != part.size()) return false; } catch (...) { return false; } } if (q.rdbuf()->in_avail() != 0 || parsed == AssetUuid{}) return false; out = parsed; return true; }
bool validate(const AssetDocument&a,std::string*e){auto f=[&](const char*x){if(e)*e=x;return false;};if(a.id==AssetUuid{}||a.name.empty()||a.mesh_path.empty())return f("missing identity");if(a.revision!=0)return f("editable revision must be zero");if(bad(a.name)||bad(a.mesh_path)||bad(a.provenance))return f("control character");auto p=std::filesystem::path(a.mesh_path);if(p.is_absolute()||std::find(p.begin(),p.end(),"..")!=p.end())return f("unsafe mesh path");auto x=p.extension().string();std::transform(x.begin(),x.end(),x.begin(),[](char c){return(char)std::tolower((unsigned char)c);});if(x!=".gltf"&&x!=".glb"&&x!=".obj"&&x!=".fbx")return f("unsupported mesh");if(a.materials.size()>256||!std::isfinite(a.transform.size)||a.transform.size<=0||a.transform.size>10000||!std::isfinite(a.transform.ground_offset)||std::abs(a.transform.ground_offset)>100000||!std::isfinite(a.transform.orientation_degrees))return f("invalid transform");std::vector<std::string>names;for(auto&m:a.materials){if(m.name.empty()||bad(m.name)||bad(m.texture)||std::find(names.begin(),names.end(),m.name)!=names.end()||!std::isfinite(m.reflectivity)||m.reflectivity<0||m.reflectivity>1||!std::isfinite(m.roughness)||m.roughness<0||m.roughness>1||!std::isfinite(m.emission)||std::abs(m.emission)>1000)return f("invalid material");names.push_back(m.name);}if(bad(a.preview.camera)||bad(a.preview.thumbnail))return f("invalid preview");return true;}
std::uint64_t deterministic_hash(const AssetDocument& a) noexcept { std::uint64_t value = 1469598103934665603ULL; auto addValue = [&](std::uint64_t x) { value ^= x; value *= 1099511628211ULL; }; auto text = [&](std::string_view s) { addValue(s.size()); for (unsigned char c : s) addValue(c); }; auto real = [&](float x) { addValue(std::bit_cast<std::uint32_t>(x)); }; for (auto word : a.id.words) addValue(word); text(a.name); text(a.mesh_path); text(a.provenance); real(a.transform.size); real(a.transform.ground_offset); real(a.transform.orientation_degrees); for (const auto& m : a.materials) { text(m.name); text(m.texture); real(m.reflectivity); real(m.roughness); real(m.emission); } text(a.preview.camera); text(a.preview.thumbnail); return value; }
bool save_document(const std::filesystem::path& path, const AssetDocument& document, std::string* error) {
    if (!validate(document, error)) return false;
    auto temporary = path; temporary += L".tmp";
    std::ofstream output(temporary, std::ios::trunc);
    if (!output) { if (error) *error = "open temp failed"; return false; }
    output << "MPLX_ASSET_BUILDER 2\n" << to_string(document.id) << '\n' << document.name << '\n' << document.mesh_path << '\n' << document.provenance << '\n' << document.transform.size << ' ' << document.transform.ground_offset << ' ' << document.transform.orientation_degrees << '\n' << document.materials.size() << '\n';
    for (const auto& material : document.materials) output << material.name << '\t' << material.texture << '\t' << material.reflectivity << ' ' << material.roughness << ' ' << material.emission << '\n';
    output << document.preview.camera << '\n' << document.preview.thumbnail << '\n'; output.close();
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
}bool load_document(const std::filesystem::path&p,AssetDocument&out,std::string*e){std::ifstream i(p);if(!i){if(e)*e="open failed";return false;}AssetDocument a;std::string l;if(!std::getline(i,l)||l!="MPLX_ASSET_BUILDER 2"||!std::getline(i,l)||!parse_uuid(l,a.id)||!std::getline(i,a.name)||!std::getline(i,a.mesh_path)||!std::getline(i,a.provenance)||!std::getline(i,l)){if(e)*e="malformed header";return false;}std::stringstream z(l);if(!(z>>a.transform.size>>a.transform.ground_offset>>a.transform.orientation_degrees)||z.rdbuf()->in_avail()!=0||!std::getline(i,l)){if(e)*e="malformed transform";return false;}size_t n;try{std::size_t consumed=0;n=std::stoull(l,&consumed);if(consumed!=l.size())return false;}catch(...){return false;}if(n>256)return false;for(size_t k=0;k<n;k++){if(!std::getline(i,l))return false;std::stringstream m(l);AssetMaterialSlot v;if(!std::getline(m,v.name,'\t')||!std::getline(m,v.texture,'\t')||!(m>>v.reflectivity>>v.roughness>>v.emission))return false;a.materials.push_back(v);}if(!std::getline(i,a.preview.camera)||!std::getline(i,a.preview.thumbnail)||std::getline(i,l)||!validate(a,e))return false;out=std::move(a);return true;}
bool encode_runtime(const AssetDocument&a,AssetRevision r,std::vector<std::byte>&out,std::string*e){if(!validate(a,e)||r.id!=a.id||r.revision==0)return false;std::ostringstream o;o<<"MPLX_RUNTIME 1\n"<<to_string(a.id)<<' '<<r.revision<<'\n'<<a.name<<'\n'<<a.mesh_path<<'\n'<<a.transform.size<<' '<<a.transform.ground_offset<<' '<<a.transform.orientation_degrees<<'\n'<<a.materials.size()<<'\n';for(auto&m:a.materials)o<<m.name<<'\t'<<m.texture<<'\t'<<m.reflectivity<<' '<<m.roughness<<' '<<m.emission<<'\n';auto s=o.str();out.resize(s.size());std::memcpy(out.data(),s.data(),s.size());return true;}
bool decode_runtime(std::span<const std::byte> bytes, AssetDocument& out, AssetRevision& outRef, std::string* error) {
    AssetDocument doc; AssetRevision ref{}; std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size()); std::stringstream input(text); std::string line;
    if (!std::getline(input,line) || line != "MPLX_RUNTIME 1" || !std::getline(input,line)) return false;
    auto split=line.find(' '); if (split==std::string::npos || !parse_uuid(line.substr(0,split),ref.id)) return false; try { std::size_t consumed=0; auto suffix=line.substr(split+1); ref.revision=std::stoull(suffix,&consumed); if(consumed!=suffix.size())return false; } catch (...) { return false; } if (!ref.revision) return false;
    doc.id=ref.id; if (!std::getline(input,doc.name)||!std::getline(input,doc.mesh_path)||!std::getline(input,line)) return false; std::stringstream tr(line); if (!(tr>>doc.transform.size>>doc.transform.ground_offset>>doc.transform.orientation_degrees)||tr.rdbuf()->in_avail()!=0||!std::getline(input,line)) return false;
    std::size_t count; try { std::size_t consumed=0; count=std::stoull(line,&consumed); if(consumed!=line.size())return false; } catch (...) { return false; } if (count>256) return false; for(std::size_t i=0;i<count;++i){if(!std::getline(input,line))return false;std::stringstream m(line);AssetMaterialSlot slot;if(!std::getline(m,slot.name,'\t')||!std::getline(m,slot.texture,'\t')||!(m>>slot.reflectivity>>slot.roughness>>slot.emission))return false;doc.materials.push_back(slot);} if(std::getline(input,line))return false; if(!validate(doc,error))return false; out=std::move(doc);outRef=ref;return true;
}
bool AssetRevisionCatalog::publish(const AssetDocument& document, AssetRevision& out, std::string* error) {
    if (!validate(document, error)) return false;
    const auto contentHash = deterministic_hash(document); std::uint64_t maximum = 0;
    for (const auto& record : records_) { if (record.ref.id != document.id) continue; maximum = std::max(maximum, record.ref.revision); if (record.hash == contentHash) { out = record.ref; return true; } }
    if (maximum == UINT64_MAX) return false; out = {document.id, maximum + 1}; records_.push_back({out, document, contentHash}); return true;
}
const AssetDocument* AssetRevisionCatalog::get(const AssetRevision&r)const noexcept{for(auto&x:records_)if(x.ref==r)return &x.doc;return nullptr;}
bool publish_initial_revision(const AssetDocument& a, AssetRevision& out, RuntimeAsset* runtime, std::string* error) { AssetRevisionCatalog catalog; if (!catalog.publish(a, out, error)) return false; if (runtime) { std::vector<std::byte> bytes; if (!encode_runtime(a, out, bytes, error)) return false; runtime->header = {runtime_asset_magic, runtime_asset_version, static_cast<std::uint16_t>(AssetType::Definition), static_cast<std::uint64_t>(bytes.size())}; runtime->payload = std::move(bytes); } return true; }
}

