#pragma once

#include "ITool.h"

#include <cstdint>
#include <vector>

namespace mypaint::tools {

class SelectTool final : public ITool {
public:
    explicit SelectTool(ToolId mode = ToolId::SelectRect);

    ToolId Id() const noexcept override { return m_mode; }
    const wchar_t* Name() const noexcept override;

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    bool OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) override;
    void Commit(ToolContext& ctx) override;
    void Cancel(ToolContext& ctx) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return m_dragMode != DragMode::None || m_hasFloating; }

    void SetMode(ToolId mode) noexcept;
    ToolId Mode() const noexcept { return m_mode; }

    void SetInterpolation(core::ResizeInterpolation interp) noexcept { m_interpolation = interp; }
    core::ResizeInterpolation Interpolation() const noexcept { return m_interpolation; }

    bool HasFloatingSelection() const noexcept { return m_hasFloating; }
    core::RectI FloatingRect() const noexcept { return m_floatingRect; }
    const core::PixelBuffer& FloatingBuffer() const noexcept { return m_floatingBuffer; }
    uint64_t FloatingVersion() const noexcept { return m_floatingVersion; }

    bool DeleteSelection(ToolContext& ctx);

private:
    enum class DragMode : uint8_t {
        None = 0,
        CreateSelection,
        Transform
    };

    enum class Handle : uint8_t {
        None = 0,
        Move,
        NW,
        N,
        NE,
        E,
        SE,
        S,
        SW,
        W
    };

    Handle HitTestFloating(core::PointF docPos) const noexcept;
    void BeginLiftSelection(ToolContext& ctx, const PointerEvent& ev);
    void ApplyNewSelection(ToolContext& ctx);
    void ResetFloatingState() noexcept;

    ToolId m_mode = ToolId::SelectRect;
    core::ResizeInterpolation m_interpolation = core::ResizeInterpolation::Bilinear;

    DragMode m_dragMode = DragMode::None;
    core::CombineMode m_combineMode = core::CombineMode::Replace;
    core::PointF m_selStart{};
    core::PointF m_selCurrent{};
    std::vector<core::PointF> m_lassoPoints;

    bool m_hasFloating = false;
    Handle m_activeHandle = Handle::None;
    core::PointF m_dragStart{};
    core::RectI m_dragStartRect{};
    core::RectI m_floatingRect{};
    core::PixelBuffer m_floatingOrigPixels;
    core::PixelBuffer m_floatingBuffer;

    uint64_t m_liftLayerId = 0;
    core::RectI m_liftBeforeRect{};
    core::PixelBuffer m_liftBeforeSlice;
    uint64_t m_floatingVersion = 0;
};

} // namespace mypaint::tools
