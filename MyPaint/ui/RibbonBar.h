#pragma once

#include "../core/Types.h"
#include "../tools/ITool.h"
#include "../tools/MagicWandTool.h"
#include "Theme.h"
#include "controls/DetentDial.h"
#include "controls/HueOrbit.h"
#include "controls/InkSwitch.h"
#include "controls/NotchSlider.h"
#include "controls/SegmentedTabs.h"
#include "controls/ToolTip.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mypaint::ui {

enum class RibbonCommand : uint8_t {
    FileNew = 0,
    FileOpen,
    FileSave,
    FileSaveAs,
    EditUndo,
    EditRedo,
    SelectAll,
    SelectInvert,
    DeleteSelection,
    CropToSelection,
    Rotate90CCW,
    Rotate90CW,
    Rotate180,
    FlipHorizontal,
    FlipVertical,
    ResizeDialog,
    Zoom100,
    ZoomFit,
    ToggleTheme,
    GrabCutAuto,
    GrabCutRefine,
    GrabCutApply,
    GrabCutExtract,
    GrabCutToMask,
    GrabCutCancelOrClear,
    Deselect
};

class RibbonBar : public CWnd
{
public:
    RibbonBar() = default;
    ~RibbonBar() override;

    BOOL CreateBar(CWnd* pParent, const RECT& rect, UINT nID);

    void SetThemeMode(ThemeMode mode);
    void OnDpiChanged(UINT dpi);

    void SetActiveTool(tools::ToolId id);
    tools::ToolId ActiveTool() const noexcept { return m_activeTool; }

    void SetActiveShapeKind(tools::ShapeKind kind);
    tools::ShapeKind ActiveShapeKind() const noexcept { return m_shapeKind; }

    void SetColors(core::ColorBGRA primary, core::ColorBGRA secondary);
    void PushRecentColor(core::ColorBGRA color);

    void SetRulerChecked(bool checked);
    void SetGridChecked(bool checked);
    void SetUndoRedoEnabled(bool canUndo, bool canRedo);
    void SetHasSelection(bool hasSel);

    // Sync contextual controls from tool settings
    void SyncBrushOptions(tools::BrushStyle style, int32_t size, float opacity, float angleDeg, bool aa);
    void SyncFillOptions(int32_t tolerance);
    void SyncShapeOptions(tools::ShapeKind kind, bool hasStroke, bool hasFill, int32_t strokeWidth, bool aa);
    void SyncTextOptions(const std::wstring& fontFamily, float sizePt, bool bold, bool italic, bool underline);
    void SyncPickerOptions(bool sampleAllLayers);
    void SyncSelectOptions(core::ResizeInterpolation interp);
    void SyncMagicWandOptions(const tools::MagicWandOptions& opts);
    void SyncGrabCutOptions(bool isFgBrush, int32_t markerSize);
    void SetGrabCutState(bool busy, bool hasSession, bool hasResult, bool hasStrokes);

    // Callbacks
    std::function<void(RibbonCommand)> onCommand;
    std::function<void(tools::ToolId)> onToolSelected;
    std::function<void(tools::ShapeKind)> onShapeKindSelected;
    std::function<void(core::ColorBGRA primary, core::ColorBGRA secondary)> onColorsChanged;
    std::function<void(tools::BrushStyle style, int32_t size, float opacity, float angleDeg, bool aa)> onBrushOptionsChanged;
    std::function<void(int32_t tolerance)> onFillToleranceChanged;
    std::function<void(tools::ShapeKind kind, bool hasStroke, bool hasFill, int32_t width, bool aa)> onShapeOptionsChanged;
    std::function<void(const std::wstring& family, float sizePt, bool bold, bool italic, bool underline)> onTextOptionsChanged;
    std::function<void(bool sampleAllLayers)> onPickerSampleAllChanged;
    std::function<void(core::ResizeInterpolation interp)> onSelectInterpChanged;
    std::function<void(const tools::MagicWandOptions& opts)> onMagicWandOptionsChanged;
    std::function<void(bool isFgBrush)> onGrabCutBrushModeChanged;
    std::function<void(int32_t markerSize)> onGrabCutMarkerSizeChanged;
    std::function<void(bool show)> onRulerToggled;
    std::function<void(bool show)> onGridToggled;

protected:
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnRButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnFontComboSelChange();
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);

    DECLARE_MESSAGE_MAP()

private:
    enum class HitKind : uint8_t {
        None = 0,
        CommandBtn,
        ToolBtn,
        ShapeBtn,
        PrimarySwatch,
        SecondarySwatch,
        SwapColorsBtn,
        PaletteSwatch,
        RecentSwatch,
        HueOrbitBtn,
        TextBoldBtn,
        TextItalicBtn,
        TextUnderlineBtn,
        GrabCutFgBtn,
        GrabCutBgBtn
    };

    struct ClickButton {
        HitKind kind = HitKind::None;
        int tag = 0;
        D2D1_RECT_F rect{};
        UINT iconResId = 0;
        std::wstring label;
        bool enabled = true;
        bool active = false;
    };

    static constexpr UINT kCtrlBrushStyle = 6101;
    static constexpr UINT kCtrlSizeSlider = 6102;
    static constexpr UINT kCtrlOpacitySlider = 6103;
    static constexpr UINT kCtrlAngleDial = 6104;
    static constexpr UINT kCtrlPencilAA = 6105;
    static constexpr UINT kCtrlFillTolSlider = 6106;
    static constexpr UINT kCtrlShapeStroke = 6107;
    static constexpr UINT kCtrlShapeFill = 6108;
    static constexpr UINT kCtrlShapeWidth = 6109;
    static constexpr UINT kCtrlShapeAA = 6110;
    static constexpr UINT kCtrlTextFont = 6111;
    static constexpr UINT kCtrlTextSize = 6112;
    static constexpr UINT kCtrlPickerAll = 6113;
    static constexpr UINT kCtrlSelectInterp = 6114;
    static constexpr UINT kCtrlRulerSwitch = 6115;
    static constexpr UINT kCtrlGridSwitch = 6116;
    static constexpr UINT kCtrlWandTolSlider = 6117;
    static constexpr UINT kCtrlWandFeatherSlider = 6118;
    static constexpr UINT kCtrlWandContiguous = 6119;
    static constexpr UINT kCtrlWandSampleAll = 6120;
    static constexpr UINT kCtrlWandMetric = 6121;
    static constexpr UINT kCtrlWandMode = 6122;
    static constexpr UINT kCtrlGrabCutBrushMode = 6123;
    static constexpr UINT kCtrlGrabCutSizeSlider = 6124;

    bool EnsureDeviceIndependentResources();
    bool EnsureDeviceResources();
    void DiscardDeviceResources();
    void EnsureIconsLoaded();
    void PopulateFontCombo();
    void UpdateFontComboFont();
    int32_t ActiveBrushToolSize() const noexcept;

    void RebuildLayout(int clientW, int clientH);
    void RebuildToolTips();
    std::wstring ToolTipTextForButton(const ClickButton& btn) const;
    void UpdateContextControlVisibility();
    int HitTestButton(CPoint pt) const noexcept;
    void InvokeButton(const ClickButton& btn, bool rightClick);
    void OpenHueOrbitPopup(const D2D1_RECT_F& anchorRect);

    void Render(int clientW, int clientH);
    void DrawShapeGlyph(tools::ShapeKind kind, const D2D1_RECT_F& r, uint32_t rgb, float alpha);
    void DrawSpecialCommandGlyph(RibbonCommand cmd, const D2D1_RECT_F& r, uint32_t rgb, float alpha);

    Theme m_theme{ThemeMode::Light};
    UINT m_dpi = 96;

    tools::ToolId m_activeTool = tools::ToolId::Brush;
    tools::ShapeKind m_shapeKind = tools::ShapeKind::Rectangle;

    // Tool option mirrors
    tools::BrushStyle m_brushStyle = tools::BrushStyle::Round;
    int32_t m_brushSize = 12;
    int32_t m_pencilSize = 2;
    int32_t m_eraserSize = 16;
    float m_brushOpacity = 1.0f;
    float m_calligraphyAngle = 45.0f;
    bool m_pencilAA = false;
    int32_t m_fillTolerance = 32;
    bool m_shapeHasStroke = true;
    bool m_shapeHasFill = false;
    int32_t m_shapeWidth = 2;
    bool m_shapeAA = true;
    std::wstring m_textFontFamily = L"Segoe UI";
    float m_textFontSizePt = 24.0f;
    bool m_textBold = false;
    bool m_textItalic = false;
    bool m_textUnderline = false;
    bool m_pickerSampleAll = true;
    core::ResizeInterpolation m_selectInterp = core::ResizeInterpolation::Bilinear;
    tools::MagicWandOptions m_wandOptions{};
    bool m_grabCutIsFg = true;
    int32_t m_grabCutMarkerSize = 16;
    bool m_grabCutBusy = false;
    bool m_grabCutHasSession = false;
    bool m_grabCutHasResult = false;
    bool m_grabCutHasStrokes = false;

    bool m_canUndo = false;
    bool m_canRedo = false;
    bool m_hasSelection = false;
    bool m_suppressControlCallbacks = false;

    core::ColorBGRA m_primaryColor{ 26, 29, 33, 255 };
    core::ColorBGRA m_secondaryColor{ 255, 255, 255, 255 };
    bool m_editingPrimary = true;
    std::array<core::ColorBGRA, 20> m_paletteColors{};
    std::vector<core::ColorBGRA> m_recentColors;

    std::vector<ClickButton> m_buttons;
    std::vector<float> m_row1DividersX;
    D2D1_RECT_F m_primarySwatchRect{};
    D2D1_RECT_F m_secondarySwatchRect{};
    int m_hoverBtn = -1;
    int m_pressedBtn = -1;
    bool m_trackingLeave = false;

    // Child controls
    controls::SegmentedTabs m_brushStyleTabs;
    controls::NotchSlider m_sizeSlider;
    controls::NotchSlider m_opacitySlider;
    controls::DetentDial m_angleDial;
    controls::InkSwitch m_pencilAASwitch;
    controls::NotchSlider m_fillTolSlider;
    controls::InkSwitch m_shapeStrokeSwitch;
    controls::InkSwitch m_shapeFillSwitch;
    controls::NotchSlider m_shapeWidthSlider;
    controls::InkSwitch m_shapeAASwitch;
    CComboBox m_textFontCombo;
    CFont m_comboFont;
    CBrush m_comboBgBrush;
    controls::NotchSlider m_textSizeSlider;
    controls::InkSwitch m_pickerAllSwitch;
    controls::SegmentedTabs m_selectInterpTabs;
    controls::NotchSlider m_wandTolSlider;
    controls::NotchSlider m_wandFeatherSlider;
    controls::InkSwitch m_wandContigSwitch;
    controls::InkSwitch m_wandAllLayersSwitch;
    controls::SegmentedTabs m_wandMetricTabs;
    controls::SegmentedTabs m_wandModeTabs;
    controls::SegmentedTabs m_grabCutBrushTabs;
    controls::NotchSlider m_grabCutSizeSlider;
    controls::InkSwitch m_rulerSwitch;
    controls::InkSwitch m_gridSwitch;

    controls::HueOrbitPopup m_hueOrbitPopup;
    controls::ButtonToolTips m_toolTips;

    std::unordered_map<UINT, Microsoft::WRL::ComPtr<ID2D1Bitmap>> m_iconCache;
    uint32_t m_cachedIconColor = 0;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_labelFormat;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_smallFormat;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
};

} // namespace mypaint::ui
