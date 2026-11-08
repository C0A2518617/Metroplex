#include "engine/ui/rml_construction.h"
#include "engine/ui/web_message_contract.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace metroplex::ui;
using Microsoft::WRL::ComPtr;
namespace {
void require(bool value,const std::string& message){if(!value)throw std::runtime_error(message);}
void check(HRESULT result){require(SUCCEEDED(result),"PNG encoder failed");}
void save_png(const std::filesystem::path& path,unsigned width,unsigned height,const std::vector<unsigned char>& pixels) {
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> encoder;ComPtr<IWICBitmapFrameEncode> frame;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    check(factory->CreateStream(&stream));check(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
    check(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    check(encoder->CreateNewFrame(&frame,nullptr));check(frame->Initialize(nullptr));check(frame->SetSize(width,height));
    auto format=GUID_WICPixelFormat32bppBGRA;check(frame->SetPixelFormat(&format));
    require(IsEqualGUID(format,GUID_WICPixelFormat32bppBGRA),"PNG encoder changed pixel format");
    auto bgra=pixels;for(std::size_t i=0;i<bgra.size();i+=4)std::swap(bgra[i],bgra[i+2]);
    check(frame->WritePixels(height,width*4,static_cast<UINT>(bgra.size()),bgra.data()));check(frame->Commit());check(encoder->Commit());
}
// Rasterize the exact premultiplied mesh and RGBA atlas emitted to the game's
// DX12 renderer. No desktop window, WebView, GPU or city simulation is created.
std::vector<unsigned char> raster(const PlayerUiMesh& mesh,unsigned width,unsigned height) {
    std::vector<unsigned char> image(static_cast<std::size_t>(width)*height*4);
    for(std::size_t i=0;i<image.size();i+=4){image[i]=22;image[i+1]=31;image[i+2]=43;image[i+3]=255;}
    struct V {float x,y;const UiRenderVertex* source;};
    const auto point=[&](const UiRenderVertex& v){return V{(v.position[0]+1)*.5F*static_cast<float>(width),(1-v.position[1])*.5F*static_cast<float>(height),&v};};
    const auto edge=[](V a,V b,float x,float y){return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);};
    const auto top_left=[](V a,V b){return b.y<a.y || (b.y==a.y && b.x>a.x);};
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        V a=point(mesh.vertices[mesh.indices[i]]),b=point(mesh.vertices[mesh.indices[i+1]]),c=point(mesh.vertices[mesh.indices[i+2]]);
        float area=edge(a,b,c.x,c.y);if(std::abs(area)<.0001F)continue;if(area<0){std::swap(b,c);area=-area;}
        const int left=std::max(0,static_cast<int>(std::floor(std::min({a.x,b.x,c.x})))),right=std::min(static_cast<int>(width),static_cast<int>(std::ceil(std::max({a.x,b.x,c.x}))));
        const int top=std::max(0,static_cast<int>(std::floor(std::min({a.y,b.y,c.y})))),bottom=std::min(static_cast<int>(height),static_cast<int>(std::ceil(std::max({a.y,b.y,c.y}))));
        for(int y=top;y<bottom;++y)for(int x=left;x<right;++x) {
            const float px=static_cast<float>(x)+.5F,py=static_cast<float>(y)+.5F;
            float wa=edge(b,c,px,py),wb=edge(c,a,px,py),wc=edge(a,b,px,py);
            if(wa<0 || wb<0 || wc<0 || (wa==0 && !top_left(b,c)) || (wb==0 && !top_left(c,a)) || (wc==0 && !top_left(a,b)))continue;
            wa/=area;wb/=area;wc/=area;std::array<float,4> color{};
            for(std::size_t k=0;k<4;++k)color[k]=wa*a.source->color[k]+wb*b.source->color[k]+wc*c.source->color[k];
            if(a.source->texture_mode<3.5F && mesh.rgba_atlas) {
                const auto& atlas=*mesh.rgba_atlas;
                const float u=wa*a.source->texcoord[0]+wb*b.source->texcoord[0]+wc*c.source->texcoord[0],v=wa*a.source->texcoord[1]+wb*b.source->texcoord[1]+wc*c.source->texcoord[1];
                const float tx=u*static_cast<float>(atlas.width)-.5F,ty=v*static_cast<float>(atlas.height)-.5F;
                const int ix=static_cast<int>(std::floor(tx)),iy=static_cast<int>(std::floor(ty));
                const float fx=tx-std::floor(tx),fy=ty-std::floor(ty);
                for(std::size_t k=0;k<4;++k) {
                    float sample=0;
                    for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){const auto sx=std::clamp(ix+dx,0,static_cast<int>(atlas.width)-1),sy=std::clamp(iy+dy,0,static_cast<int>(atlas.height)-1);sample+=atlas.pixels[(static_cast<std::size_t>(sy)*atlas.width+sx)*4+k]*(dx?fx:1-fx)*(dy?fy:1-fy)/255.F;}
                    color[k]*=sample;
                }
            }
            auto* target=image.data()+(static_cast<std::size_t>(y)*width+x)*4;
            for(std::size_t k=0;k<3;++k)target[k]=static_cast<unsigned char>(std::clamp(color[k]*255.F+target[k]*(1-color[3]),0.F,255.F));
        }
    }
    return image;
}
}
#include "playground.h"
int wmain(int argc,wchar_t** argv) {
    const auto started=std::chrono::steady_clock::now();
    try {
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
        const auto bin=std::filesystem::absolute(argv[0]).parent_path();
        if(argc>1 && (std::wstring_view(argv[1])==L"--play" || std::wstring_view(argv[1])==L"--play-smoke"))return construction_playground(bin,std::wstring_view(argv[1])==L"--play-smoke");
        const auto output=argc>1?std::filesystem::path(argv[1]):bin/L"ui-captures";std::filesystem::create_directories(output);
        const unsigned width=argc>2?std::clamp(static_cast<unsigned>(std::stoul(argv[2])),640U,3840U):1280;
        const unsigned height=argc>3?std::clamp(static_cast<unsigned>(std::stoul(argv[3])),480U,2160U):720;
        RmlConstruction ui;std::vector<std::string> commands,actions;
        require(ui.initialize(bin/L"rml_construction",[&](std::string command){require(validate_web_message(command).accepted,"Invalid emitted command: "+command);commands.push_back(std::move(command));},[&](std::string_view action){actions.emplace_back(action);}),"RmlUi initialization failed");
        RetainedConstructionFrame state;state.width=width;state.height=height;state.visible=true;state.cash=100000;
        RetainedConstructionStyle style;style.scale=width>=1800?1.275F:1.F;style.bottom=150*style.scale;style.glass=false;style.reduced_motion=true;ui.set_style(style);
        ui.set_catalog({{"build.fire","$1000","$350 / 月","道路から3m以内",true,"500","18 × 14m"},{"road.local","$11 / m","","",true,"",""},
            {"build.sewage","$5000","$100 / 月","道路から3m以内",true,"2500","48 × 44m"}});
        std::string fixture=R"({"unlocks":{"industrial":true},"zoning":{"active":false,"depth":10,"paintMode":"Fill"},"terrain":{"radius":8,"strength":0.8},"directConstruction":{"items":[)";
        for(int i=0;i<12;++i){if(i)fixture+=',';fixture+="{\"id\":\"fixture-"+std::to_string(i)+"\",\"name\":\"住宅 "+std::to_string(i+1)+"\",\"use\":0,\"price\":1000,\"width\":10,\"depth\":12}";}
        fixture+="]}}";ui.set_snapshot(fixture);
        const auto frame=[&](){ui.frame(state);ui.frame(state);};
        const auto element=[&](std::string_view id){const auto layout=ui.inspect_layout();const auto found=std::find_if(layout.begin(),layout.end(),[&](const auto& e){return e.id==id;});require(found!=layout.end(),"Missing element: "+std::string(id));return *found;};
        const auto click=[&](std::string_view id){frame();const auto e=element(id);require(e.visible,"Hidden target: "+std::string(id));const int x=static_cast<int>(e.x+e.width*.5F),y=static_cast<int>(e.y+e.height*.5F);require(ui.pointer("down",0,x,y),"Pointer down missed "+std::string(id));require(ui.pointer("up",0,x,y),"Pointer up missed "+std::string(id));frame();};
        std::ofstream report(output/L"checks.txt");unsigned captures=0;
        const auto capture=[&](const std::string& name){ui.pointer("move",0,static_cast<int>(width)-4,4);frame();save_png(output/(name+".png"),width,height,raster(ui.mesh(),width,height));std::ofstream layout(output/(name+".tsv"));layout<<"id\tlabel\tx\ty\twidth\theight\tvisible\n";for(const auto& e:ui.inspect_layout())layout<<e.id<<'\t'<<e.label<<'\t'<<e.x<<'\t'<<e.y<<'\t'<<e.width<<'\t'<<e.height<<'\t'<<e.visible<<'\n';report<<"PASS "<<name<<'\n';++captures;};
        frame();capture("01-toolbar");
        click("group-7");require(commands.back().find("Demolition")!=std::string::npos,"Root demolition did not activate");require(!element("flyout").visible,"Single root opened a redundant tier");capture("02-demolition");ui.cancel();
        click("group-5");require(!element("item-panel").visible,"Terrain opened tier 3");require(element("item-0").label=="盛り上げる","Terrain is not in tier 2");click("item-1");require(commands.back().find("Lower")!=std::string::npos,"Lower terrain command missing");capture("03-terrain");ui.cancel();
        click("group-1");
        for(int category=1;category<=4;++category){click("category-"+std::to_string(category));const auto layout=ui.inspect_layout();for(const auto& e:layout)if(e.id.starts_with("item-"))require(e.label!="指定解除","Duplicated zone eraser");}
        click("category-1");const auto a=element("item-0"),b=element("item-1");require(std::abs(a.x-b.x)<1 && b.y>a.y+a.height,"Tier 3 is not one vertical column");click("item-2");require(commands.back().find("\"density\":3")!=std::string::npos,"High residential density command missing");capture("04-residential-high");
        click("category-0");require(element("item-2").label=="スマート RC","Smart zone presets are incomplete");capture("04b-smart-zone");
        click("category-2");require(element("item-3").visible,"Commercial densities are incomplete");capture("04c-commercial");
        click("category-6");require(commands.back().find("ZoneClear")!=std::string::npos,"Shared zone clear command missing");require(!element("item-panel").visible,"Shared clear opened tier 3");capture("05-zone-clear");
        click("category-5");require(std::abs(element("item-0").x-element("item-5").x)<1,"Catalog is not vertical");capture("06-direct-catalog");ui.cancel();
        click("group-6");require(commands.back().find("municipalityBrush")!=std::string::npos && commands.back().find("\"mode\":\"paint\"")!=std::string::npos,"Area root did not activate painting");require(element("category-1").visible && !element("item-panel").visible,"Area categories are not reachable beside the armed brush");capture("07-area-paint");ui.cancel();
        const auto before_fire=commands.size();click("group-3");require(commands.size()==before_fire+1 && commands.back().find("CloseContext")!=std::string::npos,"Emergency group did not clear the previous tool without arming fire");click("category-0");require(commands.back().find("CivicFire")!=std::string::npos,"Single fire category did not activate");require(!element("item-panel").visible,"Single category opened tier 3");capture("08-fire");ui.cancel();
        click("group-2");click("category-2");require(element("item-panel").visible,"Telecom catalog did not open tier 3");capture("09-telecom");ui.cancel();
        click("group-4");click("category-2");require(element("item-panel").visible,"Decoration catalog did not open tier 3");capture("10-decoration");ui.cancel();
        click("group-0");require(element("category-7").visible && element("category-8").visible,"Regional transport categories are not reachable");capture("11-roads");
        click("category-5");require(element("item-3").visible,"Rail track catalog is incomplete");capture("12-rail-tracks");
        click("category-6");const auto before_rail_management=commands.size();click("item-1");
        require(actions.back()=="transportService" && commands.size()==before_rail_management,
            "Rail management must not replace the current native tool");ui.cancel();
        click("group-0");click("category-7");
        require(element("item-0").label=="バス停" && element("item-1").label=="バス路線を引く","Native bus actions missing");
        click("item-0");require(commands.back().find("\"action\":\"busStop\"")!=std::string::npos,"Bus stop did not activate");
        click("item-1");require(commands.back().find("\"action\":\"line\"")!=std::string::npos,"Bus line did not activate");
        ui.set_snapshot(R"({"regionalTransport":{"tool":3,"status":"停留所を選択","pendingStops":[],"costs":{"busStop":20,"harbor":6000,"airfield":18000}}})");frame();
        require(!element("regional-finish").enabled,"Empty bus line can be opened");
        ui.set_snapshot(R"({"regionalTransport":{"tool":3,"status":"2停留所","pendingStops":[1,2],"costs":{"busStop":20,"harbor":6000,"airfield":18000}}})");frame();
        require(element("regional-finish").enabled,"Connected stops did not enable opening");
        click("regional-back");require(commands.back().find("\"action\":\"back\"")!=std::string::npos,"Bus stop undo missing");
        click("regional-finish");require(commands.back().find("\"action\":\"finish\"")!=std::string::npos,"Bus line finish missing");
        click("regional-manage");require(actions.back()=="transportBus","Bus management did not open its own tab");
        click("group-0");click("category-8");
        require(element("item-0").label=="簡易港" && element("item-1").label=="簡易飛行場","Native outside transport actions missing");
        click("item-0");require(commands.back().find("\"action\":\"harbor\"")!=std::string::npos,"Harbor did not activate");
        click("item-1");require(commands.back().find("\"action\":\"airfield\"")!=std::string::npos,"Airfield did not activate");
        click("regional-rotate");require(commands.back().find("\"action\":\"rotate\"")!=std::string::npos,"Airfield rotation missing");
        click("regional-manage");require(actions.back()=="transportExternal","Outside management did not open its own tab");ui.cancel();
        click("group-2");click("category-0");require(element("item-0").label=="送電線","Power line is not first in the power catalog");capture("13-power");
        // The fourth water-service card is clipped by the shipped scrolling
        // list. Exercise pointer/wheel input before its real button click,
        // rather than invoking a hidden/off-clip element or emitting a command.
        click("category-1");
        unsigned scrolls = 0;
        for (; scrolls < 12; ++scrolls) {
            frame();
            const auto item = element("item-3"), list = element("items");
            const float center = item.y + item.height * .5F;
            std::cout << "Facility scroll frame=" << scrolls << " item_top=" << item.y << " center=" << center
                << " clip_top=" << list.y << " clip_bottom=" << list.y + list.height << " hit=" << item.center_hit << '\n';
            if (center > list.y && center < list.y + list.height && item.center_hit == "button:" + item.id) break;
            const int x = static_cast<int>(list.x + list.width * .5F);
            const int y = static_cast<int>(list.y + list.height * .5F);
            (void)ui.pointer("move", 0, x, y);
            require(ui.wheel(center >= list.y + list.height * .5F ? -1.F : 1.F, x, y), "Facility item list wheel missed");
            // RmlUi smooth scrolling uses the SystemInterface steady clock.
            // Back-to-back windowless Update calls are not rendered frames;
            // allow one normal frame interval before checking the new offset.
            std::this_thread::sleep_for(std::chrono::milliseconds{16});
        }
        require(scrolls > 0 && scrolls < 12, "Fourth facility tile did not become hittable through scrolling");
        // A center entering the clip does not mean the smooth wheel gesture
        // has finished. Wait for three real, stable layout frames before the
        // down/up action so scrolling cannot change its target mid-click.
        float previous_top = element("item-3").y;
        unsigned stable_frames = 0;
        for (unsigned settle = 0; settle < 32 && stable_frames < 3; ++settle) {
            std::this_thread::sleep_for(std::chrono::milliseconds{16});
            frame();
            const float top = element("item-3").y;
            stable_frames = std::abs(top - previous_top) < .1F ? stable_frames + 1U : 0U;
            previous_top = top;
        }
        require(stable_frames == 3, "Facility list smooth scrolling did not settle before selection");
        const auto sewage = element("item-3");
        require(sewage.enabled && sewage.center_hit == "button:" + sewage.id,
            "Sewage tile is not enabled and directly hittable after list scrolling");
        const auto before_sewage = commands.size();
        std::cout << "Facility scroll target id=" << sewage.id << " label=" << sewage.label
            << " point=" << sewage.x + sewage.width * .5F << ',' << sewage.y + sewage.height * .5F
            << " enabled=" << sewage.enabled << " center_hit=" << sewage.center_hit
            << " commands_before=" << before_sewage << '\n';
        click("item-3");
        for (std::size_t i = before_sewage; i < commands.size(); ++i)
            std::cout << "Facility scroll command[" << i - before_sewage << "]=" << commands[i] << '\n';
        if (commands.size() == before_sewage)
            std::cout << "Facility scroll emitted no command; previous=" << (commands.empty() ? "<none>" : commands.back()) << '\n';
        require(commands.size() > before_sewage && commands.back().find("Sewage") != std::string::npos,
            "Scrolled sewage selection did not emit its validated command");
        report << "PASS clipped-facility-scroll scrolls=" << scrolls << '\n';
        report<<"commands="<<commands.size()<<" captures="<<captures<<" elapsed_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count()<<'\n';
        std::cout<<"PASS: "<<captures<<" actual RmlUi captures, "<<commands.size()<<" validated commands. "<<output.string()<<'\n';return 0;
    } catch(const std::exception& error){std::cerr<<"UI capture failed: "<<error.what()<<'\n';return 1;}
}
