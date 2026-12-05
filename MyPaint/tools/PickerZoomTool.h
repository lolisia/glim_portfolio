#pragma once

#include "ITool.h"

#include <array>
#include <cstdint>

namespace mypaint::tools {

class PickerZoomTool final : public ITool {
public:
    static constexpr std::array<float, 10> kZoomLevels{
        0.125f, 0.25f, 0.50f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f
    };

    explicit PickerZoomTool(ToolId mode = ToolId::Picker);

    ToolId Id() const noexcept override { return m_mode; }
    const wchar_t* Name() const noexcept override;

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return m_active; }

    void SetMode(ToolId mode) noexcept;
    ToolId Mode() const noexcept { return m_mode; }

    void SetSampleAllLayers(bool sampleAll) noexcept { m_sampleAllLayers = sampleAll; }
    bool SampleAllLayers() const noexcept { return m_sampleAllLayers; }

    void SetCurrentZoom(float zoom) noexcept;
    float CurrentZoom() const noexcept { return m_currentZoom; }

private:
    void SampleAt(ToolContext& ctx, const PointerEvent& ev) const;

    ToolId m_mode = ToolId::Picker;
    bool m_sampleAllLayers = true;
    float m_currentZoom = 1.0f;
    bool m_active = false;
};

} // namespace mypaint::tools
