#include "engine/assets/bc7_image.h"
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("metroplex-bc7-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".dds");
    ~Fixture() { std::error_code ec; std::filesystem::remove(path,ec); }
};
}
int main() {
    try {
        Fixture fixture;
        std::array<std::uint32_t,37> header{};
        header[0]=0x20534444U; header[1]=124U; header[3]=4U; header[4]=4U;
        header[7]=3U; header[19]=32U; header[21]=0x30315844U;
        header[32]=99U; header[33]=3U; header[35]=1U;
        const auto write=[&](std::size_t payload) {
            std::ofstream stream(fixture.path,std::ios::binary|std::ios::trunc);
            stream.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
            const std::vector<char> bytes(payload);
            stream.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        };
        std::vector<std::vector<std::byte>> output{{std::byte{42}}};
        std::string error;
        const auto rejected=[&] {
            output={{std::byte{42}}};
            require(!metroplex::assets::load_bc7_image(fixture.path,4,4,3,output,&error),"reject malformed DDS");
            require(!error.empty(),"fallback reason available");
            require(output.size()==1U && output[0][0]==std::byte{42},"failed load preserves destination");
        };
        rejected(); // missing file
        write(48); require(metroplex::assets::load_bc7_image(fixture.path,4,4,3,output,&error),"valid complete BC7 image");
        require(output.size()==3U && output[2].size()==16U && error.empty(),"full mip chain and cleared reason");
        write(47); rejected(); write(49); rejected();
        for (const auto index : {0U,1U,3U,4U,7U,19U,21U,32U,33U,34U,35U}) {
            const auto saved=header[index]; header[index]=saved+1U;
            write(48); rejected(); header[index]=saved;
        }
        write(48);
        require(!metroplex::assets::load_bc7_image(fixture.path,4,4,2,output,&error),"short expected chain rejected");
        require(!metroplex::assets::load_bc7_image(fixture.path,8192,8192,14,output,&error),"allocation cap");
        std::cout<<"BC7 loader contracts passed\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
