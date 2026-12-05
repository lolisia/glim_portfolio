#include "pch.h"
#include "MyPaint.h"
#include "MyPaintDlg.h"
#include "core/ImageIO.h"
#include "ui/LayoutMetrics.h"
#include "ui/controls/InkSwitch.h"
#include "ui/controls/NotchSlider.h"
#include "ui/controls/SegmentedTabs.h"

#include <dwmapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {

constexpr UINT kRibbonBarId = 2000;
constexpr UINT kCanvasViewId = 2001;
constexpr UINT kLayerPanelId = 2002;
constexpr UINT kStatusBarId = 2003;

bool IsFocusInEditControl() noexcept
{
    HWND hFocus = ::GetFocus();
    if (!hFocus)
    {
        return false;
    }
    wchar_t clsName[32]{};
    if (::GetClassNameW(hFocus, clsName, 32) > 0)
    {
        return ::_wcsicmp(clsName, L"Edit") == 0;
    }
    return false;
}

mypaint::core::ImageFormat FormatFromFilterIndex(DWORD filterIndex) noexcept
{
    switch (filterIndex)
    {
    case 1: return mypaint::core::ImageFormat::Png;
    case 2: return mypaint::core::ImageFormat::Jpeg;
    case 3: return mypaint::core::ImageFormat::Bmp;
    case 4: return mypaint::core::ImageFormat::Gif;
    case 5: return mypaint::core::ImageFormat::Tiff;
    default: return mypaint::core::ImageFormat::Png;
    }
}

const wchar_t* ExtensionForFormat(mypaint::core::ImageFormat fmt) noexcept
{
    switch (fmt)
    {
    case mypaint::core::ImageFormat::Jpeg: return L".jpg";
    case mypaint::core::ImageFormat::Bmp:  return L".bmp";
    case mypaint::core::ImageFormat::Gif:  return L".gif";
    case mypaint::core::ImageFormat::Tiff: return L".tif";
    case mypaint::core::ImageFormat::Png:
    default:
        return L".png";
    }
}

#pragma pack(push, 4)
struct EmptyDlgTemplate
{
    DLGTEMPLATE tmpl{};
    WORD menu = 0;
    WORD wndClass = 0;
    WCHAR title[2]{};
};
#pragma pack(pop)

void ApplyDwmThemeToWindow(HWND hWnd, mypaint::ui::ThemeMode mode) noexcept
{
    if (!hWnd)
    {
        return;
    }
    const BOOL dark = (mode == mypaint::ui::ThemeMode::Dark) ? TRUE : FALSE;
    const HRESULT hr = ::DwmSetWindowAttribute(
        hWnd,
        DWMWA_USE_IMMERSIVE_DARK_MODE,
        &dark,
        sizeof(dark));
    if (FAILED(hr))
    {
        constexpr DWORD kLegacyImmersiveDarkMode = 19;
        ::DwmSetWindowAttribute(hWnd, kLegacyImmersiveDarkMode, &dark, sizeof(dark));
    }
}

void DrawThemedDialogButton(LPDRAWITEMSTRUCT lpDrawItem, mypaint::ui::ThemeMode mode)
{
    if (!lpDrawItem || lpDrawItem->CtlType != ODT_BUTTON || !lpDrawItem->hDC)
    {
        return;
    }
    const auto& pal = mypaint::ui::Theme::GetPalette(mode);
    const bool isPrimary = (lpDrawItem->CtlID == IDOK) || ((lpDrawItem->itemState & ODS_DEFAULT) != 0);
    const bool isPressed = (lpDrawItem->itemState & ODS_SELECTED) != 0;
    const bool isFocused = (lpDrawItem->itemState & ODS_FOCUS) != 0;
    const bool isDisabled = (lpDrawItem->itemState & ODS_DISABLED) != 0;

    uint32_t bgRgb = pal.elevatedSurface;
    uint32_t borderRgb = pal.hairlineBorder;
    uint32_t textRgb = pal.textPrimary;
    if (isPrimary)
    {
        bgRgb = isDisabled ? pal.hairlineBorder : (isPressed ? 0x1D4ED8u : pal.accentCobalt);
        borderRgb = bgRgb;
        textRgb = isDisabled ? pal.textSecondary : 0xFFFFFFu;
    }
    else
    {
        bgRgb = isPressed ? pal.hairlineBorder : pal.elevatedSurface;
        borderRgb = pal.hairlineBorder;
        textRgb = isDisabled ? pal.textSecondary : pal.textPrimary;
    }

    CDC dc;
    dc.Attach(lpDrawItem->hDC);
    CRect rc(lpDrawItem->rcItem);
    dc.FillSolidRect(&rc, mypaint::ui::Theme::ToColorRef(pal.panelSurface));

    CBrush fillBrush(mypaint::ui::Theme::ToColorRef(bgRgb));
    CPen borderPen(PS_SOLID, 1, mypaint::ui::Theme::ToColorRef(borderRgb));
    CBrush* pOldBrush = dc.SelectObject(&fillBrush);
    CPen* pOldPen = dc.SelectObject(&borderPen);
    dc.RoundRect(&rc, CPoint(6, 6));
    dc.SelectObject(pOldPen);
    dc.SelectObject(pOldBrush);

    wchar_t textBuf[64]{};
    ::GetWindowTextW(lpDrawItem->hwndItem, textBuf, 64);
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(mypaint::ui::Theme::ToColorRef(textRgb));
    dc.DrawTextW(textBuf, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (isFocused && !(lpDrawItem->itemState & ODS_NOFOCUSRECT))
    {
        CRect focusRc(rc);
        focusRc.DeflateRect(3, 3);
        dc.DrawFocusRect(&focusRc);
    }

    dc.Detach();
}

// ===========================================================================
// Compact Native Modal JPEG Quality Dialog
// ===========================================================================
class CJpegQualityDlg : public CDialog
{
public:
    CJpegQualityDlg(CWnd* pParent, UINT dpi, mypaint::ui::ThemeMode mode, int initialQuality)
        : m_dpi(dpi == 0 ? 96u : dpi)
        , m_themeMode(mode)
        , m_quality((std::max)(1, (std::min)(100, initialQuality)))
    {
        m_template.tmpl.style = DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
        m_template.tmpl.cx = 180;
        m_template.tmpl.cy = 72;
        InitModalIndirect(&m_template.tmpl, pParent);
    }

    ~CJpegQualityDlg() override
    {
        m_panelBgBrush.DeleteObject();
        m_editBgBrush.DeleteObject();
    }

    int Quality() const noexcept { return m_quality; }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        SetWindowTextW(L"JPEG Quality");

        const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
        m_panelBgBrush.DeleteObject();
        m_panelBgBrush.CreateSolidBrush(mypaint::ui::Theme::ToColorRef(pal.panelSurface));
        m_editBgBrush.DeleteObject();
        m_editBgBrush.CreateSolidBrush(mypaint::ui::Theme::ToColorRef(pal.elevatedSurface));
        ApplyDwmThemeToWindow(m_hWnd, m_themeMode);

        const int w = mypaint::ui::LayoutMetrics::ScaleDip(320, m_dpi);
        const int h = mypaint::ui::LayoutMetrics::ScaleDip(140, m_dpi);
        SetWindowPos(nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow();

        m_font.CreateFontW(
            -mypaint::ui::LayoutMetrics::ScaleDip(13, m_dpi), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        const int pad = mypaint::ui::LayoutMetrics::ScaleDip(14, m_dpi);
        const int cw = w - pad * 2 - mypaint::ui::LayoutMetrics::ScaleDip(14, m_dpi);
        m_label.Create(L"JPEG Compression Quality (1 - 100):", WS_CHILD | WS_VISIBLE,
            CRect(pad, pad, pad + cw, pad + mypaint::ui::LayoutMetrics::ScaleDip(20, m_dpi)), this, 9001);
        m_label.SetFont(&m_font);

        const int sliderY = pad + mypaint::ui::LayoutMetrics::ScaleDip(26, m_dpi);
        m_slider.CreateControl(this, CRect(pad, sliderY, pad + cw, sliderY + mypaint::ui::LayoutMetrics::ScaleDip(28, m_dpi)), 9002, L"Quality");
        m_slider.OnDpiChanged(m_dpi);
        m_slider.SetThemeMode(m_themeMode);
        m_slider.SetRange(1.0f, 100.0f, 1.0f);
        m_slider.SetNotches({ 25.0f, 50.0f, 75.0f, 90.0f, 100.0f }, 3.0f);
        m_slider.SetValue(static_cast<float>(m_quality), false);
        m_slider.SetOnChanged([this](float v, bool /*finalRelease*/) {
            m_quality = (std::max)(1, (std::min)(100, static_cast<int>(std::lround(v))));
        });

        const int btnW = mypaint::ui::LayoutMetrics::ScaleDip(78, m_dpi);
        const int btnH = mypaint::ui::LayoutMetrics::ScaleDip(26, m_dpi);
        const int btnY = sliderY + mypaint::ui::LayoutMetrics::ScaleDip(36, m_dpi);
        m_btnOk.Create(L"Save", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            CRect(pad + cw - btnW * 2 - mypaint::ui::LayoutMetrics::ScaleDip(8, m_dpi), btnY,
                  pad + cw - btnW - mypaint::ui::LayoutMetrics::ScaleDip(8, m_dpi), btnY + btnH),
            this, IDOK);
        m_btnCancel.Create(L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            CRect(pad + cw - btnW, btnY, pad + cw, btnY + btnH),
            this, IDCANCEL);
        m_btnOk.SetFont(&m_font);
        m_btnCancel.SetFont(&m_font);
        SetDefID(IDOK);
        return TRUE;
    }

    afx_msg void OnDestroy()
    {
        m_panelBgBrush.DeleteObject();
        m_editBgBrush.DeleteObject();
        CDialog::OnDestroy();
    }

    afx_msg BOOL OnEraseBkgnd(CDC* pDC)
    {
        if (pDC)
        {
            CRect rc;
            GetClientRect(&rc);
            const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
            pDC->FillSolidRect(&rc, mypaint::ui::Theme::ToColorRef(pal.panelSurface));
            return TRUE;
        }
        return CDialog::OnEraseBkgnd(pDC);
    }

    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
    {
        const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
        if (pDC)
        {
            if (nCtlColor == CTLCOLOR_EDIT)
            {
                pDC->SetTextColor(mypaint::ui::Theme::ToColorRef(pal.textPrimary));
                pDC->SetBkColor(mypaint::ui::Theme::ToColorRef(pal.elevatedSurface));
                if (m_editBgBrush.GetSafeHandle())
                {
                    return static_cast<HBRUSH>(m_editBgBrush.GetSafeHandle());
                }
            }
            else if (nCtlColor == CTLCOLOR_DLG || nCtlColor == CTLCOLOR_STATIC)
            {
                pDC->SetTextColor(mypaint::ui::Theme::ToColorRef(pal.textPrimary));
                pDC->SetBkColor(mypaint::ui::Theme::ToColorRef(pal.panelSurface));
                pDC->SetBkMode(TRANSPARENT);
                if (m_panelBgBrush.GetSafeHandle())
                {
                    return static_cast<HBRUSH>(m_panelBgBrush.GetSafeHandle());
                }
            }
        }
        return CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    }

    afx_msg void OnDrawItem(int /*nIDCtl*/, LPDRAWITEMSTRUCT lpDrawItem)
    {
        DrawThemedDialogButton(lpDrawItem, m_themeMode);
    }

    DECLARE_MESSAGE_MAP()

private:
    EmptyDlgTemplate m_template{};
    UINT m_dpi = 96;
    mypaint::ui::ThemeMode m_themeMode = mypaint::ui::ThemeMode::Light;
    int m_quality = 90;
    CFont m_font;
    CBrush m_panelBgBrush;
    CBrush m_editBgBrush;
    CStatic m_label;
    mypaint::ui::controls::NotchSlider m_slider;
    CButton m_btnOk;
    CButton m_btnCancel;
};

BEGIN_MESSAGE_MAP(CJpegQualityDlg, CDialog)
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_DRAWITEM()
END_MESSAGE_MAP()

// ===========================================================================
// Compact Native Modal Resize Image / Canvas Dialog
// ===========================================================================
class CResizeDocDlg : public CDialog
{
public:
    CResizeDocDlg(CWnd* pParent, UINT dpi, mypaint::ui::ThemeMode mode, int32_t curW, int32_t curH)
        : m_dpi(dpi == 0 ? 96u : dpi)
        , m_themeMode(mode)
        , m_origW((std::max)(1, curW))
        , m_origH((std::max)(1, curH))
        , m_newW((std::max)(1, curW))
        , m_newH((std::max)(1, curH))
    {
        m_template.tmpl.style = DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
        m_template.tmpl.cx = 200;
        m_template.tmpl.cy = 120;
        InitModalIndirect(&m_template.tmpl, pParent);
    }

    ~CResizeDocDlg() override
    {
        m_panelBgBrush.DeleteObject();
        m_editBgBrush.DeleteObject();
    }

    bool IsCanvasResize() const noexcept { return m_isCanvasMode; }
    int32_t NewWidth() const noexcept { return m_newW; }
    int32_t NewHeight() const noexcept { return m_newH; }
    mypaint::core::ResizeInterpolation Interpolation() const noexcept { return m_interp; }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        SetWindowTextW(L"Resize Image / Canvas");

        const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
        m_panelBgBrush.DeleteObject();
        m_panelBgBrush.CreateSolidBrush(mypaint::ui::Theme::ToColorRef(pal.panelSurface));
        m_editBgBrush.DeleteObject();
        m_editBgBrush.CreateSolidBrush(mypaint::ui::Theme::ToColorRef(pal.elevatedSurface));
        ApplyDwmThemeToWindow(m_hWnd, m_themeMode);

        const int w = mypaint::ui::LayoutMetrics::ScaleDip(330, m_dpi);
        const int h = mypaint::ui::LayoutMetrics::ScaleDip(245, m_dpi);
        SetWindowPos(nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow();

        m_font.CreateFontW(
            -mypaint::ui::LayoutMetrics::ScaleDip(13, m_dpi), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        const int pad = mypaint::ui::LayoutMetrics::ScaleDip(14, m_dpi);
        const int cw = w - pad * 2 - mypaint::ui::LayoutMetrics::ScaleDip(14, m_dpi);
        int y = pad;

        m_modeTabs.CreateControl(this, CRect(pad, y, pad + cw, y + mypaint::ui::LayoutMetrics::ScaleDip(28, m_dpi)), 9101);
        m_modeTabs.OnDpiChanged(m_dpi);
        m_modeTabs.SetThemeMode(m_themeMode);
        m_modeTabs.SetItems({ L"Resize Image", L"Resize Canvas" });
        m_modeTabs.SetSelectedIndex(0, false, false);
        m_modeTabs.SetOnChanged([this](size_t idx) {
            m_isCanvasMode = (idx == 1);
            if (m_interpTabs.GetSafeHwnd())
            {
                m_interpTabs.ShowWindow(m_isCanvasMode ? SW_HIDE : SW_SHOW);
                m_lblInterp.ShowWindow(m_isCanvasMode ? SW_HIDE : SW_SHOW);
            }
        });
        y += mypaint::ui::LayoutMetrics::ScaleDip(38, m_dpi);

        const int lblW = mypaint::ui::LayoutMetrics::ScaleDip(70, m_dpi);
        const int editW = mypaint::ui::LayoutMetrics::ScaleDip(90, m_dpi);
        const int rowH = mypaint::ui::LayoutMetrics::ScaleDip(24, m_dpi);

        m_lblWidth.Create(L"Width (px):", WS_CHILD | WS_VISIBLE, CRect(pad, y + 3, pad + lblW, y + rowH), this, 9102);
        m_lblWidth.SetFont(&m_font);
        m_editWidth.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_NUMBER,
            CRect(pad + lblW + 6, y, pad + lblW + 6 + editW, y + rowH), this, 9103);
        m_editWidth.SetFont(&m_font);

        y += rowH + mypaint::ui::LayoutMetrics::ScaleDip(8, m_dpi);
        m_lblHeight.Create(L"Height (px):", WS_CHILD | WS_VISIBLE, CRect(pad, y + 3, pad + lblW, y + rowH), this, 9104);
        m_lblHeight.SetFont(&m_font);
        m_editHeight.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_NUMBER,
            CRect(pad + lblW + 6, y, pad + lblW + 6 + editW, y + rowH), this, 9105);
        m_editHeight.SetFont(&m_font);

        m_updating = true;
        wchar_t buf[32]{};
        std::swprintf(buf, 32, L"%d", m_origW);
        m_editWidth.SetWindowTextW(buf);
        std::swprintf(buf, 32, L"%d", m_origH);
        m_editHeight.SetWindowTextW(buf);
        m_updating = false;

        y += rowH + mypaint::ui::LayoutMetrics::ScaleDip(10, m_dpi);
        m_lockSwitch.CreateControl(this, CRect(pad, y, pad + mypaint::ui::LayoutMetrics::ScaleDip(170, m_dpi), y + mypaint::ui::LayoutMetrics::ScaleDip(26, m_dpi)),
            9106, L"Lock Aspect Ratio");
        m_lockSwitch.OnDpiChanged(m_dpi);
        m_lockSwitch.SetThemeMode(m_themeMode);
        m_lockSwitch.SetChecked(true, false, false);
        m_lockSwitch.SetOnToggled([this](bool locked) { m_lockAspect = locked; });

        y += mypaint::ui::LayoutMetrics::ScaleDip(32, m_dpi);
        m_lblInterp.Create(L"Sampling:", WS_CHILD | WS_VISIBLE, CRect(pad, y + 3, pad + lblW, y + rowH), this, 9107);
        m_lblInterp.SetFont(&m_font);
        m_interpTabs.CreateControl(this, CRect(pad + lblW + 6, y, pad + cw, y + mypaint::ui::LayoutMetrics::ScaleDip(26, m_dpi)), 9108);
        m_interpTabs.OnDpiChanged(m_dpi);
        m_interpTabs.SetThemeMode(m_themeMode);
        m_interpTabs.SetItems({ L"Bilinear", L"Nearest" });
        m_interpTabs.SetSelectedIndex(0, false, false);
        m_interpTabs.SetOnChanged([this](size_t idx) {
            m_interp = (idx == 1) ? mypaint::core::ResizeInterpolation::Nearest : mypaint::core::ResizeInterpolation::Bilinear;
        });

        const int btnW = mypaint::ui::LayoutMetrics::ScaleDip(78, m_dpi);
        const int btnH = mypaint::ui::LayoutMetrics::ScaleDip(26, m_dpi);
        const int btnY = h - mypaint::ui::LayoutMetrics::ScaleDip(70, m_dpi);
        m_btnOk.Create(L"Apply", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            CRect(pad + cw - btnW * 2 - mypaint::ui::LayoutMetrics::ScaleDip(8, m_dpi), btnY,
                  pad + cw - btnW - mypaint::ui::LayoutMetrics::ScaleDip(8, m_dpi), btnY + btnH),
            this, IDOK);
        m_btnCancel.Create(L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            CRect(pad + cw - btnW, btnY, pad + cw, btnY + btnH),
            this, IDCANCEL);
        m_btnOk.SetFont(&m_font);
        m_btnCancel.SetFont(&m_font);
        SetDefID(IDOK);
        return TRUE;
    }

    afx_msg void OnDestroy()
    {
        m_panelBgBrush.DeleteObject();
        m_editBgBrush.DeleteObject();
        CDialog::OnDestroy();
    }

    afx_msg BOOL OnEraseBkgnd(CDC* pDC)
    {
        if (pDC)
        {
            CRect rc;
            GetClientRect(&rc);
            const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
            pDC->FillSolidRect(&rc, mypaint::ui::Theme::ToColorRef(pal.panelSurface));
            return TRUE;
        }
        return CDialog::OnEraseBkgnd(pDC);
    }

    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
    {
        const auto& pal = mypaint::ui::Theme::GetPalette(m_themeMode);
        if (pDC)
        {
            if (nCtlColor == CTLCOLOR_EDIT)
            {
                pDC->SetTextColor(mypaint::ui::Theme::ToColorRef(pal.textPrimary));
                pDC->SetBkColor(mypaint::ui::Theme::ToColorRef(pal.elevatedSurface));
                if (m_editBgBrush.GetSafeHandle())
                {
                    return static_cast<HBRUSH>(m_editBgBrush.GetSafeHandle());
                }
            }
            else if (nCtlColor == CTLCOLOR_DLG || nCtlColor == CTLCOLOR_STATIC)
            {
                pDC->SetTextColor(mypaint::ui::Theme::ToColorRef(pal.textPrimary));
                pDC->SetBkColor(mypaint::ui::Theme::ToColorRef(pal.panelSurface));
                pDC->SetBkMode(TRANSPARENT);
                if (m_panelBgBrush.GetSafeHandle())
                {
                    return static_cast<HBRUSH>(m_panelBgBrush.GetSafeHandle());
                }
            }
        }
        return CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    }

    afx_msg void OnDrawItem(int /*nIDCtl*/, LPDRAWITEMSTRUCT lpDrawItem)
    {
        DrawThemedDialogButton(lpDrawItem, m_themeMode);
    }

    afx_msg void OnWidthChanged()
    {
        if (m_updating || !m_lockAspect || !m_editWidth.GetSafeHwnd() || !m_editHeight.GetSafeHwnd())
        {
            return;
        }
        CString s;
        m_editWidth.GetWindowTextW(s);
        const int w = _wtoi(s.GetString());
        if (w > 0)
        {
            const int h = (std::max)(1, static_cast<int>(std::lround(
                static_cast<double>(w) * static_cast<double>(m_origH) / static_cast<double>(m_origW))));
            m_updating = true;
            wchar_t buf[32]{};
            std::swprintf(buf, 32, L"%d", h);
            m_editHeight.SetWindowTextW(buf);
            m_updating = false;
        }
    }

    afx_msg void OnHeightChanged()
    {
        if (m_updating || !m_lockAspect || !m_editWidth.GetSafeHwnd() || !m_editHeight.GetSafeHwnd())
        {
            return;
        }
        CString s;
        m_editHeight.GetWindowTextW(s);
        const int h = _wtoi(s.GetString());
        if (h > 0)
        {
            const int w = (std::max)(1, static_cast<int>(std::lround(
                static_cast<double>(h) * static_cast<double>(m_origW) / static_cast<double>(m_origH))));
            m_updating = true;
            wchar_t buf[32]{};
            std::swprintf(buf, 32, L"%d", w);
            m_editWidth.SetWindowTextW(buf);
            m_updating = false;
        }
    }

    void OnOK() override
    {
        CString sw, sh;
        m_editWidth.GetWindowTextW(sw);
        m_editHeight.GetWindowTextW(sh);
        const int32_t w = (std::max)(1, (std::min)(16384, _wtoi(sw.GetString())));
        const int32_t h = (std::max)(1, (std::min)(16384, _wtoi(sh.GetString())));
        m_newW = w;
        m_newH = h;
        CDialog::OnOK();
    }

    DECLARE_MESSAGE_MAP()

private:
    EmptyDlgTemplate m_template{};
    UINT m_dpi = 96;
    mypaint::ui::ThemeMode m_themeMode = mypaint::ui::ThemeMode::Light;
    int32_t m_origW = 1;
    int32_t m_origH = 1;
    int32_t m_newW = 1;
    int32_t m_newH = 1;
    bool m_isCanvasMode = false;
    bool m_lockAspect = true;
    bool m_updating = false;
    mypaint::core::ResizeInterpolation m_interp = mypaint::core::ResizeInterpolation::Bilinear;

    CFont m_font;
    CBrush m_panelBgBrush;
    CBrush m_editBgBrush;
    mypaint::ui::controls::SegmentedTabs m_modeTabs;
    CStatic m_lblWidth;
    CStatic m_lblHeight;
    CStatic m_lblInterp;
    CEdit m_editWidth;
    CEdit m_editHeight;
    mypaint::ui::controls::InkSwitch m_lockSwitch;
    mypaint::ui::controls::SegmentedTabs m_interpTabs;
    CButton m_btnOk;
    CButton m_btnCancel;
};

BEGIN_MESSAGE_MAP(CResizeDocDlg, CDialog)
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_DRAWITEM()
    ON_EN_CHANGE(9103, &CResizeDocDlg::OnWidthChanged)
    ON_EN_CHANGE(9105, &CResizeDocDlg::OnHeightChanged)
END_MESSAGE_MAP()

} // namespace

BEGIN_MESSAGE_MAP(CMyPaintDlg, CDialog)
    ON_WM_CLOSE()
    ON_WM_DESTROY()
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
    ON_WM_TIMER()
    ON_MESSAGE(WM_DPICHANGED, &CMyPaintDlg::OnDpiChanged)
    ON_WM_DROPFILES()
    ON_COMMAND(ID_CMD_FILE_NEW, &CMyPaintDlg::OnCmdFileNew)
    ON_COMMAND(ID_CMD_FILE_OPEN, &CMyPaintDlg::OnCmdFileOpen)
    ON_COMMAND(ID_CMD_FILE_SAVE, &CMyPaintDlg::OnCmdFileSave)
    ON_COMMAND(ID_CMD_FILE_SAVE_AS, &CMyPaintDlg::OnCmdFileSaveAs)
    ON_COMMAND(ID_CMD_EDIT_UNDO, &CMyPaintDlg::OnCmdEditUndo)
    ON_COMMAND(ID_CMD_EDIT_REDO, &CMyPaintDlg::OnCmdEditRedo)
    ON_COMMAND(ID_CMD_VIEW_THEME, &CMyPaintDlg::OnCmdViewTheme)
    ON_COMMAND(ID_CMD_VIEW_GRID, &CMyPaintDlg::OnCmdViewGrid)
    ON_COMMAND(ID_CMD_VIEW_RULER, &CMyPaintDlg::OnCmdViewRuler)
    ON_COMMAND(ID_CMD_VIEW_ZOOM_FIT, &CMyPaintDlg::OnCmdViewZoomFit)
    ON_COMMAND(ID_CMD_VIEW_ZOOM_100, &CMyPaintDlg::OnCmdViewZoom100)
    ON_COMMAND(ID_CMD_EDIT_DESELECT, &CMyPaintDlg::OnCmdDeselect)
END_MESSAGE_MAP()

CMyPaintDlg::CMyPaintDlg(CWnd* pParent)
    : CDialog(IDD_MYPAINT_DIALOG, pParent)
{
    m_hIconBig = AfxGetApp()->LoadIcon(IDI_MYPAINT);
    m_hIconSmall = static_cast<HICON>(::LoadImageW(
        AfxGetResourceHandle(),
        MAKEINTRESOURCEW(IDI_MYPAINT),
        IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON),
        ::GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (!m_hIconSmall)
    {
        m_hIconSmall = m_hIconBig;
    }
}

void CMyPaintDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
}

BOOL CMyPaintDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg)
    {
        if (m_canvasView.HandleInlineTextKey(pMsg))
        {
            return TRUE;
        }

        if (IsFocusInEditControl())
        {
            return CDialog::PreTranslateMessage(pMsg);
        }

        if (m_hAccel && ::TranslateAccelerator(m_hWnd, m_hAccel, pMsg))
        {
            return TRUE;
        }

        if (pMsg->message == WM_KEYDOWN)
        {
            const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool alt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
            const UINT vk = static_cast<UINT>(pMsg->wParam);

            if (ctrl && !alt)
            {
                if (vk == 'A' && !shift) { OnCmdSelectAll(); return TRUE; }
                if (vk == 'I' && shift)  { OnCmdSelectInvert(); return TRUE; }
                if (vk == 'C' && !shift) { OnCmdEditCopy(); return TRUE; }
                if (vk == 'X' && !shift) { OnCmdEditCut(); return TRUE; }
                if (vk == 'V' && !shift) { OnCmdEditPaste(); return TRUE; }
            }
            else if (!ctrl && !alt && !shift)
            {
                if (vk == 'W')
                {
                    SelectActiveTool(mypaint::tools::ToolId::MagicWand);
                    return TRUE;
                }
                if (vk == 'X')
                {
                    OnCmdSwapColors();
                    return TRUE;
                }
                if (vk == VK_DELETE)
                {
                    OnCmdDeleteSelection();
                    return TRUE;
                }
                if (vk == VK_ESCAPE)
                {
                    if (m_canvasView.ActiveTool() && m_canvasView.ActiveTool()->IsActive())
                    {
                        m_canvasView.CancelActiveTool();
                        return TRUE;
                    }
                    if (m_document.Selection().HasSelection())
                    {
                        OnCmdDeselect();
                        return TRUE;
                    }
                }
                if (vk == VK_RETURN && m_canvasView.ActiveTool() && m_canvasView.ActiveTool()->IsActive())
                {
                    m_canvasView.CommitActiveTool();
                    return TRUE;
                }
            }
        }
    }
    return CDialog::PreTranslateMessage(pMsg);
}

BOOL CMyPaintDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetIcon(m_hIconBig, TRUE);
    SetIcon(m_hIconSmall, FALSE);
    DragAcceptFiles(TRUE);

    m_hAccel = ::LoadAcceleratorsW(AfxGetInstanceHandle(), MAKEINTRESOURCEW(IDR_MAIN_ACCEL));

    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;

    const int initW = mypaint::ui::LayoutMetrics::ScaleDip(1280, m_dpi);
    const int initH = mypaint::ui::LayoutMetrics::ScaleDip(820, m_dpi);
    SetWindowPos(nullptr, 0, 0, initW, initH, SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow();

    m_document.NewDocument(1280, 720, mypaint::core::ColorBGRA{ 255, 255, 255, 255 });

    CRect rcClient;
    GetClientRect(&rcClient);
    const auto layout = mypaint::ui::LayoutMetrics::Compute(rcClient.Width(), rcClient.Height(), m_dpi, true);

    m_ribbonBar.CreateBar(this, layout.ribbonRect, kRibbonBarId);
    m_layerPanel.CreatePanel(this, layout.layerPanelRect, kLayerPanelId);
    m_statusBar.CreateBar(this, layout.statusBarRect, kStatusBarId);
    m_canvasView.CreateView(this, layout.canvasRect, kCanvasViewId);

    m_ribbonBar.SetThemeMode(m_themeMode);
    m_layerPanel.SetThemeMode(m_themeMode);
    m_statusBar.SetThemeMode(m_themeMode);
    m_canvasView.SetThemeMode(m_themeMode);

    m_ribbonBar.OnDpiChanged(m_dpi);
    m_layerPanel.OnDpiChanged(m_dpi);
    m_statusBar.OnDpiChanged(m_dpi);
    m_canvasView.OnDpiChanged(m_dpi);

    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.BindMagicWandTool(&m_magicWandTool);
    m_ribbonBar.SyncMagicWandOptions(m_magicWandTool.Options());
    m_ribbonBar.SyncGrabCutOptions(m_canvasView.GrabCutMarkerIsFg(), m_canvasView.GrabCutMarkerSize());
    m_layerPanel.BindDocument(&m_document, &m_history);
    m_canvasView.SetActiveTool(mypaint::tools::ToolId::Brush);
    m_canvasView.SetColors(
        mypaint::core::ColorBGRA{ 33, 29, 26, 255 },
        mypaint::core::ColorBGRA{ 255, 255, 255, 255 });
    m_ribbonBar.SetColors(m_canvasView.PrimaryColor(), m_canvasView.SecondaryColor());

    WireUiCallbacks();
    ResetGrabCutSession(false);
    UpdateLayout();
    UpdateDwmTheme();
    SyncAllUiFromDocument();

    if (!m_initialFilePath.empty())
    {
        OpenDocumentFromPath(m_initialFilePath);
    }

    m_canvasView.SetFocus();
    return FALSE;
}

void CMyPaintDlg::WireUiCallbacks()
{
    m_ribbonBar.onCommand = [this](mypaint::ui::RibbonCommand cmd) {
        using RC = mypaint::ui::RibbonCommand;
        switch (cmd)
        {
        case RC::FileNew:       OnCmdFileNew(); break;
        case RC::FileOpen:      OnCmdFileOpen(); break;
        case RC::FileSave:      OnCmdFileSave(); break;
        case RC::FileSaveAs:    OnCmdFileSaveAs(); break;
        case RC::EditUndo:      OnCmdEditUndo(); break;
        case RC::EditRedo:      OnCmdEditRedo(); break;
        case RC::SelectAll:     OnCmdSelectAll(); break;
        case RC::SelectInvert:  OnCmdSelectInvert(); break;
        case RC::Deselect:      OnCmdDeselect(); break;
        case RC::DeleteSelection: OnCmdDeleteSelection(); break;
        case RC::CropToSelection: OnCmdCropToSelection(); break;
        case RC::Rotate90CCW:
        case RC::Rotate90CW:
        case RC::Rotate180:
        case RC::FlipHorizontal:
        case RC::FlipVertical:
            OnCmdTransform(cmd);
            break;
        case RC::ResizeDialog:  OnCmdResizeDialog(); break;
        case RC::Zoom100:       OnCmdViewZoom100(); break;
        case RC::ZoomFit:       OnCmdViewZoomFit(); break;
        case RC::ToggleTheme:   OnCmdViewTheme(); break;
        case RC::GrabCutAuto:   StartGrabCut(false); break;
        case RC::GrabCutRefine: StartGrabCut(true); break;
        case RC::GrabCutApply:  OnCmdGrabCutApply(); break;
        case RC::GrabCutExtract: OnCmdGrabCutExtract(); break;
        case RC::GrabCutToMask: OnCmdGrabCutToMask(); break;
        case RC::GrabCutCancelOrClear: OnCmdGrabCutCancelOrClear(); break;
        default: break;
        }
    };

    m_ribbonBar.onToolSelected = [this](mypaint::tools::ToolId id) {
        m_canvasView.SetActiveTool(id);
        if (id == mypaint::tools::ToolId::Pencil)
        {
            m_ribbonBar.SyncBrushOptions(
                m_canvasView.BrushTool().Style(),
                m_canvasView.BrushTool().Size(),
                m_canvasView.BrushTool().Opacity(),
                m_canvasView.BrushTool().AngleDeg(),
                m_canvasView.BrushTool().AntiAlias());
        }
        else if (id == mypaint::tools::ToolId::Brush || id == mypaint::tools::ToolId::Eraser)
        {
            m_ribbonBar.SyncBrushOptions(
                m_canvasView.BrushTool().Style(),
                m_canvasView.BrushTool().Size(),
                m_canvasView.BrushTool().Opacity(),
                m_canvasView.BrushTool().AngleDeg(),
                m_canvasView.BrushTool().AntiAlias());
        }
        else if (id == mypaint::tools::ToolId::Fill)
        {
            m_ribbonBar.SyncFillOptions(m_canvasView.FillTool().Tolerance());
        }
        else if (id == mypaint::tools::ToolId::Shape)
        {
            m_ribbonBar.SyncShapeOptions(
                m_canvasView.ShapeTool().GetShapeKind(),
                m_canvasView.ShapeTool().HasStroke(),
                m_canvasView.ShapeTool().HasFill(),
                m_canvasView.ShapeTool().StrokeWidth(),
                m_canvasView.ShapeTool().AntiAlias());
        }
        else if (id == mypaint::tools::ToolId::Text)
        {
            m_ribbonBar.SyncTextOptions(
                m_canvasView.TextTool().FontFamily(),
                m_canvasView.TextTool().FontSizePt(),
                m_canvasView.TextTool().Bold(),
                m_canvasView.TextTool().Italic(),
                m_canvasView.TextTool().Underline());
        }
        else if (id == mypaint::tools::ToolId::Picker)
        {
            m_ribbonBar.SyncPickerOptions(m_canvasView.PickerZoomTool().SampleAllLayers());
        }
        else if (id == mypaint::tools::ToolId::SelectRect || id == mypaint::tools::ToolId::SelectLasso)
        {
            m_ribbonBar.SyncSelectOptions(m_canvasView.SelectTool().Interpolation());
        }
        else if (id == mypaint::tools::ToolId::MagicWand)
        {
            m_ribbonBar.SyncMagicWandOptions(m_magicWandTool.Options());
        }
        else if (id == mypaint::tools::ToolId::GrabCutMarker)
        {
            EnsureGrabCutSessionMatchesDoc();
            m_ribbonBar.SyncGrabCutOptions(m_canvasView.GrabCutMarkerIsFg(), m_canvasView.GrabCutMarkerSize());
            SyncGrabCutUiState();
        }
    };

    m_ribbonBar.onShapeKindSelected = [this](mypaint::tools::ShapeKind kind) {
        m_canvasView.ShapeTool().SetShapeKind(kind);
    };

    m_ribbonBar.onColorsChanged = [this](mypaint::core::ColorBGRA pri, mypaint::core::ColorBGRA sec) {
        m_canvasView.SetColors(pri, sec);
    };

    m_ribbonBar.onBrushOptionsChanged = [this](mypaint::tools::BrushStyle style, int32_t size, float opacity, float angleDeg, bool aa) {
        m_canvasView.BrushTool().SetBrushStyle(style);
        m_canvasView.BrushTool().SetSize(size);
        m_canvasView.BrushTool().SetOpacity(opacity);
        m_canvasView.BrushTool().SetAngleDeg(angleDeg);
        m_canvasView.BrushTool().SetAntiAlias(aa);
        m_canvasView.Invalidate(FALSE);
    };

    m_ribbonBar.onFillToleranceChanged = [this](int32_t tol) {
        m_canvasView.FillTool().SetTolerance(tol);
    };

    m_ribbonBar.onShapeOptionsChanged = [this](mypaint::tools::ShapeKind kind, bool hasStroke, bool hasFill, int32_t width, bool aa) {
        m_canvasView.ShapeTool().SetShapeKind(kind);
        m_canvasView.ShapeTool().SetHasStroke(hasStroke);
        m_canvasView.ShapeTool().SetHasFill(hasFill);
        m_canvasView.ShapeTool().SetStrokeWidth(width);
        m_canvasView.ShapeTool().SetAntiAlias(aa);
    };

    m_ribbonBar.onTextOptionsChanged = [this](const std::wstring& family, float sizePt, bool bold, bool italic, bool underline) {
        m_canvasView.TextTool().SetFontFamily(family);
        m_canvasView.TextTool().SetFontSizePt(sizePt);
        m_canvasView.TextTool().SetBold(bold);
        m_canvasView.TextTool().SetItalic(italic);
        m_canvasView.TextTool().SetUnderline(underline);
        m_canvasView.SyncInlineTextEditAppearance();
    };

    m_ribbonBar.onPickerSampleAllChanged = [this](bool sampleAll) {
        m_canvasView.PickerZoomTool().SetSampleAllLayers(sampleAll);
    };

    m_ribbonBar.onSelectInterpChanged = [this](mypaint::core::ResizeInterpolation interp) {
        m_canvasView.SelectTool().SetInterpolation(interp);
    };

    m_ribbonBar.onMagicWandOptionsChanged = [this](const mypaint::tools::MagicWandOptions& opts) {
        m_magicWandTool.SetOptions(opts);
    };

    m_ribbonBar.onGrabCutBrushModeChanged = [this](bool isFgBrush) {
        m_canvasView.SetGrabCutMarkerOptions(isFgBrush, m_canvasView.GrabCutMarkerSize());
    };

    m_ribbonBar.onGrabCutMarkerSizeChanged = [this](int32_t markerSize) {
        m_canvasView.SetGrabCutMarkerOptions(m_canvasView.GrabCutMarkerIsFg(), markerSize);
    };

    m_canvasView.SetOnGrabCutStrokeFinished([this]() {
        SyncGrabCutUiState();
    });

    m_ribbonBar.onRulerToggled = [this](bool show) {
        m_canvasView.SetShowRulers(show);
    };

    m_ribbonBar.onGridToggled = [this](bool show) {
        m_canvasView.SetShowGridlines(show);
    };

    m_layerPanel.SetOnLayersChanged([this](bool fullCanvasInvalidation) {
        if (fullCanvasInvalidation)
        {
            m_canvasView.InvalidateFullDocument();
        }
        m_ribbonBar.SetUndoRedoEnabled(m_history.CanUndo(), m_history.CanRedo());
        UpdateWindowTitle();
    });

    m_layerPanel.SetOnOpacityPreview([this]() {
        m_canvasView.InvalidateFullDocumentCompositeOnly();
    });

    m_statusBar.SetOnZoomChanged([this](float zoom) {
        m_canvasView.SetZoom(zoom);
    });

    m_canvasView.SetOnDocumentChanged([this]() {
        m_layerPanel.InvalidateActiveLayerThumb();
        m_ribbonBar.SetUndoRedoEnabled(m_history.CanUndo(), m_history.CanRedo());
        m_ribbonBar.SetHasSelection(m_document.Selection().HasSelection());
        UpdateWindowTitle();
    });

    m_canvasView.SetOnStrokeStarted([this]() {
        m_document.SetModified(true);
        UpdateWindowTitle();
    });

    m_canvasView.SetOnViewportChanged([this]() {
        m_statusBar.SetZoom(m_canvasView.GetZoom());
        UpdateWindowTitle();
    });

    m_canvasView.SetOnSelectionChanged([this]() {
        const auto& sel = m_document.Selection();
        m_statusBar.SetSelectionRect(sel.Bounds(), sel.HasSelection());
        m_ribbonBar.SetHasSelection(sel.HasSelection());
        m_ribbonBar.SetUndoRedoEnabled(m_history.CanUndo(), m_history.CanRedo());
        UpdateWindowTitle();
    });

    m_canvasView.SetOnCursorMoved([this](std::optional<mypaint::core::PointI> pos) {
        m_statusBar.SetCursorDocPos(pos);
    });

    m_canvasView.SetOnColorPicked([this](mypaint::core::ColorBGRA c, bool /*isPrimary*/) {
        m_ribbonBar.SetColors(m_canvasView.PrimaryColor(), m_canvasView.SecondaryColor());
        m_ribbonBar.PushRecentColor(c);
    });
}

void CMyPaintDlg::SyncAllUiFromDocument()
{
    m_layerPanel.RefreshFromDocument();
    m_statusBar.SetCanvasSize(m_document.Width(), m_document.Height());
    m_statusBar.SetSelectionRect(m_document.Selection().Bounds(), m_document.Selection().HasSelection());
    m_statusBar.SetZoom(m_canvasView.GetZoom());
    m_ribbonBar.SetUndoRedoEnabled(m_history.CanUndo(), m_history.CanRedo());
    m_ribbonBar.SetHasSelection(m_document.Selection().HasSelection());
    m_ribbonBar.SetRulerChecked(m_canvasView.ShowRulers());
    m_ribbonBar.SetGridChecked(m_canvasView.ShowGridlines());
    UpdateWindowTitle();
}

void CMyPaintDlg::OnOK()
{
    // Intentional no-op: Enter must not close the application.
}

void CMyPaintDlg::OnCancel()
{
    // Intentional no-op: Escape must not close the application.
}

void CMyPaintDlg::OnClose()
{
    m_canvasView.CommitActiveTool();
    if (!ConfirmDiscardOrSave())
    {
        return;
    }
    EndDialog(IDCANCEL);
}

void CMyPaintDlg::OnDestroy()
{
    if (m_grabCutTimerRunning && m_hWnd)
    {
        KillTimer(kRemoveBgPollTimerId);
        m_grabCutTimerRunning = false;
    }
    m_removeBgWorker.Cancel();
    m_removeBgWorker.Wait();
    CDialog::OnDestroy();
}

void CMyPaintDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == kRemoveBgPollTimerId)
    {
        if (m_removeBgWorker.IsRunning())
        {
            m_canvasView.SetGrabCutBusy(true, m_removeBgWorker.Progress());
        }
        else
        {
            if (m_grabCutTimerRunning && m_hWnd)
            {
                KillTimer(kRemoveBgPollTimerId);
                m_grabCutTimerRunning = false;
            }
            m_canvasView.SetGrabCutBusy(false, 0.0f);

            mypaint::vision::GrabCutResult res;
            mypaint::vision::GrabCutSessionState newState;
            if (m_removeBgWorker.TakeResult(res, newState))
            {
                const size_t expectedSize =
                    static_cast<size_t>((std::max)(0, m_document.Width())) *
                    static_cast<size_t>((std::max)(0, m_document.Height()));
                if (res.success && !res.cancelled && res.alphaMask.size() == expectedSize)
                {
                    m_grabCutState = std::move(newState);
                    m_grabCutAlpha = std::move(res.alphaMask);
                    m_canvasView.InvalidateGrabCutOverlay();
                }
            }
            SyncGrabCutUiState();
        }
        return;
    }
    CDialog::OnTimer(nIDEvent);
}

void CMyPaintDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialog::OnSize(nType, cx, cy);
    if (nType == SIZE_MINIMIZED || cx <= 0 || cy <= 0)
    {
        return;
    }
    UpdateLayout();
}

void CMyPaintDlg::OnGetMinMaxInfo(MINMAXINFO* lpMMI)
{
    CDialog::OnGetMinMaxInfo(lpMMI);
    if (!lpMMI)
    {
        return;
    }
    const UINT winDpi = (m_hWnd != nullptr) ? ::GetDpiForWindow(m_hWnd) : 0u;
    const UINT dpi = (winDpi != 0u) ? winDpi : 96u;
    const int minClientW = mypaint::ui::LayoutMetrics::ScaleDip(800, dpi);
    const int minClientH = mypaint::ui::LayoutMetrics::ScaleDip(540, dpi);
    RECT rc{ 0, 0, minClientW, minClientH };
    const DWORD style = (m_hWnd != nullptr)
        ? static_cast<DWORD>(GetStyle())
        : (WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    const DWORD exStyle = (m_hWnd != nullptr)
        ? static_cast<DWORD>(GetExStyle())
        : WS_EX_APPWINDOW;
    if (::AdjustWindowRectExForDpi(&rc, style, FALSE, exStyle, dpi))
    {
        lpMMI->ptMinTrackSize.x = (std::max)(lpMMI->ptMinTrackSize.x, rc.right - rc.left);
        lpMMI->ptMinTrackSize.y = (std::max)(lpMMI->ptMinTrackSize.y, rc.bottom - rc.top);
    }
}

LRESULT CMyPaintDlg::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    const UINT newDpi = HIWORD(wParam);
    m_dpi = (newDpi == 0) ? 96u : newDpi;

    const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
    if (suggested)
    {
        ::SetWindowPos(
            m_hWnd,
            nullptr,
            suggested->left,
            suggested->top,
            suggested->right - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }

    UpdateLayout();
    UpdateDwmTheme();
    if (m_ribbonBar.GetSafeHwnd())  m_ribbonBar.OnDpiChanged(m_dpi);
    if (m_layerPanel.GetSafeHwnd()) m_layerPanel.OnDpiChanged(m_dpi);
    if (m_statusBar.GetSafeHwnd())  m_statusBar.OnDpiChanged(m_dpi);
    if (m_canvasView.GetSafeHwnd()) m_canvasView.OnDpiChanged(m_dpi);
    return 0;
}

void CMyPaintDlg::OnDropFiles(HDROP hDropInfo)
{
    wchar_t filePath[MAX_PATH]{};
    const UINT count = ::DragQueryFileW(hDropInfo, 0xFFFFFFFFu, nullptr, 0);
    bool hasFile = false;
    if (count > 0)
    {
        if (::DragQueryFileW(hDropInfo, 0, filePath, MAX_PATH) > 0)
        {
            hasFile = true;
        }
    }
    ::DragFinish(hDropInfo);

    if (hasFile && ConfirmDiscardOrSave())
    {
        OpenDocumentFromPath(filePath);
    }
}

void CMyPaintDlg::OnCmdFileNew()
{
    m_canvasView.CommitActiveTool();
    if (!ConfirmDiscardOrSave())
    {
        return;
    }
    m_document.NewDocument(1280, 720, mypaint::core::ColorBGRA{ 255, 255, 255, 255 });
    m_history.Clear();
    m_currentFilePath.clear();
    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.BindMagicWandTool(&m_magicWandTool);
    m_ribbonBar.SyncMagicWandOptions(m_magicWandTool.Options());
    m_layerPanel.BindDocument(&m_document, &m_history);
    m_canvasView.ResetZoomAndCenter();
    ResetGrabCutSession(true);
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdFileOpen()
{
    m_canvasView.CommitActiveTool();
    if (!ConfirmDiscardOrSave())
    {
        return;
    }

    static constexpr wchar_t kFilter[] =
        L"Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff|"
        L"PNG (*.png)|*.png|"
        L"JPEG (*.jpg;*.jpeg)|*.jpg;*.jpeg|"
        L"Bitmap (*.bmp)|*.bmp|"
        L"GIF (*.gif)|*.gif|"
        L"TIFF (*.tif;*.tiff)|*.tif;*.tiff|"
        L"All Files (*.*)|*.*||";

    CFileDialog dlg(TRUE, nullptr, nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY, kFilter, this);
    if (dlg.DoModal() == IDOK)
    {
        OpenDocumentFromPath(dlg.GetPathName().GetString());
    }
}

void CMyPaintDlg::OnCmdFileSave()
{
    m_canvasView.CommitActiveTool();
    SaveDocument(false);
}

void CMyPaintDlg::OnCmdFileSaveAs()
{
    m_canvasView.CommitActiveTool();
    SaveDocument(true);
}

void CMyPaintDlg::OnCmdEditUndo()
{
    m_canvasView.CancelActiveTool();
    if (m_history.Undo(m_document))
    {
        EnsureGrabCutSessionMatchesDoc();
        m_canvasView.InvalidateFullDocument();
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdEditRedo()
{
    m_canvasView.CancelActiveTool();
    if (m_history.Redo(m_document))
    {
        EnsureGrabCutSessionMatchesDoc();
        m_canvasView.InvalidateFullDocument();
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdViewTheme()
{
    m_themeMode = (m_themeMode == mypaint::ui::ThemeMode::Light)
        ? mypaint::ui::ThemeMode::Dark
        : mypaint::ui::ThemeMode::Light;
    if (m_ribbonBar.GetSafeHwnd())  m_ribbonBar.SetThemeMode(m_themeMode);
    if (m_layerPanel.GetSafeHwnd()) m_layerPanel.SetThemeMode(m_themeMode);
    if (m_statusBar.GetSafeHwnd())  m_statusBar.SetThemeMode(m_themeMode);
    if (m_canvasView.GetSafeHwnd()) m_canvasView.SetThemeMode(m_themeMode);
    UpdateDwmTheme();
}

void CMyPaintDlg::OnCmdViewGrid()
{
    const bool next = !m_canvasView.ShowGridlines();
    m_canvasView.SetShowGridlines(next);
    m_ribbonBar.SetGridChecked(next);
}

void CMyPaintDlg::OnCmdViewRuler()
{
    const bool next = !m_canvasView.ShowRulers();
    m_canvasView.SetShowRulers(next);
    m_ribbonBar.SetRulerChecked(next);
}

void CMyPaintDlg::OnCmdViewZoomFit()
{
    m_canvasView.ZoomToFit();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdViewZoom100()
{
    m_canvasView.ZoomTo100();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdSelectAll()
{
    m_canvasView.CommitActiveTool();
    auto before = m_document.Selection();
    m_document.Selection().SelectAll();
    auto after = m_document.Selection();
    m_history.Push(std::make_unique<mypaint::core::SelectionChangeCommand>(
        std::move(before), std::move(after), L"Select All"));
    m_document.SetModified(true);
    m_canvasView.RefreshSelectionOverlay();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdSelectInvert()
{
    m_canvasView.CommitActiveTool();
    if (!m_document.Selection().HasSelection())
    {
        return;
    }
    auto before = m_document.Selection();
    m_document.Selection().Invert();
    auto after = m_document.Selection();
    m_history.Push(std::make_unique<mypaint::core::SelectionChangeCommand>(
        std::move(before), std::move(after), L"Invert Selection"));
    m_document.SetModified(true);
    m_canvasView.RefreshSelectionOverlay();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdDeselect()
{
    m_canvasView.CommitActiveTool();
    if (!m_document.Selection().HasSelection())
    {
        return;
    }
    auto before = m_document.Selection();
    m_document.Selection().Clear();
    auto after = m_document.Selection();
    m_history.Push(std::make_unique<mypaint::core::SelectionChangeCommand>(
        std::move(before), std::move(after), L"Deselect"));
    m_document.SetModified(true);
    m_canvasView.RefreshSelectionOverlay();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdEditCopy()
{
    m_canvasView.CommitActiveTool();
    const mypaint::core::Layer* layer = m_document.ActiveLayer();
    if (!layer || !layer->buffer.IsValid())
    {
        return;
    }

    const auto& sel = m_document.Selection();
    if (!sel.HasSelection())
    {
        mypaint::core::ImageIO::CopyToClipboard(m_hWnd, layer->buffer);
        return;
    }

    const mypaint::core::RectI docBounds{ 0, 0, layer->buffer.Width(), layer->buffer.Height() };
    const mypaint::core::RectI bounds = sel.Bounds().Intersect(docBounds);
    if (bounds.IsEmpty())
    {
        return;
    }

    mypaint::core::PixelBuffer copyBuf(bounds.w, bounds.h, mypaint::core::ColorBGRA{ 0, 0, 0, 0 });
    for (int32_t y = bounds.y; y < bounds.Bottom(); ++y)
    {
        for (int32_t x = bounds.x; x < bounds.Right(); ++x)
        {
            const uint8_t sa = sel.GetAlpha(x, y);
            if (sa == 0) continue;
            const auto sp = layer->buffer.GetPixel(x, y);
            if (sp.a == 0) continue;
            const uint8_t a = (sa == 255) ? sp.a : static_cast<uint8_t>((static_cast<uint32_t>(sp.a) * sa + 127U) / 255U);
            copyBuf.SetPixel(x - bounds.x, y - bounds.y, mypaint::core::ColorBGRA{ sp.b, sp.g, sp.r, a });
        }
    }
    copyBuf.ClearDirty();
    mypaint::core::ImageIO::CopyToClipboard(m_hWnd, copyBuf);
}

void CMyPaintDlg::OnCmdEditCut()
{
    OnCmdEditCopy();
    if (m_document.Selection().HasSelection())
    {
        OnCmdDeleteSelection();
    }
    else if (mypaint::core::Layer* layer = m_document.ActiveLayer())
    {
        if (!layer->locked && layer->buffer.IsValid())
        {
            const mypaint::core::RectI full{ 0, 0, layer->buffer.Width(), layer->buffer.Height() };
            auto beforeSlice = layer->buffer.CopyRegion(full);
            layer->buffer.Clear(mypaint::core::ColorBGRA{ 0, 0, 0, 0 });
            auto afterSlice = layer->buffer.CopyRegion(full);
            m_history.Push(std::make_unique<mypaint::core::PixelTileDeltaCommand>(
                layer->id, full, std::move(beforeSlice), std::move(afterSlice), L"Cut"));
            m_document.Composite();
            m_document.SetModified(true);
            m_canvasView.InvalidateFullDocument();
            SyncAllUiFromDocument();
        }
    }
}

void CMyPaintDlg::OnCmdEditPaste()
{
    m_canvasView.CommitActiveTool();
    mypaint::core::PixelBuffer pasted;
    if (!mypaint::core::ImageIO::PasteFromClipboard(m_hWnd, pasted) || !pasted.IsValid())
    {
        return;
    }

    auto before = m_document.CaptureSnapshot();
    wchar_t nameBuf[64]{};
    std::swprintf(nameBuf, 64, L"Pasted Layer %zu", m_document.LayerCount() + 1);
    const size_t newIdx = m_document.AddLayer(nameBuf, m_document.ActiveLayerIndex() + 1, mypaint::core::ColorBGRA{ 0, 0, 0, 0 });
    if (mypaint::core::Layer* dst = m_document.GetLayer(newIdx))
    {
        const int32_t pasteX = (std::max)(0, (m_document.Width() - pasted.Width()) / 2);
        const int32_t pasteY = (std::max)(0, (m_document.Height() - pasted.Height()) / 2);
        dst->buffer.PasteRegion(pasted, pasteX, pasteY);
        dst->buffer.ClearDirty();
    }

    auto after = m_document.CaptureSnapshot();
    m_history.Push(std::make_unique<mypaint::core::DocumentSnapshotCommand>(
        std::move(before), std::move(after), L"Paste Layer"));
    m_document.Composite();
    m_document.SetModified(true);
    m_canvasView.InvalidateFullDocument();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdDeleteSelection()
{
    if (m_canvasView.DeleteActiveSelection())
    {
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdCropToSelection()
{
    m_canvasView.CommitActiveTool();
    const auto& sel = m_document.Selection();
    if (!sel.HasSelection() || sel.Bounds().IsEmpty())
    {
        return;
    }
    const mypaint::core::RectI docBounds{ 0, 0, m_document.Width(), m_document.Height() };
    const mypaint::core::RectI cropRc = sel.Bounds().Intersect(docBounds);
    if (cropRc.IsEmpty())
    {
        return;
    }

    auto before = m_document.CaptureSnapshot();
    m_document.Crop(cropRc);
    auto after = m_document.CaptureSnapshot();
    m_history.Push(std::make_unique<mypaint::core::DocumentSnapshotCommand>(
        std::move(before), std::move(after), L"Crop to Selection"));
    m_document.SetModified(true);
    ResetGrabCutSession(true);
    m_canvasView.InvalidateFullDocument();
    m_canvasView.ZoomToFit();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdTransform(mypaint::ui::RibbonCommand cmd)
{
    m_canvasView.CommitActiveTool();
    auto before = m_document.CaptureSnapshot();
    std::wstring desc = L"Transform";

    using RC = mypaint::ui::RibbonCommand;
    switch (cmd)
    {
    case RC::Rotate90CCW:   m_document.Rotate90CCW(); desc = L"Rotate 90 CCW"; break;
    case RC::Rotate90CW:    m_document.Rotate90CW(); desc = L"Rotate 90 CW"; break;
    case RC::Rotate180:     m_document.Rotate180(); desc = L"Rotate 180"; break;
    case RC::FlipHorizontal: m_document.FlipHorizontal(); desc = L"Flip Horizontal"; break;
    case RC::FlipVertical:  m_document.FlipVertical(); desc = L"Flip Vertical"; break;
    default: return;
    }

    auto after = m_document.CaptureSnapshot();
    m_history.Push(std::make_unique<mypaint::core::DocumentSnapshotCommand>(
        std::move(before), std::move(after), desc));
    m_document.SetModified(true);
    ResetGrabCutSession(true);
    m_canvasView.InvalidateFullDocument();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdResizeDialog()
{
    m_canvasView.CommitActiveTool();
    CResizeDocDlg dlg(this, m_dpi, m_themeMode, m_document.Width(), m_document.Height());
    if (dlg.DoModal() != IDOK)
    {
        return;
    }
    const int32_t nw = dlg.NewWidth();
    const int32_t nh = dlg.NewHeight();
    if (nw == m_document.Width() && nh == m_document.Height())
    {
        return;
    }

    auto before = m_document.CaptureSnapshot();
    std::wstring desc;
    if (dlg.IsCanvasResize())
    {
        const int32_t offX = (nw - m_document.Width()) / 2;
        const int32_t offY = (nh - m_document.Height()) / 2;
        m_document.ResizeCanvas(nw, nh, offX, offY);
        desc = L"Resize Canvas";
    }
    else
    {
        m_document.ResizeImage(nw, nh, dlg.Interpolation());
        desc = L"Resize Image";
    }

    auto after = m_document.CaptureSnapshot();
    m_history.Push(std::make_unique<mypaint::core::DocumentSnapshotCommand>(
        std::move(before), std::move(after), desc));
    m_document.SetModified(true);
    ResetGrabCutSession(true);
    m_canvasView.InvalidateFullDocument();
    m_canvasView.ZoomToFit();
    SyncAllUiFromDocument();
}

void CMyPaintDlg::OnCmdSwapColors()
{
    m_canvasView.SwapColors();
    m_ribbonBar.SetColors(m_canvasView.PrimaryColor(), m_canvasView.SecondaryColor());
}

void CMyPaintDlg::SelectActiveTool(mypaint::tools::ToolId id)
{
    m_ribbonBar.SetActiveTool(id);
    if (m_ribbonBar.onToolSelected)
    {
        m_ribbonBar.onToolSelected(id);
    }
    else
    {
        m_canvasView.SetActiveTool(id);
    }
}

bool CMyPaintDlg::ConfirmDiscardOrSave()
{
    if (!m_document.IsModified())
    {
        return true;
    }

    const int choice = ::MessageBoxW(
        m_hWnd,
        L"You have unsaved changes. Save before continuing?",
        L"MyPaint",
        MB_YESNOCANCEL | MB_ICONWARNING);

    if (choice == IDYES)
    {
        return SaveDocument(false);
    }
    return choice == IDNO;
}

bool CMyPaintDlg::OpenDocumentFromPath(const std::wstring& path)
{
    mypaint::core::PixelBuffer loaded;
    std::wstring err;
    if (!mypaint::core::ImageIO::LoadFromFile(path, loaded, &err))
    {
        const std::wstring msg = err.empty() ? (L"Failed to open image:\n" + path) : err;
        ::MessageBoxW(m_hWnd, msg.c_str(), L"MyPaint - Open Error", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!m_document.NewDocument(loaded.Width(), loaded.Height(), mypaint::core::ColorBGRA{ 0, 0, 0, 0 }))
    {
        ::MessageBoxW(m_hWnd, L"Failed to allocate document buffer.", L"MyPaint - Open Error", MB_OK | MB_ICONERROR);
        return false;
    }

    if (mypaint::core::Layer* active = m_document.ActiveLayer())
    {
        active->buffer = std::move(loaded);
        active->buffer.ClearDirty();
    }
    m_document.SetModified(false);
    m_document.Composite();
    m_history.Clear();
    m_currentFilePath = path;

    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.BindMagicWandTool(&m_magicWandTool);
    m_ribbonBar.SyncMagicWandOptions(m_magicWandTool.Options());
    m_layerPanel.BindDocument(&m_document, &m_history);
    m_canvasView.ZoomToFit();
    ResetGrabCutSession(true);
    SyncAllUiFromDocument();
    return true;
}

bool CMyPaintDlg::SaveDocument(bool saveAs)
{
    std::wstring targetPath = m_currentFilePath;
    mypaint::core::ImageFormat chosenFormat = mypaint::core::ImageFormat::Unknown;

    if (saveAs || targetPath.empty())
    {
        static constexpr wchar_t kSaveFilter[] =
            L"PNG (*.png)|*.png|"
            L"JPEG (*.jpg;*.jpeg)|*.jpg;*.jpeg|"
            L"Bitmap (*.bmp)|*.bmp|"
            L"GIF (*.gif)|*.gif|"
            L"TIFF (*.tif;*.tiff)|*.tif;*.tiff||";

        const wchar_t* initialName = targetPath.empty() ? L"Untitled.png" : targetPath.c_str();
        CFileDialog dlg(FALSE, L"png", initialName, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, kSaveFilter, this);
        if (dlg.DoModal() != IDOK)
        {
            return false;
        }
        targetPath = dlg.GetPathName().GetString();
        chosenFormat = mypaint::core::ImageIO::DetectFormatFromExtension(targetPath);
        if (chosenFormat == mypaint::core::ImageFormat::Unknown)
        {
            chosenFormat = FormatFromFilterIndex(dlg.m_ofn.nFilterIndex);
            targetPath += ExtensionForFormat(chosenFormat);
        }
    }
    else
    {
        chosenFormat = mypaint::core::ImageIO::DetectFormatFromExtension(targetPath);
        if (chosenFormat == mypaint::core::ImageFormat::Unknown)
        {
            chosenFormat = mypaint::core::ImageFormat::Png;
        }
    }

    int jpegQual = m_lastJpegQuality;
    if (chosenFormat == mypaint::core::ImageFormat::Jpeg && (saveAs || m_currentFilePath.empty()))
    {
        CJpegQualityDlg qDlg(this, m_dpi, m_themeMode, m_lastJpegQuality);
        if (qDlg.DoModal() != IDOK)
        {
            return false;
        }
        jpegQual = qDlg.Quality();
        m_lastJpegQuality = jpegQual;
    }

    m_document.Composite();
    mypaint::core::SaveOptions opts;
    opts.format = chosenFormat;
    opts.jpegQuality = jpegQual;

    std::wstring err;
    if (!mypaint::core::ImageIO::SaveToFile(targetPath, m_document.CompositeBuffer(), opts, &err))
    {
        const std::wstring msg = err.empty() ? (L"Failed to save image:\n" + targetPath) : err;
        ::MessageBoxW(m_hWnd, msg.c_str(), L"MyPaint - Save Error", MB_OK | MB_ICONERROR);
        return false;
    }

    m_currentFilePath = targetPath;
    m_document.SetModified(false);
    UpdateWindowTitle();
    return true;
}

void CMyPaintDlg::UpdateLayout()
{
    if (!m_canvasView.GetSafeHwnd())
    {
        return;
    }
    CRect rcClient;
    GetClientRect(&rcClient);
    const auto layout = mypaint::ui::LayoutMetrics::Compute(
        rcClient.Width(),
        rcClient.Height(),
        m_dpi,
        true);

    auto moveChild = [](CWnd& w, const RECT& r) {
        if (w.GetSafeHwnd())
        {
            w.MoveWindow(r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
            w.Invalidate(FALSE);
        }
    };

    moveChild(m_ribbonBar, layout.ribbonRect);
    moveChild(m_layerPanel, layout.layerPanelRect);
    moveChild(m_statusBar, layout.statusBarRect);
    moveChild(m_canvasView, layout.canvasRect);
}

void CMyPaintDlg::UpdateDwmTheme()
{
    ApplyDwmThemeToWindow(m_hWnd, m_themeMode);
}

void CMyPaintDlg::UpdateWindowTitle()
{
    if (!m_hWnd)
    {
        return;
    }
    std::wstring name = L"Untitled";
    if (!m_currentFilePath.empty())
    {
        const wchar_t* fileName = ::PathFindFileNameW(m_currentFilePath.c_str());
        if (fileName && *fileName)
        {
            name = fileName;
        }
    }
    const int zoomPct = static_cast<int>(std::lround(m_canvasView.GetZoom() * 100.0f));
    wchar_t buf[512]{};
    std::swprintf(
        buf,
        512,
        L"MyPaint - %ls%ls (%dx%d, %d%%)",
        name.c_str(),
        m_document.IsModified() ? L"*" : L"",
        m_document.Width(),
        m_document.Height(),
        zoomPct);
    SetWindowTextW(buf);
}

bool CMyPaintDlg::HasGrabCutUserStrokes() const noexcept
{
    for (mypaint::vision::TrimapLabel lbl : m_grabCutTrimap)
    {
        if (lbl == mypaint::vision::TrimapLabel::GC_FGD ||
            lbl == mypaint::vision::TrimapLabel::GC_BGD)
        {
            return true;
        }
    }
    return false;
}

void CMyPaintDlg::SyncGrabCutUiState()
{
    m_ribbonBar.SetGrabCutState(
        m_removeBgWorker.IsRunning(),
        m_grabCutState.initialized,
        !m_grabCutAlpha.empty(),
        HasGrabCutUserStrokes());
}

void CMyPaintDlg::ResetGrabCutSession(bool cancelRunningWorker)
{
    if (m_grabCutTimerRunning && m_hWnd)
    {
        KillTimer(kRemoveBgPollTimerId);
        m_grabCutTimerRunning = false;
    }
    if (cancelRunningWorker)
    {
        m_removeBgWorker.Cancel();
        m_removeBgWorker.Wait();
    }

    m_grabCutState = mypaint::vision::GrabCutSessionState{};
    m_grabCutSourceCopy = mypaint::core::PixelBuffer{};
    m_grabCutAlpha.clear();

    m_grabCutDocW = m_document.Width();
    m_grabCutDocH = m_document.Height();
    const size_t total =
        static_cast<size_t>((std::max)(0, m_grabCutDocW)) *
        static_cast<size_t>((std::max)(0, m_grabCutDocH));
    m_grabCutTrimap.assign(total, mypaint::vision::TrimapLabel::GC_PR_BGD);

    m_canvasView.BindGrabCutBuffers(&m_grabCutTrimap, &m_grabCutAlpha, m_grabCutDocW, m_grabCutDocH);
    m_canvasView.SetGrabCutBusy(false, 0.0f);
    m_canvasView.InvalidateGrabCutOverlay();
    SyncGrabCutUiState();
}

void CMyPaintDlg::EnsureGrabCutSessionMatchesDoc()
{
    const int32_t docW = m_document.Width();
    const int32_t docH = m_document.Height();
    const size_t expected =
        static_cast<size_t>((std::max)(0, docW)) *
        static_cast<size_t>((std::max)(0, docH));
    if (m_grabCutDocW != docW || m_grabCutDocH != docH || m_grabCutTrimap.size() != expected)
    {
        ResetGrabCutSession(true);
    }
}

void CMyPaintDlg::StartGrabCut(bool refine)
{
    if (m_removeBgWorker.IsRunning())
    {
        return;
    }
    m_canvasView.CommitActiveTool();
    EnsureGrabCutSessionMatchesDoc();

    const int32_t w = m_document.Width();
    const int32_t h = m_document.Height();
    if (w <= 0 || h <= 0)
    {
        return;
    }

    const bool canRefine = refine &&
        m_grabCutState.initialized &&
        m_grabCutState.origW == w &&
        m_grabCutState.origH == h &&
        m_grabCutSourceCopy.IsValid() &&
        m_grabCutSourceCopy.Width() == w &&
        m_grabCutSourceCopy.Height() == h;

    if (!canRefine)
    {
        m_grabCutAlpha.clear();
        std::fill(m_grabCutTrimap.begin(), m_grabCutTrimap.end(), mypaint::vision::TrimapLabel::GC_PR_BGD);
        m_canvasView.InvalidateGrabCutOverlay();

        const mypaint::core::RectI fullRect{ 0, 0, w, h };
        if (const mypaint::core::Layer* active = m_document.ActiveLayer();
            active && active->buffer.IsValid() &&
            active->buffer.Width() == w && active->buffer.Height() == h)
        {
            m_grabCutSourceCopy = active->buffer.CopyRegion(fullRect);
        }
        else
        {
            m_document.Composite();
            m_grabCutSourceCopy = m_document.CompositeBuffer().CopyRegion(fullRect);
        }
    }

    if (!m_grabCutSourceCopy.IsValid())
    {
        return;
    }

    mypaint::vision::GrabCutParams params{};
    if (canRefine)
    {
        params.mode = mypaint::vision::GrabCutInitMode::MaskRefinement;
    }
    else
    {
        m_grabCutState = mypaint::vision::GrabCutSessionState{};
        if (m_document.Selection().HasSelection() && !m_document.Selection().Bounds().IsEmpty())
        {
            params.mode = mypaint::vision::GrabCutInitMode::UserRect;
            params.roi = m_document.Selection().Bounds();
        }
        else
        {
            params.mode = mypaint::vision::GrabCutInitMode::AutoMarginRect;
        }
    }

    std::vector<mypaint::vision::TrimapLabel> trimapCopy;
    if (canRefine && HasGrabCutUserStrokes())
    {
        trimapCopy = m_grabCutTrimap;
    }

    // Pass source buffer copy and session state by value for strict thread isolation.
    if (m_removeBgWorker.StartAsync(
        m_grabCutSourceCopy,
        params,
        m_grabCutState,
        std::move(trimapCopy)))
    {
        if (m_hWnd)
        {
            SetTimer(kRemoveBgPollTimerId, 50, nullptr);
            m_grabCutTimerRunning = true;
        }
        m_canvasView.SetGrabCutBusy(true, 0.0f);
        SyncGrabCutUiState();
    }
}

void CMyPaintDlg::OnCmdGrabCutApply()
{
    if (m_removeBgWorker.IsRunning() || m_grabCutAlpha.empty())
    {
        return;
    }
    if (mypaint::vision::RemoveBgWorker::ApplyAlphaToActiveLayer(m_document, m_history, m_grabCutAlpha))
    {
        ResetGrabCutSession(false);
        m_canvasView.InvalidateFullDocument();
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdGrabCutExtract()
{
    if (m_removeBgWorker.IsRunning() || m_grabCutAlpha.empty())
    {
        return;
    }
    if (mypaint::vision::RemoveBgWorker::ExtractSubjectToNewLayer(m_document, m_history, m_grabCutAlpha))
    {
        ResetGrabCutSession(false);
        m_canvasView.InvalidateFullDocument();
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdGrabCutToMask()
{
    if (m_removeBgWorker.IsRunning() || m_grabCutAlpha.empty())
    {
        return;
    }
    if (mypaint::vision::RemoveBgWorker::ConvertToSelectionMask(m_document, m_history, m_grabCutAlpha))
    {
        ResetGrabCutSession(false);
        m_canvasView.RefreshSelectionOverlay();
        SelectActiveTool(mypaint::tools::ToolId::SelectRect);
        SyncAllUiFromDocument();
    }
}

void CMyPaintDlg::OnCmdGrabCutCancelOrClear()
{
    if (m_removeBgWorker.IsRunning())
    {
        m_removeBgWorker.Cancel();
        return;
    }
    ResetGrabCutSession(false);
}
