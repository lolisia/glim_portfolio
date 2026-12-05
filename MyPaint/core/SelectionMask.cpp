#include "SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <utility>

namespace mypaint::core {

namespace {

inline uint8_t CombinePixel(uint8_t dst, uint8_t src, CombineMode mode) noexcept {
    switch (mode) {
    case CombineMode::Replace:
        return src;
    case CombineMode::Add:
        return (std::max)(dst, src);
    case CombineMode::Subtract: {
        const int32_t diff = static_cast<int32_t>(dst) - static_cast<int32_t>(src);
        return diff > 0 ? static_cast<uint8_t>(diff) : 0;
    }
    case CombineMode::Intersect:
        return (std::min)(dst, src);
    }
    return src;
}

void SlidingMax1D(const uint8_t* src, uint8_t* dst, int32_t len, int32_t stride, int32_t radius) {
    std::deque<std::pair<int32_t, uint8_t>> dq;
    for (int32_t idx = 0; idx < len; ++idx) {
        const uint8_t val = src[static_cast<size_t>(idx) * static_cast<size_t>(stride)];
        while (!dq.empty() && dq.back().second <= val) {
            dq.pop_back();
        }
        dq.emplace_back(idx, val);
        const int32_t outIdx = idx - radius;
        if (outIdx >= 0) {
            if (dq.front().first < outIdx - radius) {
                dq.pop_front();
            }
            dst[static_cast<size_t>(outIdx) * static_cast<size_t>(stride)] = dq.front().second;
        }
    }
    for (int32_t outIdx = (std::max)(0, len - radius); outIdx < len; ++outIdx) {
        while (!dq.empty() && dq.front().first < outIdx - radius) {
            dq.pop_front();
        }
        dst[static_cast<size_t>(outIdx) * static_cast<size_t>(stride)] = dq.empty() ? 0 : dq.front().second;
    }
}

void SlidingMin1D(const uint8_t* src, uint8_t* dst, int32_t len, int32_t stride, int32_t radius) {
    if (radius * 2 >= len) {
        for (int32_t i = 0; i < len; ++i) {
            dst[static_cast<size_t>(i) * static_cast<size_t>(stride)] = 0;
        }
        return;
    }
    std::deque<std::pair<int32_t, uint8_t>> dq;
    for (int32_t idx = 0; idx < len; ++idx) {
        const uint8_t val = src[static_cast<size_t>(idx) * static_cast<size_t>(stride)];
        while (!dq.empty() && dq.back().second >= val) {
            dq.pop_back();
        }
        dq.emplace_back(idx, val);
        const int32_t outIdx = idx - radius;
        if (outIdx >= radius) {
            while (!dq.empty() && dq.front().first < outIdx - radius) {
                dq.pop_front();
            }
            dst[static_cast<size_t>(outIdx) * static_cast<size_t>(stride)] = dq.front().second;
        }
    }
    for (int32_t i = 0; i < radius; ++i) {
        dst[static_cast<size_t>(i) * static_cast<size_t>(stride)] = 0;
    }
    for (int32_t i = len - radius; i < len; ++i) {
        dst[static_cast<size_t>(i) * static_cast<size_t>(stride)] = 0;
    }
}

void BoxBlurHorizontal(const float* src, float* dst, int32_t w, int32_t h, int32_t radius) {
    if (radius <= 0) {
        std::copy(src, src + static_cast<size_t>(w) * static_cast<size_t>(h), dst);
        return;
    }
    const float invDiam = 1.0f / static_cast<float>(2 * radius + 1);
    for (int32_t y = 0; y < h; ++y) {
        const float* sRow = src + static_cast<size_t>(y) * static_cast<size_t>(w);
        float* dRow = dst + static_cast<size_t>(y) * static_cast<size_t>(w);

        float sum = sRow[0] * static_cast<float>(radius + 1);
        for (int32_t k = 1; k <= radius; ++k) {
            sum += sRow[(std::min)(w - 1, k)];
        }
        for (int32_t x = 0; x < w; ++x) {
            dRow[x] = sum * invDiam;
            const int32_t addIdx = (std::min)(w - 1, x + radius + 1);
            const int32_t remIdx = (std::max)(0, x - radius);
            sum += sRow[addIdx] - sRow[remIdx];
        }
    }
}

void BoxBlurVertical(const float* src, float* dst, int32_t w, int32_t h, int32_t radius) {
    if (radius <= 0) {
        std::copy(src, src + static_cast<size_t>(w) * static_cast<size_t>(h), dst);
        return;
    }
    const float invDiam = 1.0f / static_cast<float>(2 * radius + 1);
    for (int32_t x = 0; x < w; ++x) {
        float sum = src[x] * static_cast<float>(radius + 1);
        for (int32_t k = 1; k <= radius; ++k) {
            const int32_t sy = (std::min)(h - 1, k);
            sum += src[static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        }
        for (int32_t y = 0; y < h; ++y) {
            dst[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = sum * invDiam;
            const int32_t addY = (std::min)(h - 1, y + radius + 1);
            const int32_t remY = (std::max)(0, y - radius);
            sum += src[static_cast<size_t>(addY) * static_cast<size_t>(w) + static_cast<size_t>(x)] -
                   src[static_cast<size_t>(remY) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        }
    }
}

} // namespace

SelectionMask::SelectionMask(int32_t w, int32_t h) {
    Resize(w, h);
}

void SelectionMask::Resize(int32_t w, int32_t h) {
    if (w <= 0 || h <= 0) {
        m_width = 0;
        m_height = 0;
        m_alpha.clear();
        m_bounds = RectI{};
        m_hasSelection = false;
        return;
    }
    const uint64_t total64 = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
    if (total64 > static_cast<uint64_t>((std::numeric_limits<size_t>::max)())) {
        return;
    }
    m_width = w;
    m_height = h;
    m_alpha.assign(static_cast<size_t>(total64), 0);
    m_bounds = RectI{};
    m_hasSelection = false;
}

void SelectionMask::Clear() {
    std::fill(m_alpha.begin(), m_alpha.end(), uint8_t{0});
    m_bounds = RectI{};
    m_hasSelection = false;
}

void SelectionMask::SelectAll() {
    if (m_width <= 0 || m_height <= 0) {
        return;
    }
    std::fill(m_alpha.begin(), m_alpha.end(), uint8_t{255});
    m_bounds = RectI{0, 0, m_width, m_height};
    m_hasSelection = true;
}

uint8_t SelectionMask::GetAlpha(int32_t x, int32_t y) const noexcept {
    if (x < 0 || x >= m_width || y < 0 || y >= m_height) {
        return 0;
    }
    return m_alpha[static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)];
}

void SelectionMask::SetAlpha(int32_t x, int32_t y, uint8_t a) noexcept {
    if (x < 0 || x >= m_width || y < 0 || y >= m_height) {
        return;
    }
    const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x);
    const uint8_t prev = m_alpha[idx];
    if (prev == a) {
        return;
    }
    m_alpha[idx] = a;

    if (a > 0) {
        m_hasSelection = true;
        m_bounds = m_bounds.Union(RectI{x, y, 1, 1});
    } else if (m_hasSelection) {
        if (x == m_bounds.x || x == m_bounds.Right() - 1 ||
            y == m_bounds.y || y == m_bounds.Bottom() - 1) {
            RecomputeBounds();
        }
    }
}

void SelectionMask::SetRect(RectI rect, CombineMode mode) {
    if (m_width <= 0 || m_height <= 0) {
        return;
    }
    const RectI clipped = rect.Intersect(RectI{0, 0, m_width, m_height});

    if (mode == CombineMode::Replace) {
        std::fill(m_alpha.begin(), m_alpha.end(), uint8_t{0});
        if (!clipped.IsEmpty()) {
            for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
                uint8_t* row = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
                std::fill(row + clipped.x, row + clipped.Right(), uint8_t{255});
            }
        }
    } else if (mode == CombineMode::Add) {
        if (!clipped.IsEmpty()) {
            for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
                uint8_t* row = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
                std::fill(row + clipped.x, row + clipped.Right(), uint8_t{255});
            }
        }
    } else if (mode == CombineMode::Subtract) {
        if (!clipped.IsEmpty()) {
            for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
                uint8_t* row = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
                std::fill(row + clipped.x, row + clipped.Right(), uint8_t{0});
            }
        }
    } else if (mode == CombineMode::Intersect) {
        if (clipped.IsEmpty()) {
            Clear();
            return;
        }
        for (int32_t y = 0; y < m_height; ++y) {
            uint8_t* row = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
            if (y < clipped.y || y >= clipped.Bottom()) {
                std::fill(row, row + m_width, uint8_t{0});
            } else {
                if (clipped.x > 0) {
                    std::fill(row, row + clipped.x, uint8_t{0});
                }
                if (clipped.Right() < m_width) {
                    std::fill(row + clipped.Right(), row + m_width, uint8_t{0});
                }
            }
        }
    }

    RecomputeBounds();
}

void SelectionMask::SetPolygon(const std::vector<PointF>& points, CombineMode mode) {
    if (m_width <= 0 || m_height <= 0) {
        return;
    }

    std::vector<uint8_t> polyMask(static_cast<size_t>(m_width) * static_cast<size_t>(m_height), 0);

    if (points.size() >= 3) {
        float minY = points[0].y;
        float maxY = points[0].y;
        for (const auto& pt : points) {
            minY = (std::min)(minY, pt.y);
            maxY = (std::max)(maxY, pt.y);
        }

        const int32_t startY = (std::max)(0, static_cast<int32_t>(std::floor(minY)));
        const int32_t endY = (std::min)(m_height - 1, static_cast<int32_t>(std::ceil(maxY)));

        std::vector<float> intersections;
        intersections.reserve(points.size());

        const size_t n = points.size();
        for (int32_t y = startY; y <= endY; ++y) {
            const float sy = static_cast<float>(y) + 0.5f;
            intersections.clear();

            for (size_t i = 0; i < n; ++i) {
                const PointF& p0 = points[i];
                const PointF& p1 = points[(i + 1) % n];
                if ((p0.y <= sy && p1.y > sy) || (p1.y <= sy && p0.y > sy)) {
                    const float t = (sy - p0.y) / (p1.y - p0.y);
                    intersections.push_back(p0.x + t * (p1.x - p0.x));
                }
            }

            std::sort(intersections.begin(), intersections.end());
            uint8_t* row = polyMask.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);

            for (size_t i = 0; i + 1 < intersections.size(); i += 2) {
                int32_t xStart = static_cast<int32_t>(std::ceil(intersections[i] - 0.5f));
                int32_t xEnd = static_cast<int32_t>(std::floor(intersections[i + 1] - 0.5f));
                xStart = (std::max)(0, xStart);
                xEnd = (std::min)(m_width - 1, xEnd);
                if (xStart <= xEnd) {
                    std::fill(row + xStart, row + xEnd + 1, uint8_t{255});
                }
            }
        }
    }

    ApplyBuffer(polyMask, m_width, m_height, mode);
}

void SelectionMask::ApplyBuffer(const std::vector<uint8_t>& mask, int32_t w, int32_t h, CombineMode mode) {
    if (m_width <= 0 || m_height <= 0) {
        return;
    }
    if (w <= 0 || h <= 0 || mask.size() < static_cast<size_t>(w) * static_cast<size_t>(h)) {
        if (mode == CombineMode::Replace || mode == CombineMode::Intersect) {
            Clear();
        }
        return;
    }

    for (int32_t y = 0; y < m_height; ++y) {
        uint8_t* dstRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        if (y < h) {
            const uint8_t* srcRow = mask.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
            const int32_t overlapW = (std::min)(m_width, w);
            for (int32_t x = 0; x < overlapW; ++x) {
                dstRow[x] = CombinePixel(dstRow[x], srcRow[x], mode);
            }
            for (int32_t x = overlapW; x < m_width; ++x) {
                dstRow[x] = CombinePixel(dstRow[x], 0, mode);
            }
        } else {
            for (int32_t x = 0; x < m_width; ++x) {
                dstRow[x] = CombinePixel(dstRow[x], 0, mode);
            }
        }
    }

    RecomputeBounds();
}

void SelectionMask::Invert() {
    if (m_width <= 0 || m_height <= 0) {
        return;
    }
    for (uint8_t& a : m_alpha) {
        a = static_cast<uint8_t>(255U - a);
    }
    RecomputeBounds();
}

void SelectionMask::Expand(int32_t radiusPx) {
    if (!m_hasSelection || radiusPx <= 0 || m_width <= 0 || m_height <= 0) {
        return;
    }
    const size_t total = m_alpha.size();
    std::vector<uint8_t> temp(total, 0);

    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        uint8_t* tmpRow = temp.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        SlidingMax1D(srcRow, tmpRow, m_width, 1, radiusPx);
    }
    for (int32_t x = 0; x < m_width; ++x) {
        SlidingMax1D(temp.data() + x, m_alpha.data() + x, m_height, m_width, radiusPx);
    }
    RecomputeBounds();
}

void SelectionMask::Contract(int32_t radiusPx) {
    if (!m_hasSelection || radiusPx <= 0 || m_width <= 0 || m_height <= 0) {
        return;
    }
    const size_t total = m_alpha.size();
    std::vector<uint8_t> temp(total, 0);

    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        uint8_t* tmpRow = temp.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        SlidingMin1D(srcRow, tmpRow, m_width, 1, radiusPx);
    }
    for (int32_t x = 0; x < m_width; ++x) {
        SlidingMin1D(temp.data() + x, m_alpha.data() + x, m_height, m_width, radiusPx);
    }
    RecomputeBounds();
}

void SelectionMask::Feather(float radiusPx) {
    if (!m_hasSelection || radiusPx <= 0.0f || m_width <= 0 || m_height <= 0) {
        return;
    }
    const float clampedRadius = (std::min)(10.0f, (std::max)(0.0f, radiusPx));
    if (clampedRadius <= 0.0f) {
        return;
    }

    const size_t total = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
    std::vector<float> bufA(total);
    std::vector<float> bufB(total);
    for (size_t i = 0; i < total; ++i) {
        bufA[i] = static_cast<float>(m_alpha[i]);
    }

    int32_t radii[3] = {1, 1, 1};
    if (clampedRadius >= 0.85f) {
        constexpr int32_t kPasses = 3;
        const float wIdeal = std::sqrt((12.0f * clampedRadius * clampedRadius) / static_cast<float>(kPasses) + 1.0f);
        int32_t wl = static_cast<int32_t>(std::floor(wIdeal));
        if (wl % 2 == 0) {
            --wl;
        }
        wl = (std::max)(1, wl);
        const int32_t wu = wl + 2;
        const float mIdeal = (12.0f * clampedRadius * clampedRadius -
                              static_cast<float>(kPasses * wl * wl) -
                              static_cast<float>(4 * kPasses * wl) -
                              static_cast<float>(3 * kPasses)) /
                             static_cast<float>(-4 * wl - 4);
        const int32_t m = (std::max)(0, (std::min)(kPasses, static_cast<int32_t>(std::lround(mIdeal))));
        for (int32_t i = 0; i < kPasses; ++i) {
            const int32_t w = (i < m) ? wl : wu;
            radii[i] = (w - 1) / 2;
        }
    } else {
        // Gentle 1-pass 3x3 blur blended with original for sub-pixel feather
        BoxBlurHorizontal(bufA.data(), bufB.data(), m_width, m_height, 1);
        BoxBlurVertical(bufB.data(), bufA.data(), m_width, m_height, 1);
        for (size_t i = 0; i < total; ++i) {
            const float orig = static_cast<float>(m_alpha[i]);
            const float v = orig * (1.0f - clampedRadius) + bufA[i] * clampedRadius;
            const int32_t iv = static_cast<int32_t>(v + 0.5f);
            m_alpha[i] = static_cast<uint8_t>((std::max)(0, (std::min)(255, iv)));
        }
        RecomputeBounds();
        return;
    }

    for (int32_t pass = 0; pass < 3; ++pass) {
        BoxBlurHorizontal(bufA.data(), bufB.data(), m_width, m_height, radii[pass]);
        BoxBlurVertical(bufB.data(), bufA.data(), m_width, m_height, radii[pass]);
    }

    for (size_t i = 0; i < total; ++i) {
        const int32_t iv = static_cast<int32_t>(bufA[i] + 0.5f);
        m_alpha[i] = static_cast<uint8_t>((std::max)(0, (std::min)(255, iv)));
    }
    RecomputeBounds();
}

void SelectionMask::RecomputeBounds() {
    if (m_width <= 0 || m_height <= 0 || m_alpha.empty()) {
        m_bounds = RectI{};
        m_hasSelection = false;
        return;
    }

    int32_t minX = m_width;
    int32_t minY = m_height;
    int32_t maxX = -1;
    int32_t maxY = -1;

    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* row = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        for (int32_t x = 0; x < m_width; ++x) {
            if (row[x] > 0) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }

    if (maxX < minX || maxY < minY) {
        m_bounds = RectI{};
        m_hasSelection = false;
    } else {
        m_bounds = RectI{minX, minY, maxX - minX + 1, maxY - minY + 1};
        m_hasSelection = true;
    }
}

std::vector<SelectionMask::EdgeSegment> SelectionMask::ExtractBoundarySegments() const {
    std::vector<EdgeSegment> segments;
    if (!m_hasSelection || m_width <= 0 || m_height <= 0) {
        return segments;
    }

    const int32_t xMin = (std::max)(0, m_bounds.x);
    const int32_t xMax = (std::min)(m_width, m_bounds.Right());
    const int32_t yMin = (std::max)(0, m_bounds.y);
    const int32_t yMax = (std::min)(m_height, m_bounds.Bottom());

    auto isInside = [this](int32_t x, int32_t y) noexcept -> bool {
        if (x < 0 || x >= m_width || y < 0 || y >= m_height) {
            return false;
        }
        return m_alpha[static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)] >= 128;
    };

    // Horizontal edges along grid line y in [yMin, yMax]
    for (int32_t y = yMin; y <= yMax; ++y) {
        int32_t runDir = 0; // +1: inside below, -1: inside above, 0: none
        int32_t runStart = 0;
        for (int32_t x = xMin; x < xMax; ++x) {
            const bool above = isInside(x, y - 1);
            const bool below = isInside(x, y);
            const int32_t dir = (above == below) ? 0 : (below ? 1 : -1);
            if (dir != runDir) {
                if (runDir != 0) {
                    segments.push_back(EdgeSegment{runStart, y, x, y});
                }
                runDir = dir;
                runStart = x;
            }
        }
        if (runDir != 0) {
            segments.push_back(EdgeSegment{runStart, y, xMax, y});
        }
    }

    // Vertical edges along grid line x in [xMin, xMax]
    for (int32_t x = xMin; x <= xMax; ++x) {
        int32_t runDir = 0; // +1: inside right, -1: inside left, 0: none
        int32_t runStart = 0;
        for (int32_t y = yMin; y < yMax; ++y) {
            const bool left = isInside(x - 1, y);
            const bool right = isInside(x, y);
            const int32_t dir = (left == right) ? 0 : (right ? 1 : -1);
            if (dir != runDir) {
                if (runDir != 0) {
                    segments.push_back(EdgeSegment{x, runStart, x, y});
                }
                runDir = dir;
                runStart = y;
            }
        }
        if (runDir != 0) {
            segments.push_back(EdgeSegment{x, runStart, x, yMax});
        }
    }

    return segments;
}

SelectionMask SelectionMask::Crop(RectI region) const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    const RectI clipped = region.Intersect(RectI{0, 0, m_width, m_height});
    if (clipped.IsEmpty()) {
        return SelectionMask{};
    }
    SelectionMask out(clipped.w, clipped.h);
    for (int32_t y = 0; y < clipped.h; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(clipped.y + y) * static_cast<size_t>(m_width) + clipped.x;
        uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(clipped.w);
        std::copy(srcRow, srcRow + clipped.w, dstRow);
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::ResizeCopy(int32_t newW, int32_t newH) const {
    if (newW <= 0 || newH <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(newW, newH);
    if (m_width <= 0 || m_height <= 0 || !m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < newH; ++y) {
        int32_t sy = static_cast<int32_t>((static_cast<int64_t>(y) * 2 + 1) * m_height / (static_cast<int64_t>(newH) * 2));
        sy = (std::min)(m_height - 1, (std::max)(0, sy));
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(sy) * static_cast<size_t>(m_width);
        uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(newW);
        for (int32_t x = 0; x < newW; ++x) {
            int32_t sx = static_cast<int32_t>((static_cast<int64_t>(x) * 2 + 1) * m_width / (static_cast<int64_t>(newW) * 2));
            sx = (std::min)(m_width - 1, (std::max)(0, sx));
            dstRow[x] = srcRow[sx];
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::ShiftCanvas(int32_t newW, int32_t newH, int32_t offsetX, int32_t offsetY) const {
    if (newW <= 0 || newH <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(newW, newH);
    if (m_width <= 0 || m_height <= 0 || !m_hasSelection) {
        return out;
    }
    const RectI dstRect = RectI{offsetX, offsetY, m_width, m_height}.Intersect(RectI{0, 0, newW, newH});
    if (!dstRect.IsEmpty()) {
        const int32_t srcStartX = dstRect.x - offsetX;
        const int32_t srcStartY = dstRect.y - offsetY;
        for (int32_t dy = 0; dy < dstRect.h; ++dy) {
            const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(srcStartY + dy) * static_cast<size_t>(m_width) + srcStartX;
            uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(dstRect.y + dy) * static_cast<size_t>(newW) + dstRect.x;
            std::copy(srcRow, srcRow + dstRect.w, dstRow);
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::Rotate90CW() const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(m_height, m_width);
    if (!m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const int32_t dstX = m_height - 1 - y;
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        for (int32_t x = 0; x < m_width; ++x) {
            out.m_alpha[static_cast<size_t>(x) * static_cast<size_t>(m_height) + static_cast<size_t>(dstX)] = srcRow[x];
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::Rotate90CCW() const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(m_height, m_width);
    if (!m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        for (int32_t x = 0; x < m_width; ++x) {
            const int32_t dstY = m_width - 1 - x;
            out.m_alpha[static_cast<size_t>(dstY) * static_cast<size_t>(m_height) + static_cast<size_t>(y)] = srcRow[x];
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::Rotate180() const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(m_width, m_height);
    if (!m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(m_height - 1 - y) * static_cast<size_t>(m_width);
        for (int32_t x = 0; x < m_width; ++x) {
            dstRow[m_width - 1 - x] = srcRow[x];
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::FlipHorizontal() const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(m_width, m_height);
    if (!m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        for (int32_t x = 0; x < m_width; ++x) {
            dstRow[m_width - 1 - x] = srcRow[x];
        }
    }
    out.RecomputeBounds();
    return out;
}

SelectionMask SelectionMask::FlipVertical() const {
    if (m_width <= 0 || m_height <= 0) {
        return SelectionMask{};
    }
    SelectionMask out(m_width, m_height);
    if (!m_hasSelection) {
        return out;
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* srcRow = m_alpha.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width);
        uint8_t* dstRow = out.m_alpha.data() + static_cast<size_t>(m_height - 1 - y) * static_cast<size_t>(m_width);
        std::copy(srcRow, srcRow + m_width, dstRow);
    }
    out.RecomputeBounds();
    return out;
}

} // namespace mypaint::core
