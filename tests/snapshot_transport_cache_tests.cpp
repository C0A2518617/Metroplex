#include "engine/app/snapshot_transport_cache.h"
#include "engine/assets/json_value.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
using namespace metroplex::app;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
using metroplex::assets::json::JsonParser;
using metroplex::assets::json::JsonValue;
const JsonValue* owned_test_member(const JsonValue::Object& object, const std::string& name) {
    for (const auto& [key, value] : object) if (key == name) return &value;
    return nullptr;
}
bool owned_test_equal_json(const JsonValue& a, const JsonValue& b) {
    if (a.value.index() != b.value.index()) return false;
    if (const auto* object = a.object()) {
        const auto& other = *b.object();
        if (object->size() != other.size()) return false;
        for (const auto& [key, value] : *object) {
            const auto* match = owned_test_member(other, key);
            if (!match || !owned_test_equal_json(value, *match)) return false;
        }
        return true;
    }
    if (const auto* array = a.array()) {
        const auto& other = *b.array();
        if (array->size() != other.size()) return false;
        for (std::size_t i = 0; i < array->size(); ++i)
            if (!owned_test_equal_json((*array)[i], other[i])) return false;
        return true;
    }
    if (a.string()) return *a.string() == *b.string();
    if (a.number()) return *a.number() == *b.number();
    if (const auto* boolean = std::get_if<bool>(&a.value)) return *boolean == std::get<bool>(b.value);
    return true;
}
JsonValue owned_test_parse_json(const std::string& text) {
    JsonValue result;
    require(JsonParser(text).parse(result, nullptr), "wire JSON did not parse");
    return result;
}
// Apply the protocol's retained-field list as a client would, ignoring transport metadata.
JsonValue owned_test_apply_wire(const std::string& text, const JsonValue::Object& baseline) {
    auto wire = owned_test_parse_json(text);
    require(wire.object() != nullptr, "wire JSON was not an object");
    JsonValue result; result.value = JsonValue::Object{};
    auto& fields = std::get<JsonValue::Object>(result.value);
    if (const auto* retained = owned_test_member(*wire.object(), "snapshotRetainedFields")) {
        require(retained->array() != nullptr, "retained fields were not an array");
        for (const auto& name : *retained->array()) {
            require(name.string() != nullptr, "retained field was not a name");
            const auto* value = owned_test_member(baseline, *name.string());
            require(value != nullptr, "retained field missing from baseline");
            fields.emplace_back(*name.string(), *value);
        }
    }
    for (const auto& [name, value] : *wire.object()) {
        if (name != "snapshotDelta" && name != "snapshotRevision" &&
            name != "snapshotBaseRevision" && name != "snapshotRetainedFields")
            fields.emplace_back(name, value);
    }
    return result;
}
int main() {
    try {
        SnapshotTransportCache cache;
        const auto build=[&](std::string history,std::string feed,std::uint64_t bridge,std::uint64_t city) {
            std::string full="{\"type\":\"snapshot\",\"protocolVersion\":1,\"cityFeedSession\":1";
            const auto a=full.size(); full+=",\"history\":"+history; const auto b=full.size();
            full+=",\"other\":1";
            const auto c=full.size(); full+=",\"cityFeed\":"+feed; const auto d=full.size(); full+='}';
            return cache.prepare(std::move(full),{a,b},{c,d},history,feed,bridge,city);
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
        // The original string is destroyed before either full or delta is inspected.
        SnapshotTransportCache owned_test_cache;
        const std::string owned_test_payload(65536, 'z');
        const auto owned_test_make = [&](int counter) {
            std::string owned_test_input = "{" + metadata + ",\"large\":\"" + owned_test_payload +
                "\",\"nested\":{\"items\":[1,true,null]},\"counter\":" +
                std::to_string(counter) + "}";
            return owned_test_cache.prepare(std::move(owned_test_input), {}, {}, "{}", "[]", 8, 9);
        };
        const auto owned_test_expected = [&](int counter) {
            return owned_test_parse_json("{" + metadata + ",\"large\":\"" + owned_test_payload +
                "\",\"nested\":{\"items\":[1,true,null]},\"counter\":" +
                std::to_string(counter) + "}");
        };
        auto owned_test_full = owned_test_make(1);
        require(owned_test_full.cacheable && !owned_test_full.is_delta, "moved full was not cacheable");
        auto owned_test_client = owned_test_apply_wire(owned_test_full.json, {});
        require(owned_test_equal_json(owned_test_client, owned_test_expected(1)), "moved full changed client state");
        owned_test_cache.commit(std::move(owned_test_full));
        auto owned_test_delta = owned_test_make(2);
        require(owned_test_delta.is_delta && owned_test_delta.revision == 2, "moved delta was not produced");
        auto owned_test_updated = owned_test_apply_wire(owned_test_delta.json, *owned_test_client.object());
        require(owned_test_equal_json(owned_test_updated, owned_test_expected(2)), "moved delta changed client state");
        owned_test_cache.commit(std::move(owned_test_delta));
        { auto owned_test_abandoned = owned_test_make(3); require(owned_test_abandoned.is_delta, "abandoned post was not a delta"); }
        owned_test_cache.invalidate();
        auto owned_test_retry = owned_test_make(3);
        require(!owned_test_retry.is_delta && owned_test_retry.revision == 1, "invalidated retry was not full");
        require(owned_test_equal_json(owned_test_apply_wire(owned_test_retry.json, {}), owned_test_expected(3)), "retry changed client state");
        const std::string owned_test_malformed = "{" + metadata + ",\"x\":[1,]} trailing";
        auto owned_test_fallback = [&] {
            std::string owned_test_bad_input = owned_test_malformed;
            return owned_test_cache.prepare(std::move(owned_test_bad_input), {}, {}, "{}", "[]", 8, 9);
        }();
        require(!owned_test_fallback.cacheable && !owned_test_fallback.is_delta && owned_test_fallback.full_fields.empty() &&
            owned_test_fallback.json == owned_test_malformed, "malformed fallback was not verbatim");
        bool rejected=false;
        try { (void)cache.prepare("{}",{0,2},{1,2},"{}","[]",1,1); }
        catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"overlapping ranges were accepted");
        std::cout << "snapshot transport generations, retry and empty domains passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
