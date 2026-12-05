#pragma once

#include "../tools/ITool.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace mypaint::ui {

class TextRasterizerDWrite final : public tools::ITextRasterizer
{
public:
    TextRasterizerDWrite() = default;
    ~TextRasterizerDWrite() override = default;

    core::PixelBuffer Rasterize(
        const std::wstring& text,
        const std::wstring& fontFamily,
        float fontSizePt,
        bool bold,
        bool italic,
        bool underline,
        core::ColorBGRA color,
        int32_t maxWidthPx,
        int32_t maxHeightPx) override;

private:
    bool EnsureFactories();

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wicFactory;
};

} // namespace mypaint::ui
