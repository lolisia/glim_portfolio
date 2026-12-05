#pragma once

#include "../Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mypaint::ui::controls {

class NotchSlider : public CWnd
{
public:
    NotchSlider() = default;
    ~NotchSlider() override;

    BOOL CreateControl(CWnd* pParent, const RECT& rect, UINT nID, const std::wstring& label = L"");

    void SetRange(float minVal, float maxVal, float curveExponent = 1.0f);
    void SetNotches(std::vector<float> notches, float snapThreshold);
    void SetValue(float val, bool notify = false);
    float Value() const noexcept { return m_value; }

    void SetLabel(const std::wstring& label);
    void SetValueFormatter(std::function<std::wstring(float)> fmt);
    void SetOnChanged(std::function<void(float val, bool isFinalRelease)> cb) { m_onChanged = std::move(cb); }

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

    void ComputeTrackBounds(int clientW, float& outLeft, float& outRight) const noexcept;
    void UpdateFromClientX(int clientX, bool isFinalRelease);
    std::wstring FormatCurrentValue() const;
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    float m_minVal = 0.0f;
    float m_maxVal = 100.0f;
    float m_curveExponent = 1.0f;
    float m_value = 0.0f;
    std::vector<float> m_notches;
    float m_snapThreshold = 0.0f;

    std::wstring m_label;
    bool m_dragging = false;
    bool m_hovered = false;
    bool m_trackingLeave = false;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_labelFormat;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_valueFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    std::function<std::wstring(float)> m_formatter;
    std::function<void(float val, bool isFinalRelease)> m_onChanged;
};

} // namespace mypaint::ui::controls
