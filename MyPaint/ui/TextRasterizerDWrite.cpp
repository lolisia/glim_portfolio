#include "pch.h"
#include "TextRasterizerDWrite.h"

#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui {

bool TextRasterizerDWrite::EnsureFactories()
{
    if (!m_d2dFactory)
    {
        const HRESULT hr = ::D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory),
            nullptr,
            reinterpret_cast<void**>(m_d2dFactory.GetAddressOf()));
        if (FAILED(hr))
        {
            return false;
        }
    }

    if (!m_dwriteFactory)
    {
        const HRESULT hr = ::DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf()));
        if (FAILED(hr))
        {
            return false;
        }
    }

    if (!m_wicFactory)
    {
        const HRESULT hr = ::CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(m_wicFactory.GetAddressOf()));
        if (FAILED(hr))
        {
            return false;
        }
    }

    return true;
}

core::PixelBuffer TextRasterizerDWrite::Rasterize(
    const std::wstring& text,
    const std::wstring& fontFamily,
    float fontSizePt,
    bool bold,
    bool italic,
    bool underline,
    core::ColorBGRA color,
    int32_t maxWidthPx,
    int32_t maxHeightPx)
{
    if (text.empty() || maxWidthPx <= 0 || maxHeightPx <= 0)
    {
        return core::PixelBuffer{};
    }
    if (!EnsureFactories())
    {
        return core::PixelBuffer{};
    }

    int32_t w = (std::max)(1, (std::min)(maxWidthPx, 8192));
    int32_t h = (std::max)(1, (std::min)(maxHeightPx, 8192));
    const float dipSize = (std::max)(4.0f, fontSizePt) * (96.0f / 72.0f);
    const wchar_t* family = fontFamily.empty() ? L"Segoe UI" : fontFamily.c_str();

    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat;
    HRESULT hr = m_dwriteFactory->CreateTextFormat(
        family,
        nullptr,
        bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        dipSize,
        L"",
        textFormat.GetAddressOf());
    if (FAILED(hr) || !textFormat)
    {
        return core::PixelBuffer{};
    }

    textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);

    Microsoft::WRL::ComPtr<IDWriteTextLayout> textLayout;
    hr = m_dwriteFactory->CreateTextLayout(
        text.c_str(),
        static_cast<UINT32>(text.size()),
        textFormat.Get(),
        static_cast<float>(w),
        static_cast<float>(h),
        textLayout.GetAddressOf());
    if (FAILED(hr) || !textLayout)
    {
        return core::PixelBuffer{};
    }

    if (underline)
    {
        const DWRITE_TEXT_RANGE fullRange{ 0u, static_cast<UINT32>(text.size()) };
        textLayout->SetUnderline(TRUE, fullRange);
    }

    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(textLayout->GetMetrics(&metrics)))
    {
        const int32_t neededW = (std::min)(8192, static_cast<int32_t>(std::ceil(metrics.width)));
        if (neededW > w)
        {
            w = neededW;
            textLayout->SetMaxWidth(static_cast<float>(w));
            textLayout->GetMetrics(&metrics);
        }
        const int32_t neededH = (std::min)(8192, static_cast<int32_t>(std::ceil(metrics.height)));
        if (neededH > h)
        {
            h = neededH;
            textLayout->SetMaxHeight(static_cast<float>(h));
        }
    }

    Microsoft::WRL::ComPtr<IWICBitmap> wicBitmap;
    hr = m_wicFactory->CreateBitmap(
        static_cast<UINT>(w),
        static_cast<UINT>(h),
        GUID_WICPixelFormat32bppPBGRA,
        WICBitmapCacheOnLoad,
        wicBitmap.GetAddressOf());
    if (FAILED(hr) || !wicBitmap)
    {
        return core::PixelBuffer{};
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);

    Microsoft::WRL::ComPtr<ID2D1RenderTarget> renderTarget;
    hr = m_d2dFactory->CreateWicBitmapRenderTarget(
        wicBitmap.Get(),
        rtProps,
        renderTarget.GetAddressOf());
    if (FAILED(hr) || !renderTarget)
    {
        return core::PixelBuffer{};
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    hr = renderTarget->CreateSolidColorBrush(
        D2D1::ColorF(
            static_cast<float>(color.r) / 255.0f,
            static_cast<float>(color.g) / 255.0f,
            static_cast<float>(color.b) / 255.0f,
            static_cast<float>(color.a) / 255.0f),
        brush.GetAddressOf());
    if (FAILED(hr) || !brush)
    {
        return core::PixelBuffer{};
    }

    renderTarget->BeginDraw();
    renderTarget->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    renderTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    renderTarget->DrawTextLayout(
        D2D1::Point2F(0.0f, 0.0f),
        textLayout.Get(),
        brush.Get(),
        D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    hr = renderTarget->EndDraw();
    if (FAILED(hr))
    {
        return core::PixelBuffer{};
    }

    WICRect lockRect{ 0, 0, static_cast<INT>(w), static_cast<INT>(h) };
    Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
    hr = wicBitmap->Lock(&lockRect, WICBitmapLockRead, lock.GetAddressOf());
    if (FAILED(hr) || !lock)
    {
        return core::PixelBuffer{};
    }

    UINT bufSize = 0;
    WICInProcPointer dataPtr = nullptr;
    UINT stride = 0;
    hr = lock->GetDataPointer(&bufSize, &dataPtr);
    if (FAILED(hr) || !dataPtr)
    {
        return core::PixelBuffer{};
    }
    hr = lock->GetStride(&stride);
    if (FAILED(hr) || stride < static_cast<UINT>(w * 4))
    {
        return core::PixelBuffer{};
    }

    core::PixelBuffer out;
    if (!out.Create(w, h, core::ColorBGRA{ 0, 0, 0, 0 }))
    {
        return core::PixelBuffer{};
    }

    core::PixelBuffer::PremultipliedToStraight(dataPtr, static_cast<int32_t>(stride), out);
    out.ClearDirty();
    return out;
}

} // namespace mypaint::ui
