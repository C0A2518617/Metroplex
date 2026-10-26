#pragma once
#include "engine/ui/rml_construction_state.h"
#include <windowsx.h>
#include <sstream>
#include <iomanip>
#include <map>

// Interactive host for the production RmlConstruction component. Only the
// simulation responses are fixtures; document, hit testing and input are shared.
namespace {
struct PlaygroundHost {
    using Fields=std::map<std::string,std::string>;
    std::map<std::string,Fields> sections;
    Fields roots;
    static std::string str(std::string_view value){std::ostringstream out;out<<std::quoted(std::string(value));return out.str();}
    static std::string object(const Fields& fields){std::string out="{";for(const auto& [k,v]:fields){if(out.size()>1)out+=',';out+=str(k)+':'+v;}return out+'}';}
    PlaygroundHost(){
        sections["unlocks"]={{"industrial","true"}};
        sections["construction"]={{"roadMode",str("Straight")},{"roadSnapEnabled","true"},{"gridSpacing","48"}};
        sections["zoning"]={{"active","false"},{"category",str("residential")},{"density","2"},{"depth","10"},{"paintMode",str("Fill")},{"autoPreset",str("RCIO")}};
        sections["terrain"]={{"radius","8"},{"strength","0.8"},{"falloff",str("Smooth")},{"canUndo","true"},{"canRedo","true"},{"canInfrastructureUndo","true"},{"canInfrastructureRedo","true"}};
        sections["development"]={{"underConstruction","12"},{"powerService","1"},{"waterService","0.95"},{"sewageService","0.9"}};
        sections["rail"]={{"construction","{\"snapEnabled\":true}"}};
        sections["regionalNetwork"]={{"municipalities","[{\"id\":1,\"name\":\"中央市\"},{\"id\":2,\"name\":\"港町\"}]"},{"paint","{\"canUndo\":true}"}};
        std::string items="[";
        for(int i=0;i<16;++i){if(i)items+=',';const int use=i%4==3?4:i%4;const char* names[]={"住宅","商店","工場","オフィス"};items+="{\"id\":\"preview-"+std::to_string(i)+"\",\"name\":"+str(std::string(names[i%4])+" "+std::to_string(i/4+1))+",\"use\":"+std::to_string(use)+",\"price\":"+std::to_string(1000+i*500)+",\"width\":12,\"depth\":16}";}
        sections["directConstruction"]={{"items",items+"]"}};
        roots={{"roadElevation","0"},{"roadHeightMode",str("FollowTerrain")},{"propSpacing","3"},{"propAlignRow","true"}};
    }
    std::string snapshot()const {Fields values=roots;for(const auto& [k,v]:sections)values[k]=object(v);return object(values);}
    void apply(std::string_view command){
        ConstructionValue parsed;require(ConstructionJson("{\"construction\":"+std::string(command)+"}").update(parsed),"Preview command parse failed");
        const auto& c=parsed["construction"];const auto type=c.s("type"),name=c.s("name");
        const auto number=[&](const char* key){return std::to_string(c.n(key));};
        const auto boolean=[&](const char* key){return std::string(c.b(key)?"true":"false");};
        const auto toggle=[&](const char* section,const char* key){auto& value=sections[section][key];value=value=="true"?"false":"true";};
        if(type=="control"){
            if(name=="Zoning")sections["zoning"]["active"]="true";
            else if(name=="ZoneClear")sections["zoning"]["erasing"]="true";
            else if(name.starts_with("Zone")){
                const std::map<std::string,std::string> uses{{"ZoneResidential","residential"},{"ZoneCommercial","commercial"},{"ZoneIndustrial","industrial"},{"ZoneOffice","office"},{"ZoneMixed","mixed"}};
                if(const auto it=uses.find(name);it!=uses.end()){sections["zoning"]["category"]=str(it->second);sections["zoning"]["erasing"]="false";}
            }
        } else if(type=="assist"){
            if(name=="Brush" || name=="Marquee" || name=="Fill")sections["zoning"]["paintMode"]=str(name);
            else if(name=="Straight" || name=="Curve" || name=="FreeMode" || name=="RoadGrid")sections["construction"]["roadMode"]=str(name=="FreeMode"?"Freeform":name=="RoadGrid"?"Grid":name);
            else {
                const std::map<std::string,std::string> flags{{"Anarchy","anarchy"},{"SnapMaster","roadSnapEnabled"},{"SnapNode","roadSnapNode"},{"SnapSegment","roadSnapSegment"},{"SnapOrthogonal","roadSnapOrthogonal"},{"SnapGuideline","roadSnapGuideline"},{"SnapLength","roadSnapLength"},{"SnapGrid","roadSnapGrid"},{"Parallel","roadParallel"},{"FacilityPositionSnap","positionSnapEnabled"},{"FacilityAngleSnap","angleSnapEnabled"}};
                if(const auto it=flags.find(name);it!=flags.end())toggle("construction",it->second.c_str());
            }
        } else if(type=="zoningDepth")sections["zoning"]["depth"]=number("depth");
        else if(type=="zoneStyle")sections["zoning"]["density"]=number("density");
        else if(type=="zoneAuto"){
            auto& z=sections["zoning"];z["active"]="true";z["erasing"]="false";z["category"]=str("auto");z["autoPreset"]=str(c.s("preset"));z["roadside"]=boolean("roadside");
        } else if(type=="terrainSettings"){
            for(const auto* key:{"radius","strength"})sections["terrain"][key]=number(key);
            sections["terrain"]["falloff"]=str(c.s("falloff"));
        } else if(type=="roadElevation")roots["roadElevation"]=number("height");
        else if(type=="roadHeightMode")roots["roadHeightMode"]=str(c.s("mode"));
        else if(type=="roadGridSpacing")sections["construction"]["gridSpacing"]=number("spacing");
        else if(type=="networkUpgrade")sections["upgrade"]={{"active",boolean("enabled")},{"kind",str(c.s("kind"))}};
        else if(type=="propSettings"){
            roots["propRowMode"]=c.s("mode")=="Row"?"true":"false";roots["propSpacing"]=number("spacing");roots["propAlignRow"]=boolean("align");
        } else if(type=="railTrackConfig"){
            if(c.fields.contains("height"))sections["rail"]["heightOffset"]=number("height");
            if(c.fields.contains("elevation"))sections["rail"]["elevationMode"]=str(c.s("elevation"));
        }
    }
};
struct ConstructionPlayground {
    RmlConstruction ui;
    PlaygroundHost host;
    RetainedConstructionFrame state;
    RetainedConstructionStyle style;
    std::filesystem::path output;
    std::vector<std::string> pending;
    std::vector<unsigned char> pixels;
    std::wstring feedback=L"左のアイコンから建設メニューを操作できます。";
    std::ofstream log;
    HWND window=nullptr;
    bool dirty=true,smoke=false;
    unsigned frames=0,command_count=0;
    static std::wstring wide(std::string_view text){const int size=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);std::wstring out(static_cast<std::size_t>(size),0);MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),out.data(),size);return out;}
    void reset(){ui.cancel();host=PlaygroundHost();pending.clear();state.cash=1000000;ui.set_snapshot(host.snapshot());dirty=true;feedback=L"サンプルデータをリセットしました。";}
    void render(){
        RECT bounds{};GetClientRect(window,&bounds);if(bounds.right<1 || bounds.bottom<1 || IsIconic(window))return;
        state.width=static_cast<unsigned>(bounds.right);state.height=static_cast<unsigned>(bounds.bottom);state.visible=true;
        style.scale=state.width>=1800?1.275F:1.F;style.bottom=150*style.scale;style.glass=false;ui.set_style(style);
        if(dirty){auto commands=std::move(pending);pending.clear();for(const auto& c:commands){host.apply(c);++command_count;}ui.set_snapshot(host.snapshot());dirty=false;}
        ui.frame(state);pixels=raster(ui.mesh(),state.width,state.height);
        for(std::size_t i=0;i<pixels.size();i+=4)std::swap(pixels[i],pixels[i+2]);
        InvalidateRect(window,nullptr,FALSE);++frames;
        const auto test_click=[&](std::string_view id){
            bool found=false;for(const auto& e:ui.inspect_layout())if(e.id==id && e.visible){
                const auto point=MAKELPARAM(static_cast<int>(e.x+e.width/2),static_cast<int>(e.y+e.height/2));
                SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,point);SendMessageW(window,WM_LBUTTONUP,0,point);found=true;break;
            }require(found,"Interactive target missing: "+std::string(id));
        };
        if(smoke){
            if(frames==2)test_click("group-1");
            if(frames==3)test_click("category-1");
            if(frames==4)test_click("item-2");
            if(frames==5)test_click("zone-depth-less");
            if(frames==6){
                require(command_count>=3,"Interactive window input did not emit commands");
                require(std::stod(host.sections["zoning"]["depth"])==9,"Option change did not round trip");
                require(std::stod(host.sections["zoning"]["density"])==3,"Density selection did not round trip");
                screenshot();SendMessageW(window,WM_KEYDOWN,VK_ESCAPE,0);DestroyWindow(window);
            }
        }
    }
    void screenshot(){auto rgba=pixels;for(std::size_t i=0;i<rgba.size();i+=4)std::swap(rgba[i],rgba[i+2]);save_png(output/L"playground.png",state.width,state.height,rgba);feedback=L"保存しました："+(output/L"playground.png").wstring();}
    void paint(){
        PAINTSTRUCT paint{};HDC dc=BeginPaint(window,&paint);
        if(!pixels.empty()){
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=static_cast<LONG>(state.width);info.bmiHeader.biHeight=-static_cast<LONG>(state.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
            SetDIBitsToDevice(dc,0,0,state.width,state.height,0,0,0,state.height,pixels.data(),&info,DIB_RGB_COLORS);
        }
        const auto font=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Yu Gothic UI");
        const auto previous=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(185,209,225));
        RECT text{110,18,static_cast<LONG>(state.width)-20,110};
        DrawTextW(dc,L"建設UIプレイグラウンド — 本体と共通のUI / サンプルデータ\nEsc：選択解除　F5：リセット　F6：アニメーション切替　F12：PNG保存　Alt+F4：終了\n都市描画・建設処理・Web画面連携は含みません。",-1,&text,DT_LEFT|DT_WORDBREAK);
        text={15,static_cast<LONG>(state.height)-45,static_cast<LONG>(state.width)-15,static_cast<LONG>(state.height)-5};SetTextColor(dc,RGB(226,234,242));DrawTextW(dc,feedback.c_str(),-1,&text,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS);
        SelectObject(dc,previous);DeleteObject(font);EndPaint(window,&paint);
    }
    LRESULT message(UINT message,WPARAM w,LPARAM l){
        const int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
        switch(message){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:paint();return 0;
        case WM_TIMER:render();return 0;
        case WM_GETMINMAXINFO:{auto* limits=reinterpret_cast<MINMAXINFO*>(l);limits->ptMinTrackSize={1000,680};return 0;}
        case WM_MOUSEMOVE:ui.pointer("move",0,x,y);return 0;
        case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:SetCapture(window);ui.pointer("down",message==WM_LBUTTONDOWN?0:message==WM_MBUTTONDOWN?1:2,x,y);return 0;
        case WM_LBUTTONUP:case WM_RBUTTONUP:case WM_MBUTTONUP:ui.pointer("up",message==WM_LBUTTONUP?0:message==WM_MBUTTONUP?1:2,x,y);ReleaseCapture();return 0;
        case WM_CANCELMODE:ui.pointer("cancel",0,0,0);ReleaseCapture();return 0;
        case WM_MOUSEWHEEL:{POINT p{x,y};ScreenToClient(window,&p);ui.wheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA,p.x,p.y);return 0;}
        case WM_KEYDOWN:
            if(w==VK_ESCAPE)ui.escape();else if(w==VK_F5)reset();else if(w==VK_F6){style.reduced_motion=!style.reduced_motion;feedback=style.reduced_motion?L"アニメーション：OFF":L"アニメーション：ON";}else if(w==VK_F12)screenshot();return 0;
        case WM_DESTROY:KillTimer(window,1);PostQuitMessage(0);return 0;
        default:return DefWindowProcW(window,message,w,l);
        }
    }
    static LRESULT CALLBACK proc(HWND window,UINT message,WPARAM w,LPARAM l){
        auto* self=reinterpret_cast<ConstructionPlayground*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(message==WM_NCCREATE){self=static_cast<ConstructionPlayground*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);self->window=window;SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
        return self?self->message(message,w,l):DefWindowProcW(window,message,w,l);
    }
};
int construction_playground(const std::filesystem::path& bin,bool smoke){
    ConstructionPlayground app;app.smoke=smoke;app.output=bin.parent_path()/L"ui-captures";std::filesystem::create_directories(app.output);
    app.log.open(app.output/L"playground-commands.jsonl",std::ios::app);
    require(app.ui.initialize(bin/L"rml_construction",[&](std::string command){
        const auto checked=validate_web_message(command);require(checked.accepted,"Invalid playground command: "+command);
        app.log<<checked.command->to_json()<<'\n';app.log.flush();app.feedback=L"操作："+ConstructionPlayground::wide(command);app.pending.push_back(std::move(command));app.dirty=true;
    },[&](std::string_view action){if(action!="open" && action!="closed" && action!="worldPointer" && action!="pointer" && action!="closeFeature" && action!="closeNews")app.feedback=L"外部画面への連携（このプレビューでは省略）："+ConstructionPlayground::wide(action);}),"Playground initialization failed");
    std::vector<RetainedConstructionQuote> quotes;
    for(const auto* id:{"road.local","road.narrow","road.collector","road.arterial","road.highway","rail.track.double","rail.track.single","rail.track.elevated","rail.track.subway","rail.station.local","rail.station.central","rail.depot","rail.service.local","rail.service.rapid","utility.line.power","utility.line.water","utility.line.sewage","build.power","build.solar","build.wind","build.windLarge","build.nuclear","build.water","build.sewage","build.radioMast","build.telecomTower","build.serverFarm","build.landfill","build.incinerator","build.fire","build.police","build.hospital","build.park","build.plaza","build.school"})quotes.push_back({id,"$1,000","$100 / 月","プレビュー用の価格・配置条件です",true,"500","12 × 16m"});
    app.ui.set_catalog(std::move(quotes));app.ui.set_snapshot(app.host.snapshot());
    const auto instance=GetModuleHandleW(nullptr);WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=ConstructionPlayground::proc;cls.lpszClassName=L"MetroplexConstructionPlayground";cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);require(RegisterClassW(&cls)!=0,"Window class registration failed");
    const auto window=CreateWindowExW(0,cls.lpszClassName,L"Metroplex — Construction UI Playground",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1360,850,nullptr,nullptr,instance,&app);require(window!=nullptr,"Playground window creation failed");
    if(!smoke)ShowWindow(window,SW_SHOW);
    SetTimer(window,1,33,nullptr);MSG message{};while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}
    std::cout<<"UI playground closed. Commands: "<<app.command_count<<'\n';return 0;
}
}
