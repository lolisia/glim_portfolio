#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>

namespace mypaint::ui {

struct WindowLayout {
    RECT ribbonRect{};
    RECT layerPanelRect{};
    RECT statusBarRect{};
    RECT canvasRect{};
    int rulerThicknessPx = 0;

    static WindowLayout Compute(int clientW, int clientH, UINT dpi, bool showLayers = true) noexcept;
};

struct LayoutMetrics {
    static constexpr int ribbonHeightDip = 96;
    static constexpr int layerPanelWidthDip = 248;
    static constexpr int statusBarHeightDip = 28;
    static constexpr int rulerThicknessDip = 20;

    static int ScaleDip(int dip, UINT dpi) noexcept;
    static float ScaleDipF(float dip, UINT dpi) noexcept;
    static WindowLayout Compute(int clientW, int clientH, UINT dpi, bool showLayers = true) noexcept;
};

} // namespace mypaint::ui
