#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include "ImageIO.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <limits>
#include <vector>

namespace mypaint::core {

namespace {

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : m_ptr(other.m_ptr) { other.m_ptr = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            m_ptr = other.m_ptr;
            other.m_ptr = nullptr;
        }
        return *this;
    }

    void Reset() noexcept {
        if (m_ptr) {
            m_ptr->Release();
            m_ptr = nullptr;
        }
    }

    T* Get() const noexcept { return m_ptr; }
    T** Put() noexcept {
        Reset();
        return &m_ptr;
    }
    T* operator->() const noexcept { return m_ptr; }
    explicit operator bool() const noexcept { return m_ptr != nullptr; }

private:
    T* m_ptr = nullptr;
};

class ComScope {
public:
    ComScope() noexcept {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            m_shouldUninit = true;
            m_ok = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            m_shouldUninit = false;
            m_ok = true;
        } else {
            m_shouldUninit = false;
            m_ok = false;
        }
    }

    ~ComScope() {
        if (m_shouldUninit) {
            ::CoUninitialize();
        }
    }

    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

    bool Ok() const noexcept { return m_ok; }

private:
    bool m_shouldUninit = false;
    bool m_ok = false;
};

class ClipboardScope {
public:
    explicit ClipboardScope(HWND owner) noexcept {
        m_opened = (::OpenClipboard(owner) != FALSE);
    }
    ~ClipboardScope() {
        if (m_opened) {
            ::CloseClipboard();
        }
    }
    ClipboardScope(const ClipboardScope&) = delete;
    ClipboardScope& operator=(const ClipboardScope&) = delete;
    bool IsOpen() const noexcept { return m_opened; }

private:
    bool m_opened = false;
};

void SetError(std::wstring* outError, const wchar_t* msg) {
    if (outError) {
        *outError = msg ? msg : L"";
    }
}

bool CreateWicFactory(ComPtr<IWICImagingFactory>& factory) {
    const HRESULT hr = ::CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.Put()));
    return SUCCEEDED(hr) && factory;
}

bool DecodeWicFrameToBuffer(
    IWICImagingFactory* factory,
    IWICBitmapDecoder* decoder,
    PixelBuffer& outBuffer) {
    if (!factory || !decoder) {
        return false;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.Put())) || !frame) {
        return false;
    }
    UINT w = 0;
    UINT h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) {
        return false;
    }
    if (w > static_cast<UINT>((std::numeric_limits<int32_t>::max)()) ||
        h > static_cast<UINT>((std::numeric_limits<int32_t>::max)())) {
        return false;
    }

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(converter.Put())) || !converter) {
        return false;
    }
    if (FAILED(converter->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return false;
    }

    PixelBuffer temp;
    if (!temp.Create(static_cast<int32_t>(w), static_cast<int32_t>(h))) {
        return false;
    }
    const UINT stride = static_cast<UINT>(temp.Stride());
    const UINT bufBytes = stride * h;
    if (FAILED(converter->CopyPixels(nullptr, stride, bufBytes, temp.Data()))) {
        return false;
    }
    temp.ClearDirty();
    outBuffer = std::move(temp);
    return true;
}

std::vector<uint8_t> FlattenToWhite24Bgr(const PixelBuffer& buffer) {
    const int32_t w = buffer.Width();
    const int32_t h = buffer.Height();
    std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h) * 3ULL);
    for (int32_t y = 0; y < h; ++y) {
        const uint8_t* sRow = buffer.RowPtr(y);
        uint8_t* dRow = out.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 3ULL;
        for (int32_t x = 0; x < w; ++x) {
            const uint32_t a = sRow[3];
            const uint32_t invA = 255U - a;
            dRow[0] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[0]) * a + 255U * invA + 127U) / 255U);
            dRow[1] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[1]) * a + 255U * invA + 127U) / 255U);
            dRow[2] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[2]) * a + 255U * invA + 127U) / 255U);
            sRow += 4;
            dRow += 3;
        }
    }
    return out;
}

bool EncodeBufferToWicStream(
    IWICImagingFactory* factory,
    IStream* outStream,
    const PixelBuffer& buffer,
    const SaveOptions& opts) {
    if (!factory || !outStream || !buffer.IsValid()) {
        return false;
    }

    GUID containerGuid = GUID_ContainerFormatPng;
    switch (opts.format) {
    case ImageFormat::Png:  containerGuid = GUID_ContainerFormatPng; break;
    case ImageFormat::Jpeg: containerGuid = GUID_ContainerFormatJpeg; break;
    case ImageFormat::Bmp:  containerGuid = GUID_ContainerFormatBmp; break;
    case ImageFormat::Gif:  containerGuid = GUID_ContainerFormatGif; break;
    case ImageFormat::Tiff: containerGuid = GUID_ContainerFormatTiff; break;
    default: return false;
    }

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(containerGuid, nullptr, encoder.Put())) || !encoder) {
        return false;
    }
    if (FAILED(encoder->Initialize(outStream, WICBitmapEncoderNoCache))) {
        return false;
    }

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    if (FAILED(encoder->CreateNewFrame(frame.Put(), propBag.Put())) || !frame) {
        return false;
    }

    if (opts.format == ImageFormat::Jpeg && propBag) {
        PROPBAG2 qualityOpt{};
        qualityOpt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT qualityVal{};
        qualityVal.vt = VT_R4;
        const int clampedQ = (std::max)(1, (std::min)(100, opts.jpegQuality));
        qualityVal.fltVal = static_cast<float>(clampedQ) / 100.0f;
        propBag->Write(1, &qualityOpt, &qualityVal);
    }

    if (FAILED(frame->Initialize(propBag.Get()))) {
        return false;
    }

    const UINT w = static_cast<UINT>(buffer.Width());
    const UINT h = static_cast<UINT>(buffer.Height());
    if (FAILED(frame->SetSize(w, h))) {
        return false;
    }

    if (opts.format == ImageFormat::Jpeg || opts.format == ImageFormat::Bmp) {
        std::vector<uint8_t> bgr24 = FlattenToWhite24Bgr(buffer);
        const UINT stride24 = w * 3U;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        if (FAILED(frame->SetPixelFormat(&fmt))) {
            return false;
        }
        if (IsEqualGUID(fmt, GUID_WICPixelFormat24bppBGR)) {
            if (FAILED(frame->WritePixels(h, stride24, static_cast<UINT>(bgr24.size()), bgr24.data()))) {
                return false;
            }
        } else {
            ComPtr<IWICBitmap> srcBmp;
            if (FAILED(factory->CreateBitmapFromMemory(
                    w, h, GUID_WICPixelFormat24bppBGR, stride24,
                    static_cast<UINT>(bgr24.size()), bgr24.data(), srcBmp.Put()))) {
                return false;
            }
            ComPtr<IWICFormatConverter> conv;
            if (FAILED(factory->CreateFormatConverter(conv.Put()))) {
                return false;
            }
            if (FAILED(conv->Initialize(srcBmp.Get(), fmt, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                return false;
            }
            if (FAILED(frame->WriteSource(conv.Get(), nullptr))) {
                return false;
            }
        }
    } else if (opts.format == ImageFormat::Gif) {
        const UINT srcSize = static_cast<UINT>(buffer.Stride()) * h;
        ComPtr<IWICBitmap> srcBmp;
        if (FAILED(factory->CreateBitmapFromMemory(
                w, h, GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(buffer.Stride()),
                srcSize, const_cast<BYTE*>(buffer.Data()), srcBmp.Put()))) {
            return false;
        }
        ComPtr<IWICPalette> palette;
        if (FAILED(factory->CreatePalette(palette.Put())) ||
            FAILED(palette->InitializeFromBitmap(srcBmp.Get(), 256, TRUE))) {
            return false;
        }
        WICPixelFormatGUID fmt = GUID_WICPixelFormat8bppIndexed;
        if (FAILED(frame->SetPixelFormat(&fmt))) {
            return false;
        }
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(factory->CreateFormatConverter(conv.Put())) ||
            FAILED(conv->Initialize(
                srcBmp.Get(), fmt, WICBitmapDitherTypeErrorDiffusion,
                palette.Get(), 0.0, WICBitmapPaletteTypeCustom))) {
            return false;
        }
        frame->SetPalette(palette.Get());
        if (FAILED(frame->WriteSource(conv.Get(), nullptr))) {
            return false;
        }
    } else {
        // PNG / TIFF preserve 32bpp Straight BGRA
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt))) {
            return false;
        }
        const UINT srcSize = static_cast<UINT>(buffer.Stride()) * h;
        if (IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA)) {
            if (FAILED(frame->WritePixels(
                    h, static_cast<UINT>(buffer.Stride()),
                    srcSize, const_cast<BYTE*>(buffer.Data())))) {
                return false;
            }
        } else {
            ComPtr<IWICBitmap> srcBmp;
            if (FAILED(factory->CreateBitmapFromMemory(
                    w, h, GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(buffer.Stride()),
                    srcSize, const_cast<BYTE*>(buffer.Data()), srcBmp.Put()))) {
                return false;
            }
            ComPtr<IWICFormatConverter> conv;
            if (FAILED(factory->CreateFormatConverter(conv.Put())) ||
                FAILED(conv->Initialize(srcBmp.Get(), fmt, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                return false;
            }
            if (FAILED(frame->WriteSource(conv.Get(), nullptr))) {
                return false;
            }
        }
    }

    if (FAILED(frame->Commit())) {
        return false;
    }
    if (FAILED(encoder->Commit())) {
        return false;
    }
    return true;
}

bool DecodeDibToBuffer(const uint8_t* dibBytes, size_t totalSize, PixelBuffer& outBuffer) {
    if (!dibBytes || totalSize < sizeof(BITMAPINFOHEADER)) {
        return false;
    }
    BITMAPINFOHEADER bih{};
    std::memcpy(&bih, dibBytes, sizeof(BITMAPINFOHEADER));
    if (bih.biSize < sizeof(BITMAPINFOHEADER) || totalSize < bih.biSize) {
        return false;
    }
    if (bih.biWidth <= 0 || bih.biHeight == 0) {
        return false;
    }

    const int32_t w = bih.biWidth;
    const bool topDown = (bih.biHeight < 0);
    const int64_t absH64 = topDown ? -static_cast<int64_t>(bih.biHeight) : static_cast<int64_t>(bih.biHeight);
    if (absH64 <= 0 || absH64 > static_cast<int64_t>((std::numeric_limits<int32_t>::max)())) {
        return false;
    }
    const int32_t h = static_cast<int32_t>(absH64);

    if (bih.biBitCount != 24 && bih.biBitCount != 32) {
        return false;
    }

    size_t offset = bih.biSize;
    bool hasAlphaChannel = false;
    if (bih.biSize >= sizeof(BITMAPV4HEADER)) {
        BITMAPV4HEADER b4{};
        std::memcpy(&b4, dibBytes, (std::min)(sizeof(BITMAPV4HEADER), static_cast<size_t>(bih.biSize)));
        hasAlphaChannel = (b4.bV4AlphaMask != 0);
    }
    if (bih.biCompression == BI_BITFIELDS && bih.biSize == sizeof(BITMAPINFOHEADER)) {
        offset += 3 * sizeof(DWORD);
    }
    if (bih.biClrUsed > 0) {
        offset += static_cast<size_t>(bih.biClrUsed) * sizeof(RGBQUAD);
    }

    const size_t srcStride = ((static_cast<size_t>(w) * static_cast<size_t>(bih.biBitCount) + 31ULL) / 32ULL) * 4ULL;
    const size_t neededBytes = srcStride * static_cast<size_t>(h);
    if (offset > totalSize || neededBytes > totalSize - offset) {
        return false;
    }

    PixelBuffer temp;
    if (!temp.Create(w, h)) {
        return false;
    }

    const uint8_t* pixels = dibBytes + offset;
    bool anyNonZeroAlpha = false;
    for (int32_t y = 0; y < h; ++y) {
        const int32_t srcY = topDown ? y : (h - 1 - y);
        const uint8_t* sRow = pixels + static_cast<size_t>(srcY) * srcStride;
        uint8_t* dRow = temp.RowPtr(y);
        if (bih.biBitCount == 32) {
            for (int32_t x = 0; x < w; ++x) {
                dRow[0] = sRow[0];
                dRow[1] = sRow[1];
                dRow[2] = sRow[2];
                const uint8_t a = (bih.biSize >= sizeof(BITMAPV4HEADER) && !hasAlphaChannel) ? 255 : sRow[3];
                if (a != 0) {
                    anyNonZeroAlpha = true;
                }
                dRow[3] = a;
                sRow += 4;
                dRow += 4;
            }
        } else {
            for (int32_t x = 0; x < w; ++x) {
                dRow[0] = sRow[0];
                dRow[1] = sRow[1];
                dRow[2] = sRow[2];
                dRow[3] = 255;
                sRow += 3;
                dRow += 4;
            }
            anyNonZeroAlpha = true;
        }
    }

    if (bih.biBitCount == 32 && !anyNonZeroAlpha) {
        for (int32_t y = 0; y < h; ++y) {
            uint8_t* dRow = temp.RowPtr(y);
            for (int32_t x = 0; x < w; ++x) {
                dRow[x * 4 + 3] = 255;
            }
        }
    }

    temp.ClearDirty();
    outBuffer = std::move(temp);
    return true;
}

} // namespace

ImageFormat ImageIO::DetectFormatFromExtension(const std::wstring& path) {
    const size_t slashPos = path.find_last_of(L"/\\");
    const size_t dotPos = path.find_last_of(L'.');
    if (dotPos == std::wstring::npos || (slashPos != std::wstring::npos && dotPos < slashPos)) {
        return ImageFormat::Unknown;
    }
    std::wstring ext = path.substr(dotPos);
    for (wchar_t& ch : ext) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    if (ext == L".png") {
        return ImageFormat::Png;
    }
    if (ext == L".jpg" || ext == L".jpeg" || ext == L".jpe" || ext == L".jfif") {
        return ImageFormat::Jpeg;
    }
    if (ext == L".bmp" || ext == L".dib") {
        return ImageFormat::Bmp;
    }
    if (ext == L".gif") {
        return ImageFormat::Gif;
    }
    if (ext == L".tif" || ext == L".tiff") {
        return ImageFormat::Tiff;
    }
    return ImageFormat::Unknown;
}

bool ImageIO::LoadFromFile(
    const std::wstring& path,
    PixelBuffer& outBuffer,
    std::wstring* outError) {
    if (path.empty()) {
        SetError(outError, L"Empty file path.");
        return false;
    }
    ComScope com;
    if (!com.Ok()) {
        SetError(outError, L"COM initialization failed.");
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        SetError(outError, L"Failed to create WIC imaging factory.");
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            path.c_str(),
            nullptr,
            GENERIC_READ,
            WICDecodeMetadataCacheOnDemand,
            decoder.Put())) || !decoder) {
        SetError(outError, L"Failed to open or decode image file.");
        return false;
    }
    if (!DecodeWicFrameToBuffer(factory.Get(), decoder.Get(), outBuffer)) {
        SetError(outError, L"Failed to convert image frame to 32bpp BGRA.");
        return false;
    }
    SetError(outError, L"");
    return true;
}

bool ImageIO::SaveToFile(
    const std::wstring& path,
    const PixelBuffer& buffer,
    const SaveOptions& opts,
    std::wstring* outError) {
    if (path.empty() || !buffer.IsValid()) {
        SetError(outError, L"Invalid path or pixel buffer.");
        return false;
    }
    SaveOptions effectiveOpts = opts;
    if (effectiveOpts.format == ImageFormat::Unknown) {
        effectiveOpts.format = DetectFormatFromExtension(path);
        if (effectiveOpts.format == ImageFormat::Unknown) {
            effectiveOpts.format = ImageFormat::Png;
        }
    }

    ComScope com;
    if (!com.Ok()) {
        SetError(outError, L"COM initialization failed.");
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        SetError(outError, L"Failed to create WIC imaging factory.");
        return false;
    }
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.Put())) || !stream) {
        SetError(outError, L"Failed to create WIC file stream.");
        return false;
    }
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        SetError(outError, L"Failed to open destination file for writing.");
        return false;
    }
    if (!EncodeBufferToWicStream(factory.Get(), stream.Get(), buffer, effectiveOpts)) {
        SetError(outError, L"Failed to encode image.");
        return false;
    }
    SetError(outError, L"");
    return true;
}

bool ImageIO::DecodePngFromMemory(
    const uint8_t* bytes,
    size_t size,
    PixelBuffer& outBuffer) {
    if (!bytes || size == 0 || size > static_cast<size_t>((std::numeric_limits<DWORD>::max)())) {
        return false;
    }
    ComScope com;
    if (!com.Ok()) {
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        return false;
    }
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.Put())) || !stream) {
        return false;
    }
    if (FAILED(stream->InitializeFromMemory(
            const_cast<BYTE*>(bytes),
            static_cast<DWORD>(size)))) {
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(
            stream.Get(),
            nullptr,
            WICDecodeMetadataCacheOnDemand,
            decoder.Put())) || !decoder) {
        return false;
    }
    return DecodeWicFrameToBuffer(factory.Get(), decoder.Get(), outBuffer);
}

bool ImageIO::EncodePngToMemory(
    const PixelBuffer& buffer,
    std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (!buffer.IsValid()) {
        return false;
    }
    ComScope com;
    if (!com.Ok()) {
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (!CreateWicFactory(factory)) {
        return false;
    }
    ComPtr<IStream> memStream;
    if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, memStream.Put())) || !memStream) {
        return false;
    }

    SaveOptions pngOpts;
    pngOpts.format = ImageFormat::Png;
    if (!EncodeBufferToWicStream(factory.Get(), memStream.Get(), buffer, pngOpts)) {
        return false;
    }

    HGLOBAL hMem = nullptr;
    if (FAILED(::GetHGlobalFromStream(memStream.Get(), &hMem)) || !hMem) {
        return false;
    }
    STATSTG stat{};
    if (FAILED(memStream->Stat(&stat, STATFLAG_NONAME))) {
        return false;
    }
    const size_t dataSize = static_cast<size_t>(stat.cbSize.QuadPart);
    if (dataSize == 0) {
        return false;
    }
    const void* locked = ::GlobalLock(hMem);
    if (!locked) {
        return false;
    }
    outBytes.resize(dataSize);
    std::memcpy(outBytes.data(), locked, dataSize);
    ::GlobalUnlock(hMem);
    return true;
}

bool ImageIO::LoadPngFromResource(
    HMODULE hMod,
    UINT resourceId,
    PixelBuffer& outBuffer) {
    HRSRC hRes = ::FindResourceW(hMod, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10));
    if (!hRes) {
        return false;
    }
    const DWORD resSize = ::SizeofResource(hMod, hRes);
    if (resSize == 0) {
        return false;
    }
    HGLOBAL hResData = ::LoadResource(hMod, hRes);
    if (!hResData) {
        return false;
    }
    const void* ptr = ::LockResource(hResData);
    if (!ptr) {
        return false;
    }
    return DecodePngFromMemory(static_cast<const uint8_t*>(ptr), static_cast<size_t>(resSize), outBuffer);
}

bool ImageIO::CopyToClipboard(HWND owner, const PixelBuffer& buffer) {
    if (!buffer.IsValid()) {
        return false;
    }

    std::vector<uint8_t> pngBytes;
    if (!EncodePngToMemory(buffer, pngBytes)) {
        return false;
    }

    const int32_t w = buffer.Width();
    const int32_t h = buffer.Height();
    const size_t pixelBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4ULL;
    const size_t dibBytes = sizeof(BITMAPV5HEADER) + pixelBytes;

    HGLOBAL hPng = ::GlobalAlloc(GMEM_MOVEABLE, pngBytes.size());
    HGLOBAL hDib = ::GlobalAlloc(GMEM_MOVEABLE, dibBytes);
    if (!hPng || !hDib) {
        if (hPng) ::GlobalFree(hPng);
        if (hDib) ::GlobalFree(hDib);
        return false;
    }

    if (void* pPng = ::GlobalLock(hPng)) {
        std::memcpy(pPng, pngBytes.data(), pngBytes.size());
        ::GlobalUnlock(hPng);
    } else {
        ::GlobalFree(hPng);
        ::GlobalFree(hDib);
        return false;
    }

    if (void* pDib = ::GlobalLock(hDib)) {
        BITMAPV5HEADER hdr{};
        hdr.bV5Size = sizeof(BITMAPV5HEADER);
        hdr.bV5Width = w;
        hdr.bV5Height = h; // bottom-up for maximum compatibility
        hdr.bV5Planes = 1;
        hdr.bV5BitCount = 32;
        hdr.bV5Compression = BI_BITFIELDS;
        hdr.bV5SizeImage = static_cast<DWORD>(pixelBytes);
        hdr.bV5RedMask = 0x00FF0000;
        hdr.bV5GreenMask = 0x0000FF00;
        hdr.bV5BlueMask = 0x000000FF;
        hdr.bV5AlphaMask = 0xFF000000;
        hdr.bV5CSType = LCS_sRGB;
        hdr.bV5Intent = LCS_GM_IMAGES;

        uint8_t* dst = static_cast<uint8_t*>(pDib);
        std::memcpy(dst, &hdr, sizeof(BITMAPV5HEADER));
        uint8_t* dstPixels = dst + sizeof(BITMAPV5HEADER);
        const size_t rowBytes = static_cast<size_t>(w) * 4ULL;
        for (int32_t y = 0; y < h; ++y) {
            std::memcpy(
                dstPixels + static_cast<size_t>(y) * rowBytes,
                buffer.RowPtr(h - 1 - y),
                rowBytes);
        }
        ::GlobalUnlock(hDib);
    } else {
        ::GlobalFree(hPng);
        ::GlobalFree(hDib);
        return false;
    }

    ClipboardScope clip(owner);
    if (!clip.IsOpen()) {
        ::GlobalFree(hPng);
        ::GlobalFree(hDib);
        return false;
    }

    if (!::EmptyClipboard()) {
        ::GlobalFree(hPng);
        ::GlobalFree(hDib);
        return false;
    }

    const UINT pngFmt = ::RegisterClipboardFormatW(L"PNG");
    bool okAny = false;
    if (pngFmt != 0 && ::SetClipboardData(pngFmt, hPng)) {
        hPng = nullptr;
        okAny = true;
    }
    if (::SetClipboardData(CF_DIBV5, hDib)) {
        hDib = nullptr;
        okAny = true;
    }

    if (hPng) ::GlobalFree(hPng);
    if (hDib) ::GlobalFree(hDib);
    return okAny;
}

bool ImageIO::PasteFromClipboard(HWND owner, PixelBuffer& outBuffer) {
    ClipboardScope clip(owner);
    if (!clip.IsOpen()) {
        return false;
    }

    const UINT pngFmt = ::RegisterClipboardFormatW(L"PNG");
    if (pngFmt != 0 && ::IsClipboardFormatAvailable(pngFmt)) {
        HANDLE hData = ::GetClipboardData(pngFmt);
        if (hData) {
            const size_t sz = ::GlobalSize(hData);
            const void* ptr = ::GlobalLock(hData);
            bool decoded = false;
            if (ptr && sz > 0) {
                decoded = DecodePngFromMemory(static_cast<const uint8_t*>(ptr), sz, outBuffer);
            }
            if (ptr) {
                ::GlobalUnlock(hData);
            }
            if (decoded) {
                return true;
            }
        }
    }

    for (UINT fmt : {UINT{CF_DIBV5}, UINT{CF_DIB}}) {
        if (::IsClipboardFormatAvailable(fmt)) {
            HANDLE hData = ::GetClipboardData(fmt);
            if (hData) {
                const size_t sz = ::GlobalSize(hData);
                const void* ptr = ::GlobalLock(hData);
                bool decoded = false;
                if (ptr && sz > 0) {
                    decoded = DecodeDibToBuffer(static_cast<const uint8_t*>(ptr), sz, outBuffer);
                }
                if (ptr) {
                    ::GlobalUnlock(hData);
                }
                if (decoded) {
                    return true;
                }
            }
        }
    }

    if (::IsClipboardFormatAvailable(CF_BITMAP)) {
        HBITMAP hBmp = static_cast<HBITMAP>(::GetClipboardData(CF_BITMAP));
        if (hBmp) {
            BITMAP bm{};
            if (::GetObjectW(hBmp, sizeof(BITMAP), &bm) != 0 && bm.bmWidth > 0 && bm.bmHeight > 0) {
                HDC hdc = ::GetDC(nullptr);
                if (hdc) {
                    BITMAPINFO bi{};
                    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    bi.bmiHeader.biWidth = bm.bmWidth;
                    bi.bmiHeader.biHeight = -bm.bmHeight; // top-down
                    bi.bmiHeader.biPlanes = 1;
                    bi.bmiHeader.biBitCount = 32;
                    bi.bmiHeader.biCompression = BI_RGB;

                    PixelBuffer temp;
                    if (temp.Create(bm.bmWidth, bm.bmHeight)) {
                        const int scanlines = ::GetDIBits(
                            hdc, hBmp, 0, static_cast<UINT>(bm.bmHeight),
                            temp.Data(), &bi, DIB_RGB_COLORS);
                        ::ReleaseDC(nullptr, hdc);
                        if (scanlines == bm.bmHeight) {
                            bool anyAlpha = false;
                            const size_t pxCount = static_cast<size_t>(bm.bmWidth) * static_cast<size_t>(bm.bmHeight);
                            uint8_t* p = temp.Data();
                            for (size_t i = 0; i < pxCount; ++i) {
                                if (p[i * 4 + 3] != 0) {
                                    anyAlpha = true;
                                    break;
                                }
                            }
                            if (!anyAlpha) {
                                for (size_t i = 0; i < pxCount; ++i) {
                                    p[i * 4 + 3] = 255;
                                }
                            }
                            temp.ClearDirty();
                            outBuffer = std::move(temp);
                            return true;
                        }
                    } else {
                        ::ReleaseDC(nullptr, hdc);
                    }
                }
            }
        }
    }

    return false;
}

} // namespace mypaint::core
