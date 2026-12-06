#include "pch.h"
#include "LayerPanel.h"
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

Microsoft::WRL::ComPtr<ID2D1Bitmap> LoadTintedIcon(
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

} // namespace

BEGIN_MESSAGE_MAP(LayerPanel, CWnd)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSEWHEEL()
    ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()

LayerPanel::~LayerPanel()
{
    DiscardDeviceResources();
}

BOOL LayerPanel::CreatePanel(CWnd* pParent, const RECT& rect, UINT nID)
{
    const CString wndClass = AfxRegisterWndClass(
        CS_HREDRAW | CS_VREDRAW,
        ::LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr);
    return CWnd::Create(
        wndClass,
        L"LayerPanel",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        rect,
        pParent,
        nID);
}

void LayerPanel::BindDocument(core::Document* doc, core::HistoryManager* history)
{
    m_doc = doc;
    m_history = history;
    m_scrollY = 0;
    m_opacityDragging = false;
    m_opacityBeforeLayer.reset();
    RefreshFromDocument();
}

void LayerPanel::RefreshFromDocument()
{
    m_thumbCache.clear();
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildActionButtons(rc.Width());
        SyncRowSwitches();
        SyncOpacitySliderFromActive();
        LayoutControls(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

void LayerPanel::InvalidateActiveLayerThumb()
{
    if (m_doc)
    {
        if (const core::Layer* active = m_doc->ActiveLayer())
        {
            m_thumbCache.erase(active->id);
        }
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void LayerPanel::SetThemeMode(ThemeMode mode)
{
    if (m_theme.Mode() == mode)
    {
        return;
    }
    m_theme.SetMode(mode);
    m_iconCache.clear();
    m_checkerBrush.Reset();
    m_checkerBitmap.Reset();
    if (m_opacitySlider.GetSafeHwnd())
    {
        m_opacitySlider.SetThemeMode(mode);
    }
    for (auto& sw : m_rowSwitches)
    {
        if (sw && sw->GetSafeHwnd())
        {
            sw->SetThemeMode(mode);
        }
    }
    if (GetSafeHwnd())
    {
        Invalidate(FALSE);
    }
}

void LayerPanel::OnDpiChanged(UINT dpi)
{
    m_dpi = (dpi == 0) ? 96u : dpi;
    m_toolTips.Destroy();
    m_toolTips.Create(this);
    m_titleFormat.Reset();
    m_rowFormat.Reset();
    m_checkerBrush.Reset();
    m_checkerBitmap.Reset();
    if (m_opacitySlider.GetSafeHwnd())
    {
        m_opacitySlider.OnDpiChanged(m_dpi);
    }
    for (auto& sw : m_rowSwitches)
    {
        if (sw && sw->GetSafeHwnd())
        {
            sw->OnDpiChanged(m_dpi);
        }
    }
    if (GetSafeHwnd())
    {
        CRect rc;
        GetClientRect(&rc);
        RebuildActionButtons(rc.Width());
        LayoutControls(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
}

int LayerPanel::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CWnd::OnCreate(lpCreateStruct) == -1)
    {
        return -1;
    }
    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;
    EnsureDeviceIndependentResources();
    m_toolTips.Create(this);

    const CRect emptyRc(0, 0, 10, 10);
    m_opacitySlider.CreateControl(this, emptyRc, kOpacitySliderId, L"Opacity");
    m_opacitySlider.SetRange(0.0f, 100.0f, 1.0f);
    m_opacitySlider.SetNotches({ 0.0f, 25.0f, 50.0f, 75.0f, 100.0f }, 4.0f);
    m_opacitySlider.SetValueFormatter([](float v) -> std::wstring {
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%d%%", static_cast<int>(std::lround(v)));
        return buf;
    });
    m_opacitySlider.SetValue(100.0f, false);
    m_opacitySlider.SetThemeMode(m_theme.Mode());
    m_opacitySlider.SetOnChanged([this](float val, bool isFinalRelease) {
        if (m_suppressOpacityCallback || !m_doc)
        {
            return;
        }
        core::Layer* active = m_doc->ActiveLayer();
        if (!active)
        {
            return;
        }

        if (!m_opacityDragging)
        {
            m_opacityDragging = true;
            m_opacityDragLayerId = active->id;
            m_opacityBeforeLayer = active->Clone();
        }

        const float clamped = (std::max)(0.0f, (std::min)(1.0f, val / 100.0f));
        active->opacity = clamped;

        if (isFinalRelease)
        {
            if (m_history && m_opacityBeforeLayer && m_opacityBeforeLayer->id == active->id &&
                std::fabs(m_opacityBeforeLayer->opacity - active->opacity) > 1e-4f)
            {
                m_history->Push(std::make_unique<core::LayerSnapshotCommand>(
                    m_doc->ActiveLayerIndex(),
                    std::move(m_opacityBeforeLayer),
                    active->Clone(),
                    L"Layer Opacity"));
                m_doc->SetModified(true);
            }
            m_opacityDragging = false;
            m_opacityBeforeLayer.reset();
            m_hasLastOpacityPresentTime = false;
            Invalidate(FALSE);
            if (m_onLayersChanged)
            {
                m_onLayersChanged(true);
            }
            else
            {
                m_doc->Composite();
            }
        }
        else
        {
            Invalidate(FALSE);
            const auto now = std::chrono::steady_clock::now();
            if (!m_hasLastOpacityPresentTime ||
                std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastOpacityPresentTime).count() >= 8)
            {
                m_lastOpacityPresentTime = now;
                m_hasLastOpacityPresentTime = true;
                UpdateWindow();
            }
            if (m_onOpacityPreview)
            {
                m_onOpacityPreview();
            }
            else if (m_onLayersChanged)
            {
                m_onLayersChanged(true);
            }
        }
    });

    CRect rc;
    GetClientRect(&rc);
    RebuildActionButtons(rc.Width());
    LayoutControls(rc.Width(), rc.Height());
    return 0;
}

void LayerPanel::OnDestroy()
{
    m_toolTips.Destroy();
    m_rowSwitches.clear();
    m_rowSwitchLayerIds.clear();
    DiscardDeviceResources();
    m_titleFormat.Reset();
    m_rowFormat.Reset();
    m_dwriteFactory.Reset();
    m_d2dFactory.Reset();
    CWnd::OnDestroy();
}

BOOL LayerPanel::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE;
}

void LayerPanel::OnPaint()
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

void LayerPanel::OnSize(UINT nType, int cx, int cy)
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
    RebuildActionButtons(cx);
    LayoutControls(cx, cy);
    Invalidate(FALSE);
}

void LayerPanel::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    const int btnIdx = HitTestActionButton(point);
    if (btnIdx >= 0)
    {
        if (m_buttons[static_cast<size_t>(btnIdx)].enabled)
        {
            m_pressedBtn = btnIdx;
            SetCapture();
            Invalidate(FALSE);
        }
        return;
    }

    CRect rc;
    GetClientRect(&rc);
    const int layerIdx = HitTestLayerRow(point, rc.Width(), rc.Height());
    if (layerIdx >= 0 && m_doc)
    {
        if (m_doc->SetActiveLayerIndex(static_cast<size_t>(layerIdx)))
        {
            RebuildActionButtons(rc.Width());
            SyncOpacitySliderFromActive();
            Invalidate(FALSE);
            if (m_onLayersChanged)
            {
                m_onLayersChanged(false);
            }
        }
    }
}

void LayerPanel::OnLButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (m_pressedBtn >= 0)
    {
        const int idx = m_pressedBtn;
        m_pressedBtn = -1;
        if (::GetCapture() == m_hWnd)
        {
            ::ReleaseCapture();
        }
        if (HitTestActionButton(point) == idx &&
            idx < static_cast<int>(m_buttons.size()) &&
            m_buttons[static_cast<size_t>(idx)].enabled)
        {
            ExecuteAction(m_buttons[static_cast<size_t>(idx)].id);
        }
        Invalidate(FALSE);
    }
}

void LayerPanel::OnMouseMove(UINT /*nFlags*/, CPoint point)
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

    CRect rc;
    GetClientRect(&rc);
    const int btn = HitTestActionButton(point);
    const int row = (btn >= 0) ? -1 : HitTestLayerRow(point, rc.Width(), rc.Height());
    if (btn != m_hoverBtn || row != m_hoverRow)
    {
        m_hoverBtn = btn;
        m_hoverRow = row;
        Invalidate(FALSE);
    }
}

BOOL LayerPanel::OnMouseWheel(UINT /*nFlags*/, short zDelta, CPoint /*pt*/)
{
    if (!m_doc)
    {
        return FALSE;
    }
    CRect rc;
    GetClientRect(&rc);
    const int listTop = LayoutMetrics::ScaleDip(96, m_dpi);
    const int rowH = LayoutMetrics::ScaleDip(52, m_dpi);
    const int contentH = static_cast<int>(m_doc->LayerCount()) * rowH;
    const int viewH = (std::max)(0, rc.Height() - listTop);
    const int maxScroll = (std::max)(0, contentH - viewH);
    if (maxScroll <= 0)
    {
        return TRUE;
    }

    const int step = LayoutMetrics::ScaleDip(28, m_dpi) * (zDelta > 0 ? -1 : 1);
    const int nextScroll = (std::max)(0, (std::min)(maxScroll, m_scrollY + step));
    if (nextScroll != m_scrollY)
    {
        m_scrollY = nextScroll;
        LayoutControls(rc.Width(), rc.Height());
        Invalidate(FALSE);
    }
    return TRUE;
}

void LayerPanel::OnMouseLeave()
{
    m_trackingLeave = false;
    if (m_hoverBtn != -1 || m_hoverRow != -1)
    {
        m_hoverBtn = -1;
        m_hoverRow = -1;
        Invalidate(FALSE);
    }
}

void LayerPanel::RebuildActionButtons(int clientW)
{
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float topY = 30.0f * scale;
    const float btnSize = 26.0f * scale;
    const float gap = 4.0f * scale;
    const float startX = 10.0f * scale;
    (void)clientW;

    const size_t count = m_doc ? m_doc->LayerCount() : 0;
    const size_t active = m_doc ? m_doc->ActiveLayerIndex() : 0;

    m_buttons.clear();
    auto addBtn = [&](ActionId id, UINT iconId, const wchar_t* tip, bool enabled) {
        const float x = startX + static_cast<float>(m_buttons.size()) * (btnSize + gap);
        m_buttons.push_back(ActionButton{
            id,
            D2D1::RectF(x, topY, x + btnSize, topY + btnSize),
            iconId,
            tip,
            enabled
        });
    };

    addBtn(ActionId::Add, IDB_ICON_LAYER_ADD, L"Add Layer", m_doc != nullptr);
    addBtn(ActionId::Duplicate, 0, L"Duplicate Layer", m_doc != nullptr && count > 0);
    addBtn(ActionId::Delete, IDB_ICON_LAYER_DELETE, L"Delete Layer", m_doc != nullptr && count > 1);
    addBtn(ActionId::MoveUp, 0, L"Move Up", m_doc != nullptr && count > 1 && active + 1 < count);
    addBtn(ActionId::MoveDown, 0, L"Move Down", m_doc != nullptr && count > 1 && active > 0);
    addBtn(ActionId::MergeDown, IDB_ICON_LAYER_MERGE, L"Merge Down", m_doc != nullptr && count > 1 && active > 0);
    addBtn(ActionId::Flatten, 0, L"Flatten All", m_doc != nullptr && count > 1);

    m_toolTips.BeginUpdate();
    for (const ActionButton& btn : m_buttons)
    {
        RECT rc{};
        rc.left = static_cast<LONG>(std::lround(btn.rect.left));
        rc.top = static_cast<LONG>(std::lround(btn.rect.top));
        rc.right = static_cast<LONG>(std::lround(btn.rect.right));
        rc.bottom = static_cast<LONG>(std::lround(btn.rect.bottom));
        m_toolTips.Add(rc, btn.tooltip);
    }
    m_toolTips.EndUpdate();
}

void LayerPanel::SyncRowSwitches()
{
    if (!GetSafeHwnd())
    {
        return;
    }

    const size_t count = m_doc ? m_doc->LayerCount() : 0;
    bool sameOrder = (m_rowSwitchLayerIds.size() == count);
    if (sameOrder && m_doc)
    {
        for (size_t i = 0; i < count; ++i)
        {
            const core::Layer* layer = m_doc->GetLayer(count - 1 - i);
            if (!layer || m_rowSwitchLayerIds[i] != layer->id)
            {
                sameOrder = false;
                break;
            }
        }
    }

    if (!sameOrder)
    {
        m_rowSwitches.clear();
        m_rowSwitchLayerIds.clear();
        if (m_doc)
        {
            for (size_t i = 0; i < count; ++i)
            {
                const core::Layer* layer = m_doc->GetLayer(count - 1 - i);
                if (!layer)
                {
                    continue;
                }
                const uint64_t layerId = layer->id;
                auto sw = std::make_unique<controls::InkSwitch>();
                sw->CreateControl(this, CRect(0, 0, 10, 10), kRowSwitchBaseId + static_cast<UINT>(i), L"");
                sw->SetThemeMode(m_theme.Mode());
                sw->OnDpiChanged(m_dpi);
                sw->SetChecked(layer->visible, false, false);
                sw->SetOnToggled([this, layerId](bool visible) {
                    if (!m_doc)
                    {
                        return;
                    }
                    const int idx = m_doc->FindLayerIndexById(layerId);
                    if (idx < 0)
                    {
                        return;
                    }
                    core::Layer* target = m_doc->GetLayer(static_cast<size_t>(idx));
                    if (!target || target->visible == visible)
                    {
                        return;
                    }
                    auto before = target->Clone();
                    target->visible = visible;
                    auto after = target->Clone();
                    if (m_history)
                    {
                        m_history->Push(std::make_unique<core::LayerSnapshotCommand>(
                            static_cast<size_t>(idx),
                            std::move(before),
                            std::move(after),
                            L"Toggle Layer Visibility"));
                    }
                    m_doc->Composite();
                    m_doc->SetModified(true);
                    Invalidate(FALSE);
                    if (m_onLayersChanged)
                    {
                        m_onLayersChanged(true);
                    }
                });
                m_rowSwitchLayerIds.push_back(layerId);
                m_rowSwitches.push_back(std::move(sw));
            }
        }
    }
    else if (m_doc)
    {
        for (size_t i = 0; i < count; ++i)
        {
            const core::Layer* layer = m_doc->GetLayer(count - 1 - i);
            if (layer && i < m_rowSwitches.size() && m_rowSwitches[i] && m_rowSwitches[i]->GetSafeHwnd())
            {
                if (m_rowSwitches[i]->IsChecked() != layer->visible)
                {
                    m_rowSwitches[i]->SetChecked(layer->visible, false, false);
                }
            }
        }
    }
}

void LayerPanel::LayoutControls(int clientW, int clientH)
{
    if (m_opacitySlider.GetSafeHwnd())
    {
        const int padX = LayoutMetrics::ScaleDip(8, m_dpi);
        const int y = LayoutMetrics::ScaleDip(62, m_dpi);
        const int h = LayoutMetrics::ScaleDip(26, m_dpi);
        m_opacitySlider.MoveWindow(padX, y, (std::max)(40, clientW - padX * 2), h);
    }

    const int listTop = LayoutMetrics::ScaleDip(96, m_dpi);
    const int rowH = LayoutMetrics::ScaleDip(52, m_dpi);
    const int swW = LayoutMetrics::ScaleDip(36, m_dpi);
    const int swH = LayoutMetrics::ScaleDip(22, m_dpi);
    const int padR = LayoutMetrics::ScaleDip(8, m_dpi);

    const int maxScroll = m_doc
        ? (std::max)(0, static_cast<int>(m_doc->LayerCount()) * rowH - (std::max)(0, clientH - listTop))
        : 0;
    m_scrollY = (std::max)(0, (std::min)(maxScroll, m_scrollY));

    for (size_t i = 0; i < m_rowSwitches.size(); ++i)
    {
        if (!m_rowSwitches[i] || !m_rowSwitches[i]->GetSafeHwnd())
        {
            continue;
        }
        const int rowTop = listTop + static_cast<int>(i) * rowH - m_scrollY;
        const int swY = rowTop + (rowH - swH) / 2;
        const int swX = (std::max)(4, clientW - padR - swW);
        if (rowTop + rowH <= listTop || rowTop >= clientH)
        {
            m_rowSwitches[i]->ShowWindow(SW_HIDE);
        }
        else
        {
            m_rowSwitches[i]->MoveWindow(swX, swY, swW, swH);
            m_rowSwitches[i]->ShowWindow(SW_SHOW);
        }
    }
}

void LayerPanel::SyncOpacitySliderFromActive()
{
    if (!m_opacitySlider.GetSafeHwnd() || !m_doc)
    {
        return;
    }
    const core::Layer* active = m_doc->ActiveLayer();
    const float pct = active ? (active->opacity * 100.0f) : 100.0f;
    m_suppressOpacityCallback = true;
    m_opacitySlider.SetValue(pct, false);
    m_suppressOpacityCallback = false;
}

void LayerPanel::ExecuteAction(ActionId id)
{
    if (!m_doc)
    {
        return;
    }

    const size_t active = m_doc->ActiveLayerIndex();
    core::DocumentStateSnapshot before = m_doc->CaptureSnapshot();
    bool changed = false;
    std::wstring desc = L"Layer Change";

    switch (id)
    {
    case ActionId::Add: {
        wchar_t nameBuf[64]{};
        std::swprintf(nameBuf, 64, L"Layer %zu", m_doc->LayerCount() + 1);
        m_doc->AddLayer(nameBuf, active + 1, core::ColorBGRA{ 0, 0, 0, 0 });
        desc = L"Add Layer";
        changed = true;
        break;
    }
    case ActionId::Duplicate:
        m_doc->DuplicateLayer(active);
        desc = L"Duplicate Layer";
        changed = true;
        break;
    case ActionId::Delete:
        changed = m_doc->DeleteLayer(active);
        desc = L"Delete Layer";
        break;
    case ActionId::MoveUp:
        if (active + 1 < m_doc->LayerCount())
        {
            changed = m_doc->MoveLayer(active, active + 1);
            desc = L"Move Layer Up";
        }
        break;
    case ActionId::MoveDown:
        if (active > 0)
        {
            changed = m_doc->MoveLayer(active, active - 1);
            desc = L"Move Layer Down";
        }
        break;
    case ActionId::MergeDown:
        changed = m_doc->MergeDown(active);
        desc = L"Merge Layer Down";
        break;
    case ActionId::Flatten:
        if (m_doc->LayerCount() > 1)
        {
            m_doc->FlattenAll(core::ColorBGRA{ 255, 255, 255, 255 });
            desc = L"Flatten Layers";
            changed = true;
        }
        break;
    }

    if (changed)
    {
        core::DocumentStateSnapshot after = m_doc->CaptureSnapshot();
        if (m_history)
        {
            m_history->Push(std::make_unique<core::DocumentSnapshotCommand>(
                std::move(before),
                std::move(after),
                desc));
        }
        m_doc->Composite();
        m_doc->SetModified(true);
        RefreshFromDocument();
        if (m_onLayersChanged)
        {
            m_onLayersChanged(true);
        }
    }
}

void LayerPanel::EnsureIconsLoaded()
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
    static constexpr UINT kIconIds[] = {
        IDB_ICON_LAYER_ADD,
        IDB_ICON_LAYER_DELETE,
        IDB_ICON_LAYER_MERGE,
        IDB_ICON_EYE
    };
    for (UINT id : kIconIds)
    {
        if (m_iconCache.find(id) == m_iconCache.end())
        {
            auto bmp = LoadTintedIcon(m_renderTarget.Get(), id, targetRgb);
            if (bmp)
            {
                m_iconCache.emplace(id, std::move(bmp));
            }
        }
    }
}

void LayerPanel::EnsureCheckerBrush()
{
    if (!m_renderTarget || (m_checkerBrush && m_checkerBitmap))
    {
        return;
    }
    const int cell = (std::max)(3, LayoutMetrics::ScaleDip(4, m_dpi));
    const int tile = cell * 2;
    std::vector<uint8_t> px(static_cast<size_t>(tile) * static_cast<size_t>(tile) * 4ULL, 0);
    const ThemePalette& pal = m_theme.Palette();
    const uint32_t c1 = Theme::ToColorBGRA(pal.checkerLight, 255);
    const uint32_t c2 = Theme::ToColorBGRA(pal.checkerDark, 255);
    for (int y = 0; y < tile; ++y)
    {
        for (int x = 0; x < tile; ++x)
        {
            const uint32_t c = ((x < cell) == (y < cell)) ? c1 : c2;
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(tile) + static_cast<size_t>(x)) * 4ULL;
            px[idx + 0] = static_cast<uint8_t>(c & 0xFFu);
            px[idx + 1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
            px[idx + 2] = static_cast<uint8_t>((c >> 16) & 0xFFu);
            px[idx + 3] = 255;
        }
    }
    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    m_renderTarget->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(tile), static_cast<UINT32>(tile)),
        px.data(), static_cast<UINT32>(tile * 4), bmpProps, m_checkerBitmap.GetAddressOf());
    if (m_checkerBitmap)
    {
        m_renderTarget->CreateBitmapBrush(
            m_checkerBitmap.Get(),
            D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR),
            m_checkerBrush.GetAddressOf());
    }
}

ID2D1Bitmap* LayerPanel::GetOrCreateLayerThumb(const core::Layer& layer)
{
    auto it = m_thumbCache.find(layer.id);
    if (it != m_thumbCache.end())
    {
        return it->second.Get();
    }
    if (!m_renderTarget || !layer.buffer.IsValid())
    {
        return nullptr;
    }

    const int32_t thumbSize = (std::max)(16, LayoutMetrics::ScaleDip(36, m_dpi));
    const core::PixelBuffer scaled = layer.buffer.Resize(thumbSize, thumbSize, core::ResizeInterpolation::Bilinear);
    if (!scaled.IsValid())
    {
        return nullptr;
    }

    std::vector<uint8_t> premul(static_cast<size_t>(thumbSize) * static_cast<size_t>(thumbSize) * 4ULL, 0);
    scaled.ConvertToPremultiplied(core::RectI{ 0, 0, thumbSize, thumbSize }, premul.data(), thumbSize * 4);

    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    if (SUCCEEDED(m_renderTarget->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(thumbSize), static_cast<UINT32>(thumbSize)),
        premul.data(),
        static_cast<UINT32>(thumbSize * 4),
        props,
        bmp.GetAddressOf())) && bmp)
    {
        ID2D1Bitmap* raw = bmp.Get();
        m_thumbCache.emplace(layer.id, std::move(bmp));
        return raw;
    }
    return nullptr;
}

int LayerPanel::HitTestActionButton(CPoint pt) const noexcept
{
    const float x = static_cast<float>(pt.x);
    const float y = static_cast<float>(pt.y);
    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        const D2D1_RECT_F& r = m_buttons[i].rect;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int LayerPanel::HitTestLayerRow(CPoint pt, int clientW, int clientH) const noexcept
{
    (void)clientW;
    if (!m_doc)
    {
        return -1;
    }
    const int listTop = LayoutMetrics::ScaleDip(96, m_dpi);
    const int rowH = LayoutMetrics::ScaleDip(52, m_dpi);
    if (pt.y < listTop || pt.y >= clientH)
    {
        return -1;
    }
    const int displayIdx = (pt.y - listTop + m_scrollY) / rowH;
    const int count = static_cast<int>(m_doc->LayerCount());
    if (displayIdx < 0 || displayIdx >= count)
    {
        return -1;
    }
    return count - 1 - displayIdx;
}

bool LayerPanel::EnsureDeviceIndependentResources()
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
    if (!m_titleFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(11.5f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_titleFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_titleFormat)
        {
            m_titleFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!m_rowFormat)
    {
        const float fontSize = LayoutMetrics::ScaleDipF(12.0f, m_dpi);
        const HRESULT hr = m_dwriteFactory->CreateTextFormat(
            L"Segoe UI Variable",
            nullptr,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            fontSize,
            L"",
            m_rowFormat.GetAddressOf());
        if (SUCCEEDED(hr) && m_rowFormat)
        {
            m_rowFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_rowFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_rowFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    return true;
}

bool LayerPanel::EnsureDeviceResources()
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
        m_thumbCache.clear();
        m_checkerBrush.Reset();
        m_checkerBitmap.Reset();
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

void LayerPanel::DiscardDeviceResources()
{
    m_thumbCache.clear();
    m_iconCache.clear();
    m_checkerBrush.Reset();
    m_checkerBitmap.Reset();
    m_brush.Reset();
    m_renderTarget.Reset();
}

void LayerPanel::DrawVectorActionGlyph(ActionId id, const D2D1_RECT_F& iconRc, uint32_t rgb, float alpha)
{
    const float w = iconRc.right - iconRc.left;
    const float h = iconRc.bottom - iconRc.top;
    const float cx = (iconRc.left + iconRc.right) * 0.5f;
    const float cy = (iconRc.top + iconRc.bottom) * 0.5f;
    const float stroke = (std::max)(1.3f, w * 0.1f);
    m_brush->SetColor(Theme::ToD2DColorF(rgb, alpha));

    switch (id)
    {
    case ActionId::Duplicate: {
        const float d = w * 0.2f;
        m_renderTarget->DrawRectangle(
            D2D1::RectF(iconRc.left + d, iconRc.top + d * 1.4f, iconRc.right - d * 1.4f, iconRc.bottom - d * 0.5f),
            m_brush.Get(), stroke);
        m_renderTarget->DrawRectangle(
            D2D1::RectF(iconRc.left + d * 1.6f, iconRc.top + d * 0.5f, iconRc.right - d * 0.8f, iconRc.bottom - d * 1.4f),
            m_brush.Get(), stroke);
        break;
    }
    case ActionId::MoveUp: {
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.bottom - h * 0.18f), D2D1::Point2F(cx, iconRc.top + h * 0.18f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.top + h * 0.18f), D2D1::Point2F(cx - w * 0.26f, iconRc.top + h * 0.44f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.top + h * 0.18f), D2D1::Point2F(cx + w * 0.26f, iconRc.top + h * 0.44f), m_brush.Get(), stroke);
        break;
    }
    case ActionId::MoveDown: {
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.top + h * 0.18f), D2D1::Point2F(cx, iconRc.bottom - h * 0.18f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.bottom - h * 0.18f), D2D1::Point2F(cx - w * 0.26f, iconRc.bottom - h * 0.44f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(cx, iconRc.bottom - h * 0.18f), D2D1::Point2F(cx + w * 0.26f, iconRc.bottom - h * 0.44f), m_brush.Get(), stroke);
        break;
    }
    case ActionId::Flatten: {
        const float lx = iconRc.left + w * 0.16f;
        const float rx = iconRc.right - w * 0.16f;
        m_renderTarget->DrawLine(D2D1::Point2F(lx, cy - h * 0.20f), D2D1::Point2F(rx, cy - h * 0.20f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(lx, cy + h * 0.05f), D2D1::Point2F(rx, cy + h * 0.05f), m_brush.Get(), stroke);
        m_renderTarget->DrawLine(D2D1::Point2F(lx, cy + h * 0.30f), D2D1::Point2F(rx, cy + h * 0.30f), m_brush.Get(), stroke * 1.4f);
        break;
    }
    default:
        break;
    }
}

void LayerPanel::Render(int clientW, int clientH)
{
    if (!EnsureDeviceResources())
    {
        return;
    }

    EnsureIconsLoaded();
    EnsureCheckerBrush();

    const ThemePalette& pal = m_theme.Palette();
    const float scale = static_cast<float>(m_dpi) / 96.0f;
    const float w = static_cast<float>(clientW);
    const float h = static_cast<float>(clientH);

    m_renderTarget->BeginDraw();
    m_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderTarget->Clear(Theme::ToD2DColorF(pal.panelSurface));

    // Left 1px hairline border
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawLine(D2D1::Point2F(0.5f, 0.0f), D2D1::Point2F(0.5f, h), m_brush.Get(), 1.0f);

    // Header title
    if (m_titleFormat)
    {
        m_brush->SetColor(Theme::ToD2DColorF(pal.textSecondary));
        m_renderTarget->DrawText(
            L"LAYERS",
            6,
            m_titleFormat.Get(),
            D2D1::RectF(12.0f * scale, 4.0f * scale, w - 8.0f * scale, 26.0f * scale),
            m_brush.Get());
    }

    // Action buttons
    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        const ActionButton& btn = m_buttons[i];
        const bool hovered = (static_cast<int>(i) == m_hoverBtn);
        const bool pressed = (static_cast<int>(i) == m_pressedBtn);
        if (btn.enabled && (hovered || pressed))
        {
            m_brush->SetColor(Theme::ToD2DColorF(pressed ? pal.hairlineBorder : pal.elevatedSurface));
            m_renderTarget->FillRoundedRectangle(
                D2D1::RoundedRect(btn.rect, 4.0f * scale, 4.0f * scale),
                m_brush.Get());
        }
        m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder, btn.enabled ? 0.9f : 0.4f));
        m_renderTarget->DrawRoundedRectangle(
            D2D1::RoundedRect(btn.rect, 4.0f * scale, 4.0f * scale),
            m_brush.Get(),
            1.0f);

        const float pad = 4.5f * scale;
        const D2D1_RECT_F iconRc = D2D1::RectF(
            btn.rect.left + pad,
            btn.rect.top + pad,
            btn.rect.right - pad,
            btn.rect.bottom - pad);
        const float alpha = btn.enabled ? 1.0f : 0.35f;

        if (btn.iconResId != 0)
        {
            auto it = m_iconCache.find(btn.iconResId);
            if (it != m_iconCache.end() && it->second)
            {
                m_renderTarget->DrawBitmap(it->second.Get(), iconRc, alpha);
            }
        }
        else
        {
            DrawVectorActionGlyph(btn.id, iconRc, pal.textPrimary, alpha);
        }
    }

    // Hairline separator below opacity slider
    const float listTop = 96.0f * scale;
    const float sepY = std::floor(listTop) - 0.5f;
    m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder));
    m_renderTarget->DrawLine(D2D1::Point2F(1.0f, sepY), D2D1::Point2F(w, sepY), m_brush.Get(), 1.0f);

    // Layer rows (top-to-bottom display)
    if (m_doc)
    {
        m_renderTarget->PushAxisAlignedClip(D2D1::RectF(1.0f, listTop, w, h), D2D1_ANTIALIAS_MODE_ALIASED);

        const float rowH = 52.0f * scale;
        const size_t count = m_doc->LayerCount();
        const size_t activeIdx = m_doc->ActiveLayerIndex();

        for (size_t disp = 0; disp < count; ++disp)
        {
            const size_t layerIdx = count - 1 - disp;
            const core::Layer* layer = m_doc->GetLayer(layerIdx);
            if (!layer)
            {
                continue;
            }

            const float y0 = listTop + static_cast<float>(disp) * rowH - static_cast<float>(m_scrollY);
            const float y1 = y0 + rowH;
            if (y1 < listTop || y0 > h)
            {
                continue;
            }

            const bool isActive = (layerIdx == activeIdx);
            const bool isHover = (static_cast<int>(layerIdx) == m_hoverRow);
            if (isActive || isHover)
            {
                m_brush->SetColor(Theme::ToD2DColorF(pal.elevatedSurface, isActive ? 1.0f : 0.55f));
                m_renderTarget->FillRectangle(D2D1::RectF(1.0f, y0, w, y1), m_brush.Get());
            }
            if (isActive)
            {
                m_brush->SetColor(Theme::ToD2DColorF(pal.accentCobalt));
                m_renderTarget->FillRectangle(D2D1::RectF(1.0f, y0, 4.0f * scale, y1), m_brush.Get());
            }

            // Thumbnail preview
            const float thumbSize = 36.0f * scale;
            const float thumbX = 10.0f * scale;
            const float thumbY = y0 + (rowH - thumbSize) * 0.5f;
            const D2D1_RECT_F thumbRc = D2D1::RectF(thumbX, thumbY, thumbX + thumbSize, thumbY + thumbSize);
            if (m_checkerBrush)
            {
                m_checkerBrush->SetTransform(D2D1::Matrix3x2F::Translation(thumbX, thumbY));
                m_renderTarget->FillRectangle(thumbRc, m_checkerBrush.Get());
            }
            if (ID2D1Bitmap* thumb = GetOrCreateLayerThumb(*layer))
            {
                m_renderTarget->DrawBitmap(thumb, thumbRc, layer->visible ? layer->opacity : 0.35f);
            }
            m_brush->SetColor(Theme::ToD2DColorF(isActive ? pal.accentCobalt : pal.hairlineBorder));
            m_renderTarget->DrawRectangle(thumbRc, m_brush.Get(), 1.0f);

            // Eye icon next to visibility InkSwitch
            const float eyeSize = 14.0f * scale;
            const float eyeX = w - 8.0f * scale - 36.0f * scale - 4.0f * scale - eyeSize;
            const float eyeY = y0 + (rowH - eyeSize) * 0.5f;
            auto eyeIt = m_iconCache.find(IDB_ICON_EYE);
            if (eyeIt != m_iconCache.end() && eyeIt->second)
            {
                m_renderTarget->DrawBitmap(
                    eyeIt->second.Get(),
                    D2D1::RectF(eyeX, eyeY, eyeX + eyeSize, eyeY + eyeSize),
                    layer->visible ? 0.9f : 0.3f);
            }

            // Layer name + opacity subtitle
            if (m_rowFormat)
            {
                wchar_t labelBuf[128]{};
                std::swprintf(
                    labelBuf,
                    128,
                    L"%ls (%d%%)",
                    layer->name.c_str(),
                    static_cast<int>(std::lround(layer->opacity * 100.0f)));
                const float textLeft = thumbX + thumbSize + 8.0f * scale;
                const float textRight = (std::max)(textLeft + 10.0f, eyeX - 4.0f * scale);
                m_brush->SetColor(Theme::ToD2DColorF(layer->visible ? pal.textPrimary : pal.textSecondary));
                m_renderTarget->DrawText(
                    labelBuf,
                    static_cast<UINT32>(wcslen(labelBuf)),
                    m_rowFormat.Get(),
                    D2D1::RectF(textLeft, y0 + 2.0f, textRight, y1 - 2.0f),
                    m_brush.Get());
            }

            // Row hairline separator
            const float rowSepY = std::floor(y1) - 0.5f;
            m_brush->SetColor(Theme::ToD2DColorF(pal.hairlineBorder, 0.7f));
            m_renderTarget->DrawLine(D2D1::Point2F(1.0f, rowSepY), D2D1::Point2F(w, rowSepY), m_brush.Get(), 1.0f);
        }

        m_renderTarget->PopAxisAlignedClip();
    }

    const HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        Invalidate(FALSE);
    }
}

} // namespace mypaint::ui
