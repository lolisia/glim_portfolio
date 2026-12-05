#pragma once

#include "ITool.h"

#include <cstdint>

namespace mypaint::tools {

class FillTool final : public ITool {
public:
    FillTool() = default;

    ToolId Id() const noexcept override { return ToolId::Fill; }
    const wchar_t* Name() const noexcept override { return L"Fill"; }

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return false; }

    void SetTolerance(int32_t tolerance) noexcept;
    int32_t Tolerance() const noexcept { return m_tolerance; }

private:
    int32_t m_tolerance = 32;
};

} // namespace mypaint::tools
