#pragma once

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

// Source-routing checks only, not an HLSL evaluator or GPU appearance proof.
// Ignore comments and formatting so prose/EOL changes cannot satisfy or break
// a material contract. Keep numerical expectations explicit in each test.
namespace metroplex::test_shader_contract {
inline std::string tokens(std::string_view source) {
    std::string result;
    for (std::size_t i=0; i<source.size();) {
        if (source.substr(i,2)=="//") {
            const auto end=source.find('\n',i+2);
            i=end==std::string_view::npos ? source.size() : end+1;
        } else if (source.substr(i,2)=="/*") {
            const auto end=source.find("*/",i+2);
            i=end==std::string_view::npos ? source.size() : end+2;
        } else {
            if (!std::isspace(static_cast<unsigned char>(source[i]))) result+=source[i];
            ++i;
        }
    }
    return result;
}

inline std::optional<float> scalar_after(std::string_view source,std::string_view prefix) {
    const auto compact=tokens(source), marker=tokens(prefix);
    const auto begin=compact.find(marker);
    if (begin==std::string::npos || compact.find(marker,begin+marker.size())!=std::string::npos)
        return std::nullopt;
    const char* number=compact.c_str()+begin+marker.size();
    char* end=nullptr;
    const float value=std::strtof(number,&end);
    if (end==number || !std::isfinite(value)) return std::nullopt;
    return value;
}

// Count only the scalar float/uint layouts used by this root-constant block.
// A new vector/array/struct declaration requires explicit packing review.
inline std::optional<unsigned> scalar_cbuffer_words(std::string_view source,std::string_view name) {
    const auto compact=tokens(source);
    const auto named=compact.find("cbuffer"+std::string(name)+":");
    if (named==std::string::npos) return std::nullopt;
    const auto begin=compact.find('{',named), end=compact.find('}',begin);
    if (begin==std::string::npos || end==std::string::npos) return std::nullopt;
    unsigned count=0;
    for(auto at=begin+1;at<end;) {
        const auto stop=compact.find(';',at);
        if(stop==std::string::npos || stop>=end) return std::nullopt;
        auto field=compact.substr(at,stop-at);
        if(field.starts_with("uint")) field.erase(0,4);
        else if(field.starts_with("float")) field.erase(0,5);
        else return std::nullopt;
        if(field.empty() || !(std::isalpha(static_cast<unsigned char>(field[0])) || field[0]=='_'))
            return std::nullopt;
        for(const auto c:field)
            if(!(std::isalnum(static_cast<unsigned char>(c)) || c=='_')) return std::nullopt;
        ++count;at=stop+1;
    }
    return count;
}
}
