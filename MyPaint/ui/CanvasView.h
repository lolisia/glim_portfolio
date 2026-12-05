#pragma once

#include "../core/Document.h"
#include "../core/HistoryManager.h"
#include "../core/Types.h"
#include "Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <optional>

namespace mypaint::ui {

class CanvasView : public CWnd
{
public:
    static constexpr float kMinZoom = 0.125f;
    static constexpr float kMaxZoom = 8.0f;

    CanvasView() = default;
    ~CanvasView() override;

    BOOL CreateView(CWnd* pParent, const RECT& rect, UINT nID);

    void BindDocument(core::Document* doc, core::HistoryManager* history);
    void InvalidateDocumentRect(core::RectI docRect);
    void InvalidateFullDocument();

    void SetThemeMode(ThemeMode mode);
    ThemeMode GetThemeMode() const noexcept { return m_theme.Mode(); }

    void OnDpiChanged(UINT dpi);
    UINT Dpi() const noexcept { return m_dpi; }

    void SetZoom(float zoom, std::optional<core::PointF> screenFocus = std::nullopt);
    float GetZoom() const noexcept { return m_zoom; }
    void ZoomToFit();
    void ResetZoomAndCenter();

    void SetShowRulers(bool show);
    bool ShowRulers() const noexcept { return m_showRulers; }

    void SetShowGridlines(bool show);
    bool ShowGridlines() const noexcept { return m_showGridlines; }

    void SetOnDocumentChanged(std::function<void()> cb) { m_onDocumentChanged = std::move(cb); }
    void SetOnViewportChanged(std::function<void()> cb) { m_onViewportChanged = std::move(cb); }

    core::PointF ScreenToDoc(core::PointF screenPt) const noexcept;
    core::PointF DocToScreen(core::PointF docPt) const noexcept;

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg void OnKeyUp(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg void OnCaptureChanged(CWnd* pWnd);

    DECLARE_MESSAGE_MAP()

private:
    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    bool EnsureCheckerBrush();
    bool EnsureRulerTextFormat();
    void SyncCanvasBitmap();

    int RulerThicknessPx() const noexcept;
    void RenderScene(int clientW, int clientH);
    void DrawCheckerboardAndCanvas(int clientW, int clientH, int rulerPx);
    void DrawGridlines(int clientW, int clientH, int rulerPx);
    void DrawRulers(int clientW, int clientH, int rulerPx);

    void BeginPan(CPoint pt);
    void UpdatePan(CPoint pt);
    void EndPan();

    void BeginSmokeStroke(CPoint pt);
    void ContinueSmokeStroke(CPoint pt);
    void EndSmokeStroke();
    void StampSmokeDab(core::PixelBuffer& buf, int32_t cx, int32_t cy, int32_t radius, core::ColorBGRA color, core::RectI& outDirty);

    core::Document* m_doc = nullptr;
    core::HistoryManager* m_history = nullptr;

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    float m_zoom = 1.0f;
    float m_panX = 0.0f;
    float m_panY = 0.0f;
    bool m_showRulers = true;
    bool m_showGridlines = false;
    bool m_initialFitPending = true;

    bool m_spaceDown = false;
    bool m_panning = false;
    CPoint m_panLastPt{};

    bool m_strokeActive = false;
    core::PointF m_strokeLastDocPt{};
    core::RectI m_strokeDirtyRect{};
    core::PixelBuffer m_strokeBeforeBuffer;

    core::RectI m_pendingDirtyDocRect{};
    bool m_needFullUpload = true;
    int32_t m_bitmapDocW = 0;
    int32_t m_bitmapDocH = 0;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_rulerTextFormat;

    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_canvasBitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_checkerBitmap;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> m_checkerBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_solidBrush;
    bool m_checkerDirty = true;

    std::function<void()> m_onDocumentChanged;
    std::function<void()> m_onViewportChanged;
};

} // namespace mypaint::ui
