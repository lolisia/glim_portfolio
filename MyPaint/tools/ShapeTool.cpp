#include "ShapeTool.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace mypaint::tools {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;

inline float Clamp01(float v) noexcept {
    if (v <= 0.0f) {
        return 0.0f;
    }
    if (v >= 1.0f) {
        return 1.0f;
    }
    return v;
}

inline float Dist(core::PointF a, core::PointF b) noexcept {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    return std::sqrt(dx * dx + dy * dy);
}

inline core::PointF Snap45(core::PointF anchor, core::PointF pt) noexcept {
    const float dx = pt.x - anchor.x;
    const float dy = pt.y - anchor.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-4f) {
        return pt;
    }
    const float angle = std::atan2(dy, dx);
    const float step = kPi * 0.25f;
    const float snapped = std::round(angle / step) * step;
    return core::PointF{anchor.x + len * std::cos(snapped), anchor.y + len * std::sin(snapped)};
}

inline core::PointF SnapSquare(core::PointF anchor, core::PointF pt) noexcept {
    const float dx = pt.x - anchor.x;
    const float dy = pt.y - anchor.y;
    const float side = (std::max)(std::abs(dx), std::abs(dy));
    return core::PointF{
        anchor.x + ((dx >= 0.0f) ? side : -side),
        anchor.y + ((dy >= 0.0f) ? side : -side)
    };
}

inline float DistPointToSegment(float px, float py, core::PointF a, core::PointF b) noexcept {
    const float vx = b.x - a.x;
    const float vy = b.y - a.y;
    const float wx = px - a.x;
    const float wy = py - a.y;
    const float lenSq = vx * vx + vy * vy;
    if (lenSq <= 1e-8f) {
        return std::sqrt(wx * wx + wy * wy);
    }
    const float t = Clamp01((wx * vx + wy * vy) / lenSq);
    const float cx = a.x + t * vx;
    const float cy = a.y + t * vy;
    const float dx = px - cx;
    const float dy = py - cy;
    return std::sqrt(dx * dx + dy * dy);
}

void RasterizePolylineStroke(
    std::vector<float>& strokeCov,
    const core::RectI& bounds,
    const std::vector<core::PointF>& pts,
    bool closed,
    float strokeWidth,
    bool antiAlias) {
    if (pts.size() < 2 || bounds.IsEmpty()) {
        return;
    }
    const float halfW = strokeWidth * 0.5f;
    const int32_t pad = static_cast<int32_t>(std::ceil(halfW + 2.0f));
    const size_t segCount = closed ? pts.size() : (pts.size() - 1);

    for (size_t i = 0; i < segCount; ++i) {
        const core::PointF a = pts[i];
        const core::PointF b = pts[(i + 1) % pts.size()];

        const int32_t x0 = (std::max)(bounds.x, static_cast<int32_t>(std::floor((std::min)(a.x, b.x))) - pad);
        const int32_t y0 = (std::max)(bounds.y, static_cast<int32_t>(std::floor((std::min)(a.y, b.y))) - pad);
        const int32_t x1 = (std::min)(bounds.Right() - 1, static_cast<int32_t>(std::ceil((std::max)(a.x, b.x))) + pad);
        const int32_t y1 = (std::min)(bounds.Bottom() - 1, static_cast<int32_t>(std::ceil((std::max)(a.y, b.y))) + pad);

        for (int32_t py = y0; py <= y1; ++py) {
            const float fy = static_cast<float>(py) + 0.5f;
            const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
            for (int32_t px = x0; px <= x1; ++px) {
                const float fx = static_cast<float>(px) + 0.5f;
                const float d = DistPointToSegment(fx, fy, a, b);
                const float cov = antiAlias
                    ? Clamp01(halfW + 0.5f - d)
                    : ((d <= halfW + 1e-4f) ? 1.0f : 0.0f);
                if (cov > 0.0f) {
                    float& dst = strokeCov[rowOff + static_cast<size_t>(px - bounds.x)];
                    dst = (std::max)(dst, cov);
                }
            }
        }
    }
}

void RasterizePolygonFill(
    std::vector<float>& fillCov,
    const core::RectI& bounds,
    const std::vector<core::PointF>& verts,
    bool antiAlias) {
    if (verts.size() < 3 || bounds.IsEmpty()) {
        return;
    }

    const int32_t subN = antiAlias ? 4 : 1;
    const float invSub = 1.0f / static_cast<float>(subN * subN);

    std::vector<float> intersections;
    intersections.reserve(verts.size());

    const size_t n = verts.size();
    for (int32_t py = bounds.y; py < bounds.Bottom(); ++py) {
        const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
        for (int32_t sy = 0; sy < subN; ++sy) {
            const float sampleY = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) / static_cast<float>(subN);
            intersections.clear();

            for (size_t i = 0; i < n; ++i) {
                const core::PointF& p0 = verts[i];
                const core::PointF& p1 = verts[(i + 1) % n];
                if ((p0.y <= sampleY && p1.y > sampleY) || (p1.y <= sampleY && p0.y > sampleY)) {
                    const float t = (sampleY - p0.y) / (p1.y - p0.y);
                    intersections.push_back(p0.x + t * (p1.x - p0.x));
                }
            }

            if (intersections.size() < 2) {
                continue;
            }
            std::sort(intersections.begin(), intersections.end());

            for (size_t i = 0; i + 1 < intersections.size(); i += 2) {
                const float xStartF = intersections[i];
                const float xEndF = intersections[i + 1];
                const int32_t pxStart = (std::max)(bounds.x, static_cast<int32_t>(std::floor(xStartF)));
                const int32_t pxEnd = (std::min)(bounds.Right() - 1, static_cast<int32_t>(std::floor(xEndF)));
                for (int32_t px = pxStart; px <= pxEnd; ++px) {
                    if (subN == 1) {
                        const float sampleX = static_cast<float>(px) + 0.5f;
                        if (sampleX >= xStartF && sampleX < xEndF) {
                            fillCov[rowOff + static_cast<size_t>(px - bounds.x)] = 1.0f;
                        }
                    } else {
                        int32_t hits = 0;
                        for (int32_t sx = 0; sx < subN; ++sx) {
                            const float sampleX = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) / static_cast<float>(subN);
                            if (sampleX >= xStartF && sampleX < xEndF) {
                                ++hits;
                            }
                        }
                        if (hits > 0) {
                            fillCov[rowOff + static_cast<size_t>(px - bounds.x)] += static_cast<float>(hits) * invSub;
                        }
                    }
                }
            }
        }
    }
}

} // namespace

void ShapeTool::SetShapeKind(ShapeKind kind) noexcept {
    if (m_kind != kind) {
        m_kind = kind;
        ResetState();
    }
}

void ShapeTool::SetStrokeWidth(int32_t width) noexcept {
    m_strokeWidth = (std::max)(1, (std::min)(64, width));
}

void ShapeTool::OnPointerDown(ToolContext& ctx, const PointerEvent& ev) {
    if (!ctx.doc) {
        return;
    }
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        return;
    }

    auto captureColors = [&]() noexcept {
        if (ev.button == 1) {
            m_strokeColor = ctx.secondaryColor;
            m_fillColor = ctx.primaryColor;
        } else {
            m_strokeColor = ctx.primaryColor;
            m_fillColor = ctx.secondaryColor;
        }
    };

    if (m_kind == ShapeKind::BezierCurve) {
        if (m_phase == Phase::Idle) {
            captureColors();
            m_p0 = ev.docPos;
            m_p1 = ev.docPos;
            m_p2 = ev.docPos;
            m_p3 = ev.docPos;
            m_phase = Phase::BezierDragEnd;
        } else if (m_phase == Phase::BezierWaitCtrl1) {
            m_p1 = ev.docPos;
            m_phase = Phase::BezierDragCtrl1;
        } else if (m_phase == Phase::BezierWaitCtrl2) {
            m_p2 = ev.docPos;
            m_phase = Phase::BezierDragCtrl2;
        }
        return;
    }

    if (m_kind == ShapeKind::Polygon) {
        if (m_phase == Phase::Idle) {
            captureColors();
            m_polyPoints.clear();
            m_polyPoints.push_back(ev.docPos);
            m_polyPoints.push_back(ev.docPos);
            m_polyDragging = true;
            m_phase = Phase::PolygonActive;
        } else if (m_phase == Phase::PolygonActive) {
            if (m_polyPoints.size() >= 4) {
                const core::PointF& firstPt = m_polyPoints.front();
                const core::PointF& prevConfirmed = m_polyPoints[m_polyPoints.size() - 2];
                if (Dist(ev.docPos, firstPt) <= 6.0f || Dist(ev.docPos, prevConfirmed) <= 2.5f) {
                    m_polyPoints.pop_back();
                    Commit(ctx);
                    return;
                }
            }
            const core::PointF anchor = (m_polyPoints.size() >= 2) ? m_polyPoints[m_polyPoints.size() - 2] : m_polyPoints.front();
            const core::PointF placed = ev.shift ? Snap45(anchor, ev.docPos) : ev.docPos;
            m_polyPoints.back() = placed;
            m_polyPoints.push_back(placed);
            m_polyDragging = true;
        }
        return;
    }

    captureColors();
    m_start = ev.docPos;
    m_end = ev.docPos;
    m_phase = Phase::DragBox;
}

void ShapeTool::OnPointerMove(ToolContext& ctx, const PointerEvent& ev) {
    (void)ctx;
    switch (m_phase) {
    case Phase::DragBox:
        m_end = ev.shift ? ApplyShiftConstraint(m_start, ev.docPos) : ev.docPos;
        break;
    case Phase::BezierDragEnd:
        m_p3 = ev.shift ? Snap45(m_p0, ev.docPos) : ev.docPos;
        m_p1 = core::PointF{m_p0.x + (m_p3.x - m_p0.x) / 3.0f, m_p0.y + (m_p3.y - m_p0.y) / 3.0f};
        m_p2 = core::PointF{m_p0.x + 2.0f * (m_p3.x - m_p0.x) / 3.0f, m_p0.y + 2.0f * (m_p3.y - m_p0.y) / 3.0f};
        break;
    case Phase::BezierDragCtrl1:
        m_p1 = ev.docPos;
        break;
    case Phase::BezierDragCtrl2:
        m_p2 = ev.docPos;
        break;
    case Phase::PolygonActive:
        if (!m_polyPoints.empty()) {
            const core::PointF anchor = (m_polyPoints.size() >= 2) ? m_polyPoints[m_polyPoints.size() - 2] : m_polyPoints.front();
            m_polyPoints.back() = ev.shift ? Snap45(anchor, ev.docPos) : ev.docPos;
        }
        break;
    case Phase::Idle:
    case Phase::BezierWaitCtrl1:
    case Phase::BezierWaitCtrl2:
    default:
        break;
    }
}

void ShapeTool::OnPointerUp(ToolContext& ctx, const PointerEvent& ev) {
    OnPointerMove(ctx, ev);

    switch (m_phase) {
    case Phase::DragBox:
        Commit(ctx);
        break;
    case Phase::BezierDragEnd:
        m_phase = Phase::BezierWaitCtrl1;
        break;
    case Phase::BezierDragCtrl1:
        m_phase = Phase::BezierWaitCtrl2;
        break;
    case Phase::BezierDragCtrl2:
        Commit(ctx);
        break;
    case Phase::PolygonActive:
        m_polyDragging = false;
        break;
    case Phase::Idle:
    case Phase::BezierWaitCtrl1:
    case Phase::BezierWaitCtrl2:
    default:
        break;
    }
}

bool ShapeTool::OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) {
    (void)shift;
    (void)ctrl;
    (void)alt;
    if (m_phase == Phase::Idle) {
        return false;
    }
    if (vkCode == kVkReturn) {
        Commit(ctx);
        return true;
    }
    if (vkCode == kVkEscape) {
        Cancel(ctx);
        return true;
    }
    return false;
}

void ShapeTool::Commit(ToolContext& ctx) {
    if (m_phase == Phase::Idle) {
        return;
    }

    if (!ctx.doc) {
        ResetState();
        return;
    }
    core::Layer* layer = ctx.doc->ActiveLayer();
    if (!layer || layer->locked || !layer->buffer.IsValid()) {
        ResetState();
        return;
    }

    if (!m_hasStroke && !m_hasFill) {
        ResetState();
        return;
    }

    // Prepare polygon points if PolygonActive
    std::vector<core::PointF> polyVerts;
    if (m_kind == ShapeKind::Polygon) {
        polyVerts = m_polyPoints;
        if (polyVerts.size() >= 4 && Dist(polyVerts.back(), polyVerts[polyVerts.size() - 2]) <= 1.0f) {
            polyVerts.pop_back();
        }
        if (polyVerts.size() < 3) {
            ResetState();
            return;
        }
    }

    const int32_t docW = layer->buffer.Width();
    const int32_t docH = layer->buffer.Height();
    const int32_t pad = m_strokeWidth + 3;

    core::RectI rawBounds{};
    std::vector<core::PointF> bezierPts;
    std::vector<core::PointF> shapeVerts;

    if (m_kind == ShapeKind::Line) {
        const int32_t x0 = static_cast<int32_t>(std::floor((std::min)(m_start.x, m_end.x))) - pad;
        const int32_t y0 = static_cast<int32_t>(std::floor((std::min)(m_start.y, m_end.y))) - pad;
        const int32_t x1 = static_cast<int32_t>(std::ceil((std::max)(m_start.x, m_end.x))) + pad;
        const int32_t y1 = static_cast<int32_t>(std::ceil((std::max)(m_start.y, m_end.y))) + pad;
        rawBounds = core::RectI{x0, y0, x1 - x0, y1 - y0};
    } else if (m_kind == ShapeKind::BezierCurve) {
        BuildBezierSamples(bezierPts, 48);
        float minX = bezierPts[0].x;
        float minY = bezierPts[0].y;
        float maxX = bezierPts[0].x;
        float maxY = bezierPts[0].y;
        for (const auto& pt : bezierPts) {
            minX = (std::min)(minX, pt.x);
            minY = (std::min)(minY, pt.y);
            maxX = (std::max)(maxX, pt.x);
            maxY = (std::max)(maxY, pt.y);
        }
        const int32_t x0 = static_cast<int32_t>(std::floor(minX)) - pad;
        const int32_t y0 = static_cast<int32_t>(std::floor(minY)) - pad;
        const int32_t x1 = static_cast<int32_t>(std::ceil(maxX)) + pad;
        const int32_t y1 = static_cast<int32_t>(std::ceil(maxY)) + pad;
        rawBounds = core::RectI{x0, y0, x1 - x0, y1 - y0};
    } else if (m_kind == ShapeKind::Polygon) {
        shapeVerts = std::move(polyVerts);
        float minX = shapeVerts[0].x;
        float minY = shapeVerts[0].y;
        float maxX = shapeVerts[0].x;
        float maxY = shapeVerts[0].y;
        for (const auto& pt : shapeVerts) {
            minX = (std::min)(minX, pt.x);
            minY = (std::min)(minY, pt.y);
            maxX = (std::max)(maxX, pt.x);
            maxY = (std::max)(maxY, pt.y);
        }
        const int32_t x0 = static_cast<int32_t>(std::floor(minX)) - pad;
        const int32_t y0 = static_cast<int32_t>(std::floor(minY)) - pad;
        const int32_t x1 = static_cast<int32_t>(std::ceil(maxX)) + pad;
        const int32_t y1 = static_cast<int32_t>(std::ceil(maxY)) + pad;
        rawBounds = core::RectI{x0, y0, x1 - x0, y1 - y0};
    } else {
        const float left = (std::min)(m_start.x, m_end.x);
        const float top = (std::min)(m_start.y, m_end.y);
        const float right = (std::max)(m_start.x, m_end.x);
        const float bottom = (std::max)(m_start.y, m_end.y);
        const int32_t x0 = static_cast<int32_t>(std::floor(left)) - pad;
        const int32_t y0 = static_cast<int32_t>(std::floor(top)) - pad;
        const int32_t x1 = static_cast<int32_t>(std::ceil(right)) + pad;
        const int32_t y1 = static_cast<int32_t>(std::ceil(bottom)) + pad;
        rawBounds = core::RectI{x0, y0, x1 - x0, y1 - y0};
    }

    const core::RectI bounds = rawBounds.Intersect(core::RectI{0, 0, docW, docH});
    if (bounds.IsEmpty()) {
        ResetState();
        return;
    }

    const size_t pixelCount = static_cast<size_t>(bounds.w) * static_cast<size_t>(bounds.h);
    std::vector<float> fillCov(pixelCount, 0.0f);
    std::vector<float> strokeCov(pixelCount, 0.0f);

    const float halfStroke = static_cast<float>(m_strokeWidth) * 0.5f;

    if (m_kind == ShapeKind::Line) {
        if (m_hasStroke) {
            std::vector<core::PointF> seg{m_start, m_end};
            RasterizePolylineStroke(strokeCov, bounds, seg, false, static_cast<float>(m_strokeWidth), m_antiAlias);
        }
    } else if (m_kind == ShapeKind::BezierCurve) {
        if (m_hasStroke) {
            RasterizePolylineStroke(strokeCov, bounds, bezierPts, false, static_cast<float>(m_strokeWidth), m_antiAlias);
        }
    } else if (m_kind == ShapeKind::RoundedRect) {
        const float left = (std::min)(m_start.x, m_end.x);
        const float top = (std::min)(m_start.y, m_end.y);
        const float right = (std::max)(m_start.x, m_end.x);
        const float bottom = (std::max)(m_start.y, m_end.y);
        const float w = right - left;
        const float h = bottom - top;
        const float bx = w * 0.5f;
        const float by = h * 0.5f;
        const float cx = left + bx;
        const float cy = top + by;
        const float rad = EffectiveCornerRadius(w, h);

        for (int32_t py = bounds.y; py < bounds.Bottom(); ++py) {
            const float fy = static_cast<float>(py) + 0.5f - cy;
            const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
            for (int32_t px = bounds.x; px < bounds.Right(); ++px) {
                const float fx = static_cast<float>(px) + 0.5f - cx;
                const float qx = std::abs(fx) - (bx - rad);
                const float qy = std::abs(fy) - (by - rad);
                const float ox = (std::max)(qx, 0.0f);
                const float oy = (std::max)(qy, 0.0f);
                const float sd = std::sqrt(ox * ox + oy * oy) + (std::min)((std::max)(qx, qy), 0.0f) - rad;

                const size_t idx = rowOff + static_cast<size_t>(px - bounds.x);
                if (m_hasFill) {
                    fillCov[idx] = m_antiAlias ? Clamp01(0.5f - sd) : ((sd <= 0.0f) ? 1.0f : 0.0f);
                }
                if (m_hasStroke) {
                    const float ad = std::abs(sd);
                    strokeCov[idx] = m_antiAlias ? Clamp01(halfStroke + 0.5f - ad) : ((ad <= halfStroke + 1e-4f) ? 1.0f : 0.0f);
                }
            }
        }
    } else if (m_kind == ShapeKind::Ellipse) {
        const float left = (std::min)(m_start.x, m_end.x);
        const float top = (std::min)(m_start.y, m_end.y);
        const float right = (std::max)(m_start.x, m_end.x);
        const float bottom = (std::max)(m_start.y, m_end.y);
        const float rx = (right - left) * 0.5f;
        const float ry = (bottom - top) * 0.5f;
        const float cx = left + rx;
        const float cy = top + ry;

        if (rx < 0.5f || ry < 0.5f) {
            if (m_hasStroke) {
                std::vector<core::PointF> seg{core::PointF{left, top}, core::PointF{right, bottom}};
                RasterizePolylineStroke(strokeCov, bounds, seg, false, static_cast<float>(m_strokeWidth), m_antiAlias);
            }
        } else {
            const float invRx2 = 1.0f / (rx * rx);
            const float invRy2 = 1.0f / (ry * ry);
            for (int32_t py = bounds.y; py < bounds.Bottom(); ++py) {
                const float dy = static_cast<float>(py) + 0.5f - cy;
                const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
                for (int32_t px = bounds.x; px < bounds.Right(); ++px) {
                    const float dx = static_cast<float>(px) + 0.5f - cx;
                    const float f = dx * dx * invRx2 + dy * dy * invRy2 - 1.0f;
                    const float gx = 2.0f * dx * invRx2;
                    const float gy = 2.0f * dy * invRy2;
                    const float gradLen = std::sqrt(gx * gx + gy * gy);
                    const float sd = (gradLen > 1e-6f) ? (f / gradLen) : -(std::min)(rx, ry);

                    const size_t idx = rowOff + static_cast<size_t>(px - bounds.x);
                    if (m_hasFill) {
                        fillCov[idx] = m_antiAlias ? Clamp01(0.5f - sd) : ((f <= 0.0f) ? 1.0f : 0.0f);
                    }
                    if (m_hasStroke) {
                        const float ad = std::abs(sd);
                        strokeCov[idx] = m_antiAlias ? Clamp01(halfStroke + 0.5f - ad) : ((ad <= halfStroke + 1e-4f) ? 1.0f : 0.0f);
                    }
                }
            }
        }
    } else {
        // Rectangle, Polygon, RightTriangle, IsoTriangle, Arrow, Star
        if (m_kind != ShapeKind::Polygon) {
            BuildPolygonVertices(shapeVerts);
        }
        if (shapeVerts.size() >= 3) {
            if (m_hasFill) {
                RasterizePolygonFill(fillCov, bounds, shapeVerts, m_antiAlias);
            }
            if (m_hasStroke) {
                RasterizePolylineStroke(strokeCov, bounds, shapeVerts, true, static_cast<float>(m_strokeWidth), m_antiAlias);
            }
        }
    }

    const core::SelectionMask& sel = ctx.doc->Selection();
    const bool hasSel = sel.HasSelection();

    core::RectI tightDirty{};
    for (int32_t py = bounds.y; py < bounds.Bottom(); ++py) {
        const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
        for (int32_t px = bounds.x; px < bounds.Right(); ++px) {
            const size_t idx = rowOff + static_cast<size_t>(px - bounds.x);
            if (fillCov[idx] > 0.0f || strokeCov[idx] > 0.0f) {
                if (!hasSel || sel.GetAlpha(px, py) > 0) {
                    tightDirty = tightDirty.Union(core::RectI{px, py, 1, 1});
                }
            }
        }
    }

    if (tightDirty.IsEmpty()) {
        ResetState();
        return;
    }

    core::PixelBuffer beforeSlice = layer->buffer.CopyRegion(tightDirty);

    for (int32_t py = tightDirty.y; py < tightDirty.Bottom(); ++py) {
        const size_t rowOff = static_cast<size_t>(py - bounds.y) * static_cast<size_t>(bounds.w);
        for (int32_t px = tightDirty.x; px < tightDirty.Right(); ++px) {
            const float selFactor = hasSel ? (static_cast<float>(sel.GetAlpha(px, py)) / 255.0f) : 1.0f;
            if (selFactor <= 0.0f) {
                continue;
            }
            const size_t idx = rowOff + static_cast<size_t>(px - bounds.x);
            const float fc = Clamp01(fillCov[idx]) * selFactor;
            const float sc = Clamp01(strokeCov[idx]) * selFactor;

            if (fc > 0.0f && m_fillColor.a > 0) {
                layer->buffer.BlendPixel(px, py, m_fillColor, fc);
            }
            if (sc > 0.0f && m_strokeColor.a > 0) {
                layer->buffer.BlendPixel(px, py, m_strokeColor, sc);
            }
        }
    }

    core::PixelBuffer afterSlice = layer->buffer.CopyRegion(tightDirty);
    layer->buffer.ClearDirty();

    if (ctx.history) {
        ctx.history->Push(std::make_unique<core::PixelTileDeltaCommand>(
            layer->id,
            tightDirty,
            std::move(beforeSlice),
            std::move(afterSlice),
            L"Shape"));
    }

    ctx.doc->Composite(tightDirty);
    ctx.doc->SetModified(true);
    ResetState();
    if (ctx.onDocumentModified) {
        ctx.onDocumentModified(tightDirty);
    }
}

void ShapeTool::Cancel(ToolContext& ctx) {
    (void)ctx;
    ResetState();
}

void ShapeTool::BuildOverlay(OverlayDrawList& out) const {
    if (m_phase == Phase::Idle) {
        return;
    }

    const core::ColorBGRA fillCol = m_hasFill ? m_fillColor : core::ColorBGRA{0, 0, 0, 0};
    const core::ColorBGRA strokeCol = m_hasStroke ? m_strokeColor : core::ColorBGRA{0, 0, 0, 180};
    const float sw = static_cast<float>(m_strokeWidth);

    if (m_kind == ShapeKind::Line) {
        out.lines.push_back(OverlayDrawList::LineSeg{m_start, m_end, strokeCol, sw, false});
        return;
    }

    if (m_kind == ShapeKind::BezierCurve) {
        std::vector<core::PointF> pts;
        BuildBezierSamples(pts, 48);
        out.polys.push_back(OverlayDrawList::PolyPath{std::move(pts), false, strokeCol, core::ColorBGRA{0, 0, 0, 0}, sw, false});
        out.lines.push_back(OverlayDrawList::LineSeg{m_p0, m_p1, core::ColorBGRA{200, 100, 40, 200}, 1.0f, true});
        out.lines.push_back(OverlayDrawList::LineSeg{m_p3, m_p2, core::ColorBGRA{200, 100, 40, 200}, 1.0f, true});
        return;
    }

    if (m_kind == ShapeKind::Polygon) {
        if (m_polyPoints.size() >= 2) {
            out.polys.push_back(OverlayDrawList::PolyPath{m_polyPoints, false, strokeCol, fillCol, sw, false});
        }
        return;
    }

    const float left = (std::min)(m_start.x, m_end.x);
    const float top = (std::min)(m_start.y, m_end.y);
    const float right = (std::max)(m_start.x, m_end.x);
    const float bottom = (std::max)(m_start.y, m_end.y);
    const float w = right - left;
    const float h = bottom - top;

    if (m_kind == ShapeKind::Rectangle) {
        const core::RectI r{
            static_cast<int32_t>(std::lround(left)),
            static_cast<int32_t>(std::lround(top)),
            (std::max)(1, static_cast<int32_t>(std::lround(w))),
            (std::max)(1, static_cast<int32_t>(std::lround(h)))
        };
        out.rects.push_back(OverlayDrawList::RectBox{r, strokeCol, fillCol, sw, 0.0f, false});
        return;
    }

    if (m_kind == ShapeKind::RoundedRect) {
        const core::RectI r{
            static_cast<int32_t>(std::lround(left)),
            static_cast<int32_t>(std::lround(top)),
            (std::max)(1, static_cast<int32_t>(std::lround(w))),
            (std::max)(1, static_cast<int32_t>(std::lround(h)))
        };
        out.rects.push_back(OverlayDrawList::RectBox{r, strokeCol, fillCol, sw, EffectiveCornerRadius(w, h), false});
        return;
    }

    if (m_kind == ShapeKind::Ellipse) {
        out.ellipses.push_back(OverlayDrawList::EllipseBox{
            core::PointF{left + w * 0.5f, top + h * 0.5f},
            w * 0.5f,
            h * 0.5f,
            strokeCol,
            fillCol,
            sw
        });
        return;
    }

    std::vector<core::PointF> verts;
    BuildPolygonVertices(verts);
    if (verts.size() >= 3) {
        out.polys.push_back(OverlayDrawList::PolyPath{std::move(verts), true, strokeCol, fillCol, sw, false});
    }
}

core::PointF ShapeTool::ApplyShiftConstraint(core::PointF anchor, core::PointF pt) const noexcept {
    switch (m_kind) {
    case ShapeKind::Line:
    case ShapeKind::BezierCurve:
    case ShapeKind::Polygon:
        return Snap45(anchor, pt);
    case ShapeKind::Rectangle:
    case ShapeKind::RoundedRect:
    case ShapeKind::Ellipse:
    case ShapeKind::RightTriangle:
    case ShapeKind::IsoTriangle:
    case ShapeKind::Arrow:
    case ShapeKind::Star:
    default:
        return SnapSquare(anchor, pt);
    }
}

void ShapeTool::BuildPolygonVertices(std::vector<core::PointF>& outVerts) const {
    outVerts.clear();
    const float left = (std::min)(m_start.x, m_end.x);
    const float top = (std::min)(m_start.y, m_end.y);
    const float right = (std::max)(m_start.x, m_end.x);
    const float bottom = (std::max)(m_start.y, m_end.y);
    const float w = right - left;
    const float h = bottom - top;

    switch (m_kind) {
    case ShapeKind::Rectangle:
        outVerts = {
            core::PointF{left, top},
            core::PointF{right, top},
            core::PointF{right, bottom},
            core::PointF{left, bottom}
        };
        break;
    case ShapeKind::RightTriangle:
        outVerts = {
            core::PointF{left, top},
            core::PointF{left, bottom},
            core::PointF{right, bottom}
        };
        break;
    case ShapeKind::IsoTriangle:
        outVerts = {
            core::PointF{left + w * 0.5f, top},
            core::PointF{left, bottom},
            core::PointF{right, bottom}
        };
        break;
    case ShapeKind::Arrow: {
        const float midY = top + h * 0.5f;
        const float shaftHalf = h * 0.22f;
        const float headX = left + w * 0.55f;
        outVerts = {
            core::PointF{left, midY - shaftHalf},
            core::PointF{headX, midY - shaftHalf},
            core::PointF{headX, top},
            core::PointF{right, midY},
            core::PointF{headX, bottom},
            core::PointF{headX, midY + shaftHalf},
            core::PointF{left, midY + shaftHalf}
        };
        break;
    }
    case ShapeKind::Star: {
        const float cx = left + w * 0.5f;
        const float cy = top + h * 0.5f;
        const float rxOuter = w * 0.5f;
        const float ryOuter = h * 0.5f;
        const float rxInner = rxOuter * 0.382f;
        const float ryInner = ryOuter * 0.382f;
        outVerts.reserve(10);
        for (int i = 0; i < 10; ++i) {
            const float angle = -kPi * 0.5f + static_cast<float>(i) * (kPi / 5.0f);
            const bool outer = (i % 2) == 0;
            const float rx = outer ? rxOuter : rxInner;
            const float ry = outer ? ryOuter : ryInner;
            outVerts.push_back(core::PointF{cx + rx * std::cos(angle), cy + ry * std::sin(angle)});
        }
        break;
    }
    default:
        break;
    }

    // Mirror the shape when the user drags back past the anchor so the
    // resulting orientation follows the drag direction (e.g. an arrow drawn
    // right-to-left points left, an isosceles triangle drawn upward points
    // down).  Symmetric shapes (rectangle, etc.) are unaffected.
    if (m_end.x < m_start.x || m_end.y < m_start.y) {
        for (auto& pt : outVerts) {
            if (m_end.x < m_start.x) {
                pt.x = left + right - pt.x;
            }
            if (m_end.y < m_start.y) {
                pt.y = top + bottom - pt.y;
            }
        }
    }
}

void ShapeTool::BuildBezierSamples(std::vector<core::PointF>& outPts, int32_t segments) const {
    outPts.clear();
    const int32_t n = (std::max)(4, segments);
    outPts.reserve(static_cast<size_t>(n) + 1);
    for (int32_t i = 0; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        const float u = 1.0f - t;
        const float b0 = u * u * u;
        const float b1 = 3.0f * u * u * t;
        const float b2 = 3.0f * u * t * t;
        const float b3 = t * t * t;
        outPts.push_back(core::PointF{
            b0 * m_p0.x + b1 * m_p1.x + b2 * m_p2.x + b3 * m_p3.x,
            b0 * m_p0.y + b1 * m_p1.y + b2 * m_p2.y + b3 * m_p3.y
        });
    }
}

float ShapeTool::EffectiveCornerRadius(float w, float h) const noexcept {
    const float maxR = (std::min)(w, h) * 0.5f;
    if (m_cornerRadius > 0.0f) {
        return (std::min)(m_cornerRadius, maxR);
    }
    return (std::min)(maxR, (std::min)(24.0f, (std::min)(w, h) * 0.15f));
}

void ShapeTool::ResetState() noexcept {
    m_phase = Phase::Idle;
    m_start = core::PointF{};
    m_end = core::PointF{};
    m_p0 = core::PointF{};
    m_p1 = core::PointF{};
    m_p2 = core::PointF{};
    m_p3 = core::PointF{};
    m_polyPoints.clear();
    m_polyDragging = false;
}

} // namespace mypaint::tools
