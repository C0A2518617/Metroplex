#include "engine/graphics/actor_geometry_monitor.h"
#include "engine/graphics/road_activity.h"
#include "engine/core/log.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#include <cstring>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace metroplex::graphics {
namespace {
constexpr std::uint32_t normal_flag = 1U << 15U;
std::mutex report_mutex;
std::filesystem::path report_directory;
std::string build_identity;
unsigned report_attempts = 0;

std::string quote(std::string_view value) {
    std::ostringstream out;
    out << '"';
    for(const unsigned char c : value) {
        if(c=='"' || c=='\\') out << '\\' << c;
        else if(c<32U) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c);
        else out << c;
    }
    out << '"';
    return out.str();
}

std::string hex(std::uint64_t value) {
    std::ostringstream out; out << "0x" << std::hex << value; return quote(out.str());
}

const char* violation(const RoadRenderVertex& vertex) noexcept {
    if(vertex.road_profile==0U) return nullptr; // Flow ribbons do not carry normals.
    if((vertex.road_flags&normal_flag)==0U) return "packed-normal-tag-missing";
    if((vertex.road_profile&0xc0000000U)!=0U) return "packed-normal-high-bits";
    for(const auto p:vertex.position) if(!std::isfinite(p)) return "nonfinite-actor-position";
    return nullptr;
}

void number(std::ostream& out, double value) {
    if(std::isfinite(value)) out << std::setprecision(17) << value;
    else out << "null";
}

void save_report(const RoadRenderMesh& mesh, std::size_t index,
    const ActorGeometryContext& context, const char* reason,
    const RoadRenderVertex& observed, std::size_t checked_first,
    std::size_t checked_count, std::size_t invalid_count) noexcept {
    std::filesystem::path staging;
    try {
        std::scoped_lock lock(report_mutex);
        if(report_directory.empty() || report_attempts>=8U) return;
        const auto sequence=++report_attempts;
        const auto timestamp=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
#ifdef _WIN32
        const auto process=GetCurrentProcessId();
        SYSTEM_INFO system{};GetNativeSystemInfo(&system);
        const std::size_t page_size=system.dwPageSize;
        MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
        const bool memory_known=GlobalMemoryStatusEx(&memory)!=FALSE;
#else
        const auto process=getpid();
        const auto queried_page_size=sysconf(_SC_PAGESIZE);
        const auto page_size=queried_page_size>0?static_cast<std::size_t>(queried_page_size):4096U;
#endif
        const auto filename="actor-geometry-"+std::to_string(timestamp)+"-"+
            std::to_string(process)+"-"+std::to_string(sequence)+".json";
        std::error_code error;
        std::filesystem::create_directories(report_directory,error);
        if(error) throw std::runtime_error(error.message());
        const auto path=report_directory/filename;
        staging=path;staging+=".tmp";
        const auto& vertex=mesh.vertices[index];
        std::array<std::uint32_t,3> reread_flags{},reread_profiles{};
        for(unsigned read=0;read<3U;++read) {
            const volatile auto* live=&mesh.vertices[index];
            reread_flags[read]=live->road_flags;reread_profiles[read]=live->road_profile;
        }
        std::ostringstream out;
        out << "{\n\"schema\":1,\"reason\":" << quote(reason)
            << ",\"unix_time_ns\":" << timestamp << ",\"process_id\":" << process
            << ",\"build_identity\":" << quote(build_identity)
            << ",\"hardware_threads\":" << std::thread::hardware_concurrency()
            << ",\"pointer_bytes\":" << sizeof(void*) << ",\"page_bytes\":" << page_size
#ifdef _MSC_VER
            << ",\"msvc\":" << _MSC_FULL_VER
#endif
            << ",\"stage\":" << quote(context.stage)
            << ",\"source_stamp\":" << context.source_stamp << ",\"terrain_seed\":" << context.terrain_seed
            << ",\"generator_version\":" << context.generator_version
            << ",\"tick\":" << context.tick << ",\"frame\":" << context.frame
            << ",\"tick_known\":" << (context.tick_known?"true":"false")
            << ",\"geometry_revision\":" << context.geometry_revision
            << ",\"template_key\":" << context.template_key << ",\"actor_id\":" << context.actor_id
            << ",\"compact_instances\":" << (context.compact_instances?"true":"false")
            << ",\"cache_centerlines\":" << (context.cache_centerlines?"true":"false")
            << ",\"maximum_vehicles\":" << context.maximum_vehicles
            << ",\"maximum_pedestrians\":" << context.maximum_pedestrians
            << ",\"baked_byte_budget\":" << context.baked_byte_budget << ",\"visual_time\":";
        number(out,context.visual_time);
#ifdef _WIN32
        if(memory_known)out<<",\"physical_memory_bytes\":"<<memory.ullTotalPhys
            <<",\"available_physical_memory_bytes\":"<<memory.ullAvailPhys;
#endif
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
        int registers[4]{};__cpuid(registers,static_cast<int>(0x80000000U));
        if(static_cast<unsigned>(registers[0])>=0x80000004U) {
            char brand[49]{};
            for(unsigned leaf=0;leaf<3;++leaf) {
                __cpuid(registers,static_cast<int>(0x80000002U+leaf));
                std::memcpy(brand+leaf*16U,registers,16U);
            }
            out<<",\"cpu_brand\":"<<quote(brand);
        }
#endif
        out << ",\"bounds\":[";
        for(unsigned i=0;i<4;++i){if(i)out<<',';number(out,context.bounds[i]);}
        out << "],\"camera\":[";
        for(unsigned i=0;i<3;++i){if(i)out<<',';number(out,context.camera[i]);}
        const auto address=reinterpret_cast<std::uintptr_t>(&vertex);
        out << "],\"vertex_index\":" << index << ",\"vertex_count\":" << mesh.vertices.size()
            << ",\"vertex_capacity\":" << mesh.vertices.capacity() << ",\"index_count\":" << mesh.indices.size()
            << ",\"vertex_stride\":" << sizeof(vertex) << ",\"base_address\":"
            << hex(reinterpret_cast<std::uintptr_t>(mesh.vertices.data()))
            << ",\"vertex_address\":" << hex(address)
            << ",\"flags_byte_page_offset\":" << ((address+offsetof(RoadRenderVertex,road_flags)+1U)%page_size)
            << ",\"profile\":" << hex(vertex.road_profile) << ",\"flags\":" << hex(vertex.road_flags)
            << ",\"checked_first\":" << checked_first << ",\"checked_count\":" << checked_count
            << ",\"invalid_in_checked_range\":" << invalid_count
            << ",\"observed_words\":[";
        const auto observed_words=std::bit_cast<std::array<std::uint32_t,sizeof(vertex)/4U>>(observed);
        for(std::size_t i=0;i<observed_words.size();++i){if(i)out<<',';out<<hex(observed_words[i]);}
        out << "]"
            << ",\"reread_flags\":[";
        for(unsigned i=0;i<3;++i){if(i)out<<',';out<<hex(reread_flags[i]);}
        out << "],\"reread_profiles\":[";
        for(unsigned i=0;i<3;++i){if(i)out<<',';out<<hex(reread_profiles[i]);}
        out << "],\"nearby_vertices\":[";
        const auto first=index>2U?index-2U:0U, end=std::min(mesh.vertices.size(),index+3U);
        for(auto i=first;i<end;++i) {
            if(i!=first)out<<',';
            out << "{\"index\":" << i << ",\"words\":[";
            const auto words=std::bit_cast<std::array<std::uint32_t,sizeof(vertex)/4U>>(mesh.vertices[i]);
            for(std::size_t word=0;word<words.size();++word){if(word)out<<',';out<<hex(words[word]);}
            out << "]}";
        }
        out << "],\"coverage\":\"CPU actor geometry; retained meshes are sampled, GPU memory is not read back\"}\n";
        {
            std::ofstream file(staging,std::ios::binary|std::ios::trunc);
            file << out.str();file.flush();
            if(!file) throw std::runtime_error("diagnostic write failed");
        }
        std::filesystem::rename(staging,path,error);
        if(error) {std::filesystem::remove(staging);throw std::runtime_error(error.message());}
        std::vector<std::filesystem::path> reports;
        for(const auto& entry:std::filesystem::directory_iterator(report_directory))
            if(entry.is_regular_file() && entry.path().extension()==".json" &&
                entry.path().filename().string().starts_with("actor-geometry-"))reports.push_back(entry.path());
        std::sort(reports.begin(),reports.end());
        for(std::size_t i=0;i+32U<reports.size();++i)std::filesystem::remove(reports[i],error);
        core::log_format(core::LogLevel::Error,"Actor geometry anomaly: {}; diagnostic saved: {}",reason,path.string());
    } catch(const std::exception& error) {
        if(!staging.empty()){std::error_code ignored;std::filesystem::remove(staging,ignored);}
        try{core::log_format(core::LogLevel::Error,"Actor geometry diagnostic save failed: {}",error.what());}catch(...){}
    } catch(...) {if(!staging.empty()){std::error_code ignored;std::filesystem::remove(staging,ignored);}}
}
} // namespace

void configure_actor_geometry_reporting(const std::filesystem::path& directory,std::string_view identity) {
    std::scoped_lock lock(report_mutex);
    report_directory=directory;build_identity=identity;report_attempts=0;
}

struct ActorGeometryMonitor::State {
    struct Entry {
        std::weak_ptr<const RoadRenderMesh> owner;
        std::size_t cursor=0;
        bool checked=false,reported=false;
    };
    std::unordered_map<std::uint32_t,Entry> shared;
    std::uintptr_t value_base=0;
    std::size_t value_size=0,value_cursor=0;
    std::uint64_t value_revision=0;
    bool value_reported=false;
    ActorGeometryMonitorStats stats;

    Entry& entry(const std::shared_ptr<const RoadRenderMesh>& mesh,std::uint32_t key) {
        auto& result=shared[key];
        if(result.owner.owner_before(mesh) || mesh.owner_before(result.owner)) {
            result={};result.owner=mesh;
        }
        return result;
    }
    void scan(const RoadRenderMesh& mesh,std::size_t first,std::size_t count,
        const ActorGeometryContext& context,bool& reported) {
        std::size_t bad_index=0U,bad_count=0U;
        const char* bad_reason=nullptr;
        RoadRenderVertex observed{};
        for(std::size_t i=first;i<first+count;++i) {
            ++stats.checked_vertices;
            if(const auto* reason=violation(mesh.vertices[i]);reason && !reported) {
                if(!bad_count){bad_index=i;bad_reason=reason;observed=mesh.vertices[i];}
                ++bad_count;
            }
        }
        if(bad_count){stats.anomalies+=bad_count;reported=true;
            save_report(mesh,bad_index,context,bad_reason,observed,first,count,bad_count);}
    }
    std::size_t sample(const RoadRenderMesh& mesh,std::size_t& cursor,bool& reported,
        const ActorGeometryContext& context,std::size_t budget) {
        if(mesh.vertices.empty() || budget==0U)return 0U;
        cursor%=mesh.vertices.size();
        const auto count=std::min(budget,mesh.vertices.size()-cursor);
        scan(mesh,cursor,count,context,reported);
        cursor=(cursor+count)%mesh.vertices.size();
        return count;
    }
};

ActorGeometryMonitor::ActorGeometryMonitor():state_(std::make_unique<State>()){}
ActorGeometryMonitor::~ActorGeometryMonitor()=default;
ActorGeometryMonitorStats ActorGeometryMonitor::stats() const noexcept{return state_->stats;}
void ActorGeometryMonitor::check_generated(const RoadRenderMesh& mesh,const ActorGeometryContext& context) noexcept {
    bool reported=false;
    ++state_->stats.full_checks;
    state_->scan(mesh,0U,mesh.vertices.size(),context,reported);
}
void ActorGeometryMonitor::check_shared(const std::shared_ptr<const RoadRenderMesh>& mesh,
    const ActorGeometryContext& context) noexcept {
    if(!mesh || context.template_key>=road_actor_template_count)return;
    try {
        auto& entry=state_->entry(mesh,context.template_key);
        if(entry.checked)return;
        ++state_->stats.full_checks;
        state_->scan(*mesh,0U,mesh->vertices.size(),context,entry.reported);entry.checked=true;
    }catch(...){}
}
std::size_t ActorGeometryMonitor::sample_mesh(const RoadRenderMesh& mesh,std::uint64_t revision,
    const ActorGeometryContext& context,std::size_t budget) noexcept {
    const auto base=reinterpret_cast<std::uintptr_t>(mesh.vertices.data());
    if(state_->value_base!=base || state_->value_size!=mesh.vertices.size() || state_->value_revision!=revision) {
        state_->value_base=base;state_->value_size=mesh.vertices.size();state_->value_revision=revision;
        state_->value_cursor=0U;state_->value_reported=false;
    }
    return state_->sample(mesh,state_->value_cursor,state_->value_reported,context,budget);
}
std::size_t ActorGeometryMonitor::sample_shared(const std::shared_ptr<const RoadRenderMesh>& mesh,
    const ActorGeometryContext& context,std::size_t budget) noexcept {
    if(!mesh || context.template_key>=road_actor_template_count || budget==0U)return 0U;
    try {
        auto& entry=state_->entry(mesh,context.template_key);
        return state_->sample(*mesh,entry.cursor,entry.reported,context,budget);
    }catch(...){return 0U;}
}
} // namespace metroplex::graphics
