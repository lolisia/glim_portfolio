#include "FillTool.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

namespace mypaint::tools {

namespace {

struct Span {
    int32_t x1 = 0;
    int32_t x2 = 0;
    int32_t y = 0;
};

inline bool ColorMatches(core::ColorBGRA p, core::ColorBGRA seed, int32_t tolerance) noexcept {
    if (tolerance <= 0) {
        return p == seed;
    }
    if (seed.a == 0) {
        return static_cast<int32_t>(p.a) <= tolerance;
    }
    if (std::abs(static_cast<int32_t>(p.a) - static_cast<int32_t>(seed.a)) > tolerance) {
        return false;
    }
    const float dr = static_cast<float>(static_cast<int32_t>(p.r) - static_cast<int32_t>(seed.r));
    const float dg = static_cast<float>(static_cast<int32_t>(p.g) - static_cast<int32_t>(seed.g));
    const float db = static_cast<float>(static_cast<int32_t>(p.b) - static_cast<int32_t>(seed.b));
    const float dist = std::sqrt((dr * dr + dg * dg + db * db) / 3.0f);
    return dist <= static_cast<float>(tolerance) + 1e-4f;
}

inline uint8_t ClampByte(float v) noexcept {
    if (v <= 0.0f) {
        return 0;
    }
    if (v >= 255.0f) {
        return 255;
    }
    return static_cast<uint8_t>(v + 0.5f);
}

inline core::ColorBGRA LerpPixel(core::ColorBGRA dst, core::ColorBGRA src, float t) noexcept {
    const float invT = 1.0f - t;
    return core::ColorBGRA{
        ClampByte(static_cast<float>(dst.b) * invT + static_cast<float>(src.b) * t),
        ClampByte(static_cast<float>(dst.g) * invT + static_cast<float>(src.g) * t),
        ClampByte(static_cast<float>(dst.r) * invT + static_cast<float>(src.r) * t),
        ClampByte(static_cast<float>(dst.a) * invT + static_cast<float>(src.a) * t)
    };
}

} // namespace

void FillTool::SetTolerance(int32_t tolerance) noexcept {
    m_tolerance = (std::max)(0, (std::min)(255, tolerance));
}

void FillTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    if (!ctx.doc) {
        return;
    }
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        return;
    }

    core::PixelBuffer& buf = layer->buffer;
    const int32_t w = buf.Width();
    const int32_t h = buf.Height();
    const int32_t sx = static_cast<int32_t>(std::floor(ev.docPos.x));
    const int32_t sy = static_cast<int32_t>(std::floor(ev.docPos.y));
    if (!buf.InBounds(sx, sy)) {
        return;
    }

    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();
    if (hasSel && sel.GetAlpha(sx, sy) == 0) {
        return;
    }

    const core::ColorBGRA seedColor = buf.GetPixel(sx, sy);
    const core::ColorBGRA fillColor = (ev.button == 1) ? ctx.secondaryColor : ctx.primaryColor;
    if (m_tolerance == 0 && seedColor == fillColor) {
        return;
    }

    std::vector<uint8_t> visited(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    auto canFill = [&](int32_t x, int32_t y) noexcept -> bool {
        if (x < 0 || x >= w || y < 0 || y >= h) {
            return false;
        }
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
        if (visited[idx] != 0) {
            return false;
        }
        if (hasSel && sel.GetAlpha(x, y) == 0) {
            return false;
        }
        return ColorMatches(buf.GetPixel(x, y), seedColor, m_tolerance);
    };

    std::vector<Span> stack;
    std::vector<Span> filledSpans;
    stack.reserve(256);
    filledSpans.reserve(256);

    stack.push_back(Span{sx, sx, sy});

    int32_t minX = w;
    int32_t minY = h;
    int32_t maxX = -1;
    int32_t maxY = -1;

    while (!stack.empty()) {
        const Span s = stack.back();
        stack.pop_back();

        if (s.y < 0 || s.y >= h) {
            continue;
        }

        int32_t x = (std::max)(0, s.x1);
        const int32_t xLimit = (std::min)(w - 1, s.x2);

        while (x <= xLimit) {
            if (!canFill(x, s.y)) {
                ++x;
                continue;
            }

            int32_t lx = x;
            while (canFill(lx - 1, s.y)) {
                --lx;
            }
            int32_t rx = x;
            while (canFill(rx + 1, s.y)) {
                ++rx;
            }

            uint8_t* vRow = visited.data() + static_cast<size_t>(s.y) * static_cast<size_t>(w);
            std::fill(vRow + lx, vRow + rx + 1, uint8_t{1});

            filledSpans.push_back(Span{lx, rx, s.y});
            minX = (std::min)(minX, lx);
            maxX = (std::max)(maxX, rx);
            minY = (std::min)(minY, s.y);
            maxY = (std::max)(maxY, s.y);

            if (s.y > 0) {
                stack.push_back(Span{lx, rx, s.y - 1});
            }
            if (s.y + 1 < h) {
                stack.push_back(Span{lx, rx, s.y + 1});
            }

            x = rx + 1;
        }
    }

    if (filledSpans.empty() || maxX < minX || maxY < minY) {
        return;
    }

    const core::RectI dirty{minX, minY, maxX - minX + 1, maxY - minY + 1};
    core::PixelBuffer beforeSlice = buf.CopyRegion(dirty);

    bool anyChanged = false;
    for (const Span& sp : filledSpans) {
        for (int32_t x = sp.x1; x <= sp.x2; ++x) {
            const core::ColorBGRA orig = buf.GetPixel(x, sp.y);
            core::ColorBGRA next = fillColor;
            if (hasSel) {
                const uint8_t selA = sel.GetAlpha(x, sp.y);
                if (selA < 255) {
                    next = LerpPixel(orig, fillColor, static_cast<float>(selA) / 255.0f);
                }
            }
            if (next != orig) {
                buf.SetPixel(x, sp.y, next);
                anyChanged = true;
            }
        }
    }

    if (!anyChanged) {
        buf.ClearDirty();
        return;
    }

    core::PixelBuffer afterSlice = buf.CopyRegion(dirty);
    buf.ClearDirty();

    if (ctx.history) {
        ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
            layer->id,
            dirty,
            std::move(beforeSlice),
            std::move(afterSlice),
            L"Fill"));
    }

    ctx.doc->Composite(dirty);
    ctx.doc->SetModified(true);
    if (ctx.onDocumentModified) {
        ctx.onDocumentModified(dirty);
    }
}

void FillTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    (void)ev;
}

void FillTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    (void)ev;
}

void FillTool::BuildOverlay(OverlayDrawList& out) const {
    (void)out;
}

} // namespace mypaint::tools
