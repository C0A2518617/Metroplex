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
            std::string full="{\"type\":\"snapshot\",\"protocolVersion\":1,\"cityFeedSession\":1";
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
        require(same.json.find("\"snapshotRetainedFields\":[\"history\",\"other\",\"cityFeed\"]")!=std::string::npos,"unchanged fields were not omitted");
        require(same.revision==2 && same.json.find("\"snapshotBaseRevision\":1")!=std::string::npos,"delta revision sequence wrong");
        require(!same.history && !same.feed,"unchanged domains were copied into the packet");
        cache.commit(std::move(same));
        auto retained=build("{\"dates\":[]}","[]",1,1);
        require(!retained.history && !retained.feed,"delta commit erased a retained domain");
        auto changed=build("{}","[]",1,1);
        require(changed.json.find("\"history\":{}")!=std::string::npos && changed.json.find("\"cityFeed\":")==std::string::npos,"explicit empty history was omitted");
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
        require(build("{\"label\":\"cityFeed\\\" history\"}","[\"history\\\" cityFeed\"]",1,1).is_delta,"embedded field names confused range removal");

        // Exercise the general protocol independently of legacy serializer spans.
        SnapshotTransportCache generic;
        const std::string metadata=R"("type":"snapshot","protocolVersion":1,"cityFeedSession":7)";
        const auto prepare=[&](const std::string& fields) {
            return generic.prepare("{"+metadata+fields+"}",{},{},"{}","[]",4,7);
        };
        generic.commit(prepare(R"(,"scalar":3,"object":{"a":[true,null,"escaped\\\"text"]},"removed":9)"));
        auto delta=prepare(R"(,"object":{"a":[true,null,"escaped\\\"text"]},"scalar":3,"added":false)" );
        require(delta.is_delta,"general fields did not produce delta");
        require(delta.json.find(R"("snapshotRetainedFields":["object","scalar"])" )!=std::string::npos,"retained list or reordered lookup wrong");
        require(delta.json.find("removed")==std::string::npos,"absent current field was retained");
        require(delta.json.find(R"("added":false)")!=std::string::npos,"new field omitted");
        require(delta.json.find(R"("snapshotRevision":2)")!=std::string::npos && delta.json.find(R"("cityFeedSession":7)")!=std::string::npos,"identity metadata omitted");
        require(delta.revision==2,"first delta revision wrong");
        require(prepare(R"(,"scalar":4)").revision==2,"uncommitted revision advanced");
        // An uncommitted preparation must not become the comparison baseline.
        (void)prepare(R"(,"scalar":4)");
        require(prepare(R"(,"scalar":3)").is_delta,"prepare mutated committed baseline");
        generic.commit(std::move(delta));
        require(prepare(R"(,"scalar":3)").json.find(R"("snapshotBaseRevision":2)")!=std::string::npos,"committed base revision not advanced");
        auto clearing=prepare(R"(,"object":{},"scalar":null,"added":false)");
        require(clearing.json.find(R"("object":{})")!=std::string::npos && clearing.json.find(R"("scalar":null)")!=std::string::npos,"explicit empty/null clear omitted");
        generic.commit(prepare(R"(,"value":{"x":1})"));
        require(!prepare(R"(,"value":{ "x":1})").is_delta,"value byte changes treated as equal");
        generic.commit(prepare(R"(,"a\"b":1,"line\nname":2)"));
        require(prepare(R"(,"a\"b":1,"line\nname":2)").json.find(R"(["a\"b","line\u000aname"])")!=std::string::npos,"retained field names escaped incorrectly");
        const std::string invalid[] = {
            R"(,"x":1,"x":2)", R"(,"x":1,"\u0078":2)",
            R"(,"x":{"a":1,"a":2})", R"(,"x":[1,])", R"(,"x":01)",
            R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"a":9})",
            R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9,"\u0061":10})",
            R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9,"j":10,"k":11,"l":12,"m":13,"n":14,"o":15,"p":16,"p":17})",
            R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9,"j":10,"k":11,"l":12,"m":13,"n":14,"o":15,"p":16,"q":17,"\u0061":18})",
            R"(,"x":1e)", R"(,"x":"\q")", R"(,"x":{"a":1,})",
            R"(,"snapshotDelta":true)", R"(,"snapshotRetainedFields":[])"
        };
        require(prepare(R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9})").cacheable,
            "valid object rejected at duplicate-check transition");
        require(prepare(R"(,"x":{"a":1,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9,"j":10,"k":11,"l":12,"m":13,"n":14,"o":15,"p":16,"q":17})").cacheable,
            "valid object rejected at 16-field duplicate-check transition");
        for(const auto& fields:invalid) {
            auto invalid_packet=prepare(fields);
            require(!invalid_packet.is_delta && !invalid_packet.cacheable,"ambiguous JSON optimized");
            generic.commit(std::move(invalid_packet));
            require(!prepare(R"(,"x":1)").is_delta,"invalid full committed a usable baseline");
            generic.commit(prepare(R"(,"x":1)"));
        }
        std::string deep=",\"x\":"+std::string(65,'[')+"0"+std::string(65,']');
        require(!prepare(deep).cacheable,"depth bound ignored");
        auto missing=generic.prepare(R"({"type":"snapshot","value":1})",{},{},"{}","[]",4,7);
        require(!missing.cacheable && !missing.is_delta,"missing protocol identity optimized");
        auto trailing=generic.prepare("{"+metadata+"} trailing",{},{},"{}","[]",4,7);
        require(!trailing.cacheable,"trailing junk accepted");
        // Committed offsets belong to the full payload, even when the wire
        // packet is much smaller and the serializer buffer is then destroyed.
        const std::string large(4096,'z');
        generic.commit(prepare(",\"long\":\""+large+"\",\"tail\":42"));
        auto reordered=prepare(",\"tail\":42,\"long\":\""+large+"\",\"new\":1");
        require(reordered.json.find(R"("snapshotRetainedFields":["tail","long"])")!=std::string::npos,
            "cached offsets failed across reordered fields");
        generic.commit(std::move(reordered));
        // An abandoned preparation with different positions must not replace
        // the committed index. Its owned storage dies before the next prepare.
        { auto abandoned=prepare(R"(,"long":"short","tail":0)"); (void)abandoned; }
        require(prepare(",\"long\":\""+large+"\",\"tail\":42").json.find(R"(["long","tail"])")!=std::string::npos,
            "uncommitted field index contaminated baseline");
        generic.commit(prepare(R"(,"tail":42,"long":"short")"));
        require(prepare(R"(,"long":"short","tail":42)").json.find(R"(["long","tail"])")!=std::string::npos,
            "committed short payload kept stale large offsets");
        generic.commit(prepare(R"(,"x":1)"));
        auto lost=prepare(R"(,"x":1)");
        const auto lost_revision=lost.revision;
        generic.commit(std::move(lost)); // Post succeeded, but client lost delivery.
        require(prepare(R"(,"x":1)").json.find("\"snapshotBaseRevision\":"+std::to_string(lost_revision))!=std::string::npos,
            "missed delivery cannot be detected by client base revision");
        generic.invalidate();
        require(prepare(R"(,"x":1)").revision==1 && !prepare(R"(,"x":1)").is_delta,"invalidate did not reset revision");
        auto exhausted=prepare(R"(,"x":1)");
        exhausted.revision=9007199254740991ULL;
        generic.commit(std::move(exhausted));
        auto rollover=prepare(R"(,"x":1)");
        require(!rollover.is_delta && rollover.revision==1,"JS safe integer exhaustion did not reset full baseline");
        bool rejected=false;
        try { (void)cache.prepare("{}",{0,2},{1,2},"{}","[]",1,1); }
        catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"overlapping ranges were accepted");
        std::cout << "snapshot transport generations, retry and empty domains passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
