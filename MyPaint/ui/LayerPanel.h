#pragma once

#include "../core/Document.h"
#include "../core/HistoryManager.h"
#include "Theme.h"
#include "controls/InkSwitch.h"
#include "controls/NotchSlider.h"
#include "controls/ToolTip.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace mypaint::ui {

class LayerPanel : public CWnd
{
public:
    LayerPanel() = default;
    ~LayerPanel() override;

    BOOL CreatePanel(CWnd* pParent, const RECT& rect, UINT nID);

    void BindDocument(core::Document* doc, core::HistoryManager* history);
    void RefreshFromDocument();

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetOnLayersChanged(std::function<void(bool fullCanvasInvalidation)> cb)
    {
        m_onLayersChanged = std::move(cb);
    }
    void SetOnOpacityPreview(std::function<void()> cb)
    {
        m_onOpacityPreview = std::move(cb);
    }
    void InvalidateActiveLayerThumb();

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

    DECLARE_MESSAGE_MAP()

private:
    enum class ActionId : uint8_t {
        Add = 0,
        Duplicate,
        Delete,
        MoveUp,
        MoveDown,
        MergeDown,
        Flatten
    };

    struct ActionButton {
        ActionId id = ActionId::Add;
        D2D1_RECT_F rect{};
        UINT iconResId = 0;
        const wchar_t* tooltip = L"";
        bool enabled = true;
    };

    static constexpr UINT kOpacitySliderId = 5201;
    static constexpr UINT kRowSwitchBaseId = 5300;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();

    void RebuildActionButtons(int clientW);
    void SyncRowSwitches();
    void LayoutControls(int clientW, int clientH);
    void SyncOpacitySliderFromActive();
    void ExecuteAction(ActionId id);

    void EnsureIconsLoaded();
    void EnsureCheckerBrush();
    ID2D1Bitmap* GetOrCreateLayerThumb(const core::Layer& layer);

    int HitTestActionButton(CPoint pt) const noexcept;
    int HitTestLayerRow(CPoint pt, int clientW, int clientH) const noexcept;

    void Render(int clientW, int clientH);
    void DrawVectorActionGlyph(ActionId id, const D2D1_RECT_F& iconRc, uint32_t rgb, float alpha);

    core::Document* m_doc = nullptr;
    core::HistoryManager* m_history = nullptr;

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    controls::NotchSlider m_opacitySlider;
    std::vector<std::unique_ptr<controls::InkSwitch>> m_rowSwitches;
    std::vector<uint64_t> m_rowSwitchLayerIds;

    std::vector<ActionButton> m_buttons;
    controls::ButtonToolTips m_toolTips;
    int m_hoverBtn = -1;
    int m_pressedBtn = -1;
    int m_hoverRow = -1;
    int m_scrollY = 0;
    bool m_trackingLeave = false;

    bool m_opacityDragging = false;
    uint64_t m_opacityDragLayerId = 0;
    std::unique_ptr<core::Layer> m_opacityBeforeLayer;
    bool m_suppressOpacityCallback = false;

    std::unordered_map<UINT, Microsoft::WRL::ComPtr<ID2D1Bitmap>> m_iconCache;
    uint32_t m_cachedIconColor = 0;

    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID2D1Bitmap>> m_thumbCache;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_checkerBitmap;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> m_checkerBrush;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFormat;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_rowFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    std::function<void(bool fullCanvasInvalidation)> m_onLayersChanged;
    std::function<void()> m_onOpacityPreview;
    std::chrono::steady_clock::time_point m_lastOpacityPresentTime{};
    bool m_hasLastOpacityPresentTime = false;
};

} // namespace mypaint::ui
