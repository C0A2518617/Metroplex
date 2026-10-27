#include "engine/app/snapshot_transport_cache.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
using namespace metroplex::app;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
    try {
        SnapshotTransportCache cache;
        const auto build=[&](std::string history,std::string feed,std::uint64_t bridge,std::uint64_t city) {
            std::string full="{\"type\":\"snapshot\"";
            const auto a=full.size(); full+=",\"history\":"+history; const auto b=full.size();
            full+=",\"other\":1";
            const auto c=full.size(); full+=",\"cityFeed\":"+feed; const auto d=full.size(); full+='}';
            return cache.prepare(full,{a,b},{c,d},history,feed,bridge,city);
        };
        auto first=build("{\"dates\":[]}","[]",1,1);
        require(!first.is_delta,"initial full snapshot was classified as delta");
        require(first.json.find("history")!=std::string::npos && first.json.find("cityFeed")!=std::string::npos,"first snapshot incomplete");
        // A failed first post is never committed.
        auto retry=build("{\"dates\":[]}","[]",1,1);
        require(retry.json==first.json,"failed first post omitted data");
        cache.commit(build("{\"dates\":[]}","[]",1,1));
        auto same=build("{\"dates\":[]}","[]",1,1);
        require(same.is_delta,"omitted domains were not classified as delta");
        require(same.json=="{\"type\":\"snapshot\",\"snapshotDelta\":true,\"other\":1}","unchanged fields were not omitted");
        require(!same.history && !same.feed,"unchanged domains were copied into the packet");
        cache.commit(std::move(same));
        auto retained=build("{\"dates\":[]}","[]",1,1);
        require(!retained.history && !retained.feed,"delta commit erased a retained domain");
        auto changed=build("{}","[]",1,1);
        require(changed.json.find("\"history\":{}")!=std::string::npos && changed.json.find("cityFeed")==std::string::npos,"explicit empty history was omitted");
        require(changed.history && *changed.history=="{}" && !changed.feed,
            "only changed history should own a cache update");
        require(first.json.find("snapshotDelta")==std::string::npos && first.history && first.feed,
            "full initial packet was marked partial or lacks cache updates");
        cache.invalidate();
        require(build("{\"dates\":[]}","[]",1,1).json==first.json,"failed post did not force full retry");
        cache.commit(build("{\"dates\":[]}","[]",1,1));
        require(build("{\"dates\":[]}","[]",2,1).json==first.json,"bridge reload did not force full snapshot");
        require(!build("{\"dates\":[]}","[]",2,1).is_delta,"bridge reload was classified as delta");
        require(build("{\"dates\":[]}","[]",1,2).json==first.json,"city change did not force full snapshot");
        require(!build("{\"dates\":[]}","[]",1,2).is_delta,"city change was classified as delta");
        auto empty=build("{\"dates\":[]}","[1]",1,1); cache.commit(std::move(empty));
        require(build("{\"dates\":[]}","[]",1,1).json.find("\"cityFeed\":[]")!=std::string::npos,"empty feed did not clear");
        auto escaped=build("{\"label\":\"cityFeed\\\" history\"}","[\"history\\\" cityFeed\"]",1,1);
        cache.commit(std::move(escaped));
        require(build("{\"label\":\"cityFeed\\\" history\"}","[\"history\\\" cityFeed\"]",1,1).json==
            "{\"type\":\"snapshot\",\"snapshotDelta\":true,\"other\":1}","embedded field names confused range removal");
        bool rejected=false;
        try { (void)cache.prepare("{}",{0,2},{1,2},"{}","[]",1,1); }
        catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"overlapping ranges were accepted");
        std::cout << "snapshot transport generations, retry and empty domains passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
