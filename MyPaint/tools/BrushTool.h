#pragma once

#include "ITool.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace mypaint::tools {

class BrushTool final : public ITool {
public:
    explicit BrushTool(ToolId mode = ToolId::Brush);

    ToolId Id() const noexcept override { return m_mode; }
    const wchar_t* Name() const noexcept override;

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    void Commit(ToolContext& ctx) override;
    void Cancel(ToolContext& ctx) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return m_active; }

    void SetMode(ToolId mode) noexcept;
    ToolId Mode() const noexcept { return m_mode; }

    void SetSize(int32_t size) noexcept;
    int32_t Size() const noexcept;

    void SetOpacity(float opacity) noexcept;
    float Opacity() const noexcept { return m_opacity; }

    void SetBrushStyle(BrushStyle style) noexcept { m_style = style; }
    BrushStyle Style() const noexcept { return m_style; }

    void SetAntiAlias(bool antiAlias) noexcept { m_antiAlias = antiAlias; }
    bool AntiAlias() const noexcept { return m_antiAlias; }

    void SetAngleDeg(float angleDeg) noexcept;
    float AngleDeg() const noexcept { return m_angleDeg; }

private:
    static constexpr int32_t kTileSize = 64;

    void StampSegment(ToolContext& ctx, core::PointF p0, core::PointF p1);
    void StampDab(ToolContext& ctx, float cx, float cy);
    void StampAirbrushDab(ToolContext& ctx, float cx, float cy);
    void StampPixel(core::PixelBuffer& buf, const core::SelectionMask& sel, bool hasSel, int32_t px, int32_t py, float dabCov);

    void EnsureTileCaptured(const core::PixelBuffer& buf, int32_t tx, int32_t ty);
    void ResolveTile(const core::PixelBuffer& buf, int32_t tx, int32_t ty);

    float NextRand01() noexcept;
    void ResetStrokeState() noexcept;

    ToolId m_mode = ToolId::Brush;
    int32_t m_brushSize = 12;
    int32_t m_pencilSize = 2;
    int32_t m_eraserSize = 16;
    float m_opacity = 1.0f;
    BrushStyle m_style = BrushStyle::Round;
    bool m_antiAlias = false;
    float m_angleDeg = 45.0f;

    bool m_active = false;
    bool m_hasHover = false;
    uint64_t m_activeLayerId = 0;
    core::ColorBGRA m_strokeColor{0, 0, 0, 255};
    core::PointF m_lastPos{};
    core::RectI m_dirtyRect{};
    uint64_t m_rngState = 0x9E3779B97F4A7C15ULL;

    std::unordered_map<uint64_t, core::PixelBuffer> m_beforeTiles;
    std::unordered_map<uint64_t, std::vector<float>> m_strokeCovTiles;
    bool m_hasCachedTile = false;
    uint64_t m_cachedTileKey = 0;
    core::PixelBuffer* m_cachedBeforeTile = nullptr;
    std::vector<float>* m_cachedCovTile = nullptr;
};

} // namespace mypaint::tools
