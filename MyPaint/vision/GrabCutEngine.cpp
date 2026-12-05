#include "vision/GrabCutEngine.h"

#include "vision/GCGraph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mypaint::vision {

namespace {

inline uint8_t ClampByte(int v) noexcept {
    if (v <= 0) {
        return 0;
    }
    if (v >= 255) {
        return 255;
    }
    return static_cast<uint8_t>(v);
}

inline double ColorSqDist(const uint8_t* rgbA, const uint8_t* rgbB) noexcept {
    const double dr = static_cast<double>(rgbA[0]) - static_cast<double>(rgbB[0]);
    const double dg = static_cast<double>(rgbA[1]) - static_cast<double>(rgbB[1]);
    const double db = static_cast<double>(rgbA[2]) - static_cast<double>(rgbB[2]);
    return dr * dr + dg * dg + db * db;
}

void DownsampleBoxAverageRgb(
    const core::PixelBuffer& src,
    int origW,
    int origH,
    int workW,
    int workH,
    std::vector<uint8_t>& outRgb) {
    outRgb.resize(static_cast<size_t>(workW) * static_cast<size_t>(workH) * 3ULL);

    if (workW == origW && workH == origH) {
        for (int y = 0; y < origH; ++y) {
            const uint8_t* srcRow = src.RowPtr(y);
            uint8_t* dstRow = outRgb.data() + static_cast<size_t>(y) * static_cast<size_t>(workW) * 3ULL;
            for (int x = 0; x < origW; ++x) {
                const uint8_t* sp = srcRow + static_cast<size_t>(x) * 4ULL;
                uint8_t* dp = dstRow + static_cast<size_t>(x) * 3ULL;
                dp[0] = sp[2]; // R
                dp[1] = sp[1]; // G
                dp[2] = sp[0]; // B
            }
        }
        return;
    }

    std::vector<int> xStarts(static_cast<size_t>(workW));
    std::vector<int> xEnds(static_cast<size_t>(workW));
    for (int wx = 0; wx < workW; ++wx) {
        const int x0 = static_cast<int>(static_cast<int64_t>(wx) * origW / workW);
        const int x1 = (std::min)(origW, (std::max)(x0 + 1, static_cast<int>(static_cast<int64_t>(wx + 1) * origW / workW)));
        xStarts[static_cast<size_t>(wx)] = x0;
        xEnds[static_cast<size_t>(wx)] = x1;
    }

    for (int wy = 0; wy < workH; ++wy) {
        const int y0 = static_cast<int>(static_cast<int64_t>(wy) * origH / workH);
        const int y1 = (std::min)(origH, (std::max)(y0 + 1, static_cast<int>(static_cast<int64_t>(wy + 1) * origH / workH)));
        const int boxH = y1 - y0;
        uint8_t* dstRow = outRgb.data() + static_cast<size_t>(wy) * static_cast<size_t>(workW) * 3ULL;

        for (int wx = 0; wx < workW; ++wx) {
            const int x0 = xStarts[static_cast<size_t>(wx)];
            const int x1 = xEnds[static_cast<size_t>(wx)];
            const uint32_t count = static_cast<uint32_t>((x1 - x0) * boxH);

            uint32_t sumR = 0;
            uint32_t sumG = 0;
            uint32_t sumB = 0;
            for (int sy = y0; sy < y1; ++sy) {
                const uint8_t* srcRow = src.RowPtr(sy) + static_cast<size_t>(x0) * 4ULL;
                for (int sx = x0; sx < x1; ++sx) {
                    sumB += srcRow[0];
                    sumG += srcRow[1];
                    sumR += srcRow[2];
                    srcRow += 4;
                }
            }

            const uint32_t half = count / 2U;
            uint8_t* dp = dstRow + static_cast<size_t>(wx) * 3ULL;
            dp[0] = static_cast<uint8_t>((sumR + half) / count);
            dp[1] = static_cast<uint8_t>((sumG + half) / count);
            dp[2] = static_cast<uint8_t>((sumB + half) / count);
        }
    }
}

void ComputeBetaAndNLinks(
    const std::vector<uint8_t>& workRgb,
    int workW,
    int workH,
    double gamma,
    double& outBeta,
    std::vector<double>& nLeft,
    std::vector<double>& nUpLeft,
    std::vector<double>& nUp,
    std::vector<double>& nUpRight) {
    const size_t numPixels = static_cast<size_t>(workW) * static_cast<size_t>(workH);
    nLeft.assign(numPixels, 0.0);
    nUpLeft.assign(numPixels, 0.0);
    nUp.assign(numPixels, 0.0);
    nUpRight.assign(numPixels, 0.0);

    double sumSqDiff = 0.0;
    size_t edgeCount = 0;

    for (int y = 0; y < workH; ++y) {
        for (int x = 0; x < workW; ++x) {
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(workW) + static_cast<size_t>(x);
            const uint8_t* p = workRgb.data() + idx * 3ULL;

            if (x > 0) {
                const uint8_t* q = workRgb.data() + (idx - 1ULL) * 3ULL;
                sumSqDiff += ColorSqDist(p, q);
                ++edgeCount;
            }
            if (x > 0 && y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW) - 1ULL) * 3ULL;
                sumSqDiff += ColorSqDist(p, q);
                ++edgeCount;
            }
            if (y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW)) * 3ULL;
                sumSqDiff += ColorSqDist(p, q);
                ++edgeCount;
            }
            if (x + 1 < workW && y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW) + 1ULL) * 3ULL;
                sumSqDiff += ColorSqDist(p, q);
                ++edgeCount;
            }
        }
    }

    const double avgSqDiff = (edgeCount > 0) ? (sumSqDiff / static_cast<double>(edgeCount)) : 0.0;
    const double beta = (avgSqDiff > 1e-6) ? (1.0 / (2.0 * avgSqDiff)) : 0.0;
    outBeta = beta;

    const double safeGamma = (std::max)(0.0, gamma);
    const double diagGamma = safeGamma / std::sqrt(2.0);

    for (int y = 0; y < workH; ++y) {
        for (int x = 0; x < workW; ++x) {
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(workW) + static_cast<size_t>(x);
            const uint8_t* p = workRgb.data() + idx * 3ULL;

            if (x > 0) {
                const uint8_t* q = workRgb.data() + (idx - 1ULL) * 3ULL;
                nLeft[idx] = safeGamma * std::exp(-beta * ColorSqDist(p, q));
            }
            if (x > 0 && y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW) - 1ULL) * 3ULL;
                nUpLeft[idx] = diagGamma * std::exp(-beta * ColorSqDist(p, q));
            }
            if (y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW)) * 3ULL;
                nUp[idx] = safeGamma * std::exp(-beta * ColorSqDist(p, q));
            }
            if (x + 1 < workW && y > 0) {
                const uint8_t* q = workRgb.data() + (idx - static_cast<size_t>(workW) + 1ULL) * 3ULL;
                nUpRight[idx] = diagGamma * std::exp(-beta * ColorSqDist(p, q));
            }
        }
    }
}

void BilinearUpsampleAlpha(
    const std::vector<TrimapLabel>& workMask,
    int workW,
    int workH,
    int origW,
    int origH,
    std::vector<uint8_t>& outAlpha) {
    const size_t total = static_cast<size_t>(origW) * static_cast<size_t>(origH);
    outAlpha.resize(total);

    std::vector<uint8_t> workBinary(static_cast<size_t>(workW) * static_cast<size_t>(workH), 0);
    for (size_t i = 0; i < workMask.size(); ++i) {
        const TrimapLabel lbl = workMask[i];
        workBinary[i] = (lbl == TrimapLabel::GC_FGD || lbl == TrimapLabel::GC_PR_FGD) ? 255 : 0;
    }

    if (workW == origW && workH == origH) {
        outAlpha = std::move(workBinary);
        return;
    }

    std::vector<int> x0Lut(static_cast<size_t>(origW));
    std::vector<int> x1Lut(static_cast<size_t>(origW));
    std::vector<float> txLut(static_cast<size_t>(origW));

    const float scaleX = static_cast<float>(workW) / static_cast<float>(origW);
    const float maxWX = static_cast<float>(workW - 1);
    for (int x = 0; x < origW; ++x) {
        float fx = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
        fx = (std::max)(0.0f, (std::min)(maxWX, fx));
        const int x0 = static_cast<int>(std::floor(fx));
        const int x1 = (std::min)(workW - 1, x0 + 1);
        x0Lut[static_cast<size_t>(x)] = x0;
        x1Lut[static_cast<size_t>(x)] = x1;
        txLut[static_cast<size_t>(x)] = fx - static_cast<float>(x0);
    }

    const float scaleY = static_cast<float>(workH) / static_cast<float>(origH);
    const float maxWY = static_cast<float>(workH - 1);
    for (int y = 0; y < origH; ++y) {
        float fy = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
        fy = (std::max)(0.0f, (std::min)(maxWY, fy));
        const int y0 = static_cast<int>(std::floor(fy));
        const int y1 = (std::min)(workH - 1, y0 + 1);
        const float ty = fy - static_cast<float>(y0);
        const float ity = 1.0f - ty;

        const uint8_t* row0 = workBinary.data() + static_cast<size_t>(y0) * static_cast<size_t>(workW);
        const uint8_t* row1 = workBinary.data() + static_cast<size_t>(y1) * static_cast<size_t>(workW);
        uint8_t* dstRow = outAlpha.data() + static_cast<size_t>(y) * static_cast<size_t>(origW);

        for (int x = 0; x < origW; ++x) {
            const int x0 = x0Lut[static_cast<size_t>(x)];
            const int x1 = x1Lut[static_cast<size_t>(x)];
            const float tx = txLut[static_cast<size_t>(x)];
            const float itx = 1.0f - tx;

            const float top = static_cast<float>(row0[x0]) * itx + static_cast<float>(row0[x1]) * tx;
            const float bot = static_cast<float>(row1[x0]) * itx + static_cast<float>(row1[x1]) * tx;
            const float val = top * ity + bot * ty;
            dstRow[x] = ClampByte(static_cast<int>(val + 0.5f));
        }
    }
}

void ApplyBoundaryJointBilateralRefine(
    const core::PixelBuffer& guideSrc,
    int origW,
    int origH,
    float featherRadius,
    std::vector<uint8_t>& alpha) {
    if (origW <= 0 || origH <= 0 || featherRadius <= 0.0f) {
        return;
    }

    const size_t total = static_cast<size_t>(origW) * static_cast<size_t>(origH);
    if (alpha.size() != total) {
        return;
    }

    // Identify boundary band pixels:
    // Any pixel with 0 < alpha < 255 or adjacent to an alpha>=128 transition,
    // dilated by 2 pixels so crisp 1:1 edges also receive edge-aware refinement.
    std::vector<uint8_t> bandMask(total, 0);
    auto markBandBox = [&](int cx, int cy) {
        const int yMin = (std::max)(0, cy - 2);
        const int yMax = (std::min)(origH - 1, cy + 2);
        const int xMin = (std::max)(0, cx - 2);
        const int xMax = (std::min)(origW - 1, cx + 2);
        for (int ny = yMin; ny <= yMax; ++ny) {
            uint8_t* bRow = bandMask.data() + static_cast<size_t>(ny) * static_cast<size_t>(origW);
            for (int nx = xMin; nx <= xMax; ++nx) {
                bRow[nx] = 1;
            }
        }
    };

    for (int y = 0; y < origH; ++y) {
        const uint8_t* aRow = alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(origW);
        const uint8_t* aUp = (y > 0) ? (aRow - origW) : nullptr;
        const uint8_t* aDn = (y + 1 < origH) ? (aRow + origW) : nullptr;
        for (int x = 0; x < origW; ++x) {
            const uint8_t a = aRow[x];
            if (a > 0 && a < 255) {
                bandMask[static_cast<size_t>(y) * static_cast<size_t>(origW) + static_cast<size_t>(x)] = 1;
                continue;
            }
            const bool fg = (a >= 128);
            bool onBoundary = false;
            if (x > 0 && ((aRow[x - 1] >= 128) != fg)) onBoundary = true;
            else if (x + 1 < origW && ((aRow[x + 1] >= 128) != fg)) onBoundary = true;
            else if (aUp && ((aUp[x] >= 128) != fg)) onBoundary = true;
            else if (aDn && ((aDn[x] >= 128) != fg)) onBoundary = true;

            if (onBoundary) {
                markBandBox(x, y);
            }
        }
    }

    const float sigmaS = (std::max)(1.0f, featherRadius);
    constexpr float kSigmaR = 25.0f;
    const int radius = (std::min)(4, (std::max)(1, static_cast<int>(std::ceil(sigmaS * 1.5f))));
    const int kSize = 2 * radius + 1;

    const float invTwoSigmaS2 = 1.0f / (2.0f * sigmaS * sigmaS);
    const float invTwoSigmaR2 = 1.0f / (2.0f * kSigmaR * kSigmaR);

    std::vector<float> spatialW(static_cast<size_t>(kSize) * static_cast<size_t>(kSize));
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            const float d2 = static_cast<float>(dx * dx + dy * dy);
            spatialW[static_cast<size_t>(dy + radius) * static_cast<size_t>(kSize) + static_cast<size_t>(dx + radius)] =
                std::exp(-d2 * invTwoSigmaS2);
        }
    }

    // Range weight LUT for squared RGB difference up to cutoff (exp(-12) < 6.2e-6)
    constexpr int kMaxLutDist2 = 15000;
    std::vector<float> rangeLut(static_cast<size_t>(kMaxLutDist2) + 1ULL);
    for (int d2 = 0; d2 <= kMaxLutDist2; ++d2) {
        rangeLut[static_cast<size_t>(d2)] = std::exp(-static_cast<float>(d2) * invTwoSigmaR2);
    }

    std::vector<uint8_t> refined = alpha;

    for (int y = 0; y < origH; ++y) {
        const uint8_t* bRow = bandMask.data() + static_cast<size_t>(y) * static_cast<size_t>(origW);
        const uint8_t* gCenterRow = guideSrc.RowPtr(y);
        uint8_t* dstRow = refined.data() + static_cast<size_t>(y) * static_cast<size_t>(origW);

        for (int x = 0; x < origW; ++x) {
            if (bRow[x] == 0) {
                continue;
            }

            const uint8_t* cp = gCenterRow + static_cast<size_t>(x) * 4ULL;
            const int cb = static_cast<int>(cp[0]);
            const int cg = static_cast<int>(cp[1]);
            const int cr = static_cast<int>(cp[2]);

            float sumW = 0.0f;
            float sumA = 0.0f;

            const int yMin = (std::max)(0, y - radius);
            const int yMax = (std::min)(origH - 1, y + radius);
            const int xMin = (std::max)(0, x - radius);
            const int xMax = (std::min)(origW - 1, x + radius);

            for (int ny = yMin; ny <= yMax; ++ny) {
                const float* sWRow = spatialW.data() + static_cast<size_t>(ny - y + radius) * static_cast<size_t>(kSize);
                const uint8_t* gRow = guideSrc.RowPtr(ny);
                const uint8_t* aRow = alpha.data() + static_cast<size_t>(ny) * static_cast<size_t>(origW);

                for (int nx = xMin; nx <= xMax; ++nx) {
                    const uint8_t* np = gRow + static_cast<size_t>(nx) * 4ULL;
                    const int db = static_cast<int>(np[0]) - cb;
                    const int dg = static_cast<int>(np[1]) - cg;
                    const int dr = static_cast<int>(np[2]) - cr;
                    const int dist2 = db * db + dg * dg + dr * dr;
                    if (dist2 > kMaxLutDist2) {
                        continue;
                    }
                    const float w = sWRow[nx - x + radius] * rangeLut[static_cast<size_t>(dist2)];
                    sumW += w;
                    sumA += w * static_cast<float>(aRow[nx]);
                }
            }

            if (sumW > 1e-6f) {
                dstRow[x] = ClampByte(static_cast<int>(sumA / sumW + 0.5f));
            }
        }
    }

    alpha = std::move(refined);
}

} // namespace

GrabCutResult GrabCutEngine::Run(
    const core::PixelBuffer& src,
    const GrabCutParams& params,
    GrabCutSessionState& state,
    const std::vector<TrimapLabel>* fullResUserBrushTrimap,
    const std::atomic<bool>* cancelFlag,
    std::function<void(float progress)> onProgress) {
    GrabCutResult result{};

    auto isCancelled = [&]() noexcept -> bool {
        return cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed);
    };

    auto reportProgress = [&](float p) {
        if (onProgress) {
            onProgress((std::max)(0.0f, (std::min)(1.0f, p)));
        }
    };

    if (!src.IsValid() || params.maxWorkingSide <= 0) {
        return result;
    }
    if (isCancelled()) {
        result.cancelled = true;
        return result;
    }

    const int origW = src.Width();
    const int origH = src.Height();
    reportProgress(0.02f);

    if (params.mode == GrabCutInitMode::MaskRefinement) {
        if (!state.initialized ||
            state.origW != origW ||
            state.origH != origH ||
            state.workW <= 0 ||
            state.workH <= 0) {
            return result;
        }
        const size_t workPixels = static_cast<size_t>(state.workW) * static_cast<size_t>(state.workH);
        if (state.workMask.size() != workPixels ||
            state.workRgb.size() != workPixels * 3ULL ||
            state.nLeft.size() != workPixels) {
            return result;
        }

        // Box-project full-res user brush strokes onto working trimap
        if (fullResUserBrushTrimap != nullptr &&
            fullResUserBrushTrimap->size() == static_cast<size_t>(origW) * static_cast<size_t>(origH)) {
            for (int wy = 0; wy < state.workH; ++wy) {
                const int y0 = static_cast<int>(static_cast<int64_t>(wy) * origH / state.workH);
                const int y1 = (std::min)(origH, (std::max)(y0 + 1, static_cast<int>(static_cast<int64_t>(wy + 1) * origH / state.workH)));
                for (int wx = 0; wx < state.workW; ++wx) {
                    const int x0 = static_cast<int>(static_cast<int64_t>(wx) * origW / state.workW);
                    const int x1 = (std::min)(origW, (std::max)(x0 + 1, static_cast<int>(static_cast<int64_t>(wx + 1) * origW / state.workW)));

                    int fgCount = 0;
                    int bgCount = 0;
                    for (int fy = y0; fy < y1; ++fy) {
                        const TrimapLabel* row = fullResUserBrushTrimap->data() +
                            static_cast<size_t>(fy) * static_cast<size_t>(origW);
                        for (int fx = x0; fx < x1; ++fx) {
                            if (row[fx] == TrimapLabel::GC_FGD) {
                                ++fgCount;
                            } else if (row[fx] == TrimapLabel::GC_BGD) {
                                ++bgCount;
                            }
                        }
                    }

                    if (fgCount > 0 || bgCount > 0) {
                        const size_t wIdx = static_cast<size_t>(wy) * static_cast<size_t>(state.workW) + static_cast<size_t>(wx);
                        state.workMask[wIdx] = (fgCount >= bgCount) ? TrimapLabel::GC_FGD : TrimapLabel::GC_BGD;
                    }
                }
            }
        }
    } else {
        // Fresh initialization: compute working resolution & downsample
        int workW = origW;
        int workH = origH;
        const int maxSide = params.maxWorkingSide;
        if ((std::max)(origW, origH) > maxSide) {
            if (origW >= origH) {
                workW = maxSide;
                workH = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(origH) * maxSide / origW)));
            } else {
                workH = maxSide;
                workW = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(origW) * maxSide / origH)));
            }
        }

        state.origW = origW;
        state.origH = origH;
        state.workW = workW;
        state.workH = workH;
        state.initialized = false;

        DownsampleBoxAverageRgb(src, origW, origH, workW, workH, state.workRgb);
        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }
        reportProgress(0.08f);

        const size_t workPixels = static_cast<size_t>(workW) * static_cast<size_t>(workH);
        state.workMask.assign(workPixels, TrimapLabel::GC_BGD);

        if (params.mode == GrabCutInitMode::AutoMarginRect) {
            const float ratio = (std::max)(0.0f, (std::min)(0.45f, params.autoMarginRatio));
            int mx = (workW >= 3) ? (std::max)(1, static_cast<int>(std::lround(static_cast<double>(workW) * ratio))) : 0;
            if (workW >= 3 && 2 * mx >= workW) {
                mx = (workW - 1) / 2;
            }
            int my = (workH >= 3) ? (std::max)(1, static_cast<int>(std::lround(static_cast<double>(workH) * ratio))) : 0;
            if (workH >= 3 && 2 * my >= workH) {
                my = (workH - 1) / 2;
            }

            if (workW < 3 || workH < 3) {
                for (size_t i = 0; i < workPixels; ++i) {
                    state.workMask[i] = (i == 0 && workPixels > 1) ? TrimapLabel::GC_BGD : TrimapLabel::GC_PR_FGD;
                }
            } else {
                for (int wy = 0; wy < workH; ++wy) {
                    const bool inY = (wy >= my && wy < workH - my);
                    TrimapLabel* mRow = state.workMask.data() + static_cast<size_t>(wy) * static_cast<size_t>(workW);
                    for (int wx = 0; wx < workW; ++wx) {
                        const bool inX = (wx >= mx && wx < workW - mx);
                        mRow[wx] = (inX && inY) ? TrimapLabel::GC_PR_FGD : TrimapLabel::GC_BGD;
                    }
                }
            }
        } else { // UserRect
            const core::RectI clippedRoi = params.roi.Intersect(core::RectI{0, 0, origW, origH});
            if (!clippedRoi.IsEmpty()) {
                const int rx0 = (std::max)(0, (std::min)(workW, static_cast<int>(std::floor(static_cast<double>(clippedRoi.x) * workW / origW))));
                const int ry0 = (std::max)(0, (std::min)(workH, static_cast<int>(std::floor(static_cast<double>(clippedRoi.y) * workH / origH))));
                const int rx1 = (std::max)(rx0, (std::min)(workW, static_cast<int>(std::ceil(static_cast<double>(clippedRoi.Right()) * workW / origW))));
                const int ry1 = (std::max)(ry0, (std::min)(workH, static_cast<int>(std::ceil(static_cast<double>(clippedRoi.Bottom()) * workH / origH))));

                for (int wy = ry0; wy < ry1; ++wy) {
                    TrimapLabel* mRow = state.workMask.data() + static_cast<size_t>(wy) * static_cast<size_t>(workW);
                    for (int wx = rx0; wx < rx1; ++wx) {
                        mRow[wx] = TrimapLabel::GC_PR_FGD;
                    }
                }
            }
        }

        // Optional initial user strokes if supplied on initial run as well
        if (fullResUserBrushTrimap != nullptr &&
            fullResUserBrushTrimap->size() == static_cast<size_t>(origW) * static_cast<size_t>(origH)) {
            for (int wy = 0; wy < workH; ++wy) {
                const int y0 = static_cast<int>(static_cast<int64_t>(wy) * origH / workH);
                const int y1 = (std::min)(origH, (std::max)(y0 + 1, static_cast<int>(static_cast<int64_t>(wy + 1) * origH / workH)));
                for (int wx = 0; wx < workW; ++wx) {
                    const int x0 = static_cast<int>(static_cast<int64_t>(wx) * origW / workW);
                    const int x1 = (std::min)(origW, (std::max)(x0 + 1, static_cast<int>(static_cast<int64_t>(wx + 1) * origW / workW)));
                    int fgCount = 0;
                    int bgCount = 0;
                    for (int fy = y0; fy < y1; ++fy) {
                        const TrimapLabel* row = fullResUserBrushTrimap->data() +
                            static_cast<size_t>(fy) * static_cast<size_t>(origW);
                        for (int fx = x0; fx < x1; ++fx) {
                            if (row[fx] == TrimapLabel::GC_FGD) ++fgCount;
                            else if (row[fx] == TrimapLabel::GC_BGD) ++bgCount;
                        }
                    }
                    if (fgCount > 0 || bgCount > 0) {
                        const size_t wIdx = static_cast<size_t>(wy) * static_cast<size_t>(workW) + static_cast<size_t>(wx);
                        state.workMask[wIdx] = (fgCount >= bgCount) ? TrimapLabel::GC_FGD : TrimapLabel::GC_BGD;
                    }
                }
            }
        }

        ComputeBetaAndNLinks(
            state.workRgb,
            workW,
            workH,
            static_cast<double>(params.gamma),
            state.beta,
            state.nLeft,
            state.nUpLeft,
            state.nUp,
            state.nUpRight);

        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }
        reportProgress(0.14f);

        std::vector<std::array<double, 3>> fgSamples;
        std::vector<std::array<double, 3>> bgSamples;
        fgSamples.reserve(workPixels / 2ULL);
        bgSamples.reserve(workPixels / 2ULL);

        for (size_t i = 0; i < workPixels; ++i) {
            const uint8_t* p = state.workRgb.data() + i * 3ULL;
            const std::array<double, 3> sample{
                static_cast<double>(p[0]),
                static_cast<double>(p[1]),
                static_cast<double>(p[2])
            };
            const TrimapLabel lbl = state.workMask[i];
            if (lbl == TrimapLabel::GC_FGD || lbl == TrimapLabel::GC_PR_FGD) {
                fgSamples.push_back(sample);
            } else {
                bgSamples.push_back(sample);
            }
        }

        state.fgGmm.InitWithKMeansPP(fgSamples, 42);
        state.bgGmm.InitWithKMeansPP(bgSamples, 42);
        state.initialized = true;
    }

    if (isCancelled()) {
        result.cancelled = true;
        return result;
    }
    reportProgress(0.18f);

    const int workW = state.workW;
    const int workH = state.workH;
    const size_t numPixels = static_cast<size_t>(workW) * static_cast<size_t>(workH);
    const int totalIters = (std::max)(1, params.iterations);
    const double safeGamma = (std::max)(0.0, static_cast<double>(params.gamma));
    const double lambda = (safeGamma > 0.0) ? (9.0 * safeGamma) : 100.0;

    std::vector<int> compAssign(numPixels, 0);

    for (int iter = 0; iter < totalIters; ++iter) {
        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }

        // 1. Assign GMM components
        for (size_t i = 0; i < numPixels; ++i) {
            const uint8_t* p = state.workRgb.data() + i * 3ULL;
            const double r = static_cast<double>(p[0]);
            const double g = static_cast<double>(p[1]);
            const double b = static_cast<double>(p[2]);
            const TrimapLabel lbl = state.workMask[i];
            if (lbl == TrimapLabel::GC_FGD || lbl == TrimapLabel::GC_PR_FGD) {
                compAssign[i] = state.fgGmm.MostLikelyComponent(r, g, b);
            } else {
                compAssign[i] = state.bgGmm.MostLikelyComponent(r, g, b);
            }
        }

        // 2. Re-fit GMMs from assigned samples
        state.fgGmm.BeginLearning();
        state.bgGmm.BeginLearning();
        for (size_t i = 0; i < numPixels; ++i) {
            const uint8_t* p = state.workRgb.data() + i * 3ULL;
            const double r = static_cast<double>(p[0]);
            const double g = static_cast<double>(p[1]);
            const double b = static_cast<double>(p[2]);
            const TrimapLabel lbl = state.workMask[i];
            if (lbl == TrimapLabel::GC_FGD || lbl == TrimapLabel::GC_PR_FGD) {
                state.fgGmm.AddSample(compAssign[i], r, g, b);
            } else {
                state.bgGmm.AddSample(compAssign[i], r, g, b);
            }
        }
        state.fgGmm.EndLearning();
        state.bgGmm.EndLearning();

        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }

        // 3. Build Boykov-Kolmogorov s-t Graph
        // Polarity: Source (S) = Foreground, Sink (T) = Background.
        // Cutting (S -> u) assigns u to Background => sourceCap = cost of Background (bgNll).
        // Cutting (u -> T) assigns u to Foreground => sinkCap = cost of Foreground (fgNll).
        GCGraph graph;
        graph.Reserve(numPixels, numPixels * 4ULL);
        for (size_t i = 0; i < numPixels; ++i) {
            graph.AddNode();
        }

        for (size_t i = 0; i < numPixels; ++i) {
            const int node = static_cast<int>(i);
            const TrimapLabel lbl = state.workMask[i];
            if (lbl == TrimapLabel::GC_BGD) {
                graph.AddTerminalWeights(node, 0.0, lambda);
            } else if (lbl == TrimapLabel::GC_FGD) {
                graph.AddTerminalWeights(node, lambda, 0.0);
            } else {
                const uint8_t* p = state.workRgb.data() + i * 3ULL;
                const double r = static_cast<double>(p[0]);
                const double g = static_cast<double>(p[1]);
                const double b = static_cast<double>(p[2]);
                const double fgNll = state.fgGmm.NegativeLogLikelihood(r, g, b);
                const double bgNll = state.bgGmm.NegativeLogLikelihood(r, g, b);
                graph.AddTerminalWeights(node, bgNll, fgNll);
            }
        }

        for (int y = 0; y < workH; ++y) {
            for (int x = 0; x < workW; ++x) {
                const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(workW) + static_cast<size_t>(x);
                const int u = static_cast<int>(idx);
                if (x > 0) {
                    const double w = state.nLeft[idx];
                    if (w > 0.0) graph.AddEdge(u, u - 1, w, w);
                }
                if (x > 0 && y > 0) {
                    const double w = state.nUpLeft[idx];
                    if (w > 0.0) graph.AddEdge(u, u - workW - 1, w, w);
                }
                if (y > 0) {
                    const double w = state.nUp[idx];
                    if (w > 0.0) graph.AddEdge(u, u - workW, w, w);
                }
                if (x + 1 < workW && y > 0) {
                    const double w = state.nUpRight[idx];
                    if (w > 0.0) graph.AddEdge(u, u - workW + 1, w, w);
                }
            }
        }

        // 4. Solve Min-Cut / Max-Flow
        graph.MaxFlow();

        if (isCancelled()) {
            result.cancelled = true;
            return result;
        }

        // 5. Update probable FG/BG labels
        for (size_t i = 0; i < numPixels; ++i) {
            if (state.workMask[i] == TrimapLabel::GC_PR_FGD ||
                state.workMask[i] == TrimapLabel::GC_PR_BGD) {
                state.workMask[i] = graph.InSourceSegment(static_cast<int>(i))
                    ? TrimapLabel::GC_PR_FGD
                    : TrimapLabel::GC_PR_BGD;
            }
        }

        const float iterProgress = 0.18f + 0.70f * (static_cast<float>(iter + 1) / static_cast<float>(totalIters));
        reportProgress(iterProgress);
    }

    if (isCancelled()) {
        result.cancelled = true;
        return result;
    }

    // 6. Bilinear upsample + optional Joint Bilateral edge refinement
    BilinearUpsampleAlpha(state.workMask, workW, workH, origW, origH, result.alphaMask);
    reportProgress(0.92f);

    if (isCancelled()) {
        result.alphaMask.clear();
        result.cancelled = true;
        return result;
    }

    if (params.useJointBilateralRefine && params.featherRadius > 0.0f) {
        ApplyBoundaryJointBilateralRefine(src, origW, origH, params.featherRadius, result.alphaMask);
    }

    if (fullResUserBrushTrimap != nullptr &&
        fullResUserBrushTrimap->size() == static_cast<size_t>(origW) * static_cast<size_t>(origH)) {
        const size_t totalPixels = result.alphaMask.size();
        for (size_t i = 0; i < totalPixels; ++i) {
            const TrimapLabel lbl = (*fullResUserBrushTrimap)[i];
            if (lbl == TrimapLabel::GC_FGD) {
                result.alphaMask[i] = 255;
            } else if (lbl == TrimapLabel::GC_BGD) {
                result.alphaMask[i] = 0;
            }
        }
    }

    if (isCancelled()) {
        result.alphaMask.clear();
        result.cancelled = true;
        return result;
    }

    result.success = true;
    result.cancelled = false;
    reportProgress(1.0f);
    return result;
}

} // namespace mypaint::vision
