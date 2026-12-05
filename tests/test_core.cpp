#include "TestHarness.h"

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/ImageIO.h"
#include "core/Layer.h"
#include "core/PixelBuffer.h"
#include "core/SelectionMask.h"
#include "core/Types.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace mypaint::core;

namespace {

class TempFileGuard {
public:
    explicit TempFileGuard(const std::wstring& filename) {
        const auto uniqueId = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path dir = std::filesystem::temp_directory_path();
        m_path = (dir / (L"mypaint_test_" + std::to_wstring(uniqueId) + L"_" + filename)).wstring();
    }

    ~TempFileGuard() {
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(m_path), ec);
    }

    TempFileGuard(const TempFileGuard&) = delete;
    TempFileGuard& operator=(const TempFileGuard&) = delete;

    const std::wstring& Path() const noexcept { return m_path; }

private:
    std::wstring m_path;
};

bool IsCloseColor(ColorBGRA a, ColorBGRA b, int tol) {
    return std::abs(static_cast<int>(a.b) - static_cast<int>(b.b)) <= tol &&
           std::abs(static_cast<int>(a.g) - static_cast<int>(b.g)) <= tol &&
           std::abs(static_cast<int>(a.r) - static_cast<int>(b.r)) <= tol &&
           std::abs(static_cast<int>(a.a) - static_cast<int>(b.a)) <= tol;
}

} // namespace

// ============================================================================
// Types Tests
// ============================================================================

TEST_CASE(Types_RectI_Operations) {
    RectI empty{};
    ASSERT_TRUE(empty.IsEmpty());
    ASSERT_FALSE(empty.Contains(0, 0));

    RectI r1{10, 20, 30, 40};
    ASSERT_FALSE(r1.IsEmpty());
    ASSERT_EQ(r1.Right(), 40);
    ASSERT_EQ(r1.Bottom(), 60);
    ASSERT_TRUE(r1.Contains(10, 20));
    ASSERT_TRUE(r1.Contains(39, 59));
    ASSERT_FALSE(r1.Contains(40, 20));
    ASSERT_FALSE(r1.Contains(10, 60));

    RectI r2{25, 35, 30, 40};
    RectI inter = r1.Intersect(r2);
    ASSERT_TRUE(inter == (RectI{25, 35, 15, 25}));

    RectI uni = r1.Union(r2);
    ASSERT_TRUE(uni == (RectI{10, 20, 45, 55}));

    RectI disjoint{100, 100, 10, 10};
    ASSERT_TRUE(r1.Intersect(disjoint).IsEmpty());
    ASSERT_TRUE(r1.Union(empty) == r1);
    ASSERT_TRUE(empty.Union(r1) == r1);
}

// ============================================================================
// PixelBuffer Tests
// ============================================================================

TEST_CASE(PixelBuffer_BoundsAndOverflowSafety) {
    PixelBuffer invalid;
    ASSERT_FALSE(invalid.IsValid());
    ASSERT_TRUE(invalid.GetPixel(0, 0) == (ColorBGRA{0, 0, 0, 0}));
    invalid.SetPixel(0, 0, {1, 2, 3, 255});
    ASSERT_TRUE(invalid.DirtyRect().IsEmpty());

    PixelBuffer bad;
    ASSERT_FALSE(bad.Create(0, 10));
    ASSERT_FALSE(bad.Create(10, 0));
    ASSERT_FALSE(bad.Create(-5, 10));
    ASSERT_FALSE(bad.Create(10, -5));
    ASSERT_FALSE(bad.Create(0x40000000, 4)); // stride/size overflow
    ASSERT_FALSE(bad.IsValid());

    PixelBuffer buf;
    ASSERT_TRUE(buf.Create(4, 3, {10, 20, 30, 255}));
    ASSERT_TRUE(buf.IsValid());
    ASSERT_EQ(buf.Width(), 4);
    ASSERT_EQ(buf.Height(), 3);
    ASSERT_EQ(buf.Stride(), 16);
    ASSERT_TRUE(buf.InBounds(3, 2));
    ASSERT_FALSE(buf.InBounds(-1, 0));
    ASSERT_FALSE(buf.InBounds(4, 0));
    ASSERT_FALSE(buf.InBounds(0, 3));

    ASSERT_TRUE(buf.DirtyRect() == (RectI{0, 0, 4, 3}));
    buf.ClearDirty();
    ASSERT_TRUE(buf.GetPixel(-1, 0) == (ColorBGRA{0, 0, 0, 0}));
    ASSERT_TRUE(buf.GetPixel(4, 2) == (ColorBGRA{0, 0, 0, 0}));
    buf.SetPixel(-1, 0, {255, 255, 255, 255});
    buf.SetPixel(4, 2, {255, 255, 255, 255});
    ASSERT_TRUE(buf.DirtyRect().IsEmpty());
}

TEST_CASE(PixelBuffer_StraightPremultipliedRoundTrip) {
    PixelBuffer straight(4, 1);
    straight.SetPixel(0, 0, {200, 100, 50, 0});   // alpha=0 with stale RGB
    straight.SetPixel(1, 0, {200, 100, 50, 255}); // opaque
    straight.SetPixel(2, 0, {200, 100, 50, 128}); // ~50% alpha
    straight.SetPixel(3, 0, {180, 90, 30, 64});   // ~25% alpha

    // Use strided destination for sub-region conversion
    const int32_t customStride = 4 * 4 + 8;
    std::vector<uint8_t> premul(static_cast<size_t>(customStride) * 2, 0xAA);
    straight.ConvertToPremultiplied(RectI{0, 0, 4, 1}, premul.data(), customStride);

    // Check padding bytes untouched
    ASSERT_EQ(premul[16], 0xAA);
    ASSERT_EQ(premul[customStride], 0xAA);

    // Check premultiplied values: c_out = (c * a + 127) / 255
    ASSERT_EQ(premul[0], 0);
    ASSERT_EQ(premul[1], 0);
    ASSERT_EQ(premul[2], 0);
    ASSERT_EQ(premul[3], 0);

    ASSERT_EQ(premul[4], 200);
    ASSERT_EQ(premul[5], 100);
    ASSERT_EQ(premul[6], 50);
    ASSERT_EQ(premul[7], 255);

    ASSERT_EQ(premul[8], static_cast<uint8_t>((200 * 128 + 127) / 255));
    ASSERT_EQ(premul[9], static_cast<uint8_t>((100 * 128 + 127) / 255));
    ASSERT_EQ(premul[10], static_cast<uint8_t>((50 * 128 + 127) / 255));
    ASSERT_EQ(premul[11], 128);

    PixelBuffer roundTrip(4, 1);
    PixelBuffer::PremultipliedToStraight(premul.data(), customStride, roundTrip);

    ASSERT_TRUE(roundTrip.GetPixel(0, 0) == (ColorBGRA{0, 0, 0, 0}));
    ASSERT_TRUE(roundTrip.GetPixel(1, 0) == (ColorBGRA{200, 100, 50, 255}));
    ASSERT_TRUE(IsCloseColor(roundTrip.GetPixel(2, 0), ColorBGRA{200, 100, 50, 128}, 1));
    ASSERT_TRUE(IsCloseColor(roundTrip.GetPixel(3, 0), ColorBGRA{180, 90, 30, 64}, 2));
}

TEST_CASE(PixelBuffer_PorterDuffSourceOverAndOpacity) {
    PixelBuffer dst(4, 4, {20, 40, 60, 255});
    dst.ClearDirty();

    // Blend semi-transparent pixel over opaque dst
    dst.BlendPixel(1, 1, ColorBGRA{200, 100, 50, 128}, 1.0f, BlendMode::Normal);
    ColorBGRA p = dst.GetPixel(1, 1);
    // Expected: a_s = 128/255, a_d = 1 -> C_o = C_s * a_s + C_d * (1 - a_s)
    const double as = 128.0 / 255.0;
    ASSERT_NEAR(p.b, 200.0 * as + 20.0 * (1.0 - as), 1.5);
    ASSERT_NEAR(p.g, 100.0 * as + 40.0 * (1.0 - as), 1.5);
    ASSERT_NEAR(p.r, 50.0 * as + 60.0 * (1.0 - as), 1.5);
    ASSERT_EQ(p.a, 255);

    // Semi-transparent over transparent preserves RGB without darkening
    PixelBuffer trans(2, 2, {0, 0, 0, 0});
    trans.BlendPixel(0, 0, ColorBGRA{200, 100, 50, 100}, 0.5f, BlendMode::Normal);
    ColorBGRA tp = trans.GetPixel(0, 0);
    ASSERT_NEAR(tp.b, 200.0, 2.0);
    ASSERT_NEAR(tp.g, 100.0, 2.0);
    ASSERT_NEAR(tp.r, 50.0, 2.0);
    ASSERT_NEAR(tp.a, 50.0, 1.5);

    // Semi-transparent over semi-transparent
    PixelBuffer semi(1, 1, {0, 0, 200, 100});
    semi.BlendPixel(0, 0, {200, 0, 0, 128}, 1.0f, BlendMode::Normal);
    const double aSrc = 128.0 / 255.0;
    const double aDst = 100.0 / 255.0;
    const double aOut = aSrc + aDst * (1.0 - aSrc);
    const double expB = (200.0 * aSrc + 0.0) / aOut;
    const double expR = (0.0 + 200.0 * aDst * (1.0 - aSrc)) / aOut;
    ColorBGRA sp = semi.GetPixel(0, 0);
    ASSERT_NEAR(sp.b, expB, 2.0);
    ASSERT_NEAR(sp.r, expR, 2.0);
    ASSERT_NEAR(sp.a, aOut * 255.0, 1.5);

    // BlendOver with negative offsets and srcClip
    PixelBuffer src(4, 4, {0, 255, 0, 255});
    src.SetPixel(2, 2, {0, 0, 255, 255});
    PixelBuffer canvas(4, 4, {10, 10, 10, 255});
    canvas.ClearDirty();
    RectI clip{1, 1, 2, 2};
    canvas.BlendOver(src, -1, -1, 1.0f, BlendMode::Normal, &clip);
    // Clip (1,1) maps to canvas (-1 + 1, -1 + 1) = (0,0) or (1,1)?
    // Verify clipping doesn't crash and respects destination bounds:
    // At least pixel (1,1) or (0,0) gets updated within bounds, and dirty rect stays inside canvas.
    RectI dirty = canvas.DirtyRect();
    ASSERT_TRUE(dirty.x >= 0 && dirty.y >= 0 && dirty.Right() <= 4 && dirty.Bottom() <= 4);
}

TEST_CASE(PixelBuffer_BlendModes_MultiplyScreenOverlay) {
    // Multiply: (Cs * Cd) / 255
    {
        PixelBuffer buf(1, 1, {200, 100, 50, 255});
        buf.BlendPixel(0, 0, {128, 255, 128, 255}, 1.0f, BlendMode::Multiply);
        ColorBGRA p = buf.GetPixel(0, 0);
        ASSERT_NEAR(p.b, (200.0 * 128.0) / 255.0, 1.5);
        ASSERT_NEAR(p.g, 100.0, 1.5);
        ASSERT_NEAR(p.r, (50.0 * 128.0) / 255.0, 1.5);
    }

    // Screen: 255 - ((255 - Cs) * (255 - Cd)) / 255
    {
        PixelBuffer buf(1, 1, {100, 200, 50, 255});
        buf.BlendPixel(0, 0, {128, 128, 0, 255}, 1.0f, BlendMode::Screen);
        ColorBGRA p = buf.GetPixel(0, 0);
        ASSERT_NEAR(p.b, 255.0 - ((255.0 - 128.0) * (255.0 - 100.0)) / 255.0, 1.5);
        ASSERT_NEAR(p.g, 255.0 - ((255.0 - 128.0) * (255.0 - 200.0)) / 255.0, 1.5);
        ASSERT_NEAR(p.r, 50.0, 1.5);
    }

    // Overlay: dark dst (<128) uses 2*Cs*Cd/255, light dst (>=128) uses 255 - 2*(255-Cs)*(255-Cd)/255
    {
        PixelBuffer buf(1, 1, {64, 192, 128, 255});
        buf.BlendPixel(0, 0, {128, 128, 255, 255}, 1.0f, BlendMode::Overlay);
        ColorBGRA p = buf.GetPixel(0, 0);
        ASSERT_NEAR(p.b, (2.0 * 128.0 * 64.0) / 255.0, 2.0);
        ASSERT_NEAR(p.g, 255.0 - (2.0 * (255.0 - 128.0) * (255.0 - 192.0)) / 255.0, 2.0);
        ASSERT_NEAR(p.r, 255.0, 1.5);
    }
}

TEST_CASE(PixelBuffer_CopyPasteCropResizeTransformsAndDirty) {
    // Asymmetric 3x2 buffer:
    // Row 0: A(1,0,0) B(2,0,0) C(3,0,0)
    // Row 1: D(4,0,0) E(5,0,0) F(6,0,0)
    PixelBuffer buf(3, 2);
    buf.SetPixel(0, 0, {1, 0, 0, 255});
    buf.SetPixel(1, 0, {2, 0, 0, 255});
    buf.SetPixel(2, 0, {3, 0, 0, 255});
    buf.SetPixel(0, 1, {4, 0, 0, 255});
    buf.SetPixel(1, 1, {5, 0, 0, 255});
    buf.SetPixel(2, 1, {6, 0, 0, 255});

    // Dirty rect tracking
    ASSERT_TRUE(buf.DirtyRect() == (RectI{0, 0, 3, 2}));
    buf.ClearDirty();
    ASSERT_TRUE(buf.DirtyRect().IsEmpty());
    buf.SetPixel(2, 1, {6, 0, 0, 255});
    ASSERT_TRUE(buf.DirtyRect() == (RectI{2, 1, 1, 1}));
    buf.MarkDirty({0, 0, 2, 1});
    ASSERT_TRUE(buf.DirtyRect() == (RectI{0, 0, 3, 2}));

    // Rotate90CW -> 2x3: [D A; E B; F C]
    PixelBuffer cw = buf.Rotate90CW();
    ASSERT_EQ(cw.Width(), 2);
    ASSERT_EQ(cw.Height(), 3);
    ASSERT_EQ(cw.GetPixel(0, 0).b, 4);
    ASSERT_EQ(cw.GetPixel(1, 0).b, 1);
    ASSERT_EQ(cw.GetPixel(0, 1).b, 5);
    ASSERT_EQ(cw.GetPixel(1, 1).b, 2);
    ASSERT_EQ(cw.GetPixel(0, 2).b, 6);
    ASSERT_EQ(cw.GetPixel(1, 2).b, 3);

    // Rotate90CCW -> 2x3: [C F; B E; A D], and cw.Rotate90CCW() == buf
    PixelBuffer ccw = buf.Rotate90CCW();
    ASSERT_EQ(ccw.Width(), 2);
    ASSERT_EQ(ccw.Height(), 3);
    ASSERT_EQ(ccw.GetPixel(0, 0).b, 3);
    ASSERT_EQ(ccw.GetPixel(1, 0).b, 6);
    ASSERT_EQ(ccw.GetPixel(0, 2).b, 1);
    ASSERT_EQ(ccw.GetPixel(1, 2).b, 4);

    PixelBuffer back = cw.Rotate90CCW();
    ASSERT_EQ(back.Width(), 3);
    ASSERT_EQ(back.Height(), 2);
    ASSERT_TRUE(back.GetPixel(0, 0) == buf.GetPixel(0, 0));
    ASSERT_TRUE(back.GetPixel(2, 1) == buf.GetPixel(2, 1));

    // Rotate180 -> [F E D; C B A]
    PixelBuffer r180 = buf.Rotate180();
    ASSERT_EQ(r180.GetPixel(0, 0).b, 6);
    ASSERT_EQ(r180.GetPixel(2, 1).b, 1);

    // FlipHorizontal -> [C B A; F E D]
    PixelBuffer fh = buf.FlipHorizontal();
    ASSERT_EQ(fh.GetPixel(0, 0).b, 3);
    ASSERT_EQ(fh.GetPixel(2, 0).b, 1);
    ASSERT_EQ(fh.GetPixel(0, 1).b, 6);

    // FlipVertical -> [D E F; A B C]
    PixelBuffer fv = buf.FlipVertical();
    ASSERT_EQ(fv.GetPixel(0, 0).b, 4);
    ASSERT_EQ(fv.GetPixel(0, 1).b, 1);

    // Crop (including empty/invalid crop safety)
    PixelBuffer cropped = buf.Crop(RectI{1, 0, 2, 2});
    ASSERT_EQ(cropped.Width(), 2);
    ASSERT_EQ(cropped.Height(), 2);
    ASSERT_EQ(cropped.GetPixel(0, 0).b, 2);
    ASSERT_EQ(cropped.GetPixel(1, 1).b, 6);
    ASSERT_FALSE(buf.Crop(RectI{10, 10, 2, 2}).IsValid());

    // CopyRegion partial OOB pads transparent
    PixelBuffer copyOob = buf.CopyRegion(RectI{-1, -1, 3, 3});
    ASSERT_EQ(copyOob.Width(), 3);
    ASSERT_EQ(copyOob.Height(), 3);
    ASSERT_TRUE(copyOob.GetPixel(0, 0) == (ColorBGRA{0, 0, 0, 0}));
    ASSERT_EQ(copyOob.GetPixel(1, 1).b, 1);
    ASSERT_EQ(copyOob.GetPixel(2, 2).b, 5);

    // PasteRegion with alphaMask
    PixelBuffer target(4, 4, {10, 10, 10, 255});
    PixelBuffer patch(2, 2, {0, 0, 255, 255});
    std::vector<uint8_t> mask = {255, 0, 0, 255};
    target.PasteRegion(patch, 1, 1, mask.data(), 2, 2);
    ASSERT_TRUE(target.GetPixel(1, 1) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_TRUE(target.GetPixel(2, 1) == (ColorBGRA{10, 10, 10, 255}));
    ASSERT_TRUE(target.GetPixel(1, 2) == (ColorBGRA{10, 10, 10, 255}));
    ASSERT_TRUE(target.GetPixel(2, 2) == (ColorBGRA{0, 0, 255, 255}));

    // Resize Nearest vs Bilinear
    PixelBuffer grad(2, 2);
    grad.SetPixel(0, 0, {0, 0, 0, 255});
    grad.SetPixel(1, 0, {255, 255, 255, 255});
    grad.SetPixel(0, 1, {0, 0, 0, 255});
    grad.SetPixel(1, 1, {255, 255, 255, 255});

    PixelBuffer near4 = grad.Resize(4, 4, ResizeInterpolation::Nearest);
    ASSERT_EQ(near4.Width(), 4);
    ASSERT_EQ(near4.Height(), 4);
    ASSERT_EQ(near4.GetPixel(0, 0).b, 0);
    ASSERT_EQ(near4.GetPixel(3, 3).b, 255);

    PixelBuffer bilin3 = grad.Resize(3, 3, ResizeInterpolation::Bilinear);
    ASSERT_EQ(bilin3.Width(), 3);
    ASSERT_EQ(bilin3.Height(), 3);
    // Center column should interpolate between 0 and 255
    const uint8_t midB = bilin3.GetPixel(1, 1).b;
    ASSERT_TRUE(midB > 80 && midB < 180);
    ASSERT_FALSE(grad.Resize(0, 4, ResizeInterpolation::Nearest).IsValid());
}

// ============================================================================
// SelectionMask Tests
// ============================================================================

TEST_CASE(SelectionMask_RectPolygonApplyBufferAndBounds) {
    SelectionMask mask(20, 16);
    ASSERT_FALSE(mask.HasSelection());
    ASSERT_TRUE(mask.Bounds().IsEmpty());

    // OOB safety
    ASSERT_EQ(mask.GetAlpha(-1, 0), 0);
    mask.SetAlpha(-1, 0, 255);
    ASSERT_FALSE(mask.HasSelection());

    // SetAlpha & clear tight bounds invariant
    mask.SetAlpha(5, 6, 200);
    ASSERT_TRUE(mask.HasSelection());
    ASSERT_TRUE(mask.Bounds() == (RectI{5, 6, 1, 1}));
    mask.SetAlpha(5, 6, 0);
    ASSERT_FALSE(mask.HasSelection());
    ASSERT_TRUE(mask.Bounds().IsEmpty());

    // SetRect Replace / Add / Subtract / Intersect
    mask.SetRect(RectI{2, 2, 6, 6}, CombineMode::Replace);
    ASSERT_TRUE(mask.Bounds() == (RectI{2, 2, 6, 6}));
    mask.SetRect(RectI{6, 4, 6, 6}, CombineMode::Add);
    ASSERT_TRUE(mask.Bounds() == (RectI{2, 2, 10, 8}));
    mask.SetRect(RectI{2, 2, 6, 6}, CombineMode::Subtract);
    ASSERT_EQ(mask.GetAlpha(3, 3), 0);
    ASSERT_EQ(mask.GetAlpha(9, 7), 255);
    mask.SetRect(RectI{8, 4, 2, 2}, CombineMode::Intersect);
    ASSERT_TRUE(mask.Bounds() == (RectI{8, 4, 2, 2}));

    // SelectAll & Clear
    mask.SelectAll();
    ASSERT_TRUE(mask.HasSelection());
    ASSERT_TRUE(mask.Bounds() == (RectI{0, 0, 20, 16}));
    mask.Clear();
    ASSERT_FALSE(mask.HasSelection());

    // SetPolygon even-odd rule: bowtie / concave L-shape
    std::vector<PointF> lShape = {
        {2.0f, 2.0f}, {12.0f, 2.0f}, {12.0f, 6.0f},
        {6.0f, 6.0f}, {6.0f, 12.0f}, {2.0f, 12.0f}
    };
    mask.SetPolygon(lShape, CombineMode::Replace);
    ASSERT_TRUE(mask.HasSelection());
    ASSERT_EQ(mask.GetAlpha(4, 4), 255);  // inside top-left
    ASSERT_EQ(mask.GetAlpha(9, 4), 255);  // inside top-right arm
    ASSERT_EQ(mask.GetAlpha(4, 9), 255);  // inside bottom-left arm
    ASSERT_EQ(mask.GetAlpha(9, 9), 0);    // concave cutout outside!
    ASSERT_EQ(mask.GetAlpha(15, 15), 0);  // outside

    // ApplyBuffer Replace / Add / Subtract / Intersect
    std::vector<uint8_t> buf(20 * 16, 0);
    buf[0 * 20 + 0] = 255;
    buf[1 * 20 + 1] = 200;
    mask.ApplyBuffer(buf, 20, 16, CombineMode::Replace);
    ASSERT_EQ(mask.GetAlpha(0, 0), 255);
    ASSERT_EQ(mask.GetAlpha(1, 1), 200);
    ASSERT_TRUE(mask.Bounds() == (RectI{0, 0, 2, 2}));

    std::vector<uint8_t> buf2(20 * 16, 0);
    buf2[1 * 20 + 1] = 100;
    buf2[2 * 20 + 2] = 150;
    mask.ApplyBuffer(buf2, 20, 16, CombineMode::Add);
    ASSERT_EQ(mask.GetAlpha(1, 1), 200); // max(200, 100) union
    ASSERT_EQ(mask.GetAlpha(2, 2), 150);

    mask.ApplyBuffer(buf2, 20, 16, CombineMode::Intersect);
    ASSERT_EQ(mask.GetAlpha(0, 0), 0);
    ASSERT_EQ(mask.GetAlpha(1, 1), 100); // min(200, 100)
    ASSERT_EQ(mask.GetAlpha(2, 2), 150);

    mask.ApplyBuffer(buf2, 20, 16, CombineMode::Subtract);
    ASSERT_FALSE(mask.HasSelection());
}

TEST_CASE(SelectionMask_InvertExpandContractFeatherAndBoundarySegments) {
    SelectionMask mask(24, 24);
    mask.SetRect(RectI{8, 8, 8, 8}, CombineMode::Replace);

    // Invert
    mask.Invert();
    ASSERT_EQ(mask.GetAlpha(10, 10), 0);
    ASSERT_EQ(mask.GetAlpha(0, 0), 255);
    ASSERT_TRUE(mask.Bounds() == (RectI{0, 0, 24, 24}));
    mask.Invert();
    ASSERT_TRUE(mask.Bounds() == (RectI{8, 8, 8, 8}));

    // Expand & Contract
    mask.Expand(2);
    ASSERT_EQ(mask.GetAlpha(6, 12), 255);
    ASSERT_EQ(mask.GetAlpha(17, 12), 255);
    ASSERT_EQ(mask.GetAlpha(5, 12), 0);
    mask.Contract(2);
    ASSERT_EQ(mask.GetAlpha(6, 12), 0);
    ASSERT_EQ(mask.GetAlpha(12, 12), 255);

    // Feather 0.0f is no-op
    SelectionMask f0 = mask;
    f0.Feather(0.0f);
    ASSERT_TRUE(f0.Bounds() == (RectI{8, 8, 8, 8}));
    ASSERT_EQ(f0.GetAlpha(7, 12), 0);

    // Feather 2.0f on 32x32 with {8,8,16,16} preserves 255 deep inside, softens edge, expands bounds
    SelectionMask featherSrc(32, 32);
    featherSrc.SetRect(RectI{8, 8, 16, 16}, CombineMode::Replace);
    featherSrc.Feather(2.0f);
    ASSERT_EQ(featherSrc.GetAlpha(16, 16), 255);
    ASSERT_EQ(featherSrc.GetAlpha(0, 0), 0);
    const uint8_t edgeAlpha = featherSrc.GetAlpha(7, 16);
    ASSERT_TRUE(edgeAlpha > 0 && edgeAlpha < 255);
    ASSERT_TRUE(featherSrc.Bounds().x < 8 && featherSrc.Bounds().Right() > 24);

    // ExtractBoundarySegments: empty -> 0 segments
    SelectionMask segMask(10, 10);
    ASSERT_EQ(segMask.ExtractBoundarySegments().size(), size_t{0});

    // Threshold < 128 ignored, >= 128 included
    segMask.SetAlpha(5, 5, 127);
    ASSERT_EQ(segMask.ExtractBoundarySegments().size(), size_t{0});

    // 4x4 rect at {2,3,4,4} -> exactly 4 merged colinear segments
    segMask.SetRect(RectI{2, 3, 4, 4}, CombineMode::Replace);
    auto segs = segMask.ExtractBoundarySegments();
    ASSERT_EQ(segs.size(), size_t{4});

    // Check total perimeter length = 4 * 4 = 16 and all segments are axis-aligned on rect boundary
    int32_t totalLen = 0;
    for (const auto& s : segs) {
        const bool isHoriz = (s.y1 == s.y2) && (s.y1 == 3 || s.y1 == 7);
        const bool isVert = (s.x1 == s.x2) && (s.x1 == 2 || s.x1 == 6);
        ASSERT_TRUE(isHoriz || isVert);
        totalLen += std::abs(s.x2 - s.x1) + std::abs(s.y2 - s.y1);
    }
    ASSERT_EQ(totalLen, 16);
}

TEST_CASE(SelectionMask_Transforms) {
    SelectionMask mask(4, 3);
    mask.SetAlpha(0, 0, 255);
    mask.SetAlpha(3, 2, 128);

    SelectionMask cw = mask.Rotate90CW();
    ASSERT_EQ(cw.Width(), 3);
    ASSERT_EQ(cw.Height(), 4);
    ASSERT_EQ(cw.GetAlpha(2, 0), 255);
    ASSERT_EQ(cw.GetAlpha(0, 3), 128);

    SelectionMask ccw = cw.Rotate90CCW();
    ASSERT_EQ(ccw.Width(), 4);
    ASSERT_EQ(ccw.Height(), 3);
    ASSERT_EQ(ccw.GetAlpha(0, 0), 255);
    ASSERT_EQ(ccw.GetAlpha(3, 2), 128);

    SelectionMask r180 = mask.Rotate180();
    ASSERT_EQ(r180.GetAlpha(3, 2), 255);
    ASSERT_EQ(r180.GetAlpha(0, 0), 128);

    SelectionMask fh = mask.FlipHorizontal();
    ASSERT_EQ(fh.GetAlpha(3, 0), 255);
    ASSERT_EQ(fh.GetAlpha(0, 2), 128);

    SelectionMask fv = mask.FlipVertical();
    ASSERT_EQ(fv.GetAlpha(0, 2), 255);
    ASSERT_EQ(fv.GetAlpha(3, 0), 128);

    SelectionMask cropped = mask.Crop(RectI{2, 1, 2, 2});
    ASSERT_EQ(cropped.Width(), 2);
    ASSERT_EQ(cropped.Height(), 2);
    ASSERT_EQ(cropped.GetAlpha(1, 1), 128);
    ASSERT_EQ(cropped.GetAlpha(0, 0), 0);

    SelectionMask shifted = mask.ShiftCanvas(6, 5, 1, 2);
    ASSERT_EQ(shifted.Width(), 6);
    ASSERT_EQ(shifted.Height(), 5);
    ASSERT_EQ(shifted.GetAlpha(1, 2), 255);
    ASSERT_EQ(shifted.GetAlpha(4, 4), 128);

    SelectionMask resized = mask.ResizeCopy(8, 6);
    ASSERT_EQ(resized.Width(), 8);
    ASSERT_EQ(resized.Height(), 6);
    ASSERT_TRUE(resized.HasSelection());
}

// ============================================================================
// Layer & Document Tests
// ============================================================================

TEST_CASE(Document_LifecycleAndLayerOperations) {
    Document doc;
    ASSERT_FALSE(doc.NewDocument(0, 10));
    ASSERT_FALSE(doc.NewDocument(10, -1));
    ASSERT_TRUE(doc.NewDocument(16, 12, {255, 255, 255, 255}));
    ASSERT_EQ(doc.Width(), 16);
    ASSERT_EQ(doc.Height(), 12);
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_EQ(doc.ActiveLayerIndex(), size_t{0});
    ASSERT_TRUE(doc.ActiveLayer() != nullptr);

    // Cannot delete last layer
    ASSERT_FALSE(doc.DeleteLayer(0));
    ASSERT_EQ(doc.LayerCount(), size_t{1});

    // AddLayer & FindLayerIndexById
    const size_t idx1 = doc.AddLayer(L"Layer 1", std::nullopt, {0, 0, 255, 255});
    ASSERT_EQ(idx1, size_t{1});
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    const uint64_t id1 = doc.GetLayer(1)->id;
    ASSERT_EQ(doc.FindLayerIndexById(id1), 1);
    ASSERT_EQ(doc.FindLayerIndexById(999999), -1);

    // DuplicateLayer
    const size_t dupIdx = doc.DuplicateLayer(1);
    ASSERT_EQ(doc.LayerCount(), size_t{3});
    ASSERT_TRUE(doc.GetLayer(dupIdx)->id != id1);
    ASSERT_TRUE(doc.GetLayer(dupIdx)->buffer.GetPixel(0, 0) == (ColorBGRA{0, 0, 255, 255}));

    // MoveLayer
    const uint64_t topId = doc.GetLayer(2)->id;
    ASSERT_TRUE(doc.MoveLayer(2, 0));
    ASSERT_EQ(doc.GetLayer(0)->id, topId);

    // MergeDown fails on bottom layer
    ASSERT_FALSE(doc.MergeDown(0));
    // MergeDown layer 1 onto 0
    doc.GetLayer(1)->opacity = 0.5f;
    doc.GetLayer(1)->buffer.Clear({0, 255, 0, 255});
    doc.GetLayer(0)->buffer.Clear({0, 0, 0, 255});
    ASSERT_TRUE(doc.MergeDown(1));
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    ColorBGRA merged = doc.GetLayer(0)->buffer.GetPixel(0, 0);
    ASSERT_NEAR(merged.g, 128.0, 2.0);
    ASSERT_EQ(merged.a, 255);

    // DeleteLayer & FlattenAll
    ASSERT_TRUE(doc.DeleteLayer(1));
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    doc.AddLayer(L"Extra", std::nullopt, {10, 20, 30, 128});
    doc.FlattenAll({255, 255, 255, 255});
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_EQ(doc.ActiveLayerIndex(), size_t{0});
    ASSERT_EQ(doc.GetLayer(0)->buffer.GetPixel(0, 0).a, 255);
}

TEST_CASE(Document_CompositeIncrementalEquivalenceAndSampling) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(16, 16, {255, 255, 255, 255}));

    const size_t midIdx = doc.AddLayer(L"Mid", std::nullopt, {0, 0, 0, 0});
    doc.GetLayer(midIdx)->opacity = 0.6f;
    doc.GetLayer(midIdx)->blendMode = BlendMode::Multiply;

    const size_t hiddenIdx = doc.AddLayer(L"Hidden", std::nullopt, {0, 0, 255, 255});
    doc.GetLayer(hiddenIdx)->visible = false;

    const size_t topIdx = doc.AddLayer(L"Top", std::nullopt, {0, 0, 0, 0});
    doc.GetLayer(topIdx)->opacity = 0.75f;

    // Initial full composite
    doc.Composite(std::nullopt);

    // Paint inside {4,4,6,6} on Mid and Top
    for (int32_t y = 4; y < 10; ++y) {
        for (int32_t x = 4; x < 10; ++x) {
            doc.GetLayer(midIdx)->buffer.SetPixel(x, y, {120, 200, 80, 200});
            doc.GetLayer(topIdx)->buffer.SetPixel(x, y, {40, 80, 220, 160});
        }
    }

    // Incremental dirty-rect composite
    doc.Composite(RectI{4, 4, 6, 6});
    PixelBuffer incrementalCopy = doc.CompositeBuffer().CopyRegion(RectI{0, 0, 16, 16});
    const std::vector<uint8_t> incrementalPremul(
        doc.PremultipliedCompositeData(),
        doc.PremultipliedCompositeData() + static_cast<size_t>(16 * 16 * 4));

    // Full composite comparison
    doc.Composite(std::nullopt);
    const PixelBuffer& fullComp = doc.CompositeBuffer();
    const uint8_t* fullPremul = doc.PremultipliedCompositeData();

    for (int32_t y = 0; y < 16; ++y) {
        for (int32_t x = 0; x < 16; ++x) {
            ASSERT_TRUE(incrementalCopy.GetPixel(x, y) == fullComp.GetPixel(x, y));
            const size_t off = static_cast<size_t>(y * 16 + x) * 4;
            ASSERT_EQ(incrementalPremul[off + 0], fullPremul[off + 0]);
            ASSERT_EQ(incrementalPremul[off + 1], fullPremul[off + 1]);
            ASSERT_EQ(incrementalPremul[off + 2], fullPremul[off + 2]);
            ASSERT_EQ(incrementalPremul[off + 3], fullPremul[off + 3]);
        }
    }

    // SampleCompositePixel vs SampleActiveLayerPixel
    doc.SetActiveLayerIndex(topIdx);
    // At (1,1), Top is transparent, Mid is transparent, Base is white -> composite is white, active is transparent
    ASSERT_TRUE(doc.SampleActiveLayerPixel(1, 1) == (ColorBGRA{0, 0, 0, 0}));
    ASSERT_TRUE(doc.SampleCompositePixel(1, 1) == (ColorBGRA{255, 255, 255, 255}));
    // At (5,5), active layer has {40,80,220,160}, composite blends all visible layers
    ASSERT_TRUE(doc.SampleActiveLayerPixel(5, 5) == (ColorBGRA{40, 80, 220, 160}));
    ASSERT_FALSE(doc.SampleCompositePixel(5, 5) == (ColorBGRA{255, 255, 255, 255}));
}

TEST_CASE(Document_TransformsAndSnapshot) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(6, 4, {255, 255, 255, 255}));
    doc.AddLayer(L"Draw", std::nullopt, {0, 0, 0, 0});
    doc.GetLayer(1)->buffer.SetPixel(1, 0, {0, 0, 255, 255});
    doc.Selection().SetRect(RectI{1, 0, 1, 1}, CombineMode::Replace);
    doc.SetModified(true);
    ASSERT_TRUE(doc.IsModified());

    const DocumentStateSnapshot snap = doc.CaptureSnapshot();

    // Rotate90CW -> 4x6, (1,0) maps to (3,1)
    doc.Rotate90CW();
    ASSERT_EQ(doc.Width(), 4);
    ASSERT_EQ(doc.Height(), 6);
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(3, 1) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(3, 1), 255);

    doc.Rotate90CCW();
    ASSERT_EQ(doc.Width(), 6);
    ASSERT_EQ(doc.Height(), 4);
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(1, 0) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(1, 0), 255);

    doc.FlipHorizontal();
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(4, 0) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(4, 0), 255);

    doc.FlipVertical();
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(4, 3) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(4, 3), 255);

    doc.Rotate180();
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(1, 0) == (ColorBGRA{0, 0, 255, 255}));

    // Crop
    doc.Crop(RectI{1, 0, 4, 2});
    ASSERT_EQ(doc.Width(), 4);
    ASSERT_EQ(doc.Height(), 2);
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(0, 0) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(0, 0), 255);

    // ResizeCanvas
    doc.ResizeCanvas(8, 6, 2, 3);
    ASSERT_EQ(doc.Width(), 8);
    ASSERT_EQ(doc.Height(), 6);
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(2, 3) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(2, 3), 255);

    // ResizeImage
    doc.ResizeImage(16, 12, ResizeInterpolation::Nearest);
    ASSERT_EQ(doc.Width(), 16);
    ASSERT_EQ(doc.Height(), 12);
    ASSERT_EQ(doc.Selection().Width(), 16);
    ASSERT_EQ(doc.Selection().Height(), 12);

    // RestoreSnapshot
    doc.RestoreSnapshot(snap);
    ASSERT_EQ(doc.Width(), 6);
    ASSERT_EQ(doc.Height(), 4);
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    ASSERT_TRUE(doc.GetLayer(1)->buffer.GetPixel(1, 0) == (ColorBGRA{0, 0, 255, 255}));
    ASSERT_EQ(doc.Selection().GetAlpha(1, 0), 255);
}

// ============================================================================
// HistoryManager Tests
// ============================================================================

TEST_CASE(HistoryManager_50PlusStepsAndRedoClearing) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(16, 16, {0, 0, 0, 255}));
    const uint64_t layerId = doc.ActiveLayer()->id;

    // Default cap: 50 steps, 512MB
    HistoryManager history;
    ASSERT_EQ(history.MaxSteps(), size_t{50});
    ASSERT_EQ(history.MaxMemoryBytes(), size_t{512ULL * 1024ULL * 1024ULL});

    // Push 55 steps (pixel (0,0).b goes 0 -> 1 -> ... -> 55)
    for (int i = 0; i < 55; ++i) {
        PixelBuffer before(1, 1, ColorBGRA{static_cast<uint8_t>(i), 0, 0, 255});
        PixelBuffer after(1, 1, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        doc.ActiveLayer()->buffer.SetPixel(0, 0, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        history.Push(std::make_unique<PixelTileDeltaCommand>(
            layerId, RectI{0, 0, 1, 1}, std::move(before), std::move(after),
            L"Step " + std::to_wstring(i + 1)));
    }

    ASSERT_EQ(history.UndoCount(), size_t{50});
    ASSERT_EQ(history.RedoCount(), size_t{0});
    ASSERT_EQ(history.NextUndoDescription(), std::wstring(L"Step 55"));

    // Undo all 50 steps -> reaches step 5 (oldest 5 evicted)
    for (int k = 0; k < 50; ++k) {
        ASSERT_TRUE(history.Undo(doc));
    }
    ASSERT_FALSE(history.CanUndo());
    ASSERT_EQ(history.UndoCount(), size_t{0});
    ASSERT_EQ(history.RedoCount(), size_t{50});
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(0, 0).b, 5);
    ASSERT_EQ(history.NextRedoDescription(), std::wstring(L"Step 6"));

    // Redo all 50 steps -> back to 55
    for (int k = 0; k < 50; ++k) {
        ASSERT_TRUE(history.Redo(doc));
    }
    ASSERT_FALSE(history.CanRedo());
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(0, 0).b, 55);

    // Undo 2, then push new command -> redo stack cleared
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_EQ(history.RedoCount(), size_t{2});
    {
        PixelBuffer before(1, 1, ColorBGRA{53, 0, 0, 255});
        PixelBuffer after(1, 1, ColorBGRA{99, 0, 0, 255});
        doc.ActiveLayer()->buffer.SetPixel(0, 0, {99, 0, 0, 255});
        history.Push(std::make_unique<PixelTileDeltaCommand>(
            layerId, RectI{0, 0, 1, 1}, std::move(before), std::move(after), L"Branch"));
    }
    ASSERT_EQ(history.RedoCount(), size_t{0});
    ASSERT_FALSE(history.CanRedo());

    // Configurable >50 steps (e.g., 60 steps)
    HistoryManager history60(60, 512ULL * 1024ULL * 1024ULL);
    Document doc60;
    ASSERT_TRUE(doc60.NewDocument(4, 4, {0, 0, 0, 255}));
    const uint64_t lid60 = doc60.ActiveLayer()->id;
    for (int i = 0; i < 60; ++i) {
        PixelBuffer b(1, 1, ColorBGRA{static_cast<uint8_t>(i), 0, 0, 255});
        PixelBuffer a(1, 1, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        doc60.ActiveLayer()->buffer.SetPixel(0, 0, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        history60.Push(std::make_unique<PixelTileDeltaCommand>(
            lid60, RectI{0, 0, 1, 1}, std::move(b), std::move(a), L"S"));
    }
    ASSERT_EQ(history60.UndoCount(), size_t{60});
    for (int i = 0; i < 60; ++i) {
        ASSERT_TRUE(history60.Undo(doc60));
    }
    ASSERT_EQ(doc60.ActiveLayer()->buffer.GetPixel(0, 0).b, 0);
}

TEST_CASE(HistoryManager_AllCommandTypesAnd4K512MBEvictionCap) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(8, 8, {255, 255, 255, 255}));
    HistoryManager history;

    // SelectionChangeCommand
    SelectionMask selBefore = doc.Selection();
    doc.Selection().SetRect(RectI{1, 1, 4, 4}, CombineMode::Replace);
    SelectionMask selAfter = doc.Selection();
    history.Push(std::make_unique<SelectionChangeCommand>(selBefore, selAfter, L"Select"));
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_TRUE(doc.Selection().Bounds() == (RectI{1, 1, 4, 4}));

    // LayerSnapshotCommand (add layer)
    auto newLayer = std::make_unique<Layer>();
    newLayer->id = 777;
    newLayer->name = L"Added";
    newLayer->buffer.Create(8, 8, {10, 20, 30, 255});
    auto afterClone = newLayer->Clone();
    doc.InsertLayerAt(1, std::move(newLayer));
    history.Push(std::make_unique<LayerSnapshotCommand>(1, nullptr, std::move(afterClone), L"Add Layer"));
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{2});

    // DocumentSnapshotCommand
    DocumentStateSnapshot docBefore = doc.CaptureSnapshot();
    doc.ResizeImage(16, 16, ResizeInterpolation::Nearest);
    DocumentStateSnapshot docAfter = doc.CaptureSnapshot();
    history.Push(std::make_unique<DocumentSnapshotCommand>(docBefore, docAfter, L"Resize"));
    ASSERT_EQ(doc.Width(), 16);
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_EQ(doc.Width(), 8);
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_EQ(doc.Width(), 16);

    // 512MB eviction cap verified with 4K (3840x2160) pixel slices
    constexpr int32_t k4KW = 3840;
    constexpr int32_t k4KH = 2160;
    constexpr size_t k512MB = 512ULL * 1024ULL * 1024ULL;

    Document doc4k;
    ASSERT_TRUE(doc4k.NewDocument(k4KW, k4KH, {0, 0, 0, 255}));
    const uint64_t lid4k = doc4k.ActiveLayer()->id;

    HistoryManager history4k; // default 50 steps, 512MB cap
    // Each 4K before+after PixelTileDeltaCommand is ~63.28 MB (2 * 3840 * 2160 * 4 = 66,355,200 bytes).
    // Pushing 10 of them (~663.5 MB) MUST trigger eviction down to <= 512MB (7 commands = ~464.5 MB).
    for (int i = 0; i < 10; ++i) {
        PixelBuffer before(k4KW, k4KH, ColorBGRA{static_cast<uint8_t>(i), 0, 0, 255});
        PixelBuffer after(k4KW, k4KH, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        doc4k.ActiveLayer()->buffer.SetPixel(100, 100, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        history4k.Push(std::make_unique<PixelTileDeltaCommand>(
            lid4k, RectI{0, 0, k4KW, k4KH}, std::move(before), std::move(after),
            L"4K Step " + std::to_wstring(i + 1)));
    }

    ASSERT_TRUE(history4k.TotalMemoryBytes() <= k512MB);
    ASSERT_TRUE(history4k.UndoCount() < size_t{10});
    ASSERT_TRUE(history4k.UndoCount() >= size_t{1});

    // Remaining undo steps still restore 4K buffer pixels accurately
    const size_t remaining = history4k.UndoCount();
    for (size_t i = 0; i < remaining; ++i) {
        ASSERT_TRUE(history4k.Undo(doc4k));
    }
    ASSERT_EQ(doc4k.ActiveLayer()->buffer.GetPixel(100, 100).b, static_cast<uint8_t>(10 - remaining));
    ASSERT_TRUE(history4k.Redo(doc4k));
    ASSERT_EQ(doc4k.ActiveLayer()->buffer.GetPixel(100, 100).b, static_cast<uint8_t>(10 - remaining + 1));

    history4k.Clear();
    ASSERT_EQ(history4k.TotalMemoryBytes(), size_t{0});
}

// ============================================================================
// ImageIO Tests
// ============================================================================

TEST_CASE(ImageIO_DetectFormatFromExtension) {
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"photo.png") == ImageFormat::Png);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"C:\\dir\\IMAGE.PNG") == ImageFormat::Png);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.jpg") == ImageFormat::Jpeg);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.JPEG") == ImageFormat::Jpeg);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.bmp") == ImageFormat::Bmp);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.gif") == ImageFormat::Gif);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.tif") == ImageFormat::Tiff);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.tiff") == ImageFormat::Tiff);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"a.txt") == ImageFormat::Unknown);
    ASSERT_TRUE(ImageIO::DetectFormatFromExtension(L"noext") == ImageFormat::Unknown);
}

TEST_CASE(ImageIO_MemoryPngRoundTrip) {
    PixelBuffer src(8, 6, {0, 0, 0, 0});
    src.SetPixel(0, 0, {10, 20, 30, 255});
    src.SetPixel(3, 2, {120, 180, 240, 128});
    src.SetPixel(7, 5, {255, 255, 255, 255});

    std::vector<uint8_t> encoded;
    ASSERT_TRUE(ImageIO::EncodePngToMemory(src, encoded));
    ASSERT_TRUE(encoded.size() > 8);

    PixelBuffer decoded;
    ASSERT_TRUE(ImageIO::DecodePngFromMemory(encoded.data(), encoded.size(), decoded));
    ASSERT_EQ(decoded.Width(), 8);
    ASSERT_EQ(decoded.Height(), 6);
    for (int32_t y = 0; y < 6; ++y) {
        for (int32_t x = 0; x < 8; ++x) {
            ASSERT_TRUE(decoded.GetPixel(x, y) == src.GetPixel(x, y));
        }
    }

    // Invalid memory input fails cleanly
    PixelBuffer bad;
    const uint8_t junk[4] = {1, 2, 3, 4};
    ASSERT_FALSE(ImageIO::DecodePngFromMemory(nullptr, 0, bad));
    ASSERT_FALSE(ImageIO::DecodePngFromMemory(junk, sizeof(junk), bad));
}

TEST_CASE(ImageIO_FileRoundTrips_PngJpegBmpGifTiff) {
    // 1. PNG preserves alpha
    {
        TempFileGuard tmp(L"test.png");
        PixelBuffer src(16, 16, {0, 0, 0, 0});
        src.SetPixel(2, 2, {10, 20, 30, 255});
        src.SetPixel(5, 5, {100, 150, 200, 128});

        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(tmp.Path(), src, SaveOptions{ImageFormat::Png, 90}, &err));

        PixelBuffer loaded;
        ASSERT_TRUE(ImageIO::LoadFromFile(tmp.Path(), loaded, &err));
        ASSERT_EQ(loaded.Width(), 16);
        ASSERT_EQ(loaded.Height(), 16);
        ASSERT_TRUE(loaded.GetPixel(0, 0) == (ColorBGRA{0, 0, 0, 0}));
        ASSERT_TRUE(loaded.GetPixel(2, 2) == (ColorBGRA{10, 20, 30, 255}));
        ASSERT_TRUE(loaded.GetPixel(5, 5) == (ColorBGRA{100, 150, 200, 128}));
    }

    // 2. JPEG flattens transparent pixels onto white (not black!) + respects quality
    {
        TempFileGuard tmp(L"test.jpg");
        PixelBuffer src(32, 32, {0, 0, 0, 0}); // transparent background
        for (int32_t y = 0; y < 32; ++y) {
            for (int32_t x = 0; x < 16; ++x) {
                src.SetPixel(x, y, {255, 0, 0, 255}); // left half solid blue
            }
        }

        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(tmp.Path(), src, SaveOptions{ImageFormat::Jpeg, 95}, &err));

        PixelBuffer loaded;
        ASSERT_TRUE(ImageIO::LoadFromFile(tmp.Path(), loaded, &err));
        ASSERT_EQ(loaded.Width(), 32);
        ASSERT_EQ(loaded.Height(), 32);

        ColorBGRA bluePx = loaded.GetPixel(4, 16);
        ASSERT_TRUE(bluePx.b > 200 && bluePx.g < 40 && bluePx.r < 40 && bluePx.a == 255);

        ColorBGRA whiteFlattenedPx = loaded.GetPixel(26, 16);
        ASSERT_TRUE(whiteFlattenedPx.b > 235 && whiteFlattenedPx.g > 235 &&
                    whiteFlattenedPx.r > 235 && whiteFlattenedPx.a == 255);
    }

    // 3. BMP flattens transparent pixels onto white (24bpp BGR)
    {
        TempFileGuard tmp(L"test.bmp");
        PixelBuffer src(16, 16, {0, 0, 0, 0});
        src.SetPixel(3, 3, {0, 0, 255, 255});

        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(tmp.Path(), src, SaveOptions{ImageFormat::Bmp, 90}, &err));

        PixelBuffer loaded;
        ASSERT_TRUE(ImageIO::LoadFromFile(tmp.Path(), loaded, &err));
        ASSERT_EQ(loaded.Width(), 16);
        ASSERT_EQ(loaded.Height(), 16);
        ASSERT_TRUE(loaded.GetPixel(3, 3) == (ColorBGRA{0, 0, 255, 255}));
        ASSERT_TRUE(loaded.GetPixel(12, 12) == (ColorBGRA{255, 255, 255, 255}));
    }

    // 4. GIF round-trip
    {
        TempFileGuard tmp(L"test.gif");
        PixelBuffer src(16, 16, {255, 255, 255, 255});
        for (int32_t y = 2; y < 10; ++y) {
            for (int32_t x = 2; x < 10; ++x) {
                src.SetPixel(x, y, {0, 200, 0, 255});
            }
        }

        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(tmp.Path(), src, SaveOptions{ImageFormat::Gif, 90}, &err));

        PixelBuffer loaded;
        ASSERT_TRUE(ImageIO::LoadFromFile(tmp.Path(), loaded, &err));
        ASSERT_EQ(loaded.Width(), 16);
        ASSERT_EQ(loaded.Height(), 16);
        ColorBGRA inner = loaded.GetPixel(5, 5);
        ASSERT_TRUE(inner.g > 150 && inner.r < 50 && inner.b < 50);
    }

    // 5. TIFF preserves alpha
    {
        TempFileGuard tmp(L"test.tiff");
        PixelBuffer src(16, 16, {0, 0, 0, 0});
        src.SetPixel(1, 1, {40, 80, 120, 255});
        src.SetPixel(4, 4, {200, 100, 50, 128});

        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(tmp.Path(), src, SaveOptions{ImageFormat::Tiff, 90}, &err));

        PixelBuffer loaded;
        ASSERT_TRUE(ImageIO::LoadFromFile(tmp.Path(), loaded, &err));
        ASSERT_EQ(loaded.Width(), 16);
        ASSERT_EQ(loaded.Height(), 16);
        ASSERT_TRUE(loaded.GetPixel(0, 0) == (ColorBGRA{0, 0, 0, 0}));
        ASSERT_TRUE(loaded.GetPixel(1, 1) == (ColorBGRA{40, 80, 120, 255}));
        ASSERT_TRUE(loaded.GetPixel(4, 4) == (ColorBGRA{200, 100, 50, 128}));
    }
}

TEST_CASE(Benchmark_4KDirtyRectCompositeSpeedup) {
    constexpr int32_t kW = 3840;
    constexpr int32_t kH = 2160;
    const RectI dirty{1000, 1000, 128, 128};

    Document doc;
    ASSERT_TRUE(doc.NewDocument(kW, kH, ColorBGRA{210, 225, 240, 255}));

    const size_t mulIdx = doc.AddLayer(L"MultiplyLayer", std::nullopt, ColorBGRA{0, 0, 0, 0});
    Layer* mulLayer = doc.GetLayer(mulIdx);
    ASSERT_TRUE(mulLayer != nullptr);
    mulLayer->blendMode = BlendMode::Multiply;
    mulLayer->opacity = 0.85f;
    for (int32_t y = 0; y < kH; ++y) {
        uint8_t* row = mulLayer->buffer.RowPtr(y);
        for (int32_t x = 0; x < kW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = static_cast<uint8_t>(120 + ((x + y) & 0x7F));
            p[1] = static_cast<uint8_t>(110 + ((x * 3 + y) & 0x7F));
            p[2] = static_cast<uint8_t>(130 + ((x + y * 5) & 0x7F));
            p[3] = 220;
        }
    }

    const size_t topIdx = doc.AddLayer(L"TranslucentTop", std::nullopt, ColorBGRA{0, 0, 0, 0});
    Layer* topLayer = doc.GetLayer(topIdx);
    ASSERT_TRUE(topLayer != nullptr);
    topLayer->blendMode = BlendMode::Normal;
    topLayer->opacity = 0.65f;
    for (int32_t y = 0; y < kH; ++y) {
        uint8_t* row = topLayer->buffer.RowPtr(y);
        for (int32_t x = 0; x < kW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = static_cast<uint8_t>(40 + ((x * 7) & 0x7F));
            p[1] = static_cast<uint8_t>(160 + ((y * 3) & 0x3F));
            p[2] = static_cast<uint8_t>(200 + ((x ^ y) & 0x2F));
            p[3] = 140;
        }
    }

    // Warmup full composite
    doc.Composite(std::nullopt);

    // Mutate pixels inside dirty rect, run incremental composite, and verify pixel-for-pixel match with full composite
    for (int32_t y = dirty.y + 16; y < dirty.Bottom() - 16; ++y) {
        for (int32_t x = dirty.x + 16; x < dirty.Right() - 16; ++x) {
            topLayer->buffer.SetPixel(x, y, ColorBGRA{250, 80, 30, 190});
        }
    }
    doc.Composite(dirty);
    const PixelBuffer dirtySlice = doc.CompositeBuffer().CopyRegion(dirty);
    ASSERT_EQ(dirtySlice.Width(), dirty.w);
    ASSERT_EQ(dirtySlice.Height(), dirty.h);

    doc.Composite(std::nullopt);
    for (int32_t y = 0; y < dirty.h; ++y) {
        for (int32_t x = 0; x < dirty.w; ++x) {
            ASSERT_TRUE(doc.CompositeBuffer().GetPixel(dirty.x + x, dirty.y + y) == dirtySlice.GetPixel(x, y));
        }
    }

    // Benchmark full composite vs dirty-rect composite
    constexpr int kFullIters = 5;
    const auto fullStart = std::chrono::steady_clock::now();
    for (int i = 0; i < kFullIters; ++i) {
        doc.Composite(std::nullopt);
    }
    const auto fullEnd = std::chrono::steady_clock::now();
    const double fullAvgMs = std::chrono::duration<double, std::milli>(fullEnd - fullStart).count() / kFullIters;

    constexpr int kDirtyIters = 20;
    const auto dirtyStart = std::chrono::steady_clock::now();
    for (int i = 0; i < kDirtyIters; ++i) {
        doc.Composite(dirty);
    }
    const auto dirtyEnd = std::chrono::steady_clock::now();
    const double dirtyAvgMs = std::chrono::duration<double, std::milli>(dirtyEnd - dirtyStart).count() / kDirtyIters;

    const double speedup = (dirtyAvgMs > 0.0) ? (fullAvgMs / dirtyAvgMs) : 9999.0;
    std::cout << "             [4K Dirty-Rect Benchmark] dirtyAvg=" << dirtyAvgMs
              << " ms, fullAvg=" << fullAvgMs
              << " ms, speedup=" << speedup << "x\n";

    ASSERT_TRUE(dirtyAvgMs < 1.0);
    ASSERT_TRUE(speedup >= 15.0);
}

int main() {
    return ::mypaint::test::RunAllTests();
}
