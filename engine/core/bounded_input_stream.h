#pragma once

#include <algorithm>
#include <cstdint>
#include <istream>
#include <streambuf>

namespace metroplex::core {

// A component decoder cannot consume the next component, even when a forged
// string/count asks for more bytes than its enclosing envelope permits.
class BoundedInputBuffer final : public std::streambuf {
public:
    BoundedInputBuffer(std::streambuf& source, std::uint64_t bytes) noexcept
        : source_(source), remaining_(bytes) {}
protected:
    int_type underflow() override {
        return remaining_ ? source_.sgetc() : traits_type::eof();
    }
    int_type uflow() override {
        if (!remaining_) return traits_type::eof();
        const auto value = source_.sbumpc();
        if (!traits_type::eq_int_type(value, traits_type::eof())) --remaining_;
        return value;
    }
    std::streamsize xsgetn(char* destination, std::streamsize count) override {
        if (count <= 0) return 0;
        const auto bounded = static_cast<std::streamsize>(std::min<std::uint64_t>(
            remaining_, static_cast<std::uint64_t>(count)));
        const auto read = source_.sgetn(destination, bounded);
        remaining_ -= static_cast<std::uint64_t>(read);
        return read;
    }
private:
    std::streambuf& source_;
    std::uint64_t remaining_;
};

} // namespace metroplex::core
