#include "../pch.h"
#include "CanvasView.h"
#include "LayoutMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui {

namespace {

int ChooseRulerStep(float zoom, float dpiScale) noexcept
{
    static constexpr int kSteps[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 500, 1000, 2000, 5000 };
    const float minScreenSpacing = 56.0f * dpiScale;
    for (int step : kSteps)
    {
        if (static_cast<float>(step) * zoom >= minScreenSpacing)
        {
            return step;
        }
    }
    return 5000;
}

} // namespace

BEGIN_MESSAGE_MAP(CanvasView, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MBUTTONDOWN()
    ON_WM_MBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSEWHEEL()
    ON_WM_KEYDOWN()
    ON_WM_KEYUP()
    ON_WM_SETCURSOR()
    ON_WM_CAPTURECHANGED()
END_MESSAGE_MAP()

CanvasView::~CanvasView()
{
    DiscardDeviceResources();
}

BOOL CanvasView::CreateView(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_DBLCLKS,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"CanvasView",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void CanvasView::BindDocument(core::Document* doc, core::HistoryManager* history)
{
    if (m_strokeActive)
    {
        m_strokeActive = false;
        m_strokeBeforeBuffer = core::PixelBuffer{};
    }
    m_doc = doc;
    m_history = history;
    m_needFullUpload = true;
    m_pendingDirtyDocRect = core::RectI{};
    m_bitmapDocW = 0;
    m_bitmapDocH = 0;
    m_canvasBitmap.Reset();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateDocumentRect(core::RectI docRect)
{
    if (!m_doc)
    {
        return;
    }
    const core::RectI full{ 0, 0, m_doc->Width(), m_doc->Height() };
    const core::RectI clipped = docRect.Intersect(full);
    if (clipped.IsEmpty())
    {
        return;
    }
    m_pendingDirtyDocRect = m_pendingDirtyDocRect.Union(clipped);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateFullDocument()
{
    m_needFullUpload = true;
    m_pendingDirtyDocRect = core::RectI{};
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    m_checkerDirty = true;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_rulerTextFormat.Reset();
    m_checkerDirty = true;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetZoom(float zoom, std::optional<core::PointF> screenFocus)
{
    const float clamped = (std::max)(kMinZoom, (std::min)(kMaxZoom, zoom));
    CRect rc;
    if (GetSafeHwnd())
    {
        GetClientRect(&rc);
    }
    const int rulerPx = RulerThicknessPx();
    core::PointF focus{};
    if (screenFocus.has_value())
    {
        focus = *screenFocus;
    }
    else
    {
        focus.x = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, rc.Width() - rulerPx)) * 0.5f;
        focus.y = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, rc.Height() - rulerPx)) * 0.5f;
    }

    const core::PointF docPt = ScreenToDoc(focus);
    m_zoom = clamped;
    m_panX = focus.x - static_cast<float>(rulerPx) - docPt.x * m_zoom;
    m_panY = focus.y - static_cast<float>(rulerPx) - docPt.y * m_zoom;

    if (m_onViewportChanged)
    {
        m_onViewportChanged();
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::ZoomToFit()
{
    if (!GetSafeHwnd() || !m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }
    CRect rc;
    GetClientRect(&rc);
    const int rulerPx = RulerThicknessPx();
    const float viewW = static_cast<float>((std::max)(1, rc.Width() - rulerPx));
    const float viewH = static_cast<float>((std::max)(1, rc.Height() - rulerPx));
    const float pad = LayoutMetrics::ScaleDipF(24.0f, m_dpi);
    const float availW = (std::max)(16.0f, viewW - pad * 2.0f);
    const float availH = (std::max)(16.0f, viewH - pad * 2.0f);

    const float zx = availW / static_cast<float>(m_doc->Width());
    const float zy = availH / static_cast<float>(m_doc->Height());
    m_zoom = (std::max)(kMinZoom, (std::min)(kMaxZoom, (std::min)(zx, zy)));

    const float scaledW = static_cast<float>(m_doc->Width()) * m_zoom;
    const float scaledH = static_cast<float>(m_doc->Height()) * m_zoom;
    m_panX = (viewW - scaledW) * 0.5f;
    m_panY = (viewH - scaledH) * 0.5f;
    m_initialFitPending = false;

    if (m_onViewportChanged)
    {
        m_onViewportChanged();
    }
    Invalidate(FALSE);
}

void CanvasView::ResetZoomAndCenter()
{
    if (!GetSafeHwnd() || !m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        m_zoom = 1.0f;
        m_panX = 0.0f;
        m_panY = 0.0f;
        return;
    }
    CRect rc;
    GetClientRect(&rc);
    const int rulerPx = RulerThicknessPx();
    const float viewW = static_cast<float>((std::max)(1, rc.Width() - rulerPx));
    const float viewH = static_cast<float>((std::max)(1, rc.Height() - rulerPx));
    const float pad = LayoutMetrics::ScaleDipF(24.0f, m_dpi);

    if (static_cast<float>(m_doc->Width()) <= viewW - pad * 2.0f &&
        static_cast<float>(m_doc->Height()) <= viewH - pad * 2.0f)
    {
        m_zoom = 1.0f;
        m_panX = (viewW - static_cast<float>(m_doc->Width())) * 0.5f;
        m_panY = (viewH - static_cast<float>(m_doc->Height())) * 0.5f;
        m_initialFitPending = false;
        if (m_onViewportChanged)
        {
            m_onViewportChanged();
        }
        Invalidate(FALSE);
    }
    else
    {
        ZoomToFit();
    }
}

void CanvasView::SetShowRulers(bool show)
{
    if (m_showRulers == show)
    {
        return;
    }
    const int oldRuler = RulerThicknessPx();
    m_showRulers = show;
    const int newRuler = RulerThicknessPx();
    const float delta = static_cast<float>(oldRuler - newRuler);
    m_panX += delta;
    m_panY += delta;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetShowGridlines(bool show)
{
    if (m_showGridlines == show)
    {
        return;
    }
    m_showGridlines = show;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

core::PointF CanvasView::ScreenToDoc(core::PointF screenPt) const noexcept
{
    const float rulerPx = static_cast<float>(RulerThicknessPx());
    const float safeZoom = (m_zoom > 0.0f) ? m_zoom : 1.0f;
    return core::PointF{
        (screenPt.x - rulerPx - m_panX) / safeZoom,
        (screenPt.y - rulerPx - m_panY) / safeZoom
    };
}

core::PointF CanvasView::DocToScreen(core::PointF docPt) const noexcept
{
    const float rulerPx = static_cast<float>(RulerThicknessPx());
    return core::PointF{
        rulerPx + m_panX + docPt.x * m_zoom,
        rulerPx + m_panY + docPt.y * m_zoom
    };
}

int CanvasView::RulerThicknessPx() const noexcept
{
    if (!m_showRulers)
    {
        return 0;
    }
    return LayoutMetrics::ScaleDip(LayoutMetrics::rulerThicknessDip, m_dpi);
}

int CanvasView::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }
    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();
    return 0;
}

void CanvasView::OnDestroy()
{
    DiscardDeviceResources();
    m_rulerTextFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL CanvasView::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void CanvasView::OnPaint()
{
    CPaintDC dc(this);
    CRect rc;
    GetClientRect(&rc);
    if (rc.Width() <= 0 || rc.Height() <= 0)
    {
        return;
    }
    RenderScene(rc.Width(), rc.Height());
}

void CanvasView::OnSize(UINT nType, int cx, int cy)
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
    if (m_initialFitPending && m_doc && m_doc->Width() > 0 && m_doc->Height() > 0)
    {
        ResetZoomAndCenter();
    }
    Invalidate(FALSE);
}

void CanvasView::OnLButtonDown(UINT nFlags, CPoint point)
{
    SetFocus();
    const bool spaceHeld = m_spaceDown || ((::GetKeyState(VK_SPACE) & 0x8000) != 0);
    if (spaceHeld)
    {
        BeginPan(point);
        return;
    }
    (void)nFlags;
    BeginSmokeStroke(point);
}

void CanvasView::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (m_panning)
    {
        EndPan();
        return;
    }
    if (m_strokeActive)
    {
        ContinueSmokeStroke(point);
        EndSmokeStroke();
    }
}

void CanvasView::OnMButtonDown(UINT /*nFlags*/, CPoint point)
{
    SetFocus();
    BeginPan(point);
}

void CanvasView::OnMButtonUp(UINT /*nFlags*/, CPoint /*point*/)
{
    if (m_panning)
    {
        EndPan();
    }
}

void CanvasView::OnMouseMove(UINT /*nFlags*/, CPoint point)
{
    if (m_panning)
    {
        UpdatePan(point);
        return;
    }
    if (m_strokeActive)
    {
        ContinueSmokeStroke(point);
    }
}

BOOL CanvasView::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
    const bool ctrlHeld = ((nFlags & MK_CONTROL) != 0) || ((::GetKeyState(VK_CONTROL) & 0x8000) != 0);
    if (ctrlHeld)
    {
        CPoint clientPt = pt;
        ScreenToClient(&clientPt);
        const float factor = (zDelta > 0) ? 1.15f : (1.0f / 1.15f);
        SetZoom(m_zoom * factor, core::PointF{ static_cast<float>(clientPt.x), static_cast<float>(clientPt.y) });
        return TRUE;
    }

    const float scrollStep = LayoutMetrics::ScaleDipF(48.0f, m_dpi) * (static_cast<float>(zDelta) / static_cast<float>(WHEEL_DELTA));
    const bool shiftHeld = ((nFlags & MK_SHIFT) != 0) || ((::GetKeyState(VK_SHIFT) & 0x8000) != 0);
    if (shiftHeld)
    {
        m_panX += scrollStep;
    }
    else
    {
        m_panY += scrollStep;
    }
    Invalidate(FALSE);
    return TRUE;
}

void CanvasView::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (nChar == VK_SPACE)
    {
        m_spaceDown = true;
        ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
    }
    CWnd::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CanvasView::OnKeyUp(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (nChar == VK_SPACE)
    {
        m_spaceDown = false;
        if (!m_panning)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
        }
    }
    CWnd::OnKeyUp(nChar, nRepCnt, nFlags);
}

BOOL CanvasView::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (nHitTest == HTCLIENT)
    {
        const bool spaceHeld = m_spaceDown || ((::GetKeyState(VK_SPACE) & 0x8000) != 0);
        if (m_panning || spaceHeld)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
            return TRUE;
        }
        ::SetCursor(::LoadCursor(nullptr, IDC_CROSS));
        return TRUE;
    }
    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void CanvasView::OnCaptureChanged(CWnd* pWnd)
{
    if (m_panning)
    {
        m_panning = false;
    }
    if (m_strokeActive)
    {
        EndSmokeStroke();
    }
    CWnd::OnCaptureChanged(pWnd);
}

bool CanvasView::EnsureDeviceIndependentResources()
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
    return true;
}

bool CanvasView::EnsureRulerTextFormat()
{
    if (m_rulerTextFormat)
    {
        return true;
    }
    if (!EnsureDeviceIndependentResources())
    {
        return false;
    }
    const float fontSize = LayoutMetrics::ScaleDipF(10.0f, m_dpi);
    const HRESULT hr = m_dwriteFactory->CreateTextFormat(
        L"Consolas",
        nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        fontSize,
        L"en-us",
        m_rulerTextFormat.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }
    m_rulerTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

bool CanvasView::EnsureDeviceResources()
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

        const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
            D2D1::HwndRenderTargetProperties(m_hWnd, D2D1::SizeU(w, h));

        const HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(
            rtProps,
            hwndProps,
            m_renderTarget.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
        m_renderTarget->SetDpi(96.0f, 96.0f);
        m_solidBrush.Reset();
        m_canvasBitmap.Reset();
        m_checkerBitmap.Reset();
        m_checkerBrush.Reset();
        m_checkerDirty = true;
        m_needFullUpload = true;
    }

    if (!m_solidBrush)
    {
        const HRESULT hr = m_renderTarget->CreateSolidColorBrush(
            D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f),
            m_solidBrush.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
    }
    return true;
}

void CanvasView::DiscardDeviceResources()
{
    m_checkerBrush.Reset();
    m_checkerBitmap.Reset();
    m_canvasBitmap.Reset();
    m_solidBrush.Reset();
    m_renderTarget.Reset();
    m_checkerDirty = true;
    m_needFullUpload = true;
}

bool CanvasView::EnsureCheckerBrush()
{
    if (!m_renderTarget)
    {
        return false;
    }
    if (!m_checkerDirty && m_checkerBrush)
    {
        return true;
    }

    const int cell = (std::max)(4, LayoutMetrics::ScaleDip(8, m_dpi));
    const int tile = cell * 2;
    std::vector<uint8_t> pixels(static_cast<size_t>(tile) * static_cast<size_t>(tile) * 4ULL, 0);

    const ThemePalette& pal = m_theme.Palette();
    const uint32_t lightBgra = Theme::ToColorBGRA(pal.checkerLight, 255);
    const uint32_t darkBgra = Theme::ToColorBGRA(pal.checkerDark, 255);

    for (int y = 0; y < tile; ++y)
    {
        for (int x = 0; x < tile; ++x)
        {
            const bool isLight = ((x < cell) == (y < cell));
            const uint32_t c = isLight ? lightBgra : darkBgra;
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(tile) + static_cast<size_t>(x)) * 4ULL;
            pixels[idx + 0] = static_cast<uint8_t>(c & 0xFFu);
            pixels[idx + 1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
            pixels[idx + 2] = static_cast<uint8_t>((c >> 16) & 0xFFu);
            pixels[idx + 3] = 255;
        }
    }

    m_checkerBitmap.Reset();
    m_checkerBrush.Reset();

    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);

    HRESULT hr = m_renderTarget->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(tile), static_cast<UINT32>(tile)),
        pixels.data(),
        static_cast<UINT32>(tile * 4),
        bmpProps,
        m_checkerBitmap.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }

    const D2D1_BITMAP_BRUSH_PROPERTIES brushProps = D2D1::BitmapBrushProperties(
        D2D1_EXTEND_MODE_WRAP,
        D2D1_EXTEND_MODE_WRAP,
        D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);

    hr = m_renderTarget->CreateBitmapBrush(
        m_checkerBitmap.Get(),
        brushProps,
        m_checkerBrush.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }

    m_checkerDirty = false;
    return true;
}

void CanvasView::SyncCanvasBitmap()
{
    if (!m_renderTarget || !m_doc)
    {
        return;
    }
    const int32_t docW = m_doc->Width();
    const int32_t docH = m_doc->Height();
    if (docW <= 0 || docH <= 0)
    {
        m_canvasBitmap.Reset();
        m_bitmapDocW = 0;
        m_bitmapDocH = 0;
        return;
    }

    if (!m_canvasBitmap || m_bitmapDocW != docW || m_bitmapDocH != docH)
    {
        m_canvasBitmap.Reset();
        const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f,
            96.0f);

        const HRESULT hr = m_renderTarget->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(docW), static_cast<UINT32>(docH)),
            nullptr,
            0,
            bmpProps,
            m_canvasBitmap.GetAddressOf());
        if (FAILED(hr))
        {
            return;
        }
        m_bitmapDocW = docW;
        m_bitmapDocH = docH;
        m_needFullUpload = true;
    }

    if (m_needFullUpload)
    {
        m_doc->Composite(std::nullopt);
        const uint8_t* data = m_doc->PremultipliedCompositeData();
        if (data)
        {
            m_canvasBitmap->CopyFromMemory(nullptr, data, static_cast<UINT32>(docW * 4));
        }
        m_needFullUpload = false;
        m_pendingDirtyDocRect = core::RectI{};
    }
    else if (!m_pendingDirtyDocRect.IsEmpty())
    {
        const core::RectI full{ 0, 0, docW, docH };
        const core::RectI clipped = m_pendingDirtyDocRect.Intersect(full);
        if (!clipped.IsEmpty())
        {
            m_doc->Composite(clipped);
            const uint8_t* base = m_doc->PremultipliedCompositeData();
            if (base)
            {
                const uint8_t* srcPtr = base +
                    (static_cast<size_t>(clipped.y) * static_cast<size_t>(docW) + static_cast<size_t>(clipped.x)) * 4ULL;
                const D2D1_RECT_U d2dRect = D2D1::RectU(
                    static_cast<UINT32>(clipped.x),
                    static_cast<UINT32>(clipped.y),
                    static_cast<UINT32>(clipped.Right()),
                    static_cast<UINT32>(clipped.Bottom()));
                m_canvasBitmap->CopyFromMemory(&d2dRect, srcPtr, static_cast<UINT32>(docW * 4));
            }
        }
        m_pendingDirtyDocRect = core::RectI{};
    }
}

void CanvasView::RenderScene(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    SyncCanvasBitmap();
    EnsureCheckerBrush();
    EnsureRulerTextFormat();

    const ThemePalette& pal = m_theme.Palette();
    const int rulerPx = RulerThicknessPx();

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.workspaceBg));

    const D2D1_RECT_F viewportClip = D2D1::RectF(
        static_cast<float>(rulerPx),
        static_cast<float>(rulerPx),
        static_cast<float>(clientW),
        static_cast<float>(clientH));
    m_renderTarget->PushAxisAlignedClip(viewportClip, D2D1_ANTIALIAS_MODE_ALIASED);

    DrawCheckerboardAndCanvas(clientW, clientH, rulerPx);
    DrawGridlines(clientW, clientH, rulerPx);

    m_renderTarget->PopAxisAlignedClip();

    if (m_showRulers && rulerPx > 0)
    {
        DrawRulers(clientW, clientH, rulerPx);
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

void CanvasView::DrawCheckerboardAndCanvas(int /*clientW*/, int /*clientH*/, int /*rulerPx*/)
{
    if (!m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }

    const core::PointF topLeft = DocToScreen(core::PointF{ 0.0f, 0.0f });
    const core::PointF bottomRight = DocToScreen(core::PointF{
        static_cast<float>(m_doc->Width()),
        static_cast<float>(m_doc->Height()) });
    const D2D1_RECT_F destRect = D2D1::RectF(topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);

    if (m_checkerBrush)
    {
        m_checkerBrush->SetTransform(D2D1::Matrix3x2F::Translation(topLeft.x, topLeft.y));
        m_renderTarget->FillRectangle(destRect, m_checkerBrush.Get());
    }

    if (m_canvasBitmap)
    {
        const D2D1_BITMAP_INTERPOLATION_MODE interp = (m_zoom >= 2.0f)
            ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
        m_renderTarget->DrawBitmap(m_canvasBitmap.Get(), destRect, 1.0f, interp);
    }

    const ThemePalette& pal = m_theme.Palette();
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    const D2D1_RECT_F borderRect = D2D1::RectF(
        std::floor(destRect.left) - 0.5f,
        std::floor(destRect.top) - 0.5f,
        std::ceil(destRect.right) + 0.5f,
        std::ceil(destRect.bottom) + 0.5f);
    m_renderTarget->DrawRectangle(borderRect, m_solidBrush.Get(), 1.0f);
}

void CanvasView::DrawGridlines(int clientW, int clientH, int rulerPx)
{
    if (!m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }

    const bool drawPixelGrid = (m_zoom >= 4.0f) || (m_showGridlines && m_zoom >= 2.0f);
    const bool drawCoarseGrid = m_showGridlines && !drawPixelGrid;
    if (!drawPixelGrid && !drawCoarseGrid)
    {
        return;
    }

    int step = 1;
    if (drawCoarseGrid)
    {
        if (10.0f * m_zoom >= 8.0f)
        {
            step = 10;
        }
        else if (50.0f * m_zoom >= 8.0f)
        {
            step = 50;
        }
        else
        {
            step = 100;
        }
    }

    const core::PointF viewDocTL = ScreenToDoc(core::PointF{ static_cast<float>(rulerPx), static_cast<float>(rulerPx) });
    const core::PointF viewDocBR = ScreenToDoc(core::PointF{ static_cast<float>(clientW), static_cast<float>(clientH) });

    const int32_t minX = (std::max)(0, static_cast<int32_t>(std::floor(viewDocTL.x)));
    const int32_t maxX = (std::min)(m_doc->Width(), static_cast<int32_t>(std::ceil(viewDocBR.x)));
    const int32_t minY = (std::max)(0, static_cast<int32_t>(std::floor(viewDocTL.y)));
    const int32_t maxY = (std::min)(m_doc->Height(), static_cast<int32_t>(std::ceil(viewDocBR.y)));

    if (minX >= maxX || minY >= maxY)
    {
        return;
    }

    const core::PointF canvasTL = DocToScreen(core::PointF{ 0.0f, 0.0f });
    const core::PointF canvasBR = DocToScreen(core::PointF{
        static_cast<float>(m_doc->Width()),
        static_cast<float>(m_doc->Height()) });

    const float lineLeft = (std::max)(static_cast<float>(rulerPx), canvasTL.x);
    const float lineRight = (std::min)(static_cast<float>(clientW), canvasBR.x);
    const float lineTop = (std::max)(static_cast<float>(rulerPx), canvasTL.y);
    const float lineBottom = (std::min)(static_cast<float>(clientH), canvasBR.y);

    const ThemePalette& pal = m_theme.Palette();
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.textSecondary, 0.28f));

    const int32_t startX = ((minX + step - 1) / step) * step;
    for (int32_t x = startX; x <= maxX; x += step)
    {
        if (x == 0 || x == m_doc->Width())
        {
            continue;
        }
        const float sx = std::floor(DocToScreen(core::PointF{ static_cast<float>(x), 0.0f }).x) + 0.5f;
        m_renderTarget->DrawLine(D2D1::Point2F(sx, lineTop), D2D1::Point2F(sx, lineBottom), m_solidBrush.Get(), 1.0f);
    }

    const int32_t startY = ((minY + step - 1) / step) * step;
    for (int32_t y = startY; y <= maxY; y += step)
    {
        if (y == 0 || y == m_doc->Height())
        {
            continue;
        }
        const float sy = std::floor(DocToScreen(core::PointF{ 0.0f, static_cast<float>(y) }).y) + 0.5f;
        m_renderTarget->DrawLine(D2D1::Point2F(lineLeft, sy), D2D1::Point2F(lineRight, sy), m_solidBrush.Get(), 1.0f);
    }
}

void CanvasView::DrawRulers(int clientW, int clientH, int rulerPx)
{
    const ThemePalette& pal = m_theme.Palette();
    const float fRuler = static_cast<float>(rulerPx);
    const float fW = static_cast<float>(clientW);
    const float fH = static_cast<float>(clientH);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.panelSurface));
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, 0.0f, fW, fRuler), m_solidBrush.Get());
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, fRuler, fRuler, fH), m_solidBrush.Get());

    const int step = ChooseRulerStep(m_zoom, dpiScale);
    const int subDiv = (step >= 10) ? 5 : 2;
    const float subStep = static_cast<float>(step) / static_cast<float>(subDiv);

    const core::PointF docTL = ScreenToDoc(core::PointF{ fRuler, fRuler });
    const core::PointF docBR = ScreenToDoc(core::PointF{ fW, fH });

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.textSecondary));

    // Horizontal ruler ticks & labels
    {
        m_renderTarget->PushAxisAlignedClip(D2D1::RectF(fRuler, 0.0f, fW, fRuler), D2D1_ANTIALIAS_MODE_ALIASED);
        const int firstMajor = static_cast<int>(std::floor(docTL.x / static_cast<float>(step))) * step;
        const int lastMajor = static_cast<int>(std::ceil(docBR.x / static_cast<float>(step))) * step;
        for (int maj = firstMajor; maj <= lastMajor; maj += step)
        {
            const float sx = std::floor(DocToScreen(core::PointF{ static_cast<float>(maj), 0.0f }).x) + 0.5f;
            m_renderTarget->DrawLine(D2D1::Point2F(sx, fRuler * 0.40f), D2D1::Point2F(sx, fRuler), m_solidBrush.Get(), 1.0f);

            if (m_rulerTextFormat)
            {
                wchar_t label[32]{};
                std::swprintf(label, 32, L"%d", maj);
                const D2D1_RECT_F textRc = D2D1::RectF(
                    sx + 3.0f * dpiScale,
                    1.0f * dpiScale,
                    sx + 54.0f * dpiScale,
                    fRuler * 0.85f);
                m_renderTarget->DrawText(
                    label,
                    static_cast<UINT32>(wcslen(label)),
                    m_rulerTextFormat.Get(),
                    textRc,
                    m_solidBrush.Get());
            }

            for (int s = 1; s < subDiv; ++s)
            {
                const float subDoc = static_cast<float>(maj) + subStep * static_cast<float>(s);
                const float subSx = std::floor(DocToScreen(core::PointF{ subDoc, 0.0f }).x) + 0.5f;
                m_renderTarget->DrawLine(D2D1::Point2F(subSx, fRuler * 0.72f), D2D1::Point2F(subSx, fRuler), m_solidBrush.Get(), 1.0f);
            }
        }
        m_renderTarget->PopAxisAlignedClip();
    }

    // Vertical ruler ticks & labels
    {
        m_renderTarget->PushAxisAlignedClip(D2D1::RectF(0.0f, fRuler, fRuler, fH), D2D1_ANTIALIAS_MODE_ALIASED);
        const int firstMajor = static_cast<int>(std::floor(docTL.y / static_cast<float>(step))) * step;
        const int lastMajor = static_cast<int>(std::ceil(docBR.y / static_cast<float>(step))) * step;
        for (int maj = firstMajor; maj <= lastMajor; maj += step)
        {
            const float sy = std::floor(DocToScreen(core::PointF{ 0.0f, static_cast<float>(maj) }).y) + 0.5f;
            m_renderTarget->DrawLine(D2D1::Point2F(fRuler * 0.40f, sy), D2D1::Point2F(fRuler, sy), m_solidBrush.Get(), 1.0f);

            if (m_rulerTextFormat)
            {
                wchar_t label[32]{};
                std::swprintf(label, 32, L"%d", maj);
                const float anchorX = 1.0f * dpiScale;
                m_renderTarget->SetTransform(D2D1::Matrix3x2F::Rotation(-90.0f, D2D1::Point2F(anchorX, sy)));
                const D2D1_RECT_F textRc = D2D1::RectF(
                    anchorX - 54.0f * dpiScale,
                    sy,
                    anchorX - 3.0f * dpiScale,
                    sy + fRuler * 0.85f);
                m_renderTarget->DrawText(
                    label,
                    static_cast<UINT32>(wcslen(label)),
                    m_rulerTextFormat.Get(),
                    textRc,
                    m_solidBrush.Get());
                m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
            }

            for (int s = 1; s < subDiv; ++s)
            {
                const float subDoc = static_cast<float>(maj) + subStep * static_cast<float>(s);
                const float subSy = std::floor(DocToScreen(core::PointF{ 0.0f, subDoc }).y) + 0.5f;
                m_renderTarget->DrawLine(D2D1::Point2F(fRuler * 0.72f, subSy), D2D1::Point2F(fRuler, subSy), m_solidBrush.Get(), 1.0f);
            }
        }
        m_renderTarget->PopAxisAlignedClip();
    }

    // Corner box & hairline borders
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.panelSurface));
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, 0.0f, fRuler, fRuler), m_solidBrush.Get());

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    const float borderPos = fRuler - 0.5f;
    m_renderTarget->DrawLine(D2D1::Point2F(0.0f, borderPos), D2D1::Point2F(fW, borderPos), m_solidBrush.Get(), 1.0f);
    m_renderTarget->DrawLine(D2D1::Point2F(borderPos, 0.0f), D2D1::Point2F(borderPos, fH), m_solidBrush.Get(), 1.0f);
}

void CanvasView::BeginPan(CPoint pt)
{
    m_panning = true;
    m_panLastPt = pt;
    SetCapture();
    ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
}

void CanvasView::UpdatePan(CPoint pt)
{
    const int dx = pt.x - m_panLastPt.x;
    const int dy = pt.y - m_panLastPt.y;
    m_panLastPt = pt;
    if (dx != 0 || dy != 0)
    {
        m_panX += static_cast<float>(dx);
        m_panY += static_cast<float>(dy);
        Invalidate(FALSE);
    }
}

void CanvasView::EndPan()
{
    m_panning = false;
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }
    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
}

void CanvasView::BeginSmokeStroke(CPoint pt)
{
    if (!m_doc)
    {
        return;
    }
    core::Layer* layer = m_doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid())
    {
        return;
    }

    m_strokeBeforeBuffer = layer->buffer;
    m_strokeActive = true;
    m_strokeDirtyRect = core::RectI{};
    m_strokeLastDocPt = ScreenToDoc(core::PointF{ static_cast<float>(pt.x), static_cast<float>(pt.y) });
    SetCapture();

    const int32_t ix = static_cast<int32_t>(std::floor(m_strokeLastDocPt.x));
    const int32_t iy = static_cast<int32_t>(std::floor(m_strokeLastDocPt.y));
    core::RectI dabDirty{};
    StampSmokeDab(layer->buffer, ix, iy, 2, core::ColorBGRA{ 33, 29, 26, 255 }, dabDirty);
    m_strokeDirtyRect = m_strokeDirtyRect.Union(dabDirty);
    if (!dabDirty.IsEmpty())
    {
        m_doc->SetModified(true);
        InvalidateDocumentRect(dabDirty);
        if (m_onDocumentChanged)
        {
            m_onDocumentChanged();
        }
    }
}

void CanvasView::ContinueSmokeStroke(CPoint pt)
{
    if (!m_strokeActive || !m_doc)
    {
        return;
    }
    core::Layer* layer = m_doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid())
    {
        return;
    }

    const core::PointF curDoc = ScreenToDoc(core::PointF{ static_cast<float>(pt.x), static_cast<float>(pt.y) });
    const float dx = curDoc.x - m_strokeLastDocPt.x;
    const float dy = curDoc.y - m_strokeLastDocPt.y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    const int steps = (std::max)(1, static_cast<int>(std::ceil(dist)));

    core::RectI segDirty{};
    for (int i = 0; i <= steps; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int32_t px = static_cast<int32_t>(std::floor(m_strokeLastDocPt.x + dx * t));
        const int32_t py = static_cast<int32_t>(std::floor(m_strokeLastDocPt.y + dy * t));
        StampSmokeDab(layer->buffer, px, py, 2, core::ColorBGRA{ 33, 29, 26, 255 }, segDirty);
    }
    m_strokeLastDocPt = curDoc;
    m_strokeDirtyRect = m_strokeDirtyRect.Union(segDirty);
    if (!segDirty.IsEmpty())
    {
        m_doc->SetModified(true);
        InvalidateDocumentRect(segDirty);
        if (m_onDocumentChanged)
        {
            m_onDocumentChanged();
        }
    }
}

void CanvasView::EndSmokeStroke()
{
    if (!m_strokeActive)
    {
        return;
    }
    m_strokeActive = false;
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }

    if (m_doc && m_history && !m_strokeDirtyRect.IsEmpty())
    {
        core::Layer* layer = m_doc->ActiveLayer();
        if (layer && layer->buffer.IsValid() && m_strokeBeforeBuffer.IsValid())
        {
            const core::RectI full{ 0, 0, m_doc->Width(), m_doc->Height() };
            const core::RectI rect = m_strokeDirtyRect.Intersect(full);
            if (!rect.IsEmpty())
            {
                core::PixelBuffer beforeSlice = m_strokeBeforeBuffer.CopyRegion(rect);
                core::PixelBuffer afterSlice = layer->buffer.CopyRegion(rect);
                m_history->Push(std::make_unique<core::PixelTileDeltaCommand>(
                    layer->id,
                    rect,
                    std::move(beforeSlice),
                    std::move(afterSlice),
                    L"Brush Stroke"));
            }
        }
    }
    m_strokeBeforeBuffer = core::PixelBuffer{};
    m_strokeDirtyRect = core::RectI{};
}

void CanvasView::StampSmokeDab(
    core::PixelBuffer& buf,
    int32_t cx,
    int32_t cy,
    int32_t radius,
    core::ColorBGRA color,
    core::RectI& outDirty)
{
    const int32_t r2 = radius * radius;
    const int32_t minX = (std::max)(0, cx - radius);
    const int32_t maxX = (std::min)(buf.Width() - 1, cx + radius);
    const int32_t minY = (std::max)(0, cy - radius);
    const int32_t maxY = (std::min)(buf.Height() - 1, cy + radius);

    if (minX > maxX || minY > maxY)
    {
        return;
    }

    for (int32_t y = minY; y <= maxY; ++y)
    {
        const int32_t dy = y - cy;
        for (int32_t x = minX; x <= maxX; ++x)
        {
            const int32_t dx = x - cx;
            if (dx * dx + dy * dy <= r2)
            {
                buf.BlendPixel(x, y, color, 1.0f, core::BlendMode::Normal);
            }
        }
    }

    const core::RectI touched{ minX, minY, maxX - minX + 1, maxY - minY + 1 };
    outDirty = outDirty.Union(touched);
}

} // namespace mypaint::ui
