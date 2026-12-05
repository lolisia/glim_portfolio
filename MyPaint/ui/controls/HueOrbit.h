#pragma once

#include "../../core/Types.h"
#include "../Theme.h"
#include "ControlMath.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>

namespace mypaint::ui::controls {

class HueOrbit : public CWnd
{
public:
    HueOrbit() = default;
    ~HueOrbit() override;

    BOOL CreateControl(CWnd* pParent, const RECT& rect, UINT nID);

    void SetColor(core::ColorBGRA color, bool notify = false);
    core::ColorBGRA Color() const noexcept { return core::ColorBGRA{ m_b, m_g, m_r, 255 }; }

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetOnColorChanged(std::function<void(core::ColorBGRA color, bool isFinalRelease)> cb)
    {
        m_onColorChanged = std::move(cb);
    }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnCaptureChanged(CWnd* pWnd);
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnEditChanged(UINT nID);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT kIdEditR = 4101;
    static constexpr UINT kIdEditG = 4102;
    static constexpr UINT kIdEditB = 4103;
    static constexpr UINT kIdEditH = 4104;
    static constexpr UINT kIdEditS = 4105;
    static constexpr UINT kIdEditV = 4106;
    static constexpr UINT kIdEditHex = 4107;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();

    HueOrbitGeometry ComputeGeometry(int clientW, int clientH) const noexcept;
    void LayoutEdits(int clientW, int clientH);
    void UpdateEditFont();
    void SyncEditsFromColor(UINT skipEditId = 0);
    void RebuildHueRingBitmap(const HueOrbitGeometry& geom);
    void RebuildSvBitmap(const HueOrbitGeometry& geom);
    void ApplyPointer(CPoint pt, bool lockZone, bool isFinalRelease);
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    float m_hDeg = 220.0f;
    float m_s = 0.84f;
    float m_v = 0.92f;
    uint8_t m_r = 37;
    uint8_t m_g = 99;
    uint8_t m_b = 235;

    HueOrbitZone m_dragZone = HueOrbitZone::None;
    bool m_dragging = false;
    bool m_syncingEdits = false;

    CEdit m_editR;
    CEdit m_editG;
    CEdit m_editB;
    CEdit m_editH;
    CEdit m_editS;
    CEdit m_editV;
    CEdit m_editHex;
    CFont m_editFont;
    CBrush m_editBgBrush;

    int m_cachedGeomW = 0;
    int m_cachedGeomH = 0;
    float m_cachedSvHue = -1.0f;
    int m_cachedSvSize = 0;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_labelFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_hueRingBitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_svBitmap;

    std::function<void(core::ColorBGRA color, bool isFinalRelease)> m_onColorChanged;
};

class HueOrbitPopup : public CWnd
{
public:
    HueOrbitPopup() = default;
    ~HueOrbitPopup() override = default;

    BOOL ShowPopup(
        CWnd* pOwner,
        CPoint screenAnchor,
        UINT dpi,
        ThemeMode mode,
        core::ColorBGRA initialColor,
        std::function<void(core::ColorBGRA color, bool isFinalRelease)> onColorChanged);

    void ClosePopup();
    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT kOrbitChildId = 4201;

    HueOrbit m_orbit;
    UINT m_dpi = 96;
    ThemeMode m_themeMode = ThemeMode::Light;
    std::function<void(core::ColorBGRA color, bool isFinalRelease)> m_onColorChanged;
};

} // namespace mypaint::ui::controls
