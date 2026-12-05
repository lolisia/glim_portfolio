#pragma once

#include "core/Types.h"

#include <cstdint>

namespace mypaint::vision {

struct ColorLab {
    float L = 0.0f;
    float a = 0.0f;
    float b = 0.0f;
};

struct ColorHSV {
    float h = 0.0f; // [0.0f, 360.0f)
    float s = 0.0f; // [0.0f, 1.0f]
    float v = 0.0f; // [0.0f, 1.0f]
};

ColorLab RgbToLab(uint8_t r, uint8_t g, uint8_t b) noexcept;

inline ColorLab RgbToLab(core::ColorBGRA c) noexcept {
    return RgbToLab(c.r, c.g, c.b);
}

float DeltaE76(const ColorLab& c1, const ColorLab& c2) noexcept;

ColorHSV RgbToHsv(uint8_t r, uint8_t g, uint8_t b) noexcept;

core::ColorBGRA HsvToRgb(float h, float s, float v, uint8_t a = 255) noexcept;

} // namespace mypaint::vision
