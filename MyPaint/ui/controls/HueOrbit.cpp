#include "pch.h"
#include "HueOrbit.h"
#include "../LayoutMetrics.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui::controls {

namespace {

int ParseIntClamped(const CString& text, int minV, int maxV, bool& ok)
{
    if (text.IsEmpty())
    {
        ok = false;
        return minV;
    }
    wchar_t* endPtr = nullptr;
    const long val = std::wcstol(text.GetString(), &endPtr, 10);
    if (endPtr == text.GetString() || *endPtr != L'\0')
    {
        ok = false;
        return minV;
    }
    ok = true;
    return (std::max)(minV, (std::min)(maxV, static_cast<int>(val)));
}

std::unordered_map<HWND, std::chrono::steady_clock::time_point>& GetHueLastPresentMap()
{
    static std::unordered_map<HWND, std::chrono::steady_clock::time_point> map;
    return map;
}

void FramePaceHueUpdateWindow(HWND hWnd)
{
    if (!hWnd || !::IsWindow(hWnd))
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    auto& map = GetHueLastPresentMap();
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

BEGIN_MESSAGE_MAP(HueOrbit, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_CAPTURECHANGED()
    ON_WM_CTLCOLOR()
    ON_CONTROL_RANGE(EN_CHANGE, kIdEditR, kIdEditHex, &HueOrbit::OnEditChanged)
END_MESSAGE_MAP()

HueOrbit::~HueOrbit()
{
    DiscardDeviceResources();
}

BOOL HueOrbit::CreateControl(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"HueOrbit",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void HueOrbit::SetColor(core::ColorBGRA color, bool notify)
{
    m_r = color.r;
    m_g = color.g;
    m_b = color.b;
    RgbToHsv(m_r, m_g, m_b, m_hDeg, m_s, m_v);
    m_cachedSvHue = -1.0f;

    if (GetSafeHwnd())
    {
        SyncEditsFromColor();
        Invalidate(FALSE);
    }
    if (notify && m_onColorChanged)
    {
        m_onColorChanged(Color(), true);
    }
}

void HueOrbit::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    m_editBgBrush.DeleteObject();
    m_editBgBrush.CreateSolidBrush(Theme::ToColorRef(m_theme.Palette().elevatedSurface));
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void HueOrbit::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_labelFormat.Reset();
    m_hueRingBitmap.Reset();
    m_svBitmap.Reset();
    m_cachedGeomW = 0;
    m_cachedGeomH = 0;
    m_cachedSvSize = 0;
    UpdateEditFont();
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        LayoutEdits(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

int HueOrbit::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }

    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();

    m_editBgBrush.CreateSolidBrush(Theme::ToColorRef(m_theme.Palette().elevatedSurface));

    const DWORD editStyle = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL;
    const CRect emptyRc(0, 0, 10, 10);
    m_editR.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditR);
    m_editG.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditG);
    m_editB.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditB);
    m_editH.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditH);
    m_editS.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditS);
    m_editV.Create(editStyle | ES_NUMBER, emptyRc, this, kIdEditV);
    m_editHex.Create(editStyle | ES_UPPERCASE, emptyRc, this, kIdEditHex);

    m_editR.SetLimitText(3);
    m_editG.SetLimitText(3);
    m_editB.SetLimitText(3);
    m_editH.SetLimitText(3);
    m_editS.SetLimitText(3);
    m_editV.SetLimitText(3);
    m_editHex.SetLimitText(7);

    UpdateEditFont();
    SyncEditsFromColor();
    return 0;
}

void HueOrbit::OnDestroy()
{
    if (m_hWnd)
    {
        GetHueLastPresentMap().erase(m_hWnd);
    }
    DiscardDeviceResources();
    m_labelFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    m_editBgBrush.DeleteObject();
    m_editFont.DeleteObject();
    CWnd::OnDestroy();
}

BOOL HueOrbit::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void HueOrbit::OnPaint()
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

void HueOrbit::OnSize(UINT nType, int cx, int cy)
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
    LayoutEdits(cx, cy);
    Invalidate(FALSE);
}

void HueOrbit::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    m_dragging = true;
    SetCapture();
    ApplyPointer(point, true, false);
}

void HueOrbit::OnLButtonUp(UINT /*nFlags*/, CPoint point)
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
    ApplyPointer(point, false, true);
    m_dragZone = HueOrbitZone::None;
}

void HueOrbit::OnMouseMove(UINT /*nFlags*/, CPoint point)
{
    if (m_dragging)
    {
        ApplyPointer(point, false, false);
    }
}

void HueOrbit::OnCaptureChanged(CWnd* pWnd)
{
    if (m_dragging && pWnd != this)
    {
        m_dragging = false;
        m_dragZone = HueOrbitZone::None;
        if (m_onColorChanged)
        {
            m_onColorChanged(Color(), true);
        }
    }
    CWnd::OnCaptureChanged(pWnd);
}

HBRUSH HueOrbit::OnCtlColor(CDC* pDC, CWnd* /*pWnd*/, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_EDIT)
    {
        const ThemePalette& pal = m_theme.Palette();
        pDC->SetTextColor(Theme::ToColorRef(pal.textPrimary));
        pDC->SetBkColor(Theme::ToColorRef(pal.elevatedSurface));
        if (!m_editBgBrush.GetSafeHandle())
        {
            m_editBgBrush.CreateSolidBrush(Theme::ToColorRef(pal.elevatedSurface));
        }
        return static_cast<HBRUSH>(m_editBgBrush.GetSafeHandle());
    }
    return nullptr;
}

void HueOrbit::OnEditChanged(UINT nID)
{
    if (m_syncingEdits)
    {
        return;
    }

    if (nID == kIdEditR || nID == kIdEditG || nID == kIdEditB)
    {
        CString sr, sg, sb;
        m_editR.GetWindowTextW(sr);
        m_editG.GetWindowTextW(sg);
        m_editB.GetWindowTextW(sb);
        bool okR = false, okG = false, okB = false;
        const int r = ParseIntClamped(sr, 0, 255, okR);
        const int g = ParseIntClamped(sg, 0, 255, okG);
        const int b = ParseIntClamped(sb, 0, 255, okB);
        if (!okR || !okG || !okB)
        {
            return;
        }
        m_r = static_cast<uint8_t>(r);
        m_g = static_cast<uint8_t>(g);
        m_b = static_cast<uint8_t>(b);
        RgbToHsv(m_r, m_g, m_b, m_hDeg, m_s, m_v);
        m_cachedSvHue = -1.0f;
        SyncEditsFromColor(nID);
        Invalidate(FALSE);
        if (m_onColorChanged)
        {
            m_onColorChanged(Color(), false);
        }
    }
    else if (nID == kIdEditH || nID == kIdEditS || nID == kIdEditV)
    {
        CString sh, ss, sv;
        m_editH.GetWindowTextW(sh);
        m_editS.GetWindowTextW(ss);
        m_editV.GetWindowTextW(sv);
        bool okH = false, okS = false, okV = false;
        const int h = ParseIntClamped(sh, 0, 359, okH);
        const int s = ParseIntClamped(ss, 0, 100, okS);
        const int v = ParseIntClamped(sv, 0, 100, okV);
        if (!okH || !okS || !okV)
        {
            return;
        }
        m_hDeg = static_cast<float>(h);
        m_s = static_cast<float>(s) / 100.0f;
        m_v = static_cast<float>(v) / 100.0f;
        HsvToRgb(m_hDeg, m_s, m_v, m_r, m_g, m_b);
        m_cachedSvHue = -1.0f;
        SyncEditsFromColor(nID);
        Invalidate(FALSE);
        if (m_onColorChanged)
        {
            m_onColorChanged(Color(), false);
        }
    }
    else if (nID == kIdEditHex)
    {
        CString sHex;
        m_editHex.GetWindowTextW(sHex);
        uint8_t r = 0, g = 0, b = 0;
        if (TryParseHex(sHex.GetString(), r, g, b))
        {
            m_r = r;
            m_g = g;
            m_b = b;
            RgbToHsv(m_r, m_g, m_b, m_hDeg, m_s, m_v);
            m_cachedSvHue = -1.0f;
            SyncEditsFromColor(kIdEditHex);
            Invalidate(FALSE);
            if (m_onColorChanged)
            {
                m_onColorChanged(Color(), false);
            }
        }
    }
}

HueOrbitGeometry HueOrbit::ComputeGeometry(int clientW, int clientH) const noexcept
{
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float editAreaH = 76.0f * scale;
    const float wheelAreaH = (std::max)(64.0f * scale, static_cast<float>(clientH) - editAreaH);
    const float minSide = (std::min)(static_cast<float>(clientW), wheelAreaH);
    const float outerR = (std::max)(24.0f * scale, minSide * 0.5f - 8.0f * scale);
    const float ringThick = (std::max)(10.0f * scale, outerR * 0.22f);
    return HueOrbitGeometry::Create(
        static_cast<float>(clientW) * 0.5f,
        wheelAreaH * 0.5f,
        outerR,
        ringThick);
}

void HueOrbit::LayoutEdits(int clientW, int clientH)
{
    if (!m_editR.GetSafeHwnd())
    {
        return;
    }
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const int pad = static_cast<int>(std::lround(8.0f * scale));
    const int rowH = static_cast<int>(std::lround(20.0f * scale));
    const int editAreaTop = clientH - static_cast<int>(std::lround(72.0f * scale));
    const int labelW = static_cast<int>(std::lround(14.0f * scale));
    const int colGap = static_cast<int>(std::lround(6.0f * scale));
    const int availW = (std::max)(60, clientW - pad * 2);
    const int colW = (availW - colGap * 2) / 3;
    const int boxW = (std::max)(24, colW - labelW);

    const int y1 = editAreaTop;
    const int y2 = y1 + rowH + static_cast<int>(std::lround(4.0f * scale));
    const int y3 = y2 + rowH + static_cast<int>(std::lround(4.0f * scale));

    m_editR.MoveWindow(pad + labelW, y1, boxW, rowH);
    m_editG.MoveWindow(pad + colW + colGap + labelW, y1, boxW, rowH);
    m_editB.MoveWindow(pad + (colW + colGap) * 2 + labelW, y1, boxW, rowH);

    m_editH.MoveWindow(pad + labelW, y2, boxW, rowH);
    m_editS.MoveWindow(pad + colW + colGap + labelW, y2, boxW, rowH);
    m_editV.MoveWindow(pad + (colW + colGap) * 2 + labelW, y2, boxW, rowH);

    const int hexLabelW = static_cast<int>(std::lround(28.0f * scale));
    const int hexBoxW = (std::max)(64, static_cast<int>(std::lround(86.0f * scale)));
    m_editHex.MoveWindow(pad + hexLabelW, y3, hexBoxW, rowH);
}

void HueOrbit::UpdateEditFont()
{
    if (!GetSafeHwnd())
    {
        return;
    }
    m_editFont.DeleteObject();
    const int fontH = -LayoutMetrics::ScaleDip(11, m_dpi);
    m_editFont.CreateFontW(
        fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    CWnd* edits[] = { &m_editR, &m_editG, &m_editB, &m_editH, &m_editS, &m_editV, &m_editHex };
    for (CWnd* e : edits)
    {
        if (e->GetSafeHwnd())
        {
            e->SetFont(&m_editFont);
        }
    }
}

void HueOrbit::SyncEditsFromColor(UINT skipEditId)
{
    if (!m_editR.GetSafeHwnd())
    {
        return;
    }
    m_syncingEdits = true;
    auto setInt = [skipEditId](CEdit& edit, UINT id, int val) {
        if (skipEditId == id)
        {
            return;
        }
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%d", val);
        edit.SetWindowTextW(buf);
    };

    setInt(m_editR, kIdEditR, static_cast<int>(m_r));
    setInt(m_editG, kIdEditG, static_cast<int>(m_g));
    setInt(m_editB, kIdEditB, static_cast<int>(m_b));
    setInt(m_editH, kIdEditH, static_cast<int>(std::lround(m_hDeg)) % 360);
    setInt(m_editS, kIdEditS, static_cast<int>(std::lround(m_s * 100.0f)));
    setInt(m_editV, kIdEditV, static_cast<int>(std::lround(m_v * 100.0f)));
    if (skipEditId != kIdEditHex)
    {
        const std::wstring hex = RgbToHex(m_r, m_g, m_b);
        m_editHex.SetWindowTextW(hex.c_str());
    }
    m_syncingEdits = false;
}

void HueOrbit::ApplyPointer(CPoint pt, bool lockZone, bool isFinalRelease)
{
    CRect rc;
    GetClientRect(&rc);
    const HueOrbitGeometry geom = ComputeGeometry(rc.Width(), rc.Height());
    if (!geom.IsValid())
    {
        return;
    }

    const float px = static_cast<float>(pt.x);
    const float py = static_cast<float>(pt.y);

    if (lockZone)
    {
        const HueOrbitHitResult hit = HueOrbitHitTest(geom, px, py);
        m_dragZone = hit.zone;
    }

    if (m_dragZone == HueOrbitZone::HueRing)
    {
        m_hDeg = HueOrbitEvalHue(geom.cx, geom.cy, px, py);
        HsvToRgb(m_hDeg, m_s, m_v, m_r, m_g, m_b);
        m_cachedSvHue = -1.0f;
        SyncEditsFromColor();
        Invalidate(FALSE);
        if (m_onColorChanged)
        {
            m_onColorChanged(Color(), isFinalRelease);
        }
        if (m_dragging && !isFinalRelease)
        {
            FramePaceHueUpdateWindow(m_hWnd);
        }
    }
    else if (m_dragZone == HueOrbitZone::SvSquare)
    {
        HueOrbitEvalSv(geom.cx, geom.cy, geom.svBoxHalf, px, py, m_s, m_v);
        HsvToRgb(m_hDeg, m_s, m_v, m_r, m_g, m_b);
        SyncEditsFromColor();
        Invalidate(FALSE);
        if (m_onColorChanged)
        {
            m_onColorChanged(Color(), isFinalRelease);
        }
        if (m_dragging && !isFinalRelease)
        {
            FramePaceHueUpdateWindow(m_hWnd);
        }
    }
    else if (isFinalRelease && m_onColorChanged)
    {
        m_onColorChanged(Color(), true);
    }
}

void HueOrbit::RebuildHueRingBitmap(const HueOrbitGeometry& geom)
{
    if (!m_renderTarget || !geom.IsValid())
    {
        return;
    }
    const int size = (std::max)(16, static_cast<int>(std::ceil(geom.outerRadius * 2.0f)) + 4);
    const float half = static_cast<float>(size) * 0.5f;
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * static_cast<size_t>(size) * 4ULL, 0);

    for (int y = 0; y < size; ++y)
    {
        const float dy = (static_cast<float>(y) + 0.5f) - half;
        for (int x = 0; x < size; ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) - half;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float outerCov = ClampFloat(geom.outerRadius + 0.5f - dist, 0.0f, 1.0f);
            const float innerCov = ClampFloat(dist - (geom.innerRadius - 0.5f), 0.0f, 1.0f);
            const float alpha = outerCov * innerCov;
            if (alpha <= 0.0f)
            {
                continue;
            }
            const float hue = AngleFromCenter(0.0f, 0.0f, dx, dy);
            uint8_t r = 0, g = 0, b = 0;
            HsvToRgb(hue, 1.0f, 1.0f, r, g, b);
            const uint8_t aByte = static_cast<uint8_t>(std::lround(alpha * 255.0f));
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4ULL;
            pixels[idx + 0] = static_cast<uint8_t>((static_cast<uint32_t>(b) * aByte + 127U) / 255U);
            pixels[idx + 1] = static_cast<uint8_t>((static_cast<uint32_t>(g) * aByte + 127U) / 255U);
            pixels[idx + 2] = static_cast<uint8_t>((static_cast<uint32_t>(r) * aByte + 127U) / 255U);
            pixels[idx + 3] = aByte;
        }
    }

    m_hueRingBitmap.Reset();
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);
    m_renderTarget->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(size), static_cast<UINT32>(size)),
        pixels.data(),
        static_cast<UINT32>(size * 4),
        props,
        m_hueRingBitmap.GetAddressOf());
}

void HueOrbit::RebuildSvBitmap(const HueOrbitGeometry& geom)
{
    if (!m_renderTarget || !geom.IsValid())
    {
        return;
    }
    const int size = (std::max)(8, static_cast<int>(std::lround(geom.svBoxHalf * 2.0f)));
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * static_cast<size_t>(size) * 4ULL, 255);
    const float denom = static_cast<float>((std::max)(1, size - 1));

    for (int y = 0; y < size; ++y)
    {
        const float v = 1.0f - static_cast<float>(y) / denom;
        for (int x = 0; x < size; ++x)
        {
            const float s = static_cast<float>(x) / denom;
            uint8_t r = 0, g = 0, b = 0;
            HsvToRgb(m_hDeg, s, v, r, g, b);
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4ULL;
            pixels[idx + 0] = b;
            pixels[idx + 1] = g;
            pixels[idx + 2] = r;
            pixels[idx + 3] = 255;
        }
    }

    m_svBitmap.Reset();
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);
    m_renderTarget->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(size), static_cast<UINT32>(size)),
        pixels.data(),
        static_cast<UINT32>(size * 4),
        props,
        m_svBitmap.GetAddressOf());
    m_cachedSvHue = m_hDeg;
    m_cachedSvSize = size;
}

bool HueOrbit::EnsureDeviceIndependentResources()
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
        const float fontSize = LayoutMetrics::ScaleDipF(10.5f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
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
    return true;
}

bool HueOrbit::EnsureDeviceResources()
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
        m_hueRingBitmap.Reset();
        m_svBitmap.Reset();
        m_cachedGeomW = 0;
        m_cachedGeomH = 0;
        m_cachedSvHue = -1.0f;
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

void HueOrbit::DiscardDeviceResources()
{
    m_svBitmap.Reset();
    m_hueRingBitmap.Reset();
    m_brush.Reset();
    m_renderTarget.Reset();
    m_cachedGeomW = 0;
    m_cachedGeomH = 0;
    m_cachedSvHue = -1.0f;
}

void HueOrbit::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    const HueOrbitGeometry geom = ComputeGeometry(clientW, clientH);
    if (m_cachedGeomW != clientW || m_cachedGeomH != clientH || !m_hueRingBitmap)
    {
        RebuildHueRingBitmap(geom);
        m_cachedGeomW = clientW;
        m_cachedGeomH = clientH;
    }
    const int svTargetSize = (std::max)(8, static_cast<int>(std::lround(geom.svBoxHalf * 2.0f)));
    if (!m_svBitmap || m_cachedSvSize != svTargetSize || std::fabs(m_cachedSvHue - m_hDeg) > 0.05f)
    {
        RebuildSvBitmap(geom);
    }

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    if (m_hueRingBitmap)
    {
        const D2D1_SIZE_F sz = m_hueRingBitmap->GetSize();
        const float left = geom.cx - sz.width * 0.5f;
        const float top = geom.cy - sz.height * 0.5f;
        m_renderTarget->DrawBitmap(
            m_hueRingBitmap.Get(),
            D2D1::RectF(left, top, left + sz.width, top + sz.height));
    }

    // SV square
    const D2D1_RECT_F svRect = D2D1::RectF(
        geom.cx - geom.svBoxHalf,
        geom.cy - geom.svBoxHalf,
        geom.cx + geom.svBoxHalf,
        geom.cy + geom.svBoxHalf);
    if (m_svBitmap)
    {
        m_renderTarget->DrawBitmap(m_svBitmap.Get(), svRect);
    }
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawRectangle(svRect, m_brush.Get(), 1.0f);

    // Hue ring marker
    const float hRad = m_hDeg * (3.14159265358979323846f / 180.0f);
    const float midR = (geom.innerRadius + geom.outerRadius) * 0.5f;
    const float hx = geom.cx + std::cos(hRad) * midR;
    const float hy = geom.cy + std::sin(hRad) * midR;
    const float markerR = 4.5f * scale;
    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), markerR, markerR), m_brush.Get(), 2.0f * scale);
    m_brush->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.08f, 0.9f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), markerR + 1.0f * scale, markerR + 1.0f * scale), m_brush.Get(), 1.0f);

    // SV square marker
    const float svX = svRect.left + m_s * (svRect.right - svRect.left);
    const float svY = svRect.top + (1.0f - m_v) * (svRect.bottom - svRect.top);
    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(svX, svY), markerR, markerR), m_brush.Get(), 2.0f * scale);
    m_brush->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.08f, 0.9f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(svX, svY), markerR + 1.0f * scale, markerR + 1.0f * scale), m_brush.Get(), 1.0f);

    // Labels for R G B / H S V / HEX + preview swatch
    if (m_labelFormat)
    {
        const float pad = 8.0f * scale;
        const float rowH = 20.0f * scale;
        const float y1 = static_cast<float>(clientH) - 72.0f * scale;
        const float y2 = y1 + rowH + 4.0f * scale;
        const float y3 = y2 + rowH + 4.0f * scale;
        const float labelW = 14.0f * scale;
        const float colGap = 6.0f * scale;
        const float availW = (std::max)(60.0f, static_cast<float>(clientW) - pad * 2.0f);
        const float colW = (availW - colGap * 2.0f) / 3.0f;

        auto drawLabel = [&](const wchar_t* text, float x, float y, float w) {
            m_brush->SetColor(Theme::ToD2DColorF(pal.textSecondary));
            m_renderTarget->DrawText(
                text,
                static_cast<UINT32>(wcslen(text)),
                m_labelFormat.Get(),
                D2D1::RectF(x, y, x + w, y + rowH),
                m_brush.Get());
        };

        drawLabel(L"R", pad, y1, labelW);
        drawLabel(L"G", pad + colW + colGap, y1, labelW);
        drawLabel(L"B", pad + (colW + colGap) * 2.0f, y1, labelW);
        drawLabel(L"H", pad, y2, labelW);
        drawLabel(L"S", pad + colW + colGap, y2, labelW);
        drawLabel(L"V", pad + (colW + colGap) * 2.0f, y2, labelW);
        drawLabel(L"HEX", pad, y3, 28.0f * scale);

        const float swatchX = pad + 28.0f * scale + 92.0f * scale;
        const float swatchRight = static_cast<float>(clientW) - pad;
        if (swatchRight > swatchX + 12.0f * scale)
        {
            const D2D1_RECT_F swRc = D2D1::RectF(swatchX, y3 + 1.0f, swatchRight, y3 + rowH - 1.0f);
            m_brush->SetColor(D2D1::ColorF(
                static_cast<float>(m_r) / 255.0f,
                static_cast<float>(m_g) / 255.0f,
                static_cast<float>(m_b) / 255.0f,
                1.0f));
            m_renderTarget->FillRectangle(swRc, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
            m_renderTarget->DrawRectangle(swRc, m_brush.Get(), 1.0f);
        }
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

// ===========================================================================
// HueOrbitPopup
// ===========================================================================

BEGIN_MESSAGE_MAP(HueOrbitPopup, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_SIZE()
    ON_WM_ACTIVATE()
END_MESSAGE_MAP()

BOOL HueOrbitPopup::ShowPopup(
    CWnd* pOwner,
    CPoint screenAnchor,
    UINT dpi,
    ThemeMode mode,
    core::ColorBGRA initialColor,
    std::function<void(core::ColorBGRA color, bool isFinalRelease)> onColorChanged)
{
    if (GetSafeHwnd())
    {
        ClosePopup();
    }

    m_dpi = (dpi == 0) ? 96u : dpi;
    m_themeMode = mode;
    m_onColorChanged = std::move(onColorChanged);

    const int popW = LayoutMetrics::ScaleDip(244, m_dpi);
    const int popH = LayoutMetrics::ScaleDip(266, m_dpi);

    CRect monitorRc(0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN));
    HMONITOR hMon = ::MonitorFromPoint(screenAnchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (hMon && ::GetMonitorInfoW(hMon, &mi))
    {
        monitorRc = mi.rcWork;
    }

    int left = screenAnchor.x;
    int top = screenAnchor.y;
    if (left + popW > monitorRc.right)
    {
        left = monitorRc.right - popW;
    }
    if (top + popH > monitorRc.bottom)
    {
        top = (std::max)(static_cast<int>(monitorRc.top), static_cast<int>(screenAnchor.y) - popH);
    }
    left = (std::max)(static_cast<int>(monitorRc.left), left);
    top = (std::max)(static_cast<int>(monitorRc.top), top);

    const CString wndClass = AfxRegisterWndClass(
        CS_DROPSHADOW,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);

    if (!CWnd::CreateEx(
        WS_EX_TOOLWINDOW,
        wndClass,
        L"Color Picker",
        WS_POPUP | WS_BORDER | WS_CLIPCHILDREN,
        CRect(left, top, left + popW, top + popH),
        pOwner,
        0))
    {
        return FALSE;
    }

    m_orbit.SetThemeMode(m_themeMode);
    m_orbit.OnDpiChanged(m_dpi);
    m_orbit.SetColor(initialColor, false);
    m_orbit.SetOnColorChanged([this](core::ColorBGRA c, bool isFinalRelease) {
        if (m_onColorChanged)
        {
            m_onColorChanged(c, isFinalRelease);
        }
    });

    ShowWindow(SW_SHOW);
    SetForegroundWindow();
    return TRUE;
}

void HueOrbitPopup::ClosePopup()
{
    if (GetSafeHwnd())
    {
        if (m_onColorChanged && m_orbit.GetSafeHwnd())
        {
            m_onColorChanged(m_orbit.Color(), true);
        }
        DestroyWindow();
    }
}

void HueOrbitPopup::SetThemeMode(ThemeMode mode)
{
    m_themeMode = mode;
    if (m_orbit.GetSafeHwnd())
    {
        m_orbit.SetThemeMode(mode);
    }
}

void HueOrbitPopup::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    if (m_orbit.GetSafeHwnd())
    {
        m_orbit.OnDpiChanged(m_dpi);
    }
}

int HueOrbitPopup::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }
    CRect rc;
    GetClientRect(&rc);
    if (!m_orbit.CreateControl(this, rc, kOrbitChildId))
    {
        return -1;
    }
    return 0;
}

void HueOrbitPopup::OnDestroy()
{
    CWnd::OnDestroy();
}

void HueOrbitPopup::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    if (nType != SIZE_MINIMIZED && m_orbit.GetSafeHwnd() && cx > 0 && cy > 0)
    {
        m_orbit.MoveWindow(0, 0, cx, cy);
    }
}

void HueOrbitPopup::OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized)
{
    CWnd::OnActivate(nState, pWndOther, bMinimized);
    if (nState == WA_INACTIVE)
    {
        HWND other = pWndOther ? pWndOther->GetSafeHwnd() : nullptr;
        if (!other || (other != m_hWnd && !::IsChild(m_hWnd, other)))
        {
            PostMessage(WM_CLOSE);
        }
    }
}

} // namespace mypaint::ui::controls
