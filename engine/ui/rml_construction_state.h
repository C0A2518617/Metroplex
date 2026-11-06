#pragma once
#include <charconv>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace metroplex::ui {
// A bounded reader for the application's own serialized gameplay snapshot.
// Root fields are sliced first: history, graphs and other HUD data are never
// materialized by the retained construction UI.
struct ConstructionValue {
    std::string text;
    double number=0;
    bool boolean=false;
    std::map<std::string,ConstructionValue,std::less<>> fields;
    std::vector<ConstructionValue> list;
    const ConstructionValue& operator[](std::string_view key) const {
        const auto it=fields.find(key);static const ConstructionValue empty;
        return it==fields.end()?empty:it->second;
    }
    double n(std::string_view key,double fallback=0) const {const auto it=fields.find(key);return it==fields.end()?fallback:it->second.number;}
    bool b(std::string_view key,bool fallback=false) const {const auto it=fields.find(key);return it==fields.end()?fallback:it->second.boolean;}
    std::string s(std::string_view key,std::string fallback={}) const {const auto it=fields.find(key);return it==fields.end()?std::move(fallback):it->second.text;}
};
class ConstructionJson {
    std::string_view input;
    std::size_t pos=0;
    bool valid=true;
    void ws(){while(pos<input.size() && input[pos]<=' ')++pos;}
    char take(){if(pos==input.size()){valid=false;return 0;}return input[pos++];}
    static void utf8(std::string& out,unsigned cp) {
        if(cp<128)out+=static_cast<char>(cp);
        else if(cp<2048){out+=static_cast<char>(192|(cp>>6));out+=static_cast<char>(128|(cp&63));}
        else if(cp<65536){out+=static_cast<char>(224|(cp>>12));out+=static_cast<char>(128|((cp>>6)&63));out+=static_cast<char>(128|(cp&63));}
        else{out+=static_cast<char>(240|(cp>>18));out+=static_cast<char>(128|((cp>>12)&63));out+=static_cast<char>(128|((cp>>6)&63));out+=static_cast<char>(128|(cp&63));}
    }
    unsigned hex(){unsigned cp=0;for(int i=0;i<4;++i){const char c=take();cp=cp*16+(c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:0);}return cp;}
    std::string string() {
        std::string out;if(take()!='"'){valid=false;return out;}
        while(valid && pos<input.size()) {
            char c=take();if(c=='"')return out;
            if(c!='\\'){out+=c;continue;}
            c=take();switch(c){case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;
            case 'b':out+='\b';break;case 'f':out+='\f';break;case 'u':{unsigned cp=hex();if(cp>=0xd800 && cp<=0xdbff && pos+6<=input.size() && input.substr(pos,2)=="\\u"){pos+=2;cp=0x10000+((cp-0xd800)<<10)+(hex()-0xdc00);}utf8(out,cp);break;}
            default:out+=c;break;}
        }
        valid=false;return out;
    }
    void skip(unsigned depth=0) {
        ws();if(depth>64 || pos==input.size()){valid=false;return;}
        if(input[pos]=='"'){
            ++pos;while(pos<input.size()){const char c=take();if(c=='"')return;if(c=='\\' && pos<input.size())++pos;}
            valid=false;return;
        }
        if(input[pos]=='{' || input[pos]=='[') {
            const char close=take()=='{'?'}':']';
            while(valid && pos<input.size()){ws();if(pos==input.size())break;if(input[pos]==close){++pos;return;}if(input[pos]==',' || input[pos]==':'){++pos;continue;}skip(depth+1);}
            valid=false;return;
        }
        while(pos<input.size() && input[pos]!=',' && input[pos]!='}' && input[pos]!=']' && input[pos]>' ')++pos;
    }
    ConstructionValue value(unsigned depth=0) {
        ConstructionValue out;ws();if(depth>32 || pos==input.size()){valid=false;return out;}
        if(input[pos]=='"'){out.text=string();return out;}
        if(input[pos]=='{' || input[pos]=='[') {
            const bool object=take()=='{';ws();const char close=object?'}':']';
            if(pos<input.size() && input[pos]==close){++pos;return out;}
            while(valid && pos<input.size()) {
                std::string key;if(object){ws();key=string();ws();if(take()!=':'){valid=false;break;}}
                auto child=value(depth+1);if(object)out.fields.emplace(std::move(key),std::move(child));else out.list.push_back(std::move(child));
                ws();const char c=take();if(c==close)return out;if(c!=','){valid=false;break;}
            }
            valid=false;return out;
        }
        const auto begin=pos;skip();const auto token=input.substr(begin,pos-begin);
        if(token=="true")out.boolean=true;
        else if(token!="false" && token!="null") {const auto result=std::from_chars(token.data(),token.data()+token.size(),out.number);if(result.ec!=std::errc{})valid=false;}
        return out;
    }
public:
    explicit ConstructionJson(std::string_view source):input(source){}
    // Kept fields replace their prior snapshot; optional catalogs are retained
    // when the host omits them from incremental snapshots.
    bool update(ConstructionValue& state) {
        ws();if(take()!='{')return false;
        ConstructionValue next;
        while(valid && pos<input.size()) {
            ws();if(input[pos]=='}'){++pos;break;}
            const auto key=string();ws();if(take()!=':')return false;
            const bool keep=key=="construction" || key=="zoning" || key=="terrain" || key=="rail" || key=="unlocks" || key=="upgrade" ||
                key=="directConstruction" || key=="roadBuilder" || key=="regionalNetwork" || key=="regionalTransport" || key=="development" || key=="waste" ||
                key=="roadElevation" || key=="roadHeightMode" || key=="activeTool" || key.starts_with("prop");
            if(keep)next.fields.emplace(key,value());else skip();
            ws();const char c=take();if(c=='}')break;if(c!=',')return false;
        }
        if(!valid)return false;
        for(auto& [key,child]:next.fields)state.fields.insert_or_assign(key,std::move(child));
        return true;
    }
};
}
