#include "TestHarness.h"

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/Layer.h"
#include "core/PixelBuffer.h"
#include "core/SelectionMask.h"
#include "core/Types.h"
#include "tools/ITool.h"
#include "tools/MagicWandTool.h"
#include "vision/ColorSpace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

using namespace mypaint::core;
using namespace mypaint::tools;
using namespace mypaint::vision;

namespace {

constexpr uint32_t kVkI = 0x49;

struct WandTestRig {
    Document doc;
    HistoryManager history;
    ToolContext ctx;
    int selectionChangedCount = 0;

    WandTestRig(int32_t w, int32_t h, ColorBGRA bg = {0, 0, 0, 0}) {
        doc.NewDocument(w, h, bg);
        ctx.doc = &doc;
        ctx.history = &history;
        ctx.onSelectionChanged = [this]() { ++selectionChangedCount; };
    }
};

void FillRect(PixelBuffer& buf, RectI r, ColorBGRA c) {
    const RectI clipped = r.Intersect(RectI{0, 0, buf.Width(), buf.Height()});
    for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
        for (int32_t x = clipped.x; x < clipped.Right(); ++x) {
            buf.SetPixel(x, y, c);
        }
    }
}

size_t CountSelectedPixels(const std::vector<uint8_t>& mask, uint8_t minAlpha = 1) {
    size_t count = 0;
    for (uint8_t a : mask) {
        if (a >= minAlpha) {
            ++count;
        }
    }
    return count;
}

size_t CountSelectedPixels(const SelectionMask& mask, uint8_t minAlpha = 1) {
    return CountSelectedPixels(mask.Data(), minAlpha);
}

void VerifyBoundarySegmentsMatchMask(const SelectionMask& mask) {
    const int32_t w = mask.Width();
    const int32_t h = mask.Height();
    const auto segments = mask.ExtractBoundarySegments();

    auto isInside = [&](int32_t x, int32_t y) -> bool {
        if (x < 0 || y < 0 || x >= w || y >= h) {
            return false;
        }
        return mask.GetAlpha(x, y) >= 128;
    };

    using UnitEdge = std::pair<std::pair<int32_t, int32_t>, std::pair<int32_t, int32_t>>;
    auto makeUnitEdge = [](int32_t x1, int32_t y1, int32_t x2, int32_t y2) -> UnitEdge {
        std::pair<int32_t, int32_t> a{x1, y1};
        std::pair<int32_t, int32_t> b{x2, y2};
        if (b < a) {
            std::swap(a, b);
        }
        return {a, b};
    };

    std::set<UnitEdge> expectedEdges;
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            if (!isInside(x, y)) {
                continue;
            }
            if (!isInside(x, y - 1)) {
                expectedEdges.insert(makeUnitEdge(x, y, x + 1, y));
            }
            if (!isInside(x, y + 1)) {
                expectedEdges.insert(makeUnitEdge(x, y + 1, x + 1, y + 1));
            }
            if (!isInside(x - 1, y)) {
                expectedEdges.insert(makeUnitEdge(x, y, x, y + 1));
            }
            if (!isInside(x + 1, y)) {
                expectedEdges.insert(makeUnitEdge(x + 1, y, x + 1, y + 1));
            }
        }
    }

    std::map<std::pair<int32_t, int32_t>, int> vertexDegree;
    std::set<UnitEdge> actualEdges;
    size_t actualUnitEdgeCount = 0;

    for (const auto& seg : segments) {
        // Bounds check
        ASSERT_TRUE(seg.x1 >= 0 && seg.x1 <= w);
        ASSERT_TRUE(seg.x2 >= 0 && seg.x2 <= w);
        ASSERT_TRUE(seg.y1 >= 0 && seg.y1 <= h);
        ASSERT_TRUE(seg.y2 >= 0 && seg.y2 <= h);

        // Must be strictly axis-aligned and non-degenerate
        const bool isHoriz = (seg.y1 == seg.y2) && (seg.x1 != seg.x2);
        const bool isVert = (seg.x1 == seg.x2) && (seg.y1 != seg.y2);
        ASSERT_TRUE(isHoriz || isVert);

        ++vertexDegree[{seg.x1, seg.y1}];
        ++vertexDegree[{seg.x2, seg.y2}];

        if (isHoriz) {
            const int32_t xStart = (std::min)(seg.x1, seg.x2);
            const int32_t xEnd = (std::max)(seg.x1, seg.x2);
            for (int32_t x = xStart; x < xEnd; ++x) {
                const auto edge = makeUnitEdge(x, seg.y1, x + 1, seg.y1);
                ASSERT_TRUE(actualEdges.insert(edge).second);
                ++actualUnitEdgeCount;
            }
        } else {
            const int32_t yStart = (std::min)(seg.y1, seg.y2);
            const int32_t yEnd = (std::max)(seg.y1, seg.y2);
            for (int32_t y = yStart; y < yEnd; ++y) {
                const auto edge = makeUnitEdge(seg.x1, y, seg.x1, y + 1);
                ASSERT_TRUE(actualEdges.insert(edge).second);
                ++actualUnitEdgeCount;
            }
        }
    }

    // Closed-loop Eulerian parity: every vertex must have even degree
    for (const auto& kv : vertexDegree) {
        ASSERT_EQ(kv.second % 2, 0);
    }

    // Exact edge set equivalence
    ASSERT_EQ(actualUnitEdgeCount, expectedEdges.size());
    ASSERT_TRUE(actualEdges == expectedEdges);
}

} // namespace

// ============================================================================
// ColorSpace Tests
// ============================================================================

TEST_CASE(ColorSpace_RgbToLab_BlackWhitePrimariesAndGrayNeutrality) {
    const ColorLab black = RgbToLab(0, 0, 0);
    ASSERT_NEAR(black.L, 0.0f, 1e-3f);
    ASSERT_NEAR(black.a, 0.0f, 1e-3f);
    ASSERT_NEAR(black.b, 0.0f, 1e-3f);

    const ColorLab white = RgbToLab(255, 255, 255);
    ASSERT_NEAR(white.L, 100.0f, 0.1f);
    ASSERT_NEAR(white.a, 0.0f, 0.1f);
    ASSERT_NEAR(white.b, 0.0f, 0.1f);

    // Gray neutrality & monotonic L*
    float prevL = 0.0f;
    for (uint8_t v : {uint8_t(32), uint8_t(64), uint8_t(128), uint8_t(192), uint8_t(224)}) {
        const ColorLab gray = RgbToLab(v, v, v);
        ASSERT_NEAR(gray.a, 0.0f, 0.05f);
        ASSERT_NEAR(gray.b, 0.0f, 0.05f);
        ASSERT_TRUE(gray.L > prevL);
        ASSERT_TRUE(gray.L < 100.0f);
        prevL = gray.L;
    }

    // sRGB D65 primaries canonical CIE Lab values
    const ColorLab red = RgbToLab(255, 0, 0);
    ASSERT_NEAR(red.L, 53.23f, 0.5f);
    ASSERT_NEAR(red.a, 80.11f, 0.5f);
    ASSERT_NEAR(red.b, 67.22f, 0.5f);

    const ColorLab green = RgbToLab(0, 255, 0);
    ASSERT_NEAR(green.L, 87.74f, 0.5f);
    ASSERT_NEAR(green.a, -86.18f, 0.5f);
    ASSERT_NEAR(green.b, 83.18f, 0.5f);

    const ColorLab blue = RgbToLab(0, 0, 255);
    ASSERT_NEAR(blue.L, 32.30f, 0.5f);
    ASSERT_NEAR(blue.a, 79.20f, 0.5f);
    ASSERT_NEAR(blue.b, -107.86f, 0.5f);

    // Overload taking ColorBGRA matches (r, g, b)
    const ColorLab blueFromBgra = RgbToLab(ColorBGRA{255, 0, 0, 128});
    ASSERT_NEAR(blueFromBgra.L, blue.L, 1e-5f);
    ASSERT_NEAR(blueFromBgra.a, blue.a, 1e-5f);
    ASSERT_NEAR(blueFromBgra.b, blue.b, 1e-5f);
}

TEST_CASE(ColorSpace_DeltaE76_SymmetryZeroAndPerceptualOrdering) {
    const ColorLab c1 = RgbToLab(120, 160, 200);
    const ColorLab c2 = RgbToLab(124, 162, 198);
    const ColorLab c3 = RgbToLab(220, 40, 40);

    // Identity = 0
    ASSERT_NEAR(DeltaE76(c1, c1), 0.0f, 1e-6f);

    // Symmetry
    const float d12 = DeltaE76(c1, c2);
    const float d21 = DeltaE76(c2, c1);
    ASSERT_NEAR(d12, d21, 1e-5f);
    ASSERT_TRUE(d12 > 0.0f);

    // Perceptual ordering: close blue-gray vs distant red
    const float d13 = DeltaE76(c1, c3);
    ASSERT_TRUE(d12 < 5.0f);
    ASSERT_TRUE(d13 > 50.0f);
    ASSERT_TRUE(d12 < d13);

    // Black to white distance is ~100
    const float dBW = DeltaE76(RgbToLab(0, 0, 0), RgbToLab(255, 255, 255));
    ASSERT_NEAR(dBW, 100.0f, 0.2f);
}

TEST_CASE(ColorSpace_RgbToHsv_HsvToRgb_RoundTrips) {
    const std::vector<ColorBGRA> samples = {
        {0, 0, 0, 255},
        {255, 255, 255, 255},
        {128, 128, 128, 255},
        {0, 0, 255, 255},     // Red
        {0, 255, 0, 255},     // Green
        {255, 0, 0, 255},     // Blue
        {0, 255, 255, 255},   // Yellow
        {255, 255, 0, 255},   // Cyan
        {255, 0, 255, 255},   // Magenta
        {37, 119, 214, 255},
        {195, 72, 140, 255},
        {12, 240, 88, 255}
    };

    for (const ColorBGRA c : samples) {
        const ColorHSV hsv = RgbToHsv(c.r, c.g, c.b);
        ASSERT_TRUE(hsv.h >= 0.0f && hsv.h < 360.0f);
        ASSERT_TRUE(hsv.s >= 0.0f && hsv.s <= 1.0f);
        ASSERT_TRUE(hsv.v >= 0.0f && hsv.v <= 1.0f);

        const ColorBGRA rt = HsvToRgb(hsv.h, hsv.s, hsv.v, 173);
        ASSERT_EQ(rt.a, static_cast<uint8_t>(173));
        ASSERT_TRUE(std::abs(static_cast<int>(rt.r) - static_cast<int>(c.r)) <= 1);
        ASSERT_TRUE(std::abs(static_cast<int>(rt.g) - static_cast<int>(c.g)) <= 1);
        ASSERT_TRUE(std::abs(static_cast<int>(rt.b) - static_cast<int>(c.b)) <= 1);
    }

    // Hue wraparound and clamping checks
    const ColorBGRA red0 = HsvToRgb(0.0f, 1.0f, 1.0f, 255);
    const ColorBGRA red360 = HsvToRgb(360.0f, 1.0f, 1.0f, 255);
    const ColorBGRA redNeg = HsvToRgb(-360.0f, 1.0f, 1.0f, 255);
    ASSERT_TRUE(red0 == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_TRUE(red360 == red0);
    ASSERT_TRUE(redNeg == red0);
}

// ============================================================================
// MagicWand Core Algorithm Tests
// ============================================================================

TEST_CASE(MagicWand_InvalidInputsAndBoundsSafety) {
    PixelBuffer invalid;
    MagicWandOptions opts;
    std::vector<uint8_t> mask;
    ASSERT_FALSE(ComputeMagicWandMask(invalid, 0, 0, opts, mask));

    PixelBuffer buf(16, 16, {100, 100, 100, 255});
    ASSERT_FALSE(ComputeMagicWandMask(buf, -1, 0, opts, mask));
    ASSERT_FALSE(ComputeMagicWandMask(buf, 0, -1, opts, mask));
    ASSERT_FALSE(ComputeMagicWandMask(buf, 16, 0, opts, mask));
    ASSERT_FALSE(ComputeMagicWandMask(buf, 0, 16, opts, mask));
}

TEST_CASE(MagicWand_RgbEuclideanVsCieLabDeltaE76) {
    // Compare a seed mid-gray/dark-green against:
    //  A: shifted strongly in green luminance/chroma (perceptually large DeltaE)
    //  B: shifted modestly in blue channel (smaller DeltaE, same or larger RGB Euclidean)
    // Seed = (0, 128, 0) [B=0, G=128, R=0]
    // ColorA = (0, 178, 0) -> RGB Euclidean = sqrt((0 + 50^2 + 0)/3) = 28.87
    //                        DeltaE76( (0,128,0), (0,178,0) ) ~ 19.6 -> scaled tol ~ 50
    // ColorB = (0, 128, 45) -> RGB Euclidean = sqrt(45^2 / 3) = 25.98
    //                        DeltaE76 vs green has noticeable hue shift in a*
    // Let's also test an explicit perceptual case in dark vs bright regions where
    // CIE Lab non-linearity separates perceptual similarity from RGB Euclidean:
    // Seed = (20, 20, 20) dark gray.
    // DarkDiff = (45, 45, 45): RGB Euclidean = 25.0.
    //   Lab(20,20,20) L* ~ 6.9, Lab(45,45,45) L* ~ 18.4 -> DeltaE ~ 11.5 (tol equiv = 29.3).
    // BrightSeed = (200, 200, 200), BrightDiff = (225, 225, 225): RGB Euclidean = 25.0.
    //   Lab(200) L* ~ 80.6, Lab(225) L* ~ 89.5 -> DeltaE ~ 8.9 (tol equiv = 22.7).
    // With tolerance = 25:
    //   - RgbEuclidean includes BOTH DarkDiff (dist=25 <= 25) and BrightDiff (dist=25 <= 25).
    //   - CieLabDeltaE76 threshold = 25 * (100/255) = 9.804:
    //     DarkDiff (DeltaE ~ 11.5 > 9.804) is REJECTED, while BrightDiff (DeltaE ~ 8.9 <= 9.804) is ACCEPTED!

    PixelBuffer buf(4, 2, {0, 0, 0, 255});
    // Row 0: dark pair
    buf.SetPixel(0, 0, {20, 20, 20, 255});
    buf.SetPixel(1, 0, {45, 45, 45, 255});
    buf.SetPixel(2, 0, {0, 0, 0, 255});
    buf.SetPixel(3, 0, {0, 0, 0, 255});
    // Row 1: bright pair
    buf.SetPixel(0, 1, {200, 200, 200, 255});
    buf.SetPixel(1, 1, {225, 225, 225, 255});
    buf.SetPixel(2, 1, {255, 255, 255, 255});
    buf.SetPixel(3, 1, {255, 255, 255, 255});

    MagicWandOptions rgbOpts;
    rgbOpts.tolerance = 25;
    rgbOpts.contiguous = true;
    rgbOpts.metric = ColorDistanceMetric::RgbEuclidean;

    MagicWandOptions labOpts = rgbOpts;
    labOpts.metric = ColorDistanceMetric::CieLabDeltaE76;

    std::vector<uint8_t> mask;
    // Dark pair
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, rgbOpts, mask));
    ASSERT_EQ(mask[0 * 4 + 0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[0 * 4 + 1], static_cast<uint8_t>(255)); // RGB accepts dist=25 <= 25

    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, labOpts, mask));
    ASSERT_EQ(mask[0 * 4 + 0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[0 * 4 + 1], static_cast<uint8_t>(0));   // Lab rejects dark DeltaE ~ 11.5 > 9.804

    // Bright pair
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 1, rgbOpts, mask));
    ASSERT_EQ(mask[1 * 4 + 0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[1 * 4 + 1], static_cast<uint8_t>(255)); // RGB accepts dist=25 <= 25

    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 1, labOpts, mask));
    ASSERT_EQ(mask[1 * 4 + 0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[1 * 4 + 1], static_cast<uint8_t>(255)); // Lab accepts bright DeltaE ~ 8.9 <= 9.804
}

TEST_CASE(MagicWand_Contiguous_2048x2048_SpiralMaze_NoStackOverflow) {
    // Build a 2048x2048 canvas filled with wall color (black),
    // carve a huge continuous 1px-wide rectangular spiral corridor of white pixels
    // (> 2,000,000 path length in a single 4-connected thread!),
    // plus an isolated 10x10 white island at the bottom-right that must NOT be reached.
    constexpr int32_t kSize = 2048;
    const ColorBGRA wall{0, 0, 0, 255};
    const ColorBGRA path{255, 255, 255, 255};

    PixelBuffer buf(kSize, kSize, wall);

    // Carve inward spiral with step 2 (1px corridor + 1px wall between turns),
    // leaving outer margin for an isolated pocket in the bottom-right corner.
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = kSize - 20;
    int32_t bottom = kSize - 20;
    size_t expectedSpiralPixels = 0;

    auto carvePixel = [&](int32_t x, int32_t y) {
        if (buf.GetPixel(x, y) != path) {
            buf.SetPixel(x, y, path);
            ++expectedSpiralPixels;
        }
    };

    int32_t curX = 0;
    int32_t curY = 0;
    while (left <= right && top <= bottom) {
        // Go right along top
        for (int32_t x = curX; x <= right; ++x) {
            carvePixel(x, top);
        }
        curX = right;
        if (top + 2 > bottom) {
            break;
        }
        // Go down along right
        for (int32_t y = top; y <= bottom; ++y) {
            carvePixel(right, y);
        }
        curY = bottom;
        if (left + 2 > right) {
            break;
        }
        // Go left along bottom
        for (int32_t x = right; x >= left; --x) {
            carvePixel(x, bottom);
        }
        curX = left;
        top += 2;
        if (top > bottom - 2) {
            break;
        }
        // Go up along left to new top
        for (int32_t y = bottom; y >= top; --y) {
            carvePixel(left, y);
        }
        curY = top;
        left += 2;
        right -= 2;
        bottom -= 2;
    }
    (void)curY;

    // Sanity: spiral must be massive (> 1,000,000 connected pixels in 1px chain)
    ASSERT_TRUE(expectedSpiralPixels > 1000000);

    // Isolated white island separated by black wall
    FillRect(buf, RectI{kSize - 12, kSize - 12, 10, 10}, path);

    MagicWandOptions opts;
    opts.tolerance = 0;
    opts.contiguous = true;
    opts.metric = ColorDistanceMetric::RgbEuclidean;

    std::vector<uint8_t> mask;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
    ASSERT_EQ(mask.size(), static_cast<size_t>(kSize) * static_cast<size_t>(kSize));

    // Exact connected component count (no stack overflow, no dropped pixels)
    ASSERT_EQ(CountSelectedPixels(mask), expectedSpiralPixels);

    // Isolated island must remain unselected
    for (int32_t y = kSize - 12; y < kSize - 2; ++y) {
        for (int32_t x = kSize - 12; x < kSize - 2; ++x) {
            ASSERT_EQ(mask[static_cast<size_t>(y) * kSize + x], static_cast<uint8_t>(0));
        }
    }
}

TEST_CASE(MagicWand_GlobalScan_DisconnectedIslands) {
    PixelBuffer buf(32, 32, {20, 20, 20, 255});
    const ColorBGRA target{40, 180, 230, 255};
    const ColorBGRA other{220, 40, 40, 255};

    // Three disconnected islands of target color
    FillRect(buf, RectI{2, 2, 5, 5}, target);     // 25 px
    FillRect(buf, RectI{12, 10, 4, 6}, target);   // 24 px
    FillRect(buf, RectI{22, 22, 6, 4}, target);   // 24 px
    FillRect(buf, RectI{2, 20, 5, 5}, other);     // unrelated

    // Contiguous = true selects only the seeded island
    MagicWandOptions contigOpts;
    contigOpts.tolerance = 0;
    contigOpts.contiguous = true;
    std::vector<uint8_t> contigMask;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 3, 3, contigOpts, contigMask));
    ASSERT_EQ(CountSelectedPixels(contigMask), size_t(25));

    // Contiguous = false selects all 3 islands globally (25 + 24 + 24 = 73)
    MagicWandOptions globalOpts;
    globalOpts.tolerance = 0;
    globalOpts.contiguous = false;
    std::vector<uint8_t> globalMask;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 3, 3, globalOpts, globalMask));
    ASSERT_EQ(CountSelectedPixels(globalMask), size_t(73));
    ASSERT_EQ(globalMask[12 * 32 + 13], static_cast<uint8_t>(255));
    ASSERT_EQ(globalMask[23 * 32 + 24], static_cast<uint8_t>(255));
    ASSERT_EQ(globalMask[21 * 32 + 3], static_cast<uint8_t>(0));
}

TEST_CASE(MagicWand_SampleAllLayers_ActiveVsComposite) {
    WandTestRig rig(20, 20, {255, 255, 255, 255});
    // Bottom layer (index 0): left half white, right half red
    FillRect(rig.doc.GetLayer(0)->buffer, RectI{10, 0, 10, 20}, {0, 0, 255, 255});

    // Top active layer (index 1): fully transparent except a blue square in center [5..15)x[5..15)
    rig.doc.AddLayer(L"Top", std::nullopt, {0, 0, 0, 0});
    ASSERT_EQ(rig.doc.ActiveLayerIndex(), size_t(1));
    FillRect(rig.doc.ActiveLayer()->buffer, RectI{5, 5, 10, 10}, {255, 0, 0, 255});
    rig.doc.Composite();

    MagicWandTool wand;
    wand.SetTolerance(0);
    wand.SetContiguous(true);

    // 1. SampleAllLayers = false (active layer only):
    // Clicking (1, 1) on top layer sees transparent {0,0,0,0}, so selects all 300 transparent pixels outside [5..15)x[5..15)
    wand.SetSampleAllLayers(false);
    wand.OnPointerDown(rig.ctx, PointerEvent{{1.0f, 1.0f}, 0});
    ASSERT_TRUE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(300));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(18, 18), static_cast<uint8_t>(255));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(10, 10), static_cast<uint8_t>(0));

    // 2. SampleAllLayers = true (composite):
    // Clicking (1, 1) sees white on left half, bounded on right by blue [5..15)x[5..15) and red [10..20)x[0..20)
    // White pixels in composite are [0..10)x[0..20) minus [5..10)x[5..15) = 200 - 50 = 150 pixels
    wand.SetSampleAllLayers(true);
    wand.OnPointerDown(rig.ctx, PointerEvent{{1.0f, 1.0f}, 0});
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(150));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(1, 18), static_cast<uint8_t>(255));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(18, 18), static_cast<uint8_t>(0));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(7, 7), static_cast<uint8_t>(0));
}

TEST_CASE(MagicWand_Tolerance_Zero_32_255) {
    PixelBuffer buf(5, 1, {0, 0, 0, 255});
    buf.SetPixel(0, 0, {100, 100, 100, 255}); // seed
    buf.SetPixel(1, 0, {101, 100, 100, 255}); // dist ~ 0.58
    buf.SetPixel(2, 0, {132, 132, 132, 255}); // dist = 32.0
    buf.SetPixel(3, 0, {140, 140, 140, 255}); // dist = 40.0
    buf.SetPixel(4, 0, {255, 255, 255, 255}); // dist = 155.0

    std::vector<uint8_t> mask;
    MagicWandOptions opts;
    opts.contiguous = false;
    opts.metric = ColorDistanceMetric::RgbEuclidean;

    // Tolerance = 0 -> exact match only
    opts.tolerance = 0;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
    ASSERT_EQ(CountSelectedPixels(mask), size_t(1));
    ASSERT_EQ(mask[0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[1], static_cast<uint8_t>(0));

    // Tolerance = 32 -> pixels 0, 1, 2
    opts.tolerance = 32;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
    ASSERT_EQ(CountSelectedPixels(mask), size_t(3));
    ASSERT_EQ(mask[2], static_cast<uint8_t>(255));
    ASSERT_EQ(mask[3], static_cast<uint8_t>(0));

    // Tolerance = 255 -> all opaque pixels
    opts.tolerance = 255;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
    ASSERT_EQ(CountSelectedPixels(mask), size_t(5));
}

TEST_CASE(MagicWand_TransparentSeed_Behavior) {
    PixelBuffer buf(5, 1, {0, 0, 0, 0});
    buf.SetPixel(0, 0, {10, 20, 30, 0});     // seed: a == 0 (arbitrary RGB)
    buf.SetPixel(1, 0, {250, 200, 100, 0});  // a == 0, different RGB -> matches at tol 0
    buf.SetPixel(2, 0, {0, 0, 0, 32});       // a == 32 -> matches at tol 32
    buf.SetPixel(3, 0, {0, 0, 0, 33});       // a == 33 -> rejected at tol 32
    buf.SetPixel(4, 0, {255, 255, 255, 255}); // a == 255 -> matches at tol 255

    MagicWandOptions opts;
    opts.contiguous = false;

    for (ColorDistanceMetric m : {ColorDistanceMetric::RgbEuclidean, ColorDistanceMetric::CieLabDeltaE76}) {
        opts.metric = m;
        std::vector<uint8_t> mask;

        opts.tolerance = 0;
        ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
        ASSERT_EQ(mask[0], static_cast<uint8_t>(255));
        ASSERT_EQ(mask[1], static_cast<uint8_t>(255));
        ASSERT_EQ(mask[2], static_cast<uint8_t>(0));

        opts.tolerance = 32;
        ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
        ASSERT_EQ(mask[0], static_cast<uint8_t>(255));
        ASSERT_EQ(mask[1], static_cast<uint8_t>(255));
        ASSERT_EQ(mask[2], static_cast<uint8_t>(255));
        ASSERT_EQ(mask[3], static_cast<uint8_t>(0));
        ASSERT_EQ(mask[4], static_cast<uint8_t>(0));

        opts.tolerance = 255;
        ASSERT_TRUE(ComputeMagicWandMask(buf, 0, 0, opts, mask));
        ASSERT_EQ(CountSelectedPixels(mask), size_t(5));
    }

    // Also verify opaque seed rejects transparent pixel in CieLabDeltaE76
    PixelBuffer buf2(2, 1, {0, 0, 0, 255});
    buf2.SetPixel(0, 0, {0, 0, 0, 255});
    buf2.SetPixel(1, 0, {0, 0, 0, 0});
    opts.metric = ColorDistanceMetric::CieLabDeltaE76;
    opts.tolerance = 255;
    std::vector<uint8_t> mask2;
    ASSERT_TRUE(ComputeMagicWandMask(buf2, 0, 0, opts, mask2));
    ASSERT_EQ(mask2[0], static_cast<uint8_t>(255));
    ASSERT_EQ(mask2[1], static_cast<uint8_t>(0));
}

TEST_CASE(MagicWand_Feather_SmoothBoundaryFalloff) {
    constexpr int32_t kSize = 160;
    PixelBuffer buf(kSize, kSize, {20, 20, 20, 255});
    FillRect(buf, RectI{40, 40, 80, 80}, {240, 240, 240, 255});

    // Zero feather -> crisp 0 / 255 binary mask
    MagicWandOptions sharpOpts;
    sharpOpts.tolerance = 0;
    sharpOpts.featherPx = 0.0f;
    std::vector<uint8_t> sharpMask;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 80, 80, sharpOpts, sharpMask));
    for (uint8_t a : sharpMask) {
        ASSERT_TRUE(a == 0 || a == 255);
    }

    // Feathered (4px and 10px) -> partial alpha 1..254 on boundary band, core 255, far exterior 0
    for (float feather : {4.0f, 10.0f}) {
        MagicWandOptions fOpts = sharpOpts;
        fOpts.featherPx = feather;
        std::vector<uint8_t> fMask;
        ASSERT_TRUE(ComputeMagicWandMask(buf, 80, 80, fOpts, fMask));

        // Center pixel (40px inside from all edges) stays 255
        ASSERT_EQ(fMask[80 * kSize + 80], static_cast<uint8_t>(255));
        // Far corner (40px outside) stays 0
        ASSERT_EQ(fMask[0], static_cast<uint8_t>(0));

        // Check partial alpha pixels exist in (1..254)
        int partialCount = 0;
        for (uint8_t a : fMask) {
            if (a >= 1 && a <= 254) {
                ++partialCount;
            }
        }
        ASSERT_TRUE(partialCount > 0);

        // Monotonic non-decreasing crossing the left boundary x=34..46 along y=80
        for (int x = 34; x < 46; ++x) {
            ASSERT_TRUE(fMask[80 * kSize + x] <= fMask[80 * kSize + (x + 1)]);
        }
    }
}

TEST_CASE(MagicWand_SelectionCombination_And_UndoRedo) {
    WandTestRig rig(40, 40, {0, 0, 0, 255});
    auto& buf = rig.doc.ActiveLayer()->buffer;
    FillRect(buf, RectI{2, 2, 10, 10}, {0, 0, 255, 255});     // Red block A: 100 px
    FillRect(buf, RectI{20, 2, 10, 10}, {0, 255, 0, 255});    // Green block B: 100 px
    FillRect(buf, RectI{5, 5, 4, 4}, {255, 0, 0, 255});       // Blue hole inside A: 16 px (A becomes 84 px)
    rig.doc.Composite();

    MagicWandTool wand;
    wand.SetTolerance(0);
    wand.SetContiguous(true);

    // 1. Replace (click on Red block A) -> 84 px
    wand.OnPointerDown(rig.ctx, PointerEvent{{3.0f, 3.0f}, 0});
    ASSERT_TRUE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));
    ASSERT_EQ(rig.history.UndoCount(), size_t(1));
    ASSERT_EQ(rig.selectionChangedCount, 1);
    ASSERT_TRUE(rig.doc.IsModified());

    // 2. Shift+Click Add (click on Blue hole inside A) -> 84 + 16 = 100 px (full 10x10 square)
    PointerEvent shiftClick{{6.0f, 6.0f}, 0};
    shiftClick.shift = true;
    wand.OnPointerDown(rig.ctx, shiftClick);
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(100));
    ASSERT_TRUE(rig.doc.Selection().Bounds() == (RectI{2, 2, 10, 10}));
    ASSERT_EQ(rig.history.UndoCount(), size_t(2));

    // 3. Alt+Click Subtract (click on Blue hole inside A) -> 100 - 16 = 84 px
    PointerEvent altClick{{6.0f, 6.0f}, 0};
    altClick.alt = true;
    wand.OnPointerDown(rig.ctx, altClick);
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(6, 6), static_cast<uint8_t>(0));
    ASSERT_EQ(rig.history.UndoCount(), size_t(3));

    // 4. Invert selection via SelectionMask::Invert() + SelectionChangeCommand -> 1600 - 84 = 1516 px
    {
        SelectionMask before = rig.doc.Selection();
        rig.doc.Selection().Invert();
        SelectionMask after = rig.doc.Selection();
        rig.history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Invert Selection"));
        rig.doc.SetModified(true);
        if (rig.ctx.onSelectionChanged) {
            rig.ctx.onSelectionChanged();
        }
    }
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(1516));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(6, 6), static_cast<uint8_t>(255));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(3, 3), static_cast<uint8_t>(0));
    ASSERT_EQ(rig.history.UndoCount(), size_t(4));

    // Dead duplicate MagicWandTool::OnKeyDown override removed (R2 #13): returns false without mutating history
    ASSERT_FALSE(wand.OnKeyDown(rig.ctx, kVkI, true, true, false));
    ASSERT_FALSE(wand.OnKeyDown(rig.ctx, kVkI, false, true, false));
    ASSERT_EQ(rig.history.UndoCount(), size_t(4));

    // 5. Undo/Redo chain verifying SelectionChangeCommand fidelity
    ASSERT_TRUE(rig.history.Undo(rig.doc)); // back to step 3 (84 px)
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(6, 6), static_cast<uint8_t>(0));

    ASSERT_TRUE(rig.history.Undo(rig.doc)); // back to step 2 (100 px)
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(100));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(6, 6), static_cast<uint8_t>(255));

    ASSERT_TRUE(rig.history.Undo(rig.doc)); // back to step 1 (84 px)
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));

    ASSERT_TRUE(rig.history.Undo(rig.doc)); // back to initial empty selection
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(0));

    // Redo all 4 steps
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(100));
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(84));
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(1516));
}

TEST_CASE(SelectionMask_ExtractBoundarySegments_Validity) {
    // 1. Empty mask -> no segments
    SelectionMask emptyMask(20, 20);
    ASSERT_TRUE(emptyMask.ExtractBoundarySegments().empty());

    // 2. Canvas-edge touching selection + hole + isolated corner pixel
    SelectionMask mask(24, 24);
    mask.SetRect(RectI{0, 0, 10, 10}, CombineMode::Replace);
    mask.SetRect(RectI{3, 3, 4, 4}, CombineMode::Subtract); // interior hole
    mask.SetAlpha(23, 23, 255);                            // bottom-right boundary corner
    mask.SetAlpha(12, 12, 128);                            // exact threshold >= 128
    mask.SetAlpha(13, 12, 127);                            // just below threshold < 128
    VerifyBoundarySegmentsMatchMask(mask);

    // 3. Feathered MagicWand selection contour validity
    PixelBuffer buf(48, 48, {10, 10, 10, 255});
    FillRect(buf, RectI{12, 10, 20, 24}, {220, 180, 40, 255});
    // Cut a diagonal notch
    for (int i = 0; i < 6; ++i) {
        buf.SetPixel(12 + i, 10 + i, {10, 10, 10, 255});
    }

    MagicWandOptions opts;
    opts.tolerance = 0;
    opts.featherPx = 3.0f;
    std::vector<uint8_t> rawMask;
    ASSERT_TRUE(ComputeMagicWandMask(buf, 20, 20, opts, rawMask));

    SelectionMask wandMask(48, 48);
    wandMask.ApplyBuffer(rawMask, 48, 48, CombineMode::Replace);
    VerifyBoundarySegmentsMatchMask(wandMask);
}

TEST_CASE(MagicWandTool_OptionsClampingAndEdgeNoOps) {
    MagicWandTool wand;
    ASSERT_EQ(wand.Id(), ToolId::MagicWand);
    ASSERT_FALSE(wand.IsActive());

    wand.SetTolerance(-10);
    ASSERT_EQ(wand.Tolerance(), 0);
    wand.SetTolerance(999);
    ASSERT_EQ(wand.Tolerance(), 255);
    wand.SetTolerance(42);
    ASSERT_EQ(wand.Tolerance(), 42);

    wand.SetFeatherPx(-2.0f);
    ASSERT_NEAR(wand.FeatherPx(), 0.0f, 1e-6f);
    wand.SetFeatherPx(25.0f);
    ASSERT_NEAR(wand.FeatherPx(), 10.0f, 1e-6f);
    wand.SetFeatherPx(3.5f);
    ASSERT_NEAR(wand.FeatherPx(), 3.5f, 1e-6f);

    WandTestRig rig(16, 16, {100, 100, 100, 255});
    // Out-of-bounds click should not mutate selection or push undo
    wand.OnPointerDown(rig.ctx, PointerEvent{{-1.0f, 5.0f}, 0});
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));

    wand.OnPointerDown(rig.ctx, PointerEvent{{16.0f, 5.0f}, 0});
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));

    wand.OnPointerDown(rig.ctx, PointerEvent{{5.0f, -1.0f}, 0});
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));

    wand.OnPointerDown(rig.ctx, PointerEvent{{5.0f, 16.0f}, 0});
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));

    OverlayDrawList overlay;
    wand.BuildOverlay(overlay);
    ASSERT_TRUE(overlay.rects.empty());
    ASSERT_TRUE(overlay.lines.empty());
}

TEST_CASE(MagicWand_DeselectAndEmptyInvertPolicy) {
    WandTestRig rig(32, 32, {20, 20, 20, 255});
    FillRect(rig.doc.ActiveLayer()->buffer, RectI{8, 8, 12, 12}, {220, 60, 40, 255});
    rig.doc.Composite();

    auto guardedInvert = [&](Document& doc, HistoryManager& history) -> bool {
        if (!doc.Selection().HasSelection()) {
            return false; // R2 #13 empty-selection invert guard policy
        }
        SelectionMask before = doc.Selection();
        doc.Selection().Invert();
        SelectionMask after = doc.Selection();
        history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Invert Selection"));
        return true;
    };

    auto deselect = [&](Document& doc, HistoryManager& history) -> bool {
        if (!doc.Selection().HasSelection()) {
            return false;
        }
        SelectionMask before = doc.Selection();
        doc.Selection().Clear();
        SelectionMask after = doc.Selection();
        history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Deselect"));
        return true;
    };

    // R2 #13: Empty selection guarded invert is a no-op; direct SelectionMask::Invert() stays pure
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_FALSE(guardedInvert(rig.doc, rig.history));
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));
    ASSERT_FALSE(deselect(rig.doc, rig.history));
    ASSERT_EQ(rig.history.UndoCount(), size_t(0));

    {
        SelectionMask pureMask(16, 16);
        ASSERT_FALSE(pureMask.HasSelection());
        pureMask.Invert();
        ASSERT_TRUE(pureMask.HasSelection());
        ASSERT_EQ(CountSelectedPixels(pureMask), size_t(256));
    }

    // Magic Wand selects 12x12 = 144 px block
    MagicWandTool wand;
    wand.SetTolerance(0);
    wand.OnPointerDown(rig.ctx, PointerEvent{{12.0f, 12.0f}, 0});
    ASSERT_TRUE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(144));
    ASSERT_FALSE(rig.doc.Selection().ExtractBoundarySegments().empty());

    // Guarded invert on non-empty selection succeeds -> 1024 - 144 = 880 px
    ASSERT_TRUE(guardedInvert(rig.doc, rig.history));
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(880));
    ASSERT_EQ(rig.history.UndoCount(), size_t(2));

    // R2 #7: Deselect clears selection and Marching Ants boundary segments, Undo restores, Redo re-clears
    ASSERT_TRUE(deselect(rig.doc, rig.history));
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(0));
    ASSERT_TRUE(rig.doc.Selection().ExtractBoundarySegments().empty());
    ASSERT_EQ(rig.history.UndoCount(), size_t(3));

    ASSERT_TRUE(rig.history.Undo(rig.doc));
    ASSERT_TRUE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(880));
    ASSERT_FALSE(rig.doc.Selection().ExtractBoundarySegments().empty());

    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_FALSE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(rig.doc.Selection()), size_t(0));
    ASSERT_TRUE(rig.doc.Selection().ExtractBoundarySegments().empty());
}

int main() {
    return ::mypaint::test::RunAllTests();
}
