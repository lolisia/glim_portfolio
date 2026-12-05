#include "vision/ColorSpace.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace mypaint::vision {

namespace {

// Standard CIE Lab constants (rational CIE 1976 definitions)
constexpr double kLabEpsilon = 216.0 / 24389.0;  // ~0.008856451679035631
constexpr double kLabKappa = 24389.0 / 27.0;     // ~903.2962962962963

// CIE D65 2-degree standard illuminant white point
constexpr double kD65Xn = 0.95047;
constexpr double kD65Yn = 1.00000;
constexpr double kD65Zn = 1.08883;

const std::array<double, 256>& SrgbToLinearLut() noexcept {
    static const std::array<double, 256> lut = []() {
        std::array<double, 256> table{};
        for (int i = 0; i < 256; ++i) {
            const double c = static_cast<double>(i) / 255.0;
            if (c <= 0.04045) {
                table[static_cast<size_t>(i)] = c / 12.92;
            } else {
                table[static_cast<size_t>(i)] = std::pow((c + 0.055) / 1.055, 2.4);
            }
        }
        return table;
    }();
    return lut;
}

inline double LabTransfer(double t) noexcept {
    if (t > kLabEpsilon) {
        return std::cbrt(t);
    }
    return (kLabKappa * t + 16.0) / 116.0;
}

inline float ClampFloat(float value, float minVal, float maxVal) noexcept {
    if (!std::isfinite(value)) {
        return minVal;
    }
    return (std::max)(minVal, (std::min)(value, maxVal));
}

inline float NormalizeHueDeg(float h) noexcept {
    if (!std::isfinite(h)) {
        return 0.0f;
    }
    float mod = std::fmod(h, 360.0f);
    if (mod < 0.0f) {
        mod += 360.0f;
    }
    if (mod >= 360.0f || mod < 0.0f) {
        mod = 0.0f;
    }
    return mod;
}

} // namespace

ColorLab RgbToLab(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const auto& lut = SrgbToLinearLut();
    const double rLin = lut[r];
    const double gLin = lut[g];
    const double bLin = lut[b];

    // sRGB (IEC 61966-2-1) -> CIE XYZ (D65)
    const double x = 0.4124564 * rLin + 0.3575761 * gLin + 0.1804375 * bLin;
    const double y = 0.2126729 * rLin + 0.7151522 * gLin + 0.0721750 * bLin;
    const double z = 0.0193339 * rLin + 0.1191920 * gLin + 0.9503041 * bLin;

    // CIE XYZ -> CIE L*a*b* (D65)
    const double fx = LabTransfer(x / kD65Xn);
    const double fy = LabTransfer(y / kD65Yn);
    const double fz = LabTransfer(z / kD65Zn);

    ColorLab out{};
    out.L = static_cast<float>(116.0 * fy - 16.0);
    out.a = static_cast<float>(500.0 * (fx - fy));
    out.b = static_cast<float>(200.0 * (fy - fz));
    return out;
}

float DeltaE76(const ColorLab& c1, const ColorLab& c2) noexcept {
    const float dL = c1.L - c2.L;
    const float da = c1.a - c2.a;
    const float db = c1.b - c2.b;
    return std::sqrt(dL * dL + da * da + db * db);
}

ColorHSV RgbToHsv(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const float rf = static_cast<float>(r) / 255.0f;
    const float gf = static_cast<float>(g) / 255.0f;
    const float bf = static_cast<float>(b) / 255.0f;

    const float maxC = (std::max)({rf, gf, bf});
    const float minC = (std::min)({rf, gf, bf});
    const float delta = maxC - minC;

    ColorHSV out{};
    out.v = maxC;
    out.s = (maxC > 0.0f) ? (delta / maxC) : 0.0f;

    if (delta <= 0.0f) {
        out.h = 0.0f;
        return out;
    }

    float h = 0.0f;
    if (maxC == rf) {
        h = 60.0f * ((gf - bf) / delta);
    } else if (maxC == gf) {
        h = 60.0f * (2.0f + (bf - rf) / delta);
    } else {
        h = 60.0f * (4.0f + (rf - gf) / delta);
    }
    out.h = NormalizeHueDeg(h);
    return out;
}

core::ColorBGRA HsvToRgb(float h, float s, float v, uint8_t a) noexcept {
    const float hue = NormalizeHueDeg(h);
    const float sat = ClampFloat(s, 0.0f, 1.0f);
    const float val = ClampFloat(v, 0.0f, 1.0f);

    const float c = val * sat;
    const float hPrime = hue / 60.0f;
    const float x = c * (1.0f - std::fabs(std::fmod(hPrime, 2.0f) - 1.0f));
    const float m = val - c;

    float rf = 0.0f;
    float gf = 0.0f;
    float bf = 0.0f;

    const int sector = static_cast<int>(hPrime) % 6;
    switch (sector) {
    case 0:
        rf = c; gf = x; bf = 0.0f;
        break;
    case 1:
        rf = x; gf = c; bf = 0.0f;
        break;
    case 2:
        rf = 0.0f; gf = c; bf = x;
        break;
    case 3:
        rf = 0.0f; gf = x; bf = c;
        break;
    case 4:
        rf = x; gf = 0.0f; bf = c;
        break;
    case 5:
    default:
        rf = c; gf = 0.0f; bf = x;
        break;
    }

    const auto toByte = [](float channel) noexcept -> uint8_t {
        const long rounded = std::lround(ClampFloat(channel, 0.0f, 1.0f) * 255.0f);
        return static_cast<uint8_t>((std::max)(0L, (std::min)(255L, rounded)));
    };

    core::ColorBGRA out{};
    out.b = toByte(bf + m);
    out.g = toByte(gf + m);
    out.r = toByte(rf + m);
    out.a = a;
    return out;
}

} // namespace mypaint::vision
