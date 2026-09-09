#include "engine/ui/web_message_contract.h"

#include <iostream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (condition) return;
    std::cerr << "line " << line << ": CHECK(" << expression << ") failed\n";
    ++failures;
}

#define CHECK(expression) check((expression), #expression, __LINE__)

} // namespace

int main() {
    using metroplex::ui::validate_web_message;

    const auto japanese = validate_web_message(
        R"({"type":"renameBuilding","id":2,"name":"ニューパレス大町"})");
    CHECK(japanese.accepted);
    CHECK(japanese.type == "renameBuilding");
    CHECK(japanese.canonical_json.find("ニューパレス大町") != std::string::npos);

    CHECK(validate_web_message(
        R"({"type":"pointer","phase":"down","button":0,"x":10,"y":20,"viewportWidth":1920,"viewportHeight":1080})").accepted);
    CHECK(validate_web_message(
        R"({"type":"pointer","phase":"cancel","button":2,"x":10,"y":20,"viewportWidth":1920,"viewportHeight":1080})").accepted);
    CHECK(validate_web_message(
        R"({"type":"pointer","phase":"move","button":2,"x":30,"y":40,"viewportWidth":1920,"viewportHeight":1080})").accepted);
    CHECK(validate_web_message(
        R"({"type":"pointer","phase":"move","button":1,"x":30,"y":40,"viewportWidth":1920,"viewportHeight":1080})").accepted);
    CHECK(!validate_web_message(
        R"({"type":"pointer","phase":"move","button":-1,"x":30,"y":40,"viewportWidth":1920,"viewportHeight":1080})").accepted);
    CHECK(validate_web_message(
        R"({"type":"financeTax","category":3,"rate":0.102})").accepted);
    CHECK(validate_web_message(
        R"({"type":"assetBuilder","action":"preview","name":"station","positionX":12.5,"facadeDoubleSided":true})").accepted);
    CHECK(validate_web_message(
        R"({"protocolVersion":1,"requestId":42,"type":"assist","name":"FacilityPositionSnap"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"financeDebt","action":"issue","amount":100000,"termYears":10})").accepted);
    CHECK(validate_web_message(
        R"({"type":"railService","action":"toggleStop","serviceId":7,"stopIndex":2})").accepted);
    CHECK(validate_web_message(
        R"({"type":"newGamePreset","value":"RailReady"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"Landfill"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"WasteIncinerator"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"PocketPark"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"StationPlaza"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"MegaSolar"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"WindTurbine"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"utilityFacility","kind":"LargeWindTurbine"})").accepted);
    CHECK(validate_web_message(
        R"({"type":"deleteSave","id":"city:city-alpha:manual:0"})").accepted);
    CHECK(validate_web_message(R"({"type":"deleteAllSaves"})").accepted);

    CHECK(!validate_web_message(R"({"type":"control","type":"ready","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"type":"control","name":"MainQuit","admin":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"unknown"})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeTax","category":7,"rate":0.1})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeTax","category":0,"rate":1e999})").accepted);
    CHECK(!validate_web_message(R"({"type":"pointer","phase":"down","button":8,"x":0,"y":0,"viewportWidth":1,"viewportHeight":1})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","tracks":2,"elevation":"Flying"})").accepted);
    CHECK(!validate_web_message(R"({"type":"terrainSettings","radius":8,"strength":0.5,"falloff":{"mode":"Smooth"}})").accepted);
    CHECK(!validate_web_message(R"({"protocolVersion":2,"requestId":1,"type":"control","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"protocolVersion":1,"requestId":0,"type":"control","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeDebt","action":"issue","amount":100000})").accepted);
    CHECK(!validate_web_message(R"({"type":"railService","action":"setFare","serviceId":7,"fare":"free"})").accepted);
    CHECK(!validate_web_message(R"({"type":"newGamePreset","value":"FundedRail"})").accepted);
    CHECK(!validate_web_message(R"({"type":"utilityFacility","kind":"Park"})").accepted);
    CHECK(!validate_web_message(R"({"type":"deleteSave"})").accepted);
    CHECK(!validate_web_message(R"({"type":"deleteAllSaves","scope":"settings"})").accepted);

    const auto canonical = validate_web_message(
        R"({"type":"renameBuilding","name":"fake \"id\":999","id":2})");
    CHECK(canonical.accepted);
    CHECK(canonical.canonical_json.find(R"("id":999)") == std::string::npos);

    std::string oversized(65U * 1024U, 'x');
    CHECK(!validate_web_message(oversized).accepted);

    if (failures != 0) return 1;
    std::cout << "web message contract passed\n";
    return 0;
}
