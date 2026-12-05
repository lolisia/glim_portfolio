#pragma once

#include "ITool.h"

#include <cstdint>
#include <vector>

namespace mypaint::tools {

enum class ColorDistanceMetric : uint8_t {
    RgbEuclidean = 0,
    CieLabDeltaE76
};

struct MagicWandOptions {
    int tolerance = 32;            // [0, 255]
    bool contiguous = true;        // true = non-recursive 4-dir BFS, false = global scan
    bool sampleAllLayers = false;  // true = composite, false = active layer
    ColorDistanceMetric metric = ColorDistanceMetric::RgbEuclidean;
    float featherPx = 0.0f;        // [0.0f, 10.0f]
    core::CombineMode combineMode = core::CombineMode::Replace;
};

// Pure testable core function (no Document required)
bool ComputeMagicWandMask(
    const core::PixelBuffer& source,
    int32_t seedX,
    int32_t seedY,
    const MagicWandOptions& opts,
    std::vector<uint8_t>& outAlphaMask);

class MagicWandTool final : public ITool {
public:
    MagicWandTool() = default;

    ToolId Id() const noexcept override { return ToolId::MagicWand; }
    const wchar_t* Name() const noexcept override { return L"Magic Wand"; }

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    bool OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return false; }

    void SetOptions(const MagicWandOptions& opts) noexcept;
    const MagicWandOptions& Options() const noexcept { return m_options; }

    void SetTolerance(int tolerance) noexcept;
    int Tolerance() const noexcept { return m_options.tolerance; }

    void SetContiguous(bool contiguous) noexcept { m_options.contiguous = contiguous; }
    bool Contiguous() const noexcept { return m_options.contiguous; }

    void SetSampleAllLayers(bool sampleAll) noexcept { m_options.sampleAllLayers = sampleAll; }
    bool SampleAllLayers() const noexcept { return m_options.sampleAllLayers; }

    void SetMetric(ColorDistanceMetric metric) noexcept { m_options.metric = metric; }
    ColorDistanceMetric Metric() const noexcept { return m_options.metric; }

    void SetFeatherPx(float featherPx) noexcept;
    float FeatherPx() const noexcept { return m_options.featherPx; }

    void SetCombineMode(core::CombineMode mode) noexcept { m_options.combineMode = mode; }
    core::CombineMode CombineMode() const noexcept { return m_options.combineMode; }

private:
    MagicWandOptions m_options{};
};

} // namespace mypaint::tools
