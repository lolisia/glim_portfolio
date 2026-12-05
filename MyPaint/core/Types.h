#pragma once

#include <algorithm>
#include <cstdint>

namespace mypaint::core {

struct PointI {
    int32_t x = 0;
    int32_t y = 0;

    bool operator==(const PointI& o) const noexcept {
        return x == o.x && y == o.y;
    }
    bool operator!=(const PointI& o) const noexcept {
        return !(*this == o);
    }
};

struct PointF {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const PointF& o) const noexcept {
        return x == o.x && y == o.y;
    }
    bool operator!=(const PointF& o) const noexcept {
        return !(*this == o);
    }
};

struct RectI {
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 0;
    int32_t h = 0;

    bool IsEmpty() const noexcept { return w <= 0 || h <= 0; }
    int32_t Right() const noexcept { return x + w; }
    int32_t Bottom() const noexcept { return y + h; }

    bool Contains(int32_t px, int32_t py) const noexcept {
        if (IsEmpty()) {
            return false;
        }
        return px >= x && px < Right() && py >= y && py < Bottom();
    }

    RectI Intersect(const RectI& other) const noexcept {
        if (IsEmpty() || other.IsEmpty()) {
            return RectI{};
        }
        const int32_t ix = (std::max)(x, other.x);
        const int32_t iy = (std::max)(y, other.y);
        const int32_t ir = (std::min)(Right(), other.Right());
        const int32_t ib = (std::min)(Bottom(), other.Bottom());
        if (ir <= ix || ib <= iy) {
            return RectI{};
        }
        return RectI{ix, iy, ir - ix, ib - iy};
    }

    RectI Union(const RectI& other) const noexcept {
        if (IsEmpty()) {
            return other;
        }
        if (other.IsEmpty()) {
            return *this;
        }
        const int32_t ux = (std::min)(x, other.x);
        const int32_t uy = (std::min)(y, other.y);
        const int32_t ur = (std::max)(Right(), other.Right());
        const int32_t ub = (std::max)(Bottom(), other.Bottom());
        return RectI{ux, uy, ur - ux, ub - uy};
    }

    bool operator==(const RectI& o) const noexcept {
        return x == o.x && y == o.y && w == o.w && h == o.h;
    }
    bool operator!=(const RectI& o) const noexcept {
        return !(*this == o);
    }
};

struct ColorBGRA {
    uint8_t b = 0;
    uint8_t g = 0;
    uint8_t r = 0;
    uint8_t a = 255;

    bool operator==(const ColorBGRA& o) const noexcept {
        return b == o.b && g == o.g && r == o.r && a == o.a;
    }
    bool operator!=(const ColorBGRA& o) const noexcept {
        return !(*this == o);
    }
};

enum class BlendMode : uint8_t { Normal = 0, Multiply, Screen, Overlay };
enum class CombineMode : uint8_t { Replace = 0, Add, Subtract, Intersect };
enum class ResizeInterpolation : uint8_t { Nearest = 0, Bilinear };

} // namespace mypaint::core
