#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "LayoutMetrics.h"

#include <algorithm>

namespace mypaint::ui {

int LayoutMetrics::ScaleDip(int dip, UINT dpi) noexcept {
    const UINT safeDpi = (dpi == 0) ? 96u : dpi;
    return ::MulDiv(dip, static_cast<int>(safeDpi), 96);
}

float LayoutMetrics::ScaleDipF(float dip, UINT dpi) noexcept {
    const UINT safeDpi = (dpi == 0) ? 96u : dpi;
    return dip * (static_cast<float>(safeDpi) / 96.0f);
}

WindowLayout LayoutMetrics::Compute(int clientW, int clientH, UINT dpi, bool showLayers) noexcept {
    const int safeW = (std::max)(0, clientW);
    const int safeH = (std::max)(0, clientH);

    const int desiredRibbonH = (std::max)(0, ScaleDip(ribbonHeightDip, dpi));
    const int desiredStatusH = (std::max)(0, ScaleDip(statusBarHeightDip, dpi));
    const int desiredLayerW = showLayers ? (std::max)(0, ScaleDip(layerPanelWidthDip, dpi)) : 0;

    const int actualRibbonH = (std::min)(desiredRibbonH, safeH);
    const int remainingH = safeH - actualRibbonH;
    const int actualStatusH = (std::min)(desiredStatusH, remainingH);

    const int middleTop = actualRibbonH;
    const int middleBottom = safeH - actualStatusH;

    const int actualLayerW = showLayers ? (std::min)(desiredLayerW, safeW) : 0;
    const int canvasRight = safeW - actualLayerW;

    WindowLayout layout{};
    layout.ribbonRect = RECT{ 0, 0, safeW, actualRibbonH };
    layout.statusBarRect = RECT{ 0, middleBottom, safeW, safeH };
    layout.canvasRect = RECT{ 0, middleTop, canvasRight, middleBottom };
    layout.layerPanelRect = RECT{ canvasRight, middleTop, safeW, middleBottom };
    layout.rulerThicknessPx = (std::max)(0, ScaleDip(rulerThicknessDip, dpi));
    return layout;
}

WindowLayout WindowLayout::Compute(int clientW, int clientH, UINT dpi, bool showLayers) noexcept {
    return LayoutMetrics::Compute(clientW, clientH, dpi, showLayers);
}

} // namespace mypaint::ui
