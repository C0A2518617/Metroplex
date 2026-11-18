#include "engine/ui/web_message_contract.h"
#include "engine/game/new_world_request_contract.h"
#include "engine/graphics/visual_tuning_schema.h"
#include "engine/app/station_extension_ui.h"
#include "engine/app/station_construction.h"
#include <limits>

#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (condition) return;
    std::cerr << "line " << line << ": CHECK(" << expression << ") failed\n";
    ++failures;
}

#define CHECK(expression) check((expression), #expression, __LINE__)

} // namespace

int run_glass_v2_contract_tests() {
    using metroplex::ui::validate_web_message;
    unsigned checks=0,contractFailures=0;
    const auto check=[&](const std::string& json,bool expected){++checks;const auto r=validate_web_message(json);
        if(r.accepted!=expected){++contractFailures;std::cerr<<"unexpected contract result: "<<json<<" : "<<r.error<<'\n';}};
    const std::string begin=R"({"type":"nativeGlassBegin","version":2,"serial":1,"epoch":1,"nonce":1,"count":1,"theme":"glass","viewportWidth":1536,"viewportHeight":864,"dpr":1.25,"opacity":0.35,"reducedMotion":false,"highContrast":false,"reduceTransparency":false})";
    const std::string surface=R"({"type":"nativeGlassSurface","version":2,"serial":1,"epoch":1,"nonce":1,"index":0,"id":1,"parentId":0,"zOrder":0,"x":10,"y":20,"width":100,"height":40,"radius":20,"clipLeft":10,"clipTop":20,"clipRight":110,"clipBottom":60,"hovered":false,"pressed":false})";
    const std::string commit=R"({"type":"nativeGlassCommit","version":2,"serial":1,"epoch":1,"nonce":1,"count":1})";
    const auto change=[](std::string s,const std::string& from,const std::string& to){const auto at=s.find(from);if(at==std::string::npos)throw 1;s.replace(at,from.size(),to);return s;};
    check(begin,true);check(surface,true);check(commit,true);
    for(const auto& [from,to]:std::vector<std::pair<std::string,std::string>>{
        {"\"version\":2","\"version\":1"},{"\"serial\":1","\"serial\":0"},
        {"\"epoch\":1","\"epoch\":0"},{"\"nonce\":1","\"nonce\":1.5"},
        {"\"count\":1","\"count\":33"},{"\"count\":1","\"count\":-1"},
        {"\"dpr\":1.25","\"dpr\":0"},{"\"opacity\":0.35","\"opacity\":1.01"},
        {"\"opacity\":0.35","\"opacity\":-0.01"},{"\"reducedMotion\":false","\"reducedMotion\":0"},
        {"\"highContrast\":false","\"highContrast\":true"},{"\"reduceTransparency\":false","\"reduceTransparency\":true"},
        {"\"theme\":\"glass\"","\"theme\":\"modern\""},{"\"theme\":\"glass\"","\"theme\":\"glass-low\""},
        {"\"nonce\":1","\"nonce\":1,\"nonce\":2"},{"\"nonce\":1","\"nonce\":1,\"surfaces\":[]"}})
        check(change(begin,from,to),false);
    check(change(begin,"\"opacity\":0.35","\"opacity\":0"),true);
    check(change(begin,"\"opacity\":0.35","\"opacity\":1"),true);
    check(change(change(begin,"\"count\":1","\"count\":0"),"\"theme\":\"glass\"","\"theme\":\"glass-low\""),true);
    for(const auto& [from,to]:std::vector<std::pair<std::string,std::string>>{
        {"\"index\":0","\"index\":32"},{"\"id\":1","\"id\":0"},{"\"parentId\":0","\"parentId\":1"},
        {"\"zOrder\":0","\"zOrder\":32"},{"\"x\":10","\"x\":-1"},{"\"width\":100","\"width\":0"},
        {"\"radius\":20","\"radius\":21"},{"\"clipLeft\":10","\"clipLeft\":11"},
        {"\"clipBottom\":60","\"clipBottom\":61"},{"\"pressed\":false","\"pressed\":\"false\""},
        {"\"id\":1","\"id\":1,\"id\":2"},{"\"id\":1","\"id\":{\"id\":1}"}})
        check(change(surface,from,to),false);
    check(change(commit,"\"count\":1","\"count\":33"),false);
    check(change(commit,"\"nonce\":1,",""),false);
    check(commit+" trailing",false);
    check(begin.substr(0,begin.size()-1)+",\"unknown\":0}",false);
    check(begin.substr(0,begin.size()-1)+",\"requestId\":"+std::string(2200,'1')+"}",false);
    // Existing command schemas retain their original boundary.
    check(R"({"type":"uiLocale","language":"ja"})",true);
    check(R"({"type":"uiLocale","language":"fr"})",true);
    check(R"({"type":"uiLocale","language":"zh-CN"})",true);
    check(R"({"type":"uiLocale","language":"ar"})",false);
    check(R"({"type":"uiLocale","language":"ja","surfaces":[]})",false);
    std::cout<<"{\"checksPassed\":"<<checks-contractFailures<<",\"checksFailed\":"<<contractFailures<<"}\n";
    return contractFailures?1:0;
}


int main() {
    using metroplex::ui::validate_web_message;
    for(const auto* kind:{"WaterIntakePump","WellPump","SewageOutfall","SewageLiftStation"})
        CHECK(validate_web_message(std::string{"{\"type\":\"utilityFacility\",\"kind\":\""}+kind+"\"}").accepted);
    CHECK(validate_web_message(R"({"type":"setThemeColors","themeColor":"#38cfff","themeAccentColor":"#D4F8FF"})").accepted);
    CHECK(!validate_web_message(R"({"type":"setThemeColors","themeColor":"#38cfff","themeAccentColor":"blue"})").accepted);
    CHECK(!validate_web_message(R"({"type":"setThemeColors","themeColor":"#38cfff"})").accepted);
    CHECK(validate_web_message(R"({"type":"control","name":"RailStationIsland"})").accepted);
    for(const auto mode:{"KeepEndpoints","FollowTerrain"})
        CHECK(validate_web_message("{\"type\":\"roadHeightMode\",\"mode\":\""+std::string(mode)+"\"}").accepted);
    for(const auto json:{
        R"({"type":"roadHeightMode"})",R"({"type":"roadHeightMode","mode":"Unknown"})",
        R"({"type":"roadHeightMode","mode":1})",R"({"type":"roadHeightMode","mode":"KeepEndpoints","extra":true})",
        R"({"type":"roadHeightMode","mode":"KeepEndpoints","mode":"FollowTerrain"})"})
        CHECK(!validate_web_message(json).accepted);
    for(const auto json:{
        R"({"type":"infoOverlayOpacity","value":0.25,"commit":false})",
        R"({"type":"infoOverlayOpacity","value":1.5,"commit":true})",
        R"({"type":"infoOverlayOpacity","value":0.75,"commit":false,"protocolVersion":1,"requestId":2})",
        R"({"type":"ready"})",R"({"type":"hudReady"})"})
        CHECK(validate_web_message(json).accepted);
    for(const auto json:{
        R"({"type":"infoOverlayOpacity","value":0.24,"commit":false})",
        R"({"type":"infoOverlayOpacity","value":1.51,"commit":true})",
        R"({"type":"infoOverlayOpacity","value":"1","commit":false})",
        R"({"type":"infoOverlayOpacity","value":1,"commit":0})",
        R"({"type":"infoOverlayOpacity","value":1})",
        R"({"type":"infoOverlayOpacity","commit":true})",
        R"({"type":"infoOverlayOpacity","value":1,"commit":true,"extra":1})",
        R"({"type":"hudReady","extra":true})",
        R"({"type":"hudReady","protocolVersion":2})",
        R"({"type":"hudReady","type":"ready"})"})
        CHECK(!validate_web_message(json).accepted);
    for(const auto mode:{"None","Contours","Heatmap"}) CHECK(metroplex::ui::validate_web_message("{\"type\":\"terrainVisualization\",\"mode\":\""+std::string(mode)+"\"}").accepted);
    for(const auto json:{R"({"type":"terrainVisualization","mode":"SceneDepth"})",R"({"type":"terrainVisualization","mode":1})",R"({"type":"terrainVisualization"})",R"({"type":"terrainVisualization","mode":"None","mode":"Heatmap"})",R"({"type":"terrainVisualization","mode":"None","extra":true})"}) CHECK(!metroplex::ui::validate_web_message(json).accepted);
    for(const auto& descriptor:metroplex::graphics::visual_tuning_descriptors()) {
        CHECK(validate_web_message("{\"type\":\"visualTuning\",\"key\":\""+
            std::string(descriptor.key)+"\",\"value\":0}").accepted);
    }
    CHECK(!validate_web_message(R"({"type":"visualTuning","key":"not-a-tuning-key","value":0})").accepted);
    for(const auto& preset:metroplex::game::new_world_request::presets) {
        CHECK(metroplex::ui::validate_web_message("{\"type\":\"newWorldPreset\",\"presetId\":\""+std::string(preset.id)+"\"}").accepted);
    }
    const std::string natural_create=R"({"type":"newWorldCreate","requestId":"city-1","cityName":"自然市🌆","presetId":"NaturalTerrainV1","difficulty":"Normal","startPreset":"Empty","tutorialEnabled":true})";
    // Only the creation receipt ID has a different type; protocol validation
    // must remain shared with every other command.
    auto with_protocol=natural_create;
    with_protocol.insert(1,R"("protocolVersion":1,)");
    CHECK(metroplex::ui::validate_web_message(with_protocol).accepted);
    with_protocol=natural_create;with_protocol.insert(1,R"("protocolVersion":2,)");
    CHECK(!metroplex::ui::validate_web_message(with_protocol).accepted);
    with_protocol=natural_create;with_protocol.insert(1,R"("protocolVersion":"1",)");
    CHECK(!metroplex::ui::validate_web_message(with_protocol).accepted);

    CHECK(metroplex::ui::validate_web_message(natural_create).accepted);
    CHECK(metroplex::ui::validate_web_message(natural_create+std::string(65536-natural_create.size(),' ')).accepted);
    const auto invalid_create=[&](std::string_view from,std::string_view to) {
        auto json=natural_create;json.replace(json.find(from),from.size(),to);
        CHECK(!metroplex::ui::validate_web_message(json).accepted);
    };
    invalid_create("自然市🌆",R"(\uD800)");
    invalid_create("自然市🌆",R"(City\nName)");
    invalid_create("自然市🌆",std::string(97,'x'));
    invalid_create("city-1",std::string(65,'x'));
    invalid_create("\"tutorialEnabled\":true","\"tutorialEnabled\":\"true\"");
    invalid_create("\"tutorialEnabled\":true","\"tutorialEnabled\":true,\"infiniteFunds\":\"yes\"");
    invalid_create("\"tutorialEnabled\":true","\"tutorialEnabled\":true,\"unlockAll\":1");
    invalid_create("\"tutorialEnabled\":true","\"tutorialEnabled\":true,\"freeMoney\":true");
    {
        auto with_options=natural_create;
        with_options.replace(with_options.find("\"tutorialEnabled\":true"),22,"\"tutorialEnabled\":true,\"infiniteFunds\":true,\"unlockAll\":false");
        CHECK(metroplex::ui::validate_web_message(with_options).accepted);
    }
    invalid_create("\"presetId\":\"NaturalTerrainV1\"","\"presetId\":\"NaturalTerrainV1\",\"presetId\":\"Japan\"");
    for(const auto& json:std::vector<std::string>{
        R"({"type":"newWorldPreset","presetId":"Natural"})",
        R"({"type":"newWorldPreset","presetId":"naturalterrainv1"})",
        R"({"type":"newWorldPreset","presetId":"NaturalTerrainV1","presetId":"Japan"})",
        R"({"type":"newWorldPreset","presetId":17})",
        R"({"type":"newWorldCreate","requestId":1,"cityName":"City","presetId":"NaturalTerrainV1","difficulty":"Normal","startPreset":"Empty","tutorialEnabled":true})",
        R"({"type":"newWorldCreate","requestId":"city-1","cityName":"City","presetId":"NaturalTerrainV1","difficulty":"Impossible","startPreset":"Empty","tutorialEnabled":true})",
        natural_create+std::string(65536,' ')}) CHECK(!metroplex::ui::validate_web_message(json).accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"tutorialResume"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"newGameGuide","enabled":true})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"timeSimulation","mode":"city"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"timeSimulation","mode":"observation"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"timeSimulation","mode":"invalid"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"timeSimulation"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"tutorialResume","mode":"city"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"newGameGuide","enabled":"true"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"railService","action":"addType","serviceId":1,"serviceType":"Freight"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"railService","action":"addType","serviceId":1,"serviceType":"freight"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"railService","action":"addType","serviceId":0,"serviceType":"Freight"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"railService","action":"addType","serviceId":1,"serviceType":"Cargo"})").accepted);
    for(const auto& message : {
        R"({"type":"utilityFacility","kind":"RadioMast"})",
        R"({"type":"utilityFacility","kind":"TelecomTower"})",
        R"({"type":"utilityFacility","kind":"ServerFarm"})",
        R"({"type":"cityNetworks","action":"policy","freightRoadAllocation":0.2,"freightRailAllocation":0.6})",
        R"({"type":"regionalNetwork","action":"create","name":"東市"})",
        R"({"type":"regionalNetwork","action":"assignChunk","municipality":2,"chunk":0})",
        R"({"type":"regionalNetwork","action":"tax","municipality":2,"propertyTaxRate":0.025,"incomeTaxRate":0.01,"salesTaxRate":0.008})",
        R"({"type":"regionalNetwork","action":"agreement","first":1,"second":2,"service":1,"costShareFirst":0.5})",
        R"({"type":"regionalNetwork","action":"remove","municipality":2})",
        R"({"type":"municipalityBrush","active":true,"mode":"paint","radius":48,"target":0})",
        R"({"type":"municipalityBrush","active":true,"mode":"erase","radius":256})",
        R"({"type":"municipalityBrush","active":false})",
        R"({"type":"municipalityHistory","action":"undo"})",
        R"({"type":"selectMunicipality","municipality":3})"})
        CHECK(metroplex::ui::validate_web_message(message).accepted);
    for(const auto& message : {
        R"({"type":"cityNetworks","action":"policy","freightRoadAllocation":2,"freightRailAllocation":0.6})",
        R"({"type":"regionalNetwork","action":"assignChunk","municipality":0,"chunk":0})",
        R"({"type":"regionalNetwork","action":"tax","municipality":2,"propertyTaxRate":0.3,"incomeTaxRate":0.01,"salesTaxRate":0.008})",
        R"({"type":"regionalNetwork","action":"agreement","first":1,"second":2,"service":3,"costShareFirst":0.5})",
        R"({"type":"regionalNetwork","action":"remove","municipality":0})",
        R"({"type":"municipalityBrush","mode":"paint"})",
        R"({"type":"municipalityBrush","active":true,"mode":"fill"})",
        R"({"type":"municipalityBrush","active":true,"radius":4})",
        R"({"type":"municipalityBrush","active":true,"target":-1})",
        R"({"type":"municipalityHistory","action":"redo"})",
        R"({"type":"selectMunicipality","municipality":0})"})
        CHECK(!metroplex::ui::validate_web_message(message).accepted);

    for (unsigned purpose=0;purpose<=5;++purpose)
        CHECK(metroplex::ui::validate_web_message("{\"type\":\"visualRenderPreset\",\"purpose\":"+std::to_string(purpose)+",\"requestId\":1}").accepted);
    for(const auto invalid : {R"({"type":"visualRenderPreset"})",R"({"type":"visualRenderPreset","purpose":-1})",R"({"type":"visualRenderPreset","purpose":6})",R"({"type":"visualRenderPreset","purpose":1.5})",R"({"type":"visualRenderPreset","purpose":"1"})",R"({"type":"visualRenderPreset","purpose":1,"graphics":"High"})"})
        CHECK(!metroplex::ui::validate_web_message(invalid).accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"audioTest"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"ja"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"en"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"fr"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"zh-CN"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"es-419"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"ar"})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"uiLocale","language":"en-US"})").accepted);
    CHECK(metroplex::ui::validate_web_message(R"({"type":"focusBuilding","id":1,"generation":1})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"focusBuilding","id":1,"generation":0})").accepted);
    CHECK(!metroplex::ui::validate_web_message(R"({"type":"focusBuilding","id":1})").accepted);
    using metroplex::ui::validate_web_message;
    // Native glass must pass the same outer trusted WebView contract as actual JS.
    const std::string native_glass_legal = R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON";
    const auto native_glass_validated = validate_web_message(native_glass_legal);
    CHECK(native_glass_validated.accepted);
    CHECK(native_glass_validated.type == "nativeGlassToolbar");
    const auto native_glass_roundtrip = validate_web_message(native_glass_validated.command->to_json());
    CHECK(native_glass_roundtrip.accepted);
    CHECK(native_glass_roundtrip.command->to_json() == native_glass_validated.command->to_json());
    CHECK(validate_web_message(R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"modern","visible":false,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON").accepted);
    CHECK(validate_web_message(R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass-low","visible":false,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON").accepted);
    CHECK(validate_web_message(R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":false,"x":-100,"y":900,"width":0,"height":0,"radius":0,"clipLeft":0,"clipTop":0,"clipRight":0,"clipBottom":0,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON").accepted);
    CHECK(validate_web_message(R"JSON({"type":"nativeGlassToolbar","version":1,"serial":4294967295,"epoch":9007199254740991,"nonce":4294967295,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":true,"pressed":true})JSON").accepted);
    // Reject all required fields.
    for (const auto* message : {
        R"JSON({"version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false})JSON"
    }) CHECK(!validate_web_message(message).accepted);
    // Reject type, range, duplicate, extra, nonfinite and geometry boundaries.
    for (const auto* message : {
        R"JSON({"type":"nativeGlassToolbar","version":0,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":2,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1.5,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":"1","serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":0,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":-1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1.5,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":4294967296,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":"1","epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":0,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1.5,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":9007199254740992,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":0,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1.5,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":4294967296,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"Glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"unknown","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":1,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":"true","x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":0,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":"false","pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":0})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":0,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":0.49,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":4.01,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":"1","hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":0,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":16385,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":0,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":16385,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":-1,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":2000,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":"100","y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":-1,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":1081,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":0,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":7,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":1921,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":0,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":7,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":1081,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":-1,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":41,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":-1,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":801,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":100,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":1921,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":-1,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":981,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":900,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":1081,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false,"extra":true})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":100,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false,"serial":2})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":1e999,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":NaN,"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON",
        R"JSON({"type":"nativeGlassToolbar","version":1,"serial":1,"epoch":1,"nonce":1,"theme":"glass","visible":true,"x":{"value":100},"y":900,"width":700,"height":80,"radius":40,"clipLeft":100,"clipTop":900,"clipRight":800,"clipBottom":980,"viewportWidth":1920,"viewportHeight":1080,"dpr":1,"hovered":false,"pressed":false})JSON"
    }) CHECK(!validate_web_message(message).accepted);
    CHECK(!validate_web_message(std::string(2048U,' ')+native_glass_legal).accepted);
    CHECK(!validate_web_message(R"({"type":"nativeGlassToolbarUnknown"})").accepted);


    for (const auto* action : {"clear", "delete", "cabView"})
        CHECK(validate_web_message(std::string{"{\"type\":\"trainSelection\",\"action\":\""} + action +
            "\",\"selectionToken\":\"train-12\"}").accepted);
    CHECK(!validate_web_message(R"({"type":"trainSelection","action":"delete"})").accepted);
    CHECK(!validate_web_message(R"({"type":"trainSelection","action":"delete","selectionToken":""})").accepted);
    CHECK(!validate_web_message(R"({"type":"trainSelection","action":"delete","selectionToken":12})").accepted);
    CHECK(!validate_web_message(R"({"type":"trainSelection","action":"replace","selectionToken":"train-12"})").accepted);
    CHECK(!validate_web_message(R"({"type":"trainSelection","action":"delete","selectionToken":"train-12","serviceId":1})").accepted);

    // Explicit withdrawal is zero-only and never implicitly suspends a service.
    CHECK(validate_web_message(R"({"type":"railService","action":"setTrainsets","serviceId":1,"trainsets":0})").accepted);
    for (const auto cars : {3, 6, 8, 10}) {
        const auto command = R"({"type":"railService","action":"setFormation","serviceId":1,"cars":)" +
            std::to_string(cars) + "}";
        CHECK(validate_web_message(command).accepted);
    }
    // Car counts are validated by the engine against the vehicle catalog; the
    // contract only bounds them to a positive integer.
    CHECK(validate_web_message(R"({"type":"railService","action":"setFormation","serviceId":1,"cars":5})").accepted);
    CHECK(!validate_web_message(R"({"type":"railService","action":"setFormation","serviceId":1,"cars":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"railService","action":"setFormation","serviceId":1,"cars":2.5})").accepted);
    CHECK(!validate_web_message(R"({"type":"railService","action":"setFormation","serviceId":1})").accepted);

    // Route sheet (路線シート) commands.
    for (const auto* message : {
        R"({"type":"railService","action":"setStopPlatform","serviceId":1,"stopIndex":0,"delta":1})",
        R"({"type":"railService","action":"setStopPlatform","serviceId":1,"stopIndex":3,"delta":-1})",
        R"({"type":"railService","action":"setStationStop","serviceId":1,"stationId":7,"stop":false})",
        R"({"type":"railService","action":"setStationStop","serviceId":1,"stationId":7,"stop":true})",
        R"({"type":"railService","action":"duplicateType","serviceId":1})",
        R"({"type":"railService","action":"addType","serviceId":1,"serviceType":"Custom"})",
        R"({"type":"railService","action":"setVehicle","serviceId":1,"vehicleType":"mtpx_1326","cars":6})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1,"factor":1})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1,"factor":10})"})
        CHECK(validate_web_message(message).accepted);
    for (const auto* message : {
        R"({"type":"railService","action":"setStopPlatform","serviceId":1,"stopIndex":0})",
        R"({"type":"railService","action":"setStopPlatform","serviceId":1,"stopIndex":0,"delta":2})",
        R"({"type":"railService","action":"setStopPlatform","serviceId":1,"stopIndex":-1,"delta":1})",
        R"({"type":"railService","action":"setStationStop","serviceId":1,"stationId":7})",
        R"({"type":"railService","action":"setStationStop","serviceId":1,"stationId":7,"stop":"no"})",
        R"({"type":"railService","action":"setStationStop","serviceId":1,"stop":true})",
        R"({"type":"railService","action":"setVehicle","serviceId":1,"cars":6})",
        R"({"type":"railService","action":"setVehicle","serviceId":1,"vehicleType":"","cars":6})",
        R"({"type":"railService","action":"setVehicle","serviceId":1,"vehicleType":"mtpx_1326"})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1,"factor":0})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1,"factor":11})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1,"factor":1.5})",
        R"({"type":"railService","action":"setReservationFactor","serviceId":1})",
        R"({"type":"railService","action":"duplicateType","serviceId":1,"loop":true})"})
        CHECK(!validate_web_message(message).accepted);
    for (const auto* message : {
        R"({"type":"railService","action":"setTrainsets","serviceId":1})",
        R"({"type":"railService","action":"setTrainsets","serviceId":1,"trainsets":1})",
        R"({"type":"railService","action":"setTrainsets","serviceId":1,"trainsets":-1})",
        R"({"type":"railService","action":"setTrainsets","serviceId":1,"trainsets":"0"})",
        R"({"type":"railService","action":"setTrainsets","serviceId":1,"trainsets":0.5})"})
        CHECK(!validate_web_message(message).accepted);
    metroplex::rail::RailService withdrawal{};
    withdrawal.state=metroplex::rail::RailOperatingState::Active;
    CHECK(!metroplex::app::station_extension_withdrawal_allowed(withdrawal,0));
    withdrawal.state=metroplex::rail::RailOperatingState::Suspended;
    CHECK(metroplex::app::station_extension_withdrawal_allowed(withdrawal,0));
    CHECK(!metroplex::app::station_extension_withdrawal_allowed(withdrawal,1));
    CHECK(!metroplex::app::station_extension_withdrawal_allowed(withdrawal,std::numeric_limits<double>::quiet_NaN()));
    withdrawal.state=metroplex::rail::RailOperatingState::Disconnected;
    CHECK(!metroplex::app::station_extension_withdrawal_allowed(withdrawal,0));
    CHECK(metroplex::app::station_extension_topology_code(metroplex::rail::RailStationExtensionStatus::ActiveService)=="ActiveService");
    CHECK(metroplex::app::station_extension_service_state(withdrawal.state)=="Disconnected");

    CHECK(validate_web_message(R"({"type":"stationModule","action":"preview","stationId":1,"kind":0,"slotId":1})").accepted);
    CHECK(validate_web_message(R"({"type":"stationModule","action":"preview","stationId":1,"kind":1,"slotId":2})").accepted);
    CHECK(validate_web_message(R"({"type":"stationModule","action":"previewRemove","stationId":1,"moduleId":9007199254740991})").accepted);
    CHECK(validate_web_message(R"({"type":"stationModule","action":"apply","stationId":1,"previewRevision":1})").accepted);
    CHECK(validate_web_message(R"({"type":"stationModule","action":"cancel"})").accepted);
    for(const auto* message:{
        R"({"type":"stationModule","action":"preview","stationId":4294967296,"kind":0,"slotId":1})",
        R"({"type":"stationModule","action":"preview","stationId":1,"kind":2,"slotId":1})",
        R"({"type":"stationModule","action":"preview","stationId":1,"kind":0.5,"slotId":1})",
        R"({"type":"stationModule","action":"preview","stationId":1,"kind":0,"slotId":0})",
        R"({"type":"stationModule","action":"preview","stationId":1,"kind":0,"slotId":1,"anarchy":true})",
        R"({"type":"stationModule","action":"previewRemove","stationId":1,"moduleId":9007199254740992})",
        R"({"type":"stationModule","action":"previewRemove","stationId":1,"moduleId":-1})",
        R"({"type":"stationModule","action":"apply","stationId":1,"previewRevision":1,"cost":0})",
        R"({"type":"stationModule","action":"apply","stationId":1,"previewRevision":1,"slotId":1})",
        R"({"type":"stationModule","action":"apply","stationId":1,"previewRevision":0})",
        R"({"type":"stationModule","action":"cancel","stationId":1})"})CHECK(!validate_web_message(message).accepted);

    for (const auto cars : {3U, 8U, 10U, 12U, 15U})
        CHECK(validate_web_message("{\"type\":\"railStationPlatformCars\",\"cars\":" + std::to_string(cars) + "}").accepted);
    for (const auto* cars : {"0", "2", "20", "-1", "3.5"})
        CHECK(!validate_web_message(std::string("{\"type\":\"railStationPlatformCars\",\"cars\":") + cars + "}").accepted);
    using metroplex::app::island_station_construction_cost;
    using metroplex::app::station_platform_length;
    using metroplex::rail::RailStationLayout;
    CHECK(island_station_construction_cost(2400.0, 65.0) == 2400.0);
    CHECK(island_station_construction_cost(2400.0, 285.0) == 2400.0 * (285.0 / 65.0));
    CHECK(station_platform_length(RailStationLayout::IslandTwoTrack, 8U) == 165.0);
    CHECK(station_platform_length(RailStationLayout::LocalThreeCar, 15U) == 0.0);
    CHECK(station_platform_length(RailStationLayout::CentralTenCar, 15U) == 0.0);

    // Station extension has an engine-owned preset and preview revision.
    for (const auto cars : {3U, 8U, 10U, 12U, 15U}) {
        CHECK(validate_web_message("{\"type\":\"stationExtension\",\"action\":\"preview\",\"stationId\":42,\"cars\":" + std::to_string(cars) + "}").accepted);
        CHECK(validate_web_message("{\"type\":\"stationExtension\",\"action\":\"apply\",\"stationId\":42,\"cars\":" + std::to_string(cars) + ",\"previewRevision\":3}").accepted);
    }
    CHECK(validate_web_message(R"({"type":"stationExtension","action":"cancel"})").accepted);
    for (const auto* message : {
        R"({"type":"stationExtension","action":"preview","stationId":0,"cars":8})",
        R"({"type":"stationExtension","action":"preview","stationId":1.5,"cars":8})",
        R"({"type":"stationExtension","action":"preview","stationId":1,"cars":7})",
        R"({"type":"stationExtension","action":"preview","stationId":1,"cars":"8"})",
        R"({"type":"stationExtension","action":"preview","stationId":1})",
        R"({"type":"stationExtension","action":"apply","stationId":1,"cars":8})",
        R"({"type":"stationExtension","action":"apply","stationId":1,"cars":8,"previewRevision":0})",
        R"({"type":"stationExtension","action":"apply","stationId":1,"cars":8,"previewRevision":1.5})",
        R"({"type":"stationExtension","action":"preview","stationId":1,"cars":8,"valid":true})",
        R"({"type":"stationExtension","action":"preview","stationId":1,"cars":8,"cost":0})",
        R"({"type":"stationExtension","action":"relocate","stationId":1,"cars":8})"})
        CHECK(!validate_web_message(message).accepted);

    // A meltdown identifies a real generator; its radius and kind are native authority.
    CHECK(validate_web_message(R"({"type":"utilityFacility","kind":"NuclearPowerPlant"})").accepted);
    CHECK(validate_web_message(R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":0.01})").accepted);
    CHECK(validate_web_message(R"({"type":"disaster","action":"meltdown","generatorId":9007199254740991,"severity":1})").accepted);
    CHECK(validate_web_message(R"({"type":"disaster","action":"trigger","kind":0,"radius":100,"severity":0.5})").accepted);
    CHECK(!validate_web_message(R"({"type":"disaster","action":"trigger","kind":6,"radius":100,"severity":0.5})").accepted);
    for (const auto* message : {
        R"({"type":"disaster","action":"meltdown","severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":0,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":-1,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":1.5,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":"1","severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":true,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":9007199254740992,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":1e309,"severity":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":1})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":0})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":0.009})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":1.001})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":"1"})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":null})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":1e309})",
        R"({"type":"disaster","action":"meltdown","generatorId":1,"severity":1,"unknownField":true})"})
        CHECK(!validate_web_message(message).accepted);
    // The citizen tab is a valid finance observation, even though it is not a
    // prerequisite for the first-city course. Do not reject its real UI event.
    CHECK(validate_web_message(R"({"type":"tutorialFinance","action":"citizen"})").accepted);
    CHECK(!validate_web_message(R"({"type":"tutorialFinance","action":"unknown"})").accepted);
    CHECK(validate_web_message(R"({"type":"terrainSettings","radius":8,"strength":0.5,"falloff":"Constant"})").accepted);
    CHECK(!validate_web_message(R"({"type":"terrainSettings","radius":8,"strength":0.5,"falloff":"Sharp"})").accepted);
    // Use the exact payloads emitted by the construction trays. Required keys
    // must agree with both allowed_keys and the native dispatch, not "value".
    for (const auto* message : {
        R"({"type":"zoneStyle","density":1})",
        R"({"type":"zoneStyle","density":4})",
        R"({"type":"zoningDepth","depth":12})",
        R"({"type":"roadElevation","height":6})",
        R"({"type":"roadGridSpacing","spacing":48})"})
        CHECK(validate_web_message(message).accepted);
    for (const auto* type : {"zoneStyle", "zoningDepth", "roadElevation", "roadGridSpacing"}) {
        CHECK(!validate_web_message(std::string("{\"type\":\"") + type + "\"}").accepted);
        CHECK(!validate_web_message(std::string("{\"type\":\"") + type + "\",\"value\":1}").accepted);
    }
    CHECK(!validate_web_message(R"({"type":"zoneStyle","density":5})").accepted);
    CHECK(!validate_web_message(R"({"type":"zoningDepth","depth":0})").accepted);
    CHECK(validate_web_message(R"({"type":"focusRoad","segmentId":3902})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusRoad"})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusRoad","segmentId":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusRoad","segmentId":1.5})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusRoad","segmentId":"3902"})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusRoad","segmentId":9007199254740992})").accepted);
    CHECK(validate_web_message(R"({"type":"photoFocus","u":0.25,"v":0.7})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoFocus","u":1.01,"v":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoFocus","u":0})").accepted);
    CHECK(validate_web_message(R"({"type":"photoSettings","autofocus":false,"depth":345,"range":72,"blur":0.65,"grade":0.4})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoSettings","autofocus":true,"depth":0,"range":72,"blur":1,"grade":1})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoSettings","autofocus":true,"depth":20,"range":72,"blur":3,"grade":1})").accepted);
    CHECK(validate_web_message(R"({"type":"photoTime","minutes":337,"running":false})").accepted);
    CHECK(validate_web_message(R"({"type":"photoTime","minutes":1439,"running":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoTime","minutes":1440,"running":false})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoTime","minutes":0.5,"running":false})").accepted);
    CHECK(validate_web_message(R"({"type":"photoMode","enabled":true})").accepted);
    CHECK(validate_web_message(R"({"type":"photoWeather","weather":"Rain"})").accepted);
    CHECK(validate_web_message(R"({"type":"photoWeather","weather":"Snow"})").accepted);
    CHECK(validate_web_message(R"({"type":"photoDetail","enabled":false})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoDetail","enabled":1})").accepted);
    CHECK(validate_web_message(R"({"type":"photoCamera","key":"fov","value":80})").accepted);
    CHECK(validate_web_message(R"({"type":"photoCamera","key":"pitch","value":90})").accepted);
    CHECK(validate_web_message(R"({"type":"photoCamera","key":"yaw","value":360})").accepted);
    CHECK(validate_web_message(R"({"type":"photoCamera","key":"height","value":250000})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoCamera","key":"fov","value":29})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoCamera","key":"pitch","value":91})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoCamera","key":"height","value":-5})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoCamera","key":"roll","value":45})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoCamera","key":"yaw","value":"90"})").accepted);
    CHECK(validate_web_message(R"({"type":"photoMode","enabled":false})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoMode","enabled":"true"})").accepted);
    CHECK(!validate_web_message(R"({"type":"photoMode"})").accepted);
    for (const auto* kind : {"VendingMachine","Tree","Bench","RecyclingBins","FlowerBed","Driftwood","SandFence","BeachSign","Tetrapod","FishingBoat","Boardwalk","Remove"})
        CHECK(validate_web_message(std::string("{\"type\":\"propTool\",\"kind\":\"")+kind+"\"}").accepted);
    CHECK(!validate_web_message(R"({"type":"propTool","kind":"Unknown"})").accepted);
    CHECK(!validate_web_message(R"({"type":"propTool"})").accepted);
    CHECK(validate_web_message(R"({"type":"propSettings","mode":"Row","spacing":3,"align":true})").accepted);
    CHECK(validate_web_message(R"({"type":"propSettings","mode":"Single","spacing":0.5,"align":false})").accepted);
    CHECK(!validate_web_message(R"({"type":"propSettings","mode":"Curve","spacing":3,"align":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"propSettings","mode":"Row","spacing":0,"align":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"propSettings","mode":"Row","spacing":31,"align":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"propSettings","mode":"Row","spacing":3})").accepted);

    const auto japanese = validate_web_message(
        R"({"type":"renameBuilding","id":2,"name":"ニューパレス大町"})");
    CHECK(japanese.accepted);
    CHECK(japanese.type == "renameBuilding");
    CHECK(japanese.command->to_json().find("ニューパレス大町") != std::string::npos);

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
        R"({"type":"assetBuilder","action":"placeComponent","componentKind":8,"startX":1,"startY":0,"startZ":2,"endX":5,"endY":0,"endZ":3,"yaw":0})").accepted);
    CHECK(validate_web_message(
        R"({"type":"assetBuilder","action":"loadTowerMk2"})").accepted);
    CHECK(!validate_web_message(
        R"({"type":"assetBuilder","action":"moveComponent","componentKind":8,"startX":1,"startY":0,"startZ":2,"yaw":0})").accepted);
    CHECK(validate_web_message(
        R"({"type":"assetBuilder","action":"addAppearance","targetAppearance":0})").accepted);
    CHECK(validate_web_message(
        R"({"type":"assetBuilder","action":"setAppearance","targetAppearance":0,"appearanceName":"Slate and glass","appearanceWeight":2,"appearanceSlot":1,"appearanceTexture":"tile_roof","appearanceR":0.2,"appearanceDoubleSided":false})").accepted);
    CHECK(validate_web_message(
        R"({"type":"assetBuilder","action":"selectAppearanceSlot","appearanceSlot":2})").accepted);
    CHECK(!validate_web_message(
        R"({"type":"assetBuilder","action":"setAppearance","appearanceWeigth":2})").accepted);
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
        R"({"type":"utilityFacility","kind":"RecyclingCenter"})").accepted);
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
    CHECK(validate_web_message(R"({"type":"utilityReport","enabled":true})").accepted);
    CHECK(validate_web_message(R"({"type":"focusUtility","target":"district","id":1,"network":0})").accepted);
    CHECK(validate_web_message(R"({"type":"focusUtility","target":"facility","id":9,"network":4})").accepted);
    CHECK(!validate_web_message(R"({"type":"utilityReport","enabled":1})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusUtility","target":"district","id":0,"network":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusUtility","target":"district","id":1,"network":5})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusUtility","target":"other","id":1,"network":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"focusUtility","target":"district","id":9007199254740992,"network":0})").accepted);

    CHECK(!validate_web_message(R"({"type":"control","type":"ready","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"type":"control","name":"MainQuit","admin":true})").accepted);
    CHECK(!validate_web_message(R"({"type":"unknown"})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeTax","category":7,"rate":0.1})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeTax","category":0,"rate":1e999})").accepted);
    CHECK(!validate_web_message(R"({"type":"pointer","phase":"down","button":8,"x":0,"y":0,"viewportWidth":1,"viewportHeight":1})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","tracks":2,"elevation":"Flying"})").accepted);
    CHECK(validate_web_message(R"({"type":"railTrackConfig","height":-12})").accepted);
    CHECK(validate_web_message(R"({"type":"railTrackConfig","height":30})").accepted);
    CHECK(validate_web_message(R"({"type":"railTrackConfig","tracks":1,"height":-3})").accepted);
    CHECK(validate_web_message(R"({"type":"railTrackConfig","tracks":2,"elevation":"Underground"})").accepted);
    CHECK(validate_web_message(R"({"type":"railTrackConfig","tracks":4})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","tracks":0})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","tracks":5})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","tracks":1.5})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig"})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","height":-13})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","height":31})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","height":"-6"})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","height":0,"tracks":3})").accepted);
    CHECK(!validate_web_message(R"({"type":"railTrackConfig","height":0,"elevation":"Flying"})").accepted);
    CHECK(!validate_web_message(R"({"type":"terrainSettings","radius":8,"strength":0.5,"falloff":{"mode":"Smooth"}})").accepted);
    CHECK(!validate_web_message(R"({"protocolVersion":2,"requestId":1,"type":"control","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"protocolVersion":1,"requestId":0,"type":"control","name":"MainQuit"})").accepted);
    CHECK(!validate_web_message(R"({"type":"financeDebt","action":"issue","amount":100000})").accepted);
    CHECK(!validate_web_message(R"({"type":"railService","action":"setFare","serviceId":7,"fare":"free"})").accepted);
    CHECK(!validate_web_message(R"({"type":"newGamePreset","value":"FundedRail"})").accepted);
    CHECK(!validate_web_message(R"({"type":"utilityFacility","kind":"Park"})").accepted);
    CHECK(validate_web_message(R"({"type":"utilityFacility","kind":"WaterTowerSmall"})").accepted);
    CHECK(validate_web_message(R"({"type":"utilityFacility","kind":"WaterTowerMedium"})").accepted);
    CHECK(validate_web_message(R"({"type":"utilityFacility","kind":"WaterTowerLarge"})").accepted);
    CHECK(validate_web_message(R"({"type":"utilityFacility","kind":"SewagePlantCompact"})").accepted);
    CHECK(!validate_web_message(R"({"type":"deleteSave"})").accepted);
    CHECK(!validate_web_message(R"({"type":"deleteAllSaves","scope":"settings"})").accepted);

    const auto canonical = validate_web_message(
        R"({"type":"renameBuilding","name":"fake \"id\":999","id":2})");
    CHECK(canonical.accepted);
    CHECK(canonical.command->to_json().find(R"("id":999)") == std::string::npos);

    std::string oversized(65U * 1024U, 'x');
    CHECK(!validate_web_message(oversized).accepted);

    CHECK(run_glass_v2_contract_tests()==0);
    if (failures != 0) return 1;
    std::cout << "web message contract passed\n";
    return 0;
}
