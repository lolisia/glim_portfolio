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
    m_toolTips.Destroy();
    m_toolTips.Create(this);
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
        RebuildToolTips();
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
    const bool kindChanged = (m_shapeKind != kind);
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
        if (kindChanged)
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
        }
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
    m_toolTips.Create(this);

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
        if (GetSafeHwnd())
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, ActiveBrushToolSize(), m_brushOpacity, m_calligraphyAngle, m_pencilAA);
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
        if (onBrushOptionsChanged)
        {
            onBrushOptionsChanged(m_brushStyle, ActiveBrushToolSize(), m_brushOpacity, m_calligraphyAngle, m_pencilAA);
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
            onBrushOptionsChanged(m_brushStyle, ActiveBrushToolSize(), m_brushOpacity, m_calligraphyAngle, m_pencilAA);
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
            onBrushOptionsChanged(m_brushStyle, ActiveBrushToolSize(), m_brushOpacity, m_calligraphyAngle, m_pencilAA);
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
    m_toolTips.Destroy();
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

int32_t RibbonBar::ActiveBrushToolSize() const noexcept
{
    if (m_activeTool == tools::ToolId::Pencil)
    {
        return m_pencilSize;
    }
    if (m_activeTool == tools::ToolId::Eraser)
    {
        return m_eraserSize;
    }
    return m_brushSize;
}

void RibbonBar::RebuildLayout(int clientW, int clientH)
{
    (void)clientH;
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float fW = static_cast<float>((std::max)(1, clientW));

    m_buttons.clear();
    m_row1DividersX.clear();

    const bool tier1Compact = fW < (1110.0f * scale);
    const bool tier2Compact = fW < (950.0f * scale);
    const bool showRecent = !tier1Compact;
    const bool showPalette = !tier2Compact;

    const float r1Y = 6.0f * scale;
    const float r1H = 30.0f * scale;
    const float shTop = 4.0f * scale;
    const float shH = 16.0f * scale;

    // Right strip widths in DIPs
    const float rightMargin = (tier2Compact ? 6.0f : 8.0f) * scale;
    const float themeW = (tier2Compact ? 26.0f : (tier1Compact ? 28.0f : 30.0f)) * scale;
    const float orbitW = (tier2Compact ? 38.0f : (tier1Compact ? 44.0f : 48.0f)) * scale;
    const float orbitGap = (tier2Compact ? 3.0f : 4.0f) * scale;
    const float swSize = (tier1Compact ? 14.0f : 15.0f) * scale;
    const float swGap = 2.0f * scale;
    const float palW = showPalette ? (10.0f * (swSize + swGap)) : 0.0f;
    const float palGap = showPalette ? (tier1Compact ? 5.0f : 6.0f) * scale : 0.0f;
    const float recW = showRecent ? (4.0f * (swSize + swGap)) : 0.0f;
    const float recGap = showRecent ? (6.0f * scale) : 0.0f;
    const float priSecW = (tier2Compact ? 44.0f : (tier1Compact ? 46.0f : 48.0f)) * scale;
    const float priSecGap = (tier2Compact ? 3.0f : 4.0f) * scale;
    const float totalRightW = priSecW + (showPalette ? (priSecGap + palW + palGap) : priSecGap) +
        (showRecent ? (recW + recGap) : 0.0f) + orbitW + orbitGap + themeW;

    // Left group base dimensions in DIPs
    const float leftStart = (tier2Compact ? 6.0f : 8.0f) * scale;
    const float cmdWStd = tier2Compact ? 22.0f : (tier1Compact ? 24.0f : 28.0f);
    const float cmdWSaveAs = tier2Compact ? 30.0f : (tier1Compact ? 32.0f : 36.0f);
    const float cmdGapBase = (tier2Compact ? 1.5f : (tier1Compact ? 2.0f : 3.0f)) * scale;
    const float divPadBase = (tier2Compact ? 5.0f : (tier1Compact ? 6.0f : 8.0f)) * scale;
    const float toolWBase = (tier2Compact ? 20.0f : (tier1Compact ? 23.0f : 26.0f)) * scale;
    const float toolGapBase = (tier2Compact ? 1.5f : 2.0f) * scale;
    const float shWBase = (tier2Compact ? 16.0f : (tier1Compact ? 18.0f : 20.0f)) * scale;
    const float shGapBase = (tier2Compact ? 1.5f : 2.0f) * scale;

    const float baseCmdGroupW = (5.0f * cmdWStd + cmdWSaveAs) * scale + 5.0f * cmdGapBase;
    const float baseToolGroupW = 13.0f * toolWBase + 12.0f * toolGapBase;
    const float baseShapeGroupW = 5.0f * shWBase + 4.0f * shGapBase;
    const float baseDivTotal = divPadBase * 3.0f;
    const float baseLeftW = baseCmdGroupW + baseToolGroupW + baseShapeGroupW + baseDivTotal;

    const float minSep = 4.0f * scale;
    const float maxLeftEnd = fW - rightMargin - totalRightW - minSep;
    const float availLeftW = (std::max)(40.0f, maxLeftEnd - leftStart);
    const float leftK = (baseLeftW > availLeftW) ? (availLeftW / baseLeftW) : 1.0f;

    float x = leftStart;
    const float cmdGap = cmdGapBase * leftK;
    const float divPad = divPadBase * leftK;
    const float toolW = toolWBase * leftK;
    const float toolGap = toolGapBase * leftK;
    const float shW = shWBase * leftK;
    const float shGap = shGapBase * leftK;

    auto pushCmd = [&](RibbonCommand cmd, UINT iconId, const std::wstring& lbl, float wDip, bool enabled, bool addGap) {
        const float w = wDip * scale * leftK;
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn,
            static_cast<int>(cmd),
            D2D1::RectF(x, r1Y, x + w, r1Y + r1H),
            iconId,
            lbl,
            enabled,
            false
        });
        x += w + (addGap ? cmdGap : 0.0f);
    };

    // File & Edit Group
    pushCmd(RibbonCommand::FileNew, IDB_ICON_NEW, L"", cmdWStd, true, true);
    pushCmd(RibbonCommand::FileOpen, IDB_ICON_OPEN, L"", cmdWStd, true, true);
    pushCmd(RibbonCommand::FileSave, IDB_ICON_SAVE, L"", cmdWStd, true, true);
    pushCmd(RibbonCommand::FileSaveAs, IDB_ICON_SAVE, L"As", cmdWSaveAs, true, true);
    pushCmd(RibbonCommand::EditUndo, IDB_ICON_UNDO, L"", cmdWStd, m_canUndo, true);
    pushCmd(RibbonCommand::EditRedo, IDB_ICON_REDO, L"", cmdWStd, m_canRedo, false);

    m_row1DividersX.push_back(x + divPad * 0.5f);
    x += divPad;

    // Tools Group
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
        x += toolW + toolGap;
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
    x += toolW + toolGap;
    m_buttons.push_back(ClickButton{
        HitKind::GrabCutBgBtn,
        0,
        D2D1::RectF(x, r1Y, x + toolW, r1Y + r1H),
        IDB_ICON_BG_MARKER,
        L"",
        !m_grabCutBusy,
        (m_activeTool == tools::ToolId::GrabCutMarker) && !m_grabCutIsFg
    });
    x += toolW;

    m_row1DividersX.push_back(x + divPad * 0.5f);
    x += divPad;

    // 10 ShapeKind compact 5x2 selector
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
    x += 5.0f * shW + 4.0f * shGap;
    m_row1DividersX.push_back(x + divPad * 0.5f);
    x += divPad;

    // Colors & Theme (strictly right-aligned with zero overlap)
    float cx = (std::max)(x, fW - rightMargin - totalRightW);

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
        D2D1::RectF(cx + 30.0f * scale, r1Y + 6.0f * scale, cx + priSecW - 2.0f * scale, r1Y + 24.0f * scale),
        0, L"\x21C4", true, false
    });
    cx += priSecW + priSecGap;

    // 20-color palette (10x2)
    if (showPalette)
    {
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
        cx += palW + palGap;
    }

    // Recent colors (4x2)
    if (showRecent)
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
        cx += recW + recGap;
    }

    // HueOrbit popup trigger
    m_buttons.push_back(ClickButton{
        HitKind::HueOrbitBtn, 0, D2D1::RectF(cx, r1Y, cx + orbitW, r1Y + r1H), 0, L"Hue", true, false
    });
    cx += orbitW + orbitGap;

    // Theme toggle
    m_buttons.push_back(ClickButton{
        HitKind::CommandBtn,
        static_cast<int>(RibbonCommand::ToggleTheme),
        D2D1::RectF(cx, r1Y, cx + themeW, r1Y + r1H),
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
    const int swCtrlY = r2Top + LayoutMetrics::ScaleDip(4, m_dpi);
    const int swCtrlH = LayoutMetrics::ScaleDip(28, m_dpi);

    const bool r2Compact = fW < (1120.0f * scale);
    const bool r2UltraCompact = fW < (860.0f * scale);

    const float r2RightGap = (r2Compact ? 2.0f : 3.0f) * scale;
    const float wCrop  = (r2UltraCompact ? 30.0f : (r2Compact ? 34.0f : 40.0f)) * scale;
    const float w90L   = (r2UltraCompact ? 24.0f : (r2Compact ? 28.0f : 32.0f)) * scale;
    const float w90R   = (r2UltraCompact ? 24.0f : (r2Compact ? 28.0f : 32.0f)) * scale;
    const float w180   = (r2UltraCompact ? 24.0f : (r2Compact ? 26.0f : 32.0f)) * scale;
    const float wFlipH = (r2UltraCompact ? 30.0f : (r2Compact ? 34.0f : 38.0f)) * scale;
    const float wFlipV = (r2UltraCompact ? 30.0f : (r2Compact ? 34.0f : 38.0f)) * scale;
    const float wResize= (r2UltraCompact ? 38.0f : (r2Compact ? 42.0f : 48.0f)) * scale;
    const int swGapPx  = LayoutMetrics::ScaleDip(r2UltraCompact ? 2 : 4, m_dpi);
    const int rulerW   = LayoutMetrics::ScaleDip(r2UltraCompact ? 56 : (r2Compact ? 64 : 74), m_dpi);
    const int gridW    = LayoutMetrics::ScaleDip(r2UltraCompact ? 52 : (r2Compact ? 60 : 70), m_dpi);

    const float rightViewW = wCrop + w90L + w90R + w180 + wFlipH + wFlipV + wResize +
        7.0f * r2RightGap + static_cast<float>(swGapPx + rulerW + swGapPx + gridW);
    const float rightStartX = (std::max)(leftStart, fW - rightMargin - rightViewW);
    float rx = rightStartX;

    auto pushImgBtn = [&](RibbonCommand cmd, const std::wstring& lbl, float bw, bool enabled) {
        m_buttons.push_back(ClickButton{
            HitKind::CommandBtn,
            static_cast<int>(cmd),
            D2D1::RectF(rx, static_cast<float>(r2BtnTop), rx + bw, static_cast<float>(r2BtnTop + r2BtnH)),
            0,
            lbl,
            enabled,
            false
        });
        rx += bw + r2RightGap;
    };

    pushImgBtn(RibbonCommand::CropToSelection, L"Crop", wCrop, m_hasSelection);
    pushImgBtn(RibbonCommand::Rotate90CCW, L"90L", w90L, true);
    pushImgBtn(RibbonCommand::Rotate90CW, L"90R", w90R, true);
    pushImgBtn(RibbonCommand::Rotate180, L"180", w180, true);
    pushImgBtn(RibbonCommand::FlipHorizontal, L"FlipH", wFlipH, true);
    pushImgBtn(RibbonCommand::FlipVertical, L"FlipV", wFlipV, true);
    pushImgBtn(RibbonCommand::ResizeDialog, L"Resize", wResize, true);

    const int rxInt = static_cast<int>(std::lround(rx));
    if (m_rulerSwitch.GetSafeHwnd())
    {
        m_rulerSwitch.MoveWindow(rxInt + swGapPx, swCtrlY, rulerW, swCtrlH);
    }
    if (m_gridSwitch.GetSafeHwnd())
    {
        m_gridSwitch.MoveWindow(rxInt + swGapPx * 2 + rulerW, swCtrlY, gridW, swCtrlH);
    }

    // Left side: Contextual Tool Options with proportional scaling into [lx, rightStartX - 4*scale]
    const int lxStart = LayoutMetrics::ScaleDip(8, m_dpi);
    const int maxLeftRight = (std::max)(lxStart + 20, static_cast<int>(std::floor(rightStartX - 4.0f * scale)));
    const int availLeft = maxLeftRight - lxStart;

    struct LeftItem {
        enum Kind { Control, Button } kind = Control;
        CWnd* wnd = nullptr;
        int y = 0;
        int h = 0;
        int moveH = 0;
        HitKind btnKind = HitKind::CommandBtn;
        int tag = 0;
        std::wstring label;
        bool enabled = true;
        bool active = false;
        int desiredDip = 0;
    };

    std::vector<LeftItem> leftItems;
    int desiredGapDip = 4;

    auto addCtrl = [&](CWnd& wnd, int desiredDip, int y, int h, int moveH = -1) {
        LeftItem item{};
        item.kind = LeftItem::Control;
        item.wnd = &wnd;
        item.y = y;
        item.h = h;
        item.moveH = (moveH > 0) ? moveH : h;
        item.desiredDip = desiredDip;
        leftItems.push_back(std::move(item));
    };
    auto addBtn = [&](HitKind hk, int tag, const std::wstring& lbl, int desiredDip, bool enabled, bool active = false) {
        LeftItem item{};
        item.kind = LeftItem::Button;
        item.btnKind = hk;
        item.tag = tag;
        item.label = lbl;
        item.enabled = enabled;
        item.active = active;
        item.desiredDip = desiredDip;
        leftItems.push_back(std::move(item));
    };

    if (m_activeTool == tools::ToolId::Brush)
    {
        desiredGapDip = 6;
        addCtrl(m_brushStyleTabs, 244, swCtrlY, swCtrlH);
        addCtrl(m_sizeSlider, 142, swCtrlY, swCtrlH);
        addCtrl(m_opacitySlider, 142, swCtrlY, swCtrlH);
        if (m_brushStyle == tools::BrushStyle::Calligraphy)
        {
            addCtrl(m_angleDial, 80, r2Top, r2H);
        }
    }
    else if (m_activeTool == tools::ToolId::Pencil)
    {
        desiredGapDip = 8;
        addCtrl(m_sizeSlider, 160, swCtrlY, swCtrlH);
        addCtrl(m_pencilAASwitch, 66, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Eraser)
    {
        desiredGapDip = 8;
        addCtrl(m_sizeSlider, 170, swCtrlY, swCtrlH);
        addCtrl(m_opacitySlider, 170, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Fill)
    {
        desiredGapDip = 6;
        addCtrl(m_fillTolSlider, 230, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Shape)
    {
        desiredGapDip = 6;
        addCtrl(m_shapeStrokeSwitch, 80, swCtrlY, swCtrlH);
        addCtrl(m_shapeFillSwitch, 64, swCtrlY, swCtrlH);
        addCtrl(m_shapeWidthSlider, 165, swCtrlY, swCtrlH);
        addCtrl(m_shapeAASwitch, 62, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Text)
    {
        desiredGapDip = 6;
        const int comboH = LayoutMetrics::ScaleDip(24, m_dpi);
        const int comboY = r2Top + (r2H - comboH) / 2;
        addCtrl(m_textFontCombo, 138, comboY, comboH, LayoutMetrics::ScaleDip(220, m_dpi));
        addCtrl(m_textSizeSlider, 156, swCtrlY, swCtrlH);
        addBtn(HitKind::TextBoldBtn, 0, L"B", 26, true, m_textBold);
        addBtn(HitKind::TextItalicBtn, 0, L"I", 26, true, m_textItalic);
        addBtn(HitKind::TextUnderlineBtn, 0, L"U", 26, true, m_textUnderline);
    }
    else if (m_activeTool == tools::ToolId::Picker)
    {
        desiredGapDip = 6;
        addCtrl(m_pickerAllSwitch, 116, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::Zoom)
    {
        desiredGapDip = 4;
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::Zoom100), L"100%", 48, true);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::ZoomFit), L"Fit", 44, true);
    }
    else if (m_activeTool == tools::ToolId::SelectRect || m_activeTool == tools::ToolId::SelectLasso)
    {
        desiredGapDip = 4;
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::SelectAll), L"All", 42, true);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::SelectInvert), L"Invert", 44, m_hasSelection);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::DeleteSelection), L"Del", 38, m_hasSelection);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::Deselect), L"Deselect", 56, m_hasSelection);
        addCtrl(m_selectInterpTabs, 132, swCtrlY, swCtrlH);
    }
    else if (m_activeTool == tools::ToolId::MagicWand)
    {
        desiredGapDip = 4;
        addCtrl(m_wandTolSlider, 138, swCtrlY, swCtrlH);
        addCtrl(m_wandFeatherSlider, 138, swCtrlY, swCtrlH);
        addCtrl(m_wandContigSwitch, 104, swCtrlY, swCtrlH);
        addCtrl(m_wandAllLayersSwitch, 102, swCtrlY, swCtrlH);
        addCtrl(m_wandMetricTabs, 106, swCtrlY, swCtrlH);
        addCtrl(m_wandModeTabs, 144, swCtrlY, swCtrlH);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::Deselect), L"Deselect", 56, m_hasSelection);
    }
    else if (m_activeTool == tools::ToolId::GrabCutMarker)
    {
        desiredGapDip = 3;
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::GrabCutAuto), L"Auto", 42, !m_grabCutBusy);
        addCtrl(m_grabCutBrushTabs, 124, swCtrlY, swCtrlH);
        addCtrl(m_grabCutSizeSlider, 132, swCtrlY, swCtrlH);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::GrabCutRefine), L"Refine", 48, !m_grabCutBusy && (m_grabCutHasSession || m_grabCutHasStrokes));
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::GrabCutApply), L"Apply", 44, !m_grabCutBusy && m_grabCutHasResult);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::GrabCutExtract), L"Extract", 50, !m_grabCutBusy && m_grabCutHasResult);
        addBtn(HitKind::CommandBtn, static_cast<int>(RibbonCommand::GrabCutToMask), L"To Mask", 56, !m_grabCutBusy && m_grabCutHasResult);
        addBtn(
            HitKind::CommandBtn,
            static_cast<int>(RibbonCommand::GrabCutCancelOrClear),
            m_grabCutBusy ? L"Cancel" : L"Clear",
            48,
            m_grabCutBusy || m_grabCutHasResult || m_grabCutHasSession || m_grabCutHasStrokes);
    }

    if (!leftItems.empty())
    {
        int gapPx = LayoutMetrics::ScaleDip(desiredGapDip, m_dpi);
        const int numGaps = static_cast<int>(leftItems.size()) - 1;
        int totalDesiredPx = 0;
        for (const auto& item : leftItems)
        {
            totalDesiredPx += LayoutMetrics::ScaleDip(item.desiredDip, m_dpi);
        }

        if (totalDesiredPx + numGaps * gapPx > availLeft)
        {
            gapPx = (std::min)(gapPx, LayoutMetrics::ScaleDip(2, m_dpi));
            if (totalDesiredPx + numGaps * gapPx > availLeft)
            {
                gapPx = (std::min)(gapPx, 1);
            }
        }
        const int availForItems = (std::max)(static_cast<int>(leftItems.size()), availLeft - numGaps * gapPx);
        const float ratio = (totalDesiredPx > availForItems && totalDesiredPx > 0)
            ? (static_cast<float>(availForItems) / static_cast<float>(totalDesiredPx))
            : 1.0f;

        int curX = lxStart;
        for (size_t i = 0; i < leftItems.size(); ++i)
        {
            const LeftItem& item = leftItems[i];
            const int desiredPx = LayoutMetrics::ScaleDip(item.desiredDip, m_dpi);
            int wPx = (ratio < 1.0f)
                ? (std::max)(1, static_cast<int>(std::floor(static_cast<float>(desiredPx) * ratio)))
                : desiredPx;
            if (curX + wPx > maxLeftRight)
            {
                wPx = (std::max)(1, maxLeftRight - curX);
            }

            if (item.kind == LeftItem::Control)
            {
                if (item.wnd && item.wnd->GetSafeHwnd())
                {
                    item.wnd->MoveWindow(curX, item.y, wPx, item.moveH);
                }
            }
            else
            {
                m_buttons.push_back(ClickButton{
                    item.btnKind,
                    item.tag,
                    D2D1::RectF(
                        static_cast<float>(curX),
                        static_cast<float>(r2BtnTop),
                        static_cast<float>(curX + wPx),
                        static_cast<float>(r2BtnTop + r2BtnH)),
                    0,
                    item.label,
                    item.enabled,
                    item.active
                });
            }
            curX += wPx + gapPx;
            if (curX >= maxLeftRight)
            {
                curX = maxLeftRight;
            }
        }
    }

    UpdateContextControlVisibility();
    RebuildToolTips();
}

std::wstring RibbonBar::ToolTipTextForButton(const ClickButton& btn) const
{
    auto colorTip = [](const wchar_t* prefix, core::ColorBGRA c) {
        wchar_t buf[64]{};
        std::swprintf(buf, 64, L"%s  #%02X%02X%02X", prefix, c.r, c.g, c.b);
        return std::wstring(buf);
    };

    switch (btn.kind)
    {
    case HitKind::CommandBtn:
        switch (static_cast<RibbonCommand>(btn.tag))
        {
        case RibbonCommand::FileNew: return L"New image  (Ctrl+N)";
        case RibbonCommand::FileOpen: return L"Open image  (Ctrl+O)";
        case RibbonCommand::FileSave: return L"Save  (Ctrl+S)";
        case RibbonCommand::FileSaveAs: return L"Save as  (Ctrl+Shift+S)";
        case RibbonCommand::EditUndo: return L"Undo  (Ctrl+Z)";
        case RibbonCommand::EditRedo: return L"Redo  (Ctrl+Y)";
        case RibbonCommand::SelectAll: return L"Select all  (Ctrl+A)";
        case RibbonCommand::SelectInvert: return L"Invert selection  (Ctrl+Shift+I)";
        case RibbonCommand::DeleteSelection: return L"Delete selection  (Del)";
        case RibbonCommand::CropToSelection: return L"Crop to selection";
        case RibbonCommand::Rotate90CCW: return L"Rotate 90° counter-clockwise";
        case RibbonCommand::Rotate90CW: return L"Rotate 90° clockwise";
        case RibbonCommand::Rotate180: return L"Rotate 180°";
        case RibbonCommand::FlipHorizontal: return L"Flip horizontal";
        case RibbonCommand::FlipVertical: return L"Flip vertical";
        case RibbonCommand::ResizeDialog: return L"Resize image";
        case RibbonCommand::Zoom100: return L"Zoom to 100%  (Ctrl+1)";
        case RibbonCommand::ZoomFit: return L"Fit to window  (Ctrl+0)";
        case RibbonCommand::ToggleTheme: return L"Toggle light / dark theme  (Ctrl+T)";
        case RibbonCommand::GrabCutAuto: return L"Remove background automatically";
        case RibbonCommand::GrabCutRefine: return L"Refine the edge using the current markers";
        case RibbonCommand::GrabCutApply: return L"Apply the cutout to the current layer";
        case RibbonCommand::GrabCutExtract: return L"Extract the cutout as a new layer";
        case RibbonCommand::GrabCutToMask: return L"Convert the cutout to a selection";
        case RibbonCommand::GrabCutCancelOrClear:
            return (btn.label == L"Cancel") ? L"Cancel background removal" : L"Clear markers and result";
        case RibbonCommand::Deselect: return L"Deselect  (Ctrl+D)";
        }
        break;
    case HitKind::ToolBtn:
        switch (static_cast<tools::ToolId>(btn.tag))
        {
        case tools::ToolId::Pencil: return L"Pencil";
        case tools::ToolId::Brush: return L"Brush";
        case tools::ToolId::Eraser: return L"Eraser";
        case tools::ToolId::Fill: return L"Fill (flood fill)";
        case tools::ToolId::Text: return L"Text";
        case tools::ToolId::Picker: return L"Color picker";
        case tools::ToolId::Zoom: return L"Zoom";
        case tools::ToolId::Shape: return L"Shape";
        case tools::ToolId::SelectRect: return L"Rectangular selection";
        case tools::ToolId::SelectLasso: return L"Lasso selection";
        case tools::ToolId::MagicWand: return L"Magic wand  (W)";
        case tools::ToolId::GrabCutMarker: return L"Remove background markers";
        }
        break;
    case HitKind::ShapeBtn:
        switch (static_cast<tools::ShapeKind>(btn.tag))
        {
        case tools::ShapeKind::Line: return L"Line";
        case tools::ShapeKind::BezierCurve: return L"Bezier curve";
        case tools::ShapeKind::Rectangle: return L"Rectangle";
        case tools::ShapeKind::RoundedRect: return L"Rounded rectangle";
        case tools::ShapeKind::Ellipse: return L"Ellipse";
        case tools::ShapeKind::Polygon: return L"Polygon";
        case tools::ShapeKind::RightTriangle: return L"Right triangle";
        case tools::ShapeKind::IsoTriangle: return L"Isosceles triangle";
        case tools::ShapeKind::Arrow: return L"Arrow";
        case tools::ShapeKind::Star: return L"Star";
        }
        break;
    case HitKind::PrimarySwatch: return L"Primary color";
    case HitKind::SecondarySwatch: return L"Secondary color";
    case HitKind::SwapColorsBtn: return L"Swap primary and secondary colors  (X)";
    case HitKind::PaletteSwatch:
        if (btn.tag >= 0 && btn.tag < static_cast<int>(m_paletteColors.size()))
        {
            return colorTip(L"Palette color", m_paletteColors[static_cast<size_t>(btn.tag)]);
        }
        break;
    case HitKind::RecentSwatch:
        if (btn.tag >= 0 && btn.tag < static_cast<int>(m_recentColors.size()))
        {
            return colorTip(L"Recent color", m_recentColors[static_cast<size_t>(btn.tag)]);
        }
        break;
    case HitKind::HueOrbitBtn: return L"Color wheel — pick a hue and saturation";
    case HitKind::TextBoldBtn: return L"Bold";
    case HitKind::TextItalicBtn: return L"Italic";
    case HitKind::TextUnderlineBtn: return L"Underline";
    case HitKind::GrabCutFgBtn: return L"Foreground marker";
    case HitKind::GrabCutBgBtn: return L"Background marker";
    case HitKind::None:
    default:
        break;
    }
    return std::wstring();
}

void RibbonBar::RebuildToolTips()
{
    m_toolTips.BeginUpdate();
    for (const ClickButton& btn : m_buttons)
    {
        const std::wstring text = ToolTipTextForButton(btn);
        if (text.empty())
        {
            continue;
        }
        RECT rc{};
        rc.left = static_cast<LONG>(std::lround(btn.rect.left));
        rc.top = static_cast<LONG>(std::lround(btn.rect.top));
        rc.right = static_cast<LONG>(std::lround(btn.rect.right));
        rc.bottom = static_cast<LONG>(std::lround(btn.rect.bottom));
        m_toolTips.Add(rc, text);
    }
    m_toolTips.EndUpdate();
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
    {
        const tools::ShapeKind chosenKind = static_cast<tools::ShapeKind>(btn.tag);
        m_shapeKind = chosenKind;
        if (onShapeKindSelected)
        {
            onShapeKindSelected(chosenKind);
        }
        SetActiveTool(tools::ToolId::Shape);
        if (onToolSelected)
        {
            onToolSelected(tools::ToolId::Shape);
        }
        if (GetSafeHwnd())
        {
            CRect rc;
            GetClientRect(&rc);
            RebuildLayout(rc.Width(), rc.Height());
            Invalidate(FALSE);
        }
        break;
    }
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
            D2D1::HwndRenderTargetProperties(m_hWnd, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_IMMEDIATELY),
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
                    m_brush.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);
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
