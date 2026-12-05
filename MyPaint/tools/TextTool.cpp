#include "TextTool.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace mypaint::tools {

namespace {

constexpr uint32_t kVkBack = 0x08;
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;

} // namespace

void TextTool::SetFontFamily(std::wstring family) {
    if (!family.empty()) {
        m_fontFamily = std::move(family);
    }
}

void TextTool::SetFontSizePt(float sizePt) noexcept {
    m_fontSizePt = (std::max)(6.0f, (std::min)(256.0f, sizePt));
}

core::RectI TextTool::MakeDefaultBox(const ToolContext& ctx, core::PointF pos) const noexcept {
    const int32_t x = static_cast<int32_t>(std::floor(pos.x));
    const int32_t y = static_cast<int32_t>(std::floor(pos.y));
    int32_t w = 220;
    const int32_t scaledLineH = static_cast<int32_t>(std::ceil(m_fontSizePt * (96.0f / 72.0f) * 1.5f));
    int32_t h = (std::max)(48, scaledLineH);
    if (ctx.doc) {
        if (ctx.doc->Width() > x + 32) {
            w = (std::min)(w, ctx.doc->Width() - x);
        }
        if (ctx.doc->Height() > y + 24) {
            h = (std::min)(h, ctx.doc->Height() - y);
        }
    }
    return core::RectI{x, y, (std::max)(32, w), (std::max)(24, h)};
}

void TextTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    const int32_t px = static_cast<int32_t>(std::floor(ev.docPos.x));
    const int32_t py = static_cast<int32_t>(std::floor(ev.docPos.y));

    if (m_editing) {
        if (m_editBox.Contains(px, py)) {
            return;
        }
        Commit(ctx);
    }

    if (!ctx.doc) {
        return;
    }
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        return;
    }

    m_editing = true;
    m_draggingBox = true;
    m_dragStart = ev.docPos;
    m_editBox = MakeDefaultBox(ctx, ev.docPos);
    m_text.clear();
    m_textColor = (ev.button == 1) ? ctx.secondaryColor : ctx.primaryColor;
}

void TextTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    if (!m_editing || !m_draggingBox) {
        return;
    }

    const int32_t x0 = static_cast<int32_t>(std::floor((std::min)(m_dragStart.x, ev.docPos.x)));
    const int32_t y0 = static_cast<int32_t>(std::floor((std::min)(m_dragStart.y, ev.docPos.y)));
    const int32_t x1 = static_cast<int32_t>(std::ceil((std::max)(m_dragStart.x, ev.docPos.x)));
    const int32_t y1 = static_cast<int32_t>(std::ceil((std::max)(m_dragStart.y, ev.docPos.y)));
    const int32_t w = x1 - x0;
    const int32_t h = y1 - y0;

    if (w >= 8 && h >= 8) {
        m_editBox = core::RectI{x0, y0, w, h};
    }
}

void TextTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    OnPointerMove(ctx, ev);
    m_draggingBox = false;
}

bool TextTool::OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) {
    (void)ctrl;
    (void)alt;
    if (!m_editing) {
        return false;
    }

    if (vkCode == kVkEscape) {
        Cancel(ctx);
        return true;
    }
    if (vkCode == kVkBack) {
        if (!m_text.empty()) {
            m_text.pop_back();
        }
        return true;
    }
    if (vkCode == kVkReturn) {
        if (shift) {
            m_text.push_back(L'\n');
        } else {
            Commit(ctx);
        }
        return true;
    }
    return false;
}

bool TextTool::OnChar(ToolContext& ctx, wchar_t ch) {
    (void)ctx;
    if (!m_editing) {
        return false;
    }
    if (ch == L'\b') {
        if (!m_text.empty()) {
            m_text.pop_back();
        }
        return true;
    }
    if (ch == L'\r' || ch == L'\n') {
        m_text.push_back(L'\n');
        return true;
    }
    if (ch >= 32) {
        m_text.push_back(ch);
        return true;
    }
    return false;
}

void TextTool::Commit(ToolContext& ctx) {
    if (!m_editing) {
        return;
    }
    m_editing = false;
    m_draggingBox = false;

    if (m_text.empty() || !ctx.doc || !ctx.textRasterizer) {
        m_text.clear();
        return;
    }

    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        m_text.clear();
        return;
    }

    const int32_t maxW = (std::max)(1, m_editBox.w);
    const int32_t maxH = (std::max)(1, m_editBox.h);
    const core::PixelBuffer rasterized = ctx.textRasterizer->Rasterize(
        m_text,
        m_fontFamily,
        m_fontSizePt,
        m_bold,
        m_italic,
        m_underline,
        m_textColor,
        maxW,
        maxH);

    m_text.clear();

    if (!rasterized.IsValid()) {
        return;
    }

    const core::RectI docBounds{0, 0, layer->buffer.Width(), layer->buffer.Height()};
    const core::RectI dstRect = core::RectI{
        m_editBox.x,
        m_editBox.y,
        rasterized.Width(),
        rasterized.Height()
    }.Intersect(docBounds);

    if (dstRect.IsEmpty()) {
        return;
    }

    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();

    core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(dstRect);

    bool anyChanged = false;
    for (int32_t dy = 0; dy < dstRect.h; ++dy) {
        const int32_t dstY = dstRect.y + dy;
        const int32_t srcY = dstY - m_editBox.y;
        for (int32_t dx = 0; dx < dstRect.w; ++dx) {
            const int32_t dstX = dstRect.x + dx;
            const int32_t srcX = dstX - m_editBox.x;
            const core::ColorBGRA sp = rasterized.GetPixel(srcX, srcY);
            if (sp.a == 0) {
                continue;
            }
            const float selFactor = hasSel ? (static_cast<float>(sel.GetAlpha(dstX, dstY)) / 255.0f) : 1.0f;
            if (selFactor <= 0.0f) {
                continue;
            }
            layer->buffer.BlendPixel(dstX, dstY, sp, selFactor);
            anyChanged = true;
        }
    }

    if (!anyChanged) {
        layer->buffer.ClearDirty();
        return;
    }

    core::PixelBuffer afterSlice = layer->buffer.CopyRegion(dstRect);
    layer->buffer.ClearDirty();

    if (ctx.history) {
        ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
            layer->id,
            dstRect,
            std::move(beforeSlice),
            std::move(afterSlice),
            L"Text"));
    }

    ctx.doc->Composite(dstRect);
    ctx.doc->SetModified(true);
    if (ctx.onDocumentModified) {
        ctx.onDocumentModified(dstRect);
    }
}

void TextTool::Cancel(ToolContext& ctx) {
    (void)ctx;
    m_editing = false;
    m_draggingBox = false;
    m_text.clear();
}

void TextTool::BuildOverlay(OverlayDrawList& out) const {
    if (!m_editing) {
        return;
    }
    out.textEditBox = m_editBox;
    out.textPreview = m_text;
    out.rects.push_back(OverlayDrawList::RectBox{
        m_editBox,
        core::ColorBGRA{235, 99, 37, 220},
        core::ColorBGRA{0, 0, 0, 0},
        1.0f,
        0.0f,
        true
    });
}

} // namespace mypaint::tools
