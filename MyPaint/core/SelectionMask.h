#pragma once

#include "Types.h"

#include <cstdint>
#include <vector>

namespace mypaint::core {

class SelectionMask {
public:
    struct EdgeSegment {
        int32_t x1 = 0;
        int32_t y1 = 0;
        int32_t x2 = 0;
        int32_t y2 = 0;

        bool operator==(const EdgeSegment& o) const noexcept {
            return x1 == o.x1 && y1 == o.y1 && x2 == o.x2 && y2 == o.y2;
        }
    };

    SelectionMask() = default;
    SelectionMask(int32_t w, int32_t h);

    void Resize(int32_t w, int32_t h);
    void Clear();
    void SelectAll();

    int32_t Width() const noexcept { return m_width; }
    int32_t Height() const noexcept { return m_height; }

    bool HasSelection() const noexcept { return m_hasSelection; }
    RectI Bounds() const noexcept { return m_bounds; }
    const std::vector<uint8_t>& Data() const noexcept { return m_alpha; }

    uint8_t GetAlpha(int32_t x, int32_t y) const noexcept;
    void SetAlpha(int32_t x, int32_t y, uint8_t a) noexcept;

    void SetRect(RectI rect, CombineMode mode);
    void SetPolygon(const std::vector<PointF>& points, CombineMode mode);
    void ApplyBuffer(const std::vector<uint8_t>& mask, int32_t w, int32_t h, CombineMode mode);

    void Invert();
    void Expand(int32_t radiusPx);
    void Contract(int32_t radiusPx);
    void Feather(float radiusPx);
    void RecomputeBounds();

    std::vector<EdgeSegment> ExtractBoundarySegments() const;

    SelectionMask Crop(RectI region) const;
    SelectionMask ResizeCopy(int32_t newW, int32_t newH) const;
    SelectionMask ShiftCanvas(int32_t newW, int32_t newH, int32_t offsetX, int32_t offsetY) const;
    SelectionMask Rotate90CW() const;
    SelectionMask Rotate90CCW() const;
    SelectionMask Rotate180() const;
    SelectionMask FlipHorizontal() const;
    SelectionMask FlipVertical() const;

private:
    int32_t m_width = 0;
    int32_t m_height = 0;
    std::vector<uint8_t> m_alpha;
    RectI m_bounds{};
    bool m_hasSelection = false;
};

} // namespace mypaint::core
