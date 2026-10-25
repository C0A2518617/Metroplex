#include "probe_renderer.h"
#include "RmlUi_Platform_Win32.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <limits>
#include <vector>

Rml::TextureHandle ProbeRenderer::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    const auto path = RmlWin32::ConvertToUTF16(source);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return 0;
    UINT width = 0, height = 0;
    if (FAILED(converter->GetSize(&width, &height)) || !width || !height || width > 16384 || height > 16384) return 0;
    const auto size = static_cast<size_t>(width) * height * 4;
    if (size > std::numeric_limits<UINT>::max()) return 0;
    std::vector<Rml::byte> pixels(size);
    if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(size), pixels.data()))) return 0;
    dimensions = {static_cast<int>(width), static_cast<int>(height)};
    return GenerateTexture({pixels.data(), pixels.size()}, dimensions);
}
