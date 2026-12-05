#pragma once

#include "Types.h"

#include <cstdint>
#include <vector>

namespace mypaint::core {

class PixelBuffer {
public:
    PixelBuffer() = default;
    PixelBuffer(int32_t width, int32_t height, ColorBGRA fill = {0, 0, 0, 0});

    bool Create(int32_t width, int32_t height, ColorBGRA fill = {0, 0, 0, 0});
    void Clear(ColorBGRA fill = {0, 0, 0, 0});

    int32_t Width() const noexcept { return m_width; }
    int32_t Height() const noexcept { return m_height; }
    int32_t Stride() const noexcept { return m_stride; }

    bool IsValid() const noexcept {
        return m_width > 0 && m_height > 0 &&
               m_stride == m_width * 4 &&
               m_data.size() == static_cast<size_t>(m_stride) * static_cast<size_t>(m_height);
    }

    bool InBounds(int32_t x, int32_t y) const noexcept {
        return x >= 0 && x < m_width && y >= 0 && y < m_height;
    }

    uint8_t* Data() noexcept { return m_data.data(); }
    const uint8_t* Data() const noexcept { return m_data.data(); }

    uint8_t* RowPtr(int32_t y) noexcept {
        return m_data.data() + static_cast<size_t>(y) * static_cast<size_t>(m_stride);
    }
    const uint8_t* RowPtr(int32_t y) const noexcept {
        return m_data.data() + static_cast<size_t>(y) * static_cast<size_t>(m_stride);
    }

    ColorBGRA GetPixel(int32_t x, int32_t y) const noexcept;
    void SetPixel(int32_t x, int32_t y, ColorBGRA c) noexcept;

    void BlendPixel(int32_t x, int32_t y, ColorBGRA src, float opacity = 1.0f, BlendMode mode = BlendMode::Normal) noexcept;
    void BlendOver(
        const PixelBuffer& src,
        int32_t dstX,
        int32_t dstY,
        float opacity = 1.0f,
        BlendMode mode = BlendMode::Normal,
        const RectI* srcClip = nullptr);

    void ConvertToPremultiplied(RectI region, uint8_t* dst, int32_t dstStride) const;
    static void PremultipliedToStraight(const uint8_t* src, int32_t srcStride, PixelBuffer& dst);

    PixelBuffer CopyRegion(RectI region) const;
    void PasteRegion(
        const PixelBuffer& src,
        int32_t dstX,
        int32_t dstY,
        const uint8_t* alphaMask = nullptr,
        int32_t maskW = 0,
        int32_t maskH = 0);

    PixelBuffer Crop(RectI region) const;
    PixelBuffer Resize(int32_t newW, int32_t newH, ResizeInterpolation interp) const;
    PixelBuffer Rotate90CW() const;
    PixelBuffer Rotate90CCW() const;
    PixelBuffer Rotate180() const;
    PixelBuffer FlipHorizontal() const;
    PixelBuffer FlipVertical() const;

    RectI DirtyRect() const noexcept { return m_dirtyRect; }
    void MarkDirty(RectI r) noexcept;
    void ClearDirty() noexcept { m_dirtyRect = RectI{}; }

private:
    int32_t m_width = 0;
    int32_t m_height = 0;
    int32_t m_stride = 0;
    std::vector<uint8_t> m_data;
    RectI m_dirtyRect{};
};

} // namespace mypaint::core
