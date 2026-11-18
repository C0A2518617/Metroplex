#include "engine/ui/money_format.h"
#include "engine/ui/locale_catalog.h"
#include "engine/ui/rml_construction.h"
#include "engine/ui/rml_mesh_renderer.h"
#include "engine/ui/rml_construction_state.h"
#include "engine/core/log.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <format>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::ui {
namespace {
std::string escape_markup(std::string_view text) {
    std::string out;
    for(const char c:text) { if(c=='&')out+="&amp;";else if(c=='<')out+="&lt;";else if(c=='>')out+="&gt;";else if(c=='\"')out+="&quot;";else if(c=='\'')out+="&#39;";else out+=c; }
    return out;
}
std::string control(std::string_view name) { return "{\"type\":\"control\",\"name\":\""+std::string(name)+"\"}"; }
std::string assist(std::string_view name) { return "{\"type\":\"assist\",\"name\":\""+std::string(name)+"\"}"; }
std::string json_string(std::string_view text) {
    std::string out="\"";for(char c:text){if(c=='\\' || c=='\"')out+='\\';if(c=='\n')out+="\\n";else if(c=='\r')out+="\\r";else out+=c;}return out+'\"';
}
std::string number_command(std::string_view type,std::string_view key,double value) {
    return "{\"type\":"+json_string(type)+","+json_string(key)+":"+std::format("{:.6f}",value)+"}";
}
std::string action_button(std::string_view id,std::string_view icon,std::string_view label,std::string_view command,bool active=false,bool enabled=true) {
    return "<button id='"+std::string(id)+"' class='option"+(active?" selected":"")+"' aria-label='"+escape_markup(label)+"' data-tip='"+escape_markup(label)+"' data-command='"+escape_markup(command)+"'"+(enabled?"":" disabled")+">"+
        (icon.empty()?escape_markup(label):"<img src='art/Option"+std::string(icon)+".png'/>")+"</button>";
}
struct Item { std::string id,label,icon,command,thumbnail; bool quoted=true; };
struct Category { std::string label; std::vector<Item> items; };
struct Group { std::string label,icon; std::vector<Category> categories; };
constexpr std::array<const char*,8> group_icons{"GroupRoads","GroupZoning","GroupElectricity","GroupFire","GroupTreesNature","GroupTerrain","GroupDistrict","GroupBulldozer"};
std::string category_icon(int group,std::size_t category) {
    if(group==0 && category==7)return "icon-ConstructionBus";
    if(group==0 && category==8)return "icon-ConstructionHarbor";
    static const std::array<std::vector<const char*>,8> icons{{
        {"TierRoadLocal","TierRoadCollector","TierRoadArterial","TierRoadHighway","TierRailTrack","TierRailStation","TierRailService"},
        {"TierZoneSmart","TierZoneResidential","TierZoneCommercial","TierZoneIndustrial","TierZoneOffice","TierDirectBuild","CategoryZoneClear"},
        {"TierPower","TierWater","CategoryTelecom","TierGarbage"},{"TierFire","TierPolice","TierHealthcare"},
        {"TierParks","TierEducation","TierDecoration"},{"Terrain"},{"District"},{"Bulldozer"}}};
    const auto& entries=icons[static_cast<std::size_t>(group)];
    return "art/"+std::string(entries[std::min(category,entries.size()-1)])+".png";
}
std::string item_image(const Item& item) {
    if(!item.thumbnail.empty())return "thumbnails/"+item.thumbnail;
    if(item.id.starts_with("regional."))return "icon-"+item.icon;
    for(const auto prefix:{"road.","rail.","zone.","terrain."})if(item.id.starts_with(prefix))return "tile-"+item.id;
    if(item.id=="web.roads")return "icon-ConstructionRoads";
    if(item.id=="web.zones")return "icon-ConstructionZones";
    if(item.id=="web.terrain")return "icon-ConstructionTerrain";
    if(item.id=="web.municipality" || item.id=="web.area")return "icon-ConstructionArea";
    return "art/"+item.icon+".png";
}
std::string picture(const Item& item) {
    if(item.id=="zone.clear")return "<img class='thumbnail' src='art/ItemZoneClear.png'/>";
    if(item.id.starts_with("prop."))
        return "<img class='thumbnail' src='art/Item"+(item.id=="prop.Remove"?std::string("PropRemove"):item.id.substr(5))+".png'/>";
    // Tools without a 3D model use diorama art named after the item id.
    static const std::unordered_set<std::string_view> diorama{
        "road.local","road.narrow","road.collector","road.arterial","road.highway",
        "rail.track.double","rail.track.single","rail.track.elevated","rail.track.subway","rail.depot",
        "rail.station.local","rail.station.central","rail.station.island","rail.service.local","rail.service.rapid",
        "terrain.raise","terrain.lower","terrain.level","terrain.smooth","terrain.slope",
        "utility.line.power","utility.line.water","utility.line.sewage","municipality.paint",
        "web.roads","web.transit","web.direct","web.zones","web.terrain"};
    if(diorama.contains(item.id)) {
        std::string out="<img class='thumbnail' src='art/Item."+item.id+".png'/>";
        if(item.id.starts_with("rail.service."))out+="<span class='tile-mark'>"+std::string(item.id.ends_with("rapid")?"快":"普")+"</span>";
        return out;
    }
    // Zone densities and smart presets show building count and height instead of letter badges.
    if(item.id.starts_with("zone.") || item.id.starts_with("auto."))
        return "<img class='thumbnail' src='art/Item."+item.id+".png'/>";
    const auto src=item_image(item);
    return "<img class='"+std::string(item.thumbnail.empty()?((src.starts_with("tile-") || item.id.starts_with("road.") || item.id.starts_with("rail."))?"schematic":"symbol"):"thumbnail")+"' src='"+escape_markup(src)+"'/>";
}
std::string rml_text(std::string_view ja,bool english) {
    if(!english)return std::string(ja);
    static const std::unordered_map<std::string_view,std::string_view> labels{
        {"道路・交通","Roads & Transit"},{"生活道路","Local Roads"},{"集散道路","Collector Roads"},
        {"幹線道路","Arterial Roads"},{"高速道路","Highways"},{"線路","Tracks"},
        {"駅・車庫","Stations & Depots"},{"路線設定","Rail Services"},{"バス","Bus"},
        {"港・飛行場","Ports & Airports"},{"2車線","2-Lane Road"},{"一方通行・生活路","One-Way Narrow Lane"},
        {"4車線","4-Lane Collector"},{"6車線","6-Lane Arterial"},{"高速道路","Highway"},
        {"複線","Double Track"},{"単線","Single Track"},{"複々線","Quad Track"},
        {"近郊駅","Local Station"},{"中央駅","Central Station"},{"島式駅","Island Station"},
        {"車両基地","Rail Depot"},{"列車を引く","Create Rail Line"},{"鉄道路線を管理","Manage Rail Lines"},
        {"バス停","Bus Stop"},{"バス路線を引く","Create Bus Line"},{"バス路線を管理","Manage Bus Lines"},
        {"簡易港","Harbor"},{"簡易飛行場","Airfield"},{"コンテナ港","Cargo Port"},
        {"地方空港","Regional Airport"},{"港・外部接続を管理","Manage External Transit"},
        {"ゾーニング","Zoning"},{"スマートゾーン","Smart Zoning"},{"スマート RCIO","Smart RCIO"},
        {"スマート RCO","Smart RCO"},{"スマート RC","Smart RC"},{"住宅","Residential"},
        {"商業","Commercial"},{"工業","Industrial"},{"オフィス","Office"},
        {"低密度","Low Density"},{"中密度","Medium Density"},{"高密度","High Density"},
        {"超高密度","Very High Density"},{"低密度複合","Low Density Mixed"},
        {"指定解除","Clear"},{"直接建築","Direct Build"},{"ゾーン指定を解除","Clear Zoning"},
        {"供給","Utilities"},{"電気","Power"},{"送電線","Power Line"},{"火力発電所","Oil Power Plant"},
        {"太陽光発電","Solar Power Plant"},{"風力発電","Wind Turbine"},{"大型風力発電","Large Wind Turbine"},
        {"原子力発電所","Nuclear Power Plant"},{"上下水道","Water & Sewage"},{"上水管","Water Pipe"},
        {"下水管","Sewage Pipe"},{"浄水場","Water Treatment Plant"},{"下水処理場","Sewage Treatment Plant"},
        {"取水ポンプ場","Water Intake Pump"},{"井戸ポンプ場","Well Pump"},{"放流ポンプ場","Sewage Outfall"},
        {"中継ポンプ場","Sewage Lift Station"},{"小型給水塔","Small Water Tower"},
        {"中型給水塔","Medium Water Tower"},{"大型給水塔","Large Water Tower"},
        {"小型下水処理場","Compact Sewage Plant"},{"通信","Telecom"},{"無線基地局","Radio Mast"},
        {"通信タワー","Telecom Tower"},{"データセンター","Data Center"},{"ごみ","Waste"},
        {"ゴミ置き場","Landfill"},{"ごみ焼却場","Waste Incinerator"},{"リサイクルセンター","Recycling Center"},
        {"緊急","Emergency"},{"消防","Fire"},{"消防署","Fire Station"},{"警察","Police"},
        {"警察署","Police Station"},{"医療","Healthcare"},{"総合病院","General Hospital"},
        {"地価","Land Value"},{"公園","Parks"},{"ポケットパーク","Pocket Park"},
        {"駅前広場","Station Plaza"},{"街区公園","District Park"},{"防災公園","Disaster Park"},
        {"教育","Education"},{"小学校","Elementary School"},{"街の装飾","Props & Trees"},
        {"自販機","Vending Machine"},{"街路樹","Street Tree"},{"木製ベンチ","Wooden Bench"},
        {"分別ごみ箱","Recycling Bins"},{"花壇","Flower Bed"},{"流木","Driftwood"},
        {"堆砂垣","Sand Fence"},{"海岸の看板","Beach Sign"},{"消波ブロック","Tetrapods"},
        {"小型漁船","Fishing Boat"},{"木道","Boardwalk"},{"装飾を撤去","Remove Props"},
        {"地形","Terrain"},{"地形編集","Terrain Tools"},{"盛り上げる","Raise Terrain"},
        {"掘り下げる","Lower Terrain"},{"平らにする","Level Terrain"},{"なだらかにする","Smooth Terrain"},
        {"勾配を作る","Slope Terrain"},{"エリア","Areas"},{"駐車場・ごみ置き場","Parking & Waste Areas"},
        {"自治体","Municipalities"},{"自治体を塗る","Paint Municipality"},
        {"ブルドーザー","Bulldozer"},{"撤去","Demolish"},{"撤去する","Bulldoze"},
        {"詳細編集","Advanced Editor"},{"詳細設定","Advanced Settings"},{"道路の詳細","Road Details"},
        {"駅・路線・運行","Stations, Lines & Ops"},{"密度・塗り方・自動指定","Density, Paint & Auto"},
        {"街の装飾・小物","City Props & Decor"},{"ブラシ・強さ・履歴","Brush, Strength & Undo"},
        {"自治体の作成・境界編集","Create & Edit Municipalities"},{"全","All"},
        {"建物名で検索・アセット詳細","Search Buildings & Asset Details"},
        {"道路から3m以内・平坦な空き地","Flat clear ground within 3 m of road"},
        {"生活道路のそば","Near a local street"},{"2停留所と道路の往復経路","2 stops + round-trip road path"},
        {"道路のある水際と外部航路","Waterfront with road & sea link"},
        {"道路のある平坦な空き地","Flat clear land with road access"},
        {"入口に道路、岸壁に外部航路","Road at gate, quay on sea link"},
        {"入口に道路、敷地に平坦な陸地","Road at gate, flat ground"},
        {"マイルストーン達成後に利用できます","Unlocks after milestone"},
        {"この用途の建物はありません。","No buildings for this use."}
    };
    if(const auto it=labels.find(ja);it!=labels.end())return std::string(it->second);
    return std::string(ja);
}
std::string item_help(const Item& item,bool english=false) {
    if(english) {
        if(item.command.starts_with("web:"))return "Open detailed editor.";
        if(item.id=="regional.busStop")return "Place a bus stop beside a local street.";
        if(item.id=="regional.line")return "Select bus stops in order along a round-trip road path.";
        if(item.id=="regional.harbor")return "Place on waterfront with road and external sea access.";
        if(item.id=="regional.airfield")return "Place on flat land with road access. Rotate to align runway.";
        if(item.id=="regional.cargoPort")return "Face quay to water and land gate to road.";
        if(item.id=="regional.regionalAirport")return "Place runway, taxiway, and terminal on flat ground.";
        if(item.id.starts_with("road."))return "Click start and end points. Cost varies by length and terrain.";
        if(item.id.starts_with("rail.track."))return "Click start and end points to lay rail track.";
        if(item.id.starts_with("rail."))return "Check track connection and site clearance before building.";
        if(item.id.starts_with("zone."))return "Designate land use over the selected area.";
        if(item.id.starts_with("terrain."))return "Drag over ground to shape terrain. Adjust brush options below.";
        if(item.id.starts_with("auto."))return "Automatically allocates uses along roads based on demand.";
        if(item.id.starts_with("direct:"))return "Built with city funds on flat clear ground within 3 m of a road.";
        if(item.id.starts_with("prop."))return "Right-drag to rotate, R to rotate 90 deg. Specify start/end in Row mode.";
        if(item.id.starts_with("municipality."))return "Paint empty land to create a municipality, or expand an existing one.";
        if(item.id.starts_with("utility.line."))return "Specify start and end points to connect the utility network.";
        if(item.id.starts_with("build."))return "Requires road access, clear site, and sufficient funds.";
        if(item.id=="demolish")return "Click target to demolish.";
        return {};
    }
    if(item.command.starts_with("web:"))return "詳細編集画面を開きます。";
    if(item.id=="regional.busStop")return "生活道路のそばにバス停を建設します。";
    if(item.id=="regional.line")return "バス停を順に選び、道路でつながる往復路線を開業します。";
    if(item.id=="regional.harbor")return "道路と海の外部接続がある水際に建設します。";
    if(item.id=="regional.airfield")return "道路のある平坦な空き地に建設します。回転で滑走路の向きを変更できます。";
    if(item.id=="regional.cargoPort")return "岸壁を水面に、陸側ゲートを道路に向けて建設します。";
    if(item.id=="regional.regionalAirport")return "平坦な陸地に滑走路、誘導路、旅客ターミナルを建設します。";
    if(item.id.starts_with("road."))return "始点 → 終点で敷設。長さと地形に応じて費用が変わります。";
    if(item.id.starts_with("rail.track."))return "始点 → 終点で線路を敷設します。";
    if(item.id.starts_with("rail."))return "線路への接続と配置条件を確認して建設します。";
    if(item.id.starts_with("zone."))return "範囲を指定して土地の用途を設定します。";
    if(item.id.starts_with("terrain."))return "地面をドラッグして編集。下のバーで半径・強さ・減衰を調整できます。";
    if(item.id.starts_with("auto."))return "道路沿いに需要に応じて用途を自動配分します。";
    if(item.id.starts_with("direct:"))return "市の資金で建設。道路から3m以内の平坦な空き地に配置します。";
    if(item.id.starts_with("prop."))return "右ドラッグで回転・Rで90°回転。一列モードでは始点と終点を指定。";
    if(item.id.starts_with("municipality."))return "空き地から塗ると新しい自治体ができ、自治体の中から塗ると区域が広がります。";
    if(item.id.starts_with("utility.line."))return "始点と終点を指定して供給網をつなぎます。";
    if(item.id.starts_with("build."))return "道路接続・空き地・資金などの配置条件を確認して建設します。";
    if(item.id=="demolish")return "対象をクリックして撤去します。";
    return {};
}
std::string quote_text(std::string_view value) {
    static const std::unordered_map<std::string_view,std::string_view> translations{
        {"Grade and collision checked","勾配・障害物の条件を確認"},
        {"One-way; building access on both sides","一方通行・沿道の両側に接続可能"},
        {"Settlement milestone required","集落への発展で解放"},{"Town milestone required","町への発展で解放"},
        {"Road within 3 m","道路から3m以内に配置"},
        {"1,200 m range; road and 5 power required","範囲1,200m・道路と電力5が必要"},
        {"2,800 m range; road and 25 power required","範囲2,800m・道路と電力25が必要"},
        {"Increases existing radio bandwidth; road and 120 power required","既存の通信網を増強・道路と電力120が必要"},
        {"Road within 3 m; reactor meltdown causes 6 months of fallout","道路から3m以内・炉心溶融時は6か月の放射性降下物"},
        {"Flat clear ground; road within 3 m","平坦な空き地・道路から3m以内に配置"},
        {"Cheap; lowers nearby civic quality","低費用・周辺の公共サービス品質が低下"},
        {"High upkeep; smaller local penalty","維持費は高め・周辺への悪影響は小さめ"},
        {"Road within 3 m; 150 m effect","道路から3m以内・効果範囲150m"},
        {"Road within 3 m; 120 m effect","道路から3m以内・効果範囲120m"},
        {"Connect separate districts with trunk endpoints beside surface roads","地上道路のそばを幹線で結び、地区間を接続"},
        {"Connect a power source to the first building cluster","電源と最初の建物群を接続"},
        {"Click to place each endpoint beside its district road","各地区の道路のそばに端点を配置"},
        {"Length, grade and collision checked","長さ・勾配・障害物の条件を確認"},
        {"Clear station site required","駅の敷地に空き地が必要"},
        {"Place first; connect its throat afterward","車両基地を配置してから入出庫線を接続"},
        {"Included in rail operations","維持費は鉄道運行費に含む"}
        ,{"Local access","生活道路"},{"Collector capacity","集散道路"},{"Arterial capacity","幹線道路"},{"High capacity","大容量"},
        {"By road width","道路幅による"},{"By cross-section","断面による"},{"2 tracks","複線"},{"1 track","単線"},
        {"3 cars / 2 platforms / 2 tracks","3両・2ホーム・2線"},{"10 cars / 2 platforms / 4 tracks","10両・2ホーム・4線"},{"8 trainsets","8編成"},
        {"Train operating cost","列車運行費"},{"Two stations and a depot required","2駅と接続された車庫が必要"},{"Initial 1 trainset","初期1編成"},{"Existing track","既存の線路"}
    };
    if(const auto found=translations.find(value);found!=translations.end())return std::string(found->second);
    std::string text(value);
    if(const auto position=text.find("month");position!=std::string::npos)text.replace(position,5,"月");
    return text;
}
Item civic(const char* id,const char* name,const char* kind) {
    return {id,name,kind,control("Civic")+"\n"+control(kind),std::string(kind)+".png"};
}
Item utility(const char* id,const char* name,const char* kind) {
    return {id,name,kind,"{\"type\":\"utilityFacility\",\"kind\":\""+std::string(kind)+"\"}",std::string(kind)+".png"};
}
Item option(const char* id,const char* name,const char* icon,std::string command,bool quoted=false) {
    if(std::string_view(id).starts_with("road.") && !command.starts_with("web:")) command=control("Roads")+"\n"+command;
    return {id,name,icon,std::move(command),"",quoted};
}
std::vector<Group> make_base_groups() {
    return {
        {"道路","Roads",{{"道路",{
            option("road.local","2車線","Roads",control("RoadLocal"),true),
            option("road.narrow","一方通行・生活路","Roads","{\"type\":\"roadBuilder\",\"action\":\"selectNarrowLane\"}",true),
            option("road.collector","4車線","Roads",control("RoadCollector"),true),
            option("road.arterial","6車線","Roads",control("RoadArterial"),true),
            option("road.highway","高速道路","Roads",control("RoadHighway"),true)}},
            {"鉄道",{option("rail.track.double","複線","Rail",control("Rail")+"\n{\"type\":\"railTrackConfig\",\"tracks\":2}",true),
                option("rail.track.single","単線","Rail",control("Rail")+"\n{\"type\":\"railTrackConfig\",\"tracks\":1}",true),
                option("rail.track.quad","複々線","Rail",control("Rail")+"\n{\"type\":\"railTrackConfig\",\"tracks\":4}",true),
                option("rail.station.local","近郊駅","Station",control("Rail")+"\n"+control("RailStationLocal"),true),
                option("rail.station.central","中央駅","Station",control("Rail")+"\n"+control("RailStationCentral"),true),
                option("rail.station.island","島式駅","Station",control("Rail")+"\n"+control("RailStationIsland"),true),
                option("rail.depot","車両基地","Depot",control("Rail")+"\n"+control("RailDepot"),true)}},
            {"詳細編集",{option("web.roads","道路の詳細","Roads","web:roads"),option("web.transit","駅・路線・運行","Rail","web:transit")}}}},
        {"ゾーニング","Zoning",{{"ゾーニング",{
            option("zone.rcio","スマート RCIO","Zoning","{\"type\":\"zoneAuto\",\"preset\":\"RCIO\",\"roadside\":false}"),
            option("zone.r","住宅","Zoning",control("Zoning")+"\n"+control("ZoneResidential")),
            option("zone.c","商業","Zoning",control("Zoning")+"\n"+control("ZoneCommercial")),
            option("zone.i","工業","Zoning",control("Zoning")+"\n"+control("ZoneIndustrial")),
            option("zone.o","オフィス","Zoning",control("Zoning")+"\n"+control("ZoneOffice"))}},
            {"直接建築",{option("web.direct","直接建築","Buildings","web:direct")}},
            {"詳細設定",{option("web.zones","密度・塗り方・自動指定","Zoning","web:zones")}}}},
        {"供給","Electricity",{{"電気",{
            option("utility.line.power","送電線","Electricity",control("Utilities")+"\n"+control("UtilityPower"),true),
            utility("build.power","火力発電所","Power"),utility("build.solar","太陽光発電","MegaSolar"),
            utility("build.wind","風力発電","WindTurbine"),utility("build.windLarge","大型風力発電","LargeWindTurbine"),utility("build.nuclear","原子力発電所","NuclearPowerPlant")}},
            {"上下水道",{option("utility.line.water","上水管","Water",control("Utilities")+"\n"+control("UtilityWater"),true),
                option("utility.line.sewage","下水管","Water",control("Utilities")+"\n"+control("UtilitySewage"),true),utility("build.water","浄水場","Water"),utility("build.sewage","下水処理場","Sewage"),utility("build.intake","取水ポンプ場","WaterIntakePump"),utility("build.well","井戸ポンプ場","WellPump"),utility("build.outfall","放流ポンプ場","SewageOutfall"),utility("build.lift","中継ポンプ場","SewageLiftStation"),
                utility("build.waterTowerSmall","小型給水塔","WaterTowerSmall"),utility("build.waterTowerMedium","中型給水塔","WaterTowerMedium"),utility("build.waterTowerLarge","大型給水塔","WaterTowerLarge"),utility("build.sewageCompact","小型下水処理場","SewagePlantCompact")}},
            {"通信",{utility("build.radioMast","無線基地局","RadioMast"),utility("build.telecomTower","通信タワー","TelecomTower"),utility("build.serverFarm","データセンター","ServerFarm")}},
            {"ごみ",{utility("build.landfill","ゴミ置き場","Landfill"),utility("build.incinerator","ごみ焼却場","WasteIncinerator"),utility("build.recycling","リサイクルセンター","RecyclingCenter")}}}},
        {"緊急","Fire",{{"消防",{civic("build.fire","消防署","CivicFire")}},
            {"警察",{civic("build.police","警察署","CivicPolice")}},
            {"医療",{civic("build.hospital","総合病院","CivicHealthcare")}}}},
        {"地価","Park",{{"公園",{utility("build.park","ポケットパーク","PocketPark"),utility("build.plaza","駅前広場","StationPlaza"),utility("build.districtPark","街区公園","DistrictPark"),utility("build.disasterPark","防災公園","DisasterPark")}},
            {"教育",{civic("build.school","小学校","CivicEducation")}},
            {"装飾",{option("web.props","街の装飾・小物","Park","web:props")}}}},
        {"地形","Terrain",{{"地形編集",{
            option("terrain.raise","盛り上げる","Terrain","{\"type\":\"terrainTool\",\"mode\":\"Raise\"}"),
            option("terrain.lower","掘り下げる","Terrain","{\"type\":\"terrainTool\",\"mode\":\"Lower\"}"),
            option("terrain.level","平らにする","Terrain","{\"type\":\"terrainTool\",\"mode\":\"Level\"}"),
            option("terrain.smooth","なだらかにする","Terrain","{\"type\":\"terrainTool\",\"mode\":\"Smooth\"}")}},
            {"詳細編集",{option("web.terrain","ブラシ・強さ・履歴","Terrain","web:terrain")}}}},
        {"エリア","Map",{{"自治体",{option("web.municipality","自治体の作成・境界編集","Map","web:municipality")}}}},
        {"ブルドーザー","Bulldozer",{{"撤去",{option("demolish","撤去する","Bulldozer",control("Demolition"))}}}}
    };
}
std::vector<Group> make_groups() {
    auto groups=make_base_groups();
    groups[0].label="道路・交通";
    const auto roads=groups[0].categories[0].items,rail=groups[0].categories[1].items;
    groups[0].categories={{"生活道路",{roads[0],roads[1]}},{"集散道路",{roads[2]}},{"幹線道路",{roads[3]}},{"高速道路",{roads[4]}},
        {"線路",{rail[0],rail[1],rail[2]}},{"駅・車庫",{rail[3],rail[4],rail[5],rail[6]}},
        {"路線設定",{option("rail.service.local","列車を引く","Route",control("Rail")+"\n"+control("RailService"),true),
            option("regional.manage.rail","鉄道路線を管理","ConstructionSliders","web:transportService")}},
        {"バス",{option("regional.busStop","バス停","ConstructionBusStop","{\"type\":\"regionalTransport\",\"action\":\"busStop\"}"),
            option("regional.line","バス路線を引く","ConstructionBus","{\"type\":\"regionalTransport\",\"action\":\"line\"}"),
            option("regional.manage.bus","バス路線を管理","ConstructionSliders","web:transportBus")}},
        {"港・飛行場",{option("regional.harbor","簡易港","ConstructionHarbor","{\"type\":\"regionalTransport\",\"action\":\"harbor\"}"),
            option("regional.airfield","簡易飛行場","ConstructionAirfield","{\"type\":\"regionalTransport\",\"action\":\"airfield\"}"),
            option("regional.cargoPort","コンテナ港","ConstructionHarbor","{\"type\":\"regionalTransport\",\"action\":\"cargoPort\"}"),
            option("regional.regionalAirport","地方空港","ConstructionAirfield","{\"type\":\"regionalTransport\",\"action\":\"regionalAirport\"}"),
            option("regional.manage.external","港・外部接続を管理","ConstructionSliders","web:transportExternal")}}};
    groups[1].categories.clear();
    Category smart{"スマートゾーン",{}};
    for(const auto* preset:{"RCIO","RCO","RC"})smart.items.push_back(option(("auto."+std::string(preset)).c_str(),("スマート "+std::string(preset)).c_str(),"Zoning","auto:"+std::string(preset)));
    groups[1].categories.push_back(std::move(smart));
    const std::array<const char*,4> uses{"residential","commercial","industrial","office"};
    const std::array<const char*,4> names{"住宅","商業","工業","オフィス"};
    const std::array<const char*,4> controls{"ZoneResidential","ZoneCommercial","ZoneIndustrial","ZoneOffice"};
    for(std::size_t use=0;use<uses.size();++use) {
        Category c{names[use],{}};
        const int count=use<2?5:use==2?4:3;
        for(int i=1;i<count;++i) {
            const std::string name=i==0?"指定解除":i==1?"低密度":use==3?"高密度":i==2?"中密度":i==3?"高密度":use==0?"低密度複合":"超高密度";
            const auto id="zone."+std::string(uses[use])+"."+std::to_string(i);
            const int density=use==3 && i==2?3:use==0 && i==4?1:i;
            c.items.push_back(option(id.c_str(),name.c_str(),"Zoning",(i==0?control(controls[use])+"\n":"")+control(i==0?"ZoneClear":use==0&&i==4?"ZoneMixed":controls[use])+
                (i==0?"":"\n{\"type\":\"zoneStyle\",\"density\":"+std::to_string(density)+"}")));
        }
        groups[1].categories.push_back(std::move(c));
    }
    groups[1].categories.push_back({"直接建築",{}});
    groups[1].categories.push_back({"ゾーン指定を解除",{option("zone.clear","ゾーン指定を解除","Bulldozer",control("ZoneClear"))}});
    groups[4].categories[2]={"街の装飾",{}};
    for(const auto* kind:{"VendingMachine","Tree","Bench","RecyclingBins","FlowerBed","Driftwood","SandFence","BeachSign","Tetrapod","FishingBoat","Boardwalk","Remove"}) {
        const std::map<std::string,std::string> labels{{"VendingMachine","自販機"},{"Tree","街路樹"},{"Bench","木製ベンチ"},{"RecyclingBins","分別ごみ箱"},{"FlowerBed","花壇"},{"Driftwood","流木"},{"SandFence","堆砂垣"},{"BeachSign","海岸の看板"},{"Tetrapod","消波ブロック"},{"FishingBoat","小型漁船"},{"Boardwalk","木道"},{"Remove","装飾を撤去"}};
        groups[4].categories[2].items.push_back(option(("prop."+std::string(kind)).c_str(),labels.at(kind).c_str(),kind==std::string_view("Tree")?"TreesNature":kind==std::string_view("Remove")?"Bulldozer":"Buildings","{\"type\":\"propTool\",\"kind\":\""+std::string(kind)+"\"}"));
    }
    groups[5].categories.resize(1);
    groups[5].categories[0].items.push_back(option("terrain.slope","勾配を作る","Terrain","{\"type\":\"terrainTool\",\"mode\":\"Slope\"}"));
    groups[6].categories={{"エリア",{option("web.area","駐車場・ごみ置き場","District","web:area")}},
        {"自治体",{option("municipality.paint","自治体を塗る","District","municipality:paint")}}};
    return groups;
}
class NativeSystem final : public Rml::SystemInterface {
    std::chrono::steady_clock::time_point start_=std::chrono::steady_clock::now();
public:
    double GetElapsedTime() override {return std::chrono::duration<double>(std::chrono::steady_clock::now()-start_).count();}
    bool LogMessage(Rml::Log::Type type,const Rml::String& message) override {
        if(type<=Rml::Log::LT_WARNING) core::log_format(core::LogLevel::Warning,"RmlUi: {}",message);
        return true;
    }
};
} // namespace

struct RmlConstruction::Impl final : Rml::EventListener {
    NativeSystem system;
    std::unique_ptr<RmlMeshRenderer> renderer;
    Rml::Context* context=nullptr; Rml::ElementDocument* document=nullptr;
    Command command; WebAction web_action;
    std::vector<Group> groups=make_groups();
    std::unordered_map<std::string,RetainedConstructionQuote> quotes;
    RetainedConstructionStyle style;
    RetainedConstructionFrame state;
    graphics::dx12::NativeGlassSnapshot glass;
    int group=0,category=0; std::string selected;
    // A group reopens its last category. The area group starts on 自治体 so
    // that opening it arms the territory brush instead of an inert web item.
    std::array<int,8> remembered_category=[this] {
        std::array<int,8> result{};
        for(std::size_t g=0;g<groups.size() && g<result.size();++g)
            for(std::size_t c=0;c<groups[g].categories.size();++c)
                for(const auto& item:groups[g].categories[c].items)
                    if(item.command.starts_with("municipality:"))result[g]=static_cast<int>(c);
        return result;
    }();
    int selection_group=0,selection_category=0,direct_use=-1;
    double municipality_radius=48;
    std::uint64_t municipality_target=0;
    ConstructionValue live;
    std::vector<std::pair<std::string, std::string>> raw_slices;
    std::string deferred_snapshot;
    bool has_deferred_snapshot=false;
    std::string options_markup,advanced_markup,selection_markup,context_markup,panel_markup,filters_markup,direct_signature;
    bool visible=false,open=false,options=false,pinned=false,initialized=false,drag=false;
    bool world_drag=false, pointer_over=false, was_placing=false, english_mode=false; unsigned drag_button=0;
    double last_cash=0;
    int pointer_x=0,pointer_y=0;
    bool pointer_known=false;
    std::string hover_id,tip_markup;
    double hover_since=0;
    Rml::Element* el(const char* id) const {return document->GetElementById(id);}
    void emit(std::string_view messages) {
        std::istringstream lines{std::string(messages)}; std::string line;
        while(std::getline(lines,line)) if(!line.empty()) command(std::move(line));
    }
    void status() {web_action((open||options)?"open":"closed");}
    void apply_snapshot(std::string_view snapshot) {
        const bool industrial=live["unlocks"].b("industrial");
        const bool was_english=english_mode;
        bool any_changed=false;
        if(!ConstructionJson(snapshot).update(live,&raw_slices,&any_changed))return;
        english_mode=!is_japanese_language(live.s("language","ja"));
        if(!document)return;
        if(english_mode!=was_english) {
            options_markup.clear();advanced_markup.clear();selection_markup.clear();
            context_markup.clear();panel_markup.clear();filters_markup.clear();direct_signature.clear();
            std::string toolbar;
            for(std::size_t i=0;i<groups.size();++i) {
                const auto label=rml_text(groups[i].label,english_mode);
                toolbar+="<button id='group-"+std::to_string(i)+"' class='root-"+std::to_string(i)+"' aria-label='"+escape_markup(label)+"' data-tip='"+escape_markup(label)+"'><img src='art/"+group_icons[i]+".png'/></button>";
            }
            el("toolbar")->SetInnerRML(toolbar);
            refresh_dynamic();render_items();refresh_options();
            return;
        }
        if(!any_changed)return;
        refresh_dynamic();
        const auto& z=live["zoning"];
        if(options && selection_group==1 && selection_category<5 && z.b("active")) {
            std::string next;
            if(z.b("erasing"))next="zone.clear";
            else if(z.s("category")=="auto")next="auto."+z.s("autoPreset","RCIO");
            else {
                const auto use=z.s("category","residential");
                const auto category_name=use=="mixed"?"residential":use;
                const int density=z.b("erasing")?0:use=="mixed"?4:use=="office"?(z.n("density")<=1?1:2):static_cast<int>(z.n("density",2));
                next="zone."+category_name+"."+std::to_string(density);
            }
            if(next!=selected){selected=next;if(next=="zone.clear")selection_category=6;render_items();}
        }
        if(industrial!=live["unlocks"].b("industrial") && group==1)render_items();
        refresh_options();
    }
    void flush_deferred_snapshot() {
        if(!has_deferred_snapshot)return;
        has_deferred_snapshot=false;
        auto pending=std::move(deferred_snapshot);
        deferred_snapshot.clear();
        apply_snapshot(pending);
    }
    void set_open(bool value) {
        if(value)flush_deferred_snapshot();
        open=value; el("flyout")->SetProperty("visibility",value?"visible":"hidden");
        el("flyout")->SetClass("opening",value && !style.reduced_motion);
        el("tooltip")->SetProperty("visibility","hidden");
        for(std::size_t i=0;i<groups.size();++i) el(("group-"+std::to_string(i)).c_str())->SetClass("selected",(value && static_cast<int>(i)==group) || (options && static_cast<int>(i)==selection_group));
        status();
    }
    void set_options(bool value) {if(value)flush_deferred_snapshot();options=value;el("options")->SetProperty("visibility",value?"visible":"hidden");if(!value){el("advanced")->SetProperty("visibility","hidden");el("folded")->SetProperty("visibility","hidden");}for(std::size_t i=0;i<groups.size();++i)el(("group-"+std::to_string(i)).c_str())->SetClass("selected",(open && static_cast<int>(i)==group) || (options && static_cast<int>(i)==selection_group));status();}
    bool available(const Item& item) const {
        if(item.id.starts_with("zone.industrial") && !live["unlocks"].b("industrial"))return false;
        const auto quote=quotes.find(item.id);
        return !item.quoted || (quote!=quotes.end() && quote->second.available);
    }
    void html(const char* id,const std::string& text,std::string& previous) {
        if(text!=previous){previous=text;el(id)->SetInnerRML(text);}
    }
    const Item* selected_item() const {
        for(const auto& g:groups) for(const auto& c:g.categories) for(const auto& item:c.items) if(item.id==selected)return &item;
        return nullptr;
    }
    void municipality_command() {
        emit("{\"type\":\"municipalityBrush\",\"active\":true,\"mode\":"+json_string(selected=="municipality.erase"?"erase":"paint")+
            ",\"radius\":"+std::to_string(municipality_radius)+",\"target\":"+std::to_string(municipality_target)+"}");
    }
    void refresh_options() {
        const auto* item=selected_item();
        const bool en=english_mode;
        const auto& c=live["construction"];const auto& z=live["zoning"];const auto& t=live["terrain"];
        const auto& rail=live["rail"];const auto& rc=rail["construction"];const auto& line=rail["line"];
        const auto& regional=live["regionalTransport"];
        const bool road=selected.starts_with("road.") || selected.starts_with("asset:");
        const bool zone=selected.starts_with("zone.") || selected.starts_with("auto.");
        const bool terrain=selected.starts_with("terrain.");const bool track=selected.starts_with("rail.track");
        const bool station=selected.starts_with("rail.station") || selected=="rail.depot";
        const bool prop=selected.starts_with("prop.");const bool area=selected.starts_with("municipality.");
        std::string bar,extra,context;
        const auto add=[&](const std::string& id,const std::string& icon,const std::string& label,const std::string& command,bool active=false,bool enabled=true){bar+=action_button(id,icon,label,command,active,enabled);};
        if(road) {
            const bool upgrading=live["upgrade"].b("active") && live["upgrade"].s("kind")=="Road";
            add("road-upgrade","Upgrade",en?"Upgrade Existing Road":"既存道路をアップグレード","{\"type\":\"networkUpgrade\",\"kind\":\"Road\",\"enabled\":"+std::string(upgrading?"false":"true")+"}",upgrading);
            for(const auto* mode:{"Straight","Curve","Freeform","Grid"})add(std::string("road-mode-")+mode,mode==std::string_view("Freeform")?"Freeform":mode,
                en?mode:(mode==std::string_view("Straight")?"直線":mode==std::string_view("Curve")?"カーブ":mode==std::string_view("Grid")?"グリッド":"自由線"),assist(mode==std::string_view("Grid")?"RoadGrid":mode==std::string_view("Freeform")?"FreeMode":mode),c.s("roadMode","Straight")==mode,!upgrading);
            add("road-snap","Snap",en?"Snap":"スナップ",assist("SnapMaster"),c.b("roadSnapEnabled",true));
            add("road-follow","Terrain",en?"Follow Terrain":"地形に沿わせる","{\"type\":\"roadHeightMode\",\"mode\":\""+std::string(live.s("roadHeightMode")=="FollowTerrain"?"KeepEndpoints":"FollowTerrain")+"\"}",live.s("roadHeightMode")=="FollowTerrain");
            const double height=live.n("roadElevation");
            add("road-down","","−",number_command("roadElevation","height",std::max(-12.0,height-1)),false,height>-12);
            bar+="<span class='readout'>"+std::format("{:+.0f}m",height)+"</span>";
            add("road-up","","＋",number_command("roadElevation","height",std::min(30.0,height+1)),false,height<30);
            if(c.s("roadMode")=="Grid") {
                bar+="<span class='option-label'>"+std::string(en?"Grid":"街区")+"</span>";
                add("grid-less","","−",number_command("roadGridSpacing","spacing",std::max(8.0,c.n("gridSpacing",48)-4)));
                bar+="<span class='readout'>"+std::format("{:.0f}m",c.n("gridSpacing",48))+"</span>";
                add("grid-more","","＋",number_command("roadGridSpacing","spacing",std::min(192.0,c.n("gridSpacing",48)+4)));
            }
            const std::array<const char*,7> names{"SnapNode","SnapSegment","SnapOrthogonal","SnapGuideline","SnapLength","SnapGrid","Parallel"};
            const std::array<const char*,7> fields{"roadSnapNode","roadSnapSegment","roadSnapOrthogonal","roadSnapGuideline","roadSnapLength","roadSnapGrid","roadParallel"};
            const std::array<const char*,7> labels_ja{"ノード","中心線","直角","角度ガイド","長さ","座標","並行"};
            const std::array<const char*,7> labels_en{"Node","Center","Ortho","Guide","Length","Grid","Parallel"};
            extra="<span class='option-label'>"+std::string(en?"Snap":"吸着")+"</span>";
            for(std::size_t i=0;i<names.size();++i)extra+=action_button("snap-"+std::to_string(i),"",en?labels_en[i]:labels_ja[i],assist(names[i]),c.b(fields[i]));
            extra+=action_button("road-anarchy","Anarchy",en?"Anarchy":"制約無視",assist("Anarchy"),c.b("anarchy"));
            for(int h:{-6,0,6})extra+=action_button("road-height-"+std::to_string(h),"",std::format("{:+}m",h),number_command("roadElevation","height",h),height==h);
            if(c.s("roadMode")=="Grid")for(int spacing:{24,32,48,64,96})extra+=action_button("grid-preset-"+std::to_string(spacing),"",std::to_string(spacing)+"m",number_command("roadGridSpacing","spacing",spacing),c.n("gridSpacing",48)==spacing);
        } else if(zone) {
            if(selected.starts_with("auto."))add("zone-roadside","Roadside",en?"Auto-zone along new roads":"新しい道路沿いも自動指定","{\"type\":\"zoneAuto\",\"preset\":"+json_string(z.s("autoPreset",selected.substr(5)))+",\"roadside\":"+std::string(z.b("roadside")?"false":"true")+",\"activate\":false}",z.b("roadside"));
            for(const auto* mode:{"Brush","Marquee","Fill"})add(std::string("zone-mode-")+mode,mode,en?mode:(mode==std::string_view("Brush")?"ブラシ":mode==std::string_view("Marquee")?"範囲":"塗りつぶし"),assist(mode),z.s("paintMode","Fill")==mode);
            bar+="<span class='option-label'>"+std::string(en?"Depth":"奥行")+"</span>";
            const double depth=z.n("depth",10);
            add("zone-depth-less","","−",number_command("zoningDepth","depth",std::max(1.0,depth-1)),false,depth>1);
            bar+="<span class='readout'>"+std::format("{:.0f}m",depth)+"</span>";
            add("zone-depth-more","","＋",number_command("zoningDepth","depth",std::min(12.0,depth+1)),false,depth<12);
            add("zone-depth-max","",en?"Max":"最大",number_command("zoningDepth","depth",12));
            const auto& dev=live["development"];
            context=en?std::format("Building {:.0f} · Power {:.0f}% / Water {:.0f}% / Sewage {:.0f}%",dev.n("underConstruction"),dev.n("powerService")*100,dev.n("waterService")*100,dev.n("sewageService")*100)
                :std::format("建設中 {:.0f}棟 · 供給 電力 {:.0f}% / 上水 {:.0f}% / 下水 {:.0f}%",dev.n("underConstruction"),dev.n("powerService")*100,dev.n("waterService")*100,dev.n("sewageService")*100);
        } else if(terrain) {
            const double radius=t.n("radius",8),strength=t.n("strength",.8);
            const auto settings=[&](double r,double s,std::string_view falloff){return "{\"type\":\"terrainSettings\",\"radius\":"+std::to_string(r)+",\"strength\":"+std::to_string(s)+",\"falloff\":"+json_string(falloff)+"}";};
            bar+="<span class='option-label'>"+std::string(en?"Radius":"半径")+"</span>";
            add("terrain-radius-less","","−",settings(std::max(1.0,radius-1),strength,t.s("falloff","Smooth")));
            bar+="<span class='readout'>"+std::format("{:.0f}m",radius)+"</span>";
            add("terrain-radius-more","","＋",settings(std::min(64.0,radius+1),strength,t.s("falloff","Smooth")));
            bar+="<span class='option-label'>"+std::string(en?"Strength":"強さ")+"</span>";
            add("terrain-strength-less","","−",settings(radius,std::max(.05,strength-.05),t.s("falloff","Smooth")));
            bar+="<span class='readout'>"+std::format("{:.0f}%",strength*100)+"</span>";
            add("terrain-strength-more","","＋",settings(radius,std::min(1.0,strength+.05),t.s("falloff","Smooth")));
            const auto falloff=t.s("falloff","Smooth");
            add("terrain-falloff","",en?falloff:(falloff=="Smooth"?"滑らか":falloff=="Linear"?"線形":"一定"),settings(radius,strength,falloff=="Smooth"?"Linear":falloff=="Linear"?"Constant":"Smooth"));
            add("terrain-undo","Undo",en?"Undo terrain edit":"地形を元に戻す","{\"type\":\"terrainHistory\",\"action\":\"undo\"}",false,t.b("canUndo"));
            add("terrain-redo","Redo",en?"Redo terrain edit":"地形をやり直す","{\"type\":\"terrainHistory\",\"action\":\"redo\"}",false,t.b("canRedo"));
            add("terrain-underground","Underground",en?"Underground View":"地下表示","{\"type\":\"undergroundView\",\"enabled\":"+std::string(t.b("underground")?"false":"true")+"}",t.b("underground"));
            context=en?std::format("Cut {:.1f}m³ · Fill {:.1f}m³ · {:.0f} pts",t.n("cut"),t.n("fill"),t.n("affected"))
                :std::format("切土 {:.1f}m³ · 盛土 {:.1f}m³ · {:.0f}点",t.n("cut"),t.n("fill"),t.n("affected"));
        } else if(track || station) {
            if(track)add("rail-upgrade","Upgrade",en?"Upgrade Track":"既存線路をアップグレード","{\"type\":\"networkUpgrade\",\"kind\":\"Track\",\"enabled\":"+std::string(live["upgrade"].b("active")?"false":"true")+"}",live["upgrade"].b("active"));
            add("rail-anarchy","Anarchy",en?"Anarchy":"制約無視",assist("Anarchy"),c.b("anarchy"));
            add("rail-snap","Snap",en?"Snap to Track":"線路にスナップ",assist("RailSnap"),rc.b("snapEnabled",true));
            if(track) {
                add("rail-straight","Straight",en?"Auto Curve":"自動接続",assist("Straight"),!rc.b("manualCurve"));
                add("rail-curve","Curve",en?"Manual Curve":"手動カーブ",assist("Curve"),rc.b("manualCurve"));
                const double height=rail.n("heightOffset");
                add("rail-down","","−",number_command("railTrackConfig","height",std::max(-12.0,height-1)));
                bar+="<span class='readout'>"+std::format("{:+.0f}m",height)+"</span>";
                add("rail-up","","＋",number_command("railTrackConfig","height",std::min(30.0,height+1)));
            } else add("rail-rotate","Rotate",en?"Rotate 90°":"90°回転",assist("Rotate"));
            if(track) {
                const double height=rail.n("heightOffset");
                for(int h:{-6,0,6})add("rail-height-"+std::to_string(h),"",std::format("{:+}m",h),number_command("railTrackConfig","height",h),height==h);
                add("rail-underground-view","Underground",en?"Underground View":"地下表示","{\"type\":\"undergroundView\",\"enabled\":"+std::string(t.b("underground")?"false":"true")+"}",t.b("underground"));
            } else if(selected!="rail.depot")for(const auto* mode:{"Underground","Surface","Elevated"})add(std::string("rail-structure-")+mode,mode,en?mode:(mode==std::string_view("Underground")?"地下":mode==std::string_view("Surface")?"地上":"高架"),"{\"type\":\"railTrackConfig\",\"elevation\":"+json_string(mode)+"}",rail.s("elevationMode","Surface")==mode);
            context=en?std::format("Length {:.0f}m · Grade {:.1f}% · {}",rc.n("distance"),rc.n("gradePercent"),format_yen(rc.n("cost"),true))
                :std::format("延長 {:.0f}m · 勾配 {:.1f}% · {}",rc.n("distance"),rc.n("gradePercent"),format_yen(rc.n("cost"),false));
        } else if(selected.starts_with("rail.service")) {
            add("line-back","Undo",en?"Remove last stop":"1駅戻す","{\"type\":\"railLine\",\"action\":\"back\"}",false,line.n("stopCount")>0);
            add("line-finish","",en?"Open service":"開業して運行開始","{\"type\":\"railLine\",\"action\":\"finish\"}",false,line.b("canFinish"));
            const auto count=line.n("stopCount");
            context=en?std::format("Stops {:.0f} · ",count)+(count==0?"Click first cyan station stop point":count==1?"Select next connected station":"Add stops or open service")
                :std::format("停車駅 {:.0f} · ",count)+(count==0?"最初の駅の水色の停車ポイントをクリック":count==1?"線路で接続した次の駅を選択":"駅を追加するか、開業して運行開始");
            if(line.b("invalid"))context+=" · "+line.s("message");
        } else if(selected.starts_with("regional.")) {
            const bool creating_line=selected=="regional.line" && regional.n("tool",-1)==3;
            const auto stops=regional["pendingStops"].list.size();
            if(selected=="regional.line") {
                add("regional-back","Undo",en?"Undo stop":"1停留所戻す","{\"type\":\"regionalTransport\",\"action\":\"back\"}",false,creating_line && stops>0);
                add("regional-finish","",en?"Open line":"開業して運行開始","{\"type\":\"regionalTransport\",\"action\":\"finish\"}",false,creating_line && stops>=2);
            }
            if(selected=="regional.airfield" || selected=="regional.regionalAirport" || selected=="regional.cargoPort")
                add("regional-rotate","Rotate",en?(selected=="regional.cargoPort"?"Rotate 15°":"Rotate 90°"):(selected=="regional.cargoPort"?"岸壁を15°回転":"滑走路を90°回転"),"{\"type\":\"regionalTransport\",\"action\":\"rotate\"}");
            add("regional-manage","",en?"Manage":"管理画面","");
            context=regional.s("status");
            if(context.empty())context=en?(selected=="regional.line"?"Select bus stops in order to open line.":"Click ground to place."):(selected=="regional.line"?"停車するバス停を順に選択し、開業します。":"地面をクリックして配置します。");
            if(creating_line)context+=en?std::format(" · Stops {}",stops):std::format(" · 停留所 {}",stops);
        } else if(prop) {
            const bool row=live.b("propRowMode"),align=live.b("propAlignRow",true);const double spacing=live.n("propSpacing",3);
            const auto settings=[&](bool r,double s,bool a){return "{\"type\":\"propSettings\",\"mode\":\""+std::string(r?"Row":"Single")+"\",\"spacing\":"+std::to_string(s)+",\"align\":"+std::string(a?"true":"false")+"}";};
            add("prop-single","Single",en?"Single":"単品",settings(false,spacing,align),!row);
            add("prop-row","Row",en?"Row":"一列",settings(true,spacing,align),row);
            add("prop-less","","−",settings(row,std::max(.5,spacing-.5),align),false,row);
            bar+="<span class='readout'>"+std::format("{:.1f}m",spacing)+"</span>";
            add("prop-more","","＋",settings(row,std::min(30.0,spacing+.5),align),false,row);
            add("prop-align","Align",en?"Align to Row":"列方向に整列",settings(row,spacing,!align),align,row);
            add("prop-rotate","Rotate",en?"Rotate 90°":"90°回転",assist("Rotate"),false,selected!="prop.Remove");
            context=en?std::format("Props {:.0f} / 2000 · ",live.n("propCount"))+(row?(live.b("propRowStarted")?"Click end point":"Click start point"):"Click ground to place")
                :std::format("装飾 {:.0f} / 2000 · ",live.n("propCount"))+(row?(live.b("propRowStarted")?"終点をクリック":"始点をクリック"):"地面をクリックして設置");
        } else if(area) {
            bar+="<span class='option-label'>"+std::string(en?"Radius":"半径")+"</span>";
            add("area-less","","−","");bar+="<span class='readout'>"+std::format("{:.0f}m",municipality_radius)+"</span>";add("area-more","","＋","");
            std::string target=en?"Auto":"自動";
            for(const auto& town:live["regionalNetwork"]["municipalities"].list)if(town.n("id")==static_cast<double>(municipality_target))target=town.s("name",en?"Municipality":"自治体");
            add("area-target","",target,"");
            add("area-undo","Undo",en?"Undo paint":"区域を元に戻す","{\"type\":\"municipalityHistory\",\"action\":\"undo\"}",false,live["regionalNetwork"]["paint"].b("canUndo"));
            context=en?"Left-click to paint, right-click to erase. Painting empty ground creates a new municipality."
                :"左クリックで塗る・右クリックで消す。空き地から塗ると新しい自治体ができます。";
        } else if(selected=="demolish") {
            add("construction-undo","Undo",en?"Undo build":"建設を元に戻す","{\"type\":\"infrastructureHistory\",\"action\":\"undo\"}",false,t.b("canInfrastructureUndo"));
            add("construction-redo","Redo",en?"Redo build":"建設をやり直す","{\"type\":\"infrastructureHistory\",\"action\":\"redo\"}",false,t.b("canInfrastructureRedo"));
            context=en?"Click an object to demolish. Press Esc to exit.":"撤去する対象をクリック。Escで終了。";
        } else if(item) {
            add("facility-anarchy","Anarchy",en?"Anarchy":"制約無視",assist("Anarchy"),c.b("anarchy"));
            if(!selected.starts_with("utility.line") && !selected.starts_with("direct:") && !item->command.starts_with(control("Civic"))) {
                add("facility-snap","Snap",en?"Snap position":"位置スナップ",assist("FacilityPositionSnap"),c.b("positionSnapEnabled"));
                add("facility-angle","Angle",en?"Snap angle":"角度スナップ",assist("FacilityAngleSnap"),c.b("angleSnapEnabled"));
            }
            if(!selected.starts_with("utility.line"))add("facility-rotate","Rotate",en?"Rotate 90° / right-drag":"90°回転・右ドラッグで自由回転",assist("Rotate"));
            context=en?(selected.starts_with("utility.line")?"Start -> preview -> end. Right-click steps back.":"Place on flat clear ground within 3 m of road")
                :(selected.starts_with("utility.line")?"始点 → プレビュー → 終点。右クリックで一段戻す。":"道路から3m以内の平坦な空き地に配置");
        }
        html("assist",bar,options_markup);html("advanced",extra,advanced_markup);
        el("advanced")->SetProperty("visibility",options && !extra.empty()?"visible":"hidden");
        if(item) {
            const auto& g=groups[static_cast<std::size_t>(selection_group)];const auto& cat=g.categories[static_cast<std::size_t>(selection_category)];
            const auto quote=quotes.find(item->id);const auto price=quote!=quotes.end()?quote->second.price:(zone || prop || area || terrain?format_yen(0.0,en):"");
            const std::string chip="<span class='chip-picture'>"+picture(*item)+"</span><span class='chip-label'><small>"+escape_markup(rml_text(g.label,en)+" / "+rml_text(cat.label,en))+"</small><strong>"+escape_markup(rml_text(item->label,en))+"</strong></span><span class='chip-price'>"+escape_markup(price)+"</span>";
            if(chip!=selection_markup){html("selection",chip,selection_markup);el("folded")->SetInnerRML(picture(*item));}
        }
        html("context",escape_markup(context),context_markup);
        std::string panel;
        if(group==0 && category==6) {
            panel="<div class='panel-help'>"+std::string(en?"Select connected stations in order and connect a depot to open.":"線路でつながる駅を順番に選び、車庫を接続して開業します。")+"</div>";
            panel+="<div class='panel-help'>"+std::string(en?(line.b("trackReady")?"OK Track":"o Track"):(line.b("trackReady")?"✓ 線路":"○ 線路"))+" · "+(en?(line.n("stationCount")>=2?"OK 2 stations":"o 2 stations"):(line.n("stationCount")>=2?"✓ 2駅":"○ 2駅"))+" · "+(en?(line.b("depotReady")?"OK Depot":"o Depot"):(line.b("depotReady")?"✓ 車庫":"○ 車庫"))+"</div>";
            if(line.b("active"))for(const auto& stop:line["stops"].list)panel+="<div class='panel-help'>"+escape_markup(stop.s("stationName",stop.s("name",stop.text)))+"</div>";
            for(const auto& service:rail["services"].list) {
                const bool running=service.s("state")=="Active";
                const auto service_id=std::format("{:.0f}",service.n("id"));
                const auto service_command=[&](std::string_view action){return "{\"type\":\"railService\",\"action\":"+json_string(action)+",\"serviceId\":"+service_id+"}";};
                const auto fare_yen=static_cast<int>(std::llround(service.n("fare")*100.0));
                panel+="<div class='service'><strong>"+escape_markup(service.s("name"))+"</strong><span>"+std::string(en?(running?"Running":"Stopped / Unconnected"):(running?"運行中":"運休・接続待ち"))+(en?std::format(" · Riders {:.0f}/h",service.n("riders")):std::format(" · 乗客 {:.0f}/時",service.n("riders")))+"</span>"+
                    "<span>"+(en?std::format("Revenue {}/h · Cost {}/h",format_yen(service.n("fareRevenue"),true),format_yen(service.n("operatingCost"),true)):std::format("収入 {}/時 · 運行費 {}/時",format_yen(service.n("fareRevenue"),false),format_yen(service.n("operatingCost"),false)))+"</span><span>"+
                    (en?std::format("Net {}/h · {:.1f}/h",format_yen(service.n("operatingBalance"),true),service.n("frequency")):std::format("収支 {}/時 · {:.1f}本/時",format_yen(service.n("operatingBalance"),false),service.n("frequency")))+"</span><div class='service-controls'>"+
                    action_button("fare-less-"+service_id,"","−","{\"type\":\"railService\",\"action\":\"setFare\",\"serviceId\":"+service_id+",\"fare\":"+std::to_string(std::max(0.0,service.n("fare")-.25))+"}")+
                    "<span>"+(en?std::format("Fare ¥{}",fare_yen):std::format("運賃 {}円",fare_yen))+"</span>"+
                    action_button("fare-more-"+service_id,"","＋","{\"type\":\"railService\",\"action\":\"setFare\",\"serviceId\":"+service_id+",\"fare\":"+std::to_string(std::min(1.0e6,service.n("fare")+.25))+"}")+"</div><div class='service-controls'>"+
                    action_button("trainsets-less-"+service_id,"","−",service_command("trainsetsDown"),false,service.n("trainsets")>0)+"<span>"+(en?std::format("{:.0f} trains",service.n("trainsets")):std::format("{:.0f}編成",service.n("trainsets")))+"</span>"+
                    action_button("trainsets-more-"+service_id,"","＋",service_command("trainsetsUp"))+"</div>"+
                    action_button("service-"+service_id,"",en?(running?"Suspend":"Start"):(running?"運休":"運行開始"),service_command(running?"suspend":"start"))+"</div>";
            }
        }
        html("panel",panel,panel_markup);
    }
    void refresh_dynamic() {
        const bool en=english_mode;
        const auto& costs=live["regionalTransport"]["costs"];
        if(!costs.fields.empty()) {
            quotes["regional.busStop"]={"regional.busStop",format_yen(costs.n("busStop"),en),"",rml_text("生活道路のそば",en),true,"","2 × 6m"};
            quotes["regional.line"]={"regional.line",format_yen(0.0,en),"",rml_text("2停留所と道路の往復経路",en),true,"",""};
            quotes["regional.harbor"]={"regional.harbor",format_yen(costs.n("harbor"),en),"",rml_text("道路のある水際と外部航路",en),true,"","28 × 48m"};
            quotes["regional.airfield"]={"regional.airfield",format_yen(costs.n("airfield"),en),"",rml_text("道路のある平坦な空き地",en),true,"","85 × 320m"};
            quotes["regional.cargoPort"]={"regional.cargoPort",format_yen(costs.n("cargoPort"),en),"",rml_text("入口に道路、岸壁に外部航路",en),true,"","240 × 90m"};
            quotes["regional.regionalAirport"]={"regional.regionalAirport",format_yen(costs.n("regionalAirport"),en),"",rml_text("入口に道路、敷地に平坦な陸地",en),true,"","175 × 640m"};
        }
        std::vector<Item> direct;
        std::string signature=std::to_string(direct_use)+":"+std::to_string(en?1:0);
        for(const auto& building:live["directConstruction"]["items"].list) {
            if(direct_use>=0 && building.n("use")!=direct_use)continue;
            const auto key=building.s("id"),id="direct:"+key;
            const auto name=building.s("name");
            const auto price=format_yen(building.n("price"),en);
            const auto footprint=std::format("{:.1f} × {:.1f}m",building.n("width"),building.n("depth"));
            quotes[id]={id,price,"",rml_text("道路から3m以内・平坦な空き地",en),true,"",footprint};
            direct.push_back(option(id.c_str(),name.c_str(),"Buildings","{\"type\":\"directConstruction\",\"id\":"+json_string(key)+",\"price\":"+std::format("{:.8f}",building.n("price"))+"}"));
            signature+=id+name+price;
        }
        if(signature!=direct_signature) {
            direct_signature=signature;groups[1].categories[5].items=std::move(direct);
            if(group==1 && category==5)render_items();
        }
        std::string filters;
        if(group==1 && category==5) {
            const std::array<int,5> values{-1,0,1,2,4};const std::array<const char*,5> labels{en?"All":"全","R","C","I","O"};
            for(std::size_t i=0;i<values.size();++i)filters+=action_button("direct-filter-"+std::to_string(values[i]),"",labels[i],"",direct_use==values[i]);
            filters+=action_button("direct-search","Settings",rml_text("建物名で検索・アセット詳細",en),"");
        }
        html("filters",filters,filters_markup);
    }
    void pick(const Item& item) {
        if(!available(item))return;
        if(item.command.starts_with("web:")){set_open(false);set_options(false);web_action(item.command.substr(4));return;}
        if(selected.starts_with("municipality.") && !item.id.starts_with("municipality."))emit("{\"type\":\"municipalityBrush\",\"active\":false}");
        selected=item.id;selection_group=group;selection_category=category;
        if(item.command.starts_with("auto:"))emit("{\"type\":\"zoneAuto\",\"preset\":"+json_string(item.command.substr(5))+",\"roadside\":"+std::string(live["zoning"].b("roadside")?"true":"false")+"}");
        else if(item.command.starts_with("municipality:"))municipality_command();
        else {
            if(item.id.starts_with("zone.") && !live["zoning"].b("active"))emit(control("Zoning"));
            emit(item.command);
        }
        set_options(true);render_items();refresh_dynamic();
    }
    void render_items() {
        const auto& g=groups[static_cast<std::size_t>(group)]; const auto& c=g.categories[static_cast<std::size_t>(category)];
        hover_id.clear();tip_markup.clear();el("tooltip")->SetProperty("visibility","hidden");
        for(std::size_t i=0;i<groups.size();++i)document->SetClass("group-"+std::to_string(i),static_cast<int>(i)==group);
        const bool flat=g.categories.size()==1;
        const bool show_items=!flat && (c.items.size()!=1 || (group==1 && category==5));
        const std::size_t scroll_space=c.items.size()>3?16:0;
        const std::size_t panel_width=(group==0 && category==6?216:76)+scroll_space;
        el("item-panel")->SetProperty("width",std::to_string(panel_width)+"dp");
        el("item-panel")->SetProperty("display",show_items?"block":"none");
        el("flyout")->SetProperty("width",std::to_string(show_items?panel_width+52:46)+"dp");
        std::string markup="<div class='tile-grid' style='height:"+std::to_string(std::max<std::size_t>(1,c.items.size())*64)+"dp;'>";
        if(c.items.empty())markup+="<div class='panel-help'>"+rml_text("この用途の建物はありません。",english_mode)+"</div>";
        for(std::size_t i=0;!flat && i<c.items.size();++i) {
            const auto& item=c.items[i]; const bool enabled=available(item);
            const auto label=rml_text(item.label,english_mode);
            markup+="<button id='item-"+std::to_string(i)+"' style='left:3dp;top:"+std::to_string(i*64+3)+"dp;' aria-label='"+escape_markup(label)+"' aria-disabled='"+(enabled?"false":"true")+"' class='item"+(selected==item.id?" selected":"")+(enabled?"":" locked")+"'>";
            markup+=picture(item);
            if(!enabled)markup+="<img class='lock' src='icon-ConstructionLock'/>";
            markup+="</button>";
        }
        el("items")->SetInnerRML(markup+"</div>");
        std::string categories;
        for(std::size_t i=0;!flat && i<g.categories.size();++i) {
            const std::string glyph="<img src='"+category_icon(group,i)+"'/>";
            const auto cat_label=rml_text(g.categories[i].label,english_mode);
            categories+="<button id='category-"+std::to_string(i)+"' aria-label='"+escape_markup(cat_label)+"' class='"+(static_cast<int>(i)==category?"selected":"")+"'>"+glyph+"</button>";
        }
        if(flat)for(std::size_t i=0;i<c.items.size();++i) {
            const auto label=rml_text(c.items[i].label,english_mode);
            categories+="<button id='item-"+std::to_string(i)+"' aria-label='"+escape_markup(label)+"' class='"+(selected==c.items[i].id?"selected":"")+"'>"+picture(c.items[i])+"</button>";
        }
        el("categories")->SetInnerRML(categories);
        if(group!=1 || category!=5)html("filters","",filters_markup);
        refresh_options();
    }
    void update_tooltip() {
        auto* button=pointer_known?context->GetElementAtPoint({static_cast<float>(pointer_x),static_cast<float>(pointer_y)}):nullptr;
        while(button && button->GetTagName()!="button")button=button->GetParentNode();
        const auto id=button?button->GetId():std::string{};
        const double now=system.GetElapsedTime();
        if(id.empty() || id!=hover_id) {
            el("tooltip")->SetProperty("visibility","hidden");hover_id=id;tip_markup.clear();hover_since=now;
            return;
        }
        if(now-hover_since<.18)return;
        std::string text;
        if(id.starts_with("item-")) {
            const auto& g=groups[static_cast<std::size_t>(group)];const auto& c=g.categories[static_cast<std::size_t>(category)];
            const auto index=static_cast<std::size_t>(std::stoi(id.substr(5)));if(index>=c.items.size())return;
            const auto& item=c.items[index];
            text="<small>"+escape_markup(rml_text(g.label,english_mode)+" / "+rml_text(c.label,english_mode))+"</small><strong>"+escape_markup(rml_text(item.label,english_mode))+"</strong>";
            if(const auto quote=quotes.find(item.id);quote!=quotes.end()) {
                const std::string upkeep=english_mode?quote->second.upkeep:quote_text(quote->second.upkeep);
                text+="<span class='price'>"+escape_markup(quote->second.price+(upkeep.empty()?"":" ・ "+upkeep))+"</span>";
                if(!quote->second.condition.empty())text+="<span class='"+std::string(quote->second.available?"condition":"unavailable")+"'>"+escape_markup(english_mode?quote->second.condition:quote_text(quote->second.condition))+"</span>";
                if(!quote->second.capacity.empty() || !quote->second.footprint.empty())text+="<span class='condition'>"+escape_markup((english_mode?quote->second.capacity:quote_text(quote->second.capacity))+" · "+(english_mode?quote->second.footprint:quote_text(quote->second.footprint)))+"</span>";
            }
            else if(item.id.starts_with("zone.") || item.id.starts_with("auto.") || item.id.starts_with("prop.") || item.id.starts_with("municipality."))text+="<span class='price'>"+escape_markup(format_yen(0.0,english_mode))+"</span>";
            if(!available(item) && item.id.starts_with("zone.industrial"))text+="<span class='unavailable'>"+escape_markup(rml_text(live["unlocks"].s("industrialReason","マイルストーン達成後に利用できます"),english_mode))+"</span>";
            text+="<span>"+escape_markup(item_help(item,english_mode))+"</span>";
        } else if(id.starts_with("category-")) {
            const auto index=static_cast<std::size_t>(std::stoi(id.substr(9)));
            const auto& g=groups[static_cast<std::size_t>(group)];
            if(index<g.categories.size())text="<strong>"+escape_markup(rml_text(g.label,english_mode)+" / "+rml_text(g.categories[index].label,english_mode))+"</strong>";
        } else text="<strong>"+escape_markup(button->GetAttribute<Rml::String>("data-tip",""))+"</strong>";
        if(text=="<strong></strong>")return;
        auto* tip=el("tooltip");
        if(text!=tip_markup) {
            tip_markup=text;tip->SetInnerRML(text);
            const float width=std::min((id.starts_with("item-")?250.F:156.F)*style.scale,static_cast<float>(state.width)-24*style.scale);
            tip->SetProperty(Rml::PropertyId::Width,Rml::Property(width,Rml::Unit::PX));
            context->Update();
        }
        const float gap=10*style.scale;
        float x=static_cast<float>(pointer_x)+16*style.scale,y=static_cast<float>(pointer_y)+20*style.scale;
        x=std::clamp(x,gap,std::max(gap,static_cast<float>(state.width)-tip->GetOffsetWidth()-gap));
        if(y+tip->GetOffsetHeight()+gap>state.height)y=static_cast<float>(pointer_y)-tip->GetOffsetHeight()-12*style.scale;
        y=std::clamp(y,gap,std::max(gap,static_cast<float>(state.height)-tip->GetOffsetHeight()-gap));
        tip->SetProperty(Rml::PropertyId::Left,Rml::Property(x,Rml::Unit::PX));
        tip->SetProperty(Rml::PropertyId::Top,Rml::Property(y,Rml::Unit::PX));
        tip->SetProperty("visibility","visible");
    }
    bool owns(int x,int y) const {
        if(!visible || !context) return false;
        auto* hit=context->GetElementAtPoint({static_cast<float>(x),static_cast<float>(y)});
        return hit && hit!=document && hit->GetTagName()!="body";
    }
    void ProcessEvent(Rml::Event& event) override {
        auto* button=event.GetTargetElement(); while(button && button->GetTagName()!="button")button=button->GetParentNode();
        if(!button)return;
        const auto id=button->GetId();
        if(button->HasAttribute("disabled"))return;
        const auto command=button->GetAttribute<Rml::String>("data-command","");
        if(!command.empty()){emit(command);return;}
        if(id.starts_with("group-")) {
            flush_deferred_snapshot();
            const int next=std::stoi(id.substr(6));
            if(open && next==group){set_open(false);return;}
            web_action("closeFeature");web_action("closeNews");
            // Another group starts from a clean tool. Otherwise the previous
            // road tool and its option bar stay armed behind the new menu, and
            // a ground click builds a road or opens road controls.
            if((options || !selected.empty()) && next!=selection_group){emit(control("CloseContext"));selected.clear();set_options(false);}
            group=next;category=remembered_category[static_cast<std::size_t>(group)];render_items();refresh_dynamic();set_open(true);
            const auto& g=groups[static_cast<std::size_t>(group)];
            const auto& opened=g.categories[static_cast<std::size_t>(category)].items;
            if(g.categories.size()==1 && g.categories[0].items.size()==1){const auto item=g.categories[0].items[0];pick(item);set_open(false);}
            // Opening the municipality category starts its paint brush.
            else if(opened.size()==1 && opened[0].id=="municipality.paint" &&
                selected!=opened[0].id){const auto item=opened[0];pick(item);}
        } else if(id.starts_with("category-")) {category=std::stoi(id.substr(9));remembered_category[static_cast<std::size_t>(group)]=category;render_items();refresh_dynamic();const auto& items=groups[static_cast<std::size_t>(group)].categories[static_cast<std::size_t>(category)].items;if(items.size()==1){const auto item=items[0];pick(item);}}
        else if(id.starts_with("item-")) {
            const auto item=groups[static_cast<std::size_t>(group)].categories[static_cast<std::size_t>(category)].items[static_cast<std::size_t>(std::stoi(id.substr(5)))];pick(item);
        }
        else if(id=="folded") {flush_deferred_snapshot();group=selection_group;category=selection_category;render_items();refresh_dynamic();set_open(true);}
        else if(id.starts_with("direct-filter-")){direct_use=std::stoi(id.substr(14));refresh_dynamic();}
        else if(id=="direct-search"){set_open(false);set_options(false);web_action("direct");}
        else if(id=="regional-manage") {
            const bool bus=selected=="regional.busStop" || selected=="regional.line";
            set_open(false);set_options(false);web_action(bus?"transportBus":"transportExternal");
        }
        else if(id=="area-less" || id=="area-more") {
            constexpr std::array<double,8> radii{16,32,48,64,96,128,192,256};
            auto it=std::lower_bound(radii.begin(),radii.end(),municipality_radius);
            auto index=std::min<std::ptrdiff_t>(std::distance(radii.begin(),it),7);
            index=std::clamp<std::ptrdiff_t>(index+(id=="area-more"?1:-1),0,7);
            municipality_radius=radii[static_cast<std::size_t>(index)];municipality_command();refresh_options();
        } else if(id=="area-target") {
            std::vector<std::uint64_t> ids{0};for(const auto& town:live["regionalNetwork"]["municipalities"].list)if(!town.b("isDefault"))ids.push_back(static_cast<std::uint64_t>(town.n("id")));
            const auto it=std::find(ids.begin(),ids.end(),municipality_target);
            const auto index=it==ids.end()?0:static_cast<std::size_t>(std::distance(ids.begin(),it)+1)%ids.size();
            municipality_target=ids[index];municipality_command();refresh_options();
        } else if(id=="tray-close")set_open(false);
        else if(id=="pin"){pinned=!pinned;button->SetClass("selected",pinned);}
        else if(id=="close"){emit(control("CloseContext"));set_open(false);set_options(false);}
    }
    ~Impl() override {if(initialized)Rml::Shutdown();}
};
RmlConstruction::RmlConstruction() : impl_(std::make_unique<Impl>()) {}
RmlConstruction::~RmlConstruction()=default;
bool RmlConstruction::initialize(const std::filesystem::path& directory,Command command,WebAction web_action) {
    auto& s=*impl_; s.command=std::move(command);s.web_action=std::move(web_action);
    s.renderer=std::make_unique<RmlMeshRenderer>(directory);
    Rml::SetSystemInterface(&s.system);Rml::SetRenderInterface(s.renderer.get());
    if(!Rml::Initialise())return false;
    s.initialized=true;
    if(!UiIconSystem::instance().atlas() || !UiIconSystem::instance().atlas()->valid()) {
        std::string error; (void)UiIconSystem::instance().load_default(&error);
    }
    // The HUD's Japanese UI font (staged with the web UI). RmlUi loads the
    // variable TTF's named 400/700 instances; it has no font-family stacks
    // and its fallback faces ignore weight, so Noto Sans JP (which includes
    // Latin glyphs) is the whole family rather than Inter + a JP fallback.
    // Yu Gothic remains the fallback when the project font is missing.
    std::array<wchar_t,MAX_PATH> windows{};GetWindowsDirectoryW(windows.data(),static_cast<UINT>(windows.size()));
    const auto fonts=std::filesystem::path(windows.data())/L"Fonts";
    const auto noto=directory.parent_path()/L"web_ui"/L"fonts"/L"NotoSansJP-Variable.ttf";
    std::error_code font_error;
    const bool project_font=std::filesystem::is_regular_file(noto,font_error) &&
        Rml::LoadFontFace(noto.generic_string(),"Metroplex JP",Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Normal);
    if(project_font) {
        Rml::LoadFontFace(noto.generic_string(),"Metroplex JP",Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Bold);
    } else {
        core::log(core::LogLevel::Warning,"RmlUi construction: Noto Sans JP not found next to the web UI; using Yu Gothic");
        if(!Rml::LoadFontFace((fonts/L"YuGothM.ttc").generic_string(),"Metroplex JP",Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Normal))return false;
        Rml::LoadFontFace((fonts/L"YuGothB.ttc").generic_string(),"Metroplex JP",Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Bold);
    }
    for(const wchar_t* fallback_name:{L"segoeui.ttf",L"msyh.ttc",L"msjh.ttc",L"malgun.ttf",L"LeelawUI.ttf",L"tahoma.ttf"}) {
        const auto path=fonts/fallback_name;
        if(std::filesystem::is_regular_file(path,font_error))
            Rml::LoadFontFace(path.generic_string(),true);
    }
    s.context=Rml::CreateContext("metroplex-construction",{1920,1080});
    s.document=s.context?s.context->LoadDocument((directory/"construction.rml").generic_string()):nullptr;
    if(!s.document)return false;
    std::string toolbar;
    for(std::size_t i=0;i<s.groups.size();++i)toolbar+="<button id='group-"+std::to_string(i)+"' class='root-"+std::to_string(i)+"' aria-label='"+s.groups[i].label+"' data-tip='"+s.groups[i].label+"'><img src='art/"+group_icons[i]+".png'/></button>";
    s.el("toolbar")->SetInnerRML(toolbar);s.render_items();s.document->Show();
    s.document->AddEventListener("click",&s);
    core::log(core::LogLevel::Info,"RmlUi construction initialized in the main DX12 frame");return true;
}
void RmlConstruction::set_catalog(std::vector<RetainedConstructionQuote> quotes) {
    auto& s=*impl_;s.quotes.clear();for(auto& quote:quotes)s.quotes.emplace(quote.id,std::move(quote));
    if(s.document)s.render_items();
}
void RmlConstruction::set_snapshot(std::string_view snapshot) {
    auto& s=*impl_;
    if(!s.document) {
        s.deferred_snapshot.assign(snapshot);
        s.has_deferred_snapshot=true;
        return;
    }
    if(!s.open && !s.options) {
        s.deferred_snapshot.assign(snapshot);
        s.has_deferred_snapshot=true;
        if(snapshot.find("\"directConstruction\":")!=std::string_view::npos) {
            s.has_deferred_snapshot=false;
            s.apply_snapshot(snapshot);
        }
        return;
    }
    s.apply_snapshot(snapshot);
}
void RmlConstruction::set_style(RetainedConstructionStyle style) {
    auto& s=*impl_;
    if(std::abs(style.scale-s.style.scale)>.001F || std::abs(style.bottom-s.style.bottom)>1.F)
        core::log_format(core::LogLevel::Info,"RmlUi construction layout scale={} bottom={}",style.scale,style.bottom);
    if(style.feature_open && !s.style.feature_open) {s.set_open(false);s.set_options(false);}
    s.style=style;
}
bool RmlConstruction::pointer(std::string_view phase,unsigned button,int x,int y) {
    auto& s=*impl_;if(!s.visible)return false;
    s.pointer_x=x;s.pointer_y=y;s.pointer_known=true;
    s.context->ProcessMouseMove(x,y,0);
    const bool hit=s.owns(x,y);
    if(hit!=s.pointer_over) {s.pointer_over=hit;s.web_action(hit?"pointer":"worldPointer");}
    if(phase=="down") {
        if(!hit){s.world_drag=true;return false;}
        s.drag=true;s.drag_button=button;s.context->ProcessMouseButtonDown(button==1?2:button==2?1:0,0);return true;
    }
    if(phase=="up" || phase=="cancel") {
        if(s.world_drag){s.world_drag=false;return false;}
        const bool capture=s.drag;
        if(capture) {
            if(phase=="cancel")s.context->ProcessMouseMove(-1,-1,0);
            s.context->ProcessMouseButtonUp(s.drag_button==1?2:s.drag_button==2?1:0,0);
        }
        s.drag=false;return capture || hit;
    }
    return s.drag || (hit && !s.world_drag);
}
bool RmlConstruction::wheel(float delta,int x,int y) {auto& s=*impl_;if(!s.owns(x,y))return false;s.context->ProcessMouseWheel(-delta,0);return true;}
bool RmlConstruction::escape() {auto& s=*impl_;if(!s.visible || (!s.open && !s.options))return false;s.emit(control("CloseContext"));s.set_open(false);s.set_options(false);return true;}
void RmlConstruction::cancel() {auto& s=*impl_;if(s.document){s.set_open(false);s.set_options(false);}s.drag=false;s.world_drag=false;if(s.pointer_over){s.pointer_over=false;s.web_action("worldPointer");}}
void RmlConstruction::frame(const RetainedConstructionFrame& frame) {
    auto& s=*impl_;s.state=frame;
    const bool show=frame.visible;
    s.renderer->begin(frame.width,frame.height);s.glass={};
    if(!s.document)return;
    if(show!=s.visible) {s.visible=show;s.document->SetProperty("visibility",show?"visible":"hidden");if(!show){s.drag=false;s.world_drag=false;s.el("tooltip")->SetProperty("visibility","hidden");if(s.pointer_over){s.pointer_over=false;s.web_action("worldPointer");}}}
    if(!show)return;
    s.context->SetDimensions({static_cast<int>(frame.width),static_cast<int>(frame.height)});
    s.context->SetDensityIndependentPixelRatio(s.style.scale);
    const float bottom=std::max(100.F,s.style.bottom/s.style.scale);
    s.el("toolbar")->SetProperty("bottom",std::to_string(bottom)+"dp");
    const auto available_height=(static_cast<float>(frame.height)-s.style.bottom)/std::max(.1F,s.style.scale)-16.F;
    s.el("categories")->SetProperty("max-height",std::to_string(std::clamp(available_height,80.F,430.F))+"dp");
    s.document->SetClass("reduced",s.style.reduced_motion);s.document->SetClass("opaque",!s.style.glass || s.style.reduce_transparency || s.style.high_contrast);
    if(s.open && !s.pinned && ((frame.placing && !s.was_placing) || (frame.building && frame.cash<s.last_cash-.5)))s.set_open(false);
    s.was_placing=frame.placing;
    s.last_cash=frame.cash;
    s.el("folded")->SetProperty("visibility",s.options && !s.open?"visible":"hidden");
    s.el("folded")->SetProperty("bottom",std::to_string(bottom)+"dp");
    s.context->Update();
    if(s.options && !s.advanced_markup.empty()) {
        const auto top=s.el("options")->GetAbsoluteOffset(Rml::BoxArea::Border).y;
        s.el("advanced")->SetProperty(Rml::PropertyId::Bottom,Rml::Property(static_cast<float>(frame.height)-top+6*s.style.scale,Rml::Unit::PX));
    }
    if(s.open) {
        const std::string anchor_id="group-"+std::to_string(s.group);
        const auto anchor=s.el(anchor_id.c_str())->GetAbsoluteOffset(Rml::BoxArea::Border);
        const float limit=static_cast<float>(frame.height)-s.style.bottom-s.el("flyout")->GetOffsetHeight();
        const float top=std::max(8*s.style.scale,std::min(anchor.y,limit));
        s.el("flyout")->SetProperty(Rml::PropertyId::Top,Rml::Property(top,Rml::Unit::PX));
        s.context->Update();
    }
    s.update_tooltip();s.context->Update();s.context->Render();
    if(s.style.glass && !s.style.reduce_transparency && !s.style.high_contrast) {
        auto& glass=s.glass;glass.viewport_width=frame.width;glass.viewport_height=frame.height;glass.serial=1;
        for(const auto* id:{"toolbar","categories","item-panel","options","advanced","folded","tooltip"}) {
            if(!s.open && (std::string_view(id)=="categories" || std::string_view(id)=="item-panel"))continue;
            auto* node=s.el(id);if(!node->IsVisible(true))continue;
            const auto position=node->GetAbsoluteOffset(Rml::BoxArea::Border);
            const float width=node->GetOffsetWidth(),height=node->GetOffsetHeight();
            if(width<1 || height<1)continue;
            auto& surface=glass.surfaces[glass.count++];surface.enabled=true;surface.id=50000+glass.count;surface.serial=1;
            surface.viewport_width=frame.width;surface.viewport_height=frame.height;
            surface.x=position.x;surface.y=position.y;surface.width=width;surface.height=height;
            surface.radius=(std::string_view(id)=="toolbar"?24.F:std::string_view(id)=="tooltip"?10.F:std::string_view(id)=="options"?16.F:14.F)*s.style.scale;
            surface.clip_left=std::max(0.F,surface.x);surface.clip_top=std::max(0.F,surface.y);
            surface.clip_right=std::min(static_cast<float>(frame.width),surface.x+width);surface.clip_bottom=std::min(static_cast<float>(frame.height),surface.y+height);
            surface.opacity=s.style.opacity;surface.reduced_motion=s.style.reduced_motion;
            surface.hover=node->IsPseudoClassSet("hover")?1.F:0.F;
        }
    }
}
const PlayerUiMesh& RmlConstruction::mesh() const {return impl_->renderer->mesh();}
std::vector<RetainedConstructionElement> RmlConstruction::inspect_layout() const {
    const auto& s=*impl_;std::vector<RetainedConstructionElement> result;
    if(!s.document)return result;
    const auto visit=[&](auto&& self,Rml::Element* node)->void {
        if(!node->GetId().empty()) {
            const auto offset=node->GetAbsoluteOffset(Rml::BoxArea::Border);
            auto* hit = s.context->GetElementAtPoint({offset.x + node->GetOffsetWidth() * .5F,
                offset.y + node->GetOffsetHeight() * .5F});
            const auto hit_description = hit ? hit->GetTagName() + ":" + hit->GetId() : "<none>";
            while (hit && hit->GetTagName() != "button") hit = hit->GetParentNode();
            result.push_back({node->GetId(),node->GetAttribute<Rml::String>("aria-label",""),offset.x,offset.y,
                node->GetOffsetWidth(),node->GetOffsetHeight(),s.visible && node->IsVisible(true),
                !node->HasAttribute("disabled") && node->GetAttribute<Rml::String>("aria-disabled","false") != "true",
                hit ? "button:" + hit->GetId() : hit_description});
        }
        for(int i=0;i<node->GetNumChildren();++i)self(self,node->GetChild(i));
    };
    visit(visit,s.document);return result;
}
const graphics::dx12::NativeGlassSnapshot& RmlConstruction::glass() const {return impl_->glass;}
} // namespace metroplex::ui
