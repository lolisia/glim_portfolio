#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d2d1.h>

#include <cstdint>

namespace mypaint::ui {

enum class ThemeMode : uint8_t {
    Light = 0,
    Dark = 1
};

struct ThemePalette {
    uint32_t workspaceBg = 0;
    uint32_t panelSurface = 0;
    uint32_t elevatedSurface = 0;
    uint32_t hairlineBorder = 0;
    uint32_t textPrimary = 0;
    uint32_t textSecondary = 0;
    uint32_t checkerLight = 0;
    uint32_t checkerDark = 0;
    uint32_t accentCobalt = 0;
    uint32_t fgMarkerGreen = 0;
    uint32_t bgMarkerRed = 0;
};

class Theme {
public:
    Theme() noexcept = default;
    explicit Theme(ThemeMode mode) noexcept;

    ThemeMode Mode() const noexcept;
    void SetMode(ThemeMode mode) noexcept;
    void ToggleMode() noexcept;
    bool IsDark() const noexcept;

    const ThemePalette& Palette() const noexcept;
    static const ThemePalette& GetPalette(ThemeMode mode) noexcept;

    static constexpr uint8_t Red(uint32_t rgb) noexcept {
        return static_cast<uint8_t>((rgb >> 16) & 0xFFu);
    }

    static constexpr uint8_t Green(uint32_t rgb) noexcept {
        return static_cast<uint8_t>((rgb >> 8) & 0xFFu);
    }

    static constexpr uint8_t Blue(uint32_t rgb) noexcept {
        return static_cast<uint8_t>(rgb & 0xFFu);
    }

    static constexpr D2D1_COLOR_F ToD2DColorF(uint32_t rgb, float alpha = 1.0f) noexcept {
        const float clampedAlpha = (alpha < 0.0f) ? 0.0f : ((alpha > 1.0f) ? 1.0f : alpha);
        return D2D1_COLOR_F{
            static_cast<float>(Red(rgb)) / 255.0f,
            static_cast<float>(Green(rgb)) / 255.0f,
            static_cast<float>(Blue(rgb)) / 255.0f,
            clampedAlpha
        };
    }

    static constexpr COLORREF ToColorRef(uint32_t rgb) noexcept {
        return static_cast<COLORREF>(Red(rgb)) |
               (static_cast<COLORREF>(Green(rgb)) << 8) |
               (static_cast<COLORREF>(Blue(rgb)) << 16);
    }

    static constexpr uint32_t ToColorBGRA(uint32_t rgb, uint8_t alpha = 255) noexcept {
        return (static_cast<uint32_t>(alpha) << 24) |
               (static_cast<uint32_t>(Red(rgb)) << 16) |
               (static_cast<uint32_t>(Green(rgb)) << 8) |
               static_cast<uint32_t>(Blue(rgb));
    }

    static double RelativeLuminance(uint32_t rgb) noexcept;
    static double ContrastRatio(uint32_t fgRgb, uint32_t bgRgb) noexcept;

private:
    ThemeMode m_mode = ThemeMode::Light;
};

} // namespace mypaint::ui
