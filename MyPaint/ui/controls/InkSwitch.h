#pragma once

#include "../Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>

namespace mypaint::ui::controls {

class InkSwitch : public CWnd
{
public:
    InkSwitch() = default;
    ~InkSwitch() override;

    BOOL CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label = L"");

    void SetChecked(bool checked, bool animate = true, bool notify = false);
    bool IsChecked() const noexcept { return m_checked; }

    void SetLabel(const std::wstring& label);
    const std::wstring& Label() const noexcept { return m_label; }

    void SetEnabled(bool enabled);
    bool IsControlEnabled() const noexcept { return m_enabled; }

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnTimer(UINT_PTR nIDEvent);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT_PTR kAnimTimerId = 1;
    static constexpr ULONGLONG kDurationMs = 140;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    bool IsClientAreaAnimationEnabled() const noexcept;
    void StartAnimation(float fromT, float toT);
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;
    bool m_checked = false;
    bool m_enabled = true;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_trackingLeave = false;
    std::wstring m_label;

    float m_visualT = 0.0f;
    float m_animFromT = 0.0f;
    float m_animToT = 0.0f;
    ULONGLONG m_animStartMs = 0;
    bool m_animating = false;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_textFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    std::function<void(bool)> m_onToggled;
};

} // namespace mypaint::ui::controls
