#include "PixelBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace mypaint::core {

namespace {

inline uint8_t ClampToByte(float v) noexcept {
    if (v <= 0.0f) {
        return 0;
    }
    if (v >= 255.0f) {
        return 255;
    }
    return static_cast<uint8_t>(v + 0.5f);
}

inline float ApplyBlendChannel(float d, float s, BlendMode mode) noexcept {
    switch (mode) {
    case BlendMode::Normal:
        return s;
    case BlendMode::Multiply:
        return d * s;
    case BlendMode::Screen:
        return d + s - d * s;
    case BlendMode::Overlay:
        return (d < 0.5f) ? (2.0f * d * s) : (1.0f - 2.0f * (1.0f - d) * (1.0f - s));
    }
    return s;
}

inline ColorBGRA CompositeStraightPixel(ColorBGRA dst, ColorBGRA src, float opacity, BlendMode mode) noexcept {
    if (opacity <= 0.0f || src.a == 0) {
        return dst;
    }
    const float clampedOp = (opacity > 1.0f) ? 1.0f : opacity;
    if (mode == BlendMode::Normal) {
        if (src.a == 255 && clampedOp >= 1.0f) {
            return src;
        }
        if (dst.a == 0) {
            const uint8_t outA = (clampedOp >= 1.0f)
                ? src.a
                : ClampToByte(static_cast<float>(src.a) * clampedOp);
            return (outA == 0) ? ColorBGRA{0, 0, 0, 0} : ColorBGRA{src.b, src.g, src.r, outA};
        }
        if (dst.a == 255) {
            const float as = (static_cast<float>(src.a) * (1.0f / 255.0f)) * clampedOp;
            const float invAs = 1.0f - as;
            return ColorBGRA{
                ClampToByte(static_cast<float>(src.b) * as + static_cast<float>(dst.b) * invAs),
                ClampToByte(static_cast<float>(src.g) * as + static_cast<float>(dst.g) * invAs),
                ClampToByte(static_cast<float>(src.r) * as + static_cast<float>(dst.r) * invAs),
                255
            };
        }
    }

    const float as = (static_cast<float>(src.a) / 255.0f) * clampedOp;
    const float ad = static_cast<float>(dst.a) / 255.0f;
    const float ao = as + ad * (1.0f - as);
    if (ao <= 0.0f) {
        return ColorBGRA{0, 0, 0, 0};
    }

    const float sr = static_cast<float>(src.r) / 255.0f;
    const float sg = static_cast<float>(src.g) / 255.0f;
    const float sb = static_cast<float>(src.b) / 255.0f;

    const float dr = static_cast<float>(dst.r) / 255.0f;
    const float dg = static_cast<float>(dst.g) / 255.0f;
    const float db = static_cast<float>(dst.b) / 255.0f;

    float br = sr;
    float bg = sg;
    float bb = sb;
    if (mode != BlendMode::Normal && dst.a > 0) {
        br = (1.0f - ad) * sr + ad * ApplyBlendChannel(dr, sr, mode);
        bg = (1.0f - ad) * sg + ad * ApplyBlendChannel(dg, sg, mode);
        bb = (1.0f - ad) * sb + ad * ApplyBlendChannel(db, sb, mode);
    }

    const float invAo = 1.0f / ao;
    const float dstFactor = ad * (1.0f - as);
    const float outR = (br * as + dr * dstFactor) * invAo;
    const float outG = (bg * as + dg * dstFactor) * invAo;
    const float outB = (bb * as + db * dstFactor) * invAo;

    return ColorBGRA{
        ClampToByte(outB * 255.0f),
        ClampToByte(outG * 255.0f),
        ClampToByte(outR * 255.0f),
        ClampToByte(ao * 255.0f)
    };
}

} // namespace

PixelBuffer::PixelBuffer(int32_t width, int32_t height, ColorBGRA fill) {
    Create(width, height, fill);
}

bool PixelBuffer::Create(int32_t width, int32_t height, ColorBGRA fill) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    const uint64_t stride64 = static_cast<uint64_t>(width) * 4ULL;
    if (stride64 > static_cast<uint64_t>((std::numeric_limits<int32_t>::max)())) {
        return false;
    }
    const uint64_t total64 = stride64 * static_cast<uint64_t>(height);
    if (total64 > static_cast<uint64_t>((std::numeric_limits<size_t>::max)())) {
        return false;
    }

    try {
        m_data.resize(static_cast<size_t>(total64));
    } catch (...) {
        m_width = 0;
        m_height = 0;
        m_stride = 0;
        m_data.clear();
        m_dirtyRect = RectI{};
        return false;
    }

    m_width = width;
    m_height = height;
    m_stride = static_cast<int32_t>(stride64);
    Clear(fill);
    return true;
}

void PixelBuffer::Clear(ColorBGRA fill) {
    if (!IsValid()) {
        return;
    }
    if (fill.b == fill.g && fill.g == fill.r && fill.r == fill.a) {
        std::memset(m_data.data(), fill.b, m_data.size());
    } else {
        const size_t pixelCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
        uint8_t* p = m_data.data();
        for (size_t i = 0; i < pixelCount; ++i) {
            p[0] = fill.b;
            p[1] = fill.g;
            p[2] = fill.r;
            p[3] = fill.a;
            p += 4;
        }
    }
    m_dirtyRect = RectI{0, 0, m_width, m_height};
}

ColorBGRA PixelBuffer::GetPixel(int32_t x, int32_t y) const noexcept {
    if (!InBounds(x, y) || !IsValid()) {
        return ColorBGRA{0, 0, 0, 0};
    }
    const uint8_t* p = RowPtr(y) + static_cast<size_t>(x) * 4;
    return ColorBGRA{p[0], p[1], p[2], p[3]};
}

void PixelBuffer::SetPixel(int32_t x, int32_t y, ColorBGRA c) noexcept {
    if (!InBounds(x, y) || !IsValid()) {
        return;
    }
    uint8_t* p = RowPtr(y) + static_cast<size_t>(x) * 4;
    p[0] = c.b;
    p[1] = c.g;
    p[2] = c.r;
    p[3] = c.a;
    MarkDirty(RectI{x, y, 1, 1});
}

void PixelBuffer::BlendPixel(int32_t x, int32_t y, ColorBGRA src, float opacity, BlendMode mode) noexcept {
    if (!InBounds(x, y) || !IsValid() || opacity <= 0.0f || src.a == 0) {
        return;
    }
    uint8_t* p = RowPtr(y) + static_cast<size_t>(x) * 4;
    const ColorBGRA dst{p[0], p[1], p[2], p[3]};
    const ColorBGRA out = CompositeStraightPixel(dst, src, opacity, mode);
    p[0] = out.b;
    p[1] = out.g;
    p[2] = out.r;
    p[3] = out.a;
    MarkDirty(RectI{x, y, 1, 1});
}

void PixelBuffer::BlendOver(
    const PixelBuffer& src,
    int32_t dstX,
    int32_t dstY,
    float opacity,
    BlendMode mode,
    const RectI* srcClip) {
    if (!IsValid() || !src.IsValid() || opacity <= 0.0f) {
        return;
    }

    RectI clip = srcClip ? *srcClip : RectI{0, 0, src.Width(), src.Height()};
    RectI srcRect = clip.Intersect(RectI{0, 0, src.Width(), src.Height()});
    if (srcRect.IsEmpty()) {
        return;
    }

    dstX += (srcRect.x - clip.x);
    dstY += (srcRect.y - clip.y);

    RectI dstBounds{0, 0, m_width, m_height};
    RectI dstRect = RectI{dstX, dstY, srcRect.w, srcRect.h}.Intersect(dstBounds);
    if (dstRect.IsEmpty()) {
        return;
    }

    const int32_t srcStartX = srcRect.x + (dstRect.x - dstX);
    const int32_t srcStartY = srcRect.y + (dstRect.y - dstY);
    const float clampedOp = (opacity > 1.0f) ? 1.0f : opacity;

    if (mode == BlendMode::Normal) {
        if (clampedOp >= 1.0f) {
            for (int32_t dy = 0; dy < dstRect.h; ++dy) {
                const uint8_t* sRow = src.RowPtr(srcStartY + dy) + static_cast<size_t>(srcStartX) * 4;
                uint8_t* dRow = RowPtr(dstRect.y + dy) + static_cast<size_t>(dstRect.x) * 4;
                for (int32_t dx = 0; dx < dstRect.w; ++dx) {
                    const uint8_t sa = sRow[3];
                    if (sa == 255) {
                        dRow[0] = sRow[0];
                        dRow[1] = sRow[1];
                        dRow[2] = sRow[2];
                        dRow[3] = 255;
                    } else if (sa != 0) {
                        const uint8_t da = dRow[3];
                        if (da == 0) {
                            dRow[0] = sRow[0];
                            dRow[1] = sRow[1];
                            dRow[2] = sRow[2];
                            dRow[3] = sa;
                        } else if (da == 255) {
                            const float as = static_cast<float>(sa) * (1.0f / 255.0f);
                            const float invAs = 1.0f - as;
                            dRow[0] = ClampToByte(static_cast<float>(sRow[0]) * as + static_cast<float>(dRow[0]) * invAs);
                            dRow[1] = ClampToByte(static_cast<float>(sRow[1]) * as + static_cast<float>(dRow[1]) * invAs);
                            dRow[2] = ClampToByte(static_cast<float>(sRow[2]) * as + static_cast<float>(dRow[2]) * invAs);
                        } else {
                            const float as = static_cast<float>(sa) * (1.0f / 255.0f);
                            const float ad = static_cast<float>(da) * (1.0f / 255.0f);
                            const float dstFactor = ad * (1.0f - as);
                            const float ao = as + dstFactor;
                            const float invAo = 1.0f / ao;
                            dRow[0] = ClampToByte((static_cast<float>(sRow[0]) * as + static_cast<float>(dRow[0]) * dstFactor) * invAo);
                            dRow[1] = ClampToByte((static_cast<float>(sRow[1]) * as + static_cast<float>(dRow[1]) * dstFactor) * invAo);
                            dRow[2] = ClampToByte((static_cast<float>(sRow[2]) * as + static_cast<float>(dRow[2]) * dstFactor) * invAo);
                            dRow[3] = ClampToByte(ao * 255.0f);
                        }
                    }
                    sRow += 4;
                    dRow += 4;
                }
            }
        } else {
            for (int32_t dy = 0; dy < dstRect.h; ++dy) {
                const uint8_t* sRow = src.RowPtr(srcStartY + dy) + static_cast<size_t>(srcStartX) * 4;
                uint8_t* dRow = RowPtr(dstRect.y + dy) + static_cast<size_t>(dstRect.x) * 4;
                for (int32_t dx = 0; dx < dstRect.w; ++dx) {
                    const uint8_t sa = sRow[3];
                    if (sa != 0) {
                        const uint8_t da = dRow[3];
                        if (da == 0) {
                            const uint8_t outA = ClampToByte(static_cast<float>(sa) * clampedOp);
                            if (outA != 0) {
                                dRow[0] = sRow[0];
                                dRow[1] = sRow[1];
                                dRow[2] = sRow[2];
                                dRow[3] = outA;
                            }
                        } else if (da == 255) {
                            const float as = static_cast<float>(sa) * (1.0f / 255.0f) * clampedOp;
                            const float invAs = 1.0f - as;
                            dRow[0] = ClampToByte(static_cast<float>(sRow[0]) * as + static_cast<float>(dRow[0]) * invAs);
                            dRow[1] = ClampToByte(static_cast<float>(sRow[1]) * as + static_cast<float>(dRow[1]) * invAs);
                            dRow[2] = ClampToByte(static_cast<float>(sRow[2]) * as + static_cast<float>(dRow[2]) * invAs);
                        } else {
                            const ColorBGRA sp{sRow[0], sRow[1], sRow[2], sa};
                            const ColorBGRA dp{dRow[0], dRow[1], dRow[2], da};
                            const ColorBGRA out = CompositeStraightPixel(dp, sp, clampedOp, BlendMode::Normal);
                            dRow[0] = out.b;
                            dRow[1] = out.g;
                            dRow[2] = out.r;
                            dRow[3] = out.a;
                        }
                    }
                    sRow += 4;
                    dRow += 4;
                }
            }
        }
    } else {
        for (int32_t dy = 0; dy < dstRect.h; ++dy) {
            const uint8_t* sRow = src.RowPtr(srcStartY + dy) + static_cast<size_t>(srcStartX) * 4;
            uint8_t* dRow = RowPtr(dstRect.y + dy) + static_cast<size_t>(dstRect.x) * 4;
            for (int32_t dx = 0; dx < dstRect.w; ++dx) {
                const uint8_t sa = sRow[3];
                if (sa != 0) {
                    const ColorBGRA sp{sRow[0], sRow[1], sRow[2], sa};
                    const ColorBGRA dp{dRow[0], dRow[1], dRow[2], dRow[3]};
                    const ColorBGRA out = CompositeStraightPixel(dp, sp, clampedOp, mode);
                    dRow[0] = out.b;
                    dRow[1] = out.g;
                    dRow[2] = out.r;
                    dRow[3] = out.a;
                }
                sRow += 4;
                dRow += 4;
            }
        }
    }

    MarkDirty(dstRect);
}

void PixelBuffer::ConvertToPremultiplied(RectI region, uint8_t* dst, int32_t dstStride) const {
    if (!IsValid() || !dst || dstStride <= 0) {
        return;
    }
    const RectI r = region.Intersect(RectI{0, 0, m_width, m_height});
    if (r.IsEmpty() || dstStride < r.w * 4) {
        return;
    }

    for (int32_t dy = 0; dy < r.h; ++dy) {
        const uint8_t* sRow = RowPtr(r.y + dy) + static_cast<size_t>(r.x) * 4;
        uint8_t* dRow = dst + static_cast<size_t>(dy) * static_cast<size_t>(dstStride);
        for (int32_t dx = 0; dx < r.w; ++dx) {
            const uint32_t a = sRow[3];
            if (a == 255) {
                dRow[0] = sRow[0];
                dRow[1] = sRow[1];
                dRow[2] = sRow[2];
                dRow[3] = 255;
            } else if (a == 0) {
                dRow[0] = 0;
                dRow[1] = 0;
                dRow[2] = 0;
                dRow[3] = 0;
            } else {
                dRow[0] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[0]) * a + 127U) / 255U);
                dRow[1] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[1]) * a + 127U) / 255U);
                dRow[2] = static_cast<uint8_t>((static_cast<uint32_t>(sRow[2]) * a + 127U) / 255U);
                dRow[3] = static_cast<uint8_t>(a);
            }
            sRow += 4;
            dRow += 4;
        }
    }
}

void PixelBuffer::PremultipliedToStraight(const uint8_t* src, int32_t srcStride, PixelBuffer& dst) {
    if (!src || !dst.IsValid() || srcStride < dst.Width() * 4) {
        return;
    }
    const int32_t w = dst.Width();
    const int32_t h = dst.Height();
    for (int32_t y = 0; y < h; ++y) {
        const uint8_t* sRow = src + static_cast<size_t>(y) * static_cast<size_t>(srcStride);
        uint8_t* dRow = dst.RowPtr(y);
        for (int32_t x = 0; x < w; ++x) {
            const uint32_t a = sRow[3];
            if (a == 0) {
                dRow[0] = 0;
                dRow[1] = 0;
                dRow[2] = 0;
                dRow[3] = 0;
            } else if (a == 255) {
                dRow[0] = sRow[0];
                dRow[1] = sRow[1];
                dRow[2] = sRow[2];
                dRow[3] = 255;
            } else {
                const uint32_t halfA = a / 2U;
                dRow[0] = static_cast<uint8_t>((std::min)(255U, (static_cast<uint32_t>(sRow[0]) * 255U + halfA) / a));
                dRow[1] = static_cast<uint8_t>((std::min)(255U, (static_cast<uint32_t>(sRow[1]) * 255U + halfA) / a));
                dRow[2] = static_cast<uint8_t>((std::min)(255U, (static_cast<uint32_t>(sRow[2]) * 255U + halfA) / a));
                dRow[3] = static_cast<uint8_t>(a);
            }
            sRow += 4;
            dRow += 4;
        }
    }
    dst.MarkDirty(RectI{0, 0, w, h});
}

PixelBuffer PixelBuffer::CopyRegion(RectI region) const {
    if (region.IsEmpty()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(region.w, region.h, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    if (!IsValid()) {
        out.ClearDirty();
        return out;
    }

    const RectI srcRect = region.Intersect(RectI{0, 0, m_width, m_height});
    if (!srcRect.IsEmpty()) {
        const int32_t dstOffX = srcRect.x - region.x;
        const int32_t dstOffY = srcRect.y - region.y;
        const size_t copyBytes = static_cast<size_t>(srcRect.w) * 4;
        for (int32_t dy = 0; dy < srcRect.h; ++dy) {
            const uint8_t* sRow = RowPtr(srcRect.y + dy) + static_cast<size_t>(srcRect.x) * 4;
            uint8_t* dRow = out.RowPtr(dstOffY + dy) + static_cast<size_t>(dstOffX) * 4;
            std::memcpy(dRow, sRow, copyBytes);
        }
    }
    out.ClearDirty();
    return out;
}

void PixelBuffer::PasteRegion(
    const PixelBuffer& src,
    int32_t dstX,
    int32_t dstY,
    const uint8_t* alphaMask,
    int32_t maskW,
    int32_t maskH) {
    if (!IsValid() || !src.IsValid()) {
        return;
    }
    const RectI dstRect = RectI{dstX, dstY, src.Width(), src.Height()}.Intersect(RectI{0, 0, m_width, m_height});
    if (dstRect.IsEmpty()) {
        return;
    }

    const int32_t srcStartX = dstRect.x - dstX;
    const int32_t srcStartY = dstRect.y - dstY;

    if (!alphaMask) {
        const size_t copyBytes = static_cast<size_t>(dstRect.w) * 4;
        for (int32_t dy = 0; dy < dstRect.h; ++dy) {
            const uint8_t* sRow = src.RowPtr(srcStartY + dy) + static_cast<size_t>(srcStartX) * 4;
            uint8_t* dRow = RowPtr(dstRect.y + dy) + static_cast<size_t>(dstRect.x) * 4;
            std::memcpy(dRow, sRow, copyBytes);
        }
    } else {
        if (maskW <= 0 || maskH <= 0) {
            return;
        }
        for (int32_t dy = 0; dy < dstRect.h; ++dy) {
            const int32_t sy = srcStartY + dy;
            if (sy < 0 || sy >= maskH) {
                continue;
            }
            const uint8_t* sRow = src.RowPtr(sy) + static_cast<size_t>(srcStartX) * 4;
            const uint8_t* mRow = alphaMask + static_cast<size_t>(sy) * static_cast<size_t>(maskW);
            uint8_t* dRow = RowPtr(dstRect.y + dy) + static_cast<size_t>(dstRect.x) * 4;
            for (int32_t dx = 0; dx < dstRect.w; ++dx) {
                const int32_t sx = srcStartX + dx;
                if (sx >= 0 && sx < maskW) {
                    const uint8_t m = mRow[sx];
                    if (m == 255) {
                        dRow[0] = sRow[0];
                        dRow[1] = sRow[1];
                        dRow[2] = sRow[2];
                        dRow[3] = sRow[3];
                    } else if (m > 0) {
                        const float t = static_cast<float>(m) / 255.0f;
                        const float invT = 1.0f - t;
                        dRow[0] = ClampToByte(static_cast<float>(dRow[0]) * invT + static_cast<float>(sRow[0]) * t);
                        dRow[1] = ClampToByte(static_cast<float>(dRow[1]) * invT + static_cast<float>(sRow[1]) * t);
                        dRow[2] = ClampToByte(static_cast<float>(dRow[2]) * invT + static_cast<float>(sRow[2]) * t);
                        dRow[3] = ClampToByte(static_cast<float>(dRow[3]) * invT + static_cast<float>(sRow[3]) * t);
                    }
                }
                sRow += 4;
                dRow += 4;
            }
        }
    }

    MarkDirty(dstRect);
}

PixelBuffer PixelBuffer::Crop(RectI region) const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    const RectI clipped = region.Intersect(RectI{0, 0, m_width, m_height});
    if (clipped.IsEmpty()) {
        return PixelBuffer{};
    }
    return CopyRegion(clipped);
}

PixelBuffer PixelBuffer::Resize(int32_t newW, int32_t newH, ResizeInterpolation interp) const {
    if (!IsValid() || newW <= 0 || newH <= 0) {
        return PixelBuffer{};
    }
    if (newW == m_width && newH == m_height) {
        PixelBuffer copy = *this;
        copy.ClearDirty();
        return copy;
    }

    PixelBuffer out;
    if (!out.Create(newW, newH, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }

    if (interp == ResizeInterpolation::Nearest) {
        for (int32_t y = 0; y < newH; ++y) {
            int32_t sy = static_cast<int32_t>((static_cast<int64_t>(y) * 2 + 1) * m_height / (static_cast<int64_t>(newH) * 2));
            sy = (std::min)(m_height - 1, (std::max)(0, sy));
            const uint8_t* sRow = RowPtr(sy);
            uint8_t* dRow = out.RowPtr(y);
            for (int32_t x = 0; x < newW; ++x) {
                int32_t sx = static_cast<int32_t>((static_cast<int64_t>(x) * 2 + 1) * m_width / (static_cast<int64_t>(newW) * 2));
                sx = (std::min)(m_width - 1, (std::max)(0, sx));
                const uint8_t* sp = sRow + static_cast<size_t>(sx) * 4;
                dRow[0] = sp[0];
                dRow[1] = sp[1];
                dRow[2] = sp[2];
                dRow[3] = sp[3];
                dRow += 4;
            }
        }
    } else {
        const float scaleX = static_cast<float>(m_width) / static_cast<float>(newW);
        const float scaleY = static_cast<float>(m_height) / static_cast<float>(newH);
        for (int32_t y = 0; y < newH; ++y) {
            float fy = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
            fy = (std::max)(0.0f, (std::min)(static_cast<float>(m_height - 1), fy));
            const int32_t y0 = static_cast<int32_t>(std::floor(fy));
            const int32_t y1 = (std::min)(m_height - 1, y0 + 1);
            const float ty = fy - static_cast<float>(y0);
            const float ity = 1.0f - ty;

            const uint8_t* row0 = RowPtr(y0);
            const uint8_t* row1 = RowPtr(y1);
            uint8_t* dRow = out.RowPtr(y);

            for (int32_t x = 0; x < newW; ++x) {
                float fx = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
                fx = (std::max)(0.0f, (std::min)(static_cast<float>(m_width - 1), fx));
                const int32_t x0 = static_cast<int32_t>(std::floor(fx));
                const int32_t x1 = (std::min)(m_width - 1, x0 + 1);
                const float tx = fx - static_cast<float>(x0);
                const float itx = 1.0f - tx;

                const uint8_t* p00 = row0 + static_cast<size_t>(x0) * 4;
                const uint8_t* p10 = row0 + static_cast<size_t>(x1) * 4;
                const uint8_t* p01 = row1 + static_cast<size_t>(x0) * 4;
                const uint8_t* p11 = row1 + static_cast<size_t>(x1) * 4;

                const float w00 = itx * ity;
                const float w10 = tx * ity;
                const float w01 = itx * ty;
                const float w11 = tx * ty;

                const float a00 = static_cast<float>(p00[3]);
                const float a10 = static_cast<float>(p10[3]);
                const float a01 = static_cast<float>(p01[3]);
                const float a11 = static_cast<float>(p11[3]);

                const float wa00 = w00 * a00;
                const float wa10 = w10 * a10;
                const float wa01 = w01 * a01;
                const float wa11 = w11 * a11;
                const float sumA = wa00 + wa10 + wa01 + wa11;

                if (sumA <= 1e-5f) {
                    dRow[0] = 0;
                    dRow[1] = 0;
                    dRow[2] = 0;
                    dRow[3] = 0;
                } else {
                    const float invSumA = 1.0f / sumA;
                    const float b = (wa00 * p00[0] + wa10 * p10[0] + wa01 * p01[0] + wa11 * p11[0]) * invSumA;
                    const float g = (wa00 * p00[1] + wa10 * p10[1] + wa01 * p01[1] + wa11 * p11[1]) * invSumA;
                    const float r = (wa00 * p00[2] + wa10 * p10[2] + wa01 * p01[2] + wa11 * p11[2]) * invSumA;
                    dRow[0] = ClampToByte(b);
                    dRow[1] = ClampToByte(g);
                    dRow[2] = ClampToByte(r);
                    dRow[3] = ClampToByte(sumA);
                }
                dRow += 4;
            }
        }
    }

    out.ClearDirty();
    return out;
}

PixelBuffer PixelBuffer::Rotate90CW() const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(m_height, m_width, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* sRow = RowPtr(y);
        const int32_t dstX = m_height - 1 - y;
        for (int32_t x = 0; x < m_width; ++x) {
            uint8_t* dp = out.RowPtr(x) + static_cast<size_t>(dstX) * 4;
            const uint8_t* sp = sRow + static_cast<size_t>(x) * 4;
            dp[0] = sp[0];
            dp[1] = sp[1];
            dp[2] = sp[2];
            dp[3] = sp[3];
        }
    }
    out.ClearDirty();
    return out;
}

PixelBuffer PixelBuffer::Rotate90CCW() const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(m_height, m_width, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* sRow = RowPtr(y);
        for (int32_t x = 0; x < m_width; ++x) {
            const int32_t dstY = m_width - 1 - x;
            uint8_t* dp = out.RowPtr(dstY) + static_cast<size_t>(y) * 4;
            const uint8_t* sp = sRow + static_cast<size_t>(x) * 4;
            dp[0] = sp[0];
            dp[1] = sp[1];
            dp[2] = sp[2];
            dp[3] = sp[3];
        }
    }
    out.ClearDirty();
    return out;
}

PixelBuffer PixelBuffer::Rotate180() const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(m_width, m_height, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* sRow = RowPtr(y);
        uint8_t* dRow = out.RowPtr(m_height - 1 - y);
        for (int32_t x = 0; x < m_width; ++x) {
            const uint8_t* sp = sRow + static_cast<size_t>(x) * 4;
            uint8_t* dp = dRow + static_cast<size_t>(m_width - 1 - x) * 4;
            dp[0] = sp[0];
            dp[1] = sp[1];
            dp[2] = sp[2];
            dp[3] = sp[3];
        }
    }
    out.ClearDirty();
    return out;
}

PixelBuffer PixelBuffer::FlipHorizontal() const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(m_width, m_height, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    for (int32_t y = 0; y < m_height; ++y) {
        const uint8_t* sRow = RowPtr(y);
        uint8_t* dRow = out.RowPtr(y);
        for (int32_t x = 0; x < m_width; ++x) {
            const uint8_t* sp = sRow + static_cast<size_t>(x) * 4;
            uint8_t* dp = dRow + static_cast<size_t>(m_width - 1 - x) * 4;
            dp[0] = sp[0];
            dp[1] = sp[1];
            dp[2] = sp[2];
            dp[3] = sp[3];
        }
    }
    out.ClearDirty();
    return out;
}

PixelBuffer PixelBuffer::FlipVertical() const {
    if (!IsValid()) {
        return PixelBuffer{};
    }
    PixelBuffer out;
    if (!out.Create(m_width, m_height, ColorBGRA{0, 0, 0, 0})) {
        return PixelBuffer{};
    }
    const size_t rowBytes = static_cast<size_t>(m_stride);
    for (int32_t y = 0; y < m_height; ++y) {
        std::memcpy(out.RowPtr(m_height - 1 - y), RowPtr(y), rowBytes);
    }
    out.ClearDirty();
    return out;
}

void PixelBuffer::MarkDirty(RectI r) noexcept {
    if (!IsValid()) {
        return;
    }
    const RectI clipped = r.Intersect(RectI{0, 0, m_width, m_height});
    if (!clipped.IsEmpty()) {
        m_dirtyRect = m_dirtyRect.Union(clipped);
    }
}

} // namespace mypaint::core
