#include "ControlMath.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mypaint::ui::controls {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kInvSqrt2 = 0.70710678118654752440f;

int HexDigitValue(wchar_t ch) noexcept {
    if (ch >= L'0' && ch <= L'9') {
        return static_cast<int>(ch - L'0');
    }
    if (ch >= L'a' && ch <= L'f') {
        return 10 + static_cast<int>(ch - L'a');
    }
    if (ch >= L'A' && ch <= L'F') {
        return 10 + static_cast<int>(ch - L'A');
    }
    return -1;
}

wchar_t NibbleToHexChar(uint8_t nibble) noexcept {
    return (nibble < 10)
        ? static_cast<wchar_t>(L'0' + nibble)
        : static_cast<wchar_t>(L'A' + (nibble - 10));
}

} // namespace

float ClampFloat(float value, float minVal, float maxVal) noexcept {
    if (!std::isfinite(value)) {
        return minVal;
    }
    if (minVal > maxVal) {
        return minVal;
    }
    return (std::max)(minVal, (std::min)(value, maxVal));
}

float ValueToNormalized(float value, float minVal, float maxVal, float curveExponent) noexcept {
    if (!std::isfinite(minVal) || !std::isfinite(maxVal) || maxVal <= minVal) {
        return 0.0f;
    }
    const float clamped = ClampFloat(value, minVal, maxVal);
    const float linearT = ClampFloat((clamped - minVal) / (maxVal - minVal), 0.0f, 1.0f);
    if (std::isfinite(curveExponent) && curveExponent > 0.0f && curveExponent != 1.0f) {
        return ClampFloat(std::pow(linearT, 1.0f / curveExponent), 0.0f, 1.0f);
    }
    return linearT;
}

float NormalizedToValue(float normalized, float minVal, float maxVal, float curveExponent) noexcept {
    if (!std::isfinite(minVal) || !std::isfinite(maxVal) || maxVal <= minVal) {
        return minVal;
    }
    const float t = ClampFloat(normalized, 0.0f, 1.0f);
    float curvedT = t;
    if (std::isfinite(curveExponent) && curveExponent > 0.0f && curveExponent != 1.0f) {
        curvedT = ClampFloat(std::pow(t, curveExponent), 0.0f, 1.0f);
    }
    return ClampFloat(minVal + (maxVal - minVal) * curvedT, minVal, maxVal);
}

float NotchSnapValue(
    float rawValue,
    float minVal,
    float maxVal,
    const std::vector<float>& notches,
    float snapThreshold) noexcept {
    if (!std::isfinite(minVal) || !std::isfinite(maxVal) || maxVal <= minVal) {
        return minVal;
    }

    const float clamped = ClampFloat(rawValue, minVal, maxVal);
    if (!std::isfinite(snapThreshold) || snapThreshold <= 0.0f || notches.empty()) {
        return clamped;
    }

    float bestNotch = clamped;
    float bestDist = (std::numeric_limits<float>::max)();
    bool found = false;

    for (float notch : notches) {
        if (!std::isfinite(notch) || notch < minVal || notch > maxVal) {
            continue;
        }
        const float dist = std::fabs(clamped - notch);
        if (dist <= snapThreshold && (!found || dist < bestDist)) {
            bestDist = dist;
            bestNotch = notch;
            found = true;
        }
    }

    return ClampFloat(bestNotch, minVal, maxVal);
}

bool NotchHitThumb(float px, float py, float thumbCx, float thumbCy, float hitRadius) noexcept {
    if (!std::isfinite(px) || !std::isfinite(py) ||
        !std::isfinite(thumbCx) || !std::isfinite(thumbCy) ||
        !std::isfinite(hitRadius) || hitRadius < 0.0f) {
        return false;
    }
    const float dx = px - thumbCx;
    const float dy = py - thumbCy;
    return (dx * dx + dy * dy) <= (hitRadius * hitRadius);
}

float TrackPosToNormalized(float pos, float trackStart, float trackEnd) noexcept {
    if (!std::isfinite(pos) || !std::isfinite(trackStart) || !std::isfinite(trackEnd)) {
        return 0.0f;
    }
    const float span = trackEnd - trackStart;
    if (std::fabs(span) <= 1e-6f) {
        return 0.0f;
    }
    return ClampFloat((pos - trackStart) / span, 0.0f, 1.0f);
}

float NormalizedToTrackPos(float normalized, float trackStart, float trackEnd) noexcept {
    const float t = ClampFloat(normalized, 0.0f, 1.0f);
    if (!std::isfinite(trackStart) || !std::isfinite(trackEnd)) {
        return 0.0f;
    }
    return trackStart + (trackEnd - trackStart) * t;
}

float NormalizeAngleDeg(float angleDeg) noexcept {
    if (!std::isfinite(angleDeg)) {
        return 0.0f;
    }
    float mod = std::fmod(angleDeg, 360.0f);
    if (mod < 0.0f) {
        mod += 360.0f;
    }
    if (mod >= 360.0f || mod < 0.0f) {
        mod = 0.0f;
    }
    return mod;
}

float DetentSnapAngle(float rawAngleDeg, float stepDeg, float snapThresholdDeg) noexcept {
    const float norm = NormalizeAngleDeg(rawAngleDeg);
    if (!std::isfinite(stepDeg) || stepDeg <= 0.0f ||
        !std::isfinite(snapThresholdDeg) || snapThresholdDeg <= 0.0f) {
        return norm;
    }

    const float nearestMultiple = std::round(norm / stepDeg) * stepDeg;
    const float distMultiple = std::fabs(norm - nearestMultiple);
    const float distWrapZero = 360.0f - norm;

    if (distWrapZero <= snapThresholdDeg && distWrapZero < distMultiple) {
        return 0.0f;
    }
    if (distMultiple <= snapThresholdDeg) {
        return NormalizeAngleDeg(nearestMultiple);
    }
    return norm;
}

float AngleFromCenter(float cx, float cy, float px, float py) noexcept {
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(px) || !std::isfinite(py)) {
        return 0.0f;
    }
    const float dx = px - cx;
    const float dy = py - cy;
    if (dx == 0.0f && dy == 0.0f) {
        return 0.0f;
    }
    const float angleRad = std::atan2(dy, dx);
    return NormalizeAngleDeg(angleRad * kRadToDeg);
}

HueOrbitGeometry HueOrbitGeometry::Create(float cx, float cy, float outerRadius, float ringThickness) noexcept {
    HueOrbitGeometry geom{};
    geom.cx = cx;
    geom.cy = cy;
    geom.outerRadius = (std::max)(0.0f, outerRadius);
    const float clampedThickness = ClampFloat(ringThickness, 0.0f, geom.outerRadius);
    geom.innerRadius = (std::max)(0.0f, geom.outerRadius - clampedThickness);
    geom.svBoxHalf = geom.innerRadius * kInvSqrt2 * 0.90f;
    return geom;
}

bool HueOrbitGeometry::IsValid() const noexcept {
    return std::isfinite(cx) && std::isfinite(cy) &&
           std::isfinite(outerRadius) && std::isfinite(innerRadius) && std::isfinite(svBoxHalf) &&
           outerRadius > innerRadius && innerRadius >= 0.0f && svBoxHalf >= 0.0f;
}

HueOrbitHitResult HueOrbitHitTest(
    float cx,
    float cy,
    float outerRadius,
    float innerRadius,
    float svBoxHalf,
    float px,
    float py) noexcept {
    HueOrbitHitResult result{};
    if (!std::isfinite(cx) || !std::isfinite(cy) ||
        !std::isfinite(outerRadius) || !std::isfinite(innerRadius) ||
        !std::isfinite(svBoxHalf) || !std::isfinite(px) || !std::isfinite(py)) {
        return result;
    }

    const float dx = px - cx;
    const float dy = py - cy;

    if (svBoxHalf > 0.0f && std::fabs(dx) <= svBoxHalf && std::fabs(dy) <= svBoxHalf) {
        result.zone = HueOrbitZone::SvSquare;
        HueOrbitEvalSv(cx, cy, svBoxHalf, px, py, result.s, result.v);
        return result;
    }

    if (outerRadius > innerRadius && innerRadius >= 0.0f) {
        const float distSq = dx * dx + dy * dy;
        const float innerSq = innerRadius * innerRadius;
        const float outerSq = outerRadius * outerRadius;
        if (distSq >= innerSq && distSq <= outerSq) {
            result.zone = HueOrbitZone::HueRing;
            result.hDeg = HueOrbitEvalHue(cx, cy, px, py);
            return result;
        }
    }

    return result;
}

HueOrbitHitResult HueOrbitHitTest(const HueOrbitGeometry& geom, float px, float py) noexcept {
    return HueOrbitHitTest(geom.cx, geom.cy, geom.outerRadius, geom.innerRadius, geom.svBoxHalf, px, py);
}

float HueOrbitEvalHue(float cx, float cy, float px, float py) noexcept {
    return AngleFromCenter(cx, cy, px, py);
}

void HueOrbitEvalSv(float cx, float cy, float svBoxHalf, float px, float py, float& outS, float& outV) noexcept {
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(svBoxHalf) || svBoxHalf <= 0.0f) {
        outS = 0.0f;
        outV = 0.0f;
        return;
    }
    const float clampedX = ClampFloat(px, cx - svBoxHalf, cx + svBoxHalf);
    const float clampedY = ClampFloat(py, cy - svBoxHalf, cy + svBoxHalf);
    const float span = 2.0f * svBoxHalf;
    outS = ClampFloat((clampedX - (cx - svBoxHalf)) / span, 0.0f, 1.0f);
    outV = ClampFloat(1.0f - (clampedY - (cy - svBoxHalf)) / span, 0.0f, 1.0f);
}

void RgbToHsv(uint8_t r, uint8_t g, uint8_t b, float& hDeg, float& s, float& v) noexcept {
    const float rf = static_cast<float>(r) / 255.0f;
    const float gf = static_cast<float>(g) / 255.0f;
    const float bf = static_cast<float>(b) / 255.0f;

    const float maxC = (std::max)({rf, gf, bf});
    const float minC = (std::min)({rf, gf, bf});
    const float delta = maxC - minC;

    v = maxC;
    s = (maxC > 0.0f) ? (delta / maxC) : 0.0f;

    if (delta <= 0.0f) {
        hDeg = 0.0f;
        return;
    }

    float h = 0.0f;
    if (maxC == rf) {
        h = 60.0f * ((gf - bf) / delta);
    } else if (maxC == gf) {
        h = 60.0f * (2.0f + (bf - rf) / delta);
    } else {
        h = 60.0f * (4.0f + (rf - gf) / delta);
    }
    hDeg = NormalizeAngleDeg(h);
}

void HsvToRgb(float hDeg, float s, float v, uint8_t& r, uint8_t& g, uint8_t& b) noexcept {
    const float h = NormalizeAngleDeg(hDeg);
    const float sat = ClampFloat(s, 0.0f, 1.0f);
    const float val = ClampFloat(v, 0.0f, 1.0f);

    const float c = val * sat;
    const float hPrime = h / 60.0f;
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

    r = toByte(rf + m);
    g = toByte(gf + m);
    b = toByte(bf + m);
}

std::wstring RgbToHex(uint8_t r, uint8_t g, uint8_t b) {
    std::wstring hex;
    hex.reserve(7);
    hex.push_back(L'#');
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>((r >> 4) & 0x0Fu)));
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>(r & 0x0Fu)));
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>((g >> 4) & 0x0Fu)));
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>(g & 0x0Fu)));
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>((b >> 4) & 0x0Fu)));
    hex.push_back(NibbleToHexChar(static_cast<uint8_t>(b & 0x0Fu)));
    return hex;
}

bool TryParseHex(const std::wstring& hex, uint8_t& r, uint8_t& g, uint8_t& b) noexcept {
    size_t offset = 0;
    if (hex.size() == 7 && hex[0] == L'#') {
        offset = 1;
    } else if (hex.size() != 6) {
        return false;
    }

    int digits[6]{};
    for (size_t i = 0; i < 6; ++i) {
        const int d = HexDigitValue(hex[offset + i]);
        if (d < 0) {
            return false;
        }
        digits[i] = d;
    }

    r = static_cast<uint8_t>((digits[0] << 4) | digits[1]);
    g = static_cast<uint8_t>((digits[2] << 4) | digits[3]);
    b = static_cast<uint8_t>((digits[4] << 4) | digits[5]);
    return true;
}

float EaseOutCubic(float t) noexcept {
    const float clamped = ClampFloat(t, 0.0f, 1.0f);
    const float inv = 1.0f - clamped;
    return 1.0f - inv * inv * inv;
}

SegmentIndicator SegmentedIndicatorPos(
    float startX,
    float segmentWidth,
    size_t segmentCount,
    size_t fromIndex,
    size_t toIndex,
    float progress) noexcept {
    if (segmentCount == 0 || !std::isfinite(startX) || !std::isfinite(segmentWidth) || segmentWidth <= 0.0f) {
        return SegmentIndicator{};
    }
    const size_t clampedFrom = (std::min)(fromIndex, segmentCount - 1);
    const size_t clampedTo = (std::min)(toIndex, segmentCount - 1);
    const float fromLeft = startX + static_cast<float>(clampedFrom) * segmentWidth;
    const float toLeft = startX + static_cast<float>(clampedTo) * segmentWidth;
    const float eased = EaseOutCubic(progress);
    return SegmentIndicator{
        fromLeft + (toLeft - fromLeft) * eased,
        segmentWidth
    };
}

SegmentIndicator SegmentedIndicatorPos(
    const std::vector<float>& segmentWidths,
    size_t fromIndex,
    size_t toIndex,
    float progress,
    float startX,
    float gap) noexcept {
    if (segmentWidths.empty() || !std::isfinite(startX) || !std::isfinite(gap)) {
        return SegmentIndicator{};
    }
    const size_t count = segmentWidths.size();
    const size_t clampedFrom = (std::min)(fromIndex, count - 1);
    const size_t clampedTo = (std::min)(toIndex, count - 1);

    float cursor = startX;
    float fromLeft = startX;
    float fromWidth = 0.0f;
    float toLeft = startX;
    float toWidth = 0.0f;

    for (size_t i = 0; i < count; ++i) {
        const float w = (std::isfinite(segmentWidths[i]) && segmentWidths[i] > 0.0f)
            ? segmentWidths[i]
            : 0.0f;
        if (i == clampedFrom) {
            fromLeft = cursor;
            fromWidth = w;
        }
        if (i == clampedTo) {
            toLeft = cursor;
            toWidth = w;
        }
        cursor += w + gap;
    }

    const float eased = EaseOutCubic(progress);
    return SegmentIndicator{
        fromLeft + (toLeft - fromLeft) * eased,
        fromWidth + (toWidth - fromWidth) * eased
    };
}

} // namespace mypaint::ui::controls
