#pragma once

#include "PixelBuffer.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#if !defined(_WINDEF_)
struct HWND__;
typedef HWND__* HWND;
struct HINSTANCE__;
typedef HINSTANCE__* HINSTANCE;
typedef HINSTANCE HMODULE;
typedef unsigned int UINT;
#endif

namespace mypaint::core {

enum class ImageFormat { Unknown, Png, Jpeg, Bmp, Gif, Tiff };

struct SaveOptions {
    ImageFormat format = ImageFormat::Png;
    int jpegQuality = 90;
};

class ImageIO {
public:
    static ImageFormat DetectFormatFromExtension(const std::wstring& path);

    static bool LoadFromFile(
        const std::wstring& path,
        PixelBuffer& outBuffer,
        std::wstring* outError = nullptr);

    static bool SaveToFile(
        const std::wstring& path,
        const PixelBuffer& buffer,
        const SaveOptions& opts,
        std::wstring* outError = nullptr);

    static bool DecodePngFromMemory(
        const uint8_t* bytes,
        size_t size,
        PixelBuffer& outBuffer);

    static bool EncodePngToMemory(
        const PixelBuffer& buffer,
        std::vector<uint8_t>& outBytes);

    static bool LoadPngFromResource(
        HMODULE hMod,
        UINT resourceId,
        PixelBuffer& outBuffer);

    static bool CopyToClipboard(HWND owner, const PixelBuffer& buffer);
    static bool PasteFromClipboard(HWND owner, PixelBuffer& outBuffer);
};

} // namespace mypaint::core
