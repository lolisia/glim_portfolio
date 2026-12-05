#include "pch.h"
#include "StatusBarEx.h"
#include "LayoutMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui {

BEGIN_MESSAGE_MAP(StatusBarEx, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
END_MESSAGE_MAP()

StatusBarEx::~StatusBarEx()
{
    DiscardDeviceResources();
}

BOOL StatusBarEx::CreateBar(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"StatusBarEx",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void StatusBarEx::SetCursorDocPos(std::optional<core::PointI> pos)
{
    if (m_cursorPos == pos)
    {
        return;
    }
    m_cursorPos = pos;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void StatusBarEx::SetSelectionRect(core::RectI bounds, bool hasSelection)
{
    if (m_hasSelection == hasSelection && m_selBounds == bounds)
    {
        return;
    }
    m_selBounds = bounds;
    m_hasSelection = hasSelection;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void StatusBarEx::SetCanvasSize(int32_t w, int32_t h)
{
    if (m_canvasW == w && m_canvasH == h)
    {
        return;
    }
    m_canvasW = w;
    m_canvasH = h;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void StatusBarEx::SetZoom(float zoom)
{
    const float clamped = (std::max)(0.125f, (std::min)(8.0f, zoom));
    if (std::fabs(m_zoom - clamped) < 1e-5f)
    {
        return;
    }
    m_zoom = clamped;
    if (m_zoomSlider.GetSafeHwnd())
    {
        m_zoomSlider.SetValue(m_zoom * 100.0f, false);
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void StatusBarEx::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    if (m_zoomSlider.GetSafeHwnd())
    {
        m_zoomSlider.SetThemeMode(mode);
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void StatusBarEx::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_textFormat.Reset();
    if (m_zoomSlider.GetSafeHwnd())
    {
        m_zoomSlider.OnDpiChanged(m_dpi);
    }
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        LayoutChildren(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

int StatusBarEx::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }

    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();

    const CRect emptyRc(0, 0, 10, 10);
    m_zoomSlider.CreateControl(this, emptyRc, kZoomSliderId, L"Zoom");
    m_zoomSlider.SetRange(12.5f, 800.0f, 2.5f);
    m_zoomSlider.SetNotches({ 12.5f, 25.0f, 50.0f, 100.0f, 200.0f, 400.0f, 800.0f }, 8.0f);
    m_zoomSlider.SetValueFormatter([](float val) -> std::wstring {
        wchar_t buf[16]{};
        if (val < 20.0f && std::fabs(val - 12.5f) < 1.0f)
        {
            std::swprintf(buf, 16, L"12.5%%");
        }
        else
        {
            std::swprintf(buf, 16, L"%d%%", static_cast<int>(std::lround(val)));
        }
        return buf;
    });
    m_zoomSlider.SetValue(m_zoom * 100.0f, false);
    m_zoomSlider.SetThemeMode(m_theme.Mode());
    m_zoomSlider.SetOnChanged([this](float val, bool /*isFinalRelease*/) {
        m_zoom = val / 100.0f;
        if (m_onZoomChanged)
        {
            m_onZoomChanged(m_zoom);
        }
    });

    return 0;
}

void StatusBarEx::OnDestroy()
{
    DiscardDeviceResources();
    m_textFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL StatusBarEx::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void StatusBarEx::OnPaint()
{
    CPaintDC dc(this);
    CRect rc;
    GetClientRect(&rc);
    if (rc.Width() <= 0 || rc.Height() <= 0)
    {
        return;
    }
    Render(rc.Width(), rc.Height());
}

void StatusBarEx::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    if (nType == SIZE_MINIMIZED || cx <= 0 || cy <= 0)
    {
        return;
    }
    if (m_renderTarget)
    {
        const HRESULT hr = m_renderTarget->Resize(D2D1::SizeU(static_cast<UINT32>(cx), static_cast<UINT32>(cy)));
        if (hr == D2DERR_RECREATE_TARGET)
        {
            DiscardDeviceResources();
        }
    }
    LayoutChildren(cx, cy);
    Invalidate(FALSE);
}

void StatusBarEx::LayoutChildren(int clientW, int clientH)
{
    if (!m_zoomSlider.GetSafeHwnd())
    {
        return;
    }
    const int sliderW = (std::min)(LayoutMetrics::ScaleDip(210, m_dpi), (std::max)(LayoutMetrics::ScaleDip(130, m_dpi), clientW / 3));
    const int padRight = LayoutMetrics::ScaleDip(8, m_dpi);
    const int top = LayoutMetrics::ScaleDip(2, m_dpi);
    const int h = (std::max)(12, clientH - top - LayoutMetrics::ScaleDip(1, m_dpi));
    const int x = (std::max)(0, clientW - padRight - sliderW);
    m_zoomSlider.MoveWindow(x, top, (std::min)(sliderW, clientW), h);
}

bool StatusBarEx::EnsureDeviceIndependentResources()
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
    if (!m_textFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(11.5f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Consolas",
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"en-us",
            m_textFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_textFormat)
        {
            m_textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool StatusBarEx::EnsureDeviceResources()
{
    if (!GetSafeHwnd() || !EnsureDeviceIndependentResources())
    {
        return false;
    }
    if (!m_renderTarget)
    {
        CRect rc;
        GetClientRect(&rc);
        const UINT32 w = static_cast<UINT32>((std::max)(1, rc.Width()));
        const UINT32 h = static_cast<UINT32>((std::max)(1, rc.Height()));
        D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
        rtProps.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        rtProps.dpiX = 96.0f;
        rtProps.dpiY = 96.0f;
        const HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(
            rtProps,
            D2D1::HwndRenderTargetProperties(m_hWnd, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_IMMEDIATELY),
            m_renderTarget.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
        m_renderTarget->SetDpi(96.0f, 96.0f);
        m_brush.Reset();
    }
    if (!m_brush)
    {
        const HRESULT hr = m_renderTarget->CreateSolidColorBrush(
            D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f),
            m_brush.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
    }
    return true;
}

void StatusBarEx::DiscardDeviceResources()
{
    m_brush.Reset();
    m_renderTarget.Reset();
}

void StatusBarEx::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    // Top 1px hairline border
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawLine(D2D1::Point2F(0.0f, 0.5f), D2D1::Point2F(w, 0.5f), m_brush.Get(), 1.0f);

    if (m_textFormat)
    {
        wchar_t cursorStr[64]{};
        if (m_cursorPos.has_value())
        {
            std::swprintf(cursorStr, 64, L"Pos: %d, %d", m_cursorPos->x, m_cursorPos->y);
        }
        else
        {
            std::swprintf(cursorStr, 64, L"Pos: --, --");
        }

        wchar_t selStr[64]{};
        if (m_hasSelection && !m_selBounds.IsEmpty())
        {
            std::swprintf(selStr, 64, L"Sel: %d x %d", m_selBounds.w, m_selBounds.h);
        }
        else
        {
            std::swprintf(selStr, 64, L"Sel: --");
        }

        wchar_t canvasStr[64]{};
        std::swprintf(canvasStr, 64, L"Canvas: %d x %d px", m_canvasW, m_canvasH);

        const int sliderW = (std::min)(LayoutMetrics::ScaleDip(210, m_dpi), (std::max)(LayoutMetrics::ScaleDip(130, m_dpi), clientW / 3));
        const int padRight = LayoutMetrics::ScaleDip(8, m_dpi);
        const float sliderLeft = static_cast<float>((std::max)(0, clientW - padRight - sliderW));
        const float padX = 12.0f * scale;
        const float maxTextRight = (std::max)(padX, sliderLeft - 8.0f * scale);

        float col1W = 140.0f * scale;
        float col2W = 140.0f * scale;
        float col3W = 190.0f * scale;
        const float colGap = 4.0f * scale;
        const float divPad = 6.0f * scale;
        const float avail = (std::max)(0.0f, maxTextRight - padX);
        const float totalCols = col1W + col2W + col3W;
        if (totalCols + colGap * 2.0f > avail)
        {
            const float targetCols = (std::max)(0.0f, avail - colGap * 2.0f);
            const float ratio = (totalCols > 0.0f) ? (targetCols / totalCols) : 0.0f;
            col1W *= ratio;
            col2W *= ratio;
            col3W *= ratio;
        }

        m_renderTarget->PushAxisAlignedClip(
            D2D1::RectF(padX, 0.0f, maxTextRight, h),
            D2D1_ANTIALIAS_MODE_ALIASED);

        auto drawCell = [&](const wchar_t* text, float x0, float cellW, bool drawDivider) {
            if (cellW <= divPad + 2.0f)
            {
                return;
            }
            m_brush->SetColor(Theme::ToD2DColorF(pal.textPrimary));
            m_renderTarget->DrawText(
                text,
                static_cast<UINT32>(wcslen(text)),
                m_textFormat.Get(),
                D2D1::RectF(x0, 1.0f, x0 + cellW - divPad, h),
                m_brush.Get(),
                D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (drawDivider)
            {
                const float dx = std::floor(x0 + cellW - divPad * 0.5f) + 0.5f;
                m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
                m_renderTarget->DrawLine(D2D1::Point2F(dx, 5.0f * scale), D2D1::Point2F(dx, h - 5.0f * scale), m_brush.Get(), 1.0f);
            }
        };

        float x = padX;
        drawCell(cursorStr, x, col1W, true);
        x += col1W + colGap;
        drawCell(selStr, x, col2W, true);
        x += col2W + colGap;
        drawCell(canvasStr, x, col3W, false);

        m_renderTarget->PopAxisAlignedClip();
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui
