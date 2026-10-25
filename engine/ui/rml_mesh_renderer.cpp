#include "engine/ui/rml_mesh_renderer.h"
#include "engine/ui/rml_construction_art.h"
#include "engine/core/log.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace metroplex::ui {
RmlMeshRenderer::RmlMeshRenderer(std::filesystem::path directory) : directory_(std::move(directory)) {
    atlas_->width=4096; atlas_->height=4096; atlas_->generation=1;
    atlas_->pixels.resize(static_cast<std::size_t>(atlas_->width)*atlas_->height*4U);
}
void RmlMeshRenderer::begin(std::uint32_t width, std::uint32_t height) {
    width_=static_cast<float>(std::max(1U,width)); height_=static_cast<float>(std::max(1U,height));
    mesh_.vertices.clear(); mesh_.indices.clear(); mesh_.rgba_atlas=atlas_;
    scissor_enabled_=false; transform_=Rml::Matrix4f::Identity();
}
Rml::CompiledGeometryHandle RmlMeshRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) {
    const auto handle=next_geometry_++;
    geometry_.emplace(handle,Geometry{{vertices.begin(),vertices.end()},{indices.begin(),indices.end()}});
    return handle;
}
void RmlMeshRenderer::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture_handle) {
    const auto found=geometry_.find(handle); if(found==geometry_.end()) return;
    const auto texture=textures_.find(texture_handle);
    if(texture_handle && texture==textures_.end()) return;
    // CPU clipping keeps the existing batched screen-space UI pipeline intact.
    // It clips interpolated UV/colour as well as position, including translated
    // and animated panels. No extra swapchain or asynchronous bitmap capture.
    struct Vertex { float x,y,u,v; std::array<float,4> color; };
    const auto interpolate=[](const Vertex& a,const Vertex& b,float t) {
        Vertex result{a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t,{}};
        for(std::size_t c=0;c<4;++c) result.color[c]=a.color[c]+(b.color[c]-a.color[c])*t;
        return result;
    };
    const float left=scissor_enabled_?std::max(0.F,static_cast<float>(scissor_.Left())):0.F;
    const float top=scissor_enabled_?std::max(0.F,static_cast<float>(scissor_.Top())):0.F;
    const float right=scissor_enabled_?std::min(width_,static_cast<float>(scissor_.Right())):width_;
    const float bottom=scissor_enabled_?std::min(height_,static_cast<float>(scissor_.Bottom())):height_;
    const auto& geometry=found->second;
    for(std::size_t i=0;i+2<geometry.indices.size();i+=3) {
        std::vector<Vertex> polygon; polygon.reserve(8);
        for(std::size_t j=0;j<3;++j) {
            const int index=geometry.indices[i+j];
            if(index<0 || static_cast<std::size_t>(index)>=geometry.vertices.size()) return;
            const auto& v=geometry.vertices[static_cast<std::size_t>(index)];
            const auto p=transform_*Rml::Vector4f(v.position.x+translation.x,v.position.y+translation.y,0,1);
            const float w=std::abs(p.w)>1e-6F?p.w:1.F;
            Vertex output{p.x/w,p.y/w,v.tex_coord.x,v.tex_coord.y,{}};
            for(std::size_t c=0;c<4;++c) output.color[c]=static_cast<float>(v.colour[c])/255.F;
            polygon.push_back(output);
        }
        const std::array<float,4> edges{left,right,top,bottom};
        for(std::size_t edge=0;edge<4 && !polygon.empty();++edge) {
            std::vector<Vertex> clipped; clipped.reserve(8);
            const auto distance=[&](const Vertex& v){return edge==0?v.x-edges[edge]:edge==1?edges[edge]-v.x:edge==2?v.y-edges[edge]:edges[edge]-v.y;};
            auto previous=polygon.back(); float previous_distance=distance(previous);
            for(const auto& current:polygon) {
                const float current_distance=distance(current);
                if((current_distance>=0)!=(previous_distance>=0)) clipped.push_back(interpolate(previous,current,previous_distance/(previous_distance-current_distance)));
                if(current_distance>=0) clipped.push_back(current);
                previous=current; previous_distance=current_distance;
            }
            polygon=std::move(clipped);
        }
        if(polygon.size()<3) continue;
        const auto base=static_cast<std::uint32_t>(mesh_.vertices.size());
        for(const auto& vertex:polygon) {
            UiRenderVertex out{}; out.position[0]=vertex.x*2.F/width_-1.F; out.position[1]=1.F-vertex.y*2.F/height_;
            std::copy(vertex.color.begin(),vertex.color.end(),out.color);
            out.texture_mode=texture_handle?3.F:4.F;
            if(texture_handle) {
                const auto& t=texture->second;
                out.texcoord[0]=(static_cast<float>(t.x)+vertex.u*static_cast<float>(t.width))/static_cast<float>(atlas_->width);
                out.texcoord[1]=(static_cast<float>(t.y)+vertex.v*static_cast<float>(t.height))/static_cast<float>(atlas_->height);
            }
            mesh_.vertices.push_back(out);
        }
        for(std::uint32_t j=1;j+1<polygon.size();++j) mesh_.indices.insert(mesh_.indices.end(),{base,base+j,base+j+1});
    }
}
Rml::TextureHandle RmlMeshRenderer::GenerateTexture(Rml::Span<const Rml::byte> pixels, Rml::Vector2i size) {
    if(size.x<=0 || size.y<=0 || size.x+2>static_cast<int>(atlas_->width) || size.y+2>static_cast<int>(atlas_->height) ||
        pixels.size()!=static_cast<std::size_t>(size.x)*size.y*4U) return 0;
    if(shelf_x_+size.x+1>static_cast<int>(atlas_->width)) {shelf_x_=1;shelf_y_+=shelf_height_+2;shelf_height_=0;}
    if(shelf_y_+size.y+1>static_cast<int>(atlas_->height)) {
        core::log(core::LogLevel::Error,"RmlUi atlas exhausted; retaining existing UI textures"); return 0;
    }
    const auto handle=next_texture_++;
    textures_.emplace(handle,Texture{shelf_x_,shelf_y_,size.x,size.y});
    for(int row=0;row<size.y;++row)
        std::memcpy(atlas_->pixels.data()+(static_cast<std::size_t>(shelf_y_+row)*atlas_->width+shelf_x_)*4U,
            pixels.data()+static_cast<std::size_t>(row)*size.x*4U,static_cast<std::size_t>(size.x)*4U);
    shelf_x_+=size.x+2; shelf_height_=std::max(shelf_height_,size.y); ++atlas_->generation;
    return handle;
}
Rml::TextureHandle RmlMeshRenderer::LoadTexture(Rml::Vector2i& dimensions,const Rml::String& source) {
    using Microsoft::WRL::ComPtr;
    const auto path=directory_/std::filesystem::u8path(source);
    const auto filename=path.filename().string();
    std::vector<std::uint8_t> artwork;
    int art_width=0,art_height=0;
    if(construction_art(filename.starts_with("icon-")?std::string_view(filename).substr(5):std::string_view(filename),art_width,art_height,artwork)) {
        dimensions={art_width,art_height};return GenerateTexture({artwork.data(),artwork.size()},dimensions);
    }
    if(filename.starts_with("icon-")) {
        auto& icons=UiIconSystem::instance(); const auto atlas=icons.atlas();
        const auto name=filename.substr(5);
        const auto icon=ui_icon_from_name(name=="Park"?"TreesNature":name=="Map"?"District":name);
        if(!atlas || !icon) return 0;
        const auto entry=icons.resolve(*icon,48.F);
        dimensions={entry.pixel_width,entry.pixel_height};
        std::vector<Rml::byte> pixels(static_cast<std::size_t>(entry.pixel_width)*entry.pixel_height*4U);
        for(std::uint32_t y=0;y<entry.pixel_height;++y) for(std::uint32_t x=0;x<entry.pixel_width;++x) {
            const auto alpha=atlas->pixels[(static_cast<std::size_t>(entry.page)*atlas->height+entry.y+y)*atlas->width+entry.x+x];
            const auto offset=(static_cast<std::size_t>(y)*entry.pixel_width+x)*4U;
            std::fill_n(pixels.data()+offset,4,alpha);
        }
        return GenerateTexture({pixels.data(),pixels.size()},dimensions);
    }
    ComPtr<IWICImagingFactory> factory; ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICBitmapScaler> scaler; ComPtr<IWICFormatConverter> converter;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder)) ||
        FAILED(decoder->GetFrame(0,&frame))) return 0;
    UINT width=0,height=0; if(FAILED(frame->GetSize(&width,&height)) || !width || !height) return 0;
    // Building thumbnails have large source images; keep the native UI atlas
    // bounded while retaining enough resolution for 72–144px tiles.
    const double scale=std::min(1.0,256.0/std::max(width,height));
    const UINT scaled_width=std::max(1U,static_cast<UINT>(width*scale));
    const UINT scaled_height=std::max(1U,static_cast<UINT>(height*scale));
    if(FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(),scaled_width,scaled_height,WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return 0;
    std::vector<Rml::byte> pixels(static_cast<std::size_t>(scaled_width)*scaled_height*4U);
    if(FAILED(converter->CopyPixels(nullptr,scaled_width*4U,static_cast<UINT>(pixels.size()),pixels.data()))) return 0;
    dimensions={static_cast<int>(scaled_width),static_cast<int>(scaled_height)};
    return GenerateTexture({pixels.data(),pixels.size()},dimensions);
}
} // namespace metroplex::ui
