// This TU must compile without importing the presentation data model, even
// indirectly through persistence. A future accidental include fails here.
#define METROPLEX_FORBID_PRESENTATION_DATA_VISUALIZATION
#include "engine/persistence/world_save.h"
#include "engine/statistics/history.h"

#include <bit>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>

using namespace metroplex;
namespace {
using statistics::HistoryMetric;
static_assert(sizeof(HistoryMetric)==1U);
static_assert(static_cast<unsigned>(HistoryMetric::Population)==0U);
static_assert(static_cast<unsigned>(HistoryMetric::ChildPopulation)==52U);
static_assert(static_cast<unsigned>(HistoryMetric::TaxRateResidentialTarget)==61U);
static_assert(static_cast<unsigned>(HistoryMetric::FireServiceOutcome)==77U);
static_assert(static_cast<unsigned>(HistoryMetric::ConstructionStartsTotal)==82U);
static_assert(static_cast<unsigned>(HistoryMetric::PowerCapacity)==85U);
static_assert(static_cast<unsigned>(HistoryMetric::PowerLocalCapacity)==120U);
static_assert(static_cast<unsigned>(HistoryMetric::PopulationBirths)==131U);
static_assert(static_cast<unsigned>(HistoryMetric::MixedLandValue)==136U);
static_assert(static_cast<unsigned>(HistoryMetric::WasteLandfillRemaining)==143U);
static_assert(statistics::HistoryMetricCount==144U);
static_assert(statistics::HistoryMetricV1Count==52U && statistics::HistoryMetricV2Count==61U &&
    statistics::HistoryMetricV3Count==77U && statistics::HistoryMetricV4Count==82U &&
    statistics::HistoryMetricV5Count==85U && statistics::HistoryMetricV6Count==120U &&
    statistics::HistoryMetricV7Count==131U && statistics::HistoryMetricV8Count==136U);
static_assert(persistence::SaveFormatVersion==32U);
static_assert(persistence::MinimumCompatibleSaveFormatVersion==31U);
static_assert(std::is_same_v<decltype(persistence::WorldSaveState::history),statistics::HistoryPersistentState>);

void require(bool condition,const char* message) { if(!condition) throw std::runtime_error(message); }
using Bytes=std::vector<std::uint8_t>;
std::uint64_t integer(const Bytes& bytes,std::size_t at,unsigned count) {
    std::uint64_t result=0;
    for(unsigned i=0;i<count;++i) result|=static_cast<std::uint64_t>(bytes.at(at+i))<<(i*8U);
    return result;
}
void put(Bytes& bytes,std::size_t at,std::uint64_t value,unsigned count) {
    for(unsigned i=0;i<count;++i) bytes.at(at+i)=static_cast<std::uint8_t>(value>>(i*8U));
}
void append(Bytes& bytes,std::uint64_t value,unsigned count) {
    const auto at=bytes.size();bytes.resize(at+count);put(bytes,at,value,count);
}
std::uint64_t hash(const Bytes& bytes) {
    std::uint64_t value=1469598103934665603ULL;
    for(const auto byte:bytes) {value^=byte;value*=1099511628211ULL;}
    return value;
}
Bytes read(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
struct Fixture {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("metroplex-history-wire-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mplxsave");
    ~Fixture() {std::error_code error;std::filesystem::remove(path,error);}
};

// Independent little-endian chronology golden: solar hour, u64 count, then
// tick/year/month and the append-only f64 metric columns. No serializer calls.
Bytes chronology(unsigned metric_count) {
    Bytes bytes;
    append(bytes,std::bit_cast<std::uint64_t>(12.5),8);
    append(bytes,2U,8);
    for(unsigned sample=0;sample<2;++sample) {
        append(bytes,80U+sample*8U,8);append(bytes,1950U,8);append(bytes,1U+sample,1);
        for(unsigned metric=0;metric<metric_count;++metric)
            append(bytes,std::bit_cast<std::uint64_t>(metric+.125+sample*.25),8);
    }
    return bytes;
}

void core_store() {
    statistics::HistoryStore store(2U,8U);
    std::array<double,statistics::HistoryMetricCount> values{};
    require(store.record_month(80U,1950U,1U,values),"first dated sample");
    const auto revision=store.revision();
    require(store.record_month(81U,1950U,1U,values) && store.revision()==revision,
        "unchanged current month preserves revision");
    values[0]=120.0;
    require(store.record_month(82U,1950U,1U,values) && store.samples().size()==1U,
        "same month replaces rather than appends");
    require(store.record_month(88U,1950U,2U,values),"second month");
    require(!store.record_month(89U,1949U,12U,values),"reject backwards calendar");
    require(store.record_month(96U,1950U,3U,values) && store.samples().front().month==2U,
        "bounded history evicts oldest month");
    auto state=store.capture_persistent_state();
    statistics::HistoryStore restored;
    require(restored.restore_persistent_state(state) && restored.series(HistoryMetric::Population)==store.series(HistoryMetric::Population),
        "neutral store restore preserves series");
    state.samples[0].values[0]=std::numeric_limits<double>::infinity();
    require(!restored.restore_persistent_state(state) && restored.samples().size()==2U,
        "invalid restore preserves prior state");
}

void save_wire() {
    auto state=std::make_unique<persistence::WorldSaveState>();
    state->solar_hour=12.5;
    const auto clear_hash = persistence::authoritative_state_hash(*state);
    state->weather = 2U; state->snow_cover = .625;
    require(persistence::authoritative_state_hash(*state) == clear_hash, "weather changed authoritative state");
    for(unsigned i=0;i<2;++i) {
        statistics::HistorySnapshot sample;
        sample.tick=80U+i*8U;sample.year=1950U;sample.month=static_cast<std::uint8_t>(1U+i);
        for(unsigned metric=0;metric<144U;++metric) sample.values[metric]=metric+.125+i*.25;
        state->history.samples.push_back(sample);
    }
    const auto saved_hash = persistence::authoritative_state_hash(*state);
    const auto continuation_hash = persistence::simulation_continuation_hash(*state);
    state->solar_hour = 19.0;
    state->rail.metrics.operations_ms = 1.25;
    require(persistence::authoritative_state_hash(*state) != saved_hash, "save hash retains wall time");
    require(persistence::simulation_continuation_hash(*state) == continuation_hash,
        "wall time does not change the simulation continuation hash");
    state->history.samples[0].values[0] += 1.0;
    require(persistence::simulation_continuation_hash(*state) != continuation_hash,
        "dated history changes the continuation hash");
    state->history.samples[0].values[0] -= 1.0;
    ++state->rail.metrics.passenger_trips;
    require(persistence::simulation_continuation_hash(*state) != continuation_hash,
        "passenger totals change the continuation hash");
    --state->rail.metrics.passenger_trips;
    state->solar_hour = 12.5;
    state->rail.metrics.operations_ms = 0.0;
    Fixture fixture;
    persistence::SaveError error;
    require(persistence::save_world(fixture.path,*state,nullptr,&error),error.message.c_str());
    const auto bytes=read(fixture.path);
    const auto sections=static_cast<unsigned>(integer(bytes,20U,4));
    std::size_t chronology_entry=0;
    for(unsigned i=0;i<sections;++i) {
        const auto entry=40U+32U*i;
        if(integer(bytes,entry,4)==static_cast<unsigned>(persistence::SaveSectionId::Chronology)) chronology_entry=entry;
    }
    require(chronology_entry!=0 && integer(bytes,chronology_entry+4U,4)==9U,"chronology section id/version unchanged");
    const auto offset=static_cast<std::size_t>(integer(bytes,chronology_entry+8U,8));
    const auto length=static_cast<std::size_t>(integer(bytes,chronology_entry+16U,8));
    require(Bytes(bytes.begin()+offset,bytes.begin()+offset+length)==chronology(144U),"chronology golden wire bytes unchanged");
    auto restored=std::make_unique<persistence::WorldSaveState>();
    require(persistence::load_world(fixture.path,*restored,nullptr,&error),error.message.c_str());
    require(restored->solar_hour==12.5 && restored->history.samples.size()==2U,"chronology envelope roundtrip");
    require(restored->has_weather && restored->weather == 2U && restored->snow_cover == .625,
        "weather and snow cover did not survive save/load");
    for(unsigned i=0;i<2;++i) require(restored->history.samples[i].values==state->history.samples[i].values,"all current metric values roundtrip");

    // Rebuild historical chronology payloads in an otherwise current envelope;
    // each legacy reader must retain dates/core samples and unavailable tails.
    constexpr unsigned legacy_counts[]{52U,61U,77U,82U,85U,120U,131U,136U};
    for(unsigned version=1;version<=8;++version) {
        Bytes legacy(bytes.begin(),bytes.begin()+40U+32U*sections);
        for(unsigned i=0;i<sections;++i) {
            const auto entry=40U+32U*i;
            const auto old_offset=static_cast<std::size_t>(integer(bytes,entry+8U,8));
            const auto old_size=static_cast<std::size_t>(integer(bytes,entry+16U,8));
            const bool history=entry==chronology_entry;
            const auto payload=history ? chronology(legacy_counts[version-1]) :
                Bytes(bytes.begin()+old_offset,bytes.begin()+old_offset+old_size);
            if(history) put(legacy,entry+4U,version,4);
            put(legacy,entry+8U,legacy.size(),8);put(legacy,entry+16U,payload.size(),8);
            put(legacy,entry+24U,hash(payload),8);
            legacy.insert(legacy.end(),payload.begin(),payload.end());
        }
        put(legacy,24U,legacy.size(),8);put(legacy,32U,0,8);put(legacy,32U,hash(legacy),8);
        {std::ofstream output(fixture.path,std::ios::binary|std::ios::trunc);
         output.write(reinterpret_cast<const char*>(legacy.data()),static_cast<std::streamsize>(legacy.size()));}
        require(persistence::load_world(fixture.path,*restored,nullptr,&error),error.message.c_str());
        require(restored->history.samples.size()==2U && restored->history.samples[1].month==2U &&
            restored->history.samples[1].values[0]==.375,"legacy core dates/values retained");
        for(const auto& sample:restored->history.samples)
            for(unsigned metric=legacy_counts[version-1];metric<144U;++metric)
                require(sample.values[metric]==-1.0,"legacy unavailable tail remains sentinel");
    }
}
}
int main() {
    try {core_store();save_wire();std::cout<<"Neutral history/store and chronology wire contracts passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
