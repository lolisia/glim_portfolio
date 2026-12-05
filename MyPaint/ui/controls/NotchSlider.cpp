#include "pch.h"
#include "NotchSlider.h"
#include "ControlMath.h"
#include "../LayoutMetrics.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <unordered_map>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui::controls {

namespace {

std::unordered_map<HWND, std::chrono::steady_clock::time_point>& GetSliderLastPresentMap()
{
    static std::unordered_map<HWND, std::chrono::steady_clock::time_point> map;
    return map;
}

void FramePaceSliderUpdateWindow(HWND hWnd)
{
    if (!hWnd || !::IsWindow(hWnd))
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    auto& map = GetSliderLastPresentMap();
    auto it = map.find(hWnd);
    const bool elapsed = (it == map.end()) ||
        (std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second).count() >= 8);
    MSG peekMsg{};
    const bool queueEmpty = (::PeekMessageW(&peekMsg, hWnd, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE) == FALSE);
    if (elapsed || queueEmpty)
    {
        map[hWnd] = now;
        ::UpdateWindow(hWnd);
    }
}

} // namespace

BEGIN_MESSAGE_MAP(NotchSlider, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSEWHEEL()
    ON_WM_MOUSELEAVE()
    ON_WM_CAPTURECHANGED()
END_MESSAGE_MAP()

NotchSlider::~NotchSlider()
{
    DiscardDeviceResources();
}

BOOL NotchSlider::CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label)
{
    m_label = label;
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_HAND),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"NotchSlider",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void NotchSlider::SetRange(float minVal, float maxVal, float curveExponent)
{
    m_minVal = minVal;
    m_maxVal = (maxVal > minVal) ? maxVal : (minVal + 1.0f);
    m_curveExponent = (curveExponent > 0.0f) ? curveExponent : 1.0f;
    m_value = ClampFloat(m_value, m_minVal, m_maxVal);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void NotchSlider::SetNotches(std::vector<float> notches, float snapThreshold)
{
    m_notches = std::move(notches);
    m_snapThreshold = (std::max)(0.0f, snapThreshold);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void NotchSlider::SetValue(float val, bool notify)
{
    const float clamped = ClampFloat(val, m_minVal, m_maxVal);
    m_value = clamped;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
    if (notify && m_onChanged)
    {
        m_onChanged(m_value, true);
    }
}

void NotchSlider::SetLabel(const std::wstring& label)
{
    m_label = label;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void NotchSlider::SetValueFormatter(std::function<std::wstring(float)> fmt)
{
    m_formatter = std::move(fmt);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void NotchSlider::SetThemeMode(ThemeMode mode)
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

void NotchSlider::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_labelFormat.Reset();
    m_valueFormat.Reset();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

int NotchSlider::OnCreate(LPCREATESTRUCT lpCreateStruct)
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

void NotchSlider::OnDestroy()
{
    if (m_hWnd)
    {
        GetSliderLastPresentMap().erase(m_hWnd);
    }
    DiscardDeviceResources();
    m_labelFormat.Reset();
    m_valueFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL NotchSlider::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void NotchSlider::OnPaint()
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

void NotchSlider::OnSize(UINT nType, int cx, int cy)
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

void NotchSlider::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    m_dragging = true;
    SetCapture();
    UpdateFromClientX(point.x, false);
}

void NotchSlider::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (!m_dragging)
    {
        return;
    }
    m_dragging = false;
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }
    UpdateFromClientX(point.x, true);
}

void NotchSlider::OnMouseMove(UINT /*nFlags*/, CPoint point)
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
    if (m_dragging)
    {
        UpdateFromClientX(point.x, false);
    }
}

BOOL NotchSlider::OnMouseWheel(UINT /*nFlags*/, short zDelta, CPoint /*pt*/)
{
    const float span = m_maxVal - m_minVal;
    const float step = (span >= 50.0f) ? (span / 40.0f) : (span / 20.0f);
    const float dir = (zDelta > 0) ? 1.0f : -1.0f;
    const float raw = ClampFloat(m_value + dir * step, m_minVal, m_maxVal);
    m_value = NotchSnapValue(raw, m_minVal, m_maxVal, m_notches, m_snapThreshold * 0.5f);
    Invalidate(FALSE);
    if (m_onChanged)
    {
        m_onChanged(m_value, true);
    }
    return TRUE;
}

void NotchSlider::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hovered)
    {
        m_hovered = false;
        Invalidate(FALSE);
    }
}

void NotchSlider::OnCaptureChanged(CWnd* pWnd)
{
    if (m_dragging && pWnd != this)
    {
        m_dragging = false;
        Invalidate(FALSE);
        if (m_onChanged)
        {
            m_onChanged(m_value, true);
        }
    }
    CWnd::OnCaptureChanged(pWnd);
}

void NotchSlider::ComputeTrackBounds(int clientW, float& outLeft, float& outRight) const noexcept
{
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const bool compact = static_cast<float>(clientW) < (110.0f * scale);
    const float labelW = compact
        ? (m_label.empty() ? (4.0f * scale) : (28.0f * scale))
        : (m_label.empty() ? (8.0f * scale) : (48.0f * scale));
    const float readoutW = compact ? (32.0f * scale) : (42.0f * scale);
    outLeft = labelW;
    outRight = (std::max)(outLeft + 16.0f * scale, static_cast<float>(clientW) - readoutW);
}

void NotchSlider::UpdateFromClientX(int clientX, bool isFinalRelease)
{
    CRect rc;
    GetClientRect(&rc);
    float left = 0.0f;
    float right = 0.0f;
    ComputeTrackBounds(rc.Width(), left, right);

    const float prevValue = m_value;
    const float norm = TrackPosToNormalized(static_cast<float>(clientX), left, right);
    const float rawVal = NormalizedToValue(norm, m_minVal, m_maxVal, m_curveExponent);
    const bool shiftHeld = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const float effSnap = shiftHeld ? 0.0f : m_snapThreshold;
    m_value = NotchSnapValue(rawVal, m_minVal, m_maxVal, m_notches, effSnap);

    Invalidate(FALSE);
    if (!isFinalRelease && std::fabs(m_value - prevValue) <= 1e-5f)
    {
        if (m_dragging)
        {
            FramePaceSliderUpdateWindow(m_hWnd);
        }
        return;
    }
    if (m_onChanged)
    {
        m_onChanged(m_value, isFinalRelease);
    }
    if (m_dragging && !isFinalRelease)
    {
        FramePaceSliderUpdateWindow(m_hWnd);
    }
}

std::wstring NotchSlider::FormatCurrentValue() const
{
    if (m_formatter)
    {
        return m_formatter(m_value);
    }
    wchar_t buf[32]{};
    std::swprintf(buf, 32, L"%d", static_cast<int>(std::lround(m_value)));
    return buf;
}

bool NotchSlider::EnsureDeviceIndependentResources()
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
    if (!m_labelFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(11.0f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_labelFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_labelFormat)
        {
            m_labelFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_labelFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_labelFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!m_valueFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(11.0f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Consolas",
            nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"en-us",
            m_valueFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_valueFormat)
        {
            m_valueFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_valueFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            m_valueFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool NotchSlider::EnsureDeviceResources()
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

void NotchSlider::DiscardDeviceResources()
{
    m_brush.Reset();
    m_renderTarget.Reset();
}

void NotchSlider::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);

    float trackLeft = 0.0f;
    float trackRight = 0.0f;
    ComputeTrackBounds(clientW, trackLeft, trackRight);

    const float cy = h * 0.46f;
    const float trackH = (std::max)(3.0f, 3.5f * scale);
    const float norm = ValueToNormalized(m_value, m_minVal, m_maxVal, m_curveExponent);
    const float thumbX = NormalizedToTrackPos(norm, trackLeft, trackRight);

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    if (!m_label.empty() && m_labelFormat)
    {
        m_brush->SetColor(Theme::ToD2DColorF(pal.textSecondary));
        m_renderTarget->DrawText(
            m_label.c_str(),
            static_cast<UINT32>(m_label.size()),
            m_labelFormat.Get(),
            D2D1::RectF(2.0f * scale, 0.0f, (std::max)(4.0f * scale, trackLeft - 4.0f * scale), h),
            m_brush.Get(),
            D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Track background
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->FillRoundedRectangle(
        D2D1::RoundedRect(
            D2D1::RectF(trackLeft, cy - trackH * 0.5f, trackRight, cy + trackH * 0.5f),
            trackH * 0.5f,
            trackH * 0.5f),
        m_brush.Get());

    // Filled track
    if (thumbX > trackLeft)
    {
        m_brush->SetColor(Theme::ToD2DColorF(pal.accentCobalt));
        m_renderTarget->FillRoundedRectangle(
            D2D1::RoundedRect(
                D2D1::RectF(trackLeft, cy - trackH * 0.5f, thumbX, cy + trackH * 0.5f),
                trackH * 0.5f,
                trackH * 0.5f),
            m_brush.Get());
    }

    // Notch ticks
    for (float notch : m_notches)
    {
        if (notch < m_minVal || notch > m_maxVal)
        {
            continue;
        }
        const float nt = ValueToNormalized(notch, m_minVal, m_maxVal, m_curveExponent);
        const float nx = std::floor(NormalizedToTrackPos(nt, trackLeft, trackRight)) + 0.5f;
        const bool isSnapped = std::fabs(m_value - notch) <= 1e-3f;
        m_brush->SetColor(Theme::ToD2DColorF(isSnapped ? pal.accentCobalt : pal.textSecondary, isSnapped ? 1.0f : 0.65f));
        m_renderTarget->DrawLine(
            D2D1::Point2F(nx, cy + trackH * 0.5f + 2.0f * scale),
            D2D1::Point2F(nx, cy + trackH * 0.5f + 5.5f * scale),
            m_brush.Get(),
            1.0f);
    }

    // Thumb
    const float thumbR = (m_dragging || m_hovered) ? (6.5f * scale) : (5.5f * scale);
    m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface));
    m_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), thumbR, thumbR), m_brush.Get());
    m_brush->SetColor(Theme::ToD2DColorF(pal.accentCobalt));
    m_renderTarget->DrawEllipse(
        D2D1::Ellipse(D2D1::Point2F(thumbX, cy), thumbR, thumbR),
        m_brush.Get(),
        (std::max)(1.5f, 1.8f * scale));

    // Live value readout
    if (m_valueFormat)
    {
        const std::wstring valStr = FormatCurrentValue();
        m_brush->SetColor(Theme::ToD2DColorF(m_dragging ? pal.accentCobalt : pal.textPrimary));
        m_renderTarget->DrawText(
            valStr.c_str(),
            static_cast<UINT32>(valStr.size()),
            m_valueFormat.Get(),
            D2D1::RectF(trackRight + 4.0f * scale, 0.0f, w - 2.0f * scale, h),
            m_brush.Get());
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui::controls
