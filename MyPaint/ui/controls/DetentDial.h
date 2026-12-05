#pragma once

#include "../Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>

namespace mypaint::ui::controls {

class DetentDial : public CWnd
{
public:
    DetentDial() = default;
    ~DetentDial() override;

    BOOL CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label = L"");

    void SetAngle(float angleDeg, bool notify = false);
    float Angle() const noexcept { return m_angleDeg; }

    void SetDetentStep(float stepDeg, float snapThresholdDeg = 4.0f) noexcept;
    void SetLabel(const std::wstring& label);
    void SetOnChanged(std::function<void(float angleDeg, bool isFinalRelease)> cb) { m_onChanged = std::move(cb); }

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnMouseLeave();
    afx_msg void OnCaptureChanged(CWnd* pWnd);

    DECLARE_MESSAGE_MAP()

private:
    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();

    void ComputeDialCenter(int clientW, int clientH, float& outCx, float& outCy, float& outRadius) const noexcept;
    void UpdateFromPoint(CPoint pt, bool isFinalRelease);
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;
    float m_angleDeg = 45.0f;
    float m_stepDeg = 15.0f;
    float m_snapThresholdDeg = 4.0f;
    std::wstring m_label;

    bool m_dragging = false;
    bool m_hovered = false;
    bool m_trackingLeave = false;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_valueFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    std::function<void(float angleDeg, bool isFinalRelease)> m_onChanged;
};

} // namespace mypaint::ui::controls
