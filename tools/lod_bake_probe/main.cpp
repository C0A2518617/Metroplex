// Experimental six-direction projection baker. No save/catalogue mutation.
// The renderer runs in a separate, explicitly staged installation directory.
#include "engine/assets/photo_detached_houses.h"
#include "engine/assets/material_runtime.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/residential_props.h"
#include "engine/graphics/staged_building_geometry.h"
#include "engine/graphics/occluded_mesh_faces.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/platform/windows/win32_window.h"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <psapi.h>
#ifdef near
#undef near
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <sstream>
#include <cstring>
#include <vector>

using namespace metroplex;
using Mesh=graphics::RoadRenderMesh;
using V=std::array<double,3>;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void hr(HRESULT value){require(SUCCEEDED(value),"WIC operation failed");}
V sub(V a,V b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
double dot(V a,V b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
V point(const graphics::RoadRenderVertex& v){return {v.position[0],v.position[1],v.position[2]};}
V unit(V v){const auto d=std::sqrt(dot(v,v));for(auto& x:v)x/=std::max(d,1e-12);return v;}
double linear(double x){return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);}
unsigned char encoded(double x){x=std::clamp(x,0.,1.);return static_cast<unsigned char>(std::lround(255*(x<=.0031308?12.92*x:1.055*std::pow(x,1/2.4)-.055)));}
struct Image{UINT w=0,h=0;std::vector<unsigned char> p;};
ComPtr<IWICImagingFactory> factory;
Image read_image(const fs::path& p){
    ComPtr<IWICBitmapDecoder> d;hr(factory->CreateDecoderFromFilename(p.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&d));
    ComPtr<IWICBitmapFrameDecode> f;hr(d->GetFrame(0,&f));Image out;hr(f->GetSize(&out.w,&out.h));
    require(out.w>0 && out.h>0 && out.w<=16384 && out.h<=16384,"invalid image dimensions");
    ComPtr<IWICFormatConverter> c;hr(factory->CreateFormatConverter(&c));hr(c->Initialize(f.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
    out.p.resize(size_t(out.w)*out.h*4);hr(c->CopyPixels(nullptr,out.w*4,static_cast<UINT>(out.p.size()),out.p.data()));return out;
}
void write_image(const fs::path& p,const Image& im){
    ComPtr<IWICStream> s;hr(factory->CreateStream(&s));hr(s->InitializeFromFilename(p.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> e;hr(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&e));hr(e->Initialize(s.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> f;ComPtr<IPropertyBag2> b;hr(e->CreateNewFrame(&f,&b));hr(f->Initialize(b.Get()));hr(f->SetSize(im.w,im.h));
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;hr(f->SetPixelFormat(&format));require(format==GUID_WICPixelFormat32bppBGRA,"unexpected PNG format");
    auto bgra=im.p;for(size_t i=0;i<bgra.size();i+=4)std::swap(bgra[i],bgra[i+2]);
    hr(f->WritePixels(im.h,im.w*4,static_cast<UINT>(bgra.size()),bgra.data()));hr(f->Commit());hr(e->Commit());
}
void write_mesh(const fs::path& path,const Mesh& m){
    std::ofstream f(path,std::ios::binary);const uint32_t h[]{0x31444f4cU,static_cast<uint32_t>(m.vertices.size()),static_cast<uint32_t>(m.indices.size()),sizeof(graphics::RoadRenderVertex)};
    f.write(reinterpret_cast<const char*>(h),sizeof(h));f.write(reinterpret_cast<const char*>(m.vertices.data()),m.vertices.size()*sizeof(m.vertices[0]));
    f.write(reinterpret_cast<const char*>(m.indices.data()),m.indices.size()*4);require(bool(f),"mesh write failed");
}
Mesh read_mesh(const fs::path& path){
    std::ifstream f(path,std::ios::binary);uint32_t h[4]{};f.read(reinterpret_cast<char*>(h),sizeof(h));
    require(h[0]==0x31444f4cU&&h[3]==sizeof(graphics::RoadRenderVertex)&&h[1]<10000000&&h[2]<30000000,"invalid probe mesh");
    Mesh m;m.vertices.resize(h[1]);m.indices.resize(h[2]);m.structural_values.resize(h[1],254);
    f.read(reinterpret_cast<char*>(m.vertices.data()),m.vertices.size()*sizeof(m.vertices[0]));f.read(reinterpret_cast<char*>(m.indices.data()),m.indices.size()*4);
    require(bool(f),"truncated probe mesh");for(auto i:m.indices)require(i<m.vertices.size(),"invalid probe index");return m;
}
struct Bounds{V lo{1e30,1e30,1e30},hi{-1e30,-1e30,-1e30};};
Bounds bounds(const Mesh& m){Bounds b;for(const auto& v:m.vertices)for(int a=0;a<3;++a){b.lo[a]=std::min(b.lo[a],double(v.position[a]));b.hi[a]=std::max(b.hi[a],double(v.position[a]));}return b;}
// Projection faces: +/-X, +/-Y, +/-Z. The normal map is object/world aligned;
// this first probe intentionally uses translation-only instances.
constexpr int axes[6][3]{{2,1,0},{2,1,0},{0,2,1},{0,2,1},{0,1,2},{0,1,2}};
constexpr int signs[6]{1,-1,1,-1,1,-1};
constexpr int size=512,cellw=170,cellh=256,pad=8;
std::array<double,2> uv_pixel(V p,const Bounds& b,int face){
    const int u=axes[face][0],v=axes[face][1];
    return {face%3*cellw+pad+(p[u]-b.lo[u])/std::max(1e-6,b.hi[u]-b.lo[u])*(cellw-2*pad-1),
        face/3*cellh+pad+(b.hi[v]-p[v])/std::max(1e-6,b.hi[v]-b.lo[v])*(cellh-2*pad-1)};
}
double edge(std::array<double,2> a,std::array<double,2> b,double x,double y){return (b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]);}
using Textures=std::map<unsigned,std::vector<Image>>;
std::vector<Image> mips(Image source){std::vector<Image> levels;levels.push_back(std::move(source));
    while(levels.back().w>1||levels.back().h>1){const auto& prev=levels.back();Image next;next.w=std::max(1U,prev.w/2);next.h=std::max(1U,prev.h/2);next.p.resize(size_t(next.w)*next.h*4);
        for(UINT y=0;y<next.h;++y)for(UINT x=0;x<next.w;++x)for(int c=0;c<4;++c){double value=0;for(UINT dy=0;dy<2;++dy)for(UINT dx=0;dx<2;++dx){const auto byte=prev.p[(size_t(std::min(prev.h-1,y*2+dy))*prev.w+std::min(prev.w-1,x*2+dx))*4+c]/255.;value+=c==3?byte:linear(byte);}
            next.p[(size_t(y)*next.w+x)*4+c]=c==3?static_cast<unsigned char>(std::lround(value*.25*255)):encoded(value*.25);}
        levels.push_back(std::move(next));}return levels;
}
std::array<double,4> texel(const Textures& textures,unsigned id,double u,double v,double footprint){
    const auto found=textures.find(id);if(found==textures.end())return {1,1,1,1};const auto& levels=found->second;
    const int level=std::clamp(int(std::floor(std::log2(std::max(1.,footprint*std::max(levels[0].w,levels[0].h))))),0,int(levels.size()-1));const auto& im=levels[level];
    const double fx=(u-std::floor(u))*im.w-.5,fy=(v-std::floor(v))*im.h-.5;const auto ix=int(std::floor(fx)),iy=int(std::floor(fy));std::array<double,4> result{};
    for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){const auto x=(ix+dx+int(im.w))%int(im.w),y=(iy+dy+int(im.h))%int(im.h);const double weight=(dx?fx-ix:1-(fx-ix))*(dy?fy-iy:1-(fy-iy));
        for(int c=0;c<4;++c){const double value=im.p[(size_t(y)*im.w+x)*4+c]/255.;result[c]+=weight*(c==3?value:linear(value));}}
    return result;
}
Mesh bake(const Mesh& source,Mesh low,const Textures& textures,unsigned slot,const fs::path& dir,const std::string& name){
    const auto b=bounds(source);std::array<Image,3> maps;for(auto& im:maps){im.w=size;im.h=size;im.p.resize(size*size*4);}
    std::vector<double> depth(size*size,-1e30);
    for(int face=0;face<6;++face)for(size_t t=0;t<source.indices.size();t+=3){
        const auto& a=source.vertices[source.indices[t]];const auto& c=source.vertices[source.indices[t+1]];const auto& d=source.vertices[source.indices[t+2]];
        const V points[]{point(a),point(c),point(d)};const graphics::RoadRenderVertex* verts[]{&a,&c,&d};
        auto n=unit(cross(sub(points[1],points[0]),sub(points[2],points[0])));
        // Source conventions contain both windings. Select the outward normal
        // facing this projection, matching a two-sided surface observation.
        if(n[axes[face][2]]*signs[face]<0)for(auto& x:n)x=-x;
        const auto p=uv_pixel(points[0],b,face),q=uv_pixel(points[1],b,face),r=uv_pixel(points[2],b,face);const double area=edge(p,q,r[0],r[1]);
        if(std::abs(area)<1e-8)continue;
        double footprint=0;for(int component=0;component<2;++component){const double u=c.road_coordinates[component]-a.road_coordinates[component],v=d.road_coordinates[component]-a.road_coordinates[component];
            footprint=std::max(footprint,std::hypot((u*(r[1]-p[1])-v*(q[1]-p[1]))/area,((q[0]-p[0])*v-(r[0]-p[0])*u)/area));}
        const int x0=std::max(face%3*cellw+pad,int(std::floor(std::min({p[0],q[0],r[0]}))));
        const int x1=std::min(face%3*cellw+cellw-pad-1,int(std::ceil(std::max({p[0],q[0],r[0]}))));
        const int y0=std::max(face/3*cellh+pad,int(std::floor(std::min({p[1],q[1],r[1]}))));
        const int y1=std::min(face/3*cellh+cellh-pad-1,int(std::ceil(std::max({p[1],q[1],r[1]}))));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            const double w[]{edge(q,r,x+.5,y+.5)/area,edge(r,p,x+.5,y+.5)/area,edge(p,q,x+.5,y+.5)/area};
            if(std::min({w[0],w[1],w[2]})<0)continue;
            double z=0,u=0,v=0;std::array<double,4> color{};
            for(int j=0;j<3;++j){z+=w[j]*points[j][axes[face][2]]*signs[face];u+=w[j]*verts[j]->road_coordinates[0];v+=w[j]*verts[j]->road_coordinates[1];for(int k=0;k<4;++k)color[k]+=w[j]*verts[j]->color[k];}
            const auto index=y*size+x;if(z<depth[index])continue;const auto tex=texel(textures,graphics::authored_texture_index(a),u,v,footprint);
            const double alpha=color[3]*tex[3];if(alpha<.35)continue;
            depth[index]=z;const auto offset=index*4;const double emission=((a.road_flags>>16U)&255U)/255.;
            for(int k=0;k<3;++k){maps[0].p[offset+k]=encoded(color[k]*tex[k]);maps[1].p[offset+k]=encoded(n[k]*.5+.5);maps[2].p[offset+k]=encoded(color[k]*tex[k]*emission);}
            for(auto& im:maps)im.p[offset+3]=255;
        }
    }
    // Extrude RGB into transparent texels, leaving coverage unchanged. Limit
    // propagation to its own projection cell so mips never borrow another view.
    for(int iteration=0;iteration<pad;++iteration){auto previous=maps;
        for(int f=0;f<6;++f)for(int y=f/3*cellh;y<(f/3+1)*cellh;++y)for(int x=f%3*cellw;x<(f%3+1)*cellw;++x){
            const auto i=(y*size+x)*4;if(previous[1].p[i+3])continue;
            for(const auto delta:std::array<std::array<int,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}){
                const int nx=x+delta[0],ny=y+delta[1];if(nx<f%3*cellw||nx>=(f%3+1)*cellw||ny<f/3*cellh||ny>=(f/3+1)*cellh)continue;
                const auto j=(ny*size+nx)*4;if(!previous[1].p[j+3])continue;
                for(int m=0;m<3;++m)for(int k=0;k<3;++k)maps[m].p[i+k]=previous[m].p[j+k];maps[1].p[i+3]=255;break;
            }
        }
    }
    for(int m=0;m<3;++m)write_image(dir/(name+std::array<std::string,3>{"-albedo.png","-normal.png","-emission.png"}[m]),maps[m]);
    Mesh result;
    for(size_t t=0;t<low.indices.size();t+=3){
        const V a=point(low.vertices[low.indices[t]]),c=point(low.vertices[low.indices[t+1]]),d=point(low.vertices[low.indices[t+2]]);
        auto n=cross(sub(c,a),sub(d,a));int axis=0;for(int k=1;k<3;++k)if(std::abs(n[k])>std::abs(n[axis]))axis=k;
        // The legacy height-field proxy is not uniformly outward wound.
        // For this convex projection experiment choose the exterior direction.
        // Horizontal floor tops are below the building centre. Using the
        // centre test there incorrectly selects the downward view/normal.
        const bool flip=axis==1?n[axis]<0:n[axis]*((a[axis]+c[axis]+d[axis])/3-(b.lo[axis]+b.hi[axis])*.5)<0;
        if(flip)for(auto& x:n)x=-x;
        const int face=axis*2+(n[axis]<0?1:0);
        for(int j=0;j<3;++j){auto vertex=low.vertices[low.indices[t+j]];const auto p=uv_pixel(point(vertex),b,face);
            vertex.road_coordinates[0]=float((p[0]+.5)/size);vertex.road_coordinates[1]=float((p[1]+.5)/size);
            std::fill(std::begin(vertex.color),std::end(vertex.color),1.F);vertex.road_profile=0;
            vertex.road_flags=0x8000df05U|((slot&127U)<<24U);vertex.asset_material=0x00800080U|1U|(89U<<8U);vertex.authored_texture_id=0U;
            result.indices.push_back(static_cast<uint32_t>(result.vertices.size()));result.vertices.push_back(vertex);result.structural_values.push_back(254);
        }
    }
    return result;
}
Mesh bicycle(bool high_detail,int count=2){Mesh m;building::ParcelFootprint f{};graphics::residential_props::Builder builder{m,f};builder.near=high_detail;
    for(int i=0;i<count;++i){builder.origin={0,0,count==1?0:(i==0?-.65:.65)};graphics::residential_props::bicycle(builder);}
    m.structural_values.assign(m.vertices.size(),254);return m;
}
Mesh bicycle_card(Bounds b){
    // Far-only side card: a six-face cutout box repeats opposite projections
    // through its holes, producing doubled wheels. One plane avoids that.
    Mesh m;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){graphics::RoadRenderVertex v{};
        v.position[0]=float(x?b.hi[0]:b.lo[0]);v.position[1]=float(y?b.hi[1]:b.lo[1]);
        v.position[2]=float((b.lo[2]+b.hi[2])*.5);m.vertices.push_back(v);}
    m.indices={0,1,3,0,3,2};return m;
}
// Local transfer onto a 3-D shell. Unlike the six-axis whole-object bake, a
// floor cannot sample a roof metres away, nor can the back of a bicycle be
// painted on its front. Coplanar triangles share a chart and welded vertices.
Mesh cage_bake(const Mesh& source,const Mesh& low,const Textures& textures,unsigned slot,
    const fs::path& dir,const std::string& name,double cage){
    struct Chart{V normal,u,v;std::array<double,2> lo{1e30,1e30},hi{-1e30,-1e30};std::vector<size_t> triangles;};
    std::vector<Chart> charts;std::map<std::array<long long,4>,size_t> groups;
    for(size_t t=0;t<low.indices.size();t+=3){
        const auto a=point(low.vertices[low.indices[t]]),b=point(low.vertices[low.indices[t+1]]),c=point(low.vertices[low.indices[t+2]]);
        auto n=unit(cross(sub(b,a),sub(c,a)));if(dot(n,n)<.5)continue;
        for(int k=0;k<3;++k)if(std::abs(n[k])>1e-5){if(n[k]<0)for(auto& x:n)x=-x;break;}
        const std::array<long long,4> key{std::llround(n[0]*100000),std::llround(n[1]*100000),std::llround(n[2]*100000),std::llround(dot(n,a)*10000)};
        const auto [it,added]=groups.emplace(key,charts.size());
        if(added){const auto u=unit(cross(n,std::abs(n[1])<.9?V{0,1,0}:V{1,0,0}));charts.push_back({n,u,cross(n,u)});}
        auto& chart=charts[it->second];chart.triangles.push_back(t);
        for(const auto p:{a,b,c})for(int k=0;k<2;++k){const auto value=dot(p,k?chart.v:chart.u);chart.lo[k]=std::min(chart.lo[k],value);chart.hi[k]=std::max(chart.hi[k],value);}
    }
    const int columns=static_cast<int>(std::ceil(std::sqrt(double(charts.size()))));
    require(columns>0 && columns<=64,"too many bake charts");const int cell=size/columns,margin=2;
    std::array<Image,3> maps;for(auto& im:maps){im.w=size;im.h=size;im.p.resize(size*size*4);}
    Mesh result;std::map<std::array<unsigned char,sizeof(graphics::RoadRenderVertex)>,uint32_t> welded;
    std::vector<Bounds> source_bounds;
    for(size_t t=0;t<source.indices.size();t+=3){Bounds box;for(int j=0;j<3;++j){auto p=point(source.vertices[source.indices[t+j]]);for(int k=0;k<3;++k){box.lo[k]=std::min(box.lo[k],p[k]);box.hi[k]=std::max(box.hi[k],p[k]);}}source_bounds.push_back(box);}
    for(size_t ci=0;ci<charts.size();++ci){const auto& chart=charts[ci];const int ox=int(ci%columns)*cell,oy=int(ci/columns)*cell;
        const auto project=[&](V p){return std::array<double,2>{ox+margin+(dot(p,chart.u)-chart.lo[0])/std::max(1e-8,chart.hi[0]-chart.lo[0])*(cell-2*margin-1),oy+margin+(dot(p,chart.v)-chart.lo[1])/std::max(1e-8,chart.hi[1]-chart.lo[1])*(cell-2*margin-1)};};
        for(auto t:chart.triangles){
            const auto& va=low.vertices[low.indices[t]];const auto& vb=low.vertices[low.indices[t+1]];const auto& vc=low.vertices[low.indices[t+2]];
            const V points[]{point(va),point(vb),point(vc)};const auto a=project(points[0]),b=project(points[1]),c=project(points[2]);const auto area=edge(a,b,c[0],c[1]);if(std::abs(area)<1e-10)continue;
            Bounds local;for(auto p:points)for(int k=0;k<3;++k){local.lo[k]=std::min(local.lo[k],p[k]-cage);local.hi[k]=std::max(local.hi[k],p[k]+cage);}
            std::vector<size_t> candidates;for(size_t si=0;si<source_bounds.size();++si){bool overlaps=true;for(int k=0;k<3;++k)overlaps&=source_bounds[si].lo[k]<=local.hi[k]&&source_bounds[si].hi[k]>=local.lo[k];if(overlaps)candidates.push_back(si*3);}
            for(int y=std::max(oy,int(std::floor(std::min({a[1],b[1],c[1]}))));y<=std::min(oy+cell-1,int(std::ceil(std::max({a[1],b[1],c[1]}))));++y)
            for(int x=std::max(ox,int(std::floor(std::min({a[0],b[0],c[0]}))));x<=std::min(ox+cell-1,int(std::ceil(std::max({a[0],b[0],c[0]}))));++x){
                const double w[]{edge(b,c,x+.5,y+.5)/area,edge(c,a,x+.5,y+.5)/area,edge(a,b,x+.5,y+.5)/area};if(std::min({w[0],w[1],w[2]})<-.001)continue;
                V p{};for(int j=0;j<3;++j)for(int k=0;k<3;++k)p[k]+=points[j][k]*w[j];
                double best=cage+1;const graphics::RoadRenderVertex* hit[]{&va,&vb,&vc};double weight[]{w[0],w[1],w[2]};auto normal=chart.normal;
                for(auto st:candidates){const auto& sa=source.vertices[source.indices[st]];const auto& sb=source.vertices[source.indices[st+1]];const auto& sc=source.vertices[source.indices[st+2]];
                    const auto e1=sub(point(sb),point(sa)),e2=sub(point(sc),point(sa)),h=cross(chart.normal,e2);const double det=dot(e1,h);if(std::abs(det)<1e-12)continue;
                    const auto s=sub(p,point(sa));const double u=dot(s,h)/det;if(u<0||u>1)continue;
                    const auto q=cross(s,e1);const double v=dot(chart.normal,q)/det;if(v<0||u+v>1)continue;
                    const double distance=std::abs(dot(e2,q)/det);if(distance>cage||distance>=best)continue;
                    best=distance;hit[0]=&sa;hit[1]=&sb;hit[2]=&sc;weight[0]=1-u-v;weight[1]=u;weight[2]=v;normal=unit(cross(e1,e2));
                }
                if(dot(normal,chart.normal)<0)for(auto& n:normal)n=-n;
                double u=0,v=0;std::array<double,4> color{};for(int j=0;j<3;++j){u+=weight[j]*hit[j]->road_coordinates[0];v+=weight[j]*hit[j]->road_coordinates[1];for(int k=0;k<4;++k)color[k]+=weight[j]*hit[j]->color[k];}
                const auto tex=texel(textures,graphics::authored_texture_index(*hit[0]),u,v,0);const auto offset=(y*size+x)*4;
                for(int k=0;k<3;++k){maps[0].p[offset+k]=encoded(color[k]*tex[k]);maps[1].p[offset+k]=encoded(normal[k]*.5+.5);maps[2].p[offset+k]=encoded(color[k]*tex[k]*((hit[0]->road_flags>>16U)&255U)/255.);}
                for(auto& im:maps)im.p[offset+3]=static_cast<unsigned char>(std::lround(std::clamp(color[3]*tex[3],0.,1.)*255));
            }
            for(int j=0;j<3;++j){auto vertex=low.vertices[low.indices[t+j]];const auto uv=project(point(vertex));vertex.road_coordinates[0]=float(uv[0]/size);vertex.road_coordinates[1]=float(uv[1]/size);std::fill(std::begin(vertex.color),std::end(vertex.color),1.F);vertex.road_profile=0;vertex.road_flags=0x8000df05U|((slot&127U)<<24U);vertex.asset_material=0x00800080U|1U|(89U<<8U);vertex.authored_texture_id=0U;
                std::array<unsigned char,sizeof(vertex)> key{};std::memcpy(key.data(),&vertex,sizeof(vertex));const auto [it,added]=welded.emplace(key,static_cast<uint32_t>(result.vertices.size()));if(added){result.vertices.push_back(vertex);result.structural_values.push_back(254);}result.indices.push_back(it->second);}
        }
        // Pad colour AND coverage within each chart; geometry owns the boundary.
        // No transparent atlas padding may eat the edge of a solid 3-D shell.
        for(int step=0;step<margin+1;++step){auto old=maps;for(int y=oy;y<oy+cell;++y)for(int x=ox;x<ox+cell;++x){const auto i=(y*size+x)*4;if(old[0].p[i+3])continue;for(auto delta:std::array<std::array<int,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}){int nx=x+delta[0],ny=y+delta[1];if(nx<ox||nx>=ox+cell||ny<oy||ny>=oy+cell)continue;const auto j=(ny*size+nx)*4;if(!old[0].p[j+3])continue;for(int m=0;m<3;++m)for(int k=0;k<4;++k)maps[m].p[i+k]=old[m].p[j+k];break;}}}
    }
    for(int m=0;m<3;++m)write_image(dir/(name+std::array<std::string,3>{"-albedo.png","-normal.png","-emission.png"}[m]),maps[m]);
    std::cout<<name<<": "<<charts.size()<<" local bake charts\n";return result;
}
void export_data(const fs::path& assets,const fs::path& output){
    require(!fs::exists(output),"output directory already exists");fs::create_directories(output);
    assets::TextureRegistry registry;std::string error;require(registry.load_manifest(assets/"textures/buildings/textures.manifest",&error),"texture manifest failed");
    Mesh house,legacy;const auto doc=assets::photo_detached_houses::document(37);
    require(graphics::build_asset_preview_mesh(assets,doc,house,&error),error.c_str());
    require(graphics::build_asset_preview_mesh(assets,assets::photo_detached_houses::distant_document(doc),legacy,&error),error.c_str());
    if(legacy.vertices.size()>512)legacy=graphics::far_building_proxy(legacy);
    auto bikes=bicycle(true),mid_bikes=bicycle(false);Textures textures;
    auto flat_bikes=mid_bikes;
    for(auto& v:flat_bikes.vertices)v.asset_material|=graphics::optional_city_prop_material_marker;
    graphics::legacy_flatten_optional_props(flat_bikes);
    for(const auto& definition:registry.definitions()){
        if(definition.id==0)continue;
        if(std::any_of(house.vertices.begin(),house.vertices.end(),[&](const auto& v){return graphics::authored_texture_index(v)==definition.id;}))textures.emplace(static_cast<unsigned>(definition.id),mips(read_image(definition.source_path)));
    }
    const auto start=std::chrono::steady_clock::now();
    Mesh compact;graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
    require(graphics::build_asset_preview_mesh(assets,doc,compact,&error,limits),error.c_str());
    auto baked_house=cage_bake(house,compact,textures,177,output,"house",.20);
    const auto one_bike=bicycle(true,1);const auto one_baked=cage_bake(one_bike,bicycle(false,1),{},180,output,"bikes",.045);Mesh baked_bikes;
    write_mesh(output/"bicycle-source.mesh",one_bike);write_mesh(output/"bicycle-baked.mesh",one_baked);
    const auto exterior=graphics::exterior_bicycle_indices(one_bike);
    write_mesh(output/"bicycle-exact.mesh",graphics::compact_exterior_bicycle(one_bike,exterior));
    std::cout<<"Bicycle exterior triangles: "<<exterior.size()/3<<" / "<<one_bike.indices.size()/3<<'\n';
    for(float offset:{-.65F,.65F}){const auto base=static_cast<uint32_t>(baked_bikes.vertices.size());for(auto v:one_baked.vertices){v.position[2]+=offset;baked_bikes.vertices.push_back(v);}for(auto index:one_baked.indices)baked_bikes.indices.push_back(base+index);}
    baked_bikes.structural_values.assign(baked_bikes.vertices.size(),254);
    std::ofstream report(output/"geometry.csv");report<<"asset,variant,vertices,triangles,geometry_bytes\n";
    for(const auto& [name,m]:std::array<std::pair<std::string,const Mesh*>,7>{{{"house-source",&house},{"house-legacy",&legacy},{"house-baked",&baked_house},{"bikes-source",&bikes},{"bikes-legacy",&mid_bikes},{"bikes-flattened",&flat_bikes},{"bikes-baked",&baked_bikes}}}){
        write_mesh(output/(name+".mesh"),*m);report<<name.substr(0,name.find('-'))<<','<<name.substr(name.find('-')+1)<<','<<m->vertices.size()<<','<<m->indices.size()/3<<','<<m->vertices.size()*sizeof(m->vertices[0])+m->indices.size()*4<<'\n';
    }
    std::ofstream(output/"bake-seconds.txt")<<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"Baked house37 and two production residential bicycles. Translation-only prototype.\n";
}
void render_data(const fs::path& data,const std::string& asset,const std::string& variant,const fs::path& output,int grid,double distance,double pitch,double yaw,float hour){
    require(!fs::exists(output),"render output already exists");fs::create_directories(output);
    const auto single=read_mesh(data/(asset+"-"+variant+".mesh"));Mesh scene;const double spacing=asset=="house"?18:3;
    for(int z=0;z<grid;++z)for(int x=0;x<grid;++x){const auto first=static_cast<uint32_t>(scene.vertices.size());for(auto v:single.vertices){v.position[0]+=float((x-(grid-1)*.5)*spacing);v.position[2]+=float((z-(grid-1)*.5)*spacing);scene.vertices.push_back(v);}for(auto i:single.indices)scene.indices.push_back(first+i);}
    scene.structural_values.assign(scene.vertices.size(),254);
    platform::windows::Win32Window window;require(window.create(L"Metroplex isolated LOD bake trial",1280,720),"window create failed");
    graphics::dx12::Dx12Renderer renderer;renderer.initialize(window.native_handle(),1280,720);renderer.set_vsync(false);renderer.set_visual_quality(0);renderer.set_time_of_day(hour);renderer.set_deterministic_capture(true);renderer.set_authored_culling(false);
    auto tuning=renderer.visual_tuning();(void)tuning.set(graphics::VisualTuningId::GpuTimeBudgetMs,0);(void)tuning.set(graphics::VisualTuningId::GpuMaterialQualityLimit,.45F);(void)tuning.set(graphics::VisualTuningId::GpuPostQualityLimit,.4F);(void)tuning.set(graphics::VisualTuningId::ShadowResolution,.25F);(void)tuning.set(graphics::VisualTuningId::GpuShadowCascadeLimit,1);renderer.set_visual_tuning(tuning);
    graphics::RoadCamera camera{};camera.world_height=distance;camera.distance=distance;camera.pitch=pitch;camera.yaw=yaw;camera.target_height=asset=="house"?3:.5;camera.allow_horizon=true;renderer.set_camera(camera,graphics::MetroZoomBand::Close);
    renderer.set_authored_building_mesh(scene);
    for(int i=0;i<120;++i){require(window.pump_messages(),"window closed");renderer.render_frame();}
    std::ofstream timings(output/"frames.csv");timings<<"frame,gpu_ms,cpu_frame_ms,triangles\n";
    double sum=0;const int samples=240;
    for(int i=0;i<samples;++i){const auto start=std::chrono::steady_clock::now();require(window.pump_messages(),"window closed");renderer.render_frame();const auto& m=renderer.frame_metrics();sum+=m.gpu_frame_ms;timings<<i<<','<<m.gpu_frame_ms<<','<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<','<<m.triangles<<'\n';}
    PROCESS_MEMORY_COUNTERS_EX memory{};memory.cb=sizeof(memory);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)),"memory sample failed");
    std::ofstream summary(output/"summary.json");summary<<"{\"gpu_ms\":"<<sum/samples<<",\"private_bytes\":"<<memory.PrivateUsage<<",\"working_set_bytes\":"<<memory.WorkingSetSize<<",\"texture_bytes\":"<<renderer.frame_metrics().building_texture_bytes<<",\"scene_vertices\":"<<scene.vertices.size()<<",\"scene_triangles\":"<<scene.indices.size()/3<<"}";
    require(renderer.request_frame_capture(output/"scene.bmp"),"capture request failed");renderer.render_frame();const auto capture=renderer.take_frame_capture_result();require(capture&&capture->success,"capture failed");
    const auto im=read_image(output/"scene.bmp");write_image(output/"scene.png",im);std::cout<<"GPU mean "<<sum/samples<<" ms\n";
}
// One device for the complete acceptance matrix. Captures disable history and
// jitter; neither process startup nor 240 timing frames are needed per image.
void capture_matrix(const fs::path& data,const fs::path& jobs,const fs::path& output){
    require(!fs::exists(output),"capture directory already exists");fs::create_directories(output);
    platform::windows::Win32Window window;require(window.create(L"Metroplex LOD acceptance",384,384),"window create failed");
    graphics::dx12::Dx12Renderer renderer;renderer.initialize(window.native_handle(),384,384);
    renderer.set_vsync(false);renderer.set_visual_quality(0);renderer.set_deterministic_capture(true);renderer.set_authored_culling(false);
    auto tuning=renderer.visual_tuning();
    (void)tuning.set(graphics::VisualTuningId::DetailRadius,1.F);
    (void)tuning.set(graphics::VisualTuningId::GpuTimeBudgetMs,0);
    (void)tuning.set(graphics::VisualTuningId::GpuMaterialQualityLimit,.45F);
    (void)tuning.set(graphics::VisualTuningId::GpuPostQualityLimit,.4F);
    (void)tuning.set(graphics::VisualTuningId::ShadowResolution,.25F);
    (void)tuning.set(graphics::VisualTuningId::GpuShadowCascadeLimit,1);
    renderer.set_visual_tuning(tuning);
    std::map<std::string,Mesh> meshes;
    std::ifstream input(jobs);require(bool(input),"cannot read capture jobs");
    std::string line;unsigned count=0;
    while(std::getline(input,line)){
        if(line.empty()||line[0]=='#')continue;
        std::istringstream row(line);std::string name,asset,variant;double ppm,pitch,yaw,rotation;float hour;
        require(bool(row>>name>>asset>>variant>>ppm>>pitch>>yaw>>hour>>rotation),"invalid capture row");
        int perspective=0,culling=1;double phase_x=0,phase_y=0,fade_distance=0;row>>perspective>>phase_x>>phase_y>>culling>>fade_distance;
        renderer.set_authored_culling(culling!=0);
        require(name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")==std::string::npos,"invalid capture name");
        require((asset=="house"||asset=="bikes"||asset=="bicycle")&&ppm>0&&ppm<256,"invalid capture asset/scale");
        Mesh scene;
        if(variant!="empty"){
            const auto key=asset+"-"+variant;
            if(!meshes.contains(key))meshes.emplace(key,read_mesh(data/(key+".mesh")));
            scene=meshes.at(key);
            if(asset=="bicycle" && variant=="baked"){
                for(auto& v:scene.vertices)v.road_profile=0xe6800000U;
                const auto shadow=read_mesh(data/"bicycle-source.mesh");const auto first=static_cast<uint32_t>(scene.vertices.size());
                for(auto v:shadow.vertices){v.road_profile=0xe6000000U;scene.vertices.push_back(v);scene.structural_values.push_back(254);}
                for(auto i:shadow.indices)scene.indices.push_back(first+i);
            }
            for(auto& v:scene.vertices){const auto x=v.position[0],z=v.position[2];v.position[0]=float(x*std::cos(rotation)-z*std::sin(rotation));v.position[2]=float(x*std::sin(rotation)+z*std::cos(rotation));
                if(asset=="bicycle" && variant=="baked")v.road_profile|=static_cast<unsigned>(std::lround(rotation*65535./6.283185307179586))&65535U;
                if(asset=="bicycle" && variant!="baked"){
                    v.road_profile=0xe5000000U;v.asset_material|=graphics::optional_city_prop_material_marker;
                    v.road_coordinates[0]=static_cast<float>(fade_distance);v.road_coordinates[1]=0;
                }
            }
        }
        graphics::RoadCamera camera{};camera.projection=graphics::CameraProjection::Orthographic;
        camera.world_height=384/ppm;camera.distance=camera.world_height;camera.pitch=pitch;camera.yaw=yaw;
        if(perspective){camera.projection=graphics::CameraProjection::Perspective;camera.distance=384/(2*ppm*std::tan(camera.vertical_fov*.5));}
        camera.center_x=phase_x/ppm;camera.center_y=phase_y/ppm;
        camera.target_height=asset=="house"?3:.5;camera.allow_horizon=true;
        renderer.set_camera(camera,graphics::MetroZoomBand::Close);renderer.set_time_of_day(hour);
        renderer.set_authored_building_mesh(scene);
        for(unsigned frame=0;frame<3;++frame){require(window.pump_messages(),"window closed");renderer.render_frame();}
        require(renderer.request_frame_capture(output/(name+".bmp")),"capture request failed");renderer.render_frame();
        const auto result=renderer.take_frame_capture_result();require(result&&result->success,"capture failed");
        // The parent losslessly compresses completed readbacks as they arrive,
        // keeping a validation matrix from occupying a gigabyte of raw BMPs.
        std::ofstream(output/(name+".ready"));
        ++count;
    }
    std::cout<<"Captured "<<count<<" acceptance frames\n";
}
}
int main(int argc,char** argv){try{hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED));hr(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    if(argc==4&&std::string(argv[1])=="bake")export_data(argv[2],argv[3]);
    else if(argc==5&&std::string(argv[1])=="matrix")capture_matrix(argv[2],argv[3],argv[4]);
    else if(argc==12&&std::string(argv[1])=="render"&&std::string(argv[11])=="--isolated")render_data(argv[2],argv[3],argv[4],argv[5],std::stoi(argv[6]),std::stod(argv[7]),std::stod(argv[8]),std::stod(argv[9]),std::stof(argv[10]));
    else throw std::runtime_error("Usage: probe bake assets output | probe render data house|bikes source|legacy|flattened|baked output grid distance pitch yaw hour --isolated");
    factory.Reset();CoUninitialize();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
