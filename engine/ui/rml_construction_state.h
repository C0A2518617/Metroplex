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
    void skip(unsigned=0) {
        ws();if(pos>=input.size()){valid=false;return;}
        const char first=input[pos];
        if(first=='"'){
            ++pos;
            while(pos<input.size()){
                const auto hit=input.find_first_of("\"\\",pos);
                if(hit==std::string_view::npos){pos=input.size();valid=false;return;}
                pos=hit+1;
                if(input[hit]=='"')return;
                if(pos<input.size())++pos;
                else{valid=false;return;}
            }
            valid=false;return;
        }
        if(first=='{' || first=='[') {
            unsigned depth=1;
            ++pos;
            while(pos<input.size() && depth>0) {
                const auto hit=input.find_first_of("\"{}[]",pos);
                if(hit==std::string_view::npos){pos=input.size();valid=false;return;}
                const char c=input[hit];
                pos=hit+1;
                if(c=='"') {
                    while(pos<input.size()){
                        const auto shit=input.find_first_of("\"\\",pos);
                        if(shit==std::string_view::npos){pos=input.size();valid=false;return;}
                        pos=shit+1;
                        if(input[shit]=='"')break;
                        if(pos<input.size())++pos;
                        else{valid=false;return;}
                    }
                } else if(c=='{' || c=='[') {
                    if(++depth>256){valid=false;return;}
                } else {
                    --depth;
                }
            }
            if(depth!=0)valid=false;
            return;
        }
        while(pos<input.size() && input[pos]!=',' && input[pos]!='}' && input[pos]!=']' && static_cast<unsigned char>(input[pos])>' ')++pos;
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
    bool update(ConstructionValue& state,
                std::vector<std::pair<std::string, std::string>>* raw_slices=nullptr,
                bool* any_changed=nullptr) {
        if(any_changed)*any_changed=false;
        ws();if(take()!='{')return false;
        ConstructionValue next;
        while(valid && pos<input.size()) {
            ws();if(input[pos]=='}'){++pos;break;}
            const auto key=string();ws();if(take()!=':')return false;
            const bool keep=key=="language" || key=="construction" || key=="zoning" || key=="terrain" || key=="rail" || key=="unlocks" || key=="upgrade" ||
                key=="directConstruction" || key=="regionalNetwork" || key=="regionalTransport" || key=="development" ||
                key=="roadElevation" || key=="roadHeightMode" || key.starts_with("prop");
            if(keep && raw_slices) {
                ws();const std::size_t slice_begin=pos;skip();if(!valid)return false;const std::size_t slice_end=pos;
                const std::string_view slice=input.substr(slice_begin,slice_end-slice_begin);
                auto it=raw_slices->end();
                for(auto cur=raw_slices->begin();cur!=raw_slices->end();++cur)if(cur->first==key){it=cur;break;}
                if(it==raw_slices->end() || it->second!=slice) {
                    pos=slice_begin;
                    auto parsed=value();if(!valid)return false;pos=slice_end;
                    if(it==raw_slices->end())raw_slices->emplace_back(std::string(key),std::string(slice));
                    else it->second.assign(slice.data(),slice.size());
                    next.fields.emplace(std::string(key),std::move(parsed));
                    if(any_changed)*any_changed=true;
                }
            } else if(keep) {
                next.fields.emplace(key,value());
                if(any_changed)*any_changed=true;
            } else skip();
            ws();const char c=take();if(c=='}')break;if(c!=',')return false;
        }
        if(!valid)return false;
        for(auto& [key,child]:next.fields)state.fields.insert_or_assign(key,std::move(child));
        return true;
    }
};
}
