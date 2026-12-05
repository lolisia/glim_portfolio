#include "SelectTool.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace mypaint::tools {

namespace {

constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;
constexpr uint32_t kVkDelete = 0x2E;

inline core::RectI NormalizedRect(core::PointF a, core::PointF b) noexcept {
    const int32_t x0 = static_cast<int32_t>(std::floor((std::min)(a.x, b.x)));
    const int32_t y0 = static_cast<int32_t>(std::floor((std::min)(a.y, b.y)));
    const int32_t x1 = static_cast<int32_t>(std::ceil((std::max)(a.x, b.x)));
    const int32_t y1 = static_cast<int32_t>(std::ceil((std::max)(a.y, b.y)));
    return core::RectI{x0, y0, x1 - x0, y1 - y0};
}

} // namespace

SelectTool::SelectTool(ToolId mode) {
    SetMode(mode);
}

const wchar_t* SelectTool::Name() const noexcept {
    return (m_mode == ToolId::SelectLasso) ? L"Select Lasso" : L"Select Rect";
}

void SelectTool::SetMode(ToolId mode) noexcept {
    if (mode != ToolId::SelectRect && mode != ToolId::SelectLasso) {
        mode = ToolId::SelectRect;
    }
    m_mode = mode;
}

void SelectTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    if (!ctx.doc) {
        return;
    }

    if (m_hasFloating) {
        const Handle hit = HitTestFloating(ev.docPos);
        if (hit != Handle::None && !ev.shift && !ev.alt) {
            m_dragMode = DragMode::Transform;
            m_activeHandle = hit;
            m_dragStart = ev.docPos;
            m_dragStartRect = m_floatingRect;
            return;
        }
        Commit(ctx);
    }

    const int32_t px = static_cast<int32_t>(std::floor(ev.docPos.x));
    const int32_t py = static_cast<int32_t>(std::floor(ev.docPos.y));
    const core::SelectionMask& sel = ctx.doc->Selection();

    if (!ev.shift && !ev.alt && sel.HasSelection() && sel.GetAlpha(px, py) > 0) {
        core::Layer* layer = ctx.doc->ActiveLayer();
        if (layer && !layer->locked && layer->buffer.IsValid()) {
            BeginLiftSelection(ctx, ev);
            return;
        }
    }

    m_dragMode = DragMode::CreateSelection;
    if (ev.shift) {
        m_combineMode = core::CombineMode::Add;
    } else if (ev.alt) {
        m_combineMode = core::CombineMode::Subtract;
    } else {
        m_combineMode = core::CombineMode::Replace;
    }

    m_selStart = ev.docPos;
    m_selCurrent = ev.docPos;
    m_lassoPoints.clear();
    m_lassoPoints.push_back(ev.docPos);
}

void SelectTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    if (m_dragMode == DragMode::CreateSelection) {
        m_selCurrent = ev.docPos;
        if (m_mode == ToolId::SelectLasso) {
            if (m_lassoPoints.empty()) {
                m_lassoPoints.push_back(ev.docPos);
            } else {
                const float dx = ev.docPos.x - m_lassoPoints.back().x;
                const float dy = ev.docPos.y - m_lassoPoints.back().y;
                if (dx * dx + dy * dy >= 1.0f) {
                    m_lassoPoints.push_back(ev.docPos);
                }
            }
        }
        return;
    }

    if (m_dragMode == DragMode::Transform && m_hasFloating) {
        const int32_t dx = static_cast<int32_t>(std::lround(ev.docPos.x - m_dragStart.x));
        const int32_t dy = static_cast<int32_t>(std::lround(ev.docPos.y - m_dragStart.y));

        if (m_activeHandle == Handle::Move) {
            m_floatingRect.x = m_dragStartRect.x + dx;
            m_floatingRect.y = m_dragStartRect.y + dy;
            return;
        }

        int32_t left = m_dragStartRect.x;
        int32_t top = m_dragStartRect.y;
        int32_t right = m_dragStartRect.Right();
        int32_t bottom = m_dragStartRect.Bottom();

        if (m_activeHandle == Handle::NW || m_activeHandle == Handle::W || m_activeHandle == Handle::SW) {
            left = (std::min)(right - 1, left + dx);
        }
        if (m_activeHandle == Handle::NE || m_activeHandle == Handle::E || m_activeHandle == Handle::SE) {
            right = (std::max)(left + 1, right + dx);
        }
        if (m_activeHandle == Handle::NW || m_activeHandle == Handle::N || m_activeHandle == Handle::NE) {
            top = (std::min)(bottom - 1, top + dy);
        }
        if (m_activeHandle == Handle::SW || m_activeHandle == Handle::S || m_activeHandle == Handle::SE) {
            bottom = (std::max)(top + 1, bottom + dy);
        }

        const core::RectI nextRect{left, top, right - left, bottom - top};
        if (nextRect.w != m_floatingRect.w || nextRect.h != m_floatingRect.h) {
            m_floatingBuffer = m_floatingOrigPixels.Resize(nextRect.w, nextRect.h, m_interpolation);
            ++m_floatingVersion;
        }
        m_floatingRect = nextRect;
    }
}

void SelectTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    OnPointerMove(ctx, ev);

    if (m_dragMode == DragMode::CreateSelection) {
        ApplyNewSelection(ctx);
        m_dragMode = DragMode::None;
        m_lassoPoints.clear();
    } else if (m_dragMode == DragMode::Transform) {
        m_dragMode = DragMode::None;
        m_activeHandle = Handle::None;
    }
}

bool SelectTool::OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) {
    (void)shift;
    (void)ctrl;
    (void)alt;
    if (vkCode == kVkDelete) {
        return DeleteSelection(ctx);
    }
    if (vkCode == kVkReturn && m_hasFloating) {
        Commit(ctx);
        return true;
    }
    if (vkCode == kVkEscape && IsActive()) {
        Cancel(ctx);
        return true;
    }
    return false;
}

void SelectTool::Commit(ToolContext& ctx) {
    if (!m_hasFloating) {
        return;
    }
    if (!ctx.doc) {
        ResetFloatingState();
        return;
    }

    const int layerIdx = ctx.doc->FindLayerIndexById(m_liftLayerId);
    core::Layer* layer = (layerIdx >= 0) ? ctx.doc->GetLayer(static_cast<size_t>(layerIdx)) : nullptr;
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        ResetFloatingState();
        return;
    }

    const core::RectI docBounds{0, 0, layer->buffer.Width(), layer->buffer.Height()};
    const core::RectI dirty = m_liftBeforeRect.Union(m_floatingRect).Intersect(docBounds);

    if (!dirty.IsEmpty()) {
        core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(dirty);
        if (m_liftBeforeSlice.IsValid()) {
            beforeSlice.PasteRegion(
                m_liftBeforeSlice,
                m_liftBeforeRect.x - dirty.x,
                m_liftBeforeRect.y - dirty.y);
        }
        beforeSlice.ClearDirty();

        if (m_floatingBuffer.IsValid()) {
            layer->buffer.BlendOver(m_floatingBuffer, m_floatingRect.x, m_floatingRect.y);
        }

        core::PixelBuffer afterSlice = layer->buffer.CopyRegion(dirty);
        layer->buffer.ClearDirty();

        if (ctx.history) {
            ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
                layer->id,
                dirty,
                std::move(beforeSlice),
                std::move(afterSlice),
                L"Move/Scale Selection"));
        }

        ctx.doc->Composite(dirty);
        ctx.doc->SetModified(true);
        ResetFloatingState();
        if (ctx.onDocumentModified) {
            ctx.onDocumentModified(dirty);
        }
    } else {
        ResetFloatingState();
    }
}

void SelectTool::Cancel(ToolContext& ctx) {
    if (m_dragMode == DragMode::CreateSelection) {
        m_dragMode = DragMode::None;
        m_lassoPoints.clear();
        return;
    }

    if (m_hasFloating) {
        core::RectI dirty{};
        bool notified = false;
        if (ctx.doc && m_liftBeforeSlice.IsValid()) {
            const int layerIdx = ctx.doc->FindLayerIndexById(m_liftLayerId);
            core::Layer* layer = (layerIdx >= 0) ? ctx.doc->GetLayer(static_cast<size_t>(layerIdx)) : nullptr;
            if (layer && layer->buffer.IsValid()) {
                layer->buffer.PasteRegion(m_liftBeforeSlice, m_liftBeforeRect.x, m_liftBeforeRect.y);
                layer->buffer.ClearDirty();
                dirty = m_liftBeforeRect;
                ctx.doc->Composite(dirty);
                notified = true;
            }
        }
        ResetFloatingState();
        if (notified && ctx.onDocumentModified) {
            ctx.onDocumentModified(dirty);
        }
    }
}

void SelectTool::BuildOverlay(OverlayDrawList& out) const {
    if (m_dragMode == DragMode::CreateSelection) {
        if (m_mode == ToolId::SelectRect) {
            const core::RectI r = NormalizedRect(m_selStart, m_selCurrent);
            out.rects.push_back(OverlayDrawList::RectBox{
                r,
                core::ColorBGRA{235, 99, 37, 230},
                core::ColorBGRA{235, 99, 37, 25},
                1.0f,
                0.0f,
                true
            });
        } else if (m_lassoPoints.size() >= 2) {
            out.polys.push_back(OverlayDrawList::PolyPath{
                m_lassoPoints,
                false,
                core::ColorBGRA{235, 99, 37, 230},
                core::ColorBGRA{0, 0, 0, 0},
                1.0f,
                true
            });
        }
    }

    if (m_hasFloating) {
        out.floatingRect = m_floatingRect;
        out.floatingPreview = &m_floatingBuffer;

        out.rects.push_back(OverlayDrawList::RectBox{
            m_floatingRect,
            core::ColorBGRA{235, 99, 37, 240},
            core::ColorBGRA{0, 0, 0, 0},
            1.0f,
            0.0f,
            true
        });

        const int32_t l = m_floatingRect.x;
        const int32_t t = m_floatingRect.y;
        const int32_t r = m_floatingRect.Right();
        const int32_t b = m_floatingRect.Bottom();
        const int32_t mx = l + m_floatingRect.w / 2;
        const int32_t my = t + m_floatingRect.h / 2;
        const int32_t hs = 3;

        const core::PointI handlePts[8] = {
            {l, t}, {mx, t}, {r, t}, {r, my},
            {r, b}, {mx, b}, {l, b}, {l, my}
        };
        for (const core::PointI& pt : handlePts) {
            out.rects.push_back(OverlayDrawList::RectBox{
                core::RectI{pt.x - hs, pt.y - hs, hs * 2 + 1, hs * 2 + 1},
                core::ColorBGRA{235, 99, 37, 255},
                core::ColorBGRA{255, 255, 255, 255},
                1.0f,
                0.0f,
                false
            });
        }
    }
}

bool SelectTool::DeleteSelection(ToolContext& ctx) {
    if (!ctx.doc) {
        return false;
    }

    if (m_hasFloating) {
        const int layerIdx = ctx.doc->FindLayerIndexById(m_liftLayerId);
        core::Layer* layer = (layerIdx >= 0) ? ctx.doc->GetLayer(static_cast<size_t>(layerIdx)) : nullptr;
        core::RectI dirty{};
        bool notified = false;
        if (layer && !layer->locked && layer->buffer.IsValid() && !m_liftBeforeRect.IsEmpty()) {
            dirty = m_liftBeforeRect;
            core::PixelBuffer afterSlice = layer->buffer.CopyRegion(dirty);
            layer->buffer.ClearDirty();
            if (ctx.history) {
                ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
                    layer->id,
                    dirty,
                    m_liftBeforeSlice,
                    std::move(afterSlice),
                    L"Delete Selection"));
            }
            ctx.doc->Composite(dirty);
            ctx.doc->SetModified(true);
            notified = true;
        }
        ResetFloatingState();
        if (notified && ctx.onDocumentModified) {
            ctx.onDocumentModified(dirty);
        }
        return true;
    }

    const core::SelectionMask& sel = ctx.doc->Selection();
    if (!sel.HasSelection()) {
        return false;
    }

    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        return false;
    }

    const core::RectI docBounds{0, 0, layer->buffer.Width(), layer->buffer.Height()};
    const core::RectI dirty = sel.Bounds().Intersect(docBounds);
    if (dirty.IsEmpty()) {
        return false;
    }

    core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(dirty);
    bool anyChanged = false;
    for (int32_t y = dirty.y; y < dirty.Bottom(); ++y) {
        for (int32_t x = dirty.x; x < dirty.Right(); ++x) {
            const uint8_t selA = sel.GetAlpha(x, y);
            if (selA == 0) {
                continue;
            }
            const core::ColorBGRA cur = layer->buffer.GetPixel(x, y);
            if (cur.a == 0) {
                continue;
            }
            if (selA == 255) {
                layer->buffer.SetPixel(x, y, core::ColorBGRA{0, 0, 0, 0});
            } else {
                const float keep = 1.0f - static_cast<float>(selA) / 255.0f;
                const uint8_t newA = static_cast<uint8_t>(std::lround(static_cast<float>(cur.a) * keep));
                layer->buffer.SetPixel(
                    x,
                    y,
                    (newA == 0) ? core::ColorBGRA{0, 0, 0, 0} : core::ColorBGRA{cur.b, cur.g, cur.r, newA});
            }
            anyChanged = true;
        }
    }

    if (!anyChanged) {
        layer->buffer.ClearDirty();
        return false;
    }

    core::PixelBuffer afterSlice = layer->buffer.CopyRegion(dirty);
    layer->buffer.ClearDirty();

    if (ctx.history) {
        ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
            layer->id,
            dirty,
            std::move(beforeSlice),
            std::move(afterSlice),
            L"Delete Selection"));
    }

    ctx.doc->Composite(dirty);
    ctx.doc->SetModified(true);
    if (ctx.onDocumentModified) {
        ctx.onDocumentModified(dirty);
    }
    return true;
}

SelectTool::Handle SelectTool::HitTestFloating(core::PointF docPos) const noexcept {
    if (!m_hasFloating || m_floatingRect.IsEmpty()) {
        return Handle::None;
    }

    const float l = static_cast<float>(m_floatingRect.x);
    const float t = static_cast<float>(m_floatingRect.y);
    const float r = static_cast<float>(m_floatingRect.Right());
    const float b = static_cast<float>(m_floatingRect.Bottom());
    const float mx = l + static_cast<float>(m_floatingRect.w) * 0.5f;
    const float my = t + static_cast<float>(m_floatingRect.h) * 0.5f;

    const float minDim = static_cast<float>((std::min)(m_floatingRect.w, m_floatingRect.h));
    const float hitRad = (std::min)(6.0f, (std::max)(1.5f, minDim * 0.25f));
    const float hitRadSq = hitRad * hitRad;

    struct HandleCoord {
        Handle id;
        float x;
        float y;
    };
    const HandleCoord handles[8] = {
        {Handle::NW, l, t},
        {Handle::N, mx, t},
        {Handle::NE, r, t},
        {Handle::E, r, my},
        {Handle::SE, r, b},
        {Handle::S, mx, b},
        {Handle::SW, l, b},
        {Handle::W, l, my}
    };

    for (const auto& h : handles) {
        const float dx = docPos.x - h.x;
        const float dy = docPos.y - h.y;
        if (dx * dx + dy * dy <= hitRadSq) {
            return h.id;
        }
    }

    if (docPos.x >= l && docPos.x < r && docPos.y >= t && docPos.y < b) {
        return Handle::Move;
    }

    return Handle::None;
}

void SelectTool::BeginLiftSelection(ToolContext& ctx, const PointerEvent& ev) {
    core::Layer* layer = ctx.doc->ActiveLayer();
    const core::SelectionMask& sel = ctx.doc->Selection();
    const core::RectI docBounds{0, 0, layer->buffer.Width(), layer->buffer.Height()};
    const core::RectI bounds = sel.Bounds().Intersect(docBounds);
    if (bounds.IsEmpty()) {
        return;
    }

    core::PixelBuffer origPixels;
    if (!origPixels.Create(bounds.w, bounds.h, core::ColorBGRA{0, 0, 0, 0})) {
        return;
    }

    core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(bounds);

    for (int32_t y = bounds.y; y < bounds.Bottom(); ++y) {
        for (int32_t x = bounds.x; x < bounds.Right(); ++x) {
            const uint8_t selA = sel.GetAlpha(x, y);
            if (selA == 0) {
                continue;
            }
            const core::ColorBGRA src = beforeSlice.GetPixel(x - bounds.x, y - bounds.y);
            if (src.a == 0) {
                continue;
            }
            if (selA == 255) {
                origPixels.SetPixel(x - bounds.x, y - bounds.y, src);
                layer->buffer.SetPixel(x, y, core::ColorBGRA{0, 0, 0, 0});
            } else {
                const float t = static_cast<float>(selA) / 255.0f;
                const uint8_t floatA = static_cast<uint8_t>(std::lround(static_cast<float>(src.a) * t));
                const uint8_t remA = static_cast<uint8_t>(std::lround(static_cast<float>(src.a) * (1.0f - t)));
                if (floatA > 0) {
                    origPixels.SetPixel(x - bounds.x, y - bounds.y, core::ColorBGRA{src.b, src.g, src.r, floatA});
                }
                layer->buffer.SetPixel(
                    x,
                    y,
                    (remA == 0) ? core::ColorBGRA{0, 0, 0, 0} : core::ColorBGRA{src.b, src.g, src.r, remA});
            }
        }
    }
    origPixels.ClearDirty();
    layer->buffer.ClearDirty();

    m_liftLayerId = layer->id;
    m_liftBeforeRect = bounds;
    m_liftBeforeSlice = std::move(beforeSlice);

    m_floatingOrigPixels = std::move(origPixels);
    m_floatingBuffer = m_floatingOrigPixels;
    m_floatingRect = bounds;
    m_hasFloating = true;
    ++m_floatingVersion;

    m_dragMode = DragMode::Transform;
    m_activeHandle = Handle::Move;
    m_dragStart = ev.docPos;
    m_dragStartRect = m_floatingRect;

    ctx.doc->Composite(bounds);
    ctx.doc->SetModified(true);
    if (ctx.onDocumentModified) {
        ctx.onDocumentModified(bounds);
    }
}

void SelectTool::ApplyNewSelection(ToolContext& ctx) {
    if (!ctx.doc) {
        return;
    }

    core::SelectionMask& sel = ctx.doc->Selection();
    core::SelectionMask beforeSel = sel;

    if (m_mode == ToolId::SelectRect) {
        const float dx = std::abs(m_selCurrent.x - m_selStart.x);
        const float dy = std::abs(m_selCurrent.y - m_selStart.y);
        if (dx < 1.0f && dy < 1.0f) {
            if (m_combineMode == core::CombineMode::Replace) {
                sel.Clear();
            }
        } else {
            const core::RectI rect = NormalizedRect(m_selStart, m_selCurrent);
            sel.SetRect(rect, m_combineMode);
        }
    } else {
        if (m_lassoPoints.size() < 3) {
            if (m_combineMode == core::CombineMode::Replace) {
                sel.Clear();
            }
        } else {
            sel.SetPolygon(m_lassoPoints, m_combineMode);
        }
    }

    core::SelectionMask afterSel = sel;
    const bool changed = (beforeSel.HasSelection() != afterSel.HasSelection()) ||
                         (beforeSel.Data() != afterSel.Data());
    if (changed) {
        if (ctx.history) {
            ctx.history->Push(std::make_unique<core::SelectionChangeCommand>(
                std::move(beforeSel),
                std::move(afterSel),
                Name()));
        }
        ctx.doc->SetModified(true);
        if (ctx.onSelectionChanged) {
            ctx.onSelectionChanged();
        }
    }
}

void SelectTool::ResetFloatingState() noexcept {
    m_hasFloating = false;
    m_dragMode = DragMode::None;
    m_activeHandle = Handle::None;
    m_dragStartRect = core::RectI{};
    m_floatingRect = core::RectI{};
    m_floatingOrigPixels = core::PixelBuffer{};
    m_floatingBuffer = core::PixelBuffer{};
    m_liftLayerId = 0;
    m_liftBeforeRect = core::RectI{};
    m_liftBeforeSlice = core::PixelBuffer{};
}

} // namespace mypaint::tools
