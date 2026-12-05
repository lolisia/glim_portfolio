#include "pch.h"
#include "InkSwitch.h"
#include "ControlMath.h"
#include "../LayoutMetrics.h"

#include <algorithm>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui::controls {

namespace {

D2D1_COLOR_F LerpColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) noexcept
{
    const float k = ClampFloat(t, 0.0f, 1.0f);
    return D2D1::ColorF(
        a.r + (b.r - a.r) * k,
        a.g + (b.g - a.g) * k,
        a.b + (b.b - a.b) * k,
        a.a + (b.a - a.a) * k);
}

} // namespace

BEGIN_MESSAGE_MAP(InkSwitch, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_TIMER()
END_MESSAGE_MAP()

InkSwitch::~InkSwitch()
{
    DiscardDeviceResources();
}

BOOL InkSwitch::CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label)
{
    m_label = label;
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_HAND),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"InkSwitch",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void InkSwitch::SetChecked(bool checked, bool animate, bool notify)
{
    const bool changed = (m_checked != checked);
    m_checked = checked;
    const float target = m_checked ? 1.0f : 0.0f;

    if (animate && GetSafeHwnd() && IsClientAreaAnimationEnabled())
    {
        StartAnimation(m_visualT, target);
    }
    else
    {
        if (m_animating && GetSafeHwnd())
        {
            KillTimer(kAnimTimerId);
        }
        m_animating = false;
        m_visualT = target;
        if (GetSafeHwnd())
        {
            Invalidate(FALSE);
        }
    }

    if (notify && changed && m_onToggled)
    {
        m_onToggled(m_checked);
    }
}

void InkSwitch::SetLabel(const std::wstring& label)
{
    m_label = label;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void InkSwitch::SetEnabled(bool enabled)
{
    if (m_enabled == enabled)
    {
        return;
    }
    m_enabled = enabled;
    if (GetSafeHwnd())
    {
        EnableWindow(enabled ? TRUE : FALSE);
        Invalidate(FALSE);
    }
}

void InkSwitch::SetThemeMode(ThemeMode mode)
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

void InkSwitch::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_textFormat.Reset();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

int InkSwitch::OnCreate(LPCREATESTRUCT lpCreateStruct)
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

void InkSwitch::OnDestroy()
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

BOOL InkSwitch::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void InkSwitch::OnPaint()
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

void InkSwitch::OnSize(UINT nType, int cx, int cy)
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

void InkSwitch::OnLButtonDown(UINT /*nFlags*/, CPoint /*point*/)
{
    if (!m_enabled)
    {
        return;
    }
    m_pressed = true;
    SetCapture();
    Invalidate(FALSE);
}

void InkSwitch::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (!m_pressed)
    {
        return;
    }
    m_pressed = false;
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }

    CRect rc;
    GetClientRect(&rc);
    if (m_enabled && rc.PtInRect(point))
    {
        SetChecked(!m_checked, true, true);
    }
    else
    {
        Invalidate(FALSE);
    }
}

void InkSwitch::OnMouseMove(UINT /*nFlags*/, CPoint /*point*/)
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
    if (!m_hovered)
    {
        m_hovered = true;
        Invalidate(FALSE);
    }
}

void InkSwitch::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hovered)
    {
        m_hovered = false;
        Invalidate(FALSE);
    }
}

void InkSwitch::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent != kAnimTimerId)
    {
        CWnd::OnTimer(nIDEvent);
        return;
    }

    const ULONGLONG elapsed = ::GetTickCount64() - m_animStartMs;
    const float rawT = (elapsed >= kDurationMs)
        ? 1.0f
        : static_cast<float>(elapsed) / static_cast<float>(kDurationMs);
    const float eased = EaseOutCubic(rawT);
    m_visualT = m_animFromT + (m_animToT - m_animFromT) * eased;

    if (rawT >= 1.0f)
    {
        m_visualT = m_animToT;
        m_animating = false;
        KillTimer(kAnimTimerId);
    }
    Invalidate(FALSE);
}

bool InkSwitch::IsClientAreaAnimationEnabled() const noexcept
{
    BOOL enabled = TRUE;
    ::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled != FALSE;
}

void InkSwitch::StartAnimation(float fromT, float toT)
{
    m_animFromT = ClampFloat(fromT, 0.0f, 1.0f);
    m_animToT = ClampFloat(toT, 0.0f, 1.0f);
    m_animStartMs = ::GetTickCount64();
    m_animating = true;
    SetTimer(kAnimTimerId, 16, nullptr);
}

bool InkSwitch::EnsureDeviceIndependentResources()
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
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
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

bool InkSwitch::EnsureDeviceResources()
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

void InkSwitch::DiscardDeviceResources()
{
    m_brush.Reset();
    m_renderTarget.Reset();
}

void InkSwitch::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);

    const float trackW = 32.0f * scale;
    const float trackH = 18.0f * scale;
    const float trackRight = m_label.empty() ? (w + trackW) * 0.5f : (w - 2.0f * scale);
    const float trackLeft = (std::max)(1.0f, trackRight - trackW);
    const float trackTop = (h - trackH) * 0.5f;
    const float trackRadius = trackH * 0.5f;

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    if (!m_label.empty() && m_textFormat)
    {
        const float textAlpha = m_enabled ? 1.0f : 0.45f;
        m_brush->SetColor(Theme::ToD2DColorF(pal.textPrimary, textAlpha));
        const D2D1_RECT_F textRc = D2D1::RectF(
            2.0f * scale,
            0.0f,
            (std::max)(4.0f * scale, trackLeft - 6.0f * scale),
            h);
        m_renderTarget->DrawText(
            m_label.c_str(),
            static_cast<UINT32>(m_label.size()),
            m_textFormat.Get(),
            textRc,
            m_brush.Get());
    }

    const D2D1_ROUNDED_RECT trackRounded = D2D1::RoundedRect(
        D2D1::RectF(trackLeft, trackTop, trackLeft + trackW, trackTop + trackH),
        trackRadius,
        trackRadius);

    const D2D1_COLOR_F offFill = Theme::ToD2DColorF(pal.elevatedSurface, m_enabled ? 1.0f : 0.5f);
    const D2D1_COLOR_F onFill = Theme::ToD2DColorF(pal.accentCobalt, m_enabled ? 1.0f : 0.5f);
    const D2D1_COLOR_F trackFill = LerpColor(offFill, onFill, m_visualT);

    m_brush->SetColor(trackFill);
    m_renderTarget->FillRoundedRectangle(trackRounded, m_brush.Get());

    const D2D1_COLOR_F offBorder = Theme::ToD2DColorF(m_hovered ? pal.textSecondary : pal.hairlineBorder);
    const D2D1_COLOR_F onBorder = Theme::ToD2DColorF(pal.accentCobalt);
    m_brush->SetColor(LerpColor(offBorder, onBorder, m_visualT));
    m_renderTarget->DrawRoundedRectangle(trackRounded, m_brush.Get(), (std::max)(1.0f, 1.0f * scale));

    const float pad = 2.5f * scale;
    const float thumbDia = trackH - pad * 2.0f;
    const float thumbR = thumbDia * 0.5f;
    const float minCx = trackLeft + pad + thumbR;
    const float maxCx = trackLeft + trackW - pad - thumbR;
    const float thumbCx = minCx + (maxCx - minCx) * m_visualT;
    const float thumbCy = trackTop + trackH * 0.5f;

    const D2D1_COLOR_F offThumb = Theme::ToD2DColorF(pal.textSecondary, m_enabled ? 0.9f : 0.45f);
    const D2D1_COLOR_F onThumb = D2D1::ColorF(1.0f, 1.0f, 1.0f, m_enabled ? 1.0f : 0.6f);
    m_brush->SetColor(LerpColor(offThumb, onThumb, m_visualT));
    m_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbCx, thumbCy), thumbR, thumbR), m_brush.Get());

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui::controls
