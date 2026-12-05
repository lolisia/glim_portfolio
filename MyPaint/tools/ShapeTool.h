#pragma once

#include "ITool.h"

#include <cstdint>
#include <vector>

namespace mypaint::tools {

class ShapeTool final : public ITool {
public:
    ShapeTool() = default;

    ToolId Id() const noexcept override { return ToolId::Shape; }
    const wchar_t* Name() const noexcept override { return L"Shape"; }

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    bool OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) override;
    void Commit(ToolContext& ctx) override;
    void Cancel(ToolContext& ctx) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return m_phase != Phase::Idle; }

    void SetShapeKind(ShapeKind kind) noexcept;
    ShapeKind GetShapeKind() const noexcept { return m_kind; }

    void SetStrokeWidth(int32_t width) noexcept;
    int32_t StrokeWidth() const noexcept { return m_strokeWidth; }

    void SetHasStroke(bool hasStroke) noexcept { m_hasStroke = hasStroke; }
    bool HasStroke() const noexcept { return m_hasStroke; }

    void SetHasFill(bool hasFill) noexcept { m_hasFill = hasFill; }
    bool HasFill() const noexcept { return m_hasFill; }

    void SetAntiAlias(bool antiAlias) noexcept { m_antiAlias = antiAlias; }
    bool AntiAlias() const noexcept { return m_antiAlias; }

    void SetCornerRadius(float radius) noexcept { m_cornerRadius = (radius < 0.0f) ? 0.0f : radius; }
    float CornerRadius() const noexcept { return m_cornerRadius; }

private:
    enum class Phase : uint8_t {
        Idle = 0,
        DragBox,
        BezierDragEnd,
        BezierWaitCtrl1,
        BezierDragCtrl1,
        BezierWaitCtrl2,
        BezierDragCtrl2,
        PolygonActive
    };

    core::PointF ApplyShiftConstraint(core::PointF anchor, core::PointF pt) const noexcept;
    void BuildPolygonVertices(std::vector<core::PointF>& outVerts) const;
    void BuildBezierSamples(std::vector<core::PointF>& outPts, int32_t segments = 48) const;
    float EffectiveCornerRadius(float w, float h) const noexcept;
    void ResetState() noexcept;

    ShapeKind m_kind = ShapeKind::Rectangle;
    int32_t m_strokeWidth = 2;
    bool m_hasStroke = true;
    bool m_hasFill = false;
    bool m_antiAlias = true;
    float m_cornerRadius = 0.0f;

    Phase m_phase = Phase::Idle;
    core::ColorBGRA m_strokeColor{0, 0, 0, 255};
    core::ColorBGRA m_fillColor{255, 255, 255, 255};

    core::PointF m_start{};
    core::PointF m_end{};

    core::PointF m_p0{};
    core::PointF m_p1{};
    core::PointF m_p2{};
    core::PointF m_p3{};

    std::vector<core::PointF> m_polyPoints;
    bool m_polyDragging = false;
};

} // namespace mypaint::tools
