#include "pch.h"
#include "DetentDial.h"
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
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

std::unordered_map<HWND, std::chrono::steady_clock::time_point>& GetDialLastPresentMap()
{
    static std::unordered_map<HWND, std::chrono::steady_clock::time_point> map;
    return map;
}

void FramePaceDialUpdateWindow(HWND hWnd)
{
    if (!hWnd || !::IsWindow(hWnd))
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    auto& map = GetDialLastPresentMap();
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
}

BEGIN_MESSAGE_MAP(DetentDial, CWnd)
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

DetentDial::~DetentDial()
{
    DiscardDeviceResources();
}

BOOL DetentDial::CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label)
{
    m_label = label;
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_HAND),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"DetentDial",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void DetentDial::SetAngle(float angleDeg, bool notify)
{
    m_angleDeg = NormalizeAngleDeg(angleDeg);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
    if (notify && m_onChanged)
    {
        m_onChanged(m_angleDeg, true);
    }
}

void DetentDial::SetDetentStep(float stepDeg, float snapThresholdDeg) noexcept
{
    m_stepDeg = (stepDeg > 0.0f) ? stepDeg : 15.0f;
    m_snapThresholdDeg = (std::max)(0.0f, snapThresholdDeg);
}

void DetentDial::SetLabel(const std::wstring& label)
{
    m_label = label;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void DetentDial::SetThemeMode(ThemeMode mode)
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

void DetentDial::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_valueFormat.Reset();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

int DetentDial::OnCreate(LPCREATESTRUCT lpCreateStruct)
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

void DetentDial::OnDestroy()
{
    if (m_hWnd)
    {
        GetDialLastPresentMap().erase(m_hWnd);
    }
    DiscardDeviceResources();
    m_valueFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL DetentDial::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void DetentDial::OnPaint()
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

void DetentDial::OnSize(UINT nType, int cx, int cy)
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

void DetentDial::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    m_dragging = true;
    SetCapture();
    UpdateFromPoint(point, false);
}

void DetentDial::OnLButtonUp(UINT /*nFlags*/, CPoint point)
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
    UpdateFromPoint(point, true);
}

void DetentDial::OnMouseMove(UINT /*nFlags*/, CPoint point)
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
        UpdateFromPoint(point, false);
    }
}

BOOL DetentDial::OnMouseWheel(UINT nFlags, short zDelta, CPoint /*pt*/)
{
    const bool shiftHeld = ((nFlags & MK_SHIFT) != 0) || ((::GetKeyState(VK_SHIFT) & 0x8000) != 0);
    const float delta = shiftHeld ? 1.0f : m_stepDeg;
    const float dir = (zDelta > 0) ? 1.0f : -1.0f;
    m_angleDeg = NormalizeAngleDeg(m_angleDeg + dir * delta);
    if (!shiftHeld)
    {
        m_angleDeg = DetentSnapAngle(m_angleDeg, m_stepDeg, m_snapThresholdDeg);
    }
    Invalidate(FALSE);
    if (m_onChanged)
    {
        m_onChanged(m_angleDeg, true);
    }
    return TRUE;
}

void DetentDial::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hovered)
    {
        m_hovered = false;
        Invalidate(FALSE);
    }
}

void DetentDial::OnCaptureChanged(CWnd* pWnd)
{
    if (m_dragging && pWnd != this)
    {
        m_dragging = false;
        Invalidate(FALSE);
        if (m_onChanged)
        {
            m_onChanged(m_angleDeg, true);
        }
    }
    CWnd::OnCaptureChanged(pWnd);
}

void DetentDial::ComputeDialCenter(int clientW, int clientH, float& outCx, float& outCy, float& outRadius) const noexcept
{
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float h = static_cast<float>(clientH);
    const float r = (std::max)(8.0f * scale, (h - 6.0f * scale) * 0.5f);
    outRadius = r;
    outCy = h * 0.5f;
    outCx = (clientW > clientH + 24) ? (r + 4.0f * scale) : (static_cast<float>(clientW) * 0.5f);
}

void DetentDial::UpdateFromPoint(CPoint pt, bool isFinalRelease)
{
    CRect rc;
    GetClientRect(&rc);
    float cx = 0.0f;
    float cy = 0.0f;
    float radius = 0.0f;
    ComputeDialCenter(rc.Width(), rc.Height(), cx, cy, radius);

    const float raw = AngleFromCenter(cx, cy, static_cast<float>(pt.x), static_cast<float>(pt.y));
    const bool shiftHeld = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
    m_angleDeg = shiftHeld ? raw : DetentSnapAngle(raw, m_stepDeg, m_snapThresholdDeg);

    Invalidate(FALSE);
    if (m_onChanged)
    {
        m_onChanged(m_angleDeg, isFinalRelease);
    }
    if (m_dragging && !isFinalRelease)
    {
        FramePaceDialUpdateWindow(m_hWnd);
    }
}

bool DetentDial::EnsureDeviceIndependentResources()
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
            m_valueFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_valueFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool DetentDial::EnsureDeviceResources()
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

void DetentDial::DiscardDeviceResources()
{
    m_brush.Reset();
    m_renderTarget.Reset();
}

void DetentDial::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;

    float cx = 0.0f;
    float cy = 0.0f;
    float r = 0.0f;
    ComputeDialCenter(clientW, clientH, cx, cy, r);

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    // Dial base circle
    m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface));
    m_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_brush.Get());
    m_brush->SetColor(Theme::ToD2DColorF(m_dragging ? pal.accentCobalt : (m_hovered ? pal.textSecondary : pal.hairlineBorder)));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_brush.Get(), 1.0f);

    // 15-deg detent notches
    const int numTicks = (m_stepDeg > 0.0f) ? static_cast<int>(std::lround(360.0f / m_stepDeg)) : 24;
    for (int i = 0; i < numTicks; ++i)
    {
        const float deg = static_cast<float>(i) * m_stepDeg;
        const float rad = deg * kDegToRad;
        const bool isCardinal = (static_cast<int>(std::lround(deg)) % 90) == 0;
        const float innerR = r - (isCardinal ? 4.5f : 2.5f) * scale;
        const float outerR = r - 0.5f * scale;
        const float cosA = std::cos(rad);
        const float sinA = std::sin(rad);

        m_brush->SetColor(Theme::ToD2DColorF(pal.textSecondary, isCardinal ? 0.85f : 0.45f));
        m_renderTarget->DrawLine(
            D2D1::Point2F(cx + cosA * innerR, cy + sinA * innerR),
            D2D1::Point2F(cx + cosA * outerR, cy + sinA * outerR),
            m_brush.Get(),
            1.0f);
    }

    // Needle + indicator dot
    const float angleRad = m_angleDeg * kDegToRad;
    const float nx = cx + std::cos(angleRad) * (r - 4.0f * scale);
    const float ny = cy + std::sin(angleRad) * (r - 4.0f * scale);

    m_brush->SetColor(Theme::ToD2DColorF(pal.accentCobalt));
    m_renderTarget->DrawLine(
        D2D1::Point2F(cx, cy),
        D2D1::Point2F(nx, ny),
        m_brush.Get(),
        (std::max)(1.5f, 1.8f * scale));
    m_renderTarget->FillEllipse(
        D2D1::Ellipse(D2D1::Point2F(nx, ny), 2.2f * scale, 2.2f * scale),
        m_brush.Get());
    m_renderTarget->FillEllipse(
        D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.8f * scale, 1.8f * scale),
        m_brush.Get());

    // Readout to the right if wide enough
    if (m_valueFormat && static_cast<float>(clientW) > (cx + r + 24.0f * scale))
    {
        wchar_t buf[32]{};
        if (m_label.empty())
        {
            std::swprintf(buf, 32, L"%d\x00B0", static_cast<int>(std::lround(m_angleDeg)) % 360);
        }
        else
        {
            std::swprintf(buf, 32, L"%ls %d\x00B0", m_label.c_str(), static_cast<int>(std::lround(m_angleDeg)) % 360);
        }
        m_brush->SetColor(Theme::ToD2DColorF(m_dragging ? pal.accentCobalt : pal.textPrimary));
        m_renderTarget->DrawText(
            buf,
            static_cast<UINT32>(wcslen(buf)),
            m_valueFormat.Get(),
            D2D1::RectF(cx + r + 6.0f * scale, 0.0f, static_cast<float>(clientW) - 2.0f * scale, static_cast<float>(clientH)),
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
