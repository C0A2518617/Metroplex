#include "engine/app/snapshot_transport_cache.h"
#include <array>
#include <deque>
#include <stdexcept>
#include <utility>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::app {
namespace {
using Field = SnapshotTransportField;
// Most snapshot objects have only a handful of fields. Avoid constructing a
// hash table or heap strings for each one while retaining bounded lookup.
class UniqueNames {
public:
    bool insert(std::string_view name) {
        if (large_) return names_.insert(name).second;
        for (std::size_t i = 0; i < count_; ++i) if (small_[i] == name) return false;
        if (count_ < small_.size()) { small_[count_++] = name; return true; }
        names_.reserve(32U);
        for (std::size_t i = 0; i < count_; ++i) names_.insert(small_[i]);
        large_ = true;
        return names_.insert(name).second;
    }
private:
    std::array<std::string_view, 16> small_{};
    std::size_t count_ = 0;
    std::unordered_set<std::string_view> names_;
    bool large_ = false;
};
// Strict, bounded JSON syntax scan. Only offsets into the owned full snapshot
// are retained; values are neither parsed into a DOM nor reserialized.
class Scanner {
public:
    explicit Scanner(std::string_view input):text_(input) {}
    bool scan(std::vector<Field>& fields) {
        if(text_.size()>8U*1024U*1024U)return false;
        space();if(!take('{'))return false;space();
        if(take('}')) {space();return position_==text_.size();}
        std::unordered_set<std::string> names;
        do {
            space();Field field;field.begin=position_;
            if(!string(&field.name) || !names.insert(field.name).second || fields.size()>=4096U)return false;
            space();if(!take(':'))return false;space();field.value_begin=position_;
            if(!value(1))return false;field.end=position_;fields.push_back(std::move(field));space();
            if(take('}')) {space();return position_==text_.size();}
        } while(take(','));
        return false;
    }
private:
    std::string_view text_;std::size_t position_=0,nodes_=0;
    std::deque<std::string> decoded_keys_;
    void space(){while(position_<text_.size() && (text_[position_]==' ' || text_[position_]=='\t' || text_[position_]=='\r' || text_[position_]=='\n'))++position_;}
    bool take(char c){if(position_<text_.size() && text_[position_]==c){++position_;return true;}return false;}
    static int hex(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
    bool string_key(std::string_view& decoded_view) {
        if (!take('"')) return false;
        const std::size_t start = position_;
        while (position_ < text_.size()) {
            const auto c = static_cast<unsigned char>(text_[position_++]);
            if (c == '"') {
                decoded_view = text_.substr(start, position_ - 1U - start);
                return true;
            }
            if (c < 0x20U || c >= 0x80U) return false;
            if (c == '\\') {
                position_ = start;
                std::string& decoded = decoded_keys_.emplace_back();
                --position_; // rewind before '"' so string(&decoded) consumes '"'
                if (!string(&decoded)) return false;
                decoded_view = decoded;
                return true;
            }
        }
        return false;
    }
    bool string(std::string* decoded=nullptr) {
        if(!take('"'))return false;
        while(position_<text_.size()) {
            if (!decoded) {
                while (position_ < text_.size()) {
                    const auto c = static_cast<unsigned char>(text_[position_]);
                    if (c >= 0x20U && c < 0x80U && c != '"' && c != '\\') { ++position_; continue; }
                    break;
                }
                if (position_ == text_.size()) return false;
            }
            const auto c=static_cast<unsigned char>(text_[position_++]);
            if(c=='"')return true;
            if(c<0x20U)return false;
            if(c=='\\') {
                if(position_==text_.size())return false;
                char escaped=text_[position_++];unsigned code=0;
                switch(escaped) {
                case '"':case '\\':case '/':code=static_cast<unsigned char>(escaped);break;
                case 'b':code=8;break;case 'f':code=12;break;case 'n':code=10;break;case 'r':code=13;break;case 't':code=9;break;
                case 'u':
                    for(unsigned i=0;i<4;++i){if(position_==text_.size())return false;const int digit=hex(text_[position_++]);if(digit<0)return false;code=(code<<4U)|static_cast<unsigned>(digit);}
                    break;
                default:return false;
                }
                // Protocol field names are ASCII. Unknown Unicode names are a
                // valid full-send fallback, avoiding ambiguous Unicode decoding.
                if(decoded){if(code>127U)return false;decoded->push_back(static_cast<char>(code));}
            } else if(c<0x80U) {if(decoded)decoded->push_back(static_cast<char>(c));}
            else {
                if(decoded)return false;
                unsigned count=0,code=0,minimum=0;
                if(c>=0xc2U && c<=0xdfU){count=1;code=c&31U;minimum=0x80;}
                else if(c>=0xe0U && c<=0xefU){count=2;code=c&15U;minimum=0x800;}
                else if(c>=0xf0U && c<=0xf4U){count=3;code=c&7U;minimum=0x10000;}
                else return false;
                for(unsigned i=0;i<count;++i){if(position_==text_.size())return false;const auto next=static_cast<unsigned char>(text_[position_++]);if((next&0xc0U)!=0x80U)return false;code=(code<<6U)|(next&63U);}
                if(code<minimum || code>0x10ffffU || (code>=0xd800U && code<=0xdfffU))return false;
            }
        }
        return false;
    }
    bool literal(std::string_view token){if(text_.substr(position_,token.size())!=token)return false;position_+=token.size();return true;}
    bool number() {
        take('-');
        if(!take('0')) {if(position_==text_.size() || text_[position_]<'1' || text_[position_]>'9')return false;while(position_<text_.size() && text_[position_]>='0' && text_[position_]<='9')++position_;}
        if(take('.')){const auto start=position_;while(position_<text_.size() && text_[position_]>='0' && text_[position_]<='9')++position_;if(start==position_)return false;}
        if(take('e') || take('E')){if(!take('+'))take('-');const auto start=position_;while(position_<text_.size() && text_[position_]>='0' && text_[position_]<='9')++position_;if(start==position_)return false;}
        return true;
    }
    bool value(unsigned depth) {
        if(depth>64U || ++nodes_>200000U || position_==text_.size())return false;
        if(text_[position_]=='"')return string();
        if(take('{')) {
            space();if(take('}'))return true;
            UniqueNames names;
            do {space();std::string_view name;if(!string_key(name) || !names.insert(name))return false;space();if(!take(':'))return false;space();if(!value(depth+1))return false;space();if(take('}'))return true;}while(take(','));
            return false;
        }
        if(take('[')) {
            space();if(take(']'))return true;
            do {space();if(!value(depth+1))return false;space();if(take(']'))return true;}while(take(','));
            return false;
        }
        if(text_[position_]=='t')return literal("true");
        if(text_[position_]=='f')return literal("false");
        if(text_[position_]=='n')return literal("null");
        return number();
    }
};
bool always_send(std::string_view name) {
    return name=="type" || name=="protocolVersion" || name=="cityFeedSession" || name=="snapshotRevision" || name=="snapshotBaseRevision";
}
bool reserved(const std::vector<Field>& fields) {
    for(const auto& field:fields)if(field.name=="snapshotDelta" || field.name=="snapshotRetainedFields" || field.name=="snapshotRevision" || field.name=="snapshotBaseRevision")return true;
    return false;
}
bool has_metadata(const std::vector<Field>& fields) {
    unsigned count=0;
    for(const auto& field:fields)if(always_send(field.name))++count;
    return count==3U;
}
void append_name(std::string& output,std::string_view name) {
    constexpr char hex[]="0123456789abcdef";
    output+='"';
    for(const unsigned char c:name) {
        if(c=='"' || c=='\\'){output+='\\';output+=static_cast<char>(c);}
        else if(c<0x20U){output+="\\u00";output+=hex[c>>4U];output+=hex[c&15U];}
        else output+=static_cast<char>(c);
    }
    output+='"';
}
}
SnapshotTransportPacket SnapshotTransportCache::prepare(std::string full,
    SnapshotFieldRange history_range, SnapshotFieldRange feed_range,
    std::string_view history, std::string_view feed,
    std::uint64_t bridge_generation, std::uint64_t city_generation) const {
    if(history_range.begin>history_range.end || history_range.end>feed_range.begin ||
        feed_range.begin>feed_range.end || feed_range.end>full.size())
        throw std::invalid_argument("invalid snapshot field ranges");
    SnapshotTransportPacket packet;
    packet.bridge_generation=bridge_generation;packet.city_generation=city_generation;
    auto& current=packet.full_fields;
    packet.cacheable=Scanner(full).scan(current) && !reserved(current) && has_metadata(current);
    if(packet.cacheable)packet.full_json=std::move(full);
    else { current.clear(); packet.json=std::move(full); }
    const std::string_view owned_full=packet.full_json;
    constexpr std::uint64_t max_safe_revision=9007199254740991ULL;
    const bool same_generation=valid_ && bridge_generation_==bridge_generation && city_generation_==city_generation && revision_<max_safe_revision;
    packet.revision=same_generation?revision_+1U:1U;
    const auto send_full=[&]() {
        packet.history.emplace(history);packet.feed.emplace(feed);
        if(!packet.cacheable)return;
        packet.json="{\"snapshotRevision\":"+std::to_string(packet.revision);
        for(const auto& field:current){packet.json+=',';packet.json.append(owned_full.substr(field.begin,field.end-field.begin));}
        packet.json+='}';
    };
    if(!packet.cacheable || !same_generation) {
        send_full();return packet;
    }
    std::unordered_map<std::string_view,const Field*> previous_fields;
    previous_fields.reserve(full_fields_.size());
    for(const auto& field:full_fields_)previous_fields.emplace(field.name,&field);
    std::vector<bool> retain(current.size(),false);std::string retained_names;
    bool retained_history=false,retained_feed=false;
    for(std::size_t i=0;i<current.size();++i) {
        const auto& field=current[i];const auto old=previous_fields.find(field.name);
        if(always_send(field.name) || old==previous_fields.end())continue;
        const auto& prior=*old->second;
        if(owned_full.substr(field.value_begin,field.end-field.value_begin)!=
            std::string_view(full_json_).substr(prior.value_begin,prior.end-prior.value_begin))continue;
        retain[i]=true;
        if(!retained_names.empty())retained_names+=',';
        append_name(retained_names,field.name);
        if(field.name=="history")retained_history=true;
        if(field.name=="cityFeed")retained_feed=true;
    }
    if(!retained_history)packet.history.emplace(history);
    if(!retained_feed)packet.feed.emplace(feed);
    if(retained_names.empty()){send_full();return packet;}
    packet.is_delta=true;
    packet.json="{\"snapshotDelta\":true,\"snapshotRevision\":"+std::to_string(packet.revision)+",\"snapshotBaseRevision\":"+std::to_string(revision_)+",\"snapshotRetainedFields\":["+retained_names+"]";
    for(std::size_t i=0;i<current.size();++i)if(!retain[i]) {
        packet.json+=',';packet.json.append(owned_full.substr(current[i].begin,current[i].end-current[i].begin));
    }
    packet.json+='}';return packet;
}
void SnapshotTransportCache::commit(SnapshotTransportPacket&& packet) {
    bridge_generation_=packet.bridge_generation;city_generation_=packet.city_generation;
    valid_=packet.cacheable;
    revision_=packet.revision;
    full_json_=std::move(packet.full_json);
    full_fields_=std::move(packet.full_fields);
}
}
