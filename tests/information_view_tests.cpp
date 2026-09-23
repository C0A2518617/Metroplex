#include "engine/graphics/information_view.h"
#include <iostream>
#include <set>
#include <stdexcept>
using namespace metroplex::graphics;
namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
std::set<std::uint32_t> candidates(const InformationColorGrid& grid,double x,double z) {
    const auto cx=static_cast<std::int32_t>(std::floor(x/64.));
    const auto cz=static_cast<std::int32_t>(std::floor(z/64.));
    const auto mask=grid.words[0];
    auto slot=information_cell_hash(static_cast<std::uint32_t>(cx),static_cast<std::uint32_t>(cz))&mask;
    for(std::uint32_t probe=0;probe<=mask;++probe) {
        const auto start=8U+slot*8U;
        if(!grid.words[start+3])return {};
        if(grid.words[start]==static_cast<std::uint32_t>(cx)&&grid.words[start+1]==static_cast<std::uint32_t>(cz)) {
            std::set<std::uint32_t> result;
            for(std::uint32_t i=0;i<grid.words[start+3];++i)
                result.insert(grid.words[grid.words[2]/4U+grid.words[start+2]+i]);
            return result;
        }
        slot=(slot+1)&mask;
    }
    throw std::runtime_error("unterminated information grid probe");
}
}
int main() {
    try {
        std::vector<InformationColorRegion> regions;
        for(int i=0;i<2000;++i) regions.push_back({double(i%50-25)*128.0,
            double(i/50-20)*128.0,24.,18.,double(i%7)*.27,{.2F,.4F,.6F,.7F}});
        regions.push_back({1000000.,-1000000.,32.,28.,.7,{1.F,0.F,0.F,.8F}});
        const auto grid=build_information_color_grid(regions);
        require(grid.region_count==regions.size(),"information regions dropped");
        require(grid.cell_count<regions.size()*5U,"sparse geography expanded into dense world grid");
        require(grid.words.size()*4U<regions.size()*600U,"palette/index grew disproportionately");
        for(std::uint32_t i=0;i<regions.size();++i) {
            const auto& region=regions[i];
            const double c=std::cos(region.rotation),s=std::sin(region.rotation);
            for(double x:{-.5,0.,.5})for(double z:{-.5,0.,.5}) {
                const auto worldx=region.center_x+x*region.width*c-z*region.depth*s;
                const auto worldz=region.center_z+x*region.width*s+z*region.depth*c;
                require(candidates(grid,worldx,worldz).contains(i),"rotated parcel edge lacks palette membership");
            }
        }
        require(candidates(grid,500000.,500000.).empty(),"empty distant world cell has false membership");
        auto changed=regions;changed[73].color={.9F,.1F,.3F,.6F};
        const auto updated=build_information_color_grid(changed);
        require(updated.words!=grid.words,"information value update retained old colour");
        require(updated.region_count==grid.region_count&&updated.reference_count==grid.reference_count,
            "colour-only update changed spatial membership");
        require(build_information_color_grid({}).region_count==0,"empty palette has active regions");
        std::cout<<"Information palette world coverage, sparse indexing and update tests passed\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
