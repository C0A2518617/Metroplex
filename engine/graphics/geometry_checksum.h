#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>

namespace metroplex::graphics {
// CRC-64/ECMA-182, init=0, xorout=0, non-reflected. This integrity checksum
// belongs only to the transient CPU geometry cache, never to city save data.
inline std::uint64_t geometry_checksum(std::span<const std::byte> bytes) {
    static const auto tables=[] {
        std::array<std::array<std::uint64_t,256>,8> result{};
        for(std::size_t b=0;b<256;++b) {
            auto value=static_cast<std::uint64_t>(b)<<56U;
            for(unsigned bit=0;bit<8;++bit)value=(value<<1U)^((value>>63U)?0x42F0E1EBA9EA3693ULL:0ULL);
            result[0][b]=value;
        }
        for(std::size_t k=1;k<8;++k)for(std::size_t b=0;b<256;++b) {
            const auto value=result[k-1][b];result[k][b]=(value<<8U)^result[0][value>>56U];
        }
        return result;
    }();
    std::uint64_t value=0;
    while(bytes.size()>=8) {
        std::uint64_t word;std::memcpy(&word,bytes.data(),8);
        if constexpr(std::endian::native==std::endian::little) {
#if defined(_MSC_VER)
            word=_byteswap_uint64(word);
#else
            word=__builtin_bswap64(word);
#endif
        }
        value^=word;
        value=tables[7][value>>56U]^tables[6][(value>>48U)&255U]^
            tables[5][(value>>40U)&255U]^tables[4][(value>>32U)&255U]^
            tables[3][(value>>24U)&255U]^tables[2][(value>>16U)&255U]^
            tables[1][(value>>8U)&255U]^tables[0][value&255U];
        bytes=bytes.subspan(8);
    }
    for(auto byte:bytes)value=(value<<8U)^tables[0][(value>>56U)^std::to_integer<unsigned char>(byte)];
    return value;
}
}
