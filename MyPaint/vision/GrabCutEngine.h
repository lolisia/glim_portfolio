#pragma once

#include "core/PixelBuffer.h"
#include "core/Types.h"
#include "vision/GMM.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

namespace mypaint::vision {

enum class TrimapLabel : uint8_t {
    GC_BGD = 0,
    GC_FGD = 1,
    GC_PR_BGD = 2,
    GC_PR_FGD = 3
};

enum class GrabCutInitMode : uint8_t {
    AutoMarginRect = 0,
    UserRect,
    MaskRefinement
};

struct GrabCutParams {
    GrabCutInitMode mode = GrabCutInitMode::AutoMarginRect;
    core::RectI roi{};              // used in UserRect mode (original image coords)
    float autoMarginRatio = 0.06f;  // 6% margin on each edge for AutoMarginRect
    int iterations = 4;             // 3..5 EM + MinCut iterations
    int maxWorkingSide = 640;       // downsample if max(W,H) > 640
    float gamma = 50.0f;
    float featherRadius = 1.5f;
    bool useJointBilateralRefine = true;
};

struct GrabCutSessionState {
    int origW = 0, origH = 0;
    int workW = 0, workH = 0;
    std::vector<uint8_t> workRgb;       // workW * workH * 3 (R, G, B)
    std::vector<TrimapLabel> workMask;  // workW * workH
    GMM fgGmm;
    GMM bgGmm;
    double beta = 0.0;
    std::vector<double> nLeft, nUpLeft, nUp, nUpRight;
    bool initialized = false;
};

struct GrabCutResult {
    std::vector<uint8_t> alphaMask;     // origW * origH [0..255]
    bool cancelled = false;
    bool success = false;
};

class GrabCutEngine {
public:
    GrabCutResult Run(
        const core::PixelBuffer& src,
        const GrabCutParams& params,
        GrabCutSessionState& state,
        const std::vector<TrimapLabel>* fullResUserBrushTrimap = nullptr,
        const std::atomic<bool>* cancelFlag = nullptr,
        std::function<void(float progress)> onProgress = nullptr);
};

} // namespace mypaint::vision
