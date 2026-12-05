#include "BrushTool.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace mypaint::tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline uint64_t MakeTileKey(int32_t tx, int32_t ty) noexcept {
    return (static_cast<uint64_t>(static_cast<uint32_t>(ty)) << 32) |
           static_cast<uint64_t>(static_cast<uint32_t>(tx));
}

inline int32_t FloorDiv(int32_t v, int32_t d) noexcept {
    return (v >= 0) ? (v / d) : ((v - d + 1) / d);
}

inline float Clamp01(float v) noexcept {
    if (v <= 0.0f) {
        return 0.0f;
    }
    if (v >= 1.0f) {
        return 1.0f;
    }
    return v;
}

inline float OilCrayonGrain(int32_t x, int32_t y) noexcept {
    auto hash2 = [](int32_t hx, int32_t hy) noexcept -> float {
        uint32_t h = static_cast<uint32_t>(hx) * 374761393U + static_cast<uint32_t>(hy) * 668265263U;
        h = (h ^ (h >> 13U)) * 1274126177U;
        h ^= (h >> 16U);
        return static_cast<float>(h & 0xFFFFU) / 65535.0f;
    };
    const float fine = hash2(x, y);
    const float coarse = hash2(FloorDiv(x, 2), FloorDiv(y, 2));
    return fine * 0.55f + coarse * 0.45f;
}

} // namespace

BrushTool::BrushTool(ToolId mode) {
    SetMode(mode);
}

const wchar_t* BrushTool::Name() const noexcept {
    switch (m_mode) {
    case ToolId::Pencil:
        return L"Pencil";
    case ToolId::Eraser:
        return L"Eraser";
    case ToolId::Brush:
    default:
        return L"Brush";
    }
}

void BrushTool::SetMode(ToolId mode) noexcept {
    if (mode != ToolId::Pencil && mode != ToolId::Brush && mode != ToolId::Eraser) {
        mode = ToolId::Brush;
    }
    m_mode = mode;
}

void BrushTool::SetSize(int32_t size) noexcept {
    switch (m_mode) {
    case ToolId::Pencil:
        m_pencilSize = (std::max)(1, (std::min)(8, size));
        break;
    case ToolId::Eraser:
        m_eraserSize = (std::max)(1, (std::min)(128, size));
        break;
    case ToolId::Brush:
    default:
        m_brushSize = (std::max)(1, (std::min)(128, size));
        break;
    }
}

int32_t BrushTool::Size() const noexcept {
    switch (m_mode) {
    case ToolId::Pencil:
        return m_pencilSize;
    case ToolId::Eraser:
        return m_eraserSize;
    case ToolId::Brush:
    default:
        return m_brushSize;
    }
}

void BrushTool::SetOpacity(float opacity) noexcept {
    m_opacity = Clamp01(opacity);
}

void BrushTool::SetAngleDeg(float angleDeg) noexcept {
    float a = std::fmod(angleDeg, 360.0f);
    if (a < 0.0f) {
        a += 360.0f;
    }
    m_angleDeg = a;
}

void BrushTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    m_lastPos = ev.docPos;
    m_hasHover = true;

    if (!ctx.doc) {
        return;
    }
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        return;
    }

    ResetStrokeState();
    m_active = true;
    m_activeLayerId = layer->id;
    m_strokeColor = (ev.button == 1) ? ctx.secondaryColor : ctx.primaryColor;

    const uint32_t sx = static_cast<uint32_t>(static_cast<int32_t>(std::lround(ev.docPos.x)));
    const uint32_t sy = static_cast<uint32_t>(static_cast<int32_t>(std::lround(ev.docPos.y)));
    m_rngState = 0x9E3779B97F4A7C15ULL ^ (static_cast<uint64_t>(sx) << 32) ^ static_cast<uint64_t>(sy);
    if (m_rngState == 0) {
        m_rngState = 0x123456789ABCDEFULL;
    }

    const core::RectI prevDirty = m_dirtyRect;
    StampSegment(ctx, ev.docPos, ev.docPos);
    if (!m_dirtyRect.IsEmpty() && m_dirtyRect != prevDirty) {
        if (!ctx.deferComposite) {
            ctx.doc->Composite(m_dirtyRect);
        }
        ctx.doc->SetModified(true);
        if (ctx.onDocumentModified) {
            ctx.onDocumentModified(m_dirtyRect);
        }
    }
}

void BrushTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    m_hasHover = true;
    if (!m_active || !ctx.doc) {
        m_lastPos = ev.docPos;
        return;
    }

    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || layer->id != m_activeLayerId || !layer->buffer.IsValid()) {
        m_lastPos = ev.docPos;
        return;
    }

    const core::PointF prevPos = m_lastPos;
    m_lastPos = ev.docPos;

    const core::RectI beforeDirty = m_dirtyRect;
    StampSegment(ctx, prevPos, ev.docPos);

    if (!m_dirtyRect.IsEmpty()) {
        // Compute segment bounding box for incremental composite/invalidation
        const int32_t pad = (std::max)(4, Size());
        const int32_t minX = static_cast<int32_t>(std::floor((std::min)(prevPos.x, ev.docPos.x))) - pad;
        const int32_t minY = static_cast<int32_t>(std::floor((std::min)(prevPos.y, ev.docPos.y))) - pad;
        const int32_t maxX = static_cast<int32_t>(std::ceil((std::max)(prevPos.x, ev.docPos.x))) + pad;
        const int32_t maxY = static_cast<int32_t>(std::ceil((std::max)(prevPos.y, ev.docPos.y))) + pad;
        const core::RectI segDirty = core::RectI{minX, minY, maxX - minX, maxY - minY}.Intersect(
            core::RectI{0, 0, layer->buffer.Width(), layer->buffer.Height()});
        const core::RectI notifyRect = segDirty.IsEmpty() ? m_dirtyRect : segDirty;

        if (m_dirtyRect != beforeDirty || !notifyRect.IsEmpty()) {
            if (!ctx.deferComposite) {
                ctx.doc->Composite(notifyRect);
            }
            ctx.doc->SetModified(true);
            if (ctx.onDocumentModified) {
                ctx.onDocumentModified(notifyRect);
            }
        }
    }
}

void BrushTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    if (!m_active) {
        m_lastPos = ev.docPos;
        m_hasHover = true;
        return;
    }
    OnPointerMove(ctx, ev);
    Commit(ctx);
}

void BrushTool::Commit(ToolContext& ctx) {
    if (!m_active) {
        return;
    }
    m_active = false;

    if (!ctx.doc || !ctx.history) {
        ResetStrokeState();
        return;
    }

    const int layerIdx = ctx.doc->FindLayerIndexById(m_activeLayerId);
    core::Layer* layer = (layerIdx >= 0) ? ctx.doc->GetLayer(static_cast<size_t>(layerIdx)) : nullptr;
    if (!layer || !layer->buffer.IsValid() || m_dirtyRect.IsEmpty()) {
        ResetStrokeState();
        return;
    }

    const core::RectI dirty = m_dirtyRect.Intersect(core::RectI{0, 0, layer->buffer.Width(), layer->buffer.Height()});
    if (!dirty.IsEmpty()) {
        core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(dirty);
        for (const auto& kv : m_beforeTiles) {
            const int32_t tx = static_cast<int32_t>(static_cast<uint32_t>(kv.first & 0xFFFFFFFFULL));
            const int32_t ty = static_cast<int32_t>(static_cast<uint32_t>(kv.first >> 32));
            const core::PixelBuffer& tileBuf = kv.second;
            const core::RectI tileRect{tx * kTileSize, ty * kTileSize, tileBuf.Width(), tileBuf.Height()};
            const core::RectI overlap = dirty.Intersect(tileRect);
            if (!overlap.IsEmpty()) {
                const core::PixelBuffer sub = tileBuf.CopyRegion(
                    core::RectI{overlap.x - tileRect.x, overlap.y - tileRect.y, overlap.w, overlap.h});
                beforeSlice.PasteRegion(sub, overlap.x - dirty.x, overlap.y - dirty.y);
            }
        }
        beforeSlice.ClearDirty();

        core::PixelBuffer afterSlice = layer->buffer.CopyRegion(dirty);
        layer->buffer.ClearDirty();

        ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
            layer->id,
            dirty,
            std::move(beforeSlice),
            std::move(afterSlice),
            Name()));

        ctx.doc->Composite(dirty);
        ctx.doc->SetModified(true);
        if (ctx.onDocumentModified) {
            ctx.onDocumentModified(dirty);
        }
    }

    ResetStrokeState();
}

void BrushTool::Cancel(ToolContext& ctx) {
    if (!m_active) {
        return;
    }
    m_active = false;

    if (ctx.doc) {
        const int layerIdx = ctx.doc->FindLayerIndexById(m_activeLayerId);
        core::Layer* layer = (layerIdx >= 0) ? ctx.doc->GetLayer(static_cast<size_t>(layerIdx)) : nullptr;
        if (layer && layer->buffer.IsValid()) {
            for (const auto& kv : m_beforeTiles) {
                const int32_t tx = static_cast<int32_t>(static_cast<uint32_t>(kv.first & 0xFFFFFFFFULL));
                const int32_t ty = static_cast<int32_t>(static_cast<uint32_t>(kv.first >> 32));
                layer->buffer.PasteRegion(kv.second, tx * kTileSize, ty * kTileSize);
            }
            layer->buffer.ClearDirty();
            if (!m_dirtyRect.IsEmpty()) {
                ctx.doc->Composite(m_dirtyRect);
                if (ctx.onDocumentModified) {
                    ctx.onDocumentModified(m_dirtyRect);
                }
            }
        }
    }

    ResetStrokeState();
}

void BrushTool::BuildOverlay(OverlayDrawList& out) const {
    if (m_hasHover || m_active) {
        out.cursor.visible = true;
        out.cursor.center = m_lastPos;
        out.cursor.radius = (std::max)(0.5f, static_cast<float>(Size()) * 0.5f);
        out.cursor.color = core::ColorBGRA{0, 0, 0, 200};
    }
}

void BrushTool::StampSegment(ToolContext& ctx, core::PointF p0, core::PointF p1) {
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || !layer->buffer.IsValid()) {
        return;
    }

    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();
    const int32_t activeSize = Size();

    if (m_mode == ToolId::Pencil && activeSize == 1 && !m_antiAlias) {
        int32_t x0 = static_cast<int32_t>(std::floor(p0.x));
        int32_t y0 = static_cast<int32_t>(std::floor(p0.y));
        const int32_t x1 = static_cast<int32_t>(std::floor(p1.x));
        const int32_t y1 = static_cast<int32_t>(std::floor(p1.y));

        const int32_t dx = std::abs(x1 - x0);
        const int32_t dy = -std::abs(y1 - y0);
        const int32_t sx = (x0 < x1) ? 1 : -1;
        const int32_t sy = (y0 < y1) ? 1 : -1;
        int32_t err = dx + dy;

        for (;;) {
            StampPixel(layer->buffer, sel, hasSel, x0, y0, 1.0f);
            if (x0 == x1 && y0 == y1) {
                break;
            }
            const int32_t e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
        return;
    }

    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float dist = std::sqrt(dx * dx + dy * dy);

    float step = 0.5f;
    if (m_mode == ToolId::Brush && m_style == BrushStyle::Airbrush) {
        step = (std::max)(1.0f, static_cast<float>(activeSize) * 0.25f);
    } else if (m_mode == ToolId::Brush && m_style == BrushStyle::Calligraphy) {
        const float calligRy = (std::max)(0.5f, static_cast<float>(activeSize) * 0.18f);
        step = (std::max)(0.5f, (std::min)(1.5f, calligRy * 0.15f));
    } else if (activeSize > 2) {
        step = (std::max)(0.5f, static_cast<float>(activeSize) * 0.15f);
    }

    const int32_t steps = (dist <= 1e-4f) ? 1 : (std::max)(1, static_cast<int32_t>(std::ceil(dist / step)));
    for (int32_t i = 0; i <= steps; ++i) {
        if (i > 0 && dist <= 1e-4f) {
            break;
        }
        const float t = (steps == 0) ? 1.0f : (static_cast<float>(i) / static_cast<float>(steps));
        const float cx = p0.x + dx * t;
        const float cy = p0.y + dy * t;
        if (m_mode == ToolId::Brush && m_style == BrushStyle::Airbrush) {
            StampAirbrushDab(ctx, cx, cy);
        } else {
            StampDab(ctx, cx, cy);
        }
    }
}

void BrushTool::StampDab(ToolContext& ctx, float cx, float cy) {
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || !layer->buffer.IsValid()) {
        return;
    }

    core::PixelBuffer& buf = layer->buffer;
    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();
    const int32_t activeSize = Size();

    if (activeSize == 1 && (m_mode == ToolId::Pencil || m_mode == ToolId::Eraser)) {
        const int32_t px = static_cast<int32_t>(std::floor(cx));
        const int32_t py = static_cast<int32_t>(std::floor(cy));
        StampPixel(buf, sel, hasSel, px, py, 1.0f);
        return;
    }

    const float radius = static_cast<float>(activeSize) * 0.5f;
    const int32_t pad = static_cast<int32_t>(std::ceil(radius + 1.5f));
    const int32_t minX = (std::max)(0, static_cast<int32_t>(std::floor(cx)) - pad);
    const int32_t minY = (std::max)(0, static_cast<int32_t>(std::floor(cy)) - pad);
    const int32_t maxX = (std::min)(buf.Width() - 1, static_cast<int32_t>(std::ceil(cx)) + pad);
    const int32_t maxY = (std::min)(buf.Height() - 1, static_cast<int32_t>(std::ceil(cy)) + pad);

    if (minX > maxX || minY > maxY) {
        return;
    }

    const float angleRad = m_angleDeg * (kPi / 180.0f);
    const float cosA = std::cos(angleRad);
    const float sinA = std::sin(angleRad);
    const float calligRx = (std::max)(0.5f, radius);
    const float calligRy = (std::max)(0.5f, static_cast<float>(activeSize) * 0.18f);
    const float calligMinR = (std::min)(calligRx, calligRy);
    const float rLimit = (m_mode == ToolId::Pencil && !m_antiAlias) ? radius : (radius + 0.5f);
    const float rLimitSq = rLimit * rLimit;
    const float calligLimit = (std::max)(calligRx, calligRy) * (1.0f + 0.5f / calligMinR);
    const float calligLimitSq = calligLimit * calligLimit;

    for (int32_t py = minY; py <= maxY; ++py) {
        const float dy = (static_cast<float>(py) + 0.5f) - cy;
        const float dySq = dy * dy;
        for (int32_t px = minX; px <= maxX; ++px) {
            const float dx = (static_cast<float>(px) + 0.5f) - cx;
            const float distSq = dx * dx + dySq;
            float cov = 0.0f;

            if (m_mode == ToolId::Pencil) {
                if (distSq > rLimitSq) {
                    continue;
                }
                const float d = std::sqrt(distSq);
                if (m_antiAlias) {
                    cov = Clamp01(radius + 0.5f - d);
                } else {
                    cov = (d <= radius) ? 1.0f : 0.0f;
                }
            } else if (m_mode == ToolId::Eraser) {
                if (distSq > rLimitSq) {
                    continue;
                }
                const float d = std::sqrt(distSq);
                cov = Clamp01(radius + 0.5f - d);
            } else {
                // ToolId::Brush styles
                switch (m_style) {
                case BrushStyle::Round:
                case BrushStyle::Marker:
                case BrushStyle::Airbrush:
                default: {
                    if (distSq > rLimitSq) {
                        continue;
                    }
                    const float d = std::sqrt(distSq);
                    cov = Clamp01(radius + 0.5f - d);
                    break;
                }
                case BrushStyle::Calligraphy: {
                    if (distSq > calligLimitSq) {
                        continue;
                    }
                    const float u = dx * cosA + dy * sinA;
                    const float v = -dx * sinA + dy * cosA;
                    const float nd = std::sqrt((u / calligRx) * (u / calligRx) + (v / calligRy) * (v / calligRy));
                    cov = Clamp01((1.0f - nd) * calligMinR + 0.5f);
                    break;
                }
                case BrushStyle::OilCrayon: {
                    if (distSq > rLimitSq) {
                        continue;
                    }
                    const float d = std::sqrt(distSq);
                    if (d <= radius + 0.5f) {
                        const float edge = Clamp01((radius + 0.5f - d) / (std::max)(1.0f, radius * 0.45f));
                        const float grain = OilCrayonGrain(px, py);
                        cov = Clamp01((edge * 1.15f - grain * 0.55f) * 1.5f);
                    }
                    break;
                }
                }
            }

            if (cov > 0.0f) {
                StampPixel(buf, sel, hasSel, px, py, cov);
            }
        }
    }
}

void BrushTool::StampAirbrushDab(ToolContext& ctx, float cx, float cy) {
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || !layer->buffer.IsValid()) {
        return;
    }

    core::PixelBuffer& buf = layer->buffer;
    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();
    const int32_t activeSize = Size();

    const float radius = (std::max)(1.0f, static_cast<float>(activeSize) * 0.5f);
    const int32_t count = (std::max)(8, (std::min)(96, activeSize * 2));

    for (int32_t i = 0; i < count; ++i) {
        const float u1 = NextRand01();
        const float u2 = NextRand01();
        const float theta = u1 * 2.0f * kPi;
        const float r = u2 * radius;
        const int32_t px = static_cast<int32_t>(std::floor(cx + r * std::cos(theta)));
        const int32_t py = static_cast<int32_t>(std::floor(cy + r * std::sin(theta)));

        if (!buf.InBounds(px, py)) {
            continue;
        }
        const float selFactor = hasSel ? (static_cast<float>(sel.GetAlpha(px, py)) / 255.0f) : 1.0f;
        if (selFactor <= 0.0f) {
            continue;
        }

        EnsureTileCaptured(buf, FloorDiv(px, kTileSize), FloorDiv(py, kTileSize));
        buf.BlendPixel(px, py, m_strokeColor, m_opacity * 0.22f * selFactor);
        m_dirtyRect = m_dirtyRect.Union(core::RectI{px, py, 1, 1});
    }
}

void BrushTool::StampPixel(
    core::PixelBuffer& buf,
    const core::SelectionMask& sel,
    bool hasSel,
    int32_t px,
    int32_t py,
    float dabCov) {
    if (!buf.InBounds(px, py) || dabCov <= 0.0f) {
        return;
    }

    const float selFactor = hasSel ? (static_cast<float>(sel.GetAlpha(px, py)) / 255.0f) : 1.0f;
    if (selFactor <= 0.0f) {
        return;
    }

    const int32_t tx = FloorDiv(px, kTileSize);
    const int32_t ty = FloorDiv(py, kTileSize);
    ResolveTile(buf, tx, ty);
    if (!m_hasCachedTile || !m_cachedBeforeTile || !m_cachedCovTile) {
        return;
    }

    const int32_t lx = px - tx * kTileSize;
    const int32_t ly = py - ty * kTileSize;
    const size_t covIdx = static_cast<size_t>(ly) * static_cast<size_t>(kTileSize) + static_cast<size_t>(lx);
    const float prevCov = (*m_cachedCovTile)[covIdx];
    float newCov = prevCov;

    if (m_mode == ToolId::Brush && m_style == BrushStyle::Marker) {
        newCov = (std::min)(1.0f, prevCov + dabCov * 0.4f);
    } else if (m_mode == ToolId::Brush && m_style == BrushStyle::OilCrayon) {
        const float grain = OilCrayonGrain(px, py);
        newCov = (std::min)(1.0f, prevCov + dabCov * 0.35f * (1.0f - grain * 0.45f));
    } else {
        newCov = (std::max)(prevCov, dabCov);
    }

    if (newCov <= prevCov + 1e-6f && prevCov > 0.0f) {
        return;
    }
    (*m_cachedCovTile)[covIdx] = newCov;

    if (m_mode == ToolId::Eraser) {
        const core::ColorBGRA before = m_cachedBeforeTile->GetPixel(lx, ly);
        const float eraseAmount = Clamp01(newCov * m_opacity * selFactor);
        const uint8_t newA = static_cast<uint8_t>(std::lround(static_cast<float>(before.a) * (1.0f - eraseAmount)));
        const core::ColorBGRA out = (newA == 0)
            ? core::ColorBGRA{0, 0, 0, 0}
            : core::ColorBGRA{before.b, before.g, before.r, newA};
        buf.SetPixel(px, py, out);
    } else {
        float toolOp = (m_mode == ToolId::Pencil) ? 1.0f : m_opacity;
        if (m_mode == ToolId::Brush && m_style == BrushStyle::Marker) {
            toolOp *= 0.6f;
        }
        if (newCov == 1.0f && toolOp == 1.0f && selFactor == 1.0f && m_strokeColor.a == 255) {
            buf.SetPixel(px, py, m_strokeColor);
        } else {
            const core::ColorBGRA before = m_cachedBeforeTile->GetPixel(lx, ly);
            const float effOp = Clamp01(newCov * toolOp * selFactor);
            buf.SetPixel(px, py, before);
            buf.BlendPixel(px, py, m_strokeColor, effOp);
        }
    }

    m_dirtyRect = m_dirtyRect.Union(core::RectI{px, py, 1, 1});
}

void BrushTool::EnsureTileCaptured(const core::PixelBuffer& buf, int32_t tx, int32_t ty) {
    const uint64_t key = MakeTileKey(tx, ty);
    if (m_hasCachedTile && m_cachedTileKey == key) {
        return;
    }
    if (m_beforeTiles.find(key) != m_beforeTiles.end()) {
        return;
    }
    const int32_t rx = tx * kTileSize;
    const int32_t ry = ty * kTileSize;
    const int32_t rw = (std::min)(kTileSize, buf.Width() - rx);
    const int32_t rh = (std::min)(kTileSize, buf.Height() - ry);
    if (rw <= 0 || rh <= 0) {
        return;
    }
    core::PixelBuffer tile = buf.CopyRegion(core::RectI{rx, ry, rw, rh});
    tile.ClearDirty();
    m_beforeTiles.emplace(key, std::move(tile));
}

void BrushTool::ResolveTile(const core::PixelBuffer& buf, int32_t tx, int32_t ty) {
    const uint64_t key = MakeTileKey(tx, ty);
    if (m_hasCachedTile && m_cachedTileKey == key) {
        return;
    }
    auto beforeIt = m_beforeTiles.find(key);
    if (beforeIt == m_beforeTiles.end()) {
        const int32_t rx = tx * kTileSize;
        const int32_t ry = ty * kTileSize;
        const int32_t rw = (std::min)(kTileSize, buf.Width() - rx);
        const int32_t rh = (std::min)(kTileSize, buf.Height() - ry);
        if (rw <= 0 || rh <= 0) {
            m_hasCachedTile = false;
            m_cachedTileKey = 0;
            m_cachedBeforeTile = nullptr;
            m_cachedCovTile = nullptr;
            return;
        }
        core::PixelBuffer tile = buf.CopyRegion(core::RectI{rx, ry, rw, rh});
        tile.ClearDirty();
        beforeIt = m_beforeTiles.emplace(key, std::move(tile)).first;
    }
    auto covIt = m_strokeCovTiles.find(key);
    if (covIt == m_strokeCovTiles.end()) {
        covIt = m_strokeCovTiles.emplace(
            key, std::vector<float>(static_cast<size_t>(kTileSize) * kTileSize, 0.0f)).first;
    }
    m_hasCachedTile = true;
    m_cachedTileKey = key;
    m_cachedBeforeTile = &beforeIt->second;
    m_cachedCovTile = &covIt->second;
}

float BrushTool::NextRand01() noexcept {
    uint64_t x = m_rngState;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    m_rngState = x;
    const uint64_t r = x * 0x2545F4914F6CDD1DULL;
    return static_cast<float>((r >> 40) & 0xFFFFFFULL) / static_cast<float>(0x1000000ULL);
}

void BrushTool::ResetStrokeState() noexcept {
    m_beforeTiles.clear();
    m_strokeCovTiles.clear();
    m_hasCachedTile = false;
    m_cachedTileKey = 0;
    m_cachedBeforeTile = nullptr;
    m_cachedCovTile = nullptr;
    m_dirtyRect = core::RectI{};
    m_activeLayerId = 0;
}

} // namespace mypaint::tools
