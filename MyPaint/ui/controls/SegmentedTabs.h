#pragma once

#include "../Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace mypaint::ui::controls {

class SegmentedTabs : public CWnd
{
public:
    SegmentedTabs() = default;
    ~SegmentedTabs() override;

    BOOL CreateControl(CWnd* pParent, const RECT& rect, UINT nID);

    void SetItems(std::vector<std::wstring> items);
    size_t ItemCount() const noexcept { return m_items.size(); }

    void SetSelectedIndex(size_t index, bool animate = true, bool notify = false);
    size_t SelectedIndex() const noexcept { return m_selectedIndex; }

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetOnChanged(std::function<void(size_t)> cb) { m_onChanged = std::move(cb); }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnTimer(UINT_PTR nIDEvent);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT_PTR kAnimTimerId = 1;
    static constexpr ULONGLONG kDurationMs = 150;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    bool IsClientAreaAnimationEnabled() const noexcept;
    int HitTestIndex(CPoint pt, int clientW) const noexcept;
    void Render(int clientW, int clientH);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;
    std::vector<std::wstring> m_items;
    size_t m_selectedIndex = 0;
    size_t m_fromIndex = 0;
    int m_hoverIndex = -1;
    bool m_trackingLeave = false;

    float m_animProgress = 1.0f;
    ULONGLONG m_animStartMs = 0;
    bool m_animating = false;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_textFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    std::function<void(size_t)> m_onChanged;
};

} // namespace mypaint::ui::controls
