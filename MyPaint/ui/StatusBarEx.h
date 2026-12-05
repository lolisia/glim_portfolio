#pragma once

#include "../core/Types.h"
#include "Theme.h"
#include "controls/NotchSlider.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <optional>

namespace mypaint::ui {

class StatusBarEx : public CWnd
{
public:
    StatusBarEx() = default;
    ~StatusBarEx() override;

    BOOL CreateBar(CWnd* pParent, const RECT& rect, UINT nID);

    void SetCursorDocPos(std::optional<core::PointI> pos);
    void SetSelectionRect(core::RectI bounds, bool hasSelection);
    void SetCanvasSize(int32_t w, int32_t h);
    void SetZoom(float zoom);

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetOnZoomChanged(std::function<void(float zoom)> cb) { m_onZoomChanged = std::move(cb); }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT kZoomSliderId = 5101;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    void LayoutChildren(int clientW, int clientH);
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    std::optional<core::PointI> m_cursorPos;
    core::RectI m_selBounds{};
    bool m_hasSelection = false;
    int32_t m_canvasW = 0;
    int32_t m_canvasH = 0;
    float m_zoom = 1.0f;

    controls::NotchSlider m_zoomSlider;
    std::function<void(float zoom)> m_onZoomChanged;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_textFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
};

} // namespace mypaint::ui
