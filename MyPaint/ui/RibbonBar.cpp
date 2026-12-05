#include "pch.h"
#include "RibbonBar.h"
#include "LayoutMetrics.h"
#include "../Resource.h"
#include "../core/ImageIO.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui {

namespace {

Microsoft::WRL::ComPtr<ID2D1Bitmap> LoadTintedIconBitmap(
    ID2D1RenderTarget* rt,
    UINT resId,
    uint32_t rgb)
{
    if (!rt || resId == 0)
    {
        return nullptr;
    }
    core::PixelBuffer mask;
    if (!core::ImageIO::LoadPngFromResource(::AfxGetResourceHandle(), resId, mask) || !mask.IsValid())
    {
        return nullptr;
    }

    const int32_t w = mask.Width();
    const int32_t h = mask.Height();
    const uint8_t tr = Theme::Red(rgb);
    const uint8_t tg = Theme::Green(rgb);
    const uint8_t tb = Theme::Blue(rgb);

    std::vector<uint8_t> premul(static_cast<size_t>(w) * static_cast<size_t>(h) * 4ULL, 0);
    for (int32_t y = 0; y < h; ++y)
    {
        const uint8_t* src = mask.RowPtr(y);
        uint8_t* dst = premul.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4ULL;
        for (int32_t x = 0; x < w; ++x)
        {
            const uint32_t a = src[3];
            dst[0] = static_cast<uint8_t>((static_cast<uint32_t>(tb) * a + 127U) / 255U);
            dst[1] = static_cast<uint8_t>((static_cast<uint32_t>(tg) * a + 127U) / 255U);
            dst[2] = static_cast<uint8_t>((static_cast<uint32_t>(tr) * a + 127U) / 255U);
            dst[3] = static_cast<uint8_t>(a);
            src += 4;
            dst += 4;
        }
    }

    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);
    rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
        premul.data(),
        static_cast<UINT32>(w * 4),
        props,
        bmp.GetAddressOf());
    return bmp;
}

constexpr core::ColorBGRA MakeRgb(uint8_t r, uint8_t g, uint8_t b) noexcept
{
    return core::ColorBGRA{ b, g, r, 255 };
}

} // namespace

BEGIN_MESSAGE_MAP(RibbonBar, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_RBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_CBN_SELCHANGE(kCtrlTextFont, &RibbonBar::OnFontComboSelChange)
    ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

RibbonBar::~RibbonBar()
{
    DiscardDeviceResources();
}

BOOL RibbonBar::CreateBar(CWnd* pParent, const RECT& rect, UINT nID)
{
    m_paletteColors = {
        MakeRgb(0, 0, 0),       MakeRgb(127, 127, 127), MakeRgb(136, 0, 21),    MakeRgb(237, 28, 36),   MakeRgb(255, 127, 39),
        MakeRgb(255, 242, 0),   MakeRgb(34, 177, 76),   MakeRgb(0, 162, 232),   MakeRgb(37, 99, 235),   MakeRgb(163, 73, 164),
        MakeRgb(255, 255, 255), MakeRgb(195, 195, 195), MakeRgb(185, 122, 87),  MakeRgb(255, 174, 201), MakeRgb(255, 201, 14),
        MakeRgb(239, 228, 176), MakeRgb(181, 230, 29),  MakeRgb(153, 217, 234), MakeRgb(112, 146, 190), MakeRgb(200, 191, 231)
    };
    m_recentColors = {
        MakeRgb(37, 99, 235),
        MakeRgb(22, 163, 74),
        MakeRgb(220, 38, 38),
        MakeRgb(26, 29, 33),
        MakeRgb(245, 158, 11),
        MakeRgb(14, 165, 233)
    };

    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"RibbonBar",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void RibbonBar::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    m_iconCache.clear();
    m_comboBgBrush.DeleteObject();
    m_comboBgBrush.CreateSolidBrush(Theme::ToColorRef(m_theme.Palette().elevatedSurface));

    CWnd* children[] = {
        &m_brushStyleTabs, &m_sizeSlider, &m_opacitySlider, &m_angleDial, &m_pencilAASwitch,
        &m_fillTolSlider, &m_shapeStrokeSwitch, &m_shapeFillSwitch, &m_shapeWidthSlider, &m_shapeAASwitch,
        &m_textSizeSlider, &m_pickerAllSwitch, &m_selectInterpTabs, &m_rulerSwitch, &m_gridSwitch
    };
    (void)children;
    if (m_brushStyleTabs.GetSafeHwnd()) m_brushStyleTabs.SetThemeMode(mode);
    if (m_sizeSlider.GetSafeHwnd()) m_sizeSlider.SetThemeMode(mode);
    if (m_opacitySlider.GetSafeHwnd()) m_opacitySlider.SetThemeMode(mode);
    if (m_angleDial.GetSafeHwnd()) m_angleDial.SetThemeMode(mode);
    if (m_pencilAASwitch.GetSafeHwnd()) m_pencilAASwitch.SetThemeMode(mode);
    if (m_fillTolSlider.GetSafeHwnd()) m_fillTolSlider.SetThemeMode(mode);
    if (m_shapeStrokeSwitch.GetSafeHwnd()) m_shapeStrokeSwitch.SetThemeMode(mode);
    if (m_shapeFillSwitch.GetSafeHwnd()) m_shapeFillSwitch.SetThemeMode(mode);
    if (m_shapeWidthSlider.GetSafeHwnd()) m_shapeWidthSlider.SetThemeMode(mode);
    if (m_shapeAASwitch.GetSafeHwnd()) m_shapeAASwitch.SetThemeMode(mode);
    if (m_textSizeSlider.GetSafeHwnd()) m_textSizeSlider.SetThemeMode(mode);
    if (m_pickerAllSwitch.GetSafeHwnd()) m_pickerAllSwitch.SetThemeMode(mode);
    if (m_selectInterpTabs.GetSafeHwnd()) m_selectInterpTabs.SetThemeMode(mode);
    if (m_wandTolSlider.GetSafeHwnd()) m_wandTolSlider.SetThemeMode(mode);
    if (m_wandFeatherSlider.GetSafeHwnd()) m_wandFeatherSlider.SetThemeMode(mode);
    if (m_wandContigSwitch.GetSafeHwnd()) m_wandContigSwitch.SetThemeMode(mode);
    if (m_wandAllLayersSwitch.GetSafeHwnd()) m_wandAllLayersSwitch.SetThemeMode(mode);
    if (m_wandMetricTabs.GetSafeHwnd()) m_wandMetricTabs.SetThemeMode(mode);
    if (m_wandModeTabs.GetSafeHwnd()) m_wandModeTabs.SetThemeMode(mode);
    if (m_grabCutBrushTabs.GetSafeHwnd()) m_grabCutBrushTabs.SetThemeMode(mode);
    if (m_grabCutSizeSlider.GetSafeHwnd()) m_grabCutSizeSlider.SetThemeMode(mode);
    if (m_rulerSwitch.GetSafeHwnd()) m_rulerSwitch.SetThemeMode(mode);
    if (m_gridSwitch.GetSafeHwnd()) m_gridSwitch.SetThemeMode(mode);
    m_hueOrbitPopup.SetThemeMode(mode);

    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void RibbonBar::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_labelFormat.Reset();
    m_smallFormat.Reset();
    UpdateFontComboFont();

    if (m_brushStyleTabs.GetSafeHwnd()) m_brushStyleTabs.OnDpiChanged(m_dpi);
    if (m_sizeSlider.GetSafeHwnd()) m_sizeSlider.OnDpiChanged(m_dpi);
    if (m_opacitySlider.GetSafeHwnd()) m_opacitySlider.OnDpiChanged(m_dpi);
    if (m_angleDial.GetSafeHwnd()) m_angleDial.OnDpiChanged(m_dpi);
    if (m_pencilAASwitch.GetSafeHwnd()) m_pencilAASwitch.OnDpiChanged(m_dpi);
    if (m_fillTolSlider.GetSafeHwnd()) m_fillTolSlider.OnDpiChanged(m_dpi);
    if (m_shapeStrokeSwitch.GetSafeHwnd()) m_shapeStrokeSwitch.OnDpiChanged(m_dpi);
    if (m_shapeFillSwitch.GetSafeHwnd()) m_shapeFillSwitch.OnDpiChanged(m_dpi);
    if (m_shapeWidthSlider.GetSafeHwnd()) m_shapeWidthSlider.OnDpiChanged(m_dpi);
    if (m_shapeAASwitch.GetSafeHwnd()) m_shapeAASwitch.OnDpiChanged(m_dpi);
    if (m_textSizeSlider.GetSafeHwnd()) m_textSizeSlider.OnDpiChanged(m_dpi);
    if (m_pickerAllSwitch.GetSafeHwnd()) m_pickerAllSwitch.OnDpiChanged(m_dpi);
    if (m_selectInterpTabs.GetSafeHwnd()) m_selectInterpTabs.OnDpiChanged(m_dpi);
    if (m_wandTolSlider.GetSafeHwnd()) m_wandTolSlider.OnDpiChanged(m_dpi);
    if (m_wandFeatherSlider.GetSafeHwnd()) m_wandFeatherSlider.OnDpiChanged(m_dpi);
    if (m_wandContigSwitch.GetSafeHwnd()) m_wandContigSwitch.OnDpiChanged(m_dpi);
    if (m_wandAllLayersSwitch.GetSafeHwnd()) m_wandAllLayersSwitch.OnDpiChanged(m_dpi);
    if (m_wandMetricTabs.GetSafeHwnd()) m_wandMetricTabs.OnDpiChanged(m_dpi);
    if (m_wandModeTabs.GetSafeHwnd()) m_wandModeTabs.OnDpiChanged(m_dpi);
    if (m_grabCutBrushTabs.GetSafeHwnd()) m_grabCutBrushTabs.OnDpiChanged(m_dpi);
    if (m_grabCutSizeSlider.GetSafeHwnd()) m_grabCutSizeSlider.OnDpiChanged(m_dpi);
    if (m_rulerSwitch.GetSafeHwnd()) m_rulerSwitch.OnDpiChanged(m_dpi);
    if (m_gridSwitch.GetSafeHwnd()) m_gridSwitch.OnDpiChanged(m_dpi);
    m_hueOrbitPopup.OnDpiChanged(m_dpi);

    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SetActiveTool(tools::ToolId id)
{
    if (m_activeTool == id)
    {
        return;
    }
    m_activeTool = id;

    if (m_sizeSlider.GetSafeHwnd())
    {
        m_suppressControlCallbacks = true;
        if (m_activeTool == tools::ToolId::Pencil)
        {
            m_sizeSlider.SetRange(1.0f, 8.0f, 1.0f);
            m_sizeSlider.SetNotches({ 1.0f, 2.0f, 4.0f, 6.0f, 8.0f }, 0.45f);
            m_sizeSlider.SetValue(static_cast<float>(m_pencilSize), false);
        }
        else if (m_activeTool == tools::ToolId::Eraser)
        {
            m_sizeSlider.SetRange(1.0f, 128.0f, 1.5f);
            m_sizeSlider.SetNotches({ 1.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f, 128.0f }, 3.0f);
            m_sizeSlider.SetValue(static_cast<float>(m_eraserSize), false);
        }
        else
        {
            m_sizeSlider.SetRange(1.0f, 128.0f, 1.5f);
            m_sizeSlider.SetNotches({ 1.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f, 128.0f }, 3.0f);
            m_sizeSlider.SetValue(static_cast<float>(m_brushSize), false);
        }
        m_suppressControlCallbacks = false;
    }

    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SetActiveShapeKind(tools::ShapeKind kind)
{
    m_shapeKind = kind;
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SetColors(core::ColorBGRA primary, core::ColorBGRA secondary)
{
    m_primaryColor = primary;
    m_secondaryColor = secondary;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void RibbonBar::PushRecentColor(core::ColorBGRA color)
{
    color.a = 255;
    for (auto it = m_recentColors.begin(); it != m_recentColors.end(); ++it)
    {
        if (*it == color)
        {
            m_recentColors.erase(it);
            break;
        }
    }
    m_recentColors.insert(m_recentColors.begin(), color);
    if (m_recentColors.size() > 8)
    {
        m_recentColors.resize(8);
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void RibbonBar::SetRulerChecked(bool checked)
{
    if (m_rulerSwitch.GetSafeHwnd())
    {
        m_suppressControlCallbacks = true;
        m_rulerSwitch.SetChecked(checked, true, false);
        m_suppressControlCallbacks = false;
    }
}

void RibbonBar::SetGridChecked(bool checked)
{
    if (m_gridSwitch.GetSafeHwnd())
    {
        m_suppressControlCallbacks = true;
        m_gridSwitch.SetChecked(checked, true, false);
        m_suppressControlCallbacks = false;
    }
}

void RibbonBar::SetUndoRedoEnabled(bool canUndo, bool canRedo)
{
    if (m_canUndo == canUndo && m_canRedo == canRedo)
    {
        return;
    }
    m_canUndo = canUndo;
    m_canRedo = canRedo;
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SetHasSelection(bool hasSel)
{
    if (m_hasSelection == hasSel)
    {
        return;
    }
    m_hasSelection = hasSel;
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SyncBrushOptions(tools::BrushStyle style, int32_t size, float opacity, float angleDeg, bool aa)
{
    m_brushStyle = style;
    if (m_activeTool == tools::ToolId::Pencil)
    {
        m_pencilSize = size;
    }
    else if (m_activeTool == tools::ToolId::Eraser)
    {
        m_eraserSize = size;
    }
    else
    {
        m_brushSize = size;
    }
    m_brushOpacity = opacity;
    m_calligraphyAngle = angleDeg;
    m_pencilAA = aa;

    m_suppressControlCallbacks = true;
    if (m_brushStyleTabs.GetSafeHwnd())
    {
        m_brushStyleTabs.SetSelectedIndex(static_cast<size_t>(style), false, false);
    }
    if (m_sizeSlider.GetSafeHwnd())
    {
        m_sizeSlider.SetValue(static_cast<float>(size), false);
    }
    if (m_opacitySlider.GetSafeHwnd())
    {
        m_opacitySlider.SetValue(opacity * 100.0f, false);
    }
    if (m_angleDial.GetSafeHwnd())
    {
        m_angleDial.SetAngle(angleDeg, false);
    }
    if (m_pencilAASwitch.GetSafeHwnd())
    {
        m_pencilAASwitch.SetChecked(aa, false, false);
    }
    m_suppressControlCallbacks = false;
    UpdateContextControlVisibility();
}

void RibbonBar::SyncFillOptions(int32_t tolerance)
{
    m_fillTolerance = tolerance;
    m_suppressControlCallbacks = true;
    if (m_fillTolSlider.GetSafeHwnd())
    {
        m_fillTolSlider.SetValue(static_cast<float>(tolerance), false);
    }
    m_suppressControlCallbacks = false;
}

void RibbonBar::SyncShapeOptions(tools::ShapeKind kind, bool hasStroke, bool hasFill, int32_t strokeWidth, bool aa)
{
    m_shapeKind = kind;
    m_shapeHasStroke = hasStroke;
    m_shapeHasFill = hasFill;
    m_shapeWidth = strokeWidth;
    m_shapeAA = aa;

    m_suppressControlCallbacks = true;
    if (m_shapeStrokeSwitch.GetSafeHwnd()) m_shapeStrokeSwitch.SetChecked(hasStroke, false, false);
    if (m_shapeFillSwitch.GetSafeHwnd()) m_shapeFillSwitch.SetChecked(hasFill, false, false);
    if (m_shapeWidthSlider.GetSafeHwnd()) m_shapeWidthSlider.SetValue(static_cast<float>(strokeWidth), false);
    if (m_shapeAASwitch.GetSafeHwnd()) m_shapeAASwitch.SetChecked(aa, false, false);
    m_suppressControlCallbacks = false;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void RibbonBar::SyncTextOptions(const std::wstring& fontFamily, float sizePt, bool bold, bool italic, bool underline)
{
    m_textFontFamily = fontFamily;
    m_textFontSizePt = sizePt;
    m_textBold = bold;
    m_textItalic = italic;
    m_textUnderline = underline;

    m_suppressControlCallbacks = true;
    if (m_textSizeSlider.GetSafeHwnd())
    {
        m_textSizeSlider.SetValue(sizePt, false);
    }
    if (m_textFontCombo.GetSafeHwnd())
    {
        const int idx = m_textFontCombo.FindStringExact(-1, fontFamily.c_str());
        if (idx >= 0)
        {
            m_textFontCombo.SetCurSel(idx);
        }
    }
    m_suppressControlCallbacks = false;
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SyncPickerOptions(bool sampleAllLayers)
{
    m_pickerSampleAll = sampleAllLayers;
    m_suppressControlCallbacks = true;
    if (m_pickerAllSwitch.GetSafeHwnd())
    {
        m_pickerAllSwitch.SetChecked(sampleAllLayers, false, false);
    }
    m_suppressControlCallbacks = false;
}

void RibbonBar::SyncSelectOptions(core::ResizeInterpolation interp)
{
    m_selectInterp = interp;
    m_suppressControlCallbacks = true;
    if (m_selectInterpTabs.GetSafeHwnd())
    {
        m_selectInterpTabs.SetSelectedIndex(interp == core::ResizeInterpolation::Nearest ? 1u : 0u, false, false);
    }
    m_suppressControlCallbacks = false;
}

void RibbonBar::SyncMagicWandOptions(const tools::MagicWandOptions& opts)
{
    m_wandOptions = opts;
    m_suppressControlCallbacks = true;
    if (m_wandTolSlider.GetSafeHwnd())
    {
        m_wandTolSlider.SetValue(static_cast<float>(opts.tolerance), false);
    }
    if (m_wandFeatherSlider.GetSafeHwnd())
    {
        m_wandFeatherSlider.SetValue(opts.featherPx, false);
    }
    if (m_wandContigSwitch.GetSafeHwnd())
    {
        m_wandContigSwitch.SetChecked(opts.contiguous, false, false);
    }
    if (m_wandAllLayersSwitch.GetSafeHwnd())
    {
        m_wandAllLayersSwitch.SetChecked(opts.sampleAllLayers, false, false);
    }
    if (m_wandMetricTabs.GetSafeHwnd())
    {
        m_wandMetricTabs.SetSelectedIndex(
            opts.metric == tools::ColorDistanceMetric::CieLabDeltaE76 ? 1u : 0u,
            false,
            false);
    }
    if (m_wandModeTabs.GetSafeHwnd())
    {
        size_t modeIdx = 0;
        if (opts.combineMode == core::CombineMode::Add) modeIdx = 1;
        else if (opts.combineMode == core::CombineMode::Subtract) modeIdx = 2;
        m_wandModeTabs.SetSelectedIndex(modeIdx, false, false);
    }
    m_suppressControlCallbacks = false;
}

void RibbonBar::SyncGrabCutOptions(bool isFgBrush, int32_t markerSize)
{
    m_grabCutIsFg = isFgBrush;
    m_grabCutMarkerSize = (std::max)(4, (std::min)(48, markerSize));
    m_suppressControlCallbacks = true;
    if (m_grabCutBrushTabs.GetSafeHwnd())
    {
        m_grabCutBrushTabs.SetSelectedIndex(m_grabCutIsFg ? 0u : 1u, false, false);
    }
    if (m_grabCutSizeSlider.GetSafeHwnd())
    {
        m_grabCutSizeSlider.SetValue(static_cast<float>(m_grabCutMarkerSize), false);
    }
    m_suppressControlCallbacks = false;
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void RibbonBar::SetGrabCutState(bool busy, bool hasSession, bool hasResult, bool hasStrokes)
{
    if (m_grabCutBusy == busy &&
        m_grabCutHasSession == hasSession &&
        m_grabCutHasResult == hasResult &&
        m_grabCutHasStrokes == hasStrokes)
    {
        return;
    }
    m_grabCutBusy = busy;
    m_grabCutHasSession = hasSession;
    m_grabCutHasResult = hasResult;
    m_grabCutHasStrokes = hasStrokes;

    if (m_grabCutBrushTabs.GetSafeHwnd())
    {
        m_grabCutBrushTabs.EnableWindow(!m_grabCutBusy);
    }
    if (m_grabCutSizeSlider.GetSafeHwnd())
    {
        m_grabCutSizeSlider.EnableWindow(!m_grabCutBusy);
    }
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildLayout(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

int RibbonBar::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }
    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();

    m_comboBgBrush.CreateSolidBrush(Theme::ToColorRef(m_theme.Palette().elevatedSurface));
    const CRect emptyRc(0, 0, 10, 10);

    // Brush Style SegmentedTabs
    m_brushStyleTabs.CreateControl(this, emptyRc, kCtrlBrushStyle);
    m_brushStyleTabs.SetItems({ L"Round", L"Callig", L"Air", L"Marker", L"Oil" });
    m_brushStyleTabs.SetSelectedIndex(0, false, false);
    m_brushStyleTabs.SetThemeMode(m_theme.Mode());
    m_brushStyleTabs.SetOnChanged([this](size_t idx) {
        if (m_suppressControlCallbacks) return;
        m_brushStyle = static_cast<tools::BrushStyle>(idx);
        UpdateContextControlVisibility();
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, m_brushSize, m_brushOpacity, m_calligraphyAngle, m_pencilAA);
        }
    });

    // Size Slider (shared for Brush / Pencil / Eraser)
    m_sizeSlider.CreateControl(this, emptyRc, kCtrlSizeSlider, L"Size");
    m_sizeSlider.SetRange(1.0f, 128.0f, 1.5f);
    m_sizeSlider.SetNotches({ 1.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f, 128.0f }, 3.0f);
    m_sizeSlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%dpx", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_sizeSlider.SetValue(static_cast<float>(m_brushSize), false);
    m_sizeSlider.SetThemeMode(m_theme.Mode());
    m_sizeSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        const int32_t sz = (std::max)(1, static_cast<int32_t>(std::lround(v)));
        if (m_activeTool == tools::ToolId::Pencil) m_pencilSize = sz;
        else if (m_activeTool == tools::ToolId::Eraser) m_eraserSize = sz;
        else m_brushSize = sz;
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, sz, m_brushOpacity, m_calligraphyAngle, m_pencilAA);
        }
    });

    // Opacity Slider
    m_opacitySlider.CreateControl(this, emptyRc, kCtrlOpacitySlider, L"Opacity");
    m_opacitySlider.SetRange(1.0f, 100.0f, 1.0f);
    m_opacitySlider.SetNotches({ 10.0f, 25.0f, 50.0f, 75.0f, 100.0f }, 4.0f);
    m_opacitySlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%d%%", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_opacitySlider.SetValue(100.0f, false);
    m_opacitySlider.SetThemeMode(m_theme.Mode());
    m_opacitySlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_brushOpacity = (std::max)(0.01f, (std::min)(1.0f, v / 100.0f));
        const int32_t sz = (m_activeTool == tools::ToolId::Eraser) ? m_eraserSize : m_brushSize;
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, sz, m_brushOpacity, m_calligraphyAngle, m_pencilAA);
        }
    });

    // Calligraphy DetentDial
    m_angleDial.CreateControl(this, emptyRc, kCtrlAngleDial, L"");
    m_angleDial.SetAngle(m_calligraphyAngle, false);
    m_angleDial.SetThemeMode(m_theme.Mode());
    m_angleDial.SetOnChanged([this](float deg, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_calligraphyAngle = deg;
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, m_brushSize, m_brushOpacity, m_calligraphyAngle, m_pencilAA);
        }
    });

    // Pencil AA InkSwitch
    m_pencilAASwitch.CreateControl(this, emptyRc, kCtrlPencilAA, L"AA");
    m_pencilAASwitch.SetChecked(m_pencilAA, false, false);
    m_pencilAASwitch.SetThemeMode(m_theme.Mode());
    m_pencilAASwitch.SetOnToggled([this](bool aa) {
        if (m_suppressControlCallbacks) return;
        m_pencilAA = aa;
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, m_pencilSize, m_brushOpacity, m_calligraphyAngle, m_pencilAA);
        }
    });

    // Fill Tolerance Slider
    m_fillTolSlider.CreateControl(this, emptyRc, kCtrlFillTolSlider, L"Tol");
    m_fillTolSlider.SetRange(0.0f, 255.0f, 1.0f);
    m_fillTolSlider.SetNotches({ 0.0f, 16.0f, 32.0f, 64.0f, 128.0f, 255.0f }, 6.0f);
    m_fillTolSlider.SetValue(static_cast<float>(m_fillTolerance), false);
    m_fillTolSlider.SetThemeMode(m_theme.Mode());
    m_fillTolSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_fillTolerance = static_cast<int32_t>(std::lround(v));
        if (onFillToleranceChanged)
        {
            onFillToleranceChanged(m_fillTolerance);
        }
    });

    // Shape controls
    m_shapeStrokeSwitch.CreateControl(this, emptyRc, kCtrlShapeStroke, L"Stroke");
    m_shapeStrokeSwitch.SetChecked(m_shapeHasStroke, false, false);
    m_shapeStrokeSwitch.SetThemeMode(m_theme.Mode());
    m_shapeStrokeSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_shapeHasStroke = v;
        if (onShapeOptionsChanged) onShapeOptionsChanged(m_shapeKind, m_shapeHasStroke, m_shapeHasFill, m_shapeWidth, m_shapeAA);
    });

    m_shapeFillSwitch.CreateControl(this, emptyRc, kCtrlShapeFill, L"Fill");
    m_shapeFillSwitch.SetChecked(m_shapeHasFill, false, false);
    m_shapeFillSwitch.SetThemeMode(m_theme.Mode());
    m_shapeFillSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_shapeHasFill = v;
        if (onShapeOptionsChanged) onShapeOptionsChanged(m_shapeKind, m_shapeHasStroke, m_shapeHasFill, m_shapeWidth, m_shapeAA);
    });

    m_shapeWidthSlider.CreateControl(this, emptyRc, kCtrlShapeWidth, L"Width");
    m_shapeWidthSlider.SetRange(1.0f, 64.0f, 1.4f);
    m_shapeWidthSlider.SetNotches({ 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f }, 2.0f);
    m_shapeWidthSlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%dpx", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_shapeWidthSlider.SetValue(static_cast<float>(m_shapeWidth), false);
    m_shapeWidthSlider.SetThemeMode(m_theme.Mode());
    m_shapeWidthSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_shapeWidth = (std::max)(1, static_cast<int32_t>(std::lround(v)));
        if (onShapeOptionsChanged) onShapeOptionsChanged(m_shapeKind, m_shapeHasStroke, m_shapeHasFill, m_shapeWidth, m_shapeAA);
    });

    m_shapeAASwitch.CreateControl(this, emptyRc, kCtrlShapeAA, L"AA");
    m_shapeAASwitch.SetChecked(m_shapeAA, false, false);
    m_shapeAASwitch.SetThemeMode(m_theme.Mode());
    m_shapeAASwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_shapeAA = v;
        if (onShapeOptionsChanged) onShapeOptionsChanged(m_shapeKind, m_shapeHasStroke, m_shapeHasFill, m_shapeWidth, m_shapeAA);
    });

    // Text Font Combo + Size Slider
    m_textFontCombo.Create(
        WS_CHILD | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
        CRect(0, 0, 120, 200),
        this,
        kCtrlTextFont);
    PopulateFontCombo();
    UpdateFontComboFont();

    m_textSizeSlider.CreateControl(this, emptyRc, kCtrlTextSize, L"Pt");
    m_textSizeSlider.SetRange(8.0f, 144.0f, 1.4f);
    m_textSizeSlider.SetNotches({ 8.0f, 12.0f, 16.0f, 24.0f, 36.0f, 48.0f, 72.0f, 144.0f }, 3.0f);
    m_textSizeSlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%dpt", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_textSizeSlider.SetValue(m_textFontSizePt, false);
    m_textSizeSlider.SetThemeMode(m_theme.Mode());
    m_textSizeSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_textFontSizePt = v;
        if (onTextOptionsChanged) onTextOptionsChanged(m_textFontFamily, m_textFontSizePt, m_textBold, m_textItalic, m_textUnderline);
    });

    // Picker All Layers
    m_pickerAllSwitch.CreateControl(this, emptyRc, kCtrlPickerAll, L"All Layers");
    m_pickerAllSwitch.SetChecked(m_pickerSampleAll, false, false);
    m_pickerAllSwitch.SetThemeMode(m_theme.Mode());
    m_pickerAllSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_pickerSampleAll = v;
        if (onPickerSampleAllChanged) onPickerSampleAllChanged(v);
    });

    // Select Interpolation
    m_selectInterpTabs.CreateControl(this, emptyRc, kCtrlSelectInterp);
    m_selectInterpTabs.SetItems({ L"Smooth", L"Crisp" });
    m_selectInterpTabs.SetSelectedIndex(0, false, false);
    m_selectInterpTabs.SetThemeMode(m_theme.Mode());
    m_selectInterpTabs.SetOnChanged([this](size_t idx) {
        if (m_suppressControlCallbacks) return;
        m_selectInterp = (idx == 1) ? core::ResizeInterpolation::Nearest : core::ResizeInterpolation::Bilinear;
        if (onSelectInterpChanged) onSelectInterpChanged(m_selectInterp);
    });

    // Magic Wand Options
    m_wandTolSlider.CreateControl(this, emptyRc, kCtrlWandTolSlider, L"Tol");
    m_wandTolSlider.SetRange(0.0f, 255.0f, 1.0f);
    m_wandTolSlider.SetNotches({ 0.0f, 16.0f, 32.0f, 64.0f, 128.0f, 255.0f }, 6.0f);
    m_wandTolSlider.SetValue(static_cast<float>(m_wandOptions.tolerance), false);
    m_wandTolSlider.SetThemeMode(m_theme.Mode());
    m_wandTolSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_wandOptions.tolerance = (std::max)(0, (std::min)(255, static_cast<int>(std::lround(v))));
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    m_wandFeatherSlider.CreateControl(this, emptyRc, kCtrlWandFeatherSlider, L"Feather");
    m_wandFeatherSlider.SetRange(0.0f, 10.0f, 1.0f);
    m_wandFeatherSlider.SetNotches({ 0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f }, 0.4f);
    m_wandFeatherSlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        const float rounded = std::round(v);
        if (std::fabs(v - rounded) < 0.05f)
        {
            std::swprintf(buf, 16, L"%dpx", static_cast<int>(rounded));
        }
        else
        {
            std::swprintf(buf, 16, L"%.1fpx", static_cast<double>(v));
        }
        return buf;
    });
    m_wandFeatherSlider.SetValue(m_wandOptions.featherPx, false);
    m_wandFeatherSlider.SetThemeMode(m_theme.Mode());
    m_wandFeatherSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks) return;
        m_wandOptions.featherPx = (std::max)(0.0f, (std::min)(10.0f, v));
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    m_wandContigSwitch.CreateControl(this, emptyRc, kCtrlWandContiguous, L"Contiguous");
    m_wandContigSwitch.SetChecked(m_wandOptions.contiguous, false, false);
    m_wandContigSwitch.SetThemeMode(m_theme.Mode());
    m_wandContigSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_wandOptions.contiguous = v;
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    m_wandAllLayersSwitch.CreateControl(this, emptyRc, kCtrlWandSampleAll, L"All Layers");
    m_wandAllLayersSwitch.SetChecked(m_wandOptions.sampleAllLayers, false, false);
    m_wandAllLayersSwitch.SetThemeMode(m_theme.Mode());
    m_wandAllLayersSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        m_wandOptions.sampleAllLayers = v;
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    m_wandMetricTabs.CreateControl(this, emptyRc, kCtrlWandMetric);
    m_wandMetricTabs.SetItems({ L"RGB", L"CIE Lab" });
    m_wandMetricTabs.SetSelectedIndex(0, false, false);
    m_wandMetricTabs.SetThemeMode(m_theme.Mode());
    m_wandMetricTabs.SetOnChanged([this](size_t idx) {
        if (m_suppressControlCallbacks) return;
        m_wandOptions.metric = (idx == 1)
            ? tools::ColorDistanceMetric::CieLabDeltaE76
            : tools::ColorDistanceMetric::RgbEuclidean;
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    m_wandModeTabs.CreateControl(this, emptyRc, kCtrlWandMode);
    m_wandModeTabs.SetItems({ L"New", L"Add", L"Subtract" });
    m_wandModeTabs.SetSelectedIndex(0, false, false);
    m_wandModeTabs.SetThemeMode(m_theme.Mode());
    m_wandModeTabs.SetOnChanged([this](size_t idx) {
        if (m_suppressControlCallbacks) return;
        if (idx == 1) m_wandOptions.combineMode = core::CombineMode::Add;
        else if (idx == 2) m_wandOptions.combineMode = core::CombineMode::Subtract;
        else m_wandOptions.combineMode = core::CombineMode::Replace;
        if (onMagicWandOptionsChanged) onMagicWandOptionsChanged(m_wandOptions);
    });

    // GrabCut / Remove Background Options
    m_grabCutBrushTabs.CreateControl(this, emptyRc, kCtrlGrabCutBrushMode);
    m_grabCutBrushTabs.SetItems({ L"FG Brush", L"BG Brush" });
    m_grabCutBrushTabs.SetSelectedIndex(m_grabCutIsFg ? 0u : 1u, false, false);
    m_grabCutBrushTabs.SetThemeMode(m_theme.Mode());
    m_grabCutBrushTabs.SetOnChanged([this](size_t idx) {
        if (m_suppressControlCallbacks || m_grabCutBusy) return;
        m_grabCutIsFg = (idx == 0);
        if (onGrabCutBrushModeChanged) onGrabCutBrushModeChanged(m_grabCutIsFg);
        if (GetSafeHwnd())
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
    });

    m_grabCutSizeSlider.CreateControl(this, emptyRc, kCtrlGrabCutSizeSlider, L"Marker");
    m_grabCutSizeSlider.SetRange(4.0f, 48.0f, 1.0f);
    m_grabCutSizeSlider.SetNotches({ 4.0f, 8.0f, 12.0f, 16.0f, 24.0f, 32.0f, 48.0f }, 1.5f);
    m_grabCutSizeSlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%dpx", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_grabCutSizeSlider.SetValue(static_cast<float>(m_grabCutMarkerSize), false);
    m_grabCutSizeSlider.SetThemeMode(m_theme.Mode());
    m_grabCutSizeSlider.SetOnChanged([this](float v, bool /*isFinalRelease*/) {
        if (m_suppressControlCallbacks || m_grabCutBusy) return;
        m_grabCutMarkerSize = (std::max)(4, (std::min)(48, static_cast<int32_t>(std::lround(v))));
        if (onGrabCutMarkerSizeChanged) onGrabCutMarkerSizeChanged(m_grabCutMarkerSize);
    });

    // View Toggles: Ruler & Gridlines
    m_rulerSwitch.CreateControl(this, emptyRc, kCtrlRulerSwitch, L"Ruler");
    m_rulerSwitch.SetChecked(true, false, false);
    m_rulerSwitch.SetThemeMode(m_theme.Mode());
    m_rulerSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        if (onRulerToggled) onRulerToggled(v);
    });

    m_gridSwitch.CreateControl(this, emptyRc, kCtrlGridSwitch, L"Grid");
    m_gridSwitch.SetChecked(false, false, false);
    m_gridSwitch.SetThemeMode(m_theme.Mode());
    m_gridSwitch.SetOnToggled([this](bool v) {
        if (m_suppressControlCallbacks) return;
        if (onGridToggled) onGridToggled(v);
    });

    CRect rc;
    GetClientRect(&rc);
    RebuildLayout(rc.Width(), rc.Height());
    return 0;
}

void RibbonBar::OnDestroy()
{
    m_hueOrbitPopup.ClosePopup();
    DiscardDeviceResources();
    m_labelFormat.Reset();
    m_smallFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    m_comboBgBrush.DeleteObject();
    m_comboFont.DeleteObject();
    CWnd::OnDestroy();
}

BOOL RibbonBar::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void RibbonBar::OnPaint()
{
    CPaintDC dc(this);
    CRect rc;
    GetClientRect(&rc);
    if (rc.Width() <= 0 || rc.Height() <= 0)
    {
        return;
    }
    Render(rc.Width(), rc.Height());
}

void RibbonBar::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    if (nType == SIZE_MINIMIZED || cx <= 0 || cy <= 0)
    {
        return;
    }
    if (m_renderTarget)
    {
        const HRESULT hr = m_renderTarget->Resize(D2D1::SizeU(static_cast<UINT32>(cx), static_cast<UINT32>(cy)));
        if (hr == D2DERR_RECREATE_TARGET)
        {
            DiscardDeviceResources();
        }
    }
    RebuildLayout(cx, cy);
    Invalidate(FALSE);
}

void RibbonBar::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    const int hit = HitTestButton(point);
    if (hit >= 0 && m_buttons[static_cast<size_t>(hit)].enabled)
    {
        m_pressedBtn = hit;
        SetCapture();
        Invalidate(FALSE);
    }
}

void RibbonBar::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (m_pressedBtn >= 0)
    {
        const int idx = m_pressedBtn;
        m_pressedBtn = -1;
        if (::GetCapture() == m_hWnd)
        {
            ::ReleaseCapture();
        }
        if (HitTestButton(point) == idx &&
            idx < static_cast<int>(m_buttons.size()) &&
            m_buttons[static_cast<size_t>(idx)].enabled)
        {
            InvokeButton(m_buttons[static_cast<size_t>(idx)], false);
        }
        Invalidate(FALSE);
    }
}

void RibbonBar::OnRButtonDown(UINT /*nFlags*/, CPoint point)
{
    const int hit = HitTestButton(point);
    if (hit >= 0)
    {
        const ClickButton& btn = m_buttons[static_cast<size_t>(hit)];
        if (btn.enabled && (btn.kind == HitKind::PaletteSwatch || btn.kind == HitKind::RecentSwatch))
        {
            InvokeButton(btn, true);
        }
    }
}

void RibbonBar::OnMouseMove(UINT /*nFlags*/, CPoint point)
{
    if (!m_trackingLeave)
    {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = m_hWnd;
        if (::TrackMouseEvent(&tme))
        {
            m_trackingLeave = true;
        }
    }
    const int hit = HitTestButton(point);
    if (hit != m_hoverBtn)
    {
        m_hoverBtn = hit;
        Invalidate(FALSE);
    }
}

void RibbonBar::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hoverBtn != -1)
    {
        m_hoverBtn = -1;
        Invalidate(FALSE);
    }
}

void RibbonBar::OnFontComboSelChange()
{
    if (m_suppressControlCallbacks || !m_textFontCombo.GetSafeHwnd())
    {
        return;
    }
    const int sel = m_textFontCombo.GetCurSel();
    if (sel >= 0)
    {
        CString text;
        m_textFontCombo.GetLBText(sel, text);
        m_textFontFamily = text.GetString();
        if (onTextOptionsChanged)
        {
            onTextOptionsChanged(m_textFontFamily, m_textFontSizePt, m_textBold, m_textItalic, m_textUnderline);
        }
    }
}

HBRUSH RibbonBar::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (pWnd && pWnd->GetSafeHwnd() == m_textFontCombo.GetSafeHwnd())
    {
        const ThemePalette& pal = m_theme.Palette();
        pDC->SetTextColor(Theme::ToColorRef(pal.textPrimary));
        pDC->SetBkColor(Theme::ToColorRef(pal.elevatedSurface));
        if (!m_comboBgBrush.GetSafeHandle())
        {
            m_comboBgBrush.CreateSolidBrush(Theme::ToColorRef(pal.elevatedSurface));
        }
        return static_cast<HBRUSH>(m_comboBgBrush.GetSafeHandle());
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

void RibbonBar::PopulateFontCombo()
{
    if (!m_textFontCombo.GetSafeHwnd())
    {
        return;
    }
    static constexpr const wchar_t* kFonts[] = {
        L"Segoe UI",
        L"맑은 고딕",
        L"Consolas",
        L"Arial",
        L"Georgia",
        L"Times New Roman",
        L"Verdana",
        L"Courier New"
    };
    m_textFontCombo.ResetContent();
    for (const wchar_t* f : kFonts)
    {
        m_textFontCombo.AddString(f);
    }
    m_textFontCombo.SetCurSel(0);
}

void RibbonBar::UpdateFontComboFont()
{
    if (!m_textFontCombo.GetSafeHwnd())
    {
        return;
    }
    m_comboFont.DeleteObject();
    const int fontH = -LayoutMetrics::ScaleDip(12, m_dpi);
    m_comboFont.CreateFontW(
        fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    m_textFontCombo.SetFont(&m_comboFont);
}

void RibbonBar::RebuildLayout(int clientW, int clientH)
{
    (void)clientH;
    const float scale = static_cast<float>(m_dpi) / 96.0f;

    m_buttons.clear();
    m_row1DividersX.clear();

    const float r1Y = 6.0f * scale;
    const float r1H = 30.0f * scale;
    float x = 8.0f * scale;

    auto pushCmd = [&](RibbonCommand cmd, UINT iconId, const std::wstring& lbl, float wDip, bool enabled) {
        const float w = wDip * scale;
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn,
            static_cast<int>(cmd),
            D2D1::RectF(x, r1Y, x + w, r1Y + r1H),
            iconId,
            lbl,
            enabled,
            false
        });
        x += w + 3.0f * scale;
    };

    // File & Edit Group
    pushCmd(RibbonCommand::FileNew, IDB_ICON_NEW, L"", 28.0f, true);
    pushCmd(RibbonCommand::FileOpen, IDB_ICON_OPEN, L"", 28.0f, true);
    pushCmd(RibbonCommand::FileSave, IDB_ICON_SAVE, L"", 28.0f, true);
    pushCmd(RibbonCommand::FileSaveAs, IDB_ICON_SAVE, L"As", 36.0f, true);
    pushCmd(RibbonCommand::EditUndo, IDB_ICON_UNDO, L"", 28.0f, m_canUndo);
    pushCmd(RibbonCommand::EditRedo, IDB_ICON_REDO, L"", 28.0f, m_canRedo);

    m_row1DividersX.push_back(x + 3.0f * scale);
    x += 8.0f * scale;

    // Tools Group (Phase 2 active + Phase 3/4 slots ready)
    struct ToolSlot { tools::ToolId id; UINT icon; bool enabled; };
    const ToolSlot kTools[] = {
        { tools::ToolId::Pencil,        IDB_ICON_PENCIL,        true },
        { tools::ToolId::Brush,         IDB_ICON_BRUSH,         true },
        { tools::ToolId::Eraser,        IDB_ICON_ERASER,        true },
        { tools::ToolId::Fill,          IDB_ICON_FILL,          true },
        { tools::ToolId::Text,          IDB_ICON_TEXT,          true },
        { tools::ToolId::Picker,        IDB_ICON_PICKER,        true },
        { tools::ToolId::Zoom,          IDB_ICON_ZOOM,          true },
        { tools::ToolId::SelectRect,    IDB_ICON_SELECT_RECT,   true },
        { tools::ToolId::SelectLasso,   IDB_ICON_SELECT_LASSO,  true },
        { tools::ToolId::MagicWand,     IDB_ICON_MAGIC_WAND,    true },
        { tools::ToolId::GrabCutMarker, IDB_ICON_REMOVE_BG,     true }
    };
    const float toolW = 26.0f * scale;
    for (const ToolSlot& ts : kTools)
    {
        m_buttons.push_back(ClickButton{
            HitKind::ToolBtn,
            static_cast<int>(ts.id),
            D2D1::RectF(x, r1Y, x + toolW, r1Y + r1H),
            ts.icon,
            L"",
            ts.enabled,
            ts.enabled && (m_activeTool == ts.id)
        });
        x += toolW + 2.0f * scale;
    }

    // GrabCut FG (#16A34A) / BG (#DC2626) marker quick-toggle buttons
    m_buttons.push_back(ClickButton{
        HitKind::GrabCutFgBtn,
        0,
        D2D1::RectF(x, r1Y, x + toolW, r1Y + r1H),
        IDB_ICON_FG_MARKER,
        L"",
        !m_grabCutBusy,
        (m_activeTool == tools::ToolId::GrabCutMarker) && m_grabCutIsFg
    });
    x += toolW + 2.0f * scale;
    m_buttons.push_back(ClickButton{
        HitKind::GrabCutBgBtn,
        0,
        D2D1::RectF(x, r1Y, x + toolW, r1Y + r1H),
        IDB_ICON_BG_MARKER,
        L"",
        !m_grabCutBusy,
        (m_activeTool == tools::ToolId::GrabCutMarker) && !m_grabCutIsFg
    });
    x += toolW + 4.0f * scale;

    m_row1DividersX.push_back(x + 2.0f * scale);
    x += 7.0f * scale;

    // 10 ShapeKind compact 5x2 selector
    const float shW = 20.0f * scale;
    const float shH = 16.0f * scale;
    const float shGap = 2.0f * scale;
    const float shTop = 4.0f * scale;
    for (int i = 0; i < 10; ++i)
    {
        const int col = i % 5;
        const int row = i / 5;
        const float sx = x + static_cast<float>(col) * (shW + shGap);
        const float sy = shTop + static_cast<float>(row) * (shH + shGap);
        const tools::ShapeKind sk = static_cast<tools::ShapeKind>(i);
        m_buttons.push_back(ClickButton{
            HitKind::ShapeBtn,
            i,
            D2D1::RectF(sx, sy, sx + shW, sy + shH),
            0,
            L"",
            true,
            (m_activeTool == tools::ToolId::Shape && m_shapeKind == sk)
        });
    }
    x += 5.0f * (shW + shGap) + 4.0f * scale;
    m_row1DividersX.push_back(x + 2.0f * scale);
    x += 7.0f * scale;

    // Colors & Theme (right-aligned or flowing cleanly from x)
    const float fW = static_cast<float>(clientW);
    const float themeW = 30.0f * scale;
    const float orbitW = 48.0f * scale;
    const float swSize = 15.0f * scale;
    const float swGap = 2.0f * scale;
    const float palW = 10.0f * (swSize + swGap);
    const float recW = 4.0f * (swSize + swGap);
    const float priSecW = 48.0f * scale;
    const float totalColorW = priSecW + palW + recW + orbitW + themeW + 24.0f * scale;
    float cx = (std::max)(x, fW - totalColorW - 8.0f * scale);

    // Primary / Secondary Swatches + Swap
    m_primarySwatchRect = D2D1::RectF(cx, r1Y + 2.0f * scale, cx + 18.0f * scale, r1Y + 20.0f * scale);
    m_secondarySwatchRect = D2D1::RectF(cx + 10.0f * scale, r1Y + 12.0f * scale, cx + 28.0f * scale, r1Y + 30.0f * scale);
    m_buttons.push_back(ClickButton{
        HitKind::PrimarySwatch, 0, m_primarySwatchRect, 0, L"", true, m_editingPrimary
    });
    m_buttons.push_back(ClickButton{
        HitKind::SecondarySwatch, 0, m_secondarySwatchRect, 0, L"", true, !m_editingPrimary
    });
    m_buttons.push_back(ClickButton{
        HitKind::SwapColorsBtn, 0,
        D2D1::RectF(cx + 30.0f * scale, r1Y + 6.0f * scale, cx + 44.0f * scale, r1Y + 24.0f * scale),
        0, L"\x21C4", true, false
    });
    cx += priSecW + 4.0f * scale;

    // 20-color palette (10x2)
    for (int i = 0; i < 20; ++i)
    {
        const int col = i % 10;
        const int row = i / 10;
        const float px = cx + static_cast<float>(col) * (swSize + swGap);
        const float py = shTop + static_cast<float>(row) * (swSize + swGap);
        m_buttons.push_back(ClickButton{
            HitKind::PaletteSwatch, i, D2D1::RectF(px, py, px + swSize, py + swSize), 0, L"", true, false
        });
    }
    cx += palW + 6.0f * scale;

    // Recent colors (4x2) if space permits
    if (cx + recW + orbitW + themeW + 8.0f * scale <= fW)
    {
        for (int i = 0; i < static_cast<int>(m_recentColors.size()) && i < 8; ++i)
        {
            const int col = i % 4;
            const int row = i / 4;
            const float px = cx + static_cast<float>(col) * (swSize + swGap);
            const float py = shTop + static_cast<float>(row) * (swSize + swGap);
            m_buttons.push_back(ClickButton{
                HitKind::RecentSwatch, i, D2D1::RectF(px, py, px + swSize, py + swSize), 0, L"", true, false
            });
        }
        cx += recW + 6.0f * scale;
    }

    // HueOrbit popup trigger
    m_buttons.push_back(ClickButton{
        HitKind::HueOrbitBtn, 0, D2D1::RectF(cx, r1Y, cx + orbitW, r1Y + r1H), 0, L"Hue", true, false
    });
    cx += orbitW + 4.0f * scale;

    // Theme toggle
    m_buttons.push_back(ClickButton{
        HitKind::CommandBtn,
        static_cast<int>(RibbonCommand::ToggleTheme),
        D2D1::RectF((std::min)(cx, fW - themeW - 8.0f * scale), r1Y, (std::min)(cx + themeW, fW - 8.0f * scale), r1Y + r1H),
        IDB_ICON_THEME_TOGGLE,
        L"",
        true,
        false
    });

    // -----------------------------------------------------------------------
    // Row 2: Contextual Tool Options (Left) & Image/View Strip (Right)
    // -----------------------------------------------------------------------
    const int r2Top = LayoutMetrics::ScaleDip(50, m_dpi);
    const int r2H = LayoutMetrics::ScaleDip(36, m_dpi);
    const int r2BtnH = LayoutMetrics::ScaleDip(28, m_dpi);
    const int r2BtnTop = r2Top + (r2H - r2BtnH) / 2;

    // Right side: Image & View strip
    const float rightViewW = 468.0f * scale;
    float rx = (std::max)(8.0f * scale, fW - rightViewW - 8.0f * scale);
    auto pushImgBtn = [&](RibbonCommand cmd, const std::wstring& lbl, float wDip, bool enabled) {
        const float bw = wDip * scale;
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn,
            static_cast<int>(cmd),
            D2D1::RectF(rx, static_cast<float>(r2BtnTop), rx + bw, static_cast<float>(r2BtnTop + r2BtnH)),
            0,
            lbl,
            enabled,
            false
        });
        rx += bw + 3.0f * scale;
    };

    pushImgBtn(RibbonCommand::CropToSelection, L"Crop", 40.0f, m_hasSelection);
    pushImgBtn(RibbonCommand::Rotate90CCW, L"90L", 32.0f, true);
    pushImgBtn(RibbonCommand::Rotate90CW, L"90R", 32.0f, true);
    pushImgBtn(RibbonCommand::Rotate180, L"180", 32.0f, true);
    pushImgBtn(RibbonCommand::FlipHorizontal, L"FlipH", 38.0f, true);
    pushImgBtn(RibbonCommand::FlipVertical, L"FlipV", 38.0f, true);
    pushImgBtn(RibbonCommand::ResizeDialog, L"Resize", 48.0f, true);

    const int rulerW = LayoutMetrics::ScaleDip(74, m_dpi);
    const int gridW = LayoutMetrics::ScaleDip(70, m_dpi);
    const int swCtrlY = r2Top + LayoutMetrics::ScaleDip(4, m_dpi);
    const int swCtrlH = LayoutMetrics::ScaleDip(28, m_dpi);
    if (m_rulerSwitch.GetSafeHwnd())
    {
        m_rulerSwitch.MoveWindow(static_cast<int>(std::lround(rx)) + LayoutMetrics::ScaleDip(4, m_dpi), swCtrlY, rulerW, swCtrlH);
    }
    if (m_gridSwitch.GetSafeHwnd())
    {
        m_gridSwitch.MoveWindow(static_cast<int>(std::lround(rx)) + LayoutMetrics::ScaleDip(8, m_dpi) + rulerW, swCtrlY, gridW, swCtrlH);
    }

    // Left side: Contextual Tool Options
    int lx = LayoutMetrics::ScaleDip(8, m_dpi);
    if (m_activeTool == tools::ToolId::Brush)
    {
        const int tabsW = LayoutMetrics::ScaleDip(244, m_dpi);
        const int szW = LayoutMetrics::ScaleDip(142, m_dpi);
        const int opW = LayoutMetrics::ScaleDip(142, m_dpi);
        const int dialW = LayoutMetrics::ScaleDip(80, m_dpi);
        if (m_brushStyleTabs.GetSafeHwnd()) m_brushStyleTabs.MoveWindow(lx, swCtrlY, tabsW, swCtrlH);
        lx += tabsW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_sizeSlider.GetSafeHwnd()) m_sizeSlider.MoveWindow(lx, swCtrlY, szW, swCtrlH);
        lx += szW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_opacitySlider.GetSafeHwnd()) m_opacitySlider.MoveWindow(lx, swCtrlY, opW, swCtrlH);
        lx += opW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_angleDial.GetSafeHwnd()) m_angleDial.MoveWindow(lx, r2Top, dialW, r2H);
    }
    else if (m_activeTool == tools::ToolId::Pencil)
    {
        const int szW = LayoutMetrics::ScaleDip(160, m_dpi);
        const int aaW = LayoutMetrics::ScaleDip(66, m_dpi);
        if (m_sizeSlider.GetSafeHwnd()) m_sizeSlider.MoveWindow(lx, swCtrlY, szW, swCtrlH);
        lx += szW + LayoutMetrics::ScaleDip(8, m_dpi);
        if (m_pencilAASwitch.GetSafeHwnd()) m_pencilAASwitch.MoveWindow(lx, swCtrlY, aaW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Eraser)
    {
        const int szW = LayoutMetrics::ScaleDip(170, m_dpi);
        const int opW = LayoutMetrics::ScaleDip(170, m_dpi);
        if (m_sizeSlider.GetSafeHwnd()) m_sizeSlider.MoveWindow(lx, swCtrlY, szW, swCtrlH);
        lx += szW + LayoutMetrics::ScaleDip(8, m_dpi);
        if (m_opacitySlider.GetSafeHwnd()) m_opacitySlider.MoveWindow(lx, swCtrlY, opW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Fill)
    {
        const int tolW = LayoutMetrics::ScaleDip(230, m_dpi);
        if (m_fillTolSlider.GetSafeHwnd()) m_fillTolSlider.MoveWindow(lx, swCtrlY, tolW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Shape)
    {
        const int stW = LayoutMetrics::ScaleDip(80, m_dpi);
        const int flW = LayoutMetrics::ScaleDip(64, m_dpi);
        const int wdW = LayoutMetrics::ScaleDip(165, m_dpi);
        const int aaW = LayoutMetrics::ScaleDip(62, m_dpi);
        if (m_shapeStrokeSwitch.GetSafeHwnd()) m_shapeStrokeSwitch.MoveWindow(lx, swCtrlY, stW, swCtrlH);
        lx += stW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_shapeFillSwitch.GetSafeHwnd()) m_shapeFillSwitch.MoveWindow(lx, swCtrlY, flW, swCtrlH);
        lx += flW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_shapeWidthSlider.GetSafeHwnd()) m_shapeWidthSlider.MoveWindow(lx, swCtrlY, wdW, swCtrlH);
        lx += wdW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_shapeAASwitch.GetSafeHwnd()) m_shapeAASwitch.MoveWindow(lx, swCtrlY, aaW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Text)
    {
        const int comboW = LayoutMetrics::ScaleDip(138, m_dpi);
        const int szW = LayoutMetrics::ScaleDip(156, m_dpi);
        const int comboH = LayoutMetrics::ScaleDip(24, m_dpi);
        const int comboY = r2Top + (r2H - comboH) / 2;
        if (m_textFontCombo.GetSafeHwnd()) m_textFontCombo.MoveWindow(lx, comboY, comboW, LayoutMetrics::ScaleDip(220, m_dpi));
        lx += comboW + LayoutMetrics::ScaleDip(6, m_dpi);
        if (m_textSizeSlider.GetSafeHwnd()) m_textSizeSlider.MoveWindow(lx, swCtrlY, szW, swCtrlH);
        lx += szW + LayoutMetrics::ScaleDip(8, m_dpi);

        const float biuW = 26.0f * scale;
        float fx = static_cast<float>(lx);
        m_buttons.push_back(ClickButton{
            HitKind::TextBoldBtn, 0,
            D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + biuW, static_cast<float>(r2BtnTop + r2BtnH)),
            0, L"B", true, m_textBold
        });
        fx += biuW + 3.0f * scale;
        m_buttons.push_back(ClickButton{
            HitKind::TextItalicBtn, 0,
            D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + biuW, static_cast<float>(r2BtnTop + r2BtnH)),
            0, L"I", true, m_textItalic
        });
        fx += biuW + 3.0f * scale;
        m_buttons.push_back(ClickButton{
            HitKind::TextUnderlineBtn, 0,
            D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + biuW, static_cast<float>(r2BtnTop + r2BtnH)),
            0, L"U", true, m_textUnderline
        });
    }
    else if (m_activeTool == tools::ToolId::Picker)
    {
        const int allW = LayoutMetrics::ScaleDip(116, m_dpi);
        if (m_pickerAllSwitch.GetSafeHwnd()) m_pickerAllSwitch.MoveWindow(lx, swCtrlY, allW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Zoom)
    {
        float fx = static_cast<float>(lx);
        const float b1W = 48.0f * scale;
        const float b2W = 44.0f * scale;
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn, static_cast<int>(RibbonCommand::Zoom100),
            D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + b1W, static_cast<float>(r2BtnTop + r2BtnH)),
            0, L"100%", true, false
        });
        fx += b1W + 4.0f * scale;
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn, static_cast<int>(RibbonCommand::ZoomFit),
            D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + b2W, static_cast<float>(r2BtnTop + r2BtnH)),
            0, L"Fit", true, false
        });
    }
    else if (m_activeTool == tools::ToolId::SelectRect || m_activeTool == tools::ToolId::SelectLasso)
    {
        float fx = static_cast<float>(lx);
        auto addSelBtn = [&](RibbonCommand cmd, const wchar_t* lbl, bool enabled) {
            const float bw = 42.0f * scale;
            m_buttons.push_back(ClickButton{
                HitKind::CommandBtn, static_cast<int>(cmd),
                D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + bw, static_cast<float>(r2BtnTop + r2BtnH)),
                0, lbl, enabled, false
            });
            fx += bw + 4.0f * scale;
        };
        addSelBtn(RibbonCommand::SelectAll, L"All", true);
        addSelBtn(RibbonCommand::SelectInvert, L"Invert", m_hasSelection);
        addSelBtn(RibbonCommand::DeleteSelection, L"Del", m_hasSelection);
        const int tabsW = LayoutMetrics::ScaleDip(132, m_dpi);
        if (m_selectInterpTabs.GetSafeHwnd())
        {
            m_selectInterpTabs.MoveWindow(static_cast<int>(std::lround(fx)) + LayoutMetrics::ScaleDip(4, m_dpi), swCtrlY, tabsW, swCtrlH);
        }
    }
    else if (m_activeTool == tools::ToolId::MagicWand)
    {
        const int tolW = LayoutMetrics::ScaleDip(138, m_dpi);
        const int featherW = LayoutMetrics::ScaleDip(138, m_dpi);
        const int contigW = LayoutMetrics::ScaleDip(104, m_dpi);
        const int allW = LayoutMetrics::ScaleDip(102, m_dpi);
        const int metricW = LayoutMetrics::ScaleDip(106, m_dpi);
        const int modeW = LayoutMetrics::ScaleDip(144, m_dpi);
        const int gap = LayoutMetrics::ScaleDip(4, m_dpi);

        if (m_wandTolSlider.GetSafeHwnd()) m_wandTolSlider.MoveWindow(lx, swCtrlY, tolW, swCtrlH);
        lx += tolW + gap;
        if (m_wandFeatherSlider.GetSafeHwnd()) m_wandFeatherSlider.MoveWindow(lx, swCtrlY, featherW, swCtrlH);
        lx += featherW + gap;
        if (m_wandContigSwitch.GetSafeHwnd()) m_wandContigSwitch.MoveWindow(lx, swCtrlY, contigW, swCtrlH);
        lx += contigW + gap;
        if (m_wandAllLayersSwitch.GetSafeHwnd()) m_wandAllLayersSwitch.MoveWindow(lx, swCtrlY, allW, swCtrlH);
        lx += allW + gap;
        if (m_wandMetricTabs.GetSafeHwnd()) m_wandMetricTabs.MoveWindow(lx, swCtrlY, metricW, swCtrlH);
        lx += metricW + gap;
        if (m_wandModeTabs.GetSafeHwnd()) m_wandModeTabs.MoveWindow(lx, swCtrlY, modeW, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::GrabCutMarker)
    {
        float fx = static_cast<float>(lx);
        auto addGcBtn = [&](RibbonCommand cmd, const wchar_t* lbl, float wDip, bool enabled) {
            const float bw = wDip * scale;
            m_buttons.push_back(ClickButton{
                HitKind::CommandBtn, static_cast<int>(cmd),
                D2D1::RectF(fx, static_cast<float>(r2BtnTop), fx + bw, static_cast<float>(r2BtnTop + r2BtnH)),
                0, lbl, enabled, false
            });
            fx += bw + 3.0f * scale;
        };

        addGcBtn(RibbonCommand::GrabCutAuto, L"Auto", 42.0f, !m_grabCutBusy);

        const int tabsW = LayoutMetrics::ScaleDip(124, m_dpi);
        const int szW = LayoutMetrics::ScaleDip(132, m_dpi);
        const int gap = LayoutMetrics::ScaleDip(4, m_dpi);
        int cxCtrl = static_cast<int>(std::lround(fx)) + LayoutMetrics::ScaleDip(2, m_dpi);
        if (m_grabCutBrushTabs.GetSafeHwnd()) m_grabCutBrushTabs.MoveWindow(cxCtrl, swCtrlY, tabsW, swCtrlH);
        cxCtrl += tabsW + gap;
        if (m_grabCutSizeSlider.GetSafeHwnd()) m_grabCutSizeSlider.MoveWindow(cxCtrl, swCtrlY, szW, swCtrlH);
        cxCtrl += szW + gap;
        fx = static_cast<float>(cxCtrl);

        addGcBtn(RibbonCommand::GrabCutRefine, L"Refine", 48.0f, !m_grabCutBusy && (m_grabCutHasSession || m_grabCutHasStrokes));
        addGcBtn(RibbonCommand::GrabCutApply, L"Apply", 44.0f, !m_grabCutBusy && m_grabCutHasResult);
        addGcBtn(RibbonCommand::GrabCutExtract, L"Extract", 50.0f, !m_grabCutBusy && m_grabCutHasResult);
        addGcBtn(RibbonCommand::GrabCutToMask, L"To Mask", 56.0f, !m_grabCutBusy && m_grabCutHasResult);
        addGcBtn(
            RibbonCommand::GrabCutCancelOrClear,
            m_grabCutBusy ? L"Cancel" : L"Clear",
            48.0f,
            m_grabCutBusy || m_grabCutHasResult || m_grabCutHasSession || m_grabCutHasStrokes);
    }

    UpdateContextControlVisibility();
}

void RibbonBar::UpdateContextControlVisibility()
{
    auto show = [](CWnd& w, bool vis) {
        if (w.GetSafeHwnd())
        {
            w.ShowWindow(vis ? SW_SHOW : SW_HIDE);
        }
    };

    const bool isBrush = (m_activeTool == tools::ToolId::Brush);
    const bool isPencil = (m_activeTool == tools::ToolId::Pencil);
    const bool isEraser = (m_activeTool == tools::ToolId::Eraser);
    const bool isFill = (m_activeTool == tools::ToolId::Fill);
    const bool isShape = (m_activeTool == tools::ToolId::Shape);
    const bool isText = (m_activeTool == tools::ToolId::Text);
    const bool isPicker = (m_activeTool == tools::ToolId::Picker);
    const bool isSelect = (m_activeTool == tools::ToolId::SelectRect || m_activeTool == tools::ToolId::SelectLasso);
    const bool isWand = (m_activeTool == tools::ToolId::MagicWand);
    const bool isGrabCut = (m_activeTool == tools::ToolId::GrabCutMarker);

    show(m_brushStyleTabs, isBrush);
    show(m_sizeSlider, isBrush || isPencil || isEraser);
    show(m_opacitySlider, isBrush || isEraser);
    show(m_angleDial, isBrush && m_brushStyle == tools::BrushStyle::Calligraphy);
    show(m_pencilAASwitch, isPencil);
    show(m_fillTolSlider, isFill);
    show(m_shapeStrokeSwitch, isShape);
    show(m_shapeFillSwitch, isShape);
    show(m_shapeWidthSlider, isShape);
    show(m_shapeAASwitch, isShape);
    show(m_textFontCombo, isText);
    show(m_textSizeSlider, isText);
    show(m_pickerAllSwitch, isPicker);
    show(m_selectInterpTabs, isSelect);
    show(m_wandTolSlider, isWand);
    show(m_wandFeatherSlider, isWand);
    show(m_wandContigSwitch, isWand);
    show(m_wandAllLayersSwitch, isWand);
    show(m_wandMetricTabs, isWand);
    show(m_wandModeTabs, isWand);
    show(m_grabCutBrushTabs, isGrabCut);
    show(m_grabCutSizeSlider, isGrabCut);
    show(m_rulerSwitch, true);
    show(m_gridSwitch, true);
}

int RibbonBar::HitTestButton(CPoint pt) const noexcept
{
    const float x = static_cast<float>(pt.x);
    const float y = static_cast<float>(pt.y);
    for (int i = static_cast<int>(m_buttons.size()) - 1; i >= 0; --i)
    {
        const D2D1_RECT_F& r = m_buttons[static_cast<size_t>(i)].rect;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
        {
            return i;
        }
    }
    return -1;
}

void RibbonBar::InvokeButton(const ClickButton& btn, bool rightClick)
{
    switch (btn.kind)
    {
    case HitKind::CommandBtn:
        if (onCommand)
        {
            onCommand(static_cast<RibbonCommand>(btn.tag));
        }
        break;
    case HitKind::ToolBtn:
        SetActiveTool(static_cast<tools::ToolId>(btn.tag));
        if (onToolSelected)
        {
            onToolSelected(m_activeTool);
        }
        break;
    case HitKind::ShapeBtn:
        m_shapeKind = static_cast<tools::ShapeKind>(btn.tag);
        SetActiveTool(tools::ToolId::Shape);
        if (onToolSelected)
        {
            onToolSelected(tools::ToolId::Shape);
        }
        if (onShapeKindSelected)
        {
            onShapeKindSelected(m_shapeKind);
        }
        break;
    case HitKind::PrimarySwatch:
        m_editingPrimary = true;
        Invalidate(FALSE);
        break;
    case HitKind::SecondarySwatch:
        m_editingPrimary = false;
        Invalidate(FALSE);
        break;
    case HitKind::SwapColorsBtn:
        std::swap(m_primaryColor, m_secondaryColor);
        Invalidate(FALSE);
        if (onColorsChanged)
        {
            onColorsChanged(m_primaryColor, m_secondaryColor);
        }
        break;
    case HitKind::PaletteSwatch:
        if (btn.tag >= 0 && btn.tag < static_cast<int>(m_paletteColors.size()))
        {
            const core::ColorBGRA chosen = m_paletteColors[static_cast<size_t>(btn.tag)];
            const bool setPrimary = rightClick ? false : m_editingPrimary;
            if (setPrimary) m_primaryColor = chosen;
            else m_secondaryColor = chosen;
            Invalidate(FALSE);
            if (onColorsChanged)
            {
                onColorsChanged(m_primaryColor, m_secondaryColor);
            }
        }
        break;
    case HitKind::RecentSwatch:
        if (btn.tag >= 0 && btn.tag < static_cast<int>(m_recentColors.size()))
        {
            const core::ColorBGRA chosen = m_recentColors[static_cast<size_t>(btn.tag)];
            const bool setPrimary = rightClick ? false : m_editingPrimary;
            if (setPrimary) m_primaryColor = chosen;
            else m_secondaryColor = chosen;
            Invalidate(FALSE);
            if (onColorsChanged)
            {
                onColorsChanged(m_primaryColor, m_secondaryColor);
            }
        }
        break;
    case HitKind::HueOrbitBtn:
        OpenHueOrbitPopup(btn.rect);
        break;
    case HitKind::TextBoldBtn:
        m_textBold = !m_textBold;
        if (onTextOptionsChanged) onTextOptionsChanged(m_textFontFamily, m_textFontSizePt, m_textBold, m_textItalic, m_textUnderline);
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        break;
    case HitKind::TextItalicBtn:
        m_textItalic = !m_textItalic;
        if (onTextOptionsChanged) onTextOptionsChanged(m_textFontFamily, m_textFontSizePt, m_textBold, m_textItalic, m_textUnderline);
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        break;
    case HitKind::TextUnderlineBtn:
        m_textUnderline = !m_textUnderline;
        if (onTextOptionsChanged) onTextOptionsChanged(m_textFontFamily, m_textFontSizePt, m_textBold, m_textItalic, m_textUnderline);
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        break;
    case HitKind::GrabCutFgBtn:
    case HitKind::GrabCutBgBtn: {
        const bool isFg = (btn.kind == HitKind::GrabCutFgBtn);
        m_grabCutIsFg = isFg;
        m_suppressControlCallbacks = true;
        if (m_grabCutBrushTabs.GetSafeHwnd())
        {
            m_grabCutBrushTabs.SetSelectedIndex(isFg ? 0u : 1u, false, false);
        }
        m_suppressControlCallbacks = false;
        const bool toolChanged = (m_activeTool != tools::ToolId::GrabCutMarker);
        SetActiveTool(tools::ToolId::GrabCutMarker);
        if (onGrabCutBrushModeChanged)
        {
            onGrabCutBrushModeChanged(isFg);
        }
        if (toolChanged && onToolSelected)
        {
            onToolSelected(tools::ToolId::GrabCutMarker);
        }
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        break;
    }
    case HitKind::None:
    default:
        break;
    }
}

void RibbonBar::OpenHueOrbitPopup(const D2D1_RECT_F& anchorRect)
{
    CPoint anchor(static_cast<int>(std::lround(anchorRect.left)), static_cast<int>(std::lround(anchorRect.bottom)) + 2);
    ClientToScreen(&anchor);
    const core::ColorBGRA initial = m_editingPrimary ? m_primaryColor : m_secondaryColor;

    m_hueOrbitPopup.ShowPopup(
        this,
        anchor,
        m_dpi,
        m_theme.Mode(),
        initial,
        [this](core::ColorBGRA c, bool isFinalRelease) {
            if (m_editingPrimary) m_primaryColor = c;
            else m_secondaryColor = c;
            if (isFinalRelease)
            {
                PushRecentColor(c);
            }
            if (GetSafeHwnd())
            {
                Invalidate(FALSE);
            }
            if (onColorsChanged)
            {
                onColorsChanged(m_primaryColor, m_secondaryColor);
            }
        });
}

void RibbonBar::EnsureIconsLoaded()
{
    if (!m_renderTarget)
    {
        return;
    }
    const uint32_t targetRgb = m_theme.Palette().textPrimary;
    if (m_cachedIconColor != targetRgb)
    {
        m_iconCache.clear();
        m_cachedIconColor = targetRgb;
    }
    static constexpr UINT kIcons[] = {
        IDB_ICON_NEW, IDB_ICON_OPEN, IDB_ICON_SAVE, IDB_ICON_UNDO, IDB_ICON_REDO, IDB_ICON_THEME_TOGGLE,
        IDB_ICON_PENCIL, IDB_ICON_BRUSH, IDB_ICON_ERASER, IDB_ICON_FILL, IDB_ICON_PICKER, IDB_ICON_ZOOM, IDB_ICON_TEXT,
        IDB_ICON_SELECT_RECT, IDB_ICON_SELECT_LASSO, IDB_ICON_MAGIC_WAND, IDB_ICON_REMOVE_BG, IDB_ICON_FG_MARKER, IDB_ICON_BG_MARKER,
        IDB_ICON_SHAPE_LINE, IDB_ICON_SHAPE_CURVE, IDB_ICON_SHAPE_RECT, IDB_ICON_SHAPE_ELLIPSE, IDB_ICON_SHAPE_POLYGON
    };
    for (UINT id : kIcons)
    {
        if (m_iconCache.find(id) == m_iconCache.end())
        {
            uint32_t tintRgb = targetRgb;
            if (id == IDB_ICON_FG_MARKER)
            {
                tintRgb = m_theme.Palette().fgMarkerGreen;
            }
            else if (id == IDB_ICON_BG_MARKER)
            {
                tintRgb = m_theme.Palette().bgMarkerRed;
            }
            auto bmp = LoadTintedIconBitmap(m_renderTarget.Get(), id, tintRgb);
            if (bmp)
            {
                m_iconCache.emplace(id, std::move(bmp));
            }
        }
    }
}

bool RibbonBar::EnsureDeviceIndependentResources()
{
    if (!m_d2dFactory)
    {
        const HRESULT hr = ::D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory),
            nullptr,
            reinterpret_cast<void**>(m_d2dFactory.GetAddressOf()));
        if (FAILED(hr))
        {
            return false;
        }
    }
    if (!m_dwriteFactory)
    {
        const HRESULT hr = ::DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf()));
        if (FAILED(hr))
        {
            return false;
        }
    }
    if (!m_labelFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(11.0f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_MEDIUM,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_labelFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_labelFormat)
        {
            m_labelFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_labelFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_labelFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!m_smallFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(9.5f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_smallFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_smallFormat)
        {
            m_smallFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_smallFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_smallFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool RibbonBar::EnsureDeviceResources()
{
    if (!GetSafeHwnd() || !EnsureDeviceIndependentResources())
    {
        return false;
    }
    if (!m_renderTarget)
    {
        CRect rc;
        GetClientRect(&rc);
        const UINT32 w = static_cast<UINT32>((std::max)(1, rc.Width()));
        const UINT32 h = static_cast<UINT32>((std::max)(1, rc.Height()));
        D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
        rtProps.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        rtProps.dpiX = 96.0f;
        rtProps.dpiY = 96.0f;
        const HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(
            rtProps,
            D2D1::HwndRenderTargetProperties(m_hWnd, D2D1::SizeU(w, h)),
            m_renderTarget.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
        m_renderTarget->SetDpi(96.0f, 96.0f);
        m_brush.Reset();
        m_iconCache.clear();
    }
    if (!m_brush)
    {
        const HRESULT hr = m_renderTarget->CreateSolidColorBrush(
            D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f),
            m_brush.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
    }
    return true;
}

void RibbonBar::DiscardDeviceResources()
{
    m_iconCache.clear();
    m_brush.Reset();
    m_renderTarget.Reset();
}

void RibbonBar::DrawShapeGlyph(tools::ShapeKind kind, const D2D1_RECT_F& r, uint32_t rgb, float alpha)
{
    const float pad = 3.0f * (static_cast<float>(m_dpi) / 96.0f);
    const D2D1_RECT_F ir = D2D1::RectF(r.left + pad, r.top + pad, r.right - pad, r.bottom - pad);
    const float cx = (ir.left + ir.right) * 0.5f;
    const float cy = (ir.top + ir.bottom) * 0.5f;
    const float w = (std::max)(2.0f, ir.right - ir.left);
    const float h = (std::max)(2.0f, ir.bottom - ir.top);
    const float st = (std::max)(1.2f, 1.3f * (static_cast<float>(m_dpi) / 96.0f));

    auto drawBmp = [&](UINT id) -> bool {
        auto it = m_iconCache.find(id);
        if (it != m_iconCache.end() && it->second)
        {
            m_renderTarget->DrawBitmap(it->second.Get(), ir, alpha);
            return true;
        }
        return false;
    };

    m_brush->SetColor(Theme::ToD2DColorF(rgb, alpha));
    switch (kind)
    {
    case tools::ShapeKind::Line:
        if (!drawBmp(IDB_ICON_SHAPE_LINE))
            m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.bottom), D2D1::Point2F(ir.right, ir.top), m_brush.Get(), st);
        break;
    case tools::ShapeKind::BezierCurve:
        if (!drawBmp(IDB_ICON_SHAPE_CURVE))
        {
            m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.bottom), D2D1::Point2F(cx, ir.top), m_brush.Get(), st);
            m_renderTarget->DrawLine(D2D1::Point2F(cx, ir.top), D2D1::Point2F(ir.right, ir.bottom), m_brush.Get(), st);
        }
        break;
    case tools::ShapeKind::Rectangle:
        if (!drawBmp(IDB_ICON_SHAPE_RECT))
            m_renderTarget->DrawRectangle(ir, m_brush.Get(), st);
        break;
    case tools::ShapeKind::RoundedRect:
        m_renderTarget->DrawRoundedRectangle(D2D1::RoundedRect(ir, w * 0.25f, h * 0.25f), m_brush.Get(), st);
        break;
    case tools::ShapeKind::Ellipse:
        if (!drawBmp(IDB_ICON_SHAPE_ELLIPSE))
            m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), w * 0.5f, h * 0.45f), m_brush.Get(), st);
        break;
    case tools::ShapeKind::Polygon:
        if (!drawBmp(IDB_ICON_SHAPE_POLYGON))
        {
            m_renderTarget->DrawLine(D2D1::Point2F(cx, ir.top), D2D1::Point2F(ir.right, cy), m_brush.Get(), st);
            m_renderTarget->DrawLine(D2D1::Point2F(ir.right, cy), D2D1::Point2F(ir.left, ir.bottom), m_brush.Get(), st);
            m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.bottom), D2D1::Point2F(cx, ir.top), m_brush.Get(), st);
        }
        break;
    case tools::ShapeKind::RightTriangle:
        m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.top), D2D1::Point2F(ir.left, ir.bottom), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.bottom), D2D1::Point2F(ir.right, ir.bottom), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.right, ir.bottom), D2D1::Point2F(ir.left, ir.top), m_brush.Get(), st);
        break;
    case tools::ShapeKind::IsoTriangle:
        m_renderTarget->DrawLine(D2D1::Point2F(cx, ir.top), D2D1::Point2F(ir.right, ir.bottom), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.right, ir.bottom), D2D1::Point2F(ir.left, ir.bottom), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.left, ir.bottom), D2D1::Point2F(cx, ir.top), m_brush.Get(), st);
        break;
    case tools::ShapeKind::Arrow:
        m_renderTarget->DrawLine(D2D1::Point2F(ir.left, cy), D2D1::Point2F(ir.right, cy), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.right, cy), D2D1::Point2F(ir.right - w * 0.35f, cy - h * 0.32f), m_brush.Get(), st);
        m_renderTarget->DrawLine(D2D1::Point2F(ir.right, cy), D2D1::Point2F(ir.right - w * 0.35f, cy + h * 0.32f), m_brush.Get(), st);
        break;
    case tools::ShapeKind::Star: {
        constexpr float kPi = 3.14159265358979323846f;
        const float rOut = (std::min)(w, h) * 0.5f;
        const float rIn = rOut * 0.42f;
        D2D1_POINT_2F pts[10]{};
        for (int i = 0; i < 10; ++i)
        {
            const float rad = (static_cast<float>(i) * 36.0f - 90.0f) * (kPi / 180.0f);
            const float rr = (i % 2 == 0) ? rOut : rIn;
            pts[i] = D2D1::Point2F(cx + std::cos(rad) * rr, cy + std::sin(rad) * rr);
        }
        for (int i = 0; i < 10; ++i)
        {
            m_renderTarget->DrawLine(pts[i], pts[(i + 1) % 10], m_brush.Get(), st);
        }
        break;
    }
    }
}

void RibbonBar::DrawSpecialCommandGlyph(RibbonCommand cmd, const D2D1_RECT_F& r, uint32_t rgb, float alpha)
{
    (void)cmd;
    (void)r;
    (void)rgb;
    (void)alpha;
}

void RibbonBar::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }
    EnsureIconsLoaded();

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    // Row separator & bottom hairline border
    const float rowSepY = std::floor(46.0f * scale) + 0.5f;
    const float botY = std::floor(h) - 0.5f;
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawLine(D2D1::Point2F(0.0f, rowSepY), D2D1::Point2F(w, rowSepY), m_brush.Get(), 1.0f);
    m_renderTarget->DrawLine(D2D1::Point2F(0.0f, botY), D2D1::Point2F(w, botY), m_brush.Get(), 1.0f);

    for (float dx : m_row1DividersX)
    {
        const float px = std::floor(dx) + 0.5f;
        m_renderTarget->DrawLine(D2D1::Point2F(px, 6.0f * scale), D2D1::Point2F(px, 40.0f * scale), m_brush.Get(), 1.0f);
    }

    // Draw all buttons & swatches
    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        const ClickButton& btn = m_buttons[i];
        const bool isHover = (static_cast<int>(i) == m_hoverBtn);
        const bool isPress = (static_cast<int>(i) == m_pressedBtn);

        if (btn.kind == HitKind::PrimarySwatch || btn.kind == HitKind::SecondarySwatch)
        {
            const bool isPrimary = (btn.kind == HitKind::PrimarySwatch);
            const bool isEditing = (isPrimary == m_editingPrimary);
            const core::ColorBGRA c = isPrimary ? m_primaryColor : m_secondaryColor;
            m_brush->SetColor(D2D1::ColorF(
                static_cast<float>(c.r) / 255.0f,
                static_cast<float>(c.g) / 255.0f,
                static_cast<float>(c.b) / 255.0f,
                1.0f));
            m_renderTarget->FillRectangle(btn.rect, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(isEditing ? pal.accentCobalt : pal.hairlineBorder));
            m_renderTarget->DrawRectangle(btn.rect, m_brush.Get(), isEditing ? (2.0f * scale) : 1.0f);
            continue;
        }

        if (btn.kind == HitKind::PaletteSwatch || btn.kind == HitKind::RecentSwatch)
        {
            const core::ColorBGRA c = (btn.kind == HitKind::PaletteSwatch)
                ? m_paletteColors[static_cast<size_t>(btn.tag)]
                : m_recentColors[static_cast<size_t>(btn.tag)];
            m_brush->SetColor(D2D1::ColorF(
                static_cast<float>(c.r) / 255.0f,
                static_cast<float>(c.g) / 255.0f,
                static_cast<float>(c.b) / 255.0f,
                1.0f));
            m_renderTarget->FillRectangle(btn.rect, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(isHover ? pal.accentCobalt : pal.hairlineBorder));
            m_renderTarget->DrawRectangle(btn.rect, m_brush.Get(), isHover ? (1.5f * scale) : 1.0f);
            continue;
        }

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(btn.rect, 4.0f * scale, 4.0f * scale);
        if (btn.active)
        {
            uint32_t activeColor = pal.accentCobalt;
            if (btn.kind == HitKind::GrabCutFgBtn) activeColor = pal.fgMarkerGreen;
            else if (btn.kind == HitKind::GrabCutBgBtn) activeColor = pal.bgMarkerRed;
            m_brush->SetColor(Theme::ToD2DColorF(activeColor, 0.16f));
            m_renderTarget->FillRoundedRectangle(rr, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(activeColor));
            m_renderTarget->DrawRoundedRectangle(rr, m_brush.Get(), 1.2f);
        }
        else if (btn.enabled && (isHover || isPress))
        {
            m_brush->SetColor(Theme::ToD2DColorF(isPress ? pal.hairlineBorder : pal.elevatedSurface));
            m_renderTarget->FillRoundedRectangle(rr, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
            m_renderTarget->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f);
        }
        else if (btn.kind == HitKind::HueOrbitBtn || !btn.label.empty())
        {
            m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface, btn.enabled ? 0.8f : 0.4f));
            m_renderTarget->FillRoundedRectangle(rr, m_brush.Get());
            m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder, btn.enabled ? 0.9f : 0.4f));
            m_renderTarget->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f);
        }

        const float alpha = btn.enabled ? 1.0f : 0.32f;

        if (btn.kind == HitKind::ShapeBtn)
        {
            DrawShapeGlyph(static_cast<tools::ShapeKind>(btn.tag), btn.rect, btn.active ? pal.accentCobalt : pal.textPrimary, alpha);
            continue;
        }

        if (btn.iconResId != 0)
        {
            auto it = m_iconCache.find(btn.iconResId);
            if (it != m_iconCache.end() && it->second)
            {
                const float pad = 5.0f * scale;
                const float iconSize = (std::min)(btn.rect.bottom - btn.rect.top - pad * 2.0f, 18.0f * scale);
                const float ix = btn.label.empty()
                    ? ((btn.rect.left + btn.rect.right - iconSize) * 0.5f)
                    : (btn.rect.left + 3.0f * scale);
                const float iy = (btn.rect.top + btn.rect.bottom - iconSize) * 0.5f;
                m_renderTarget->DrawBitmap(
                    it->second.Get(),
                    D2D1::RectF(ix, iy, ix + iconSize, iy + iconSize),
                    alpha);
            }
        }

        if (!btn.label.empty())
        {
            IDWriteTextFormat* fmt = (btn.iconResId != 0) ? m_smallFormat.Get() : m_labelFormat.Get();
            if (fmt)
            {
                D2D1_RECT_F tr = btn.rect;
                if (btn.iconResId != 0)
                {
                    tr.left += 18.0f * scale;
                }
                m_brush->SetColor(Theme::ToD2DColorF(btn.active ? pal.accentCobalt : pal.textPrimary, alpha));
                m_renderTarget->DrawText(
                    btn.label.c_str(),
                    static_cast<UINT32>(btn.label.size()),
                    fmt,
                    tr,
                    m_brush.Get());
            }
        }
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui
