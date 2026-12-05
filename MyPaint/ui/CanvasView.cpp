#include "pch.h"
#include "CanvasView.h"
#include "LayoutMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace mypaint::ui {

namespace {

int ChooseRulerStep(float zoom, float dpiScale) noexcept
{
    static constexpr int kSteps[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 500, 1000, 2000, 5000 };
    const float minScreenSpacing = 56.0f * dpiScale;
    for (int step : kSteps)
    {
        if (static_cast<float>(step) * zoom >= minScreenSpacing)
        {
            return step;
        }
    }
    return 5000;
}

D2D1_COLOR_F ToD2D(core::ColorBGRA c) noexcept
{
    return D2D1::ColorF(
        static_cast<float>(c.r) / 255.0f,
        static_cast<float>(c.g) / 255.0f,
        static_cast<float>(c.b) / 255.0f,
        static_cast<float>(c.a) / 255.0f);
}

std::wstring NormalizeCrLfToLf(const CString& src)
{
    std::wstring out;
    out.reserve(static_cast<size_t>(src.GetLength()));
    const wchar_t* p = src.GetString();
    for (int i = 0; i < src.GetLength(); ++i)
    {
        if (p[i] == L'\r')
        {
            continue;
        }
        out.push_back(p[i]);
    }
    return out;
}

} // namespace

BEGIN_MESSAGE_MAP(CanvasView, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_RBUTTONDOWN()
    ON_WM_RBUTTONUP()
    ON_WM_MBUTTONDOWN()
    ON_WM_MBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_MOUSEWHEEL()
    ON_WM_KEYDOWN()
    ON_WM_KEYUP()
    ON_WM_CHAR()
    ON_WM_SETCURSOR()
    ON_WM_CAPTURECHANGED()
    ON_WM_TIMER()
    ON_EN_CHANGE(kInlineTextEditId, &CanvasView::OnTextEditChanged)
    ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

CanvasView::~CanvasView()
{
    DiscardDeviceResources();
}

BOOL CanvasView::CreateView(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_DBLCLKS,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"CanvasView",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void CanvasView::BindDocument(core::Document* doc, core::HistoryManager* history)
{
    CancelActiveTool();
    m_doc = doc;
    m_history = history;
    SyncToolContext();
    RefreshSelectionOverlay();

    m_needFullUpload = true;
    m_pendingDirtyDocRect = core::RectI{};
    m_bitmapDocW = 0;
    m_bitmapDocH = 0;
    m_canvasBitmap.Reset();
    m_floatingBitmap.Reset();
    m_cachedFloatingVersion = 0;
    m_strokeStartedNotified = false;
    m_grabCutOverlayBitmap.Reset();
    m_grabCutBitmapW = 0;
    m_grabCutBitmapH = 0;
    m_grabCutOverlayFullDirty = true;
    m_grabCutOverlayDirtyRect = core::RectI{};
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::BindGrabCutBuffers(
    std::vector<vision::TrimapLabel>* trimap,
    const std::vector<uint8_t>* alphaMask,
    int32_t docW,
    int32_t docH)
{
    m_grabCutTrimapPtr = trimap;
    m_grabCutAlphaPtr = alphaMask;
    m_grabCutBufW = docW;
    m_grabCutBufH = docH;
    m_grabCutOverlayFullDirty = true;
    m_grabCutOverlayDirtyRect = core::RectI{};
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetGrabCutMarkerOptions(bool isFg, int32_t markerSize)
{
    m_grabCutIsFg = isFg;
    m_grabCutMarkerSize = (std::max)(4, (std::min)(48, markerSize));
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetGrabCutBusy(bool busy, float progress)
{
    const float clamped = (std::max)(0.0f, (std::min)(1.0f, progress));
    if (m_grabCutBusy == busy && std::fabs(m_grabCutProgress - clamped) < 0.005f)
    {
        return;
    }
    m_grabCutBusy = busy;
    m_grabCutProgress = clamped;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateGrabCutOverlay(std::optional<core::RectI> dirtyDocRect)
{
    if (dirtyDocRect.has_value())
    {
        m_grabCutOverlayDirtyRect = m_grabCutOverlayDirtyRect.Union(*dirtyDocRect);
    }
    else
    {
        m_grabCutOverlayFullDirty = true;
        m_grabCutOverlayDirtyRect = core::RectI{};
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateDocumentRect(core::RectI docRect)
{
    if (!m_doc)
    {
        return;
    }
    const core::RectI full{ 0, 0, m_doc->Width(), m_doc->Height() };
    const core::RectI clipped = docRect.Intersect(full);
    if (clipped.IsEmpty())
    {
        return;
    }
    m_pendingDirtyDocRect = m_pendingDirtyDocRect.Union(clipped);
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateFullDocument()
{
    m_needFullUpload = true;
    m_pendingDirtyDocRect = core::RectI{};
    RefreshSelectionOverlay();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::InvalidateFullDocumentCompositeOnly()
{
    m_needFullUpload = true;
    m_pendingDirtyDocRect = core::RectI{};
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
        FramePacePresent(false);
    }
}

void CanvasView::RefreshSelectionOverlay()
{
    if (m_doc && m_doc->Selection().HasSelection())
    {
        m_marchingSegments = m_doc->Selection().ExtractBoundarySegments();
    }
    else
    {
        m_marchingSegments.clear();
    }
    UpdateMarchingAntsTimer();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    m_checkerDirty = true;
    m_textEditBgBrush.DeleteObject();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_rulerTextFormat.Reset();
    m_progressTextFormat.Reset();
    m_checkerDirty = true;
    SyncInlineTextEditAppearance();
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetZoom(float zoom, std::optional<core::PointF> screenFocus)
{
    const float clamped = (std::max)(kMinZoom, (std::min)(kMaxZoom, zoom));
    CRect rc;
    if (GetSafeHwnd())
    {
        GetClientRect(&rc);
    }
    const int rulerPx = RulerThicknessPx();
    core::PointF focus{};
    if (screenFocus.has_value())
    {
        focus = *screenFocus;
    }
    else
    {
        focus.x = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, rc.Width() - rulerPx)) * 0.5f;
        focus.y = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, rc.Height() - rulerPx)) * 0.5f;
    }

    const core::PointF docPt = ScreenToDoc(focus);
    m_zoom = clamped;
    m_panX = focus.x - static_cast<float>(rulerPx) - docPt.x * m_zoom;
    m_panY = focus.y - static_cast<float>(rulerPx) - docPt.y * m_zoom;
    m_pickerZoomTool.SetCurrentZoom(m_zoom);

    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
        SyncInlineTextEditAppearance();
    }

    if (m_onViewportChanged)
    {
        m_onViewportChanged();
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::ZoomTo100()
{
    if (!GetSafeHwnd() || !m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        m_zoom = 1.0f;
        m_panX = 0.0f;
        m_panY = 0.0f;
        m_pickerZoomTool.SetCurrentZoom(m_zoom);
        return;
    }
    CRect rc;
    GetClientRect(&rc);
    const int rulerPx = RulerThicknessPx();
    const float viewW = static_cast<float>((std::max)(1, rc.Width() - rulerPx));
    const float viewH = static_cast<float>((std::max)(1, rc.Height() - rulerPx));
    const float docW = static_cast<float>(m_doc->Width());
    const float docH = static_cast<float>(m_doc->Height());

    m_zoom = 1.0f;
    m_panX = (viewW - docW) * 0.5f;
    m_panY = (viewH - docH) * 0.5f;
    m_initialFitPending = false;
    m_pickerZoomTool.SetCurrentZoom(m_zoom);

    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
        SyncInlineTextEditAppearance();
    }
    if (m_onViewportChanged)
    {
        m_onViewportChanged();
    }
    Invalidate(FALSE);
}

void CanvasView::ZoomToFit()
{
    if (!GetSafeHwnd() || !m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }
    CRect rc;
    GetClientRect(&rc);
    const int rulerPx = RulerThicknessPx();
    const float viewW = static_cast<float>((std::max)(1, rc.Width() - rulerPx));
    const float viewH = static_cast<float>((std::max)(1, rc.Height() - rulerPx));
    const float pad = LayoutMetrics::ScaleDipF(24.0f, m_dpi);
    const float availW = (std::max)(16.0f, viewW - pad * 2.0f);
    const float availH = (std::max)(16.0f, viewH - pad * 2.0f);

    const float zx = availW / static_cast<float>(m_doc->Width());
    const float zy = availH / static_cast<float>(m_doc->Height());
    m_zoom = (std::max)(kMinZoom, (std::min)(kMaxZoom, (std::min)(zx, zy)));

    const float scaledW = static_cast<float>(m_doc->Width()) * m_zoom;
    const float scaledH = static_cast<float>(m_doc->Height()) * m_zoom;
    m_panX = (viewW - scaledW) * 0.5f;
    m_panY = (viewH - scaledH) * 0.5f;
    m_initialFitPending = false;
    m_pickerZoomTool.SetCurrentZoom(m_zoom);

    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
        SyncInlineTextEditAppearance();
    }
    if (m_onViewportChanged)
    {
        m_onViewportChanged();
    }
    Invalidate(FALSE);
}

void CanvasView::ResetZoomAndCenter()
{
    if (!GetSafeHwnd() || !m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        m_zoom = 1.0f;
        m_panX = 0.0f;
        m_panY = 0.0f;
        return;
    }
    CRect rc;
    GetClientRect(&rc);
    const int rulerPx = RulerThicknessPx();
    const float viewW = static_cast<float>((std::max)(1, rc.Width() - rulerPx));
    const float viewH = static_cast<float>((std::max)(1, rc.Height() - rulerPx));
    const float pad = LayoutMetrics::ScaleDipF(24.0f, m_dpi);

    if (static_cast<float>(m_doc->Width()) <= viewW - pad * 2.0f &&
        static_cast<float>(m_doc->Height()) <= viewH - pad * 2.0f)
    {
        m_zoom = 1.0f;
        m_panX = (viewW - static_cast<float>(m_doc->Width())) * 0.5f;
        m_panY = (viewH - static_cast<float>(m_doc->Height())) * 0.5f;
        m_initialFitPending = false;
        m_pickerZoomTool.SetCurrentZoom(m_zoom);
        if (m_textEdit.GetSafeHwnd())
        {
            PositionInlineTextEdit();
            SyncInlineTextEditAppearance();
        }
        if (m_onViewportChanged)
        {
            m_onViewportChanged();
        }
        Invalidate(FALSE);
    }
    else
    {
        ZoomToFit();
    }
}

void CanvasView::SetShowRulers(bool show)
{
    if (m_showRulers == show)
    {
        return;
    }
    const int oldRuler = RulerThicknessPx();
    m_showRulers = show;
    const int newRuler = RulerThicknessPx();
    const float delta = static_cast<float>(oldRuler - newRuler);
    m_panX += delta;
    m_panY += delta;
    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetShowGridlines(bool show)
{
    if (m_showGridlines == show)
    {
        return;
    }
    m_showGridlines = show;
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void CanvasView::SetActiveTool(tools::ToolId id)
{
    if (m_activeToolId == id)
    {
        return;
    }
    CommitActiveTool();
    m_activeToolId = id;

    switch (id)
    {
    case tools::ToolId::Pencil:
    case tools::ToolId::Brush:
    case tools::ToolId::Eraser:
        m_brushTool.SetMode(id);
        break;
    case tools::ToolId::SelectRect:
    case tools::ToolId::SelectLasso:
        m_selectTool.SetMode(id);
        break;
    case tools::ToolId::Picker:
    case tools::ToolId::Zoom:
        m_pickerZoomTool.SetMode(id);
        m_pickerZoomTool.SetCurrentZoom(m_zoom);
        break;
    default:
        break;
    }

    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

tools::ITool* CanvasView::ActiveTool() noexcept
{
    switch (m_activeToolId)
    {
    case tools::ToolId::Pencil:
    case tools::ToolId::Brush:
    case tools::ToolId::Eraser:
        return &m_brushTool;
    case tools::ToolId::Fill:
        return &m_fillTool;
    case tools::ToolId::Shape:
        return &m_shapeTool;
    case tools::ToolId::Text:
        return &m_textTool;
    case tools::ToolId::SelectRect:
    case tools::ToolId::SelectLasso:
        return &m_selectTool;
    case tools::ToolId::Picker:
    case tools::ToolId::Zoom:
        return &m_pickerZoomTool;
    case tools::ToolId::MagicWand:
        return m_magicWandToolPtr ? m_magicWandToolPtr : &m_defaultMagicWandTool;
    case tools::ToolId::GrabCutMarker:
        return nullptr;
    default:
        return &m_brushTool;
    }
}

const tools::ITool* CanvasView::ActiveTool() const noexcept
{
    return const_cast<CanvasView*>(this)->ActiveTool();
}

void CanvasView::SetColors(core::ColorBGRA primary, core::ColorBGRA secondary)
{
    m_toolCtx.primaryColor = primary;
    m_toolCtx.secondaryColor = secondary;
    if (m_textEdit.GetSafeHwnd())
    {
        m_textEdit.Invalidate(FALSE);
    }
}

void CanvasView::SwapColors()
{
    std::swap(m_toolCtx.primaryColor, m_toolCtx.secondaryColor);
    if (m_textEdit.GetSafeHwnd())
    {
        m_textEdit.Invalidate(FALSE);
    }
}

void CanvasView::CommitActiveTool()
{
    if (m_textTool.IsActive())
    {
        CommitInlineTextEdit();
        m_strokeStartedNotified = false;
        return;
    }
    if (tools::ITool* t = ActiveTool())
    {
        if (t->IsActive())
        {
            t->Commit(m_toolCtx);
            Invalidate(FALSE);
        }
    }
    m_strokeStartedNotified = false;
}

void CanvasView::CancelActiveTool()
{
    if (m_textTool.IsActive())
    {
        CancelInlineTextEdit();
        m_strokeStartedNotified = false;
        return;
    }
    if (tools::ITool* t = ActiveTool())
    {
        if (t->IsActive())
        {
            t->Cancel(m_toolCtx);
            Invalidate(FALSE);
        }
    }
    m_strokeStartedNotified = false;
}

bool CanvasView::DeleteActiveSelection()
{
    if (m_selectTool.DeleteSelection(m_toolCtx))
    {
        Invalidate(FALSE);
        return true;
    }
    return false;
}

bool CanvasView::IsInlineTextEditActive() const noexcept
{
    return m_textEdit.GetSafeHwnd() != nullptr && m_textTool.IsActive();
}

bool CanvasView::HandleInlineTextKey(MSG* pMsg)
{
    if (!pMsg || !IsInlineTextEditActive())
    {
        return false;
    }
    if (::GetFocus() != m_textEdit.GetSafeHwnd())
    {
        return false;
    }
    if (pMsg->message == WM_KEYDOWN)
    {
        if (pMsg->wParam == VK_ESCAPE)
        {
            CancelInlineTextEdit();
            return true;
        }
        if (pMsg->wParam == VK_RETURN && (::GetKeyState(VK_SHIFT) & 0x8000) == 0)
        {
            CommitInlineTextEdit();
            return true;
        }
    }
    return false;
}

void CanvasView::SyncInlineTextEditAppearance()
{
    if (!m_textEdit.GetSafeHwnd())
    {
        return;
    }
    m_textEditFont.DeleteObject();
    const float pxH = (std::max)(8.0f, m_textTool.FontSizePt() * (96.0f / 72.0f) * m_zoom);
    m_textEditFont.CreateFontW(
        -static_cast<int>(std::lround(pxH)),
        0, 0, 0,
        m_textTool.Bold() ? FW_BOLD : FW_NORMAL,
        m_textTool.Italic() ? TRUE : FALSE,
        m_textTool.Underline() ? TRUE : FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        m_textTool.FontFamily().c_str());
    m_textEdit.SetFont(&m_textEditFont);
    ExpandInlineTextBoxToFitText();
    m_textEdit.Invalidate(FALSE);
}

core::PointF CanvasView::ScreenToDoc(core::PointF screenPt) const noexcept
{
    const float rulerPx = static_cast<float>(RulerThicknessPx());
    const float safeZoom = (m_zoom > 0.0f) ? m_zoom : 1.0f;
    return core::PointF{
        (screenPt.x - rulerPx - m_panX) / safeZoom,
        (screenPt.y - rulerPx - m_panY) / safeZoom
    };
}

core::PointF CanvasView::DocToScreen(core::PointF docPt) const noexcept
{
    const float rulerPx = static_cast<float>(RulerThicknessPx());
    return core::PointF{
        rulerPx + m_panX + docPt.x * m_zoom,
        rulerPx + m_panY + docPt.y * m_zoom
    };
}

int CanvasView::RulerThicknessPx() const noexcept
{
    if (!m_showRulers)
    {
        return 0;
    }
    return LayoutMetrics::ScaleDip(LayoutMetrics::rulerThicknessDip, m_dpi);
}

void CanvasView::SyncToolContext()
{
    m_toolCtx.doc = m_doc;
    m_toolCtx.history = m_history;
    m_toolCtx.textRasterizer = &m_textRasterizer;
    m_toolCtx.deferComposite = true;

    m_toolCtx.onColorPicked = [this](core::ColorBGRA c, bool isPrimary) {
        if (isPrimary) m_toolCtx.primaryColor = c;
        else m_toolCtx.secondaryColor = c;
        if (m_onColorPicked)
        {
            m_onColorPicked(c, isPrimary);
        }
    };

    m_toolCtx.onZoomRequested = [this](float zoomFactor, core::PointF focusDocPt) {
        const core::PointF screenFocus = DocToScreen(focusDocPt);
        SetZoom(zoomFactor, screenFocus);
    };

    m_toolCtx.onSelectionChanged = [this]() {
        RefreshSelectionOverlay();
        if (m_onSelectionChanged)
        {
            m_onSelectionChanged();
        }
        if (m_onViewportChanged)
        {
            m_onViewportChanged();
        }
    };

    m_toolCtx.onDocumentModified = [this](core::RectI dirtyDocRect) {
        InvalidateDocumentRect(dirtyDocRect);
        tools::ITool* active = ActiveTool();
        if (active && active->IsActive())
        {
            if (!m_strokeStartedNotified)
            {
                m_strokeStartedNotified = true;
                if (m_onStrokeStarted)
                {
                    m_onStrokeStarted();
                }
            }
        }
        else
        {
            m_strokeStartedNotified = false;
            if (m_onDocumentChanged)
            {
                m_onDocumentChanged();
            }
        }
    };
}

tools::PointerEvent CanvasView::MakePointerEvent(CPoint pt, int32_t button) const noexcept
{
    tools::PointerEvent ev{};
    ev.docPos = ScreenToDoc(core::PointF{ static_cast<float>(pt.x), static_cast<float>(pt.y) });
    ev.button = button;
    ev.shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
    ev.ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
    ev.alt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
    return ev;
}

int CanvasView::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }
    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();
    SyncToolContext();
    return 0;
}

void CanvasView::OnDestroy()
{
    if (m_antTimerRunning)
    {
        KillTimer(kMarchingAntsTimerId);
        m_antTimerRunning = false;
    }
    DestroyInlineTextEdit();
    DiscardDeviceResources();
    m_dashedStrokeStyle.Reset();
    m_progressArcStrokeStyle.Reset();
    for (auto& s : m_antStrokeStyles)
    {
        s.Reset();
    }
    m_rulerTextFormat.Reset();
    m_progressTextFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL CanvasView::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void CanvasView::OnPaint()
{
    CPaintDC dc(this);
    CRect rc;
    GetClientRect(&rc);
    if (rc.Width() <= 0 || rc.Height() <= 0)
    {
        return;
    }
    RenderScene(rc.Width(), rc.Height());
}

void CanvasView::OnSize(UINT nType, int cx, int cy)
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
    if (m_initialFitPending && m_doc && m_doc->Width() > 0 && m_doc->Height() > 0)
    {
        ResetZoomAndCenter();
    }
    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
    }
    Invalidate(FALSE);
}

void CanvasView::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    const bool spaceHeld = m_spaceDown || ((::GetKeyState(VK_SPACE) & 0x8000) != 0);
    if (spaceHeld)
    {
        SetFocus();
        BeginPan(point);
        return;
    }

    if (m_activeToolId == tools::ToolId::Text && m_textTool.IsActive())
    {
        const core::PointF docPt = ScreenToDoc(core::PointF{ static_cast<float>(point.x), static_cast<float>(point.y) });
        const int32_t ix = static_cast<int32_t>(std::floor(docPt.x));
        const int32_t iy = static_cast<int32_t>(std::floor(docPt.y));
        if (m_textTool.EditBox().Contains(ix, iy) && m_textEdit.GetSafeHwnd())
        {
            m_textEdit.SetFocus();
            return;
        }
        CommitInlineTextEdit();
    }

    SetFocus();
    if (m_activeToolId == tools::ToolId::GrabCutMarker)
    {
        if (!m_grabCutBusy && m_grabCutTrimapPtr && m_doc && m_grabCutBufW == m_doc->Width() && m_grabCutBufH == m_doc->Height())
        {
            SetCapture();
            m_grabCutPainting = true;
            m_grabCutErasing = false;
            const tools::PointerEvent ev = MakePointerEvent(point, 0);
            m_grabCutLastDocPt = ev.docPos;
            m_grabCutCursorDocPos = ev.docPos;
            m_grabCutCursorVisible = true;
            PaintGrabCutStrokeSegment(ev.docPos, ev.docPos, false);
        }
        Invalidate(FALSE);
        return;
    }

    if (tools::ITool* t = ActiveTool())
    {
        SetCapture();
        t->OnPointerDown(m_toolCtx, MakePointerEvent(point, 0));
        if (m_activeToolId == tools::ToolId::Text && m_textTool.IsActive())
        {
            BeginInlineTextEdit();
        }
        Invalidate(FALSE);
    }
}

void CanvasView::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (m_panning)
    {
        EndPan();
        return;
    }
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }
    if (m_grabCutPainting)
    {
        m_grabCutPainting = false;
        m_grabCutErasing = false;
        if (m_onGrabCutStrokeFinished)
        {
            m_onGrabCutStrokeFinished();
        }
        Invalidate(FALSE);
        return;
    }
    if (tools::ITool* t = ActiveTool())
    {
        t->OnPointerUp(m_toolCtx, MakePointerEvent(point, 0));
        if (!t->IsActive())
        {
            m_strokeStartedNotified = false;
        }
        if (m_activeToolId == tools::ToolId::Text && m_textTool.IsActive())
        {
            PositionInlineTextEdit();
            ExpandInlineTextBoxToFitText();
            if (m_textEdit.GetSafeHwnd())
            {
                m_textEdit.SetFocus();
            }
        }
        Invalidate(FALSE);
    }
}

void CanvasView::OnLButtonDblClk(UINT /*nFlags*/, CPoint point)
{
    if (m_activeToolId == tools::ToolId::Shape && m_shapeTool.IsActive())
    {
        m_shapeTool.Commit(m_toolCtx);
        Invalidate(FALSE);
        return;
    }
    (void)point;
}

void CanvasView::OnRButtonDown(UINT /*nFlags*/, CPoint point)
{
    SetFocus();
    if (m_activeToolId == tools::ToolId::Text && m_textTool.IsActive())
    {
        CommitInlineTextEdit();
    }
    if (m_activeToolId == tools::ToolId::GrabCutMarker)
    {
        if (!m_grabCutBusy && m_grabCutTrimapPtr && m_doc && m_grabCutBufW == m_doc->Width() && m_grabCutBufH == m_doc->Height())
        {
            SetCapture();
            m_grabCutPainting = true;
            m_grabCutErasing = true;
            const tools::PointerEvent ev = MakePointerEvent(point, 1);
            m_grabCutLastDocPt = ev.docPos;
            m_grabCutCursorDocPos = ev.docPos;
            m_grabCutCursorVisible = true;
            PaintGrabCutStrokeSegment(ev.docPos, ev.docPos, true);
        }
        Invalidate(FALSE);
        return;
    }
    if (tools::ITool* t = ActiveTool())
    {
        SetCapture();
        t->OnPointerDown(m_toolCtx, MakePointerEvent(point, 1));
        Invalidate(FALSE);
    }
}

void CanvasView::OnRButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }
    if (m_grabCutPainting)
    {
        m_grabCutPainting = false;
        m_grabCutErasing = false;
        if (m_onGrabCutStrokeFinished)
        {
            m_onGrabCutStrokeFinished();
        }
        Invalidate(FALSE);
        return;
    }
    if (tools::ITool* t = ActiveTool())
    {
        t->OnPointerUp(m_toolCtx, MakePointerEvent(point, 1));
        if (!t->IsActive())
        {
            m_strokeStartedNotified = false;
        }
        Invalidate(FALSE);
    }
}

void CanvasView::OnMButtonDown(UINT /*nFlags*/, CPoint point)
{
    SetFocus();
    BeginPan(point);
}

void CanvasView::OnMButtonUp(UINT /*nFlags*/, CPoint /*point*/)
{
    if (m_panning)
    {
        EndPan();
    }
}

void CanvasView::OnMouseMove(UINT /*nFlags*/, CPoint point)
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

    if (m_panning)
    {
        UpdatePan(point);
        FramePacePresent();
        return;
    }

    const tools::PointerEvent ev = MakePointerEvent(point, 0);
    m_grabCutCursorDocPos = ev.docPos;
    m_grabCutCursorVisible = true;
    if (m_onCursorMoved && m_doc)
    {
        const int32_t ix = static_cast<int32_t>(std::floor(ev.docPos.x));
        const int32_t iy = static_cast<int32_t>(std::floor(ev.docPos.y));
        if (ix >= 0 && iy >= 0 && ix < m_doc->Width() && iy < m_doc->Height())
        {
            m_onCursorMoved(core::PointI{ ix, iy });
        }
        else
        {
            m_onCursorMoved(std::nullopt);
        }
    }

    if (m_activeToolId == tools::ToolId::GrabCutMarker)
    {
        if (m_grabCutPainting && !m_grabCutBusy)
        {
            PaintGrabCutStrokeSegment(m_grabCutLastDocPt, ev.docPos, m_grabCutErasing);
            m_grabCutLastDocPt = ev.docPos;
            Invalidate(FALSE);
            FramePacePresent();
        }
        else
        {
            Invalidate(FALSE);
        }
        return;
    }

    if (tools::ITool* t = ActiveTool())
    {
        const bool wasActive = t->IsActive();
        t->OnPointerMove(m_toolCtx, ev);
        const bool isActive = t->IsActive();
        if (m_activeToolId == tools::ToolId::Text && m_textTool.IsActive() && m_textEdit.GetSafeHwnd())
        {
            PositionInlineTextEdit();
        }
        if (wasActive || isActive)
        {
            Invalidate(FALSE);
            FramePacePresent();
        }
        else if (m_activeToolId == tools::ToolId::Brush ||
                 m_activeToolId == tools::ToolId::Pencil ||
                 m_activeToolId == tools::ToolId::Eraser)
        {
            Invalidate(FALSE);
        }
    }
}

void CanvasView::OnMouseLeave()
{
    m_trackingLeave = false;
    m_grabCutCursorVisible = false;
    if (m_onCursorMoved)
    {
        m_onCursorMoved(std::nullopt);
    }
    Invalidate(FALSE);
}

BOOL CanvasView::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
    const bool ctrlHeld = ((nFlags & MK_CONTROL) != 0) || ((::GetKeyState(VK_CONTROL) & 0x8000) != 0);
    if (ctrlHeld)
    {
        CPoint clientPt = pt;
        ScreenToClient(&clientPt);
        const float factor = (zDelta > 0) ? 1.15f : (1.0f / 1.15f);
        SetZoom(m_zoom * factor, core::PointF{ static_cast<float>(clientPt.x), static_cast<float>(clientPt.y) });
        return TRUE;
    }

    const float scrollStep = LayoutMetrics::ScaleDipF(48.0f, m_dpi) * (static_cast<float>(zDelta) / static_cast<float>(WHEEL_DELTA));
    const bool shiftHeld = ((nFlags & MK_SHIFT) != 0) || ((::GetKeyState(VK_SHIFT) & 0x8000) != 0);
    if (shiftHeld)
    {
        m_panX += scrollStep;
    }
    else
    {
        m_panY += scrollStep;
    }
    if (m_textEdit.GetSafeHwnd())
    {
        PositionInlineTextEdit();
    }
    Invalidate(FALSE);
    return TRUE;
}

void CanvasView::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (nChar == VK_SPACE)
    {
        m_spaceDown = true;
        ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
        return;
    }

    if (tools::ITool* t = ActiveTool())
    {
        const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
        if (t->OnKeyDown(m_toolCtx, nChar, shift, ctrl, alt))
        {
            Invalidate(FALSE);
            return;
        }
    }
    CWnd::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CanvasView::OnKeyUp(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (nChar == VK_SPACE)
    {
        m_spaceDown = false;
        if (!m_panning)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_CROSS));
        }
    }
    CWnd::OnKeyUp(nChar, nRepCnt, nFlags);
}

void CanvasView::OnChar(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (tools::ITool* t = ActiveTool())
    {
        if (t->OnChar(m_toolCtx, static_cast<wchar_t>(nChar)))
        {
            Invalidate(FALSE);
            return;
        }
    }
    CWnd::OnChar(nChar, nRepCnt, nFlags);
}

BOOL CanvasView::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (nHitTest == HTCLIENT)
    {
        const bool spaceHeld = m_spaceDown || ((::GetKeyState(VK_SPACE) & 0x8000) != 0);
        if (m_panning || spaceHeld)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
            return TRUE;
        }
        if (m_activeToolId == tools::ToolId::Text)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_IBEAM));
            return TRUE;
        }
        ::SetCursor(::LoadCursor(nullptr, IDC_CROSS));
        return TRUE;
    }
    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void CanvasView::OnCaptureChanged(CWnd* pWnd)
{
    if (m_panning && pWnd != this)
    {
        m_panning = false;
    }
    if (m_grabCutPainting && pWnd != this)
    {
        m_grabCutPainting = false;
        m_grabCutErasing = false;
    }
    CWnd::OnCaptureChanged(pWnd);
}

void CanvasView::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == kMarchingAntsTimerId)
    {
        m_antPhase = (m_antPhase + 1) % m_antStrokeStyles.size();
        Invalidate(FALSE);
        return;
    }
    CWnd::OnTimer(nIDEvent);
}

void CanvasView::OnTextEditChanged()
{
    if (!m_textEdit.GetSafeHwnd())
    {
        return;
    }
    CString txt;
    m_textEdit.GetWindowTextW(txt);
    m_textTool.SetText(NormalizeCrLfToLf(txt));
    ExpandInlineTextBoxToFitText();
}

HBRUSH CanvasView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (pWnd && pWnd->GetSafeHwnd() == m_textEdit.GetSafeHwnd())
    {
        const core::ColorBGRA tc = m_toolCtx.primaryColor;
        pDC->SetTextColor(RGB(tc.r, tc.g, tc.b));
        const ThemePalette& pal = m_theme.Palette();
        pDC->SetBkColor(Theme::ToColorRef(pal.elevatedSurface));
        if (!m_textEditBgBrush.GetSafeHandle())
        {
            m_textEditBgBrush.CreateSolidBrush(Theme::ToColorRef(pal.elevatedSurface));
        }
        return static_cast<HBRUSH>(m_textEditBgBrush.GetSafeHandle());
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

void CanvasView::BeginInlineTextEdit()
{
    if (!m_textEdit.GetSafeHwnd())
    {
        m_textEdit.Create(
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
            CRect(0, 0, 100, 40),
            this,
            kInlineTextEditId);
    }
    m_textEdit.SetWindowTextW(L"");
    PositionInlineTextEdit();
    SyncInlineTextEditAppearance();
    m_textEdit.ShowWindow(SW_SHOW);
    m_textEdit.SetFocus();
}

void CanvasView::PositionInlineTextEdit()
{
    if (!m_textEdit.GetSafeHwnd())
    {
        return;
    }
    const core::RectI& box = m_textTool.EditBox();
    const core::PointF tl = DocToScreen(core::PointF{ static_cast<float>(box.x), static_cast<float>(box.y) });
    const core::PointF br = DocToScreen(core::PointF{ static_cast<float>(box.Right()), static_cast<float>(box.Bottom()) });
    const int x = static_cast<int>(std::lround(tl.x)) + 1;
    const int y = static_cast<int>(std::lround(tl.y)) + 1;
    const int w = (std::max)(24, static_cast<int>(std::lround(br.x - tl.x)) - 2);
    const int h = (std::max)(20, static_cast<int>(std::lround(br.y - tl.y)) - 2);
    m_textEdit.MoveWindow(x, y, w, h);
}

void CanvasView::ExpandInlineTextBoxToFitText()
{
    if (!m_textEdit.GetSafeHwnd() || !m_textTool.IsActive() || !EnsureDeviceIndependentResources())
    {
        return;
    }

    core::RectI box = m_textTool.EditBox();
    const float maxW = static_cast<float>((std::max)(32, box.w));
    const float dipSize = (std::max)(4.0f, m_textTool.FontSizePt()) * (96.0f / 72.0f);
    const wchar_t* family = m_textTool.FontFamily().empty() ? L"Segoe UI" : m_textTool.FontFamily().c_str();

    CString txt;
    m_textEdit.GetWindowTextW(txt);
    std::wstring measureText = NormalizeCrLfToLf(txt);
    if (measureText.empty())
    {
        measureText = L"Ag";
    }

    int32_t reqH = box.h;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
    if (SUCCEEDED(m_dwriteFactory->CreateTextFormat(
        family,
        nullptr,
        m_textTool.Bold() ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        m_textTool.Italic() ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        dipSize,
        L"",
        fmt.GetAddressOf())) && fmt)
    {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
            measureText.c_str(),
            static_cast<UINT32>(measureText.size()),
            fmt.Get(),
            maxW,
            8192.0f,
            layout.GetAddressOf())) && layout)
        {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(layout->GetMetrics(&metrics)))
            {
                const float pad = (std::max)(6.0f, dipSize * 0.25f);
                reqH = (std::max)(reqH, static_cast<int32_t>(std::ceil(metrics.height + pad)));
            }
        }
    }

    const int lineCount = (std::max)(1, m_textEdit.GetLineCount());
    const int32_t editReqH = static_cast<int32_t>(std::ceil(static_cast<float>(lineCount) * dipSize * 1.35f + 6.0f));
    reqH = (std::max)(reqH, editReqH);

    if (reqH > box.h)
    {
        box.h = (std::min)(8192, reqH);
        m_textTool.SetEditBox(box);
        PositionInlineTextEdit();
        const int firstVisible = m_textEdit.GetFirstVisibleLine();
        if (firstVisible > 0)
        {
            m_textEdit.LineScroll(-firstVisible, 0);
        }
        m_textEdit.SendMessage(EM_SCROLLCARET, 0, 0);
        if (GetSafeHwnd())
        {
            Invalidate(FALSE);
        }
    }
}

void CanvasView::CommitInlineTextEdit()
{
    if (m_textEdit.GetSafeHwnd())
    {
        CString txt;
        m_textEdit.GetWindowTextW(txt);
        m_textTool.SetText(NormalizeCrLfToLf(txt));
        DestroyInlineTextEdit();
    }
    m_textTool.Commit(m_toolCtx);
    if (GetSafeHwnd())
    {
        SetFocus();
        Invalidate(FALSE);
    }
}

void CanvasView::CancelInlineTextEdit()
{
    DestroyInlineTextEdit();
    m_textTool.Cancel(m_toolCtx);
    if (GetSafeHwnd())
    {
        SetFocus();
        Invalidate(FALSE);
    }
}

void CanvasView::DestroyInlineTextEdit()
{
    if (m_textEdit.GetSafeHwnd())
    {
        m_textEdit.DestroyWindow();
    }
    m_textEditFont.DeleteObject();
    m_textEditBgBrush.DeleteObject();
}

void CanvasView::UpdateMarchingAntsTimer()
{
    const bool needTimer = m_doc && m_doc->Selection().HasSelection() && !m_marchingSegments.empty();
    if (needTimer && !m_antTimerRunning && GetSafeHwnd())
    {
        SetTimer(kMarchingAntsTimerId, 60, nullptr);
        m_antTimerRunning = true;
    }
    else if (!needTimer && m_antTimerRunning && GetSafeHwnd())
    {
        KillTimer(kMarchingAntsTimerId);
        m_antTimerRunning = false;
    }
}

bool CanvasView::EnsureDeviceIndependentResources()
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
    if (!m_dashedStrokeStyle)
    {
        const float dashes[] = { 4.0f, 3.0f };
        m_d2dFactory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f),
            dashes, 2,
            m_dashedStrokeStyle.GetAddressOf());
    }
    if (!m_progressArcStrokeStyle)
    {
        m_d2dFactory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_SOLID, 0.0f),
            nullptr, 0,
            m_progressArcStrokeStyle.GetAddressOf());
    }
    if (!m_antStrokeStyles[0])
    {
        const float dashes[] = { 4.0f, 4.0f };
        for (size_t i = 0; i < m_antStrokeStyles.size(); ++i)
        {
            m_d2dFactory->CreateStrokeStyle(
                D2D1::StrokeStyleProperties(
                    D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                    D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, static_cast<float>(i)),
                dashes, 2,
                m_antStrokeStyles[i].GetAddressOf());
        }
    }
    return true;
}

bool CanvasView::EnsureRulerTextFormat()
{
    if (m_rulerTextFormat)
    {
        return true;
    }
    if (!EnsureDeviceIndependentResources())
    {
        return false;
    }
    const float fontSize = LayoutMetrics::ScaleDipF(10.0f, m_dpi);
    const HRESULT hr = m_dwriteFactory->CreateTextFormat(
        L"Consolas",
        nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        fontSize,
        L"en-us",
        m_rulerTextFormat.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }
    m_rulerTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

bool CanvasView::EnsureProgressTextFormat()
{
    if (m_progressTextFormat)
    {
        return true;
    }
    if (!EnsureDeviceIndependentResources())
    {
        return false;
    }
    const float fontSize = LayoutMetrics::ScaleDipF(11.0f, m_dpi);
    const HRESULT hr = m_dwriteFactory->CreateTextFormat(
        L"Consolas",
        nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        fontSize,
        L"en-us",
        m_progressTextFormat.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }
    m_progressTextFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_progressTextFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_progressTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

bool CanvasView::EnsureDeviceResources()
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

        const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
            D2D1::HwndRenderTargetProperties(m_hWnd, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_IMMEDIATELY);

        const HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(
            rtProps,
            hwndProps,
            m_renderTarget.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
        m_renderTarget->SetDpi(96.0f, 96.0f);
        m_solidBrush.Reset();
        m_canvasBitmap.Reset();
        m_floatingBitmap.Reset();
        m_cachedFloatingVersion = 0;
        m_grabCutOverlayBitmap.Reset();
        m_grabCutBitmapW = 0;
        m_grabCutBitmapH = 0;
        m_grabCutOverlayFullDirty = true;
        m_checkerBitmap.Reset();
        m_checkerBrush.Reset();
        m_checkerDirty = true;
        m_needFullUpload = true;
    }

    if (!m_solidBrush)
    {
        const HRESULT hr = m_renderTarget->CreateSolidColorBrush(
            D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f),
            m_solidBrush.GetAddressOf());
        if (FAILED(hr))
        {
            return false;
        }
    }
    return true;
}

void CanvasView::DiscardDeviceResources()
{
    m_checkerBrush.Reset();
    m_checkerBitmap.Reset();
    m_grabCutOverlayBitmap.Reset();
    m_grabCutBitmapW = 0;
    m_grabCutBitmapH = 0;
    m_grabCutOverlayFullDirty = true;
    m_floatingBitmap.Reset();
    m_cachedFloatingVersion = 0;
    m_hasLastPresentTime = false;
    m_canvasBitmap.Reset();
    m_solidBrush.Reset();
    m_renderTarget.Reset();
    m_checkerDirty = true;
    m_needFullUpload = true;
}

bool CanvasView::EnsureCheckerBrush()
{
    if (!m_renderTarget)
    {
        return false;
    }
    if (!m_checkerDirty && m_checkerBrush)
    {
        return true;
    }

    const int cell = (std::max)(4, LayoutMetrics::ScaleDip(8, m_dpi));
    const int tile = cell * 2;
    std::vector<uint8_t> pixels(static_cast<size_t>(tile) * static_cast<size_t>(tile) * 4ULL, 0);

    const ThemePalette& pal = m_theme.Palette();
    const uint32_t lightBgra = Theme::ToColorBGRA(pal.checkerLight, 255);
    const uint32_t darkBgra = Theme::ToColorBGRA(pal.checkerDark, 255);

    for (int y = 0; y < tile; ++y)
    {
        for (int x = 0; x < tile; ++x)
        {
            const bool isLight = ((x < cell) == (y < cell));
            const uint32_t c = isLight ? lightBgra : darkBgra;
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(tile) + static_cast<size_t>(x)) * 4ULL;
            pixels[idx + 0] = static_cast<uint8_t>(c & 0xFFu);
            pixels[idx + 1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
            pixels[idx + 2] = static_cast<uint8_t>((c >> 16) & 0xFFu);
            pixels[idx + 3] = 255;
        }
    }

    m_checkerBitmap.Reset();
    m_checkerBrush.Reset();

    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);

    HRESULT hr = m_renderTarget->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(tile), static_cast<UINT32>(tile)),
        pixels.data(),
        static_cast<UINT32>(tile * 4),
        bmpProps,
        m_checkerBitmap.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }

    const D2D1_BITMAP_BRUSH_PROPERTIES brushProps = D2D1::BitmapBrushProperties(
        D2D1_EXTEND_MODE_WRAP,
        D2D1_EXTEND_MODE_WRAP,
        D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);

    hr = m_renderTarget->CreateBitmapBrush(
        m_checkerBitmap.Get(),
        brushProps,
        m_checkerBrush.GetAddressOf());
    if (FAILED(hr))
    {
        return false;
    }

    m_checkerDirty = false;
    return true;
}

void CanvasView::SyncCanvasBitmap()
{
    if (!m_renderTarget || !m_doc)
    {
        return;
    }
    const int32_t docW = m_doc->Width();
    const int32_t docH = m_doc->Height();
    if (docW <= 0 || docH <= 0)
    {
        m_canvasBitmap.Reset();
        m_bitmapDocW = 0;
        m_bitmapDocH = 0;
        return;
    }

    if (!m_canvasBitmap || m_bitmapDocW != docW || m_bitmapDocH != docH)
    {
        m_canvasBitmap.Reset();
        const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f,
            96.0f);

        const HRESULT hr = m_renderTarget->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(docW), static_cast<UINT32>(docH)),
            nullptr,
            0,
            bmpProps,
            m_canvasBitmap.GetAddressOf());
        if (FAILED(hr))
        {
            return;
        }
        m_bitmapDocW = docW;
        m_bitmapDocH = docH;
        m_needFullUpload = true;
    }

    if (m_needFullUpload)
    {
        m_doc->Composite(std::nullopt);
        const uint8_t* data = m_doc->PremultipliedCompositeData();
        if (data)
        {
            m_canvasBitmap->CopyFromMemory(nullptr, data, static_cast<UINT32>(docW * 4));
        }
        m_needFullUpload = false;
        m_pendingDirtyDocRect = core::RectI{};
    }
    else if (!m_pendingDirtyDocRect.IsEmpty())
    {
        const core::RectI full{ 0, 0, docW, docH };
        const core::RectI clipped = m_pendingDirtyDocRect.Intersect(full);
        if (!clipped.IsEmpty())
        {
            m_doc->Composite(clipped);
            const uint8_t* base = m_doc->PremultipliedCompositeData();
            if (base)
            {
                const uint8_t* srcPtr = base +
                    (static_cast<size_t>(clipped.y) * static_cast<size_t>(docW) + static_cast<size_t>(clipped.x)) * 4ULL;
                const D2D1_RECT_U d2dRect = D2D1::RectU(
                    static_cast<UINT32>(clipped.x),
                    static_cast<UINT32>(clipped.y),
                    static_cast<UINT32>(clipped.Right()),
                    static_cast<UINT32>(clipped.Bottom()));
                m_canvasBitmap->CopyFromMemory(&d2dRect, srcPtr, static_cast<UINT32>(docW * 4));
            }
        }
        m_pendingDirtyDocRect = core::RectI{};
    }
}

void CanvasView::RenderScene(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    SyncCanvasBitmap();
    SyncGrabCutOverlayBitmap();
    EnsureCheckerBrush();
    EnsureRulerTextFormat();
    EnsureProgressTextFormat();

    const ThemePalette& pal = m_theme.Palette();
    const int rulerPx = RulerThicknessPx();

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.workspaceBg));

    const D2D1_RECT_F viewportClip = D2D1::RectF(
        static_cast<float>(rulerPx),
        static_cast<float>(rulerPx),
        static_cast<float>(clientW),
        static_cast<float>(clientH));
    m_renderTarget->PushAxisAlignedClip(viewportClip, D2D1_ANTIALIAS_MODE_ALIASED);

    DrawCheckerboardAndCanvas(clientW, clientH, rulerPx);
    DrawGridlines(clientW, clientH, rulerPx);
    DrawGrabCutOverlay();
    DrawToolOverlay();
    DrawSelectionMarchingAnts(clientW, clientH, rulerPx);
    DrawGrabCutProgressRing(clientW, clientH, rulerPx);

    m_renderTarget->PopAxisAlignedClip();

    if (m_showRulers && rulerPx > 0)
    {
        DrawRulers(clientW, clientH, rulerPx);
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

void CanvasView::DrawCheckerboardAndCanvas(int /*clientW*/, int /*clientH*/, int /*rulerPx*/)
{
    if (!m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }

    const core::PointF topLeft = DocToScreen(core::PointF{ 0.0f, 0.0f });
    const core::PointF bottomRight = DocToScreen(core::PointF{
        static_cast<float>(m_doc->Width()),
        static_cast<float>(m_doc->Height()) });
    const D2D1_RECT_F destRect = D2D1::RectF(topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);

    if (m_checkerBrush)
    {
        m_checkerBrush->SetTransform(D2D1::Matrix3x2F::Translation(topLeft.x, topLeft.y));
        m_renderTarget->FillRectangle(destRect, m_checkerBrush.Get());
    }

    if (m_canvasBitmap)
    {
        const D2D1_BITMAP_INTERPOLATION_MODE interp = (m_zoom >= 2.0f)
            ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
        m_renderTarget->DrawBitmap(m_canvasBitmap.Get(), destRect, 1.0f, interp);
    }

    const ThemePalette& pal = m_theme.Palette();
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    const D2D1_RECT_F borderRect = D2D1::RectF(
        std::floor(destRect.left) - 0.5f,
        std::floor(destRect.top) - 0.5f,
        std::ceil(destRect.right) + 0.5f,
        std::ceil(destRect.bottom) + 0.5f);
    m_renderTarget->DrawRectangle(borderRect, m_solidBrush.Get(), 1.0f);
}

void CanvasView::DrawGridlines(int clientW, int clientH, int rulerPx)
{
    if (!m_doc || m_doc->Width() <= 0 || m_doc->Height() <= 0)
    {
        return;
    }

    const bool drawPixelGrid = (m_zoom >= 4.0f) || (m_showGridlines && m_zoom >= 2.0f);
    const bool drawCoarseGrid = m_showGridlines && !drawPixelGrid;
    if (!drawPixelGrid && !drawCoarseGrid)
    {
        return;
    }

    int step = 1;
    if (drawCoarseGrid)
    {
        if (10.0f * m_zoom >= 8.0f) step = 10;
        else if (50.0f * m_zoom >= 8.0f) step = 50;
        else step = 100;
    }

    const core::PointF viewDocTL = ScreenToDoc(core::PointF{ static_cast<float>(rulerPx), static_cast<float>(rulerPx) });
    const core::PointF viewDocBR = ScreenToDoc(core::PointF{ static_cast<float>(clientW), static_cast<float>(clientH) });

    const int32_t minX = (std::max)(0, static_cast<int32_t>(std::floor(viewDocTL.x)));
    const int32_t maxX = (std::min)(m_doc->Width(), static_cast<int32_t>(std::ceil(viewDocBR.x)));
    const int32_t minY = (std::max)(0, static_cast<int32_t>(std::floor(viewDocTL.y)));
    const int32_t maxY = (std::min)(m_doc->Height(), static_cast<int32_t>(std::ceil(viewDocBR.y)));

    if (minX >= maxX || minY >= maxY)
    {
        return;
    }

    const core::PointF canvasTL = DocToScreen(core::PointF{ 0.0f, 0.0f });
    const core::PointF canvasBR = DocToScreen(core::PointF{
        static_cast<float>(m_doc->Width()),
        static_cast<float>(m_doc->Height()) });

    const float lineLeft = (std::max)(static_cast<float>(rulerPx), canvasTL.x);
    const float lineRight = (std::min)(static_cast<float>(clientW), canvasBR.x);
    const float lineTop = (std::max)(static_cast<float>(rulerPx), canvasTL.y);
    const float lineBottom = (std::min)(static_cast<float>(clientH), canvasBR.y);

    const ThemePalette& pal = m_theme.Palette();
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.textSecondary, 0.28f));

    const int32_t startX = ((minX + step - 1) / step) * step;
    for (int32_t x = startX; x <= maxX; x += step)
    {
        if (x == 0 || x == m_doc->Width()) continue;
        const float sx = std::floor(DocToScreen(core::PointF{ static_cast<float>(x), 0.0f }).x) + 0.5f;
        m_renderTarget->DrawLine(D2D1::Point2F(sx, lineTop), D2D1::Point2F(sx, lineBottom), m_solidBrush.Get(), 1.0f);
    }

    const int32_t startY = ((minY + step - 1) / step) * step;
    for (int32_t y = startY; y <= maxY; y += step)
    {
        if (y == 0 || y == m_doc->Height()) continue;
        const float sy = std::floor(DocToScreen(core::PointF{ 0.0f, static_cast<float>(y) }).y) + 0.5f;
        m_renderTarget->DrawLine(D2D1::Point2F(lineLeft, sy), D2D1::Point2F(lineRight, sy), m_solidBrush.Get(), 1.0f);
    }
}

void CanvasView::FramePacePresent(bool checkMoveQueue)
{
    if (!GetSafeHwnd())
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const bool elapsed = !m_hasLastPresentTime ||
        (std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastPresentTime).count() >= 8);
    bool queueEmpty = false;
    if (!elapsed && checkMoveQueue)
    {
        MSG peekMsg{};
        queueEmpty = (::PeekMessageW(&peekMsg, m_hWnd, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE) == FALSE);
    }
    if (elapsed || queueEmpty)
    {
        m_lastPresentTime = now;
        m_hasLastPresentTime = true;
        UpdateWindow();
    }
}

void CanvasView::DrawSelectionMarchingAnts(int clientW, int clientH, int rulerPx)
{
    if (!m_doc || !m_doc->Selection().HasSelection() || m_marchingSegments.empty())
    {
        return;
    }

    const core::PointF viewDocTL = ScreenToDoc(core::PointF{ static_cast<float>(rulerPx), static_cast<float>(rulerPx) });
    const core::PointF viewDocBR = ScreenToDoc(core::PointF{ static_cast<float>(clientW), static_cast<float>(clientH) });
    const float pad = 2.0f / (std::max)(kMinZoom, m_zoom);
    const float minDocX = viewDocTL.x - pad;
    const float minDocY = viewDocTL.y - pad;
    const float maxDocX = viewDocBR.x + pad;
    const float maxDocY = viewDocBR.y + pad;

    ID2D1StrokeStyle* dashStyle = m_antStrokeStyles[m_antPhase].Get();
    for (const core::SelectionMask::EdgeSegment& seg : m_marchingSegments)
    {
        const float sx0 = static_cast<float>((std::min)(seg.x1, seg.x2));
        const float sx1 = static_cast<float>((std::max)(seg.x1, seg.x2));
        const float sy0 = static_cast<float>((std::min)(seg.y1, seg.y2));
        const float sy1 = static_cast<float>((std::max)(seg.y1, seg.y2));
        if (sx1 < minDocX || sx0 > maxDocX || sy1 < minDocY || sy0 > maxDocY)
        {
            continue;
        }

        const core::PointF p1 = DocToScreen(core::PointF{ static_cast<float>(seg.x1), static_cast<float>(seg.y1) });
        const core::PointF p2 = DocToScreen(core::PointF{ static_cast<float>(seg.x2), static_cast<float>(seg.y2) });
        const D2D1_POINT_2F d1 = D2D1::Point2F(std::floor(p1.x) + 0.5f, std::floor(p1.y) + 0.5f);
        const D2D1_POINT_2F d2 = D2D1::Point2F(std::floor(p2.x) + 0.5f, std::floor(p2.y) + 0.5f);

        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.9f));
        m_renderTarget->DrawLine(d1, d2, m_solidBrush.Get(), 1.0f);

        m_solidBrush->SetColor(D2D1::ColorF(0.05f, 0.07f, 0.12f, 0.95f));
        m_renderTarget->DrawLine(d1, d2, m_solidBrush.Get(), 1.0f, dashStyle);
    }
}

void CanvasView::DrawToolOverlay()
{
    const tools::ITool* tool = ActiveTool();
    if (!tool)
    {
        return;
    }

    tools::OverlayDrawList overlay;
    tool->BuildOverlay(overlay);

    // Floating selection preview bitmap (cached by SelectTool::FloatingVersion)
    if (overlay.floatingRect.has_value() && overlay.floatingPreview && overlay.floatingPreview->IsValid())
    {
        const core::PixelBuffer& fb = *overlay.floatingPreview;
        const int32_t fw = fb.Width();
        const int32_t fh = fb.Height();
        const uint64_t floatVer = m_selectTool.FloatingVersion();
        const bool needRebuild = !m_floatingBitmap ||
            m_cachedFloatingVersion != floatVer ||
            static_cast<int32_t>(m_floatingBitmap->GetPixelSize().width) != fw ||
            static_cast<int32_t>(m_floatingBitmap->GetPixelSize().height) != fh;

        if (needRebuild)
        {
            const size_t needed = static_cast<size_t>(fw) * static_cast<size_t>(fh) * 4ULL;
            m_floatingPremulScratch.resize(needed);
            fb.ConvertToPremultiplied(core::RectI{ 0, 0, fw, fh }, m_floatingPremulScratch.data(), fw * 4);

            m_floatingBitmap.Reset();
            const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            if (SUCCEEDED(m_renderTarget->CreateBitmap(
                D2D1::SizeU(static_cast<UINT32>(fw), static_cast<UINT32>(fh)),
                m_floatingPremulScratch.data(),
                static_cast<UINT32>(fw * 4),
                bmpProps,
                m_floatingBitmap.GetAddressOf())) && m_floatingBitmap)
            {
                m_cachedFloatingVersion = floatVer;
            }
            else
            {
                m_cachedFloatingVersion = 0;
            }
        }

        if (m_floatingBitmap)
        {
            const core::PointF tl = DocToScreen(core::PointF{
                static_cast<float>(overlay.floatingRect->x),
                static_cast<float>(overlay.floatingRect->y) });
            const core::PointF br = DocToScreen(core::PointF{
                static_cast<float>(overlay.floatingRect->Right()),
                static_cast<float>(overlay.floatingRect->Bottom()) });
            const D2D1_BITMAP_INTERPOLATION_MODE interp = (m_zoom >= 2.0f)
                ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
            m_renderTarget->DrawBitmap(
                m_floatingBitmap.Get(),
                D2D1::RectF(tl.x, tl.y, br.x, br.y),
                1.0f,
                interp);
        }
    }

    // Rects
    for (const auto& rb : overlay.rects)
    {
        const core::PointF tl = DocToScreen(core::PointF{ static_cast<float>(rb.rect.x), static_cast<float>(rb.rect.y) });
        const core::PointF br = DocToScreen(core::PointF{ static_cast<float>(rb.rect.Right()), static_cast<float>(rb.rect.Bottom()) });
        const D2D1_RECT_F dr = D2D1::RectF(tl.x, tl.y, br.x, br.y);
        const float sw = (std::max)(1.0f, rb.strokeWidth * m_zoom);
        const float rad = rb.radius * m_zoom;
        ID2D1StrokeStyle* st = rb.dashed ? m_dashedStrokeStyle.Get() : nullptr;

        if (rb.fill.a > 0)
        {
            m_solidBrush->SetColor(ToD2D(rb.fill));
            if (rad > 0.0f)
                m_renderTarget->FillRoundedRectangle(D2D1::RoundedRect(dr, rad, rad), m_solidBrush.Get());
            else
                m_renderTarget->FillRectangle(dr, m_solidBrush.Get());
        }
        if (rb.stroke.a > 0)
        {
            m_solidBrush->SetColor(ToD2D(rb.stroke));
            if (rad > 0.0f)
                m_renderTarget->DrawRoundedRectangle(D2D1::RoundedRect(dr, rad, rad), m_solidBrush.Get(), sw, st);
            else
                m_renderTarget->DrawRectangle(dr, m_solidBrush.Get(), sw, st);
        }
    }

    // Ellipses
    for (const auto& eb : overlay.ellipses)
    {
        const core::PointF sc = DocToScreen(eb.center);
        const D2D1_ELLIPSE de = D2D1::Ellipse(D2D1::Point2F(sc.x, sc.y), eb.rx * m_zoom, eb.ry * m_zoom);
        const float sw = (std::max)(1.0f, eb.strokeWidth * m_zoom);
        if (eb.fill.a > 0)
        {
            m_solidBrush->SetColor(ToD2D(eb.fill));
            m_renderTarget->FillEllipse(de, m_solidBrush.Get());
        }
        if (eb.stroke.a > 0)
        {
            m_solidBrush->SetColor(ToD2D(eb.stroke));
            m_renderTarget->DrawEllipse(de, m_solidBrush.Get(), sw);
        }
    }

    // Lines
    for (const auto& ls : overlay.lines)
    {
        const core::PointF p1 = DocToScreen(ls.p1);
        const core::PointF p2 = DocToScreen(ls.p2);
        const float sw = (std::max)(1.0f, ls.width * m_zoom);
        ID2D1StrokeStyle* st = ls.dashed ? m_dashedStrokeStyle.Get() : nullptr;
        m_solidBrush->SetColor(ToD2D(ls.color));
        m_renderTarget->DrawLine(D2D1::Point2F(p1.x, p1.y), D2D1::Point2F(p2.x, p2.y), m_solidBrush.Get(), sw, st);
    }

    // Polygons / Polylines
    for (const auto& pp : overlay.polys)
    {
        if (pp.points.size() < 2)
        {
            continue;
        }
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> pathGeom;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(pathGeom.GetAddressOf())) && pathGeom)
        {
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(pathGeom->Open(sink.GetAddressOf())) && sink)
            {
                const core::PointF p0 = DocToScreen(pp.points[0]);
                sink->BeginFigure(D2D1::Point2F(p0.x, p0.y), pp.fill.a > 0 ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
                for (size_t i = 1; i < pp.points.size(); ++i)
                {
                    const core::PointF pi = DocToScreen(pp.points[i]);
                    sink->AddLine(D2D1::Point2F(pi.x, pi.y));
                }
                sink->EndFigure(pp.closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
                sink->Close();

                if (pp.fill.a > 0 && pp.closed)
                {
                    m_solidBrush->SetColor(ToD2D(pp.fill));
                    m_renderTarget->FillGeometry(pathGeom.Get(), m_solidBrush.Get());
                }
                if (pp.stroke.a > 0)
                {
                    const float sw = (std::max)(1.0f, pp.strokeWidth * m_zoom);
                    ID2D1StrokeStyle* st = pp.dashed ? m_dashedStrokeStyle.Get() : nullptr;
                    m_solidBrush->SetColor(ToD2D(pp.stroke));
                    m_renderTarget->DrawGeometry(pathGeom.Get(), m_solidBrush.Get(), sw, st);
                }
            }
        }
    }

    // Cursor ring
    if (overlay.cursor.visible && !m_panning && !m_spaceDown)
    {
        const core::PointF sc = DocToScreen(overlay.cursor.center);
        const float r = (std::max)(2.0f, overlay.cursor.radius * m_zoom);
        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.85f));
        m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sc.x, sc.y), r + 0.75f, r + 0.75f), m_solidBrush.Get(), 1.0f);
        m_solidBrush->SetColor(ToD2D(overlay.cursor.color));
        m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sc.x, sc.y), r, r), m_solidBrush.Get(), 1.0f);
    }
}

void CanvasView::DrawRulers(int clientW, int clientH, int rulerPx)
{
    const ThemePalette& pal = m_theme.Palette();
    const float fRuler = static_cast<float>(rulerPx);
    const float fW = static_cast<float>(clientW);
    const float fH = static_cast<float>(clientH);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.panelSurface));
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, 0.0f, fW, fRuler), m_solidBrush.Get());
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, fRuler, fRuler, fH), m_solidBrush.Get());

    const int step = ChooseRulerStep(m_zoom, dpiScale);
    const int subDiv = (step >= 10) ? 5 : 2;
    const float subStep = static_cast<float>(step) / static_cast<float>(subDiv);

    const core::PointF docTL = ScreenToDoc(core::PointF{ fRuler, fRuler });
    const core::PointF docBR = ScreenToDoc(core::PointF{ fW, fH });

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.textSecondary));

    {
        m_renderTarget->PushAxisAlignedClip(D2D1::RectF(fRuler, 0.0f, fW, fRuler), D2D1_ANTIALIAS_MODE_ALIASED);
        const int firstMajor = static_cast<int>(std::floor(docTL.x / static_cast<float>(step))) * step;
        const int lastMajor = static_cast<int>(std::ceil(docBR.x / static_cast<float>(step))) * step;
        for (int maj = firstMajor; maj <= lastMajor; maj += step)
        {
            const float sx = std::floor(DocToScreen(core::PointF{ static_cast<float>(maj), 0.0f }).x) + 0.5f;
            m_renderTarget->DrawLine(D2D1::Point2F(sx, fRuler * 0.40f), D2D1::Point2F(sx, fRuler), m_solidBrush.Get(), 1.0f);

            if (m_rulerTextFormat)
            {
                wchar_t label[32]{};
                std::swprintf(label, 32, L"%d", maj);
                const D2D1_RECT_F textRc = D2D1::RectF(
                    sx + 3.0f * dpiScale,
                    1.0f * dpiScale,
                    sx + 54.0f * dpiScale,
                    fRuler * 0.85f);
                m_renderTarget->DrawText(
                    label,
                    static_cast<UINT32>(wcslen(label)),
                    m_rulerTextFormat.Get(),
                    textRc,
                    m_solidBrush.Get());
            }

            for (int s = 1; s < subDiv; ++s)
            {
                const float subDoc = static_cast<float>(maj) + subStep * static_cast<float>(s);
                const float subSx = std::floor(DocToScreen(core::PointF{ subDoc, 0.0f }).x) + 0.5f;
                m_renderTarget->DrawLine(D2D1::Point2F(subSx, fRuler * 0.72f), D2D1::Point2F(subSx, fRuler), m_solidBrush.Get(), 1.0f);
            }
        }
        m_renderTarget->PopAxisAlignedClip();
    }

    {
        m_renderTarget->PushAxisAlignedClip(D2D1::RectF(0.0f, fRuler, fRuler, fH), D2D1_ANTIALIAS_MODE_ALIASED);
        const int firstMajor = static_cast<int>(std::floor(docTL.y / static_cast<float>(step))) * step;
        const int lastMajor = static_cast<int>(std::ceil(docBR.y / static_cast<float>(step))) * step;
        for (int maj = firstMajor; maj <= lastMajor; maj += step)
        {
            const float sy = std::floor(DocToScreen(core::PointF{ 0.0f, static_cast<float>(maj) }).y) + 0.5f;
            m_renderTarget->DrawLine(D2D1::Point2F(fRuler * 0.40f, sy), D2D1::Point2F(fRuler, sy), m_solidBrush.Get(), 1.0f);

            if (m_rulerTextFormat)
            {
                wchar_t label[32]{};
                std::swprintf(label, 32, L"%d", maj);
                const float anchorX = 1.0f * dpiScale;
                m_renderTarget->SetTransform(D2D1::Matrix3x2F::Rotation(-90.0f, D2D1::Point2F(anchorX, sy)));
                const D2D1_RECT_F textRc = D2D1::RectF(
                    anchorX - 54.0f * dpiScale,
                    sy,
                    anchorX - 3.0f * dpiScale,
                    sy + fRuler * 0.85f);
                m_renderTarget->DrawText(
                    label,
                    static_cast<UINT32>(wcslen(label)),
                    m_rulerTextFormat.Get(),
                    textRc,
                    m_solidBrush.Get());
                m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
            }

            for (int s = 1; s < subDiv; ++s)
            {
                const float subDoc = static_cast<float>(maj) + subStep * static_cast<float>(s);
                const float subSy = std::floor(DocToScreen(core::PointF{ 0.0f, subDoc }).y) + 0.5f;
                m_renderTarget->DrawLine(D2D1::Point2F(fRuler * 0.72f, subSy), D2D1::Point2F(fRuler, subSy), m_solidBrush.Get(), 1.0f);
            }
        }
        m_renderTarget->PopAxisAlignedClip();
    }

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.panelSurface));
    m_renderTarget->FillRectangle(D2D1::RectF(0.0f, 0.0f, fRuler, fRuler), m_solidBrush.Get());

    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    const float borderPos = fRuler - 0.5f;
    m_renderTarget->DrawLine(D2D1::Point2F(0.0f, borderPos), D2D1::Point2F(fW, borderPos), m_solidBrush.Get(), 1.0f);
    m_renderTarget->DrawLine(D2D1::Point2F(borderPos, 0.0f), D2D1::Point2F(borderPos, fH), m_solidBrush.Get(), 1.0f);
}

void CanvasView::BeginPan(CPoint pt)
{
    m_panning = true;
    m_panLastPt = pt;
    SetCapture();
    ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
}

void CanvasView::UpdatePan(CPoint pt)
{
    const int dx = pt.x - m_panLastPt.x;
    const int dy = pt.y - m_panLastPt.y;
    m_panLastPt = pt;
    if (dx != 0 || dy != 0)
    {
        m_panX += static_cast<float>(dx);
        m_panY += static_cast<float>(dy);
        if (m_textEdit.GetSafeHwnd())
        {
            PositionInlineTextEdit();
        }
        Invalidate(FALSE);
    }
}

void CanvasView::EndPan()
{
    m_panning = false;
    if (::GetCapture() == m_hWnd)
    {
        ::ReleaseCapture();
    }
    ::SetCursor(::LoadCursor(nullptr, IDC_CROSS));
}

void CanvasView::PaintGrabCutDab(float docX, float docY, bool erase, core::RectI& outDirty)
{
    if (!m_grabCutTrimapPtr || m_grabCutBufW <= 0 || m_grabCutBufH <= 0)
    {
        return;
    }
    const size_t expected = static_cast<size_t>(m_grabCutBufW) * static_cast<size_t>(m_grabCutBufH);
    if (m_grabCutTrimapPtr->size() != expected)
    {
        return;
    }

    const float radius = static_cast<float>(m_grabCutMarkerSize) * 0.5f;
    const float r2 = radius * radius;
    const int32_t xMin = (std::max)(0, static_cast<int32_t>(std::floor(docX - radius)));
    const int32_t xMax = (std::min)(m_grabCutBufW - 1, static_cast<int32_t>(std::ceil(docX + radius)));
    const int32_t yMin = (std::max)(0, static_cast<int32_t>(std::floor(docY - radius)));
    const int32_t yMax = (std::min)(m_grabCutBufH - 1, static_cast<int32_t>(std::ceil(docY + radius)));
    if (xMin > xMax || yMin > yMax)
    {
        return;
    }

    const vision::TrimapLabel label = erase
        ? vision::TrimapLabel::GC_PR_BGD
        : (m_grabCutIsFg ? vision::TrimapLabel::GC_FGD : vision::TrimapLabel::GC_BGD);

    for (int32_t y = yMin; y <= yMax; ++y)
    {
        const float dy = (static_cast<float>(y) + 0.5f) - docY;
        vision::TrimapLabel* row = m_grabCutTrimapPtr->data() + static_cast<size_t>(y) * static_cast<size_t>(m_grabCutBufW);
        for (int32_t x = xMin; x <= xMax; ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) - docX;
            if (dx * dx + dy * dy <= r2)
            {
                row[x] = label;
            }
        }
    }

    const core::RectI dabRc{ xMin, yMin, xMax - xMin + 1, yMax - yMin + 1 };
    outDirty = outDirty.Union(dabRc);
}

void CanvasView::PaintGrabCutStrokeSegment(core::PointF fromDoc, core::PointF toDoc, bool erase)
{
    const float dx = toDoc.x - fromDoc.x;
    const float dy = toDoc.y - fromDoc.y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    const float step = (std::max)(1.0f, static_cast<float>(m_grabCutMarkerSize) * 0.25f);
    const int steps = (std::max)(1, static_cast<int>(std::ceil(dist / step)));

    core::RectI dirty{};
    for (int i = 0; i <= steps; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        PaintGrabCutDab(fromDoc.x + dx * t, fromDoc.y + dy * t, erase, dirty);
    }
    if (!dirty.IsEmpty())
    {
        InvalidateGrabCutOverlay(dirty);
    }
}

void CanvasView::SyncGrabCutOverlayBitmap()
{
    if (!m_renderTarget || !m_doc)
    {
        return;
    }
    const int32_t docW = m_doc->Width();
    const int32_t docH = m_doc->Height();
    if (docW <= 0 || docH <= 0 || m_grabCutBufW != docW || m_grabCutBufH != docH)
    {
        m_grabCutOverlayBitmap.Reset();
        m_grabCutBitmapW = 0;
        m_grabCutBitmapH = 0;
        return;
    }

    const size_t total = static_cast<size_t>(docW) * static_cast<size_t>(docH);
    const bool hasAlpha = (m_grabCutAlphaPtr != nullptr && m_grabCutAlphaPtr->size() == total);
    const bool hasTrimapBuf = (m_grabCutTrimapPtr != nullptr && m_grabCutTrimapPtr->size() == total);

    bool hasAnyContent = hasAlpha;
    if (!hasAnyContent && hasTrimapBuf)
    {
        if (!m_grabCutOverlayDirtyRect.IsEmpty() && m_grabCutOverlayBitmap)
        {
            hasAnyContent = true;
        }
        else if (m_grabCutOverlayFullDirty)
        {
            for (size_t i = 0; i < total; ++i)
            {
                const vision::TrimapLabel lbl = (*m_grabCutTrimapPtr)[i];
                if (lbl == vision::TrimapLabel::GC_FGD || lbl == vision::TrimapLabel::GC_BGD)
                {
                    hasAnyContent = true;
                    break;
                }
            }
        }
        else if (m_grabCutOverlayBitmap)
        {
            hasAnyContent = true;
        }
    }

    if (!hasAnyContent)
    {
        m_grabCutOverlayBitmap.Reset();
        m_grabCutBitmapW = 0;
        m_grabCutBitmapH = 0;
        m_grabCutOverlayFullDirty = false;
        m_grabCutOverlayDirtyRect = core::RectI{};
        return;
    }

    if (!m_grabCutOverlayBitmap || m_grabCutBitmapW != docW || m_grabCutBitmapH != docH)
    {
        m_grabCutOverlayBitmap.Reset();
        const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f,
            96.0f);
        if (FAILED(m_renderTarget->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(docW), static_cast<UINT32>(docH)),
            nullptr,
            0,
            bmpProps,
            m_grabCutOverlayBitmap.GetAddressOf())) || !m_grabCutOverlayBitmap)
        {
            return;
        }
        m_grabCutBitmapW = docW;
        m_grabCutBitmapH = docH;
        m_grabCutOverlayFullDirty = true;
    }

    core::RectI updateRc{};
    if (m_grabCutOverlayFullDirty)
    {
        updateRc = core::RectI{ 0, 0, docW, docH };
    }
    else if (!m_grabCutOverlayDirtyRect.IsEmpty())
    {
        updateRc = m_grabCutOverlayDirtyRect.Intersect(core::RectI{ 0, 0, docW, docH });
    }
    else
    {
        return;
    }

    if (updateRc.IsEmpty())
    {
        m_grabCutOverlayFullDirty = false;
        m_grabCutOverlayDirtyRect = core::RectI{};
        return;
    }

    m_grabCutPremulScratch.resize(static_cast<size_t>(updateRc.w) * static_cast<size_t>(updateRc.h) * 4ULL);
    for (int32_t ry = 0; ry < updateRc.h; ++ry)
    {
        const int32_t y = updateRc.y + ry;
        uint8_t* dstRow = m_grabCutPremulScratch.data() + static_cast<size_t>(ry) * static_cast<size_t>(updateRc.w) * 4ULL;
        for (int32_t rx = 0; rx < updateRc.w; ++rx)
        {
            const int32_t x = updateRc.x + rx;
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(docW) + static_cast<size_t>(x);

            uint32_t outR = 0;
            uint32_t outG = 0;
            uint32_t outB = 0;
            uint32_t outA = 0;

            if (hasAlpha)
            {
                const uint8_t fgAlpha = (*m_grabCutAlphaPtr)[idx];
                if (fgAlpha < 255)
                {
                    const uint32_t bgStrength = 255U - static_cast<uint32_t>(fgAlpha);
                    outR = 18;
                    outG = 22;
                    outB = 28;
                    outA = (bgStrength * 158U + 127U) / 255U;
                }

                bool isBoundary = (fgAlpha > 8 && fgAlpha < 247);
                if (!isBoundary)
                {
                    const bool fg = (fgAlpha >= 128);
                    if ((x > 0 && (((*m_grabCutAlphaPtr)[idx - 1ULL] >= 128) != fg)) ||
                        (x + 1 < docW && (((*m_grabCutAlphaPtr)[idx + 1ULL] >= 128) != fg)) ||
                        (y > 0 && (((*m_grabCutAlphaPtr)[idx - static_cast<size_t>(docW)] >= 128) != fg)) ||
                        (y + 1 < docH && (((*m_grabCutAlphaPtr)[idx + static_cast<size_t>(docW)] >= 128) != fg)))
                    {
                        isBoundary = true;
                    }
                }
                if (isBoundary)
                {
                    constexpr float cA = 0.55f;
                    const float dA = static_cast<float>(outA) / 255.0f;
                    const float fA = cA + dA * (1.0f - cA);
                    if (fA > 0.0f)
                    {
                        outR = static_cast<uint32_t>((37.0f * cA + static_cast<float>(outR) * dA * (1.0f - cA)) / fA + 0.5f);
                        outG = static_cast<uint32_t>((99.0f * cA + static_cast<float>(outG) * dA * (1.0f - cA)) / fA + 0.5f);
                        outB = static_cast<uint32_t>((235.0f * cA + static_cast<float>(outB) * dA * (1.0f - cA)) / fA + 0.5f);
                        outA = static_cast<uint32_t>(fA * 255.0f + 0.5f);
                    }
                }
            }

            if (hasTrimapBuf)
            {
                const vision::TrimapLabel lbl = (*m_grabCutTrimapPtr)[idx];
                if (lbl == vision::TrimapLabel::GC_FGD || lbl == vision::TrimapLabel::GC_BGD)
                {
                    const float mR = (lbl == vision::TrimapLabel::GC_FGD) ? 22.0f : 220.0f;
                    const float mG = (lbl == vision::TrimapLabel::GC_FGD) ? 163.0f : 38.0f;
                    const float mB = (lbl == vision::TrimapLabel::GC_FGD) ? 74.0f : 38.0f;
                    constexpr float mA = 0.48f;
                    const float dA = static_cast<float>(outA) / 255.0f;
                    const float fA = mA + dA * (1.0f - mA);
                    if (fA > 0.0f)
                    {
                        outR = static_cast<uint32_t>((mR * mA + static_cast<float>(outR) * dA * (1.0f - mA)) / fA + 0.5f);
                        outG = static_cast<uint32_t>((mG * mA + static_cast<float>(outG) * dA * (1.0f - mA)) / fA + 0.5f);
                        outB = static_cast<uint32_t>((mB * mA + static_cast<float>(outB) * dA * (1.0f - mA)) / fA + 0.5f);
                        outA = static_cast<uint32_t>(fA * 255.0f + 0.5f);
                    }
                }
            }

            const uint32_t a = (std::min)(255U, outA);
            uint8_t* dp = dstRow + static_cast<size_t>(rx) * 4ULL;
            dp[0] = static_cast<uint8_t>((outB * a + 127U) / 255U);
            dp[1] = static_cast<uint8_t>((outG * a + 127U) / 255U);
            dp[2] = static_cast<uint8_t>((outR * a + 127U) / 255U);
            dp[3] = static_cast<uint8_t>(a);
        }
    }

    const D2D1_RECT_U d2dRc = D2D1::RectU(
        static_cast<UINT32>(updateRc.x),
        static_cast<UINT32>(updateRc.y),
        static_cast<UINT32>(updateRc.Right()),
        static_cast<UINT32>(updateRc.Bottom()));
    m_grabCutOverlayBitmap->CopyFromMemory(
        &d2dRc,
        m_grabCutPremulScratch.data(),
        static_cast<UINT32>(updateRc.w * 4));

    m_grabCutOverlayFullDirty = false;
    m_grabCutOverlayDirtyRect = core::RectI{};
}

void CanvasView::DrawGrabCutOverlay()
{
    if (m_grabCutOverlayBitmap && m_doc && m_doc->Width() > 0 && m_doc->Height() > 0)
    {
        const core::PointF topLeft = DocToScreen(core::PointF{ 0.0f, 0.0f });
        const core::PointF bottomRight = DocToScreen(core::PointF{
            static_cast<float>(m_doc->Width()),
            static_cast<float>(m_doc->Height()) });
        const D2D1_RECT_F destRect = D2D1::RectF(topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);
        const D2D1_BITMAP_INTERPOLATION_MODE interp = (m_zoom >= 2.0f)
            ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
        m_renderTarget->DrawBitmap(m_grabCutOverlayBitmap.Get(), destRect, 1.0f, interp);
    }

    if (m_activeToolId == tools::ToolId::GrabCutMarker &&
        m_grabCutCursorVisible && !m_panning && !m_spaceDown && !m_grabCutBusy)
    {
        const core::PointF sc = DocToScreen(m_grabCutCursorDocPos);
        const float r = (std::max)(2.0f, (static_cast<float>(m_grabCutMarkerSize) * 0.5f) * m_zoom);
        const ThemePalette& pal = m_theme.Palette();
        const uint32_t markerRgb = m_grabCutIsFg ? pal.fgMarkerGreen : pal.bgMarkerRed;

        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.85f));
        m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sc.x, sc.y), r + 0.85f, r + 0.85f), m_solidBrush.Get(), 1.2f);
        m_solidBrush->SetColor(Theme::ToD2DColorF(markerRgb, 0.95f));
        m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sc.x, sc.y), r, r), m_solidBrush.Get(), 1.5f);
    }
}

void CanvasView::DrawGrabCutProgressRing(int clientW, int clientH, int rulerPx)
{
    if (!m_grabCutBusy)
    {
        return;
    }

    const ThemePalette& pal = m_theme.Palette();
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;
    const float cx = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, clientW - rulerPx)) * 0.5f;
    const float cy = static_cast<float>(rulerPx) + static_cast<float>((std::max)(0, clientH - rulerPx)) * 0.5f;

    const float outerR = 30.0f * dpiScale;
    const float ringR = 19.0f * dpiScale;
    const float strokeW = 3.5f * dpiScale;

    // Translucent backdrop disc
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface, 0.92f));
    m_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), outerR, outerR), m_solidBrush.Get());
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder, 0.95f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), outerR, outerR), m_solidBrush.Get(), 1.0f);

    // Track ring
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder, 0.75f));
    m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), m_solidBrush.Get(), strokeW);

    // Progress arc (0.0f .. 1.0f)
    const float clamped = (std::max)(0.04f, (std::min)(1.0f, m_grabCutProgress));
    m_solidBrush->SetColor(Theme::ToD2DColorF(pal.accentCobalt, 1.0f));
    if (clamped >= 0.999f)
    {
        m_renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), m_solidBrush.Get(), strokeW);
    }
    else
    {
        constexpr float kPi = 3.14159265358979323846f;
        const float startAngle = -kPi * 0.5f;
        const float endAngle = startAngle + clamped * 2.0f * kPi;
        const D2D1_POINT_2F startPt = D2D1::Point2F(cx + ringR * std::cos(startAngle), cy + ringR * std::sin(startAngle));
        const D2D1_POINT_2F endPt = D2D1::Point2F(cx + ringR * std::cos(endAngle), cy + ringR * std::sin(endAngle));

        Microsoft::WRL::ComPtr<ID2D1PathGeometry> pathGeom;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(pathGeom.GetAddressOf())) && pathGeom)
        {
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(pathGeom->Open(sink.GetAddressOf())) && sink)
            {
                sink->BeginFigure(startPt, D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(
                    endPt,
                    D2D1::SizeF(ringR, ringR),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    (clamped > 0.5f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();
                m_renderTarget->DrawGeometry(pathGeom.Get(), m_solidBrush.Get(), strokeW, m_progressArcStrokeStyle.Get());
            }
        }
    }

    if (m_progressTextFormat)
    {
        const int pct = static_cast<int>(std::lround((std::max)(0.0f, (std::min)(1.0f, m_grabCutProgress)) * 100.0f));
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%d%%", pct);
        const D2D1_RECT_F textRc = D2D1::RectF(cx - ringR, cy - ringR, cx + ringR, cy + ringR);
        m_solidBrush->SetColor(Theme::ToD2DColorF(pal.textPrimary));
        m_renderTarget->DrawText(buf, static_cast<UINT32>(wcslen(buf)), m_progressTextFormat.Get(), textRc, m_solidBrush.Get());
    }
}

} // namespace mypaint::ui
