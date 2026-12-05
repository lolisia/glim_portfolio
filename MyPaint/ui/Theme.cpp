#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace mypaint::ui {

namespace {

constexpr ThemePalette kLightPalette{
    0xE8E9ECu, // workspaceBg
    0xF6F7F9u, // panelSurface
    0xFFFFFFu, // elevatedSurface
    0xD8DCE2u, // hairlineBorder
    0x1A1D21u, // textPrimary
    0x5B6370u, // textSecondary
    0xFFFFFFu, // checkerLight
    0xEAECEFu, // checkerDark
    0x2563EBu, // accentCobalt
    0x16A34Au, // fgMarkerGreen
    0xDC2626u  // bgMarkerRed
};

constexpr ThemePalette kDarkPalette{
    0x141619u, // workspaceBg
    0x1E2126u, // panelSurface
    0x272B32u, // elevatedSurface
    0x323740u, // hairlineBorder
    0xECEFF4u, // textPrimary
    0x949CA8u, // textSecondary
    0x2A2E35u, // checkerLight
    0x20242Au, // checkerDark
    0x2563EBu, // accentCobalt
    0x16A34Au, // fgMarkerGreen
    0xDC2626u  // bgMarkerRed
};

double LinearizeChannel(uint8_t channel) noexcept {
    const double srgb = static_cast<double>(channel) / 255.0;
    if (srgb <= 0.04045) {
        return srgb / 12.92;
    }
    return std::pow((srgb + 0.055) / 1.055, 2.4);
}

} // namespace

Theme::Theme(ThemeMode mode) noexcept
    : m_mode(mode) {
}

ThemeMode Theme::Mode() const noexcept {
    return m_mode;
}

void Theme::SetMode(ThemeMode mode) noexcept {
    m_mode = mode;
}

void Theme::ToggleMode() noexcept {
    m_mode = (m_mode == ThemeMode::Light) ? ThemeMode::Dark : ThemeMode::Light;
}

bool Theme::IsDark() const noexcept {
    return m_mode == ThemeMode::Dark;
}

const ThemePalette& Theme::Palette() const noexcept {
    return GetPalette(m_mode);
}

const ThemePalette& Theme::GetPalette(ThemeMode mode) noexcept {
    return (mode == ThemeMode::Dark) ? kDarkPalette : kLightPalette;
}

double Theme::RelativeLuminance(uint32_t rgb) noexcept {
    const double r = LinearizeChannel(Red(rgb));
    const double g = LinearizeChannel(Green(rgb));
    const double b = LinearizeChannel(Blue(rgb));
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double Theme::ContrastRatio(uint32_t fgRgb, uint32_t bgRgb) noexcept {
    const double l1 = RelativeLuminance(fgRgb);
    const double l2 = RelativeLuminance(bgRgb);
    const double lighter = (std::max)(l1, l2);
    const double darker = (std::min)(l1, l2);
    return (lighter + 0.05) / (darker + 0.05);
}

} // namespace mypaint::ui
