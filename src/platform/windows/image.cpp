module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <wincodec.h>
#include <wrl/client.h>

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

using Microsoft::WRL::ComPtr;

ComPtr<IWICImagingFactory> imaging_factory() {
    ComPtr<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    return factory;
}

ComPtr<IWICBitmapFrameDecode> decode(IWICImagingFactory& factory, std::span<const std::byte> bytes) {
    if (bytes.empty() || bytes.size() > std::numeric_limits<DWORD>::max()) {
        return {};
    }

    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> source;

    if (FAILED(factory.CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<std::byte*>(bytes.data())), static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory.CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &source))) {
        return {};
    }

    return source;
}

bool dimensions(IWICBitmapSource& source, UINT& width, UINT& height) {
    return SUCCEEDED(source.GetSize(&width, &height)) && width && height &&
           static_cast<std::uint64_t>(width) * height <= std::numeric_limits<UINT>::max() / 4 &&
           width <= static_cast<UINT>(LONG_MAX) && height <= static_cast<UINT>(LONG_MAX);
}

BITMAPV5HEADER rgba_header(UINT width, UINT height) {
    BITMAPV5HEADER info{};
    info.bV5Size = sizeof info;
    info.bV5Width = static_cast<LONG>(width);
    info.bV5Height = -static_cast<LONG>(height);
    info.bV5Planes = 1;
    info.bV5BitCount = 32;
    info.bV5Compression = BI_BITFIELDS;
    info.bV5RedMask = 0x00ff0000;
    info.bV5GreenMask = 0x0000ff00;
    info.bV5BlueMask = 0x000000ff;
    info.bV5AlphaMask = 0xff000000;
    info.bV5CSType = LCS_sRGB;
    return info;
}

ComPtr<IWICFormatConverter> converted(IWICImagingFactory& factory, IWICBitmapSource& source, const GUID& format) {
    ComPtr<IWICFormatConverter> converter;

    if (FAILED(factory.CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(&source, format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        return {};
    }

    return converter;
}

}

std::vector<std::byte> win32_png_to_dib(std::span<const std::byte> bytes) {
    const auto factory = imaging_factory();
    const auto source = factory ? decode(*factory.Get(), bytes) : nullptr;
    UINT width = 0;
    UINT height = 0;

    if (!source || !dimensions(*source.Get(), width, height)) {
        return {};
    }

    const auto converter = converted(*factory.Get(), *source.Get(), GUID_WICPixelFormat32bppBGRA);
    const auto header = rgba_header(width, height);
    const UINT bytes_size = width * height * 4;
    std::vector<std::byte> result(sizeof header + bytes_size);
    std::memcpy(result.data(), &header, sizeof header);

    if (!converter || FAILED(converter->CopyPixels(nullptr, width * 4, bytes_size, reinterpret_cast<BYTE*>(result.data() + sizeof header)))) {
        return {};
    }

    return result;
}

std::vector<std::byte> win32_dib_to_png(std::span<const std::byte> bytes) {
    if (bytes.size() < sizeof(BITMAPINFOHEADER) || bytes.size() > std::numeric_limits<DWORD>::max() - sizeof(BITMAPFILEHEADER)) {
        return {};
    }

    BITMAPINFOHEADER dib{};
    std::memcpy(&dib, bytes.data(), sizeof dib);

    if (dib.biSize < sizeof dib || dib.biSize > bytes.size() || dib.biPlanes != 1 || dib.biWidth <= 0 || dib.biHeight == 0) {
        return {};
    }

    const std::uint64_t palette = dib.biClrUsed != 0 ? dib.biClrUsed : dib.biBitCount <= 8 ? std::uint64_t{1} << dib.biBitCount
                                                                                           : 0;
    const std::uint64_t masks = dib.biSize == sizeof dib && dib.biCompression == BI_BITFIELDS ? 3 * sizeof(DWORD) : 0;
    const std::uint64_t pixels = dib.biSize + palette * sizeof(RGBQUAD) + masks;

    if (pixels >= bytes.size()) {
        return {};
    }

    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfSize = static_cast<DWORD>(sizeof header + bytes.size());
    header.bfOffBits = static_cast<DWORD>(sizeof header + pixels);
    std::vector<std::byte> bmp(header.bfSize);
    std::memcpy(bmp.data(), &header, sizeof header);
    std::ranges::copy(bytes, bmp.begin() + sizeof header);

    const auto factory = imaging_factory();
    const auto source = factory ? decode(*factory.Get(), bmp) : nullptr;
    UINT width = 0;
    UINT height = 0;

    if (!source || !dimensions(*source.Get(), width, height)) {
        return {};
    }

    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;

    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(width, height)) || FAILED(frame->WriteSource(source.Get(), nullptr)) ||
        FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
        return {};
    }

    STATSTG info{};
    HGLOBAL memory = nullptr;

    if (FAILED(stream->Stat(&info, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &memory)) ||
        info.cbSize.QuadPart > GlobalSize(memory)) {
        return {};
    }

    const auto* converted = static_cast<const std::byte*>(GlobalLock(memory));

    if (!converted) {
        return {};
    }

    const auto unlock = [memory](const std::byte*) { GlobalUnlock(memory); };
    const std::unique_ptr<const std::byte, decltype(unlock)> locked(converted, unlock);
    return {converted, converted + static_cast<std::size_t>(info.cbSize.QuadPart)};
}

HBITMAP win32_png_to_bitmap(std::span<const std::byte> bytes) {
    const auto factory = imaging_factory();
    const auto source = factory ? decode(*factory.Get(), bytes) : nullptr;
    UINT width = 0;
    UINT height = 0;

    if (!source || !dimensions(*source.Get(), width, height)) {
        return nullptr;
    }

    const auto converter = converted(*factory.Get(), *source.Get(), GUID_WICPixelFormat32bppPBGRA);
    const auto header = rgba_header(width, height);
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS, &pixels, nullptr, 0);

    if (bitmap && (!converter || FAILED(converter->CopyPixels(nullptr, width * 4, width * height * 4, static_cast<BYTE*>(pixels))))) {
        DeleteObject(bitmap);
        return nullptr;
    }

    return bitmap;
}

}
