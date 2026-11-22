#include "engine/ui/web_command_queue.h"
#include "engine/ui/rml_construction_state.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

using metroplex::ui::ValidatedWebCommand;
using metroplex::ui::WebCommandQueue;
using metroplex::ui::validate_web_message;
static_assert(!std::is_default_constructible_v<ValidatedWebCommand>);
static_assert(!std::is_constructible_v<ValidatedWebCommand, std::string>);

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
ValidatedWebCommand command(std::string_view json) {
    auto result = validate_web_message(json);
    if (!result.accepted || !result.command) throw std::runtime_error("valid command rejected: " + result.error + " / " + std::string(json));
    return std::move(*result.command);
}
void reject(std::string_view json) {
    auto result = validate_web_message(json);
    if (result.accepted || result.command || result.error.empty())
        throw std::runtime_error("rejected input exposed a command: " + std::string(json));
}
}

int main() try {
    auto rename = command(R"({"type":"renameBuilding","name":"fake \"id\":999 / \u6771\u4eac \ud83d\ude89","id":2})");
    require(rename.string("type") == "renameBuilding", "type lost");
    require(rename.number("id") == 2.0, "string content spoofed id");
    require(rename.string("name") == "fake \"id\":999 / 東京 🚉", "Unicode/escape decoding changed");
    require(!rename.string("id") && !rename.number("name") && !rename.boolean("id") &&
        !rename.string("absent"), "typed access coerced a value");
    auto roundtrip = command(rename.to_json());
    require(roundtrip.string("name") == rename.string("name") &&
        roundtrip.number("id") == rename.number("id"), "diagnostic export changed values");
    auto nul = command(R"({"type":"renameBuilding","id":3,"name":"a\u0000b"})");
    require(nul.string("name") == std::string("a\0b", 3), "decoded string truncated at NUL");
    const auto money = command(R"({"protocolVersion":1,"requestId":12,"type":"railService","action":"setFare","serviceId":7,"fare":1.25e2})");
    require(money.string("action") == "setFare" && money.number("serviceId") == 7.0 &&
        money.number("fare") == 125.0 && money.number("requestId") == 12.0, "rail command changed");
    const auto pointer = command(R"({"type":"pointer","phase":"move","button":2,"x":1.25,"y":-2.5,"viewportWidth":1920,"viewportHeight":1080})");
    require(pointer.number("x") == 1.25 && pointer.number("y") == -2.5, "pointer numbers changed");
    const auto boolean = command(R"({"type":"uiInputCapture","modal":true,"text":false,"pointer":true})");
    require(boolean.boolean("modal") == true && boolean.boolean("text") == false &&
        !boolean.number("modal"), "boolean command changed");
    const auto native = command(R"({"type":"control","name":"MainQuit"})");
    require(native.string("name") == "MainQuit", "retained control changed");
    metroplex::ui::ConstructionValue retained;
    require(metroplex::ui::ConstructionJson(R"({"regionalTransport":{"tool":3,"status":"2 stops","pendingStops":[4,5],"costs":{"busStop":20}}})").update(retained),
        "retained transport snapshot rejected");
    require(retained["regionalTransport"].n("tool",-1)==3 &&
        retained["regionalTransport"]["pendingStops"].list.size()==2 &&
        retained["regionalTransport"]["costs"].n("busStop")==20,
        "retained transport placement, line stops and price lost");

    // Both retained construction and the React roads tray emit this existing
    // action. It must survive the shared validated boundary.
    const auto narrow = command(R"({"type":"roadBuilder","action":"selectNarrowLane"})");
    require(narrow.string("action") == "selectNarrowLane", "narrow road action changed");
    const auto station_street = command(R"({"type":"roadBuilder","action":"selectStationStreet"})");
    require(station_street.string("action") == "selectStationStreet", "station street road action changed");
    reject(R"({"type":"roadBuilder","action":"selectNarrowLanes"})");
    reject(R"({"type":"roadBuilder","action":"selectNarrowLane","unknown":true})");

    for (auto json : {
        R"({"type":"ready","type":"ready"})", R"({"type":"ready","\u0074ype":"ready"})",
        R"({"type":"ready","unknown":1})", R"({"type":"ready"} true)",
        R"({"type":"renameBuilding","id":2,"name":"\ud800"})",
        R"({"type":"renameBuilding","id":2,"name":"\udc00"})",
        R"({"type":"renameBuilding","id":2,"name":"\ud800\u0041"})",
        R"({"type":"renameBuilding","id":2,"name":"\uZZZZ"})",
        R"({"type":"renameBuilding","id":2,"name":"\x41"})",
        R"({"type":"renameBuilding","id":1e999,"name":"x"})",
        R"({"type":"renameBuilding","id":NaN,"name":"x"})",
        R"({"type":"renameBuilding","id":Infinity,"name":"x"})",
        R"({"type":"renameBuilding","id":"2","name":"x"})",
        R"({"type":"renameBuilding","id":2,"name":{}})",
        R"({"type":"renameBuilding","id":2,"name":null})",
        R"({"type":"uiInputCapture","modal":1})", R"({"type":"unknownCommand","name":"MainQuit"})",
        R"({"protocolVersion":2,"type":"ready"})"
    }) reject(json);
    reject("{\"type\":\"renameBuilding\",\"id\":2,\"name\":\"" + std::string(129, 'a') + "\"}");
    reject("{\"type\":\"renameBuilding\",\"id\":2,\"name\":\"" + std::string(2049, 'a') + "\"}");
    reject("{\"" + std::string(65, 'a') + "\":true}");
    std::string many = "{\"type\":\"ready\"";
    for (unsigned i = 0; i < 96; ++i) many += ",\"k" + std::to_string(i) + "\":0";
    reject(many + "}");
    std::string at_limit = R"({"type":"ready"})";
    at_limit.resize(64U * 1024U, ' ');
    require(validate_web_message(at_limit).accepted, "64KiB boundary rejected");
    reject(at_limit + " ");

    WebCommandQueue queue;
    require(!queue.pop(), "empty pop returned a command");
    {
        std::string source = R"({"type":"renameBuilding","id":42,"name":"owned"})";
        require(queue.push(command(source)), "queue rejected first command");
        source.assign(4096, 'x');
    }
    auto owned = queue.pop();
    require(owned && owned->string("name") == "owned" && owned->number("id") == 42.0,
        "command depends on dead input buffer");
    for (std::size_t i = 0; i < WebCommandQueue::capacity; ++i) {
        require(queue.push(command("{\"type\":\"renameBuilding\",\"id\":" +
            std::to_string(i + 1) + ",\"name\":\"queued\"}")), "queue filled too early");
    }
    require(!queue.push(command(R"({"type":"ready"})")), "queue exceeded bound");
    require(queue.size() == WebCommandQueue::capacity, "overflow changed queue");
    for (std::size_t i = 0; i < WebCommandQueue::capacity; ++i) {
        auto next = queue.pop();
        require(next && next->number("id") == static_cast<double>(i + 1), "FIFO order changed");
    }
    require(!queue.pop(), "queue failed to drain");
    require(queue.push(std::move(rename)), "queue did not refill");
    queue.clear();
    require(queue.size() == 0 && !queue.pop(), "city transition clear retained commands");
    std::cout << "typed UI commands and bounded queue passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
