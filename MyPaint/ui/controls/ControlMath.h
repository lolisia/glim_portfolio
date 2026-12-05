#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mypaint::ui::controls {

// ---------------------------------------------------------------------------
// Numeric & NotchSlider Helpers
// ---------------------------------------------------------------------------

float ClampFloat(float value, float minVal, float maxVal) noexcept;

float ValueToNormalized(float value, float minVal, float maxVal, float curveExponent = 1.0f) noexcept;
float NormalizedToValue(float normalized, float minVal, float maxVal, float curveExponent = 1.0f) noexcept;

float NotchSnapValue(
    float rawValue,
    float minVal,
    float maxVal,
    const std::vector<float>& notches,
    float snapThreshold) noexcept;

bool NotchHitThumb(float px, float py, float thumbCx, float thumbCy, float hitRadius) noexcept;

float TrackPosToNormalized(float pos, float trackStart, float trackEnd) noexcept;
float NormalizedToTrackPos(float normalized, float trackStart, float trackEnd) noexcept;

// ---------------------------------------------------------------------------
// Angle & DetentDial Helpers
// ---------------------------------------------------------------------------

// Normalizes an angle in degrees into [0.0f, 360.0f).
float NormalizeAngleDeg(float angleDeg) noexcept;

// Snaps rawAngleDeg to the nearest multiple of stepDeg when within snapThresholdDeg.
float DetentSnapAngle(float rawAngleDeg, float stepDeg = 15.0f, float snapThresholdDeg = 4.0f) noexcept;

// Returns angle in degrees [0.0f, 360.0f) from (cx, cy) to (px, py).
// 0 deg is +X (3 o'clock), increasing clockwise in screen coordinates (+Y down).
float AngleFromCenter(float cx, float cy, float px, float py) noexcept;

// ---------------------------------------------------------------------------
// HueOrbit Geometry & Hit Testing
// ---------------------------------------------------------------------------

enum class HueOrbitZone : uint8_t {
    None = 0,
    HueRing = 1,
    SvSquare = 2
};

struct HueOrbitGeometry {
    float cx = 0.0f;
    float cy = 0.0f;
    float outerRadius = 0.0f;
    float innerRadius = 0.0f;
    float svBoxHalf = 0.0f;

    static HueOrbitGeometry Create(float cx, float cy, float outerRadius, float ringThickness) noexcept;
    bool IsValid() const noexcept;
};

struct HueOrbitHitResult {
    HueOrbitZone zone = HueOrbitZone::None;
    float hDeg = 0.0f; // [0.0f, 360.0f) when zone == HueRing
    float s = 0.0f;    // [0.0f, 1.0f]   when zone == SvSquare
    float v = 0.0f;    // [0.0f, 1.0f]   when zone == SvSquare
};

HueOrbitHitResult HueOrbitHitTest(
    float cx,
    float cy,
    float outerRadius,
    float innerRadius,
    float svBoxHalf,
    float px,
    float py) noexcept;

HueOrbitHitResult HueOrbitHitTest(const HueOrbitGeometry& geom, float px, float py) noexcept;

float HueOrbitEvalHue(float cx, float cy, float px, float py) noexcept;
void HueOrbitEvalSv(float cx, float cy, float svBoxHalf, float px, float py, float& outS, float& outV) noexcept;

// ---------------------------------------------------------------------------
// Color Conversions (RGB <-> HSV / HEX)
// ---------------------------------------------------------------------------

void RgbToHsv(uint8_t r, uint8_t g, uint8_t b, float& hDeg, float& s, float& v) noexcept;
void HsvToRgb(float hDeg, float s, float v, uint8_t& r, uint8_t& g, uint8_t& b) noexcept;

std::wstring RgbToHex(uint8_t r, uint8_t g, uint8_t b);
bool TryParseHex(const std::wstring& hex, uint8_t& r, uint8_t& g, uint8_t& b) noexcept;

// ---------------------------------------------------------------------------
// Animation & Segmented Indicator Helpers (InkSwitch / SegmentedTabs)
// ---------------------------------------------------------------------------

struct SegmentIndicator {
    float left = 0.0f;
    float width = 0.0f;
};

float EaseOutCubic(float t) noexcept;

SegmentIndicator SegmentedIndicatorPos(
    float startX,
    float segmentWidth,
    size_t segmentCount,
    size_t fromIndex,
    size_t toIndex,
    float progress) noexcept;

SegmentIndicator SegmentedIndicatorPos(
    const std::vector<float>& segmentWidths,
    size_t fromIndex,
    size_t toIndex,
    float progress,
    float startX = 0.0f,
    float gap = 0.0f) noexcept;

} // namespace mypaint::ui::controls
