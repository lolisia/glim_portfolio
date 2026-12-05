#pragma once

#include "../core/Document.h"
#include "../core/HistoryManager.h"
#include "../core/SelectionMask.h"
#include "../core/Types.h"
#include "../tools/BrushTool.h"
#include "../tools/FillTool.h"
#include "../tools/ITool.h"
#include "../tools/MagicWandTool.h"
#include "../tools/PickerZoomTool.h"
#include "../tools/SelectTool.h"
#include "../tools/ShapeTool.h"
#include "../tools/TextTool.h"
#include "../vision/GrabCutEngine.h"
#include "TextRasterizerDWrite.h"
#include "Theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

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
    void InvalidateFullDocumentCompositeOnly();
    void RefreshSelectionOverlay();

    void SetThemeMode(ThemeMode mode);
    ThemeMode GetThemeMode() const noexcept { return m_theme.Mode(); }

    void OnDpiChanged(UINT dpi);
    UINT Dpi() const noexcept { return m_dpi; }

    void SetZoom(float zoom, std::optional<core::PointF> screenFocus = std::nullopt);
    float GetZoom() const noexcept { return m_zoom; }
    void ZoomTo100();
    void ZoomToFit();
    void ResetZoomAndCenter();

    void SetShowRulers(bool show);
    bool ShowRulers() const noexcept { return m_showRulers; }

    void SetShowGridlines(bool show);
    bool ShowGridlines() const noexcept { return m_showGridlines; }

    // Tool management
    void SetActiveTool(tools::ToolId id);
    tools::ToolId ActiveToolId() const noexcept { return m_activeToolId; }
    tools::ITool* ActiveTool() noexcept;
    const tools::ITool* ActiveTool() const noexcept;

    tools::BrushTool& BrushTool() noexcept { return m_brushTool; }
    tools::FillTool& FillTool() noexcept { return m_fillTool; }
    tools::ShapeTool& ShapeTool() noexcept { return m_shapeTool; }
    tools::TextTool& TextTool() noexcept { return m_textTool; }
    tools::SelectTool& SelectTool() noexcept { return m_selectTool; }
    tools::PickerZoomTool& PickerZoomTool() noexcept { return m_pickerZoomTool; }
    void BindMagicWandTool(tools::MagicWandTool* tool) noexcept { m_magicWandToolPtr = tool; }
    tools::MagicWandTool& MagicWandTool() noexcept { return m_magicWandToolPtr ? *m_magicWandToolPtr : m_defaultMagicWandTool; }
    tools::ToolContext& ToolCtx() noexcept { return m_toolCtx; }

    // GrabCut / Remove Background overlay & marker brush
    void BindGrabCutBuffers(
        std::vector<vision::TrimapLabel>* trimap,
        const std::vector<uint8_t>* alphaMask,
        int32_t docW,
        int32_t docH);
    void SetGrabCutMarkerOptions(bool isFg, int32_t markerSize);
    bool GrabCutMarkerIsFg() const noexcept { return m_grabCutIsFg; }
    int32_t GrabCutMarkerSize() const noexcept { return m_grabCutMarkerSize; }
    void SetGrabCutBusy(bool busy, float progress);
    void InvalidateGrabCutOverlay(std::optional<core::RectI> dirtyDocRect = std::nullopt);
    void SetOnGrabCutStrokeFinished(std::function<void()> cb) { m_onGrabCutStrokeFinished = std::move(cb); }

    void SetColors(core::ColorBGRA primary, core::ColorBGRA secondary);
    core::ColorBGRA PrimaryColor() const noexcept { return m_toolCtx.primaryColor; }
    core::ColorBGRA SecondaryColor() const noexcept { return m_toolCtx.secondaryColor; }
    void SwapColors();

    void CommitActiveTool();
    void CancelActiveTool();
    bool DeleteActiveSelection();

    bool IsInlineTextEditActive() const noexcept;
    bool HandleInlineTextKey(MSG* pMsg);
    void SyncInlineTextEditAppearance();

    // Callbacks
    void SetOnDocumentChanged(std::function<void()> cb) { m_onDocumentChanged = std::move(cb); }
    void SetOnStrokeStarted(std::function<void()> cb) { m_onStrokeStarted = std::move(cb); }
    void SetOnViewportChanged(std::function<void()> cb) { m_onViewportChanged = std::move(cb); }
    void SetOnSelectionChanged(std::function<void()> cb) { m_onSelectionChanged = std::move(cb); }
    void SetOnCursorMoved(std::function<void(std::optional<core::PointI>)> cb) { m_onCursorMoved = std::move(cb); }
    void SetOnColorPicked(std::function<void(core::ColorBGRA, bool isPrimary)> cb) { m_onColorPicked = std::move(cb); }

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
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
    afx_msg void OnRButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg void OnKeyUp(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg void OnChar(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg void OnCaptureChanged(CWnd* pWnd);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg void OnTextEditChanged();
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);

    DECLARE_MESSAGE_MAP()

private:
    static constexpr UINT_PTR kMarchingAntsTimerId = 1;
    static constexpr UINT kInlineTextEditId = 7101;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    bool EnsureCheckerBrush();
    bool EnsureRulerTextFormat();
    bool EnsureProgressTextFormat();
    void SyncCanvasBitmap();
    void SyncGrabCutOverlayBitmap();

    int RulerThicknessPx() const noexcept;
    void RenderScene(int clientW, int clientH);
    void DrawCheckerboardAndCanvas(int clientW, int clientH, int rulerPx);
    void DrawGridlines(int clientW, int clientH, int rulerPx);
    void DrawGrabCutOverlay();
    void DrawGrabCutProgressRing(int clientW, int clientH, int rulerPx);
    void DrawSelectionMarchingAnts(int clientW, int clientH, int rulerPx);
    void DrawToolOverlay();
    void DrawRulers(int clientW, int clientH, int rulerPx);
    void FramePacePresent(bool checkMoveQueue = true);

    void PaintGrabCutDab(float docX, float docY, bool erase, core::RectI& outDirty);
    void PaintGrabCutStrokeSegment(core::PointF fromDoc, core::PointF toDoc, bool erase);

    tools::PointerEvent MakePointerEvent(CPoint pt, int32_t button) const noexcept;
    void SyncToolContext();

    void BeginInlineTextEdit();
    void PositionInlineTextEdit();
    void ExpandInlineTextBoxToFitText();
    void CommitInlineTextEdit();
    void CancelInlineTextEdit();
    void DestroyInlineTextEdit();

    void UpdateMarchingAntsTimer();

    void BeginPan(CPoint pt);
    void UpdatePan(CPoint pt);
    void EndPan();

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
    bool m_trackingLeave = false;

    core::RectI m_pendingDirtyDocRect{};
    bool m_needFullUpload = true;
    int32_t m_bitmapDocW = 0;
    int32_t m_bitmapDocH = 0;

    // Tools
    TextRasterizerDWrite m_textRasterizer;
    tools::ToolId m_activeToolId = tools::ToolId::Brush;
    tools::BrushTool m_brushTool{tools::ToolId::Brush};
    tools::FillTool m_fillTool;
    tools::ShapeTool m_shapeTool;
    tools::TextTool m_textTool;
    tools::SelectTool m_selectTool{tools::ToolId::SelectRect};
    tools::PickerZoomTool m_pickerZoomTool{tools::ToolId::Picker};
    tools::MagicWandTool m_defaultMagicWandTool;
    tools::MagicWandTool* m_magicWandToolPtr = nullptr;
    tools::ToolContext m_toolCtx;

    // Inline CEdit for TextTool
    CEdit m_textEdit;
    CFont m_textEditFont;
    CBrush m_textEditBgBrush;

    // Marching ants
    std::vector<core::SelectionMask::EdgeSegment> m_marchingSegments;
    size_t m_antPhase = 0;
    bool m_antTimerRunning = false;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_rulerTextFormat;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_progressTextFormat;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_dashedStrokeStyle;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_progressArcStrokeStyle;
    std::array<Microsoft::WRL::ComPtr<ID2D1StrokeStyle>, 8> m_antStrokeStyles;

    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_canvasBitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_floatingBitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_grabCutOverlayBitmap;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_checkerBitmap;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> m_checkerBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_solidBrush;
    bool m_checkerDirty = true;
    uint64_t m_cachedFloatingVersion = 0;
    std::vector<uint8_t> m_floatingPremulScratch;
    std::vector<uint8_t> m_grabCutPremulScratch;
    std::chrono::steady_clock::time_point m_lastPresentTime{};
    bool m_hasLastPresentTime = false;
    bool m_strokeStartedNotified = false;

    // GrabCut overlay & stroke state
    std::vector<vision::TrimapLabel>* m_grabCutTrimapPtr = nullptr;
    const std::vector<uint8_t>* m_grabCutAlphaPtr = nullptr;
    int32_t m_grabCutBufW = 0;
    int32_t m_grabCutBufH = 0;
    bool m_grabCutIsFg = true;
    int32_t m_grabCutMarkerSize = 16;
    bool m_grabCutBusy = false;
    float m_grabCutProgress = 0.0f;
    bool m_grabCutPainting = false;
    bool m_grabCutErasing = false;
    core::PointF m_grabCutLastDocPt{};
    core::PointF m_grabCutCursorDocPos{};
    bool m_grabCutCursorVisible = false;
    bool m_grabCutOverlayFullDirty = true;
    core::RectI m_grabCutOverlayDirtyRect{};
    int32_t m_grabCutBitmapW = 0;
    int32_t m_grabCutBitmapH = 0;

    std::function<void()> m_onDocumentChanged;
    std::function<void()> m_onStrokeStarted;
    std::function<void()> m_onViewportChanged;
    std::function<void()> m_onSelectionChanged;
    std::function<void(std::optional<core::PointI>)> m_onCursorMoved;
    std::function<void(core::ColorBGRA, bool isPrimary)> m_onColorPicked;
    std::function<void()> m_onGrabCutStrokeFinished;
};

} // namespace mypaint::ui
