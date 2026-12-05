#include "TestHarness.h"

#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"
#include "ui/controls/ControlMath.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using namespace mypaint::ui;
using namespace mypaint::ui::controls;

namespace {

bool RectsOverlap(const RECT& a, const RECT& b) noexcept {
    if (a.right <= a.left || a.bottom <= a.top || b.right <= b.left || b.bottom <= b.top) {
        return false;
    }
    const long interLeft = (a.left > b.left) ? a.left : b.left;
    const long interTop = (a.top > b.top) ? a.top : b.top;
    const long interRight = (a.right < b.right) ? a.right : b.right;
    const long interBottom = (a.bottom < b.bottom) ? a.bottom : b.bottom;
    return (interRight > interLeft) && (interBottom > interTop);
}

bool IsNonInverted(const RECT& r) noexcept {
    return r.right >= r.left && r.bottom >= r.top;
}

bool IsPositiveArea(const RECT& r) noexcept {
    return r.right > r.left && r.bottom > r.top;
}

long long RectArea(const RECT& r) noexcept {
    if (!IsPositiveArea(r)) {
        return 0;
    }
    return static_cast<long long>(r.right - r.left) * static_cast<long long>(r.bottom - r.top);
}

void VerifyPartition(const WindowLayout& layout, int clientW, int clientH, bool showLayers) {
    ASSERT_TRUE(IsNonInverted(layout.ribbonRect));
    ASSERT_TRUE(IsNonInverted(layout.statusBarRect));
    ASSERT_TRUE(IsNonInverted(layout.canvasRect));
    ASSERT_TRUE(IsNonInverted(layout.layerPanelRect));

    ASSERT_TRUE(IsPositiveArea(layout.ribbonRect));
    ASSERT_TRUE(IsPositiveArea(layout.statusBarRect));
    ASSERT_TRUE(IsPositiveArea(layout.canvasRect));
    if (showLayers) {
        ASSERT_TRUE(IsPositiveArea(layout.layerPanelRect));
    } else {
        ASSERT_EQ(layout.layerPanelRect.left, layout.layerPanelRect.right);
        ASSERT_EQ(RectArea(layout.layerPanelRect), 0LL);
    }

    // All bounds must stay within [0, clientW] x [0, clientH].
    const RECT allRects[] = {
        layout.ribbonRect,
        layout.statusBarRect,
        layout.canvasRect,
        layout.layerPanelRect
    };
    for (const RECT& r : allRects) {
        ASSERT_TRUE(r.left >= 0 && r.top >= 0);
        ASSERT_TRUE(r.right <= clientW && r.bottom <= clientH);
    }

    // Pairwise disjoint.
    for (size_t i = 0; i < 4; ++i) {
        for (size_t j = i + 1; j < 4; ++j) {
            ASSERT_FALSE(RectsOverlap(allRects[i], allRects[j]));
        }
    }

    // Exact area sum == clientW * clientH (complete partition with zero gaps).
    const long long totalArea =
        RectArea(layout.ribbonRect) +
        RectArea(layout.statusBarRect) +
        RectArea(layout.canvasRect) +
        RectArea(layout.layerPanelRect);
    const long long expectedArea = static_cast<long long>(clientW) * static_cast<long long>(clientH);
    ASSERT_EQ(totalArea, expectedArea);

    // Alignment edges.
    ASSERT_EQ(layout.ribbonRect.left, 0L);
    ASSERT_EQ(layout.ribbonRect.top, 0L);
    ASSERT_EQ(layout.ribbonRect.right, static_cast<long>(clientW));

    ASSERT_EQ(layout.statusBarRect.left, 0L);
    ASSERT_EQ(layout.statusBarRect.right, static_cast<long>(clientW));
    ASSERT_EQ(layout.statusBarRect.bottom, static_cast<long>(clientH));

    ASSERT_EQ(layout.canvasRect.top, layout.ribbonRect.bottom);
    ASSERT_EQ(layout.canvasRect.bottom, layout.statusBarRect.top);
    ASSERT_EQ(layout.canvasRect.left, 0L);
    ASSERT_EQ(layout.canvasRect.right, layout.layerPanelRect.left);

    ASSERT_EQ(layout.layerPanelRect.top, layout.ribbonRect.bottom);
    ASSERT_EQ(layout.layerPanelRect.bottom, layout.statusBarRect.top);
    ASSERT_EQ(layout.layerPanelRect.right, static_cast<long>(clientW));
}

} // namespace

// ============================================================================
// Theme Tests
// ============================================================================

TEST_CASE(Theme_LightAndDarkExactHexTokens) {
    const ThemePalette& light = Theme::GetPalette(ThemeMode::Light);
    ASSERT_EQ(light.workspaceBg, 0xE8E9ECu);
    ASSERT_EQ(light.panelSurface, 0xF6F7F9u);
    ASSERT_EQ(light.elevatedSurface, 0xFFFFFFu);
    ASSERT_EQ(light.hairlineBorder, 0xD8DCE2u);
    ASSERT_EQ(light.textPrimary, 0x1A1D21u);
    ASSERT_EQ(light.textSecondary, 0x5B6370u);
    ASSERT_EQ(light.checkerLight, 0xFFFFFFu);
    ASSERT_EQ(light.checkerDark, 0xEAECEFu);
    ASSERT_EQ(light.accentCobalt, 0x2563EBu);
    ASSERT_EQ(light.fgMarkerGreen, 0x16A34Au);
    ASSERT_EQ(light.bgMarkerRed, 0xDC2626u);

    const ThemePalette& dark = Theme::GetPalette(ThemeMode::Dark);
    ASSERT_EQ(dark.workspaceBg, 0x141619u);
    ASSERT_EQ(dark.panelSurface, 0x1E2126u);
    ASSERT_EQ(dark.elevatedSurface, 0x272B32u);
    ASSERT_EQ(dark.hairlineBorder, 0x323740u);
    ASSERT_EQ(dark.textPrimary, 0xECEFF4u);
    ASSERT_EQ(dark.textSecondary, 0x949CA8u);
    ASSERT_EQ(dark.checkerLight, 0x2A2E35u);
    ASSERT_EQ(dark.checkerDark, 0x20242Au);
    ASSERT_EQ(dark.accentCobalt, 0x2563EBu);
    ASSERT_EQ(dark.fgMarkerGreen, 0x16A34Au);
    ASSERT_EQ(dark.bgMarkerRed, 0xDC2626u);
}

TEST_CASE(Theme_WcagContrastRatio) {
    const ThemePalette& light = Theme::GetPalette(ThemeMode::Light);
    const ThemePalette& dark = Theme::GetPalette(ThemeMode::Dark);

    // WCAG AA normal text requires >= 4.5:1 contrast.
    ASSERT_TRUE(Theme::ContrastRatio(light.textPrimary, light.panelSurface) >= 4.5);
    ASSERT_TRUE(Theme::ContrastRatio(light.textPrimary, light.elevatedSurface) >= 4.5);
    ASSERT_TRUE(Theme::ContrastRatio(dark.textPrimary, dark.panelSurface) >= 4.5);
    ASSERT_TRUE(Theme::ContrastRatio(dark.textPrimary, dark.elevatedSurface) >= 4.5);

    // ContrastRatio should be symmetric and range from 1.0 (identical) to 21.0 (black/white).
    ASSERT_NEAR(Theme::ContrastRatio(0x000000u, 0xFFFFFFu), 21.0, 1e-6);
    ASSERT_NEAR(Theme::ContrastRatio(0xFFFFFFu, 0x000000u), 21.0, 1e-6);
    ASSERT_NEAR(Theme::ContrastRatio(0x2563EBu, 0x2563EBu), 1.0, 1e-6);

    ASSERT_NEAR(Theme::RelativeLuminance(0x000000u), 0.0, 1e-9);
    ASSERT_NEAR(Theme::RelativeLuminance(0xFFFFFFu), 1.0, 1e-9);
}

TEST_CASE(Theme_ModeToggleAndColorHelpers) {
    Theme theme;
    ASSERT_EQ(theme.Mode(), ThemeMode::Light);
    ASSERT_FALSE(theme.IsDark());
    ASSERT_EQ(theme.Palette().workspaceBg, 0xE8E9ECu);

    theme.ToggleMode();
    ASSERT_EQ(theme.Mode(), ThemeMode::Dark);
    ASSERT_TRUE(theme.IsDark());
    ASSERT_EQ(theme.Palette().workspaceBg, 0x141619u);

    theme.ToggleMode();
    ASSERT_EQ(theme.Mode(), ThemeMode::Light);
    ASSERT_FALSE(theme.IsDark());

    theme.SetMode(ThemeMode::Dark);
    ASSERT_TRUE(theme.IsDark());

    Theme explicitDark(ThemeMode::Dark);
    ASSERT_TRUE(explicitDark.IsDark());

    // Channel extraction and conversions for 0x2563EB (R=0x25=37, G=0x63=99, B=0xEB=235)
    ASSERT_EQ(Theme::Red(0x2563EBu), static_cast<uint8_t>(0x25u));
    ASSERT_EQ(Theme::Green(0x2563EBu), static_cast<uint8_t>(0x63u));
    ASSERT_EQ(Theme::Blue(0x2563EBu), static_cast<uint8_t>(0xEBu));

    const D2D1_COLOR_F d2d = Theme::ToD2DColorF(0x2563EBu, 0.5f);
    ASSERT_NEAR(d2d.r, 37.0f / 255.0f, 1e-6);
    ASSERT_NEAR(d2d.g, 99.0f / 255.0f, 1e-6);
    ASSERT_NEAR(d2d.b, 235.0f / 255.0f, 1e-6);
    ASSERT_NEAR(d2d.a, 0.5f, 1e-6);

    // Alpha clamping in ToD2DColorF
    ASSERT_NEAR(Theme::ToD2DColorF(0xFFFFFFu, -0.5f).a, 0.0f, 1e-6);
    ASSERT_NEAR(Theme::ToD2DColorF(0xFFFFFFu, 1.5f).a, 1.0f, 1e-6);

    // COLORREF is 0x00BBGGRR
    const COLORREF cref = Theme::ToColorRef(0x2563EBu);
    ASSERT_EQ(cref, RGB(0x25, 0x63, 0xEB));

    // BGRA packed uint32_t: (A << 24) | (R << 16) | (G << 8) | B
    ASSERT_EQ(Theme::ToColorBGRA(0x2563EBu, 0x80u), 0x802563EBu);
    ASSERT_EQ(Theme::ToColorBGRA(0x2563EBu), 0xFF2563EBu);
}

// ============================================================================
// LayoutMetrics Tests
// ============================================================================

TEST_CASE(LayoutMetrics_Dpi96_144_192_WithAndWithoutLayers) {
    struct DpiScenario {
        UINT dpi;
        int clientW;
        int clientH;
        int expectedRibbonH;
        int expectedLayerW;
        int expectedStatusH;
        int expectedRuler;
    };

    const DpiScenario scenarios[] = {
        { 96u,  1280, 800,  96,  248, 28, 20 }, // 100%
        { 144u, 1920, 1200, 144, 372, 42, 30 }, // 150%
        { 192u, 2560, 1600, 192, 496, 56, 40 }  // 200%
    };

    for (const auto& sc : scenarios) {
        ASSERT_EQ(LayoutMetrics::ScaleDip(LayoutMetrics::ribbonHeightDip, sc.dpi), sc.expectedRibbonH);
        ASSERT_EQ(LayoutMetrics::ScaleDip(LayoutMetrics::layerPanelWidthDip, sc.dpi), sc.expectedLayerW);
        ASSERT_EQ(LayoutMetrics::ScaleDip(LayoutMetrics::statusBarHeightDip, sc.dpi), sc.expectedStatusH);
        ASSERT_EQ(LayoutMetrics::ScaleDip(LayoutMetrics::rulerThicknessDip, sc.dpi), sc.expectedRuler);

        // With layers visible
        const WindowLayout withLayers = WindowLayout::Compute(sc.clientW, sc.clientH, sc.dpi, true);
        VerifyPartition(withLayers, sc.clientW, sc.clientH, true);
        ASSERT_EQ(withLayers.ribbonRect.bottom - withLayers.ribbonRect.top, sc.expectedRibbonH);
        ASSERT_EQ(withLayers.statusBarRect.bottom - withLayers.statusBarRect.top, sc.expectedStatusH);
        ASSERT_EQ(withLayers.layerPanelRect.right - withLayers.layerPanelRect.left, sc.expectedLayerW);
        ASSERT_EQ(withLayers.canvasRect.right - withLayers.canvasRect.left, sc.clientW - sc.expectedLayerW);
        ASSERT_EQ(withLayers.canvasRect.bottom - withLayers.canvasRect.top,
                  sc.clientH - sc.expectedRibbonH - sc.expectedStatusH);
        ASSERT_EQ(withLayers.rulerThicknessPx, sc.expectedRuler);

        // Without layers visible
        const WindowLayout noLayers = WindowLayout::Compute(sc.clientW, sc.clientH, sc.dpi, false);
        VerifyPartition(noLayers, sc.clientW, sc.clientH, false);
        ASSERT_EQ(noLayers.ribbonRect.bottom - noLayers.ribbonRect.top, sc.expectedRibbonH);
        ASSERT_EQ(noLayers.statusBarRect.bottom - noLayers.statusBarRect.top, sc.expectedStatusH);
        ASSERT_EQ(noLayers.canvasRect.right - noLayers.canvasRect.left, sc.clientW);
        ASSERT_EQ(noLayers.canvasRect.bottom - noLayers.canvasRect.top,
                  sc.clientH - sc.expectedRibbonH - sc.expectedStatusH);
        ASSERT_EQ(noLayers.rulerThicknessPx, sc.expectedRuler);
    }

    // ScaleDipF and dpi == 0 safe fallback to 96 DPI.
    ASSERT_NEAR(LayoutMetrics::ScaleDipF(20.0f, 144u), 30.0f, 1e-5);
    ASSERT_EQ(LayoutMetrics::ScaleDip(96, 0u), 96);
    ASSERT_NEAR(LayoutMetrics::ScaleDipF(20.0f, 0u), 20.0f, 1e-5);
}

TEST_CASE(LayoutMetrics_SmallZeroAndNegativeWindowClamping) {
    // Zero-sized and negative-sized client areas must never invert or crash.
    const int edgeSizes[][2] = {
        { 0, 0 },
        { -100, -50 },
        { 0, 500 },
        { 500, 0 },
        { 1, 1 },
        { 50, 40 },
        { 200, 110 }
    };

    for (const auto& sz : edgeSizes) {
        for (bool showLayers : { true, false }) {
            const WindowLayout layout = LayoutMetrics::Compute(sz[0], sz[1], 192u, showLayers);
            const int safeW = (sz[0] > 0) ? sz[0] : 0;
            const int safeH = (sz[1] > 0) ? sz[1] : 0;

            ASSERT_TRUE(IsNonInverted(layout.ribbonRect));
            ASSERT_TRUE(IsNonInverted(layout.statusBarRect));
            ASSERT_TRUE(IsNonInverted(layout.canvasRect));
            ASSERT_TRUE(IsNonInverted(layout.layerPanelRect));

            const RECT rects[] = {
                layout.ribbonRect,
                layout.statusBarRect,
                layout.canvasRect,
                layout.layerPanelRect
            };
            for (const RECT& r : rects) {
                ASSERT_TRUE(r.left >= 0 && r.top >= 0);
                ASSERT_TRUE(r.right <= safeW && r.bottom <= safeH);
            }
            for (size_t i = 0; i < 4; ++i) {
                for (size_t j = i + 1; j < 4; ++j) {
                    ASSERT_FALSE(RectsOverlap(rects[i], rects[j]));
                }
            }

            const long long sumArea =
                RectArea(layout.ribbonRect) +
                RectArea(layout.statusBarRect) +
                RectArea(layout.canvasRect) +
                RectArea(layout.layerPanelRect);
            ASSERT_EQ(sumArea, static_cast<long long>(safeW) * static_cast<long long>(safeH));
        }
    }
}

TEST_CASE(LayoutMetrics_RibbonHeight96InvariantAndNarrowWidths) {
    // R2 #2: Ribbon height invariant must remain 96 DIP across responsive narrow-window fixes
    static_assert(LayoutMetrics::ribbonHeightDip == 96, "LayoutMetrics::ribbonHeightDip invariant must stay 96");
    ASSERT_EQ(LayoutMetrics::ribbonHeightDip, 96);

    struct NarrowCase {
        int dipW;
        int dipH;
    };
    const NarrowCase narrowCases[] = {
        { 1024, 768 },
        { 800,  600 },
        { 640,  480 }
    };
    const UINT dpis[] = { 96u, 144u, 192u };

    for (UINT dpi : dpis) {
        const int expectedRibbonH = LayoutMetrics::ScaleDip(96, dpi);
        const int expectedStatusH = LayoutMetrics::ScaleDip(LayoutMetrics::statusBarHeightDip, dpi);
        const int expectedLayerW = LayoutMetrics::ScaleDip(LayoutMetrics::layerPanelWidthDip, dpi);

        for (const auto& nc : narrowCases) {
            const int pxW = LayoutMetrics::ScaleDip(nc.dipW, dpi);
            const int pxH = LayoutMetrics::ScaleDip(nc.dipH, dpi);

            for (bool showLayers : { true, false }) {
                const WindowLayout layout = LayoutMetrics::Compute(pxW, pxH, dpi, showLayers);
                VerifyPartition(layout, pxW, pxH, showLayers);

                ASSERT_EQ(layout.ribbonRect.bottom - layout.ribbonRect.top, expectedRibbonH);
                ASSERT_EQ(layout.ribbonRect.right - layout.ribbonRect.left, pxW);
                ASSERT_EQ(layout.statusBarRect.bottom - layout.statusBarRect.top, expectedStatusH);
                ASSERT_EQ(layout.statusBarRect.right - layout.statusBarRect.left, pxW);

                const int canvasW = layout.canvasRect.right - layout.canvasRect.left;
                const int canvasH = layout.canvasRect.bottom - layout.canvasRect.top;
                ASSERT_EQ(canvasW, showLayers ? (pxW - expectedLayerW) : pxW);
                ASSERT_EQ(canvasH, pxH - expectedRibbonH - expectedStatusH);
                ASSERT_TRUE(canvasW > 0 && canvasH > 0);
            }
        }
    }

    // Verify compact slider track math remains well-behaved even at narrow track spans (< 110 DIP)
    const float compactTrackStart = 32.0f;
    const float compactTrackEnd = 68.0f; // 36px usable track inside < 110 DIP slider
    for (float norm : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) {
        const float pos = NormalizedToTrackPos(norm, compactTrackStart, compactTrackEnd);
        ASSERT_TRUE(pos >= compactTrackStart && pos <= compactTrackEnd);
        ASSERT_NEAR(TrackPosToNormalized(pos, compactTrackStart, compactTrackEnd), norm, 1e-5);
    }
}

// ============================================================================
// ControlMath Tests
// ============================================================================

TEST_CASE(ControlMath_NotchSliderAndNormalizedConversions) {
    const std::vector<float> brushNotches{ 1.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f };

    // Magnetic snap within threshold (e.g., threshold = 1.5)
    ASSERT_NEAR(NotchSnapValue(15.0f, 1.0f, 64.0f, brushNotches, 1.5f), 16.0f, 1e-5);
    ASSERT_NEAR(NotchSnapValue(17.5f, 1.0f, 64.0f, brushNotches, 1.5f), 16.0f, 1e-5);
    // Outside threshold -> keep raw clamped value
    ASSERT_NEAR(NotchSnapValue(20.0f, 1.0f, 64.0f, brushNotches, 1.5f), 20.0f, 1e-5);
    // Out-of-bounds input clamped before/after snap
    ASSERT_NEAR(NotchSnapValue(-10.0f, 1.0f, 64.0f, brushNotches, 1.5f), 1.0f, 1e-5);
    ASSERT_NEAR(NotchSnapValue(200.0f, 1.0f, 64.0f, brushNotches, 1.5f), 64.0f, 1e-5);
    // Out-of-range notches ignored
    const std::vector<float> outOfRangeNotches{ -5.0f, 100.0f };
    ASSERT_NEAR(NotchSnapValue(2.0f, 1.0f, 64.0f, outOfRangeNotches, 10.0f), 2.0f, 1e-5);
    // Zero threshold disables snap
    ASSERT_NEAR(NotchSnapValue(15.5f, 1.0f, 64.0f, brushNotches, 0.0f), 15.5f, 1e-5);
    // NaN safety
    ASSERT_NEAR(NotchSnapValue(std::numeric_limits<float>::quiet_NaN(), 1.0f, 64.0f, brushNotches, 1.5f), 1.0f, 1e-5);

    // Linear normalized <-> value round-trip
    ASSERT_NEAR(ValueToNormalized(1.0f, 1.0f, 64.0f), 0.0f, 1e-6);
    ASSERT_NEAR(ValueToNormalized(64.0f, 1.0f, 64.0f), 1.0f, 1e-6);
    ASSERT_NEAR(ValueToNormalized(32.5f, 1.0f, 64.0f), 0.5f, 1e-5);
    ASSERT_NEAR(NormalizedToValue(0.5f, 1.0f, 64.0f), 32.5f, 1e-5);
    ASSERT_NEAR(NormalizedToValue(-0.5f, 1.0f, 64.0f), 1.0f, 1e-5);
    ASSERT_NEAR(NormalizedToValue(1.5f, 1.0f, 64.0f), 64.0f, 1e-5);

    // Non-linear curve exponent round-trip
    for (float sample : { 1.0f, 4.0f, 12.0f, 32.0f, 64.0f }) {
        const float norm = ValueToNormalized(sample, 1.0f, 64.0f, 2.2f);
        const float back = NormalizedToValue(norm, 1.0f, 64.0f, 2.2f);
        ASSERT_NEAR(back, sample, 1e-3);
    }

    // Track position & thumb hit testing
    ASSERT_NEAR(TrackPosToNormalized(150.0f, 100.0f, 300.0f), 0.25f, 1e-6);
    ASSERT_NEAR(NormalizedToTrackPos(0.25f, 100.0f, 300.0f), 150.0f, 1e-6);
    ASSERT_TRUE(NotchHitThumb(103.0f, 204.0f, 100.0f, 200.0f, 5.0f));
    ASSERT_FALSE(NotchHitThumb(104.0f, 204.0f, 100.0f, 200.0f, 5.0f));
}

TEST_CASE(ControlMath_DetentSnapAngleAndWraparound) {
    // NormalizeAngleDeg into [0, 360)
    ASSERT_NEAR(NormalizeAngleDeg(0.0f), 0.0f, 1e-6);
    ASSERT_NEAR(NormalizeAngleDeg(360.0f), 0.0f, 1e-6);
    ASSERT_NEAR(NormalizeAngleDeg(-45.0f), 315.0f, 1e-5);
    ASSERT_NEAR(NormalizeAngleDeg(735.0f), 15.0f, 1e-5);
    ASSERT_NEAR(NormalizeAngleDeg(std::numeric_limits<float>::infinity()), 0.0f, 1e-6);

    // 15-degree detents with threshold = 4 deg
    ASSERT_NEAR(DetentSnapAngle(14.0f, 15.0f, 4.0f), 15.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(18.5f, 15.0f, 4.0f), 15.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(43.0f, 15.0f, 4.0f), 45.0f, 1e-5);
    // Outside threshold -> preserve normalized raw angle
    ASSERT_NEAR(DetentSnapAngle(22.5f, 15.0f, 4.0f), 22.5f, 1e-5);

    // 0 / 360 wraparound behavior
    ASSERT_NEAR(DetentSnapAngle(358.0f, 15.0f, 4.0f), 0.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(-2.0f, 15.0f, 4.0f), 0.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(362.0f, 15.0f, 4.0f), 0.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(2.5f, 15.0f, 4.0f), 0.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(346.0f, 15.0f, 4.0f), 345.0f, 1e-5);

    // AngleFromCenter (+X=0, +Y=90, -X=180, -Y=270)
    ASSERT_NEAR(AngleFromCenter(100.0f, 100.0f, 150.0f, 100.0f), 0.0f, 1e-5);
    ASSERT_NEAR(AngleFromCenter(100.0f, 100.0f, 100.0f, 150.0f), 90.0f, 1e-5);
    ASSERT_NEAR(AngleFromCenter(100.0f, 100.0f, 50.0f, 100.0f), 180.0f, 1e-5);
    ASSERT_NEAR(AngleFromCenter(100.0f, 100.0f, 100.0f, 50.0f), 270.0f, 1e-5);
}

TEST_CASE(ControlMath_HueOrbitHitTest) {
    const HueOrbitGeometry geom = HueOrbitGeometry::Create(100.0f, 100.0f, 90.0f, 16.0f);
    ASSERT_TRUE(geom.IsValid());
    ASSERT_NEAR(geom.outerRadius, 90.0f, 1e-5);
    ASSERT_NEAR(geom.innerRadius, 74.0f, 1e-5);
    ASSERT_TRUE(geom.svBoxHalf > 0.0f && geom.svBoxHalf < geom.innerRadius);

    // Hit HueRing on right (+X -> 0 deg), bottom (+Y -> 90 deg), left (-X -> 180 deg), top (-Y -> 270 deg)
    const float midRingR = 82.0f;
    const HueOrbitHitResult rightRing = HueOrbitHitTest(geom, geom.cx + midRingR, geom.cy);
    ASSERT_EQ(rightRing.zone, HueOrbitZone::HueRing);
    ASSERT_NEAR(rightRing.hDeg, 0.0f, 1e-4);

    const HueOrbitHitResult bottomRing = HueOrbitHitTest(geom, geom.cx, geom.cy + midRingR);
    ASSERT_EQ(bottomRing.zone, HueOrbitZone::HueRing);
    ASSERT_NEAR(bottomRing.hDeg, 90.0f, 1e-4);

    const HueOrbitHitResult leftRing = HueOrbitHitTest(geom, geom.cx - midRingR, geom.cy);
    ASSERT_EQ(leftRing.zone, HueOrbitZone::HueRing);
    ASSERT_NEAR(leftRing.hDeg, 180.0f, 1e-4);

    const HueOrbitHitResult topRing = HueOrbitHitTest(geom, geom.cx, geom.cy - midRingR);
    ASSERT_EQ(topRing.zone, HueOrbitZone::HueRing);
    ASSERT_NEAR(topRing.hDeg, 270.0f, 1e-4);

    // Hit SvSquare: center (S=0.5, V=0.5), top-left (S=0, V=1), top-right (S=1, V=1), bottom-left (S=0, V=0)
    const HueOrbitHitResult svCenter = HueOrbitHitTest(geom, geom.cx, geom.cy);
    ASSERT_EQ(svCenter.zone, HueOrbitZone::SvSquare);
    ASSERT_NEAR(svCenter.s, 0.5f, 1e-5);
    ASSERT_NEAR(svCenter.v, 0.5f, 1e-5);

    const HueOrbitHitResult svTopRight = HueOrbitHitTest(geom, geom.cx + geom.svBoxHalf, geom.cy - geom.svBoxHalf);
    ASSERT_EQ(svTopRight.zone, HueOrbitZone::SvSquare);
    ASSERT_NEAR(svTopRight.s, 1.0f, 1e-5);
    ASSERT_NEAR(svTopRight.v, 1.0f, 1e-5);

    const HueOrbitHitResult svBottomLeft = HueOrbitHitTest(geom, geom.cx - geom.svBoxHalf, geom.cy + geom.svBoxHalf);
    ASSERT_EQ(svBottomLeft.zone, HueOrbitZone::SvSquare);
    ASSERT_NEAR(svBottomLeft.s, 0.0f, 1e-5);
    ASSERT_NEAR(svBottomLeft.v, 0.0f, 1e-5);

    // None: outside outerRadius and in dead gap between SV square and innerRadius
    const HueOrbitHitResult outside = HueOrbitHitTest(geom, geom.cx + 105.0f, geom.cy);
    ASSERT_EQ(outside.zone, HueOrbitZone::None);

    const float gapX = geom.cx + (geom.svBoxHalf + geom.innerRadius) * 0.5f;
    const HueOrbitHitResult deadGap = HueOrbitHitTest(geom, gapX, geom.cy);
    ASSERT_EQ(deadGap.zone, HueOrbitZone::None);
}

TEST_CASE(ControlMath_RgbHsvRoundTrips) {
    struct RgbSample { uint8_t r, g, b; };
    const RgbSample samples[] = {
        { 0, 0, 0 },
        { 255, 255, 255 },
        { 128, 128, 128 },
        { 255, 0, 0 },
        { 0, 255, 0 },
        { 0, 0, 255 },
        { 255, 255, 0 },
        { 0, 255, 255 },
        { 255, 0, 255 },
        { 37, 99, 235 },   // #2563EB accentCobalt
        { 22, 163, 74 },   // #16A34A fgMarkerGreen
        { 220, 38, 38 },   // #DC2626 bgMarkerRed
        { 234, 179, 8 }
    };

    for (const auto& c : samples) {
        float h = 0.0f, s = 0.0f, v = 0.0f;
        RgbToHsv(c.r, c.g, c.b, h, s, v);
        ASSERT_TRUE(h >= 0.0f && h < 360.0f);
        ASSERT_TRUE(s >= 0.0f && s <= 1.0f);
        ASSERT_TRUE(v >= 0.0f && v <= 1.0f);

        uint8_t rOut = 0, gOut = 0, bOut = 0;
        HsvToRgb(h, s, v, rOut, gOut, bOut);
        ASSERT_EQ(rOut, c.r);
        ASSERT_EQ(gOut, c.g);
        ASSERT_EQ(bOut, c.b);
    }

    // Primary hue check
    float h = 0.0f, s = 0.0f, v = 0.0f;
    RgbToHsv(255, 0, 0, h, s, v);
    ASSERT_NEAR(h, 0.0f, 1e-4);
    ASSERT_NEAR(s, 1.0f, 1e-4);
    ASSERT_NEAR(v, 1.0f, 1e-4);

    RgbToHsv(0, 255, 0, h, s, v);
    ASSERT_NEAR(h, 120.0f, 1e-4);

    RgbToHsv(0, 0, 255, h, s, v);
    ASSERT_NEAR(h, 240.0f, 1e-4);

    // 360 deg hue wraparound == 0 deg hue (pure red)
    uint8_t r360 = 0, g360 = 0, b360 = 0;
    HsvToRgb(360.0f, 1.0f, 1.0f, r360, g360, b360);
    ASSERT_EQ(r360, static_cast<uint8_t>(255));
    ASSERT_EQ(g360, static_cast<uint8_t>(0));
    ASSERT_EQ(b360, static_cast<uint8_t>(0));
}

TEST_CASE(ControlMath_RgbToHexAndTryParseHex) {
    ASSERT_TRUE(RgbToHex(0x25, 0x63, 0xEB) == L"#2563EB");
    ASSERT_TRUE(RgbToHex(0x00, 0x0A, 0xFF) == L"#000AFF");

    uint8_t r = 0, g = 0, b = 0;
    // Valid with '#'
    ASSERT_TRUE(TryParseHex(L"#2563EB", r, g, b));
    ASSERT_EQ(r, static_cast<uint8_t>(0x25));
    ASSERT_EQ(g, static_cast<uint8_t>(0x63));
    ASSERT_EQ(b, static_cast<uint8_t>(0xEB));

    // Valid lowercase without '#'
    ASSERT_TRUE(TryParseHex(L"1a1d21", r, g, b));
    ASSERT_EQ(r, static_cast<uint8_t>(0x1A));
    ASSERT_EQ(g, static_cast<uint8_t>(0x1D));
    ASSERT_EQ(b, static_cast<uint8_t>(0x21));

    // Invalid inputs
    ASSERT_FALSE(TryParseHex(L"", r, g, b));
    ASSERT_FALSE(TryParseHex(L"#12345", r, g, b));
    ASSERT_FALSE(TryParseHex(L"#1234567", r, g, b));
    ASSERT_FALSE(TryParseHex(L"12345", r, g, b));
    ASSERT_FALSE(TryParseHex(L"#GGGGGG", r, g, b));
    ASSERT_FALSE(TryParseHex(L" 2563EB", r, g, b));
    ASSERT_FALSE(TryParseHex(L"2563EB ", r, g, b));
}

TEST_CASE(ControlMath_EaseOutCubicAndSegmentedIndicatorPos) {
    ASSERT_NEAR(EaseOutCubic(-0.5f), 0.0f, 1e-6);
    ASSERT_NEAR(EaseOutCubic(0.0f), 0.0f, 1e-6);
    ASSERT_NEAR(EaseOutCubic(0.5f), 0.875f, 1e-6);
    ASSERT_NEAR(EaseOutCubic(1.0f), 1.0f, 1e-6);
    ASSERT_NEAR(EaseOutCubic(2.0f), 1.0f, 1e-6);

    // Uniform segments
    const SegmentIndicator startPos = SegmentedIndicatorPos(10.0f, 80.0f, 4, 0, 2, 0.0f);
    ASSERT_NEAR(startPos.left, 10.0f, 1e-5);
    ASSERT_NEAR(startPos.width, 80.0f, 1e-5);

    const SegmentIndicator midPos = SegmentedIndicatorPos(10.0f, 80.0f, 4, 0, 2, 0.5f);
    // Target left = 10 + 2 * 80 = 170; delta = 160; eased(0.5)=0.875 -> 10 + 160 * 0.875 = 150
    ASSERT_NEAR(midPos.left, 150.0f, 1e-4);
    ASSERT_NEAR(midPos.width, 80.0f, 1e-5);

    const SegmentIndicator endPos = SegmentedIndicatorPos(10.0f, 80.0f, 4, 0, 2, 1.0f);
    ASSERT_NEAR(endPos.left, 170.0f, 1e-5);
    ASSERT_NEAR(endPos.width, 80.0f, 1e-5);

    // Variable-width segments with gap
    const std::vector<float> widths{ 60.0f, 100.0f, 80.0f };
    const SegmentIndicator varStart = SegmentedIndicatorPos(widths, 0, 2, 0.0f, 12.0f, 4.0f);
    ASSERT_NEAR(varStart.left, 12.0f, 1e-5);
    ASSERT_NEAR(varStart.width, 60.0f, 1e-5);

    const SegmentIndicator varEnd = SegmentedIndicatorPos(widths, 0, 2, 1.0f, 12.0f, 4.0f);
    // Index 2 left = 12 + (60+4) + (100+4) = 180, width = 80
    ASSERT_NEAR(varEnd.left, 180.0f, 1e-5);
    ASSERT_NEAR(varEnd.width, 80.0f, 1e-5);

    // Empty / invalid segment list returns zeroed indicator safely
    const SegmentIndicator emptyUniform = SegmentedIndicatorPos(0.0f, 50.0f, 0, 0, 0, 0.5f);
    ASSERT_NEAR(emptyUniform.left, 0.0f, 1e-6);
    ASSERT_NEAR(emptyUniform.width, 0.0f, 1e-6);

    const SegmentIndicator emptyVar = SegmentedIndicatorPos({}, 0, 0, 0.5f);
    ASSERT_NEAR(emptyVar.left, 0.0f, 1e-6);
    ASSERT_NEAR(emptyVar.width, 0.0f, 1e-6);
}

int main() {
    return ::mypaint::test::RunAllTests();
}
