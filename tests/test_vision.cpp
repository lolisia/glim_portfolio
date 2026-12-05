#include "TestHarness.h"

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/Layer.h"
#include "core/PixelBuffer.h"
#include "core/SelectionMask.h"
#include "core/Types.h"
#include "vision/ColorSpace.h"
#include "vision/GCGraph.h"
#include "vision/GMM.h"
#include "vision/GrabCutEngine.h"
#include "vision/RemoveBgWorker.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

using namespace mypaint::core;
using namespace mypaint::vision;

namespace {

void FillRect(PixelBuffer& buf, RectI rect, ColorBGRA color) {
    const RectI clipped = rect.Intersect(RectI{0, 0, buf.Width(), buf.Height()});
    for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
        uint8_t* row = buf.RowPtr(y);
        for (int32_t x = clipped.x; x < clipped.Right(); ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = color.b;
            p[1] = color.g;
            p[2] = color.r;
            p[3] = color.a;
        }
    }
}

double ComputeBinaryIoU(
    const std::vector<uint8_t>& alphaMask,
    const std::vector<uint8_t>& groundTruthFg,
    uint8_t threshold = 128) {
    if (alphaMask.size() != groundTruthFg.size() || alphaMask.empty()) {
        return 0.0;
    }
    size_t intersectionCount = 0;
    size_t unionCount = 0;
    for (size_t i = 0; i < alphaMask.size(); ++i) {
        const bool predFg = alphaMask[i] >= threshold;
        const bool trueFg = groundTruthFg[i] != 0;
        if (predFg && trueFg) {
            ++intersectionCount;
        }
        if (predFg || trueFg) {
            ++unionCount;
        }
    }
    if (unionCount == 0) {
        return 1.0;
    }
    return static_cast<double>(intersectionCount) / static_cast<double>(unionCount);
}

// Helper to build a synthetic FG/BG image with subtle texture variation so
// GMM components and edge contrast behave realistically.
void MakeSyntheticRectScene(
    int32_t width,
    int32_t height,
    RectI fgRect,
    PixelBuffer& outImage,
    std::vector<uint8_t>& outGtFg) {
    ASSERT_TRUE(outImage.Create(width, height, ColorBGRA{220, 235, 240, 255}));
    outGtFg.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);

    for (int32_t y = 0; y < height; ++y) {
        uint8_t* row = outImage.RowPtr(y);
        uint8_t* gtRow = outGtFg.data() + static_cast<size_t>(y) * static_cast<size_t>(width);
        const uint8_t waveY = static_cast<uint8_t>((y * 7) % 15);
        for (int32_t x = 0; x < width; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            const uint8_t waveX = static_cast<uint8_t>((x * 5) % 13);
            if (fgRect.Contains(x, y)) {
                // Warm crimson/orange subject
                p[0] = static_cast<uint8_t>(25 + (waveX % 10));
                p[1] = static_cast<uint8_t>(45 + (waveY % 12));
                p[2] = static_cast<uint8_t>(210 + ((waveX + waveY) % 25));
                p[3] = 255;
                gtRow[x] = 1;
            } else {
                // Cool slate/blue background
                p[0] = static_cast<uint8_t>(205 + (waveX % 18));
                p[1] = static_cast<uint8_t>(180 + (waveY % 14));
                p[2] = static_cast<uint8_t>(40 + ((waveX + waveY) % 16));
                p[3] = 255;
            }
        }
    }
}

bool BuffersEqual(const PixelBuffer& a, const PixelBuffer& b) {
    if (a.Width() != b.Width() || a.Height() != b.Height()) {
        return false;
    }
    for (int32_t y = 0; y < a.Height(); ++y) {
        const uint8_t* ra = a.RowPtr(y);
        const uint8_t* rb = b.RowPtr(y);
        for (int32_t x = 0; x < a.Width() * 4; ++x) {
            if (ra[x] != rb[x]) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

// ============================================================================
// ColorSpace Tests
// ============================================================================

TEST_CASE(ColorSpace_LabSanityAndDeltaE76) {
    const ColorLab black = RgbToLab(0, 0, 0);
    ASSERT_NEAR(black.L, 0.0f, 0.1f);
    ASSERT_NEAR(black.a, 0.0f, 0.1f);
    ASSERT_NEAR(black.b, 0.0f, 0.1f);

    const ColorLab white = RgbToLab(255, 255, 255);
    ASSERT_NEAR(white.L, 100.0f, 0.1f);
    ASSERT_NEAR(white.a, 0.0f, 0.2f);
    ASSERT_NEAR(white.b, 0.0f, 0.2f);

    const ColorLab red = RgbToLab(255, 0, 0);
    const ColorLab green = RgbToLab(0, 255, 0);
    const ColorLab blue = RgbToLab(0, 0, 255);
    const ColorLab yellow = RgbToLab(255, 255, 0);

    ASSERT_TRUE(red.a > 50.0f);
    ASSERT_TRUE(green.a < -50.0f);
    ASSERT_TRUE(blue.b < -50.0f);
    ASSERT_TRUE(yellow.b > 50.0f);

    // Symmetry and metric properties of DeltaE76
    ASSERT_NEAR(DeltaE76(red, red), 0.0f, 1e-6f);
    const float dRG = DeltaE76(red, green);
    const float dGR = DeltaE76(green, red);
    ASSERT_NEAR(dRG, dGR, 1e-5f);
    ASSERT_TRUE(dRG > 100.0f);

    // Near colors should have small DeltaE76 compared to far colors
    const ColorLab redSlightlyDarker = RgbToLab(248, 4, 4);
    ASSERT_TRUE(DeltaE76(red, redSlightlyDarker) < 5.0f);
    ASSERT_TRUE(DeltaE76(red, redSlightlyDarker) < DeltaE76(red, blue));

    // Overload accepting ColorBGRA matches (r, g, b)
    const ColorLab viaStruct = RgbToLab(ColorBGRA{40, 120, 200, 128});
    const ColorLab viaChannels = RgbToLab(200, 120, 40);
    ASSERT_NEAR(viaStruct.L, viaChannels.L, 1e-6f);
    ASSERT_NEAR(viaStruct.a, viaChannels.a, 1e-6f);
    ASSERT_NEAR(viaStruct.b, viaChannels.b, 1e-6f);
}

TEST_CASE(ColorSpace_HsvRoundTripAndWrapAround) {
    const std::array<ColorBGRA, 10> samples = {{
        {0, 0, 0, 255},
        {255, 255, 255, 255},
        {128, 128, 128, 255},
        {0, 0, 255, 255},
        {0, 255, 0, 255},
        {255, 0, 0, 255},
        {0, 255, 255, 255},
        {255, 255, 0, 255},
        {37, 149, 211, 180},
        {193, 64, 112, 77},
    }};

    for (const auto& c : samples) {
        const ColorHSV hsv = RgbToHsv(c.r, c.g, c.b);
        ASSERT_TRUE(std::isfinite(hsv.h) && hsv.h >= 0.0f && hsv.h < 360.0f);
        ASSERT_TRUE(std::isfinite(hsv.s) && hsv.s >= 0.0f && hsv.s <= 1.0f);
        ASSERT_TRUE(std::isfinite(hsv.v) && hsv.v >= 0.0f && hsv.v <= 1.0f);

        const ColorBGRA rt = HsvToRgb(hsv.h, hsv.s, hsv.v, c.a);
        ASSERT_EQ(rt.a, c.a);
        ASSERT_TRUE(std::abs(static_cast<int>(rt.r) - static_cast<int>(c.r)) <= 1);
        ASSERT_TRUE(std::abs(static_cast<int>(rt.g) - static_cast<int>(c.g)) <= 1);
        ASSERT_TRUE(std::abs(static_cast<int>(rt.b) - static_cast<int>(c.b)) <= 1);
    }

    // Hue wrap-around (-60 deg == 300 deg == 660 deg)
    const ColorBGRA cNeg = HsvToRgb(-60.0f, 1.0f, 1.0f, 200);
    const ColorBGRA c300 = HsvToRgb(300.0f, 1.0f, 1.0f, 200);
    const ColorBGRA c660 = HsvToRgb(660.0f, 1.0f, 1.0f, 200);
    ASSERT_EQ(cNeg, c300);
    ASSERT_EQ(c300, c660);
    ASSERT_EQ(c300.r, static_cast<uint8_t>(255));
    ASSERT_EQ(c300.g, static_cast<uint8_t>(0));
    ASSERT_EQ(c300.b, static_cast<uint8_t>(255));
    ASSERT_EQ(c300.a, static_cast<uint8_t>(200));
}

// ============================================================================
// GMM Tests
// ============================================================================

TEST_CASE(GMM_UniformConstantColorNonSingularity) {
    GMM gmm;
    std::vector<std::array<double, 3>> uniformSamples(64, {128.0, 64.0, 200.0});
    gmm.InitWithKMeansPP(uniformSamples, 42);

    double totalWeight = 0.0;
    bool hasActiveComp = false;
    for (int c = 0; c < GMM::kComponents; ++c) {
        const auto& comp = gmm.GetComponent(c);
        ASSERT_TRUE(std::isfinite(comp.det));
        ASSERT_TRUE(comp.det > 0.0);
        ASSERT_TRUE(comp.cov[0][0] >= 0.01);
        ASSERT_TRUE(comp.cov[1][1] >= 0.01);
        ASSERT_TRUE(comp.cov[2][2] >= 0.01);
        totalWeight += comp.weight;
        if (comp.weight > 0.0) {
            hasActiveComp = true;
            ASSERT_NEAR(comp.mean[0], 128.0, 1e-6);
            ASSERT_NEAR(comp.mean[1], 64.0, 1e-6);
            ASSERT_NEAR(comp.mean[2], 200.0, 1e-6);
            ASSERT_NEAR(comp.cov[0][0], 0.01, 1e-6);
            ASSERT_NEAR(comp.det, 0.01 * 0.01 * 0.01, 1e-12);
        }
    }
    ASSERT_TRUE(hasActiveComp);
    ASSERT_NEAR(totalWeight, 1.0, 1e-6);

    const double probCenter = gmm.Probability(128.0, 64.0, 200.0);
    const double nllCenter = gmm.NegativeLogLikelihood(128.0, 64.0, 200.0);
    const double nllFar = gmm.NegativeLogLikelihood(0.0, 255.0, 0.0);
    ASSERT_TRUE(std::isfinite(probCenter) && probCenter > 0.0);
    ASSERT_TRUE(std::isfinite(nllCenter));
    ASSERT_TRUE(std::isfinite(nllFar));
    ASSERT_TRUE(nllCenter < nllFar);

    const int compIdx = gmm.MostLikelyComponent(128.0, 64.0, 200.0);
    ASSERT_TRUE(compIdx >= 0 && compIdx < GMM::kComponents);
}

TEST_CASE(GMM_EmptyAndSmallSampleSafety) {
    // Empty sample set
    {
        GMM gmm;
        std::vector<std::array<double, 3>> emptySamples;
        gmm.InitWithKMeansPP(emptySamples, 42);

        for (int c = 0; c < GMM::kComponents; ++c) {
            const auto& comp = gmm.GetComponent(c);
            ASSERT_TRUE(std::isfinite(comp.det) && comp.det > 0.0);
            ASSERT_NEAR(comp.weight, 0.0, 1e-9);
        }
        const double p = gmm.Probability(100.0, 100.0, 100.0);
        const double nll = gmm.NegativeLogLikelihood(100.0, 100.0, 100.0);
        ASSERT_TRUE(std::isfinite(p));
        ASSERT_TRUE(std::isfinite(nll));
        const int best = gmm.MostLikelyComponent(100.0, 100.0, 100.0);
        ASSERT_TRUE(best >= 0 && best < GMM::kComponents);
    }

    // Fewer than kComponents (3 samples)
    {
        GMM gmm;
        std::vector<std::array<double, 3>> fewSamples = {
            {10.0, 20.0, 30.0},
            {200.0, 50.0, 10.0},
            {40.0, 220.0, 90.0}
        };
        gmm.InitWithKMeansPP(fewSamples, 123);

        double sumWeights = 0.0;
        for (int c = 0; c < GMM::kComponents; ++c) {
            const auto& comp = gmm.GetComponent(c);
            ASSERT_TRUE(std::isfinite(comp.det) && comp.det > 0.0);
            sumWeights += comp.weight;
        }
        ASSERT_NEAR(sumWeights, 1.0, 1e-6);
        ASSERT_TRUE(gmm.Probability(10.0, 20.0, 30.0) > gmm.Probability(128.0, 128.0, 128.0));
        ASSERT_TRUE(std::isfinite(gmm.NegativeLogLikelihood(128.0, 128.0, 128.0)));
    }
}

TEST_CASE(GMM_TwoClusterDiscrimination) {
    std::vector<std::array<double, 3>> fgSamples;
    std::vector<std::array<double, 3>> bgSamples;

    for (int i = 0; i < 50; ++i) {
        const double d = static_cast<double>(i % 7) - 3.0;
        fgSamples.push_back({220.0 + d, 30.0 + d * 0.5, 35.0 - d * 0.5});
        bgSamples.push_back({25.0 + d * 0.5, 45.0 - d * 0.5, 215.0 + d});
    }

    GMM fgGmm;
    GMM bgGmm;
    fgGmm.InitWithKMeansPP(fgSamples, 42);
    bgGmm.InitWithKMeansPP(bgSamples, 42);

    // Re-fit one manual EM step using BeginLearning/AddSample/EndLearning
    fgGmm.BeginLearning();
    for (const auto& s : fgSamples) {
        const int c = fgGmm.MostLikelyComponent(s[0], s[1], s[2]);
        fgGmm.AddSample(c, s[0], s[1], s[2]);
    }
    // Verify out-of-range component & NaN inputs are ignored safely
    fgGmm.AddSample(-1, 100.0, 100.0, 100.0);
    fgGmm.AddSample(GMM::kComponents, 100.0, 100.0, 100.0);
    fgGmm.AddSample(0, std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0);
    fgGmm.EndLearning();

    ASSERT_TRUE(fgGmm.Probability(220.0, 30.0, 35.0) > bgGmm.Probability(220.0, 30.0, 35.0));
    ASSERT_TRUE(bgGmm.Probability(25.0, 45.0, 215.0) > fgGmm.Probability(25.0, 45.0, 215.0));
    ASSERT_TRUE(fgGmm.NegativeLogLikelihood(220.0, 30.0, 35.0) < bgGmm.NegativeLogLikelihood(220.0, 30.0, 35.0));
    ASSERT_TRUE(bgGmm.NegativeLogLikelihood(25.0, 45.0, 215.0) < fgGmm.NegativeLogLikelihood(25.0, 45.0, 215.0));
}

// ============================================================================
// GCGraph Tests
// ============================================================================

TEST_CASE(GCGraph_SimpleAsymmetricCut) {
    GCGraph g;
    g.Reserve(2, 1);
    const int n0 = g.AddNode();
    const int n1 = g.AddNode();
    ASSERT_EQ(g.NodeCount(), size_t{2});

    g.AddTerminalWeights(n0, 10.0, 0.0);
    g.AddTerminalWeights(n1, 0.0, 8.0);
    // Asymmetric capacity: 0 -> 1 is 4.0, 1 -> 0 is 1.0
    g.AddEdge(n0, n1, 4.0, 1.0);

    const double flow = g.MaxFlow();
    ASSERT_NEAR(flow, 4.0, 1e-9);
    ASSERT_TRUE(g.InSourceSegment(n0));
    ASSERT_FALSE(g.InSourceSegment(n1));
    ASSERT_FALSE(g.InSourceSegment(-1));
    ASSERT_FALSE(g.InSourceSegment(99));
}

TEST_CASE(GCGraph_MultiPathDirectedResidualGraph) {
    // Classic 4-node internal network with asymmetric edges and residual back-flow:
    // S -> 0 (16), S -> 1 (13)
    // 0 -> 1 (10), 1 -> 0 (4)
    // 0 -> 2 (12), 2 -> 1 (9)
    // 1 -> 3 (14), 3 -> 2 (7)
    // 2 -> T (20), 3 -> T (4)
    // Wait: let's analyze exact max flow for this graph:
    // Path S->0->2->T takes 12 (saturates 0->2).
    // Path S->1->3->T takes 4 (saturates 3->T).
    // Path S->1->0? No, 0->2 is full.
    // Total out of S can go to 2 only via 0->2 (12) and to 3 only via 1->3 (14),
    // and out of {0,1,3} to T: 0->2 (12) + 3->T (4) = 16? Wait: 3->2 has cap 7!
    // So S->1->3->2->T can push min(13-4=9, 14-4=10, 7, 20-12=8) = 7!
    // Total flow = 12 + 4 + 7 = 23!
    // Minimum cut: S-side = {S, 0, 1, 3}, T-side = {2, T}.
    // Cut edges from {S,0,1,3} to {2,T}: (0->2)=12, (3->2)=7, (3->T)=4 => 12+7+4 = 23!
    GCGraph g;
    g.Reserve(4, 5);
    const int n0 = g.AddNode();
    const int n1 = g.AddNode();
    const int n2 = g.AddNode();
    const int n3 = g.AddNode();

    g.AddTerminalWeights(n0, 16.0, 0.0);
    g.AddTerminalWeights(n1, 13.0, 0.0);
    g.AddTerminalWeights(n2, 0.0, 20.0);
    g.AddTerminalWeights(n3, 0.0, 4.0);

    g.AddEdge(n0, n1, 10.0, 4.0);
    g.AddEdge(n0, n2, 12.0, 0.0);
    g.AddEdge(n2, n1, 9.0, 0.0);
    g.AddEdge(n1, n3, 14.0, 0.0);
    g.AddEdge(n3, n2, 7.0, 0.0);

    const double flow = g.MaxFlow();
    ASSERT_NEAR(flow, 23.0, 1e-9);
    ASSERT_TRUE(g.InSourceSegment(n0));
    ASSERT_TRUE(g.InSourceSegment(n1));
    ASSERT_TRUE(g.InSourceSegment(n3));
    ASSERT_FALSE(g.InSourceSegment(n2));
}

TEST_CASE(GCGraph_NegativeAndRepeatedTerminalWeights) {
    // Node A: source=-2, sink=5 -> shifted by +2: source=0, sink=7, base flow=-2
    // Plus repeated AddTerminalWeights(A, 10, 1) -> net source=10, sink=8 => direct=8, trCap=+2, flow=-2+8=6.
    // Wait: let's verify via energy / cut cost!
    // Total cost of assigning node A to S (cutting A->T) = 5 + 1 = 6.
    // Total cost of assigning node A to T (cutting S->A) = -2 + 10 = 8.
    // With node B having source=0, sink=20 and undirected edge (A, B) of cap 100:
    // If both A,B in S: cut cost = (5+1) + 20 = 26.
    // If both A,B in T: cut cost = (-2+10) + 0 = 8.
    // If A in S, B in T: cut cost = 6 + 0 + 100 = 106.
    // Minimum cut energy is 8, with both A and B in Sink segment!
    GCGraph g;
    const int a = g.AddNode();
    const int b = g.AddNode();

    g.AddTerminalWeights(a, -2.0, 5.0);
    g.AddTerminalWeights(a, 10.0, 1.0);
    g.AddTerminalWeights(b, 0.0, 20.0);
    g.AddEdge(a, b, 100.0, 100.0);

    const double flow = g.MaxFlow();
    ASSERT_NEAR(flow, 8.0, 1e-9);
    ASSERT_FALSE(g.InSourceSegment(a));
    ASSERT_FALSE(g.InSourceSegment(b));
}

// ============================================================================
// GrabCutEngine Tests
// ============================================================================

TEST_CASE(GrabCutEngine_AutoMarginRectSeparation) {
    PixelBuffer img;
    std::vector<uint8_t> gtFg;
    const int32_t w = 200;
    const int32_t h = 160;
    MakeSyntheticRectScene(w, h, RectI{40, 30, 120, 100}, img, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.featherRadius = 0.0f;
    params.useJointBilateralRefine = false;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const GrabCutResult res = engine.Run(img, params, state);

    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    ASSERT_TRUE(state.initialized);
    ASSERT_EQ(res.alphaMask.size(), static_cast<size_t>(w) * static_cast<size_t>(h));

    const double iou = ComputeBinaryIoU(res.alphaMask, gtFg);
    ASSERT_TRUE(iou >= 0.90);
}

TEST_CASE(GrabCutEngine_UserRectOffCenterSeparation) {
    PixelBuffer img;
    std::vector<uint8_t> gtFg;
    const int32_t w = 240;
    const int32_t h = 180;
    // Off-center subject
    const RectI subject{20, 20, 100, 90};
    MakeSyntheticRectScene(w, h, subject, img, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::UserRect;
    params.roi = RectI{10, 10, 120, 110};
    params.iterations = 4;
    params.featherRadius = 1.5f;
    params.useJointBilateralRefine = true;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const GrabCutResult res = engine.Run(img, params, state);

    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    const double iou = ComputeBinaryIoU(res.alphaMask, gtFg);
    ASSERT_TRUE(iou >= 0.90);
}

TEST_CASE(GrabCutEngine_UniformColorStability) {
    PixelBuffer uniform;
    ASSERT_TRUE(uniform.Create(128, 96, ColorBGRA{90, 140, 200, 255}));

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.featherRadius = 1.5f;
    params.useJointBilateralRefine = true;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const GrabCutResult res = engine.Run(uniform, params, state);

    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    ASSERT_TRUE(state.initialized);
    ASSERT_NEAR(state.beta, 0.0, 1e-12);
    ASSERT_EQ(res.alphaMask.size(), static_cast<size_t>(128) * static_cast<size_t>(96));
}

TEST_CASE(GrabCutEngine_MaskRefinementThinStrokeBoxProjectionOver640px) {
    // 1280x960 image (> 640px) -> downsampled 2:1 to 640x480 working resolution.
    // Inside UserRect, create:
    //  1) A multi-tone warm foreground subject (red/orange/coral/amber/crimson),
    //  2) Background with gentle texture around (R=40, G=180, B=210),
    //  3) A foreground patch inside UserRect whose color (R=68, G=148, B=170) is
    //     closer to BG than to the warm FG so Run 1 puts it into GC_PR_BGD,
    //  4) An unwanted patch inside UserRect near FG whose color (R=150, G=100, B=110)
    //     starts in GC_PR_FGD on Run 1, then gets removed by a 1px GC_BGD stroke.
    const int32_t w = 1280;
    const int32_t h = 960;
    PixelBuffer img;
    ASSERT_TRUE(img.Create(w, h, ColorBGRA{210, 180, 40, 255}));

    for (int32_t y = 0; y < h; ++y) {
        uint8_t* row = img.RowPtr(y);
        const int waveY = static_cast<int>(std::lround(18.0 * std::cos(static_cast<double>(y) * 0.04)));
        for (int32_t x = 0; x < w; ++x) {
            const int waveX = static_cast<int>(std::lround(18.0 * std::sin(static_cast<double>(x) * 0.04)));
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = static_cast<uint8_t>(210 + waveX);
            p[1] = static_cast<uint8_t>(180 + waveY);
            p[2] = static_cast<uint8_t>(40 + (waveX + waveY) / 2);
            p[3] = 255;
        }
    }

    // Main subject inside ROI (5 distinct warm bands so GMM K=5 models the warm subject)
    const RectI mainFg{200, 200, 320, 500};
    for (int32_t y = mainFg.y; y < mainFg.Bottom(); ++y) {
        const int band = (y - mainFg.y) / 100;
        const ColorBGRA bandColor = (band == 0) ? ColorBGRA{25, 35, 225, 255}
                                  : (band == 1) ? ColorBGRA{20, 95, 235, 255}
                                  : (band == 2) ? ColorBGRA{30, 150, 235, 255}
                                  : (band == 3) ? ColorBGRA{70, 50, 210, 255}
                                                : ColorBGRA{45, 70, 185, 255};
        for (int32_t x = mainFg.x; x < mainFg.Right(); ++x) {
            img.SetPixel(x, y, bandColor);
        }
    }

    // Ambiguous patch inside UserRect that Run 1 classifies as GC_PR_BGD
    const RectI recoverPatch{680, 340, 72, 72};
    FillRect(img, recoverPatch, ColorBGRA{170, 148, 68, 255});

    // Unwanted patch inside UserRect that Run 1 classifies as GC_PR_FGD
    const RectI unwantedPatch{560, 540, 64, 64};
    FillRect(img, unwantedPatch, ColorBGRA{110, 100, 150, 255});

    GrabCutParams initParams;
    initParams.mode = GrabCutInitMode::UserRect;
    initParams.roi = RectI{160, 160, 700, 600}; // encloses mainFg, recoverPatch, and unwantedPatch
    initParams.iterations = 4;
    initParams.maxWorkingSide = 640;
    initParams.featherRadius = 0.0f;
    initParams.useJointBilateralRefine = false;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const GrabCutResult initialRes = engine.Run(img, initParams, state);
    ASSERT_TRUE(initialRes.success);
    ASSERT_EQ(state.workW, 640);
    ASSERT_EQ(state.workH, 480);

    // Verify recoverPatch started in GC_PR_BGD (alpha == 0) and unwantedPatch in GC_PR_FGD (alpha == 255)
    const size_t recCenterIdx = static_cast<size_t>(376) * static_cast<size_t>(w) + static_cast<size_t>(716);
    const size_t unwCenterIdx = static_cast<size_t>(572) * static_cast<size_t>(w) + static_cast<size_t>(592);
    ASSERT_EQ(initialRes.alphaMask[recCenterIdx], static_cast<uint8_t>(0));
    ASSERT_EQ(initialRes.alphaMask[unwCenterIdx], static_cast<uint8_t>(255));

    // Paint thin 1px-wide GC_FGD cross inside recoverPatch and thin 1px-wide GC_BGD cross inside unwantedPatch
    // using odd coordinates so 2x2 box-projection must catch single-pixel strokes!
    std::vector<TrimapLabel> brushTrimap(static_cast<size_t>(w) * static_cast<size_t>(h), TrimapLabel::GC_PR_FGD);
    for (int32_t x = recoverPatch.x + 6; x < recoverPatch.Right() - 6; ++x) {
        brushTrimap[static_cast<size_t>(375) * static_cast<size_t>(w) + static_cast<size_t>(x)] = TrimapLabel::GC_FGD;
    }
    for (int32_t y = recoverPatch.y + 6; y < recoverPatch.Bottom() - 6; ++y) {
        brushTrimap[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(715)] = TrimapLabel::GC_FGD;
    }
    for (int32_t x = unwantedPatch.x + 6; x < unwantedPatch.Right() - 6; ++x) {
        brushTrimap[static_cast<size_t>(571) * static_cast<size_t>(w) + static_cast<size_t>(x)] = TrimapLabel::GC_BGD;
    }
    for (int32_t y = unwantedPatch.y + 6; y < unwantedPatch.Bottom() - 6; ++y) {
        brushTrimap[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(591)] = TrimapLabel::GC_BGD;
    }

    GrabCutParams refineParams = initParams;
    refineParams.mode = GrabCutInitMode::MaskRefinement;
    refineParams.iterations = 3;

    const GrabCutResult refinedRes = engine.Run(img, refineParams, state, &brushTrimap);
    ASSERT_TRUE(refinedRes.success);

    // Verify box-projection updated working trimap at (715/2, 375/2) = (357, 187) -> GC_FGD
    const size_t workFgIdx = static_cast<size_t>(187) * static_cast<size_t>(state.workW) + static_cast<size_t>(357);
    ASSERT_EQ(state.workMask[workFgIdx], TrimapLabel::GC_FGD);

    // Verify box-projection updated working trimap at (591/2, 571/2) = (295, 285) -> GC_BGD
    const size_t workBgIdx = static_cast<size_t>(285) * static_cast<size_t>(state.workW) + static_cast<size_t>(295);
    ASSERT_EQ(state.workMask[workBgIdx], TrimapLabel::GC_BGD);

    // Verify full-res alpha mask marks the 1px stroke pixels accurately
    ASSERT_EQ(refinedRes.alphaMask[static_cast<size_t>(375) * static_cast<size_t>(w) + 715], static_cast<uint8_t>(255));
    ASSERT_EQ(refinedRes.alphaMask[static_cast<size_t>(571) * static_cast<size_t>(w) + 591], static_cast<uint8_t>(0));

    // Verify the surrounding recoverPatch flipped from BG to FG (>= 80%) and unwantedPatch flipped to BG (>= 80%)
    size_t recFgPixels = 0;
    const size_t recTotal = static_cast<size_t>(recoverPatch.w) * static_cast<size_t>(recoverPatch.h);
    for (int32_t y = recoverPatch.y; y < recoverPatch.Bottom(); ++y) {
        for (int32_t x = recoverPatch.x; x < recoverPatch.Right(); ++x) {
            if (refinedRes.alphaMask[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] >= 128) {
                ++recFgPixels;
            }
        }
    }
    ASSERT_TRUE(recFgPixels > (recTotal * 80) / 100);

    size_t unwBgPixels = 0;
    const size_t unwTotal = static_cast<size_t>(unwantedPatch.w) * static_cast<size_t>(unwantedPatch.h);
    for (int32_t y = unwantedPatch.y; y < unwantedPatch.Bottom(); ++y) {
        for (int32_t x = unwantedPatch.x; x < unwantedPatch.Right(); ++x) {
            if (refinedRes.alphaMask[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] < 128) {
                ++unwBgPixels;
            }
        }
    }
    ASSERT_TRUE(unwBgPixels > (unwTotal * 80) / 100);
}

TEST_CASE(GrabCutEngine_4KPerformanceAndJointBilateralAccuracy) {
    const int32_t w = 3840;
    const int32_t h = 2160;
    PixelBuffer img4K;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(w, h, RectI{800, 420, 2240, 1320}, img4K, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.maxWorkingSide = 640;
    params.featherRadius = 1.5f;
    params.useJointBilateralRefine = true;

    GrabCutSessionState state;
    GrabCutEngine engine;

    const auto t0 = std::chrono::steady_clock::now();
    const GrabCutResult res = engine.Run(img4K, params, state);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    std::cout << "             [4K Benchmark] 3840x2160 GrabCut+JointBilateral latency: "
              << elapsedMs << " ms\n";

    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    ASSERT_EQ(state.workW, 640);
    ASSERT_EQ(state.workH, 360);
    ASSERT_EQ(res.alphaMask.size(), static_cast<size_t>(w) * static_cast<size_t>(h));

    const double iou = ComputeBinaryIoU(res.alphaMask, gtFg);
    ASSERT_TRUE(iou >= 0.90);
    ASSERT_TRUE(elapsedMs < 2000.0);

    // Check Joint Bilateral edge feathering creates smooth partial alpha along edge band
    bool hasPartialAlphaOnBoundary = false;
    for (int32_t y = 415; y <= 425; ++y) {
        for (int32_t x = 1000; x < 1100; ++x) {
            const uint8_t a = res.alphaMask[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            if (a > 0 && a < 255) {
                hasPartialAlphaOnBoundary = true;
                break;
            }
        }
        if (hasPartialAlphaOnBoundary) break;
    }
    ASSERT_TRUE(hasPartialAlphaOnBoundary);
}

TEST_CASE(GrabCutEngine_CancellationGraceful) {
    PixelBuffer img;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(320, 240, RectI{60, 40, 200, 160}, img, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;

    // 1. Pre-cancelled flag
    {
        std::atomic<bool> cancelFlag{true};
        GrabCutSessionState state;
        GrabCutEngine engine;
        const GrabCutResult res = engine.Run(img, params, state, nullptr, &cancelFlag);
        ASSERT_TRUE(res.cancelled);
        ASSERT_FALSE(res.success);
    }

    // 2. Cancelled mid-execution via progress callback
    {
        std::atomic<bool> cancelFlag{false};
        GrabCutSessionState state;
        GrabCutEngine engine;
        const GrabCutResult res = engine.Run(
            img,
            params,
            state,
            nullptr,
            &cancelFlag,
            [&](float progress) {
                if (progress >= 0.25f) {
                    cancelFlag.store(true, std::memory_order_relaxed);
                }
            });
        ASSERT_TRUE(res.cancelled);
        ASSERT_FALSE(res.success);
    }
}

// ============================================================================
// RemoveBgWorker Tests
// ============================================================================

TEST_CASE(RemoveBgWorker_ValueCopyAsyncAndMonotonicProgress) {
    PixelBuffer src;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(320, 240, RectI{60, 40, 200, 160}, src, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.featherRadius = 1.0f;

    GrabCutSessionState initialState;
    std::atomic<bool> callbackFired{false};
    std::atomic<bool> callbackSuccess{false};

    RemoveBgWorker worker;
    ASSERT_TRUE(worker.StartAsync(
        src,
        params,
        initialState,
        {},
        [&](GrabCutResult res, GrabCutSessionState) {
            callbackSuccess.store(res.success, std::memory_order_release);
            callbackFired.store(true, std::memory_order_release);
        }));

    // Mutate caller's PixelBuffer and GrabCutSessionState immediately to verify
    // value-copy isolation! If worker shared memory with src, FG/BG would collapse.
    src.Clear(ColorBGRA{0, 0, 0, 255});
    initialState.origW = -999;

    float prevProgress = -0.1f;
    while (worker.IsRunning()) {
        const float p = worker.Progress();
        ASSERT_TRUE(p >= 0.0f && p <= 1.0f);
        ASSERT_TRUE(p >= prevProgress - 1e-5f);
        prevProgress = p;
        std::this_thread::yield();
    }

    worker.Wait();
    ASSERT_FALSE(worker.IsRunning());
    ASSERT_TRUE(worker.HasResult());
    ASSERT_NEAR(worker.Progress(), 1.0f, 1e-6f);
    ASSERT_TRUE(callbackFired.load(std::memory_order_acquire));
    ASSERT_TRUE(callbackSuccess.load(std::memory_order_acquire));

    GrabCutResult res;
    GrabCutSessionState outState;
    ASSERT_TRUE(worker.TakeResult(res, outState));
    ASSERT_FALSE(worker.HasResult());
    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    ASSERT_TRUE(outState.initialized);
    ASSERT_TRUE(ComputeBinaryIoU(res.alphaMask, gtFg) >= 0.90);
}

TEST_CASE(RemoveBgWorker_CancelAndJoinSafety) {
    PixelBuffer src4K;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(3840, 2160, RectI{800, 420, 2240, 1320}, src4K, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 5;

    // 1. Explicit Cancel + Wait
    {
        RemoveBgWorker worker;
        ASSERT_TRUE(worker.StartAsync(src4K, params, GrabCutSessionState{}));
        worker.Cancel();
        worker.Wait();
        ASSERT_FALSE(worker.IsRunning());
        ASSERT_TRUE(worker.HasResult());

        GrabCutResult res;
        ASSERT_TRUE(worker.TakeResult(res));
        // On fast systems it might cancel right away; either cancelled or clean finish is safe,
        // no crash or race. Usually cancelled == true since we cancel immediately.
        ASSERT_TRUE(res.cancelled || res.success);
    }

    // 2. Destructor while running (must cancel and join cleanly without std::terminate)
    {
        RemoveBgWorker worker;
        ASSERT_TRUE(worker.StartAsync(std::move(src4K), params, GrabCutSessionState{}));
    }
}

TEST_CASE(RemoveBgWorker_ApplyExtractConvertWithUndoRedo) {
    const int32_t w = 8;
    const int32_t h = 6;
    Document doc;
    ASSERT_TRUE(doc.NewDocument(w, h, ColorBGRA{20, 40, 200, 255}));
    HistoryManager history;

    // Set semi-transparent pixel on active layer to test straight-alpha multiplication
    doc.ActiveLayer()->buffer.SetPixel(2, 2, ColorBGRA{10, 80, 160, 200});
    const PixelBuffer originalBuf = doc.ActiveLayer()->buffer;

    std::vector<uint8_t> alphaMask(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    // Keep left half (x < 4) opaque, x==4 partial (128), right half (x >= 5) transparent
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            if (x < 4) alphaMask[static_cast<size_t>(y) * w + x] = 255;
            else if (x == 4) alphaMask[static_cast<size_t>(y) * w + x] = 128;
            else alphaMask[static_cast<size_t>(y) * w + x] = 0;
        }
    }

    // 1. ApplyAlphaToActiveLayer + Undo/Redo
    ASSERT_TRUE(RemoveBgWorker::ApplyAlphaToActiveLayer(doc, history, alphaMask));
    ASSERT_TRUE(doc.IsModified());
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(0, 0), (ColorBGRA{20, 40, 200, 255}));
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(4, 0), (ColorBGRA{20, 40, 200, 128}));
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(6, 0), (ColorBGRA{20, 40, 200, 0})); // straight RGB preserved
    const uint8_t expectedModA = static_cast<uint8_t>((200U * 255U + 127U) / 255U);
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(2, 2), (ColorBGRA{10, 80, 160, expectedModA}));

    const PixelBuffer afterApplyBuf = doc.ActiveLayer()->buffer;
    ASSERT_TRUE(history.CanUndo());
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(BuffersEqual(doc.ActiveLayer()->buffer, originalBuf));
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_TRUE(BuffersEqual(doc.ActiveLayer()->buffer, afterApplyBuf));

    // Locked layer rejection
    doc.ActiveLayer()->locked = true;
    ASSERT_FALSE(RemoveBgWorker::ApplyAlphaToActiveLayer(doc, history, alphaMask));
    doc.ActiveLayer()->locked = false;

    // Reset active layer via undo for clean ExtractSubjectToNewLayer test
    ASSERT_TRUE(history.Undo(doc));

    // 2. ExtractSubjectToNewLayer + Undo/Redo
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_TRUE(RemoveBgWorker::ExtractSubjectToNewLayer(doc, history, alphaMask));
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    // Original layer remains untouched
    ASSERT_TRUE(BuffersEqual(doc.GetLayer(0)->buffer, originalBuf));

    const Layer* extracted = doc.GetLayer(1);
    ASSERT_TRUE(extracted != nullptr);
    ASSERT_EQ(extracted->name, std::wstring(L"Extracted Subject"));
    ASSERT_EQ(extracted->buffer.GetPixel(0, 0), (ColorBGRA{20, 40, 200, 255}));
    ASSERT_EQ(extracted->buffer.GetPixel(4, 0), (ColorBGRA{20, 40, 200, 128}));
    ASSERT_EQ(extracted->buffer.GetPixel(6, 0), (ColorBGRA{0, 0, 0, 0})); // zeroed when alpha==0

    const PixelBuffer extractedCopy = extracted->buffer;
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    ASSERT_TRUE(BuffersEqual(doc.GetLayer(1)->buffer, extractedCopy));

    // 3. ConvertToSelectionMask + Undo/Redo
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_TRUE(RemoveBgWorker::ConvertToSelectionMask(doc, history, alphaMask));
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(doc.Selection().Bounds(), (RectI{0, 0, 5, h}));
    ASSERT_EQ(doc.Selection().GetAlpha(0, 0), static_cast<uint8_t>(255));
    ASSERT_EQ(doc.Selection().GetAlpha(4, 0), static_cast<uint8_t>(128));
    ASSERT_EQ(doc.Selection().GetAlpha(5, 0), static_cast<uint8_t>(0));

    ASSERT_TRUE(history.Undo(doc));
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(doc.Selection().Bounds(), (RectI{0, 0, 5, h}));

    // Mismatched mask size fails cleanly
    std::vector<uint8_t> badMask(4, 255);
    ASSERT_FALSE(RemoveBgWorker::ApplyAlphaToActiveLayer(doc, history, badMask));
    ASSERT_FALSE(RemoveBgWorker::ExtractSubjectToNewLayer(doc, history, badMask));
    ASSERT_FALSE(RemoveBgWorker::ConvertToSelectionMask(doc, history, badMask));
}

int main() {
    return mypaint::test::RunAllTests();
}
