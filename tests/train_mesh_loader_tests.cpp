#include "engine/assets/train_mesh_loader.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace metroplex::assets;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void u32(std::vector<std::uint8_t>& b,std::uint32_t n){for(unsigned i=0;i<4;++i)b.push_back(static_cast<std::uint8_t>(n>>(8U*i)));}
void u16(std::vector<std::uint8_t>& b,std::uint16_t n){b.push_back(static_cast<std::uint8_t>(n));b.push_back(static_cast<std::uint8_t>(n>>8));}
void fp(std::vector<std::uint8_t>& b,float n){u32(b,std::bit_cast<std::uint32_t>(n));}
void string(std::vector<std::uint8_t>& b,const char* n){const auto size=std::strlen(n);u16(b,static_cast<std::uint16_t>(size));b.insert(b.end(),n,n+size);}
}
int main(int argc,char** argv){try {
 if(argc==3){TrainMeshAsset real;std::string error;require(load_train_mesh(argv[1],real,&error),error.c_str());
 const auto cars=std::stoul(argv[2]);
 require(real.nodes.size()==cars*2-1 && !real.images.empty() && !real.materials.empty(),"real converted GLB contents");
 for(const auto& node:real.nodes) require(!node.primitives.empty(),"formation node has geometry");
 return 0;}
 std::vector<std::uint8_t> b;u32(b,0x314e544dU);u32(b,1);u32(b,0);u32(b,1);
 string(b,"body");for(float n:{1.F,1.F,1.F,1.F,0.F,.5F})fp(b,n);u32(b,0xffffffffU);
 string(b,"Car 01");for(float n:{0.F,0.F,0.F,0.F,0.F,0.F,1.F,1.F,1.F,1.F})fp(b,n);u32(b,1);
 u32(b,0);u32(b,3);u32(b,3);
 for(int i=0;i<3;++i)for(float n:{float(i),0.F,0.F,0.F,1.F,0.F,0.F,0.F})fp(b,n);
 u32(b,0);u32(b,1);u32(b,2);
 const auto path=std::filesystem::temp_directory_path()/("train-mesh-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));}
 TrainMeshAsset asset;std::string error;require(load_train_mesh(path,asset,&error),error.c_str());
 require(asset.nodes.size()==1 && asset.nodes[0].primitives[0].vertices.size()==3 && asset.nodes[0].primitives[0].indices[2]==2,"decoded triangle");
 b.pop_back();{std::ofstream f(path,std::ios::binary|std::ios::trunc);f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));}
 require(!load_train_mesh(path,asset,&error) && asset.nodes.size()==1,"truncated input rejected without replacing prior asset");
 std::error_code ec;std::filesystem::remove(path,ec);require(!ec,"cleanup");
 std::cout<<"Train mesh loader tests passed\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
