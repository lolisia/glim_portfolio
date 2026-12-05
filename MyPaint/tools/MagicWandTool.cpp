#include "MagicWandTool.h"

#include "../vision/ColorSpace.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <utility>

namespace mypaint::tools {

namespace {

constexpr uint32_t kVkKeyI = 0x49;

inline int ClampTolerance(int tolerance) noexcept {
    return (std::max)(0, (std::min)(255, tolerance));
}

inline float ClampFeather(float featherPx) noexcept {
    if (!std::isfinite(featherPx)) {
        return 0.0f;
    }
    return (std::max)(0.0f, (std::min)(10.0f, featherPx));
}

} // namespace

bool ComputeMagicWandMask(
    const core::PixelBuffer& source,
    int32_t seedX,
    int32_t seedY,
    const MagicWandOptions& opts,
    std::vector<uint8_t>& outAlphaMask) {
    if (!source.IsValid() || !source.InBounds(seedX, seedY)) {
        outAlphaMask.clear();
        return false;
    }

    const int32_t w = source.Width();
    const int32_t h = source.Height();
    const uint64_t total64 = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
    if (total64 == 0 ||
        total64 > static_cast<uint64_t>((std::numeric_limits<size_t>::max)()) ||
        total64 > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)())) {
        outAlphaMask.clear();
        return false;
    }

    const int tolerance = ClampTolerance(opts.tolerance);
    const float featherPx = ClampFeather(opts.featherPx);
    const core::ColorBGRA seed = source.GetPixel(seedX, seedY);
    const bool seedTransparent = (seed.a == 0);
    const bool useLab = (!seedTransparent && tolerance > 0 && opts.metric == ColorDistanceMetric::CieLabDeltaE76);
    const vision::ColorLab seedLab = useLab ? vision::RgbToLab(seed) : vision::ColorLab{};
    const float maxDeltaE = static_cast<float>(tolerance) * (100.0f / 255.0f);
    const float tolF = static_cast<float>(tolerance);
    const int maxAlphaDiff = (std::max)(tolerance, 128);

    auto matches = [seed, seedTransparent, tolerance, useLab, seedLab, maxDeltaE, tolF, maxAlphaDiff](
                       core::ColorBGRA p) noexcept -> bool {
        if (seedTransparent) {
            return static_cast<int>(p.a) <= tolerance;
        }
        if (tolerance == 0) {
            return p == seed;
        }
        if (useLab) {
            if (p.a == 0) {
                return false;
            }
            const float deltaE = vision::DeltaE76(seedLab, vision::RgbToLab(p));
            return deltaE <= maxDeltaE;
        }
        if (std::abs(static_cast<int>(p.a) - static_cast<int>(seed.a)) > maxAlphaDiff) {
            return false;
        }
        const float dr = static_cast<float>(static_cast<int>(p.r) - static_cast<int>(seed.r));
        const float dg = static_cast<float>(static_cast<int>(p.g) - static_cast<int>(seed.g));
        const float db = static_cast<float>(static_cast<int>(p.b) - static_cast<int>(seed.b));
        const float dist = std::sqrt((dr * dr + dg * dg + db * db) / 3.0f);
        return dist <= tolF;
    };

    const uint8_t* const pixels = source.Data();
    auto readPixel = [pixels](size_t idx) noexcept -> core::ColorBGRA {
        const uint8_t* p = pixels + idx * 4ULL;
        return core::ColorBGRA{p[0], p[1], p[2], p[3]};
    };

    const size_t total = static_cast<size_t>(total64);
    outAlphaMask.assign(total, 0);

    if (opts.contiguous) {
        std::vector<uint8_t> visited(total, 0);
        std::vector<uint32_t> queue;
        queue.reserve((std::min)(total, static_cast<size_t>(4096)));

        const uint32_t uw = static_cast<uint32_t>(w);
        const uint32_t seedIdx = static_cast<uint32_t>(seedY) * uw + static_cast<uint32_t>(seedX);
        visited[seedIdx] = 1;
        outAlphaMask[seedIdx] = 255;
        queue.push_back(seedIdx);

        size_t head = 0;
        while (head < queue.size()) {
            const uint32_t cur = queue[head++];
            const int32_t cx = static_cast<int32_t>(cur % uw);
            const int32_t cy = static_cast<int32_t>(cur / uw);

            if (cx > 0) {
                const uint32_t nIdx = cur - 1;
                if (visited[nIdx] == 0) {
                    visited[nIdx] = 1;
                    if (matches(readPixel(nIdx))) {
                        outAlphaMask[nIdx] = 255;
                        queue.push_back(nIdx);
                    }
                }
            }
            if (cx + 1 < w) {
                const uint32_t nIdx = cur + 1;
                if (visited[nIdx] == 0) {
                    visited[nIdx] = 1;
                    if (matches(readPixel(nIdx))) {
                        outAlphaMask[nIdx] = 255;
                        queue.push_back(nIdx);
                    }
                }
            }
            if (cy > 0) {
                const uint32_t nIdx = cur - uw;
                if (visited[nIdx] == 0) {
                    visited[nIdx] = 1;
                    if (matches(readPixel(nIdx))) {
                        outAlphaMask[nIdx] = 255;
                        queue.push_back(nIdx);
                    }
                }
            }
            if (cy + 1 < h) {
                const uint32_t nIdx = cur + uw;
                if (visited[nIdx] == 0) {
                    visited[nIdx] = 1;
                    if (matches(readPixel(nIdx))) {
                        outAlphaMask[nIdx] = 255;
                        queue.push_back(nIdx);
                    }
                }
            }
        }
    } else {
        for (size_t idx = 0; idx < total; ++idx) {
            if (matches(readPixel(idx))) {
                outAlphaMask[idx] = 255;
            }
        }
    }

    if (featherPx > 0.0f) {
        core::SelectionMask feathered(w, h);
        feathered.ApplyBuffer(outAlphaMask, w, h, core::CombineMode::Replace);
        feathered.Feather(featherPx);
        outAlphaMask = feathered.Data();
    }

    return true;
}

void MagicWandTool::SetOptions(const MagicWandOptions& opts) noexcept {
    m_options = opts;
    m_options.tolerance = ClampTolerance(m_options.tolerance);
    m_options.featherPx = ClampFeather(m_options.featherPx);
}

void MagicWandTool::SetTolerance(int tolerance) noexcept {
    m_options.tolerance = ClampTolerance(tolerance);
}

void MagicWandTool::SetFeatherPx(float featherPx) noexcept {
    m_options.featherPx = ClampFeather(featherPx);
}

void MagicWandTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    if (!ctx.doc) {
        return;
    }

    const core::PixelBuffer* source = nullptr;
    if (m_options.sampleAllLayers) {
        if (!ctx.doc->CompositeBuffer().IsValid()) {
            ctx.doc->Composite();
        }
        source = &ctx.doc->CompositeBuffer();
    } else {
        const core::Layer* activeLayer = ctx.doc->ActiveLayer();
        if (!activeLayer) {
            return;
        }
        source = &activeLayer->buffer;
    }

    if (!source || !source->IsValid()) {
        return;
    }

    const int32_t seedX = static_cast<int32_t>(std::floor(ev.docPos.x));
    const int32_t seedY = static_cast<int32_t>(std::floor(ev.docPos.y));
    if (!source->InBounds(seedX, seedY)) {
        return;
    }

    std::vector<uint8_t> mask;
    if (!ComputeMagicWandMask(*source, seedX, seedY, m_options, mask)) {
        return;
    }

    core::CombineMode effectiveMode = m_options.combineMode;
    if (ev.shift) {
        effectiveMode = core::CombineMode::Add;
    } else if (ev.alt) {
        effectiveMode = core::CombineMode::Subtract;
    }

    core::SelectionMask& sel = ctx.doc->Selection();
    core::SelectionMask beforeSel = sel;

    sel.ApplyBuffer(mask, source->Width(), source->Height(), effectiveMode);

    core::SelectionMask afterSel = sel;
    const bool changed = (beforeSel.HasSelection() != afterSel.HasSelection()) ||
                         (beforeSel.Data() != afterSel.Data());
    if (changed) {
        if (ctx.history) {
            ctx.history->Push(std::make_unique<core::SelectionChangeCommand>(
                std::move(beforeSel),
                std::move(afterSel),
                Name()));
        }
        ctx.doc->SetModified(true);
        if (ctx.onSelectionChanged) {
            ctx.onSelectionChanged();
        }
    }
}

void MagicWandTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    (void)ev;
}

void MagicWandTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    (void)ev;
}

bool MagicWandTool::OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) {
    if (!ctx.doc) {
        return false;
    }
    if (vkCode == kVkKeyI && ctrl && shift && !alt) {
        core::SelectionMask& sel = ctx.doc->Selection();
        if (sel.Width() <= 0 || sel.Height() <= 0) {
            return false;
        }
        core::SelectionMask beforeSel = sel;
        sel.Invert();
        core::SelectionMask afterSel = sel;
        const bool changed = (beforeSel.HasSelection() != afterSel.HasSelection()) ||
                             (beforeSel.Data() != afterSel.Data());
        if (changed) {
            if (ctx.history) {
                ctx.history->Push(std::make_unique<core::SelectionChangeCommand>(
                    std::move(beforeSel),
                    std::move(afterSel),
                    L"Invert Selection"));
            }
            ctx.doc->SetModified(true);
            if (ctx.onSelectionChanged) {
                ctx.onSelectionChanged();
            }
        }
        return true;
    }
    return false;
}

void MagicWandTool::BuildOverlay(OverlayDrawList& out) const {
    (void)out;
}

} // namespace mypaint::tools
