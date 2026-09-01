#include "engine/platform/windows/ui_screenshot.h"

#include <Windows.h>
#include <wincodec.h>
#include <wrl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <limits>
#include <span>
#include <vector>

namespace metroplex::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

struct BgraImage {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::vector<std::uint8_t> pixels;
};

std::string hresult_text(HRESULT result) {
    std::array<char, 32> buffer{};
    const int length = std::snprintf(buffer.data(), buffer.size(),
        "HRESULT 0x%08lX", static_cast<unsigned long>(result));
    return length > 0 ? std::string(buffer.data(),
        static_cast<std::size_t>(length)) : std::string{"HRESULT failure"};
}

bool load_bgra(IWICImagingFactory* factory,
    const std::filesystem::path& path, std::uint32_t width,
    std::uint32_t height, BgraImage& image, std::string& error) {
    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT result = factory->CreateDecoderFromFilename(path.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(result)) {
        error = "could not decode " + path.string() + ": " +
            hresult_text(result);
        return false;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    result = decoder->GetFrame(0U, &frame);
    if (FAILED(result)) {
        error = "could not read the first image frame: " +
            hresult_text(result);
        return false;
    }
    UINT source_width = 0U;
    UINT source_height = 0U;
    if (FAILED(frame->GetSize(&source_width, &source_height)) ||
        source_width == 0U || source_height == 0U) {
        error = "the screenshot source has no pixels";
        return false;
    }

    IWICBitmapSource* source = frame.Get();
    ComPtr<IWICBitmapScaler> scaler;
    if (source_width != width || source_height != height) {
        result = factory->CreateBitmapScaler(&scaler);
        if (FAILED(result) || FAILED(scaler->Initialize(frame.Get(), width,
                height, WICBitmapInterpolationModeFant))) {
            error = "could not resize the screenshot source";
            return false;
        }
        source = scaler.Get();
    }

    ComPtr<IWICFormatConverter> converter;
    result = factory->CreateFormatConverter(&converter);
    if (FAILED(result) || FAILED(converter->Initialize(source,
            GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
            0.0, WICBitmapPaletteTypeCustom))) {
        error = "could not convert the screenshot source to BGRA";
        return false;
    }
    const auto stride = static_cast<std::size_t>(width) * 4U;
    const auto byte_count = stride * static_cast<std::size_t>(height);
    if (stride > std::numeric_limits<UINT>::max() ||
        byte_count > std::numeric_limits<UINT>::max()) {
        error = "the requested screenshot is too large";
        return false;
    }
    image.width = width;
    image.height = height;
    image.pixels.resize(byte_count);
    result = converter->CopyPixels(nullptr, static_cast<UINT>(stride),
        static_cast<UINT>(byte_count), image.pixels.data());
    if (FAILED(result)) {
        error = "could not copy screenshot pixels: " + hresult_text(result);
        return false;
    }
    return true;
}

bool write_png(IWICImagingFactory* factory, const std::filesystem::path& path,
    const BgraImage& image, std::string& error) {
    std::error_code directory_error;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), directory_error);
    }
    if (directory_error) {
        error = "could not create the screenshot directory: " +
            directory_error.message();
        return false;
    }
    ComPtr<IWICStream> stream;
    HRESULT result = factory->CreateStream(&stream);
    if (FAILED(result) || FAILED(stream->InitializeFromFilename(path.c_str(),
            GENERIC_WRITE))) {
        error = "could not open the screenshot output";
        return false;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    result = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(result) || FAILED(encoder->Initialize(stream.Get(),
            WICBitmapEncoderNoCache))) {
        error = "could not initialize the PNG encoder";
        return false;
    }
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> properties;
    result = encoder->CreateNewFrame(&frame, &properties);
    if (FAILED(result) || FAILED(frame->Initialize(properties.Get())) ||
        FAILED(frame->SetSize(image.width, image.height))) {
        error = "could not initialize the PNG frame";
        return false;
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&format)) ||
        !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) {
        error = "the PNG encoder rejected BGRA pixels";
        return false;
    }
    const auto stride = image.width * 4U;
    result = frame->WritePixels(image.height, stride,
        static_cast<UINT>(image.pixels.size()),
        const_cast<BYTE*>(image.pixels.data()));
    if (FAILED(result) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
        error = "could not write the PNG screenshot: " + hresult_text(result);
        return false;
    }
    return true;
}

std::uint64_t hash_pixels(std::span<const std::uint8_t> pixels) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto value : pixels) {
        hash ^= value;
        hash *= 1099511628211ULL;
    }
    return hash;
}

} // namespace

UiScreenshotCompositeResult composite_ui_screenshot(
    const std::filesystem::path& city_bmp,
    const std::filesystem::path& web_ui_png,
    const std::filesystem::path& output_png,
    std::uint32_t output_width,
    std::uint32_t output_height) noexcept {
    UiScreenshotCompositeResult result{};
    result.width = output_width;
    result.height = output_height;
    if (output_width == 0U || output_height == 0U) {
        result.error = "the screenshot dimensions must be non-zero";
        return result;
    }
    try {
        ComPtr<IWICImagingFactory> factory;
        const HRESULT factory_result = CoCreateInstance(CLSID_WICImagingFactory,
            nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (FAILED(factory_result) || !factory) {
            result.error = "could not create WIC: " +
                hresult_text(factory_result);
            return result;
        }
        BgraImage city;
        BgraImage web_ui;
        if (!load_bgra(factory.Get(), city_bmp, output_width, output_height,
                city, result.error) ||
            !load_bgra(factory.Get(), web_ui_png, output_width, output_height,
                web_ui, result.error)) return result;

        std::size_t transparent_pixels = 0U;
        for (std::size_t offset = 0U; offset < city.pixels.size(); offset += 4U) {
            const auto alpha = web_ui.pixels[offset + 3U];
            if (alpha < 250U) ++transparent_pixels;
            const auto inverse = 255U - static_cast<unsigned>(alpha);
            for (std::size_t channel = 0U; channel < 3U; ++channel) {
                city.pixels[offset + channel] = static_cast<std::uint8_t>(
                    (static_cast<unsigned>(web_ui.pixels[offset + channel]) * alpha +
                     static_cast<unsigned>(city.pixels[offset + channel]) * inverse +
                     127U) / 255U);
            }
            city.pixels[offset + 3U] = 255U;
        }
        if (transparent_pixels < static_cast<std::size_t>(output_width) *
                static_cast<std::size_t>(output_height) / 10U) {
            result.error = "the WebView preview is opaque; refusing to cover the city frame";
            return result;
        }
        if (!write_png(factory.Get(), output_png, city, result.error)) return result;
        result.pixel_hash = hash_pixels(city.pixels);
        result.success = true;
        return result;
    } catch (const std::exception& error) {
        result.error = error.what();
        return result;
    } catch (...) {
        result.error = "unknown UI screenshot failure";
        return result;
    }
}

} // namespace metroplex::platform::windows
