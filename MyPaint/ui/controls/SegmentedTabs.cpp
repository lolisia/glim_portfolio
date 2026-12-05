#include "pch.h"
#include "SegmentedTabs.h"
#include "ControlMath.h"
#include "../LayoutMetrics.h"

#include <algorithm>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui::controls {

BEGIN_MESSAGE_MAP(SegmentedTabs, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_TIMER()
END_MESSAGE_MAP()

SegmentedTabs::~SegmentedTabs()
{
    DiscardDeviceResources();
}

BOOL SegmentedTabs::CreateControl(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_HAND),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"SegmentedTabs",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void SegmentedTabs::SetItems(std::vector<std::wstring> items)
{
    m_items = std::move(items);
    if (m_items.empty())
    {
        m_selectedIndex = 0;
        m_fromIndex = 0;
    }
    else if (m_selectedIndex >= m_items.size())
    {
        m_selectedIndex = 0;
        m_fromIndex = 0;
    }
    m_animProgress = 1.0f;
    m_animating = false;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void SegmentedTabs::SetSelectedIndex(size_t index, bool animate, bool notify)
{
    if (m_items.empty())
    {
        return;
    }
    const size_t clamped = (std::min)(index, m_items.size() - 1);
    const bool changed = (clamped != m_selectedIndex);
    if (changed && animate && GetSafeHwnd() && IsClientAreaAnimationEnabled())
    {
        m_fromIndex = m_selectedIndex;
        m_selectedIndex = clamped;
        m_animProgress = 0.0f;
        m_animStartMs = ::GetTickCount64();
        m_animating = true;
        SetTimer(kAnimTimerId, 16, nullptr);
    }
    else
    {
        if (m_animating && GetSafeHwnd())
        {
            KillTimer(kAnimTimerId);
        }
        m_animating = false;
        m_fromIndex = clamped;
        m_selectedIndex = clamped;
        m_animProgress = 1.0f;
        if (GetSafeHwnd())
        {
            Invalidate(FALSE);
        }
    }

    if (notify && changed && m_onChanged)
    {
        m_onChanged(m_selectedIndex);
    }
}

void SegmentedTabs::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void SegmentedTabs::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_textFormat.Reset();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

int SegmentedTabs::OnCreate(LPCREATESTRUCT lpCreateStruct)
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

void SegmentedTabs::OnDestroy()
{
    if (m_animating)
    {
        KillTimer(kAnimTimerId);
        m_animating = false;
    }
    DiscardDeviceResources();
    m_textFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL SegmentedTabs::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void SegmentedTabs::OnPaint()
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

void SegmentedTabs::OnSize(UINT nType, int cx, int cy)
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
    Invalidate(FALSE);
}

void SegmentedTabs::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    CRect rc;
    GetClientRect(&rc);
    const int hit = HitTestIndex(point, rc.Width());
    if (hit >= 0)
    {
        SetSelectedIndex(static_cast<size_t>(hit), true, true);
    }
}

void SegmentedTabs::OnMouseMove(UINT /*nFlags*/, CPoint point)
{
    if (!m_trackingLeave)
    {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = m_hWnd;
        if (::TrackMouseEvent(&tme))
        {
            m_trackingLeave = true;
        }
    }
    CRect rc;
    GetClientRect(&rc);
    const int hit = HitTestIndex(point, rc.Width());
    if (hit != m_hoverIndex)
    {
        m_hoverIndex = hit;
        Invalidate(FALSE);
    }
}

void SegmentedTabs::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hoverIndex != -1)
    {
        m_hoverIndex = -1;
        Invalidate(FALSE);
    }
}

void SegmentedTabs::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent != kAnimTimerId)
    {
        CWnd::OnTimer(nIDEvent);
        return;
    }
    const ULONGLONG elapsed = ::GetTickCount64() - m_animStartMs;
    m_animProgress = (elapsed >= kDurationMs)
        ? 1.0f
        : static_cast<float>(elapsed) / static_cast<float>(kDurationMs);
    if (m_animProgress >= 1.0f)
    {
        m_animProgress = 1.0f;
        m_animating = false;
        KillTimer(kAnimTimerId);
    }
    Invalidate(FALSE);
}

bool SegmentedTabs::IsClientAreaAnimationEnabled() const noexcept
{
    BOOL enabled = TRUE;
    ::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled != FALSE;
}

int SegmentedTabs::HitTestIndex(CPoint pt, int clientW) const noexcept
{
    if (m_items.empty() || clientW <= 0)
    {
        return -1;
    }
    const float segW = static_cast<float>(clientW) / static_cast<float>(m_items.size());
    const int idx = static_cast<int>(static_cast<float>(pt.x) / segW);
    if (idx < 0 || idx >= static_cast<int>(m_items.size()))
    {
        return -1;
    }
    return idx;
}

bool SegmentedTabs::EnsureDeviceIndependentResources()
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
        const float fontSize = LayoutMetrics::ScaleDipF(11.0f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_MEDIUM,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_textFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_textFormat)
        {
            m_textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool SegmentedTabs::EnsureDeviceResources()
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

void SegmentedTabs::DiscardDeviceResources()
{
    m_brush.Reset();
    m_renderTarget.Reset();
}

void SegmentedTabs::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);
    const float radius = 4.0f * scale;

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    const D2D1_ROUNDED_RECT outerRect = D2D1::RoundedRect(
        D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f),
        radius,
        radius);
    m_brush->SetColor(Theme::ToD2DColorF(pal.workspaceBg));
    m_renderTarget->FillRoundedRectangle(outerRect, m_brush.Get());

    if (!m_items.empty())
    {
        const float pad = 2.0f * scale;
        const float innerW = (std::max)(1.0f, w - pad * 2.0f);
        const float segW = innerW / static_cast<float>(m_items.size());
        const SegmentIndicator ind = SegmentedIndicatorPos(
            pad,
            segW,
            m_items.size(),
            m_fromIndex,
            m_selectedIndex,
            m_animProgress);

        // Hover pill
        if (m_hoverIndex >= 0 && static_cast<size_t>(m_hoverIndex) != m_selectedIndex &&
            static_cast<size_t>(m_hoverIndex) < m_items.size())
        {
            const float hx = pad + static_cast<float>(m_hoverIndex) * segW;
            m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface, 0.45f));
            m_renderTarget->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(hx + 1.0f, pad, hx + segW - 1.0f, h - pad), 3.0f * scale, 3.0f * scale),
                m_brush.Get());
        }

        // Active sliding pill
        m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface));
        m_renderTarget->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(ind.left, pad, ind.left + ind.width, h - pad), 3.0f * scale, 3.0f * scale),
            m_brush.Get());

        // Active leaf underline accent
        const float barH = (std::max)(2.0f, 2.0f * scale);
        m_brush->SetColor(Theme::ToD2DColorF(pal.accentCobalt));
        m_renderTarget->FillRectangle(
            D2D1::RectF(ind.left + 4.0f * scale, h - pad - barH, ind.left + ind.width - 4.0f * scale, h - pad),
            m_brush.Get());

        // Labels
        if (m_textFormat)
        {
            for (size_t i = 0; i < m_items.size(); ++i)
            {
                const float x0 = pad + static_cast<float>(i) * segW;
                const bool active = (i == m_selectedIndex);
                m_brush->SetColor(Theme::ToD2DColorF(active ? pal.textPrimary : pal.textSecondary));
                const D2D1_RECT_F textRc = D2D1::RectF(x0 + 2.0f, 0.0f, x0 + segW - 2.0f, h - 1.0f);
                m_renderTarget->DrawText(
                    m_items[i].c_str(),
                    static_cast<UINT32>(m_items[i].size()),
                    m_textFormat.Get(),
                    textRc,
                    m_brush.Get());
            }
        }
    }

    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawRoundedRectangle(outerRect, m_brush.Get(), 1.0f);

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui::controls
