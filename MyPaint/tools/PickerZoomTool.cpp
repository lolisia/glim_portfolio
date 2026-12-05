#include "PickerZoomTool.h"

#include <algorithm>
#include <cmath>

namespace mypaint::tools {

PickerZoomTool::PickerZoomTool(ToolId mode) {
    SetMode(mode);
}

const wchar_t* PickerZoomTool::Name() const noexcept {
    return (m_mode == ToolId::Zoom) ? L"Zoom" : L"Color Picker";
}

void PickerZoomTool::SetMode(ToolId mode) noexcept {
    if (mode != ToolId::Picker && mode != ToolId::Zoom) {
        mode = ToolId::Picker;
    }
    m_mode = mode;
    m_active = false;
}

void PickerZoomTool::SetCurrentZoom(float zoom) noexcept {
    m_currentZoom = (std::max)(kZoomLevels.front(), (std::min)(kZoomLevels.back(), zoom));
}

void PickerZoomTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    if (m_mode == ToolId::Picker) {
        m_active = true;
        SampleAt(ctx, ev);
        return;
    }

    // ToolId::Zoom
    float nextZoom = m_currentZoom;
    if (ev.button == 1) {
        // Zoom out: find highest level strictly below current
        for (auto it = kZoomLevels.rbegin(); it != kZoomLevels.rend(); ++it) {
            if (*it < m_currentZoom - 1e-4f) {
                nextZoom = *it;
                break;
            }
        }
        if (m_currentZoom <= kZoomLevels.front() + 1e-4f) {
            nextZoom = kZoomLevels.front();
        }
    } else {
        // Zoom in: find lowest level strictly above current
        for (float lvl : kZoomLevels) {
            if (lvl > m_currentZoom + 1e-4f) {
                nextZoom = lvl;
                break;
            }
        }
        if (m_currentZoom >= kZoomLevels.back() - 1e-4f) {
            nextZoom = kZoomLevels.back();
        }
    }

    m_currentZoom = nextZoom;
    if (ctx.onZoomRequested) {
        ctx.onZoomRequested(m_currentZoom, ev.docPos);
    }
}

void PickerZoomTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    if (m_mode == ToolId::Picker && m_active) {
        SampleAt(ctx, ev);
    }
}

void PickerZoomTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    (void)ev;
    m_active = false;
}

void PickerZoomTool::BuildOverlay(OverlayDrawList& out) const {
    (void)out;
}

void PickerZoomTool::SampleAt(ToolContext& ctx, const PointerEvent& ev) const {
    if (!ctx.doc) {
        return;
    }
    const int32_t x = static_cast<int32_t>(std::floor(ev.docPos.x));
    const int32_t y = static_cast<int32_t>(std::floor(ev.docPos.y));
    if (x < 0 || x >= ctx.doc->Width() || y < 0 || y >= ctx.doc->Height()) {
        return;
    }

    const core::ColorBGRA picked = m_sampleAllLayers
        ? ctx.doc->SampleCompositePixel(x, y)
        : ctx.doc->SampleActiveLayerPixel(x, y);

    const bool isPrimary = (ev.button != 1);
    if (ctx.onColorPicked) {
        ctx.onColorPicked(picked, isPrimary);
    }
}

} // namespace mypaint::tools
