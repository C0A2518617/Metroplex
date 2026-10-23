#include "engine/graphics/index_storage.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <vector>

int main() {
    using namespace metroplex::graphics;
    const std::array<std::uint32_t,6> small{0,65534,1,1,40000,0};
    assert(index_storage_stride(small)==2);
    assert(index_storage_stride(small,false)==4);
    for (const auto stride:{2U,4U}) {
        std::vector<std::byte> storage(small.size()*stride);
        write_index_storage(storage,small,stride);
        for (std::size_t i=0;i<small.size();++i) {
            std::uint32_t restored=0;
            std::memcpy(&restored,storage.data()+i*stride,stride);
            assert(restored==small[i]);
        }
    }
    for (const std::uint32_t boundary:{65535U,65536U,0xffffffffU}) {
        const std::array values{0U,boundary,1U};
        assert(index_storage_stride(values)==4);
        std::array<std::byte,6> truncated{};
        bool refused=false;
        try { write_index_storage(truncated,values,2); }
        catch (const std::invalid_argument&) { refused=true; }
        assert(refused);
        std::array<std::byte,12> full{};
        write_index_storage(full,values,4);
        assert(std::memcmp(full.data(),values.data(),full.size())==0);
    }
    bool refused=false;
    try { write_index_storage({},small,2); }
    catch (const std::invalid_argument&) { refused=true; }
    assert(refused);
    write_index_storage({}, {}, 2);
}
