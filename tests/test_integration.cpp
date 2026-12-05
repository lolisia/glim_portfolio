#include "TestHarness.h"

#include "ui/Theme.h"
#include "ui/LayoutMetrics.h"
#include "ui/controls/ControlMath.h"

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/ImageIO.h"
#include "core/Layer.h"
#include "core/PixelBuffer.h"
#include "core/SelectionMask.h"
#include "core/Types.h"

#include "tools/BrushTool.h"
#include "tools/FillTool.h"
#include "tools/ITool.h"
#include "tools/MagicWandTool.h"
#include "tools/PickerZoomTool.h"
#include "tools/SelectTool.h"
#include "tools/ShapeTool.h"
#include "tools/TextTool.h"

#include "vision/ColorSpace.h"
#include "vision/GCGraph.h"
#include "vision/GMM.h"
#include "vision/GrabCutEngine.h"
#include "vision/RemoveBgWorker.h"

#include "Resource.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace mypaint::core;
using namespace mypaint::tools;
using namespace mypaint::vision;
using namespace mypaint::ui;
using namespace mypaint::ui::controls;

namespace {

constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkDelete = 0x2E;
constexpr uint32_t kVkI = 0x49;

class TempFileGuard {
public:
    explicit TempFileGuard(const std::wstring& filename) {
        const auto uniqueId = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path dir = std::filesystem::temp_directory_path();
        m_path = (dir / (L"mypaint_integ_" + std::to_wstring(uniqueId) + L"_" + filename)).wstring();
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

class StubTextRasterizer final : public ITextRasterizer {
public:
    int callCount = 0;
    std::wstring lastText;

    PixelBuffer Rasterize(
        const std::wstring& text,
        const std::wstring& fontFamily,
        float fontSizePt,
        bool bold,
        bool italic,
        bool underline,
        ColorBGRA color,
        int32_t maxWidthPx,
        int32_t maxHeightPx) override {
        (void)fontFamily;
        (void)fontSizePt;
        (void)bold;
        (void)italic;
        (void)underline;
        ++callCount;
        lastText = text;

        const int32_t w = (std::max)(8, (std::min)(maxWidthPx, 48));
        const int32_t h = (std::max)(8, (std::min)(maxHeightPx, 24));
        PixelBuffer buf;
        buf.Create(w, h, ColorBGRA{0, 0, 0, 0});
        for (int32_t y = 2; y < h - 2; ++y) {
            for (int32_t x = 2; x < w - 2; ++x) {
                buf.SetPixel(x, y, color);
            }
        }
        return buf;
    }
};

bool BuffersEqual(const PixelBuffer& a, const PixelBuffer& b) {
    if (a.Width() != b.Width() || a.Height() != b.Height()) {
        return false;
    }
    for (int32_t y = 0; y < a.Height(); ++y) {
        const uint8_t* ra = a.RowPtr(y);
        const uint8_t* rb = b.RowPtr(y);
        for (int32_t x = 0; x < a.Width() * 4; ++x) {
            if (ra[x] != rb[x]) {
                return false;
            }
        }
    }
    return true;
}

void FillRect(PixelBuffer& buf, RectI rect, ColorBGRA color) {
    const RectI clipped = rect.Intersect(RectI{0, 0, buf.Width(), buf.Height()});
    for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
        uint8_t* row = buf.RowPtr(y);
        for (int32_t x = clipped.x; x < clipped.Right(); ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = color.b;
            p[1] = color.g;
            p[2] = color.r;
            p[3] = color.a;
        }
    }
}

int CountNonEmptyPixels(const PixelBuffer& buf, RectI region) {
    int count = 0;
    const RectI clipped = region.Intersect(RectI{0, 0, buf.Width(), buf.Height()});
    for (int32_t y = clipped.y; y < clipped.Bottom(); ++y) {
        for (int32_t x = clipped.x; x < clipped.Right(); ++x) {
            if (buf.GetPixel(x, y).a > 0) {
                ++count;
            }
        }
    }
    return count;
}

size_t CountSelectedPixels(const SelectionMask& mask, uint8_t minAlpha = 1) {
    size_t count = 0;
    for (uint8_t a : mask.Data()) {
        if (a >= minAlpha) {
            ++count;
        }
    }
    return count;
}

double ComputeBinaryIoU(
    const std::vector<uint8_t>& alphaMask,
    const std::vector<uint8_t>& groundTruthFg,
    uint8_t threshold = 128) {
    if (alphaMask.size() != groundTruthFg.size() || alphaMask.empty()) {
        return 0.0;
    }
    size_t intersectionCount = 0;
    size_t unionCount = 0;
    for (size_t i = 0; i < alphaMask.size(); ++i) {
        const bool predFg = alphaMask[i] >= threshold;
        const bool trueFg = groundTruthFg[i] != 0;
        if (predFg && trueFg) {
            ++intersectionCount;
        }
        if (predFg || trueFg) {
            ++unionCount;
        }
    }
    if (unionCount == 0) {
        return 1.0;
    }
    return static_cast<double>(intersectionCount) / static_cast<double>(unionCount);
}

void MakeSyntheticRectScene(
    int32_t width,
    int32_t height,
    RectI fgRect,
    PixelBuffer& outImage,
    std::vector<uint8_t>& outGtFg) {
    ASSERT_TRUE(outImage.Create(width, height, ColorBGRA{220, 235, 240, 255}));
    outGtFg.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);

    for (int32_t y = 0; y < height; ++y) {
        uint8_t* row = outImage.RowPtr(y);
        uint8_t* gtRow = outGtFg.data() + static_cast<size_t>(y) * static_cast<size_t>(width);
        const uint8_t waveY = static_cast<uint8_t>((y * 7) % 15);
        for (int32_t x = 0; x < width; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            const uint8_t waveX = static_cast<uint8_t>((x * 5) % 13);
            if (fgRect.Contains(x, y)) {
                p[0] = static_cast<uint8_t>(25 + (waveX % 10));
                p[1] = static_cast<uint8_t>(45 + (waveY % 12));
                p[2] = static_cast<uint8_t>(210 + ((waveX + waveY) % 25));
                p[3] = 255;
                gtRow[x] = 1;
            } else {
                p[0] = static_cast<uint8_t>(205 + (waveX % 18));
                p[1] = static_cast<uint8_t>(180 + (waveY % 14));
                p[2] = static_cast<uint8_t>(40 + ((waveX + waveY) % 16));
                p[3] = 255;
            }
        }
    }
}

bool RectsOverlap(const RECT& a, const RECT& b) noexcept {
    if (a.right <= a.left || a.bottom <= a.top || b.right <= b.left || b.bottom <= b.top) {
        return false;
    }
    const long interLeft = (a.left > b.left) ? a.left : b.left;
    const long interTop = (a.top > b.top) ? a.top : b.top;
    const long interRight = (a.right < b.right) ? a.right : b.right;
    const long interBottom = (a.bottom < b.bottom) ? a.bottom : b.bottom;
    return (interRight > interLeft) && (interBottom > interTop);
}

long long RectArea(const RECT& r) noexcept {
    if (r.right <= r.left || r.bottom <= r.top) {
        return 0;
    }
    return static_cast<long long>(r.right - r.left) * static_cast<long long>(r.bottom - r.top);
}

} // namespace

// ============================================================================
// 1. Multi-Layer Drawing, Shapes, Fill, Text, Select & Document Transforms
// ============================================================================

TEST_CASE(Integration_MultiLayerDrawingShapesFillTextSelectAndTransforms) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(200, 160, ColorBGRA{255, 255, 255, 255}));
    const size_t artIdx = doc.AddLayer(L"Artwork", std::nullopt, ColorBGRA{0, 0, 0, 0});
    const size_t overlayIdx = doc.AddLayer(L"Overlay", std::nullopt, ColorBGRA{0, 0, 0, 0});
    ASSERT_EQ(doc.LayerCount(), size_t{3});
    ASSERT_TRUE(doc.SetActiveLayerIndex(artIdx));

    HistoryManager history;
    StubTextRasterizer textRasterizer;
    ToolContext ctx;
    ctx.doc = &doc;
    ctx.history = &history;
    ctx.primaryColor = ColorBGRA{220, 60, 20, 255};   // Blue-ish
    ctx.secondaryColor = ColorBGRA{40, 190, 60, 255}; // Green-ish
    ctx.textRasterizer = &textRasterizer;

    // 1. BrushTool: Pencil, Brush, Eraser on Artwork layer
    {
        BrushTool pencil(ToolId::Pencil);
        pencil.SetSize(2);
        pencil.SetAntiAlias(false);
        pencil.OnPointerDown(ctx, PointerEvent{{10.0f, 10.0f}, 0});
        pencil.OnPointerMove(ctx, PointerEvent{{40.0f, 10.0f}, 0});
        pencil.OnPointerUp(ctx, PointerEvent{{40.0f, 10.0f}, 0});
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(25, 10) == ctx.primaryColor);

        BrushTool brush(ToolId::Brush);
        brush.SetBrushStyle(BrushStyle::Round);
        brush.SetSize(10);
        brush.SetOpacity(1.0f);
        brush.OnPointerDown(ctx, PointerEvent{{20.0f, 25.0f}, 0});
        brush.OnPointerMove(ctx, PointerEvent{{60.0f, 25.0f}, 0});
        brush.OnPointerUp(ctx, PointerEvent{{60.0f, 25.0f}, 0});
        ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(40, 25).a, uint8_t{255});

        BrushTool eraser(ToolId::Eraser);
        eraser.SetSize(8);
        eraser.SetOpacity(1.0f);
        eraser.OnPointerDown(ctx, PointerEvent{{40.0f, 25.0f}, 0});
        eraser.OnPointerUp(ctx, PointerEvent{{40.0f, 25.0f}, 0});
        ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(40, 25).a, uint8_t{0});
        ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(22, 25).a, uint8_t{255});
    }

    // 2. ShapeTool (Rect -> FillTool inside Rect -> Ellipse, Star, Bezier, Polygon)
    {
        ShapeTool rectShape;
        rectShape.SetShapeKind(ShapeKind::Rectangle);
        rectShape.SetStrokeWidth(2);
        rectShape.SetHasStroke(true);
        rectShape.SetHasFill(false);
        rectShape.SetAntiAlias(false);
        rectShape.OnPointerDown(ctx, PointerEvent{{10.0f, 45.0f}, 0});
        rectShape.OnPointerMove(ctx, PointerEvent{{70.0f, 95.0f}, 0});
        rectShape.OnPointerUp(ctx, PointerEvent{{70.0f, 95.0f}, 0});

        // Fill inside the hollow rectangle using secondary color (right-click)
        FillTool fill;
        fill.SetTolerance(0);
        fill.OnPointerDown(ctx, PointerEvent{{40.0f, 70.0f}, 1});
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(40, 70) == ctx.secondaryColor);
        ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(5, 70).a, uint8_t{0});

        // Ellipse
        ShapeTool ellipse;
        ellipse.SetShapeKind(ShapeKind::Ellipse);
        ellipse.SetHasStroke(true);
        ellipse.SetHasFill(true);
        ellipse.SetStrokeWidth(2);
        ellipse.OnPointerDown(ctx, PointerEvent{{80.0f, 15.0f}, 0});
        ellipse.OnPointerMove(ctx, PointerEvent{{130.0f, 55.0f}, 0});
        ellipse.OnPointerUp(ctx, PointerEvent{{130.0f, 55.0f}, 0});
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(105, 35) == ctx.secondaryColor);

        // Star
        ShapeTool star;
        star.SetShapeKind(ShapeKind::Star);
        star.SetHasStroke(true);
        star.SetHasFill(true);
        star.SetStrokeWidth(2);
        star.OnPointerDown(ctx, PointerEvent{{140.0f, 15.0f}, 0});
        star.OnPointerMove(ctx, PointerEvent{{190.0f, 65.0f}, 0});
        star.OnPointerUp(ctx, PointerEvent{{190.0f, 65.0f}, 0});
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(165, 40) == ctx.secondaryColor);

        // BezierCurve (4-phase interaction)
        ShapeTool bezier;
        bezier.SetShapeKind(ShapeKind::BezierCurve);
        bezier.SetHasStroke(true);
        bezier.SetStrokeWidth(3);
        bezier.OnPointerDown(ctx, PointerEvent{{80.0f, 120.0f}, 0});
        bezier.OnPointerMove(ctx, PointerEvent{{180.0f, 120.0f}, 0});
        bezier.OnPointerUp(ctx, PointerEvent{{180.0f, 120.0f}, 0});
        bezier.OnPointerDown(ctx, PointerEvent{{105.0f, 75.0f}, 0});
        bezier.OnPointerUp(ctx, PointerEvent{{105.0f, 75.0f}, 0});
        bezier.OnPointerDown(ctx, PointerEvent{{155.0f, 75.0f}, 0});
        bezier.OnPointerUp(ctx, PointerEvent{{155.0f, 75.0f}, 0});
        ASSERT_FALSE(bezier.IsActive());
        ASSERT_TRUE(CountNonEmptyPixels(doc.ActiveLayer()->buffer, RectI{115, 80, 30, 25}) > 0);

        // Polygon + Return commit
        ShapeTool poly;
        poly.SetShapeKind(ShapeKind::Polygon);
        poly.SetHasStroke(true);
        poly.SetHasFill(true);
        poly.SetStrokeWidth(2);
        poly.OnPointerDown(ctx, PointerEvent{{10.0f, 110.0f}, 0});
        poly.OnPointerUp(ctx, PointerEvent{{10.0f, 110.0f}, 0});
        poly.OnPointerDown(ctx, PointerEvent{{60.0f, 110.0f}, 0});
        poly.OnPointerUp(ctx, PointerEvent{{60.0f, 110.0f}, 0});
        poly.OnPointerDown(ctx, PointerEvent{{35.0f, 145.0f}, 0});
        poly.OnPointerUp(ctx, PointerEvent{{35.0f, 145.0f}, 0});
        ASSERT_TRUE(poly.OnKeyDown(ctx, kVkReturn, false, false, false));
        ASSERT_FALSE(poly.IsActive());
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(35, 122) == ctx.secondaryColor);
    }

    // 3. TextTool + SelectTool (lift, move, scale, commit) on Overlay layer
    ASSERT_TRUE(doc.SetActiveLayerIndex(overlayIdx));
    {
        TextTool textTool;
        textTool.SetFontFamily(L"Consolas");
        textTool.SetFontSizePt(16.0f);
        textTool.OnPointerDown(ctx, PointerEvent{{20.0f, 80.0f}, 0});
        textTool.OnPointerMove(ctx, PointerEvent{{68.0f, 104.0f}, 0});
        textTool.OnPointerUp(ctx, PointerEvent{{68.0f, 104.0f}, 0});
        ASSERT_TRUE(textTool.OnChar(ctx, L'H'));
        ASSERT_TRUE(textTool.OnChar(ctx, L'i'));
        textTool.SetText(L"Studio");
        textTool.Commit(ctx);
        ASSERT_EQ(textRasterizer.callCount, 1);
        ASSERT_EQ(textRasterizer.lastText, std::wstring(L"Studio"));
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(30, 90) == ctx.primaryColor);

        // Select text region, lift, move (+40, +10), scale SE corner (+20, +12), commit
        SelectTool selTool(ToolId::SelectRect);
        selTool.SetInterpolation(ResizeInterpolation::Nearest);
        selTool.OnPointerDown(ctx, PointerEvent{{20.0f, 80.0f}, 0});
        selTool.OnPointerMove(ctx, PointerEvent{{68.0f, 104.0f}, 0});
        selTool.OnPointerUp(ctx, PointerEvent{{68.0f, 104.0f}, 0});
        ASSERT_TRUE(doc.Selection().HasSelection());

        // Lift & move
        selTool.OnPointerDown(ctx, PointerEvent{{30.0f, 90.0f}, 0});
        ASSERT_TRUE(selTool.HasFloatingSelection());
        selTool.OnPointerMove(ctx, PointerEvent{{70.0f, 100.0f}, 0});
        selTool.OnPointerUp(ctx, PointerEvent{{70.0f, 100.0f}, 0});
        ASSERT_EQ(selTool.FloatingRect(), (RectI{60, 90, 48, 24}));

        // Scale SE handle from (108, 114) to (128, 126) -> 68x36
        selTool.OnPointerDown(ctx, PointerEvent{{108.0f, 114.0f}, 0});
        selTool.OnPointerMove(ctx, PointerEvent{{128.0f, 126.0f}, 0});
        selTool.OnPointerUp(ctx, PointerEvent{{128.0f, 126.0f}, 0});
        ASSERT_EQ(selTool.FloatingRect(), (RectI{60, 90, 68, 36}));

        selTool.Commit(ctx);
        ASSERT_FALSE(selTool.HasFloatingSelection());
        ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(30, 90).a, uint8_t{0});
        ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(90, 108) == ctx.primaryColor);

        doc.Selection().Clear();
    }

    // Verify Composite before transforms combines Artwork + Overlay + White base
    doc.Composite();
    ASSERT_TRUE(doc.SampleCompositePixel(40, 70) == ctx.secondaryColor); // from Artwork Fill
    ASSERT_TRUE(doc.SampleCompositePixel(90, 108) == ctx.primaryColor);  // from Overlay scaled text
    ASSERT_TRUE(doc.SampleCompositePixel(2, 2) == (ColorBGRA{255, 255, 255, 255})); // base white

    // Undo/Redo check on last SelectTool Commit
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(30, 90) == ctx.primaryColor);
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(30, 90).a, uint8_t{0});
    ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(90, 108) == ctx.primaryColor);

    // 4. Document Transforms: Rotate90CW -> FlipHorizontal -> Crop -> ResizeImage
    // Anchor pixel at (90, 108) on Overlay is ctx.primaryColor on 200x160 canvas.
    // Rotate90CW: 200x160 -> 160x200; (90, 108) -> (160 - 1 - 108, 90) = (51, 90)
    doc.Rotate90CW();
    ASSERT_EQ(doc.Width(), 160);
    ASSERT_EQ(doc.Height(), 200);
    ASSERT_TRUE(doc.GetLayer(overlayIdx)->buffer.GetPixel(51, 90) == ctx.primaryColor);

    // FlipHorizontal: 160x200; (51, 90) -> (160 - 1 - 51, 90) = (108, 90)
    doc.FlipHorizontal();
    ASSERT_TRUE(doc.GetLayer(overlayIdx)->buffer.GetPixel(108, 90) == ctx.primaryColor);

    // Crop to {10, 10, 120, 100}: (108, 90) -> (98, 80)
    doc.Crop(RectI{10, 10, 120, 100});
    ASSERT_EQ(doc.Width(), 120);
    ASSERT_EQ(doc.Height(), 100);
    ASSERT_TRUE(doc.GetLayer(overlayIdx)->buffer.GetPixel(98, 80) == ctx.primaryColor);

    // ResizeImage to 60x50 Bilinear
    doc.ResizeImage(60, 50, ResizeInterpolation::Bilinear);
    ASSERT_EQ(doc.Width(), 60);
    ASSERT_EQ(doc.Height(), 50);
    ASSERT_EQ(doc.GetLayer(artIdx)->buffer.Width(), 60);
    ASSERT_EQ(doc.GetLayer(overlayIdx)->buffer.Height(), 50);

    doc.Composite();
    ASSERT_EQ(doc.CompositeBuffer().Width(), 60);
    ASSERT_EQ(doc.CompositeBuffer().Height(), 50);
    ASSERT_TRUE(doc.PremultipliedCompositeData() != nullptr);
    ASSERT_TRUE(doc.SampleCompositePixel(49, 40).a == 255);
}

// ============================================================================
// 2. Magic Wand + Selection Operations + Delete + Undo/Redo
// ============================================================================

TEST_CASE(Integration_MagicWandSelectionOpsAndUndoRedo) {
    const ColorBGRA bgColor{220, 180, 40, 255};
    const ColorBGRA subjectColor{20, 60, 230, 255};
    const ColorBGRA accentColor{40, 210, 40, 255};

    Document doc;
    ASSERT_TRUE(doc.NewDocument(120, 80, bgColor));
    PixelBuffer& buf = doc.ActiveLayer()->buffer;
    FillRect(buf, RectI{25, 15, 45, 45}, subjectColor);  // Main subject
    FillRect(buf, RectI{40, 30, 10, 10}, bgColor);       // Enclosed background island inside subject
    FillRect(buf, RectI{85, 20, 20, 20}, accentColor);   // Secondary green object
    doc.Composite();

    HistoryManager history;
    ToolContext ctx;
    ctx.doc = &doc;
    ctx.history = &history;

    MagicWandTool wand;

    // 1. Contiguous CIE Lab DeltaE76 on outer background (5, 5)
    wand.SetMetric(ColorDistanceMetric::CieLabDeltaE76);
    wand.SetContiguous(true);
    wand.SetTolerance(12);
    wand.SetFeatherPx(0.0f);
    wand.OnPointerDown(ctx, PointerEvent{{5.0f, 5.0f}, 0});
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(doc.Selection().GetAlpha(5, 5), uint8_t{255});
    ASSERT_EQ(doc.Selection().GetAlpha(45, 35), uint8_t{0}); // enclosed island NOT reached
    ASSERT_EQ(doc.Selection().GetAlpha(30, 20), uint8_t{0});

    // 2. Global RGB mode on outer background (5, 5) -> reaches enclosed island too
    wand.SetMetric(ColorDistanceMetric::RgbEuclidean);
    wand.SetContiguous(false);
    wand.SetTolerance(8);
    wand.OnPointerDown(ctx, PointerEvent{{5.0f, 5.0f}, 0});
    ASSERT_EQ(doc.Selection().GetAlpha(5, 5), uint8_t{255});
    ASSERT_EQ(doc.Selection().GetAlpha(45, 35), uint8_t{255}); // enclosed island selected globally
    ASSERT_EQ(doc.Selection().GetAlpha(30, 20), uint8_t{0});

    // 3. Feather check on subject
    wand.SetContiguous(true);
    wand.SetTolerance(0);
    wand.SetFeatherPx(3.0f);
    wand.OnPointerDown(ctx, PointerEvent{{30.0f, 20.0f}, 0});
    int partialAlphaCount = 0;
    for (uint8_t a : doc.Selection().Data()) {
        if (a >= 1 && a <= 254) {
            ++partialAlphaCount;
        }
    }
    ASSERT_TRUE(partialAlphaCount > 0);

    // 4. Crisp selection + Shift+Add + Alt+Subtract + Ctrl+Shift+I Invert
    wand.SetFeatherPx(0.0f);
    wand.SetContiguous(true);
    wand.SetTolerance(0);
    wand.OnPointerDown(ctx, PointerEvent{{30.0f, 20.0f}, 0}); // subject (45*45 - 10*10 = 1925 px)
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), size_t{1925});

    // Shift+Click Add green accent block (20*20 = 400 px -> 2325 px)
    PointerEvent shiftEv{{95.0f, 30.0f}, 0};
    shiftEv.shift = true;
    wand.OnPointerDown(ctx, shiftEv);
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), size_t{2325});
    ASSERT_EQ(doc.Selection().GetAlpha(95, 30), uint8_t{255});

    // Alt+Click Subtract green accent block -> back to 1925 px
    PointerEvent altEv{{95.0f, 30.0f}, 0};
    altEv.alt = true;
    wand.OnPointerDown(ctx, altEv);
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), size_t{1925});
    ASSERT_EQ(doc.Selection().GetAlpha(95, 30), uint8_t{0});

    // R2 #13: MagicWandTool::OnKeyDown duplicate removed; invert non-empty selection via SelectionMask::Invert() + SelectionChangeCommand -> 120*80 - 1925 = 7675 px
    ASSERT_FALSE(wand.OnKeyDown(ctx, kVkI, true, true, false));
    ASSERT_TRUE(doc.Selection().HasSelection());
    {
        SelectionMask before = doc.Selection();
        doc.Selection().Invert();
        SelectionMask after = doc.Selection();
        history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Invert Selection"));
    }
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), size_t{7675});
    ASSERT_EQ(doc.Selection().GetAlpha(5, 5), uint8_t{255});
    ASSERT_EQ(doc.Selection().GetAlpha(45, 35), uint8_t{255});
    ASSERT_EQ(doc.Selection().GetAlpha(30, 20), uint8_t{0});

    // 5. Delete selected background pixels, verify, Undo back to pre-delete state, Redo cleanly
    const PixelBuffer preDeleteBuf = doc.ActiveLayer()->buffer;
    SelectTool selTool(ToolId::SelectRect);
    ASSERT_TRUE(selTool.OnKeyDown(ctx, kVkDelete, false, false, false));

    // Background & enclosed island & accent erased; subject preserved
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(5, 5).a, uint8_t{0});
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(45, 35).a, uint8_t{0});
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(95, 30).a, uint8_t{0});
    ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(30, 20) == subjectColor);

    const PixelBuffer afterDeleteBuf = doc.ActiveLayer()->buffer;

    // Undo Delete -> restores exact pre-delete pixels
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(BuffersEqual(doc.ActiveLayer()->buffer, preDeleteBuf));
    ASSERT_TRUE(doc.ActiveLayer()->buffer.GetPixel(5, 5) == bgColor);

    // Redo Delete -> removes background again cleanly
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_TRUE(BuffersEqual(doc.ActiveLayer()->buffer, afterDeleteBuf));
    ASSERT_EQ(doc.ActiveLayer()->buffer.GetPixel(5, 5).a, uint8_t{0});
}

// ============================================================================
// 3. GrabCut Remove Background + FG/BG Refinement + Extract to New Layer
// ============================================================================

TEST_CASE(Integration_GrabCutRefinementExtractLayerAndUndoRedo) {
    // 960x720 (> 640px) scene testing AutoMarginRect -> MaskRefinement -> RemoveBgWorker -> ExtractSubjectToNewLayer
    const int32_t w = 960;
    const int32_t h = 720;
    Document doc;
    ASSERT_TRUE(doc.NewDocument(w, h, ColorBGRA{210, 180, 40, 255}));
    PixelBuffer& layerBuf = doc.ActiveLayer()->buffer;

    for (int32_t y = 0; y < h; ++y) {
        uint8_t* row = layerBuf.RowPtr(y);
        const int waveY = static_cast<int>(std::lround(16.0 * std::cos(static_cast<double>(y) * 0.04)));
        for (int32_t x = 0; x < w; ++x) {
            const int waveX = static_cast<int>(std::lround(16.0 * std::sin(static_cast<double>(x) * 0.04)));
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            p[0] = static_cast<uint8_t>(210 + waveX);
            p[1] = static_cast<uint8_t>(180 + waveY);
            p[2] = static_cast<uint8_t>(40 + (waveX + waveY) / 2);
            p[3] = 255;
        }
    }

    // Main multi-tone warm subject inside AutoMarginRect margins
    const RectI mainSubject{160, 140, 280, 400};
    for (int32_t y = mainSubject.y; y < mainSubject.Bottom(); ++y) {
        const int band = (y - mainSubject.y) / 80;
        const ColorBGRA c = (band == 0) ? ColorBGRA{25, 35, 225, 255}
                          : (band == 1) ? ColorBGRA{20, 95, 235, 255}
                          : (band == 2) ? ColorBGRA{30, 150, 235, 255}
                          : (band == 3) ? ColorBGRA{70, 50, 210, 255}
                                        : ColorBGRA{45, 70, 185, 255};
        for (int32_t x = mainSubject.x; x < mainSubject.Right(); ++x) {
            layerBuf.SetPixel(x, y, c);
        }
    }

    // Ambiguous border patch adjacent to subject whose color matches BG distribution so initial AutoMarginRect marks it BG
    const RectI ambiguousFgPatch{440, 260, 64, 64};
    FillRect(layerBuf, ambiguousFgPatch, ColorBGRA{210, 180, 40, 255});

    // Unwanted warm-ish patch that initial AutoMarginRect picks up as FG
    const RectI unwantedBgPatch{450, 430, 56, 56};
    FillRect(layerBuf, unwantedBgPatch, ColorBGRA{110, 100, 150, 255});

    const PixelBuffer originalLayerCopy = doc.GetLayer(0)->buffer;

    // Step 1: Initial AutoMarginRect GrabCut
    GrabCutParams initParams;
    initParams.mode = GrabCutInitMode::AutoMarginRect;
    initParams.iterations = 4;
    initParams.maxWorkingSide = 640;
    initParams.featherRadius = 0.0f;
    initParams.useJointBilateralRefine = false;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const GrabCutResult initRes = engine.Run(doc.ActiveLayer()->buffer, initParams, state);
    ASSERT_TRUE(initRes.success);
    ASSERT_TRUE(state.initialized);
    ASSERT_EQ(state.workW, 640);
    ASSERT_EQ(state.workH, 480);

    // Subject center is FG, outer margin is BG, ambiguous border patch initially BG, unwanted patch initially FG
    ASSERT_EQ(initRes.alphaMask[static_cast<size_t>(340) * w + 300], uint8_t{255});
    ASSERT_EQ(initRes.alphaMask[static_cast<size_t>(10) * w + 10], uint8_t{0});
    ASSERT_EQ(initRes.alphaMask[static_cast<size_t>(292) * w + 472], uint8_t{0});
    ASSERT_EQ(initRes.alphaMask[static_cast<size_t>(458) * w + 478], uint8_t{255});

    // Step 2: Paint FG/BG refinement trimap strokes + run async via RemoveBgWorker
    std::vector<TrimapLabel> trimap(static_cast<size_t>(w) * static_cast<size_t>(h), TrimapLabel::GC_PR_FGD);
    for (int32_t x = ambiguousFgPatch.x + 6; x < ambiguousFgPatch.Right() - 6; ++x) {
        trimap[static_cast<size_t>(291) * w + static_cast<size_t>(x)] = TrimapLabel::GC_FGD;
    }
    for (int32_t y = ambiguousFgPatch.y + 6; y < ambiguousFgPatch.Bottom() - 6; ++y) {
        trimap[static_cast<size_t>(y) * w + 471] = TrimapLabel::GC_FGD;
    }
    for (int32_t x = unwantedBgPatch.x + 6; x < unwantedBgPatch.Right() - 6; ++x) {
        trimap[static_cast<size_t>(457) * w + static_cast<size_t>(x)] = TrimapLabel::GC_BGD;
    }
    for (int32_t y = unwantedBgPatch.y + 6; y < unwantedBgPatch.Bottom() - 6; ++y) {
        trimap[static_cast<size_t>(y) * w + 477] = TrimapLabel::GC_BGD;
    }

    GrabCutParams refineParams = initParams;
    refineParams.mode = GrabCutInitMode::MaskRefinement;
    refineParams.iterations = 3;

    RemoveBgWorker worker;
    ASSERT_TRUE(worker.StartAsync(doc.ActiveLayer()->buffer, refineParams, state, trimap));
    worker.Wait();
    ASSERT_TRUE(worker.HasResult());

    GrabCutResult refinedRes;
    GrabCutSessionState refinedState;
    ASSERT_TRUE(worker.TakeResult(refinedRes, refinedState));
    ASSERT_TRUE(refinedRes.success);
    ASSERT_FALSE(refinedRes.cancelled);

    // Refined ambiguous patch flipped to FG, unwanted patch flipped to BG
    ASSERT_EQ(refinedRes.alphaMask[static_cast<size_t>(291) * w + 471], uint8_t{255});
    ASSERT_EQ(refinedRes.alphaMask[static_cast<size_t>(457) * w + 477], uint8_t{0});

    // Step 3: ExtractSubjectToNewLayer + Undo/Redo verification
    HistoryManager history;
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_TRUE(RemoveBgWorker::ExtractSubjectToNewLayer(doc, history, refinedRes.alphaMask));
    ASSERT_EQ(doc.LayerCount(), size_t{2});

    // Original layer completely preserved
    ASSERT_TRUE(BuffersEqual(doc.GetLayer(0)->buffer, originalLayerCopy));

    // Extracted layer preserves subject, zeroes background, includes refined FG patch & excludes refined BG patch
    const Layer* extracted = doc.GetLayer(1);
    ASSERT_TRUE(extracted != nullptr);
    ASSERT_EQ(extracted->buffer.GetPixel(300, 340).a, uint8_t{255});
    ASSERT_EQ(extracted->buffer.GetPixel(471, 291).a, uint8_t{255});
    ASSERT_EQ(extracted->buffer.GetPixel(477, 457), (ColorBGRA{0, 0, 0, 0}));
    ASSERT_EQ(extracted->buffer.GetPixel(10, 10), (ColorBGRA{0, 0, 0, 0}));

    const PixelBuffer extractedCopy = extracted->buffer;

    // Undo restores layer count = 1 and original layer
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{1});
    ASSERT_TRUE(BuffersEqual(doc.GetLayer(0)->buffer, originalLayerCopy));

    // Redo restores layer count = 2 and exact extracted pixels
    ASSERT_TRUE(history.Redo(doc));
    ASSERT_EQ(doc.LayerCount(), size_t{2});
    ASSERT_TRUE(BuffersEqual(doc.GetLayer(1)->buffer, extractedCopy));
}

// ============================================================================
// 4. 4K Memory Cap & Latency Integration
// ============================================================================

TEST_CASE(Integration_4KMemoryCapAndLatency) {
    constexpr int32_t k4KW = 3840;
    constexpr int32_t k4KH = 2160;
    constexpr size_t k512MB = 512ULL * 1024ULL * 1024ULL;

    // 4K GrabCut latency (< 2000ms under /O2) + IoU accuracy
    PixelBuffer img4K;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(k4KW, k4KH, RectI{800, 420, 2240, 1320}, img4K, gtFg);

    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.maxWorkingSide = 640;
    params.featherRadius = 1.5f;
    params.useJointBilateralRefine = true;

    GrabCutSessionState state;
    GrabCutEngine engine;
    const auto t0 = std::chrono::steady_clock::now();
    const GrabCutResult res = engine.Run(img4K, params, state);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    std::cout << "             [4K Integration] GrabCutEngine 3840x2160 latency: "
              << elapsedMs << " ms\n";

    ASSERT_TRUE(res.success);
    ASSERT_FALSE(res.cancelled);
    ASSERT_TRUE(ComputeBinaryIoU(res.alphaMask, gtFg) >= 0.90);
    ASSERT_TRUE(elapsedMs < 2000.0);

    // 4K HistoryManager 512MB eviction cap
    Document doc4K;
    ASSERT_TRUE(doc4K.NewDocument(k4KW, k4KH, ColorBGRA{0, 0, 0, 255}));
    const uint64_t layerId = doc4K.ActiveLayer()->id;

    HistoryManager history4K; // default 50 steps, 512MB cap
    ASSERT_EQ(history4K.MaxMemoryBytes(), k512MB);

    for (int i = 0; i < 10; ++i) {
        PixelBuffer before(k4KW, k4KH, ColorBGRA{static_cast<uint8_t>(i), 0, 0, 255});
        PixelBuffer after(k4KW, k4KH, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        doc4K.ActiveLayer()->buffer.SetPixel(500, 500, ColorBGRA{static_cast<uint8_t>(i + 1), 0, 0, 255});
        history4K.Push(std::make_unique<PixelTileDeltaCommand>(
            layerId,
            RectI{0, 0, k4KW, k4KH},
            std::move(before),
            std::move(after),
            L"4K Snapshot " + std::to_wstring(i + 1)));
    }

    ASSERT_TRUE(history4K.TotalMemoryBytes() <= k512MB);
    ASSERT_TRUE(history4K.UndoCount() < size_t{10});
    ASSERT_TRUE(history4K.UndoCount() >= size_t{1});

    const size_t remaining = history4K.UndoCount();
    for (size_t i = 0; i < remaining; ++i) {
        ASSERT_TRUE(history4K.Undo(doc4K));
    }
    ASSERT_EQ(doc4K.ActiveLayer()->buffer.GetPixel(500, 500).b, static_cast<uint8_t>(10 - remaining));
    ASSERT_TRUE(history4K.Redo(doc4K));
    ASSERT_EQ(doc4K.ActiveLayer()->buffer.GetPixel(500, 500).b, static_cast<uint8_t>(10 - remaining + 1));

    history4K.Clear();
    ASSERT_EQ(history4K.TotalMemoryBytes(), size_t{0});
}

// ============================================================================
// 5. WIC File Serialization & Resource Icon Check
// ============================================================================

TEST_CASE(Integration_WicFileSerializationAndResourceIcons) {
    Document doc;
    ASSERT_TRUE(doc.NewDocument(64, 48, ColorBGRA{0, 0, 0, 0}));
    FillRect(doc.ActiveLayer()->buffer, RectI{8, 8, 24, 24}, ColorBGRA{220, 40, 20, 255});

    const size_t topIdx = doc.AddLayer(L"Translucent", std::nullopt, ColorBGRA{0, 0, 0, 0});
    FillRect(doc.GetLayer(topIdx)->buffer, RectI{36, 12, 20, 20}, ColorBGRA{40, 180, 60, 128});
    doc.Composite();

    const PixelBuffer& composited = doc.CompositeBuffer();
    ASSERT_EQ(composited.Width(), 64);
    ASSERT_EQ(composited.Height(), 48);

    std::wstring pngTempPath;
    std::wstring jpgTempPath;
    {
        TempFileGuard pngFile(L"composited.png");
        TempFileGuard jpgFile(L"composited.jpg");
        pngTempPath = pngFile.Path();
        jpgTempPath = jpgFile.Path();

        // PNG save & reload (preserves transparency & exact pixels)
        std::wstring err;
        ASSERT_TRUE(ImageIO::SaveToFile(pngFile.Path(), composited, SaveOptions{ImageFormat::Png, 90}, &err));
        PixelBuffer loadedPng;
        ASSERT_TRUE(ImageIO::LoadFromFile(pngFile.Path(), loadedPng, &err));
        ASSERT_EQ(loadedPng.Width(), 64);
        ASSERT_EQ(loadedPng.Height(), 48);
        ASSERT_TRUE(BuffersEqual(loadedPng, composited));
        ASSERT_EQ(loadedPng.GetPixel(2, 2), (ColorBGRA{0, 0, 0, 0}));
        ASSERT_EQ(loadedPng.GetPixel(16, 16), (ColorBGRA{220, 40, 20, 255}));
        ASSERT_EQ(loadedPng.GetPixel(44, 20), (ColorBGRA{40, 180, 60, 128}));

        // JPEG save & reload (flattens transparent regions onto solid white)
        ASSERT_TRUE(ImageIO::SaveToFile(jpgFile.Path(), composited, SaveOptions{ImageFormat::Jpeg, 95}, &err));
        PixelBuffer loadedJpg;
        ASSERT_TRUE(ImageIO::LoadFromFile(jpgFile.Path(), loadedJpg, &err));
        ASSERT_EQ(loadedJpg.Width(), 64);
        ASSERT_EQ(loadedJpg.Height(), 48);

        const ColorBGRA flattenedCorner = loadedJpg.GetPixel(2, 2);
        ASSERT_TRUE(flattenedCorner.r > 235 && flattenedCorner.g > 235 &&
                    flattenedCorner.b > 235 && flattenedCorner.a == 255);

        const ColorBGRA solidSubject = loadedJpg.GetPixel(20, 20);
        ASSERT_TRUE(solidSubject.b > 190 && solidSubject.g < 65 && solidSubject.r < 45);
    }

    // Temp files cleaned up on guard destruction
    ASSERT_FALSE(std::filesystem::exists(std::filesystem::path(pngTempPath)));
    ASSERT_FALSE(std::filesystem::exists(std::filesystem::path(jpgTempPath)));

    // In-memory PNG encode/decode round-trip
    std::vector<uint8_t> encodedPng;
    ASSERT_TRUE(ImageIO::EncodePngToMemory(composited, encodedPng));
    ASSERT_TRUE(encodedPng.size() > 8);
    PixelBuffer memDecoded;
    ASSERT_TRUE(ImageIO::DecodePngFromMemory(encodedPng.data(), encodedPng.size(), memDecoded));
    ASSERT_TRUE(BuffersEqual(memDecoded, composited));

    // Embedded RCDATA icon check against x64\Release\MyPaint.exe when present
    const std::filesystem::path exePath(L"x64\\Release\\MyPaint.exe");
    if (std::filesystem::exists(exePath)) {
        HMODULE hMod = ::LoadLibraryExW(exePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        ASSERT_TRUE(hMod != nullptr);
        constexpr UINT kIconIds[] = {
            IDB_ICON_NEW, IDB_ICON_OPEN, IDB_ICON_SAVE, IDB_ICON_UNDO, IDB_ICON_REDO, IDB_ICON_THEME_TOGGLE,
            IDB_ICON_PENCIL, IDB_ICON_BRUSH, IDB_ICON_ERASER, IDB_ICON_FILL, IDB_ICON_PICKER, IDB_ICON_ZOOM, IDB_ICON_TEXT,
            IDB_ICON_SELECT_RECT, IDB_ICON_SELECT_LASSO, IDB_ICON_MAGIC_WAND, IDB_ICON_REMOVE_BG, IDB_ICON_FG_MARKER, IDB_ICON_BG_MARKER,
            IDB_ICON_SHAPE_LINE, IDB_ICON_SHAPE_CURVE, IDB_ICON_SHAPE_RECT, IDB_ICON_SHAPE_ELLIPSE, IDB_ICON_SHAPE_POLYGON,
            IDB_ICON_LAYER_ADD, IDB_ICON_LAYER_DELETE, IDB_ICON_LAYER_MERGE, IDB_ICON_EYE
        };
        for (UINT iconId : kIconIds) {
            PixelBuffer iconBuf;
            ASSERT_TRUE(ImageIO::LoadPngFromResource(hMod, iconId, iconBuf));
            ASSERT_EQ(iconBuf.Width(), 64);
            ASSERT_EQ(iconBuf.Height(), 64);
        }
        ::FreeLibrary(hMod);
    }
}

// ============================================================================
// 6. Theme & Per-Monitor High-DPI Layout & ControlMath
// ============================================================================

TEST_CASE(Integration_ThemeHighDpiLayoutAndControlMath) {
    // Theme toggle Light <-> Dark + palette & WCAG AA contrast
    Theme theme(ThemeMode::Light);
    ASSERT_EQ(theme.Mode(), ThemeMode::Light);
    ASSERT_FALSE(theme.IsDark());
    ASSERT_EQ(theme.Palette().workspaceBg, 0xE8E9ECu);
    ASSERT_EQ(theme.Palette().accentCobalt, 0x2563EBu);
    ASSERT_TRUE(Theme::ContrastRatio(theme.Palette().textPrimary, theme.Palette().panelSurface) >= 4.5);
    ASSERT_TRUE(Theme::ContrastRatio(theme.Palette().textPrimary, theme.Palette().elevatedSurface) >= 4.5);

    theme.ToggleMode();
    ASSERT_EQ(theme.Mode(), ThemeMode::Dark);
    ASSERT_TRUE(theme.IsDark());
    ASSERT_EQ(theme.Palette().workspaceBg, 0x141619u);
    ASSERT_EQ(theme.Palette().accentCobalt, 0x2563EBu);
    ASSERT_TRUE(Theme::ContrastRatio(theme.Palette().textPrimary, theme.Palette().panelSurface) >= 4.5);
    ASSERT_TRUE(Theme::ContrastRatio(theme.Palette().textPrimary, theme.Palette().elevatedSurface) >= 4.5);

    theme.ToggleMode();
    ASSERT_EQ(theme.Mode(), ThemeMode::Light);

    // High-DPI LayoutMetrics at 96 / 144 / 192 DPI (100% / 150% / 200%)
    struct DpiCase {
        UINT dpi;
        int w;
        int h;
        int ribbonH;
        int layerW;
        int statusH;
    };
    const DpiCase dpiCases[] = {
        { 96u,  1280, 800,  96,  248, 28 },
        { 144u, 1920, 1200, 144, 372, 42 },
        { 192u, 2560, 1600, 192, 496, 56 }
    };

    for (const auto& dc : dpiCases) {
        const WindowLayout layout = LayoutMetrics::Compute(dc.w, dc.h, dc.dpi, true);
        const RECT rects[] = {
            layout.ribbonRect,
            layout.layerPanelRect,
            layout.statusBarRect,
            layout.canvasRect
        };
        for (const RECT& r : rects) {
            ASSERT_TRUE(r.right > r.left && r.bottom > r.top);
            ASSERT_TRUE(r.left >= 0 && r.top >= 0 && r.right <= dc.w && r.bottom <= dc.h);
        }
        for (size_t i = 0; i < 4; ++i) {
            for (size_t j = i + 1; j < 4; ++j) {
                ASSERT_FALSE(RectsOverlap(rects[i], rects[j]));
            }
        }
        const long long sumArea = RectArea(rects[0]) + RectArea(rects[1]) + RectArea(rects[2]) + RectArea(rects[3]);
        ASSERT_EQ(sumArea, static_cast<long long>(dc.w) * static_cast<long long>(dc.h));
        ASSERT_EQ(layout.ribbonRect.bottom - layout.ribbonRect.top, dc.ribbonH);
        ASSERT_EQ(layout.layerPanelRect.right - layout.layerPanelRect.left, dc.layerW);
        ASSERT_EQ(layout.statusBarRect.bottom - layout.statusBarRect.top, dc.statusH);
    }

    // ControlMath: NotchSnapValue, DetentSnapAngle, RgbToHsv / HsvToRgb / TryParseHex
    const std::vector<float> brushNotches{ 1.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f };
    ASSERT_NEAR(NotchSnapValue(15.2f, 1.0f, 64.0f, brushNotches, 1.5f), 16.0f, 1e-5);
    ASSERT_NEAR(NotchSnapValue(22.0f, 1.0f, 64.0f, brushNotches, 1.5f), 22.0f, 1e-5);

    ASSERT_NEAR(DetentSnapAngle(43.5f, 15.0f, 4.0f), 45.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(358.0f, 15.0f, 4.0f), 0.0f, 1e-5);
    ASSERT_NEAR(DetentSnapAngle(22.5f, 15.0f, 4.0f), 22.5f, 1e-5);

    uint8_t r = 0, g = 0, b = 0;
    ASSERT_TRUE(TryParseHex(L"#2563EB", r, g, b));
    ASSERT_EQ(r, uint8_t{0x25});
    ASSERT_EQ(g, uint8_t{0x63});
    ASSERT_EQ(b, uint8_t{0xEB});
    ASSERT_TRUE(RgbToHex(r, g, b) == L"#2563EB");

    float hDeg = 0.0f, sat = 0.0f, val = 0.0f;
    RgbToHsv(r, g, b, hDeg, sat, val);
    uint8_t rRt = 0, gRt = 0, bRt = 0;
    HsvToRgb(hDeg, sat, val, rRt, gRt, bRt);
    ASSERT_EQ(rRt, r);
    ASSERT_EQ(gRt, g);
    ASSERT_EQ(bRt, b);
    ASSERT_FALSE(TryParseHex(L"#ZZZZZZ", r, g, b));
}

// ============================================================================
// 7. R2 #7 Deselect & R2 #13 Empty-Selection Invert Guard Integration
// ============================================================================

TEST_CASE(Integration_DeselectAndEmptyInvertPolicy) {
    PixelBuffer scene;
    std::vector<uint8_t> gtFg;
    MakeSyntheticRectScene(160, 120, RectI{40, 25, 80, 70}, scene, gtFg);

    Document doc;
    ASSERT_TRUE(doc.NewDocument(160, 120, ColorBGRA{0, 0, 0, 0}));
    doc.ActiveLayer()->buffer = scene;
    doc.Composite();

    HistoryManager history;
    ToolContext ctx;
    ctx.doc = &doc;
    ctx.history = &history;

    auto guardedInvert = [&]() -> bool {
        if (!doc.Selection().HasSelection()) {
            return false;
        }
        SelectionMask before = doc.Selection();
        doc.Selection().Invert();
        SelectionMask after = doc.Selection();
        history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Invert Selection"));
        return true;
    };

    auto deselect = [&]() -> bool {
        if (!doc.Selection().HasSelection()) {
            return false;
        }
        SelectionMask before = doc.Selection();
        doc.Selection().Clear();
        SelectionMask after = doc.Selection();
        history.Push(std::make_unique<SelectionChangeCommand>(
            std::move(before), std::move(after), L"Deselect"));
        return true;
    };

    // 1. R2 #13: Empty selection invert guard is a no-op
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_FALSE(guardedInvert());
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_EQ(history.UndoCount(), size_t{0});

    // 2. Magic Wand selection -> Deselect -> Undo -> Redo
    MagicWandTool wand;
    wand.SetTolerance(16);
    wand.OnPointerDown(ctx, PointerEvent{{80.0f, 60.0f}, 0});
    ASSERT_TRUE(doc.Selection().HasSelection());
    const size_t wandCount = CountSelectedPixels(doc.Selection());
    ASSERT_TRUE(wandCount > 100);

    ASSERT_TRUE(deselect());
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), size_t{0});
    ASSERT_TRUE(doc.Selection().ExtractBoundarySegments().empty());

    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), wandCount);

    ASSERT_TRUE(history.Redo(doc));
    ASSERT_FALSE(doc.Selection().HasSelection());

    // 3. GrabCut ConvertToSelectionMask -> Guarded Invert -> Deselect -> Undo restores GrabCut selection
    GrabCutParams params;
    params.mode = GrabCutInitMode::AutoMarginRect;
    params.iterations = 4;
    params.featherRadius = 0.0f;
    params.useJointBilateralRefine = false;

    GrabCutSessionState gcState;
    GrabCutEngine engine;
    const GrabCutResult gcRes = engine.Run(doc.ActiveLayer()->buffer, params, gcState);
    ASSERT_TRUE(gcRes.success);
    ASSERT_TRUE(RemoveBgWorker::ConvertToSelectionMask(doc, history, gcRes.alphaMask));
    ASSERT_TRUE(doc.Selection().HasSelection());
    const size_t gcSelCount = CountSelectedPixels(doc.Selection());
    ASSERT_TRUE(gcSelCount > 1000);

    ASSERT_TRUE(guardedInvert());
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), static_cast<size_t>(160 * 120) - gcSelCount);

    ASSERT_TRUE(deselect());
    ASSERT_FALSE(doc.Selection().HasSelection());
    ASSERT_TRUE(doc.Selection().ExtractBoundarySegments().empty());

    // Undo Deselect -> back to inverted selection; Undo Invert -> back to GrabCut selection
    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), static_cast<size_t>(160 * 120) - gcSelCount);

    ASSERT_TRUE(history.Undo(doc));
    ASSERT_TRUE(doc.Selection().HasSelection());
    ASSERT_EQ(CountSelectedPixels(doc.Selection()), gcSelCount);
}

int main() {
    return ::mypaint::test::RunAllTests();
}
