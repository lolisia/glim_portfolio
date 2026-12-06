#include "TestHarness.h"

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/Layer.h"
#include "core/PixelBuffer.h"
#include "core/SelectionMask.h"
#include "core/Types.h"
#include "tools/BrushTool.h"
#include "tools/FillTool.h"
#include "tools/ITool.h"
#include "tools/PickerZoomTool.h"
#include "tools/SelectTool.h"
#include "tools/ShapeTool.h"
#include "tools/TextTool.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace mypaint::core;
using namespace mypaint::tools;

namespace {

constexpr uint32_t kVkBack = 0x08;
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkEscape = 0x1B;
constexpr uint32_t kVkDelete = 0x2E;

bool BuffersEqual(const PixelBuffer& a, const PixelBuffer& b) {
    if (a.Width() != b.Width() || a.Height() != b.Height()) {
        return false;
    }
    for (int32_t y = 0; y < a.Height(); ++y) {
        for (int32_t x = 0; x < a.Width(); ++x) {
            if (a.GetPixel(x, y) != b.GetPixel(x, y)) {
                return false;
            }
        }
    }
    return true;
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

int CountColorPixels(const PixelBuffer& buf, ColorBGRA target) {
    int count = 0;
    for (int32_t y = 0; y < buf.Height(); ++y) {
        for (int32_t x = 0; x < buf.Width(); ++x) {
            if (buf.GetPixel(x, y) == target) {
                ++count;
            }
        }
    }
    return count;
}

struct TestRig {
    Document doc;
    HistoryManager history;
    ToolContext ctx;
    std::vector<RectI> modifiedRects;
    int selectionChangedCount = 0;

    TestRig(int32_t w, int32_t h, ColorBGRA bg = {0, 0, 0, 0}) {
        doc.NewDocument(w, h, bg);
        ctx.doc = &doc;
        ctx.history = &history;
        ctx.primaryColor = ColorBGRA{20, 40, 220, 255};
        ctx.secondaryColor = ColorBGRA{230, 180, 30, 255};
        ctx.onDocumentModified = [this](RectI r) { modifiedRects.push_back(r); };
        ctx.onSelectionChanged = [this]() { ++selectionChangedCount; };
    }
};

class StubTextRasterizer final : public ITextRasterizer {
public:
    int callCount = 0;
    std::wstring lastText;
    std::wstring lastFontFamily;
    float lastFontSizePt = 0.0f;
    bool lastBold = false;
    bool lastItalic = false;
    bool lastUnderline = false;
    ColorBGRA lastColor{};
    int32_t lastMaxW = 0;
    int32_t lastMaxH = 0;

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
        ++callCount;
        lastText = text;
        lastFontFamily = fontFamily;
        lastFontSizePt = fontSizePt;
        lastBold = bold;
        lastItalic = italic;
        lastUnderline = underline;
        lastColor = color;
        lastMaxW = maxWidthPx;
        lastMaxH = maxHeightPx;

        const int32_t w = (std::min)(maxWidthPx, 40);
        const int32_t h = (std::min)(maxHeightPx, 20);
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

} // namespace

// ============================================================================
// BrushTool Tests (Pencil, 5 Brush Styles, Eraser, Selection Clip, Undo/Redo)
// ============================================================================

TEST_CASE(BrushTool_Pencil_AA_And_SizeRange) {
    TestRig rig(64, 64, ColorBGRA{0, 0, 0, 0});
    BrushTool pencil(ToolId::Pencil);
    ASSERT_EQ(pencil.Id(), ToolId::Pencil);

    // Size clamping 1..8 in Pencil mode
    pencil.SetSize(0);
    ASSERT_EQ(pencil.Size(), 1);
    pencil.SetSize(100);
    ASSERT_EQ(pencil.Size(), 8);

    // 1px Bresenham without AA: crisp exact pixels
    pencil.SetSize(1);
    pencil.SetAntiAlias(false);
    pencil.OnPointerDown(rig.ctx, PointerEvent{{4.5f, 4.5f}, 0});
    pencil.OnPointerMove(rig.ctx, PointerEvent{{20.5f, 12.5f}, 0});
    pencil.OnPointerUp(rig.ctx, PointerEvent{{20.5f, 12.5f}, 0});
    ASSERT_FALSE(pencil.IsActive());
    ASSERT_TRUE(rig.doc.IsModified());
    ASSERT_EQ(rig.history.UndoCount(), size_t{1});

    const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
    ASSERT_TRUE(buf.GetPixel(4, 4) == rig.ctx.primaryColor);
    ASSERT_TRUE(buf.GetPixel(20, 12) == rig.ctx.primaryColor);
    for (int32_t y = 0; y < 64; ++y) {
        for (int32_t x = 0; x < 64; ++x) {
            const uint8_t a = buf.GetPixel(x, y).a;
            ASSERT_TRUE(a == 0 || a == 255);
        }
    }

    // Multi-px Pencil AA off vs AA on
    TestRig rigNoAA(64, 64, ColorBGRA{0, 0, 0, 0});
    pencil.SetSize(6);
    pencil.SetAntiAlias(false);
    pencil.OnPointerDown(rigNoAA.ctx, PointerEvent{{32.0f, 32.0f}, 0});
    pencil.OnPointerUp(rigNoAA.ctx, PointerEvent{{32.0f, 32.0f}, 0});
    int partialNoAA = 0;
    for (int32_t y = 24; y < 40; ++y) {
        for (int32_t x = 24; x < 40; ++x) {
            const uint8_t a = rigNoAA.doc.ActiveLayer()->buffer.GetPixel(x, y).a;
            if (a > 0 && a < 255) {
                ++partialNoAA;
            }
        }
    }
    ASSERT_EQ(partialNoAA, 0);

    TestRig rigAA(64, 64, ColorBGRA{0, 0, 0, 0});
    pencil.SetSize(6);
    pencil.SetAntiAlias(true);
    pencil.OnPointerDown(rigAA.ctx, PointerEvent{{32.0f, 32.0f}, 0});
    pencil.OnPointerUp(rigAA.ctx, PointerEvent{{32.0f, 32.0f}, 0});
    int partialAA = 0;
    for (int32_t y = 24; y < 40; ++y) {
        for (int32_t x = 24; x < 40; ++x) {
            const uint8_t a = rigAA.doc.ActiveLayer()->buffer.GetPixel(x, y).a;
            if (a > 0 && a < 255) {
                ++partialAA;
            }
        }
    }
    ASSERT_TRUE(partialAA > 0);
}

TEST_CASE(BrushTool_AllFiveBrushStyles) {
    // 1. Round
    {
        TestRig rig(80, 80, ColorBGRA{0, 0, 0, 0});
        BrushTool brush(ToolId::Brush);
        brush.SetBrushStyle(BrushStyle::Round);
        brush.SetSize(14);
        brush.SetOpacity(1.0f);
        brush.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 40.0f}, 0});
        brush.OnPointerMove(rig.ctx, PointerEvent{{60.0f, 40.0f}, 0});
        brush.OnPointerUp(rig.ctx, PointerEvent{{60.0f, 40.0f}, 0});

        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        ASSERT_EQ(buf.GetPixel(40, 40).a, uint8_t{255});
        ASSERT_TRUE(buf.GetPixel(40, 40).r > 200);
        ASSERT_EQ(buf.GetPixel(40, 10).a, uint8_t{0});
    }

    // 2. Calligraphy angle dependency (0 deg horizontal vs 90 deg vertical)
    {
        TestRig rigH(80, 80, ColorBGRA{0, 0, 0, 0});
        BrushTool callig(ToolId::Brush);
        callig.SetBrushStyle(BrushStyle::Calligraphy);
        callig.SetSize(24);
        callig.SetAngleDeg(0.0f);
        callig.OnPointerDown(rigH.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        callig.OnPointerUp(rigH.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        const PixelBuffer& bufH = rigH.doc.ActiveLayer()->buffer;
        // At 0 deg, horizontal axis is wide, vertical axis is thin
        ASSERT_TRUE(bufH.GetPixel(49, 40).a > 100);
        ASSERT_EQ(bufH.GetPixel(40, 49).a, uint8_t{0});

        TestRig rigV(80, 80, ColorBGRA{0, 0, 0, 0});
        callig.SetAngleDeg(90.0f);
        callig.OnPointerDown(rigV.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        callig.OnPointerUp(rigV.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        const PixelBuffer& bufV = rigV.doc.ActiveLayer()->buffer;
        // At 90 deg, vertical axis is wide, horizontal axis is thin
        ASSERT_TRUE(bufV.GetPixel(40, 49).a > 100);
        ASSERT_EQ(bufV.GetPixel(49, 40).a, uint8_t{0});
    }

    // 3. Airbrush deterministic spray within radius
    {
        TestRig rig1(80, 80, ColorBGRA{0, 0, 0, 0});
        TestRig rig2(80, 80, ColorBGRA{0, 0, 0, 0});
        BrushTool air(ToolId::Brush);
        air.SetBrushStyle(BrushStyle::Airbrush);
        air.SetSize(20);
        air.SetOpacity(1.0f);

        air.OnPointerDown(rig1.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        air.OnPointerMove(rig1.ctx, PointerEvent{{50.0f, 40.0f}, 0});
        air.OnPointerUp(rig1.ctx, PointerEvent{{50.0f, 40.0f}, 0});

        air.OnPointerDown(rig2.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        air.OnPointerMove(rig2.ctx, PointerEvent{{50.0f, 40.0f}, 0});
        air.OnPointerUp(rig2.ctx, PointerEvent{{50.0f, 40.0f}, 0});

        const PixelBuffer& b1 = rig1.doc.ActiveLayer()->buffer;
        const PixelBuffer& b2 = rig2.doc.ActiveLayer()->buffer;
        ASSERT_TRUE(BuffersEqual(b1, b2));

        const int sprayed = CountNonEmptyPixels(b1, RectI{25, 25, 40, 40});
        ASSERT_TRUE(sprayed > 5);
        // Outside spray radius must remain empty
        ASSERT_EQ(CountNonEmptyPixels(b1, RectI{0, 0, 20, 80}), 0);
    }

    // 4. Marker translucent capped accumulation
    {
        TestRig rig(80, 80, ColorBGRA{0, 0, 0, 0});
        BrushTool marker(ToolId::Brush);
        marker.SetBrushStyle(BrushStyle::Marker);
        marker.SetSize(12);
        marker.SetOpacity(1.0f);
        marker.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 40.0f}, 0});
        marker.OnPointerMove(rig.ctx, PointerEvent{{50.0f, 40.0f}, 0});
        marker.OnPointerUp(rig.ctx, PointerEvent{{50.0f, 40.0f}, 0});

        const uint8_t a = rig.doc.ActiveLayer()->buffer.GetPixel(35, 40).a;
        // Marker caps single-stroke alpha around 0.6 * 255 = 153
        ASSERT_TRUE(a > 80 && a <= 160);
    }

    // 5. OilCrayon textured dab variation
    {
        TestRig rig(80, 80, ColorBGRA{0, 0, 0, 0});
        BrushTool crayon(ToolId::Brush);
        crayon.SetBrushStyle(BrushStyle::OilCrayon);
        crayon.SetSize(20);
        crayon.SetOpacity(1.0f);
        crayon.OnPointerDown(rig.ctx, PointerEvent{{40.0f, 40.0f}, 0});
        crayon.OnPointerUp(rig.ctx, PointerEvent{{40.0f, 40.0f}, 0});

        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        uint8_t minA = 255;
        uint8_t maxA = 0;
        for (int32_t y = 36; y <= 44; ++y) {
            for (int32_t x = 36; x <= 44; ++x) {
                const uint8_t a = buf.GetPixel(x, y).a;
                minA = (std::min)(minA, a);
                maxA = (std::max)(maxA, a);
            }
        }
        ASSERT_TRUE(maxA > minA);
    }
}

TEST_CASE(BrushTool_Eraser_SelectionClipping_And_UndoRedo) {
    const ColorBGRA solidBlue{200, 100, 50, 255};
    TestRig rig(64, 64, solidBlue);
    const PixelBuffer original = rig.doc.ActiveLayer()->buffer;

    // Selection clips eraser to [20..40, 20..40)
    rig.doc.Selection().SetRect(RectI{20, 20, 20, 20}, CombineMode::Replace);

    BrushTool eraser(ToolId::Eraser);
    ASSERT_EQ(eraser.Id(), ToolId::Eraser);
    eraser.SetSize(24);
    eraser.SetOpacity(1.0f);
    eraser.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 30.0f}, 0});
    eraser.OnPointerMove(rig.ctx, PointerEvent{{40.0f, 30.0f}, 0});
    eraser.OnPointerUp(rig.ctx, PointerEvent{{40.0f, 30.0f}, 0});

    const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
    // Inside selection & stroke center must be erased to alpha 0
    ASSERT_TRUE(buf.GetPixel(30, 30) == (ColorBGRA{0, 0, 0, 0}));
    // Outside selection (even within brush radius of (20,30)) must remain untouched
    ASSERT_TRUE(buf.GetPixel(15, 30) == solidBlue);
    ASSERT_TRUE(buf.GetPixel(42, 30) == solidBlue);

    const PixelBuffer afterErase = buf;
    ASSERT_TRUE(rig.history.CanUndo());
    ASSERT_TRUE(rig.history.Undo(rig.doc));
    ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, original));
    ASSERT_TRUE(rig.history.CanRedo());
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, afterErase));

    // Also verify BrushTool Cancel restores pre-stroke state and pushes no history
    BrushTool brush(ToolId::Brush);
    brush.SetSize(10);
    const size_t undoCountBefore = rig.history.UndoCount();
    brush.OnPointerDown(rig.ctx, PointerEvent{{30.0f, 30.0f}, 0});
    ASSERT_TRUE(brush.IsActive());
    OverlayDrawList overlay;
    brush.BuildOverlay(overlay);
    ASSERT_TRUE(overlay.cursor.visible);
    brush.Cancel(rig.ctx);
    ASSERT_FALSE(brush.IsActive());
    ASSERT_EQ(rig.history.UndoCount(), undoCountBefore);
    ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, afterErase));
}

// ============================================================================
// FillTool Tests (Complex Spiral Scanline Flood Fill, Tolerance, Selection, Undo)
// ============================================================================

TEST_CASE(FillTool_SpiralConcave_Tolerance_Buttons_Selection_UndoRedo) {
    // 1. Complex 512x512 concave spiral corridor (tests non-recursive scanline stack safety)
    {
        const int32_t W = 512;
        const int32_t H = 512;
        const ColorBGRA wall{30, 30, 30, 255};
        const ColorBGRA empty{255, 255, 255, 255};
        TestRig rig(W, H, wall);
        PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;

        // Carve a nested inward spiral of 4px wide corridors separated by 4px walls
        int32_t left = 8;
        int32_t top = 8;
        int32_t right = W - 8;
        int32_t bottom = H - 8;
        auto fillRect = [&](int32_t x0, int32_t y0, int32_t x1, int32_t y1, ColorBGRA c) {
            for (int32_t y = y0; y < y1; ++y) {
                for (int32_t x = x0; x < x1; ++x) {
                    buf.SetPixel(x, y, c);
                }
            }
        };
        while (right - left >= 24 && bottom - top >= 24) {
            fillRect(left, top, right, top + 4, empty);
            fillRect(right - 4, top, right, bottom, empty);
            fillRect(left + 8, bottom - 4, right, bottom, empty);
            fillRect(left + 8, top + 8, left + 12, bottom, empty);
            left += 8;
            top += 8;
            right -= 8;
            bottom -= 8;
            if (right - left >= 16) {
                fillRect(left, top, left + 12, top + 4, empty);
            }
        }
        buf.ClearDirty();
        rig.doc.Composite();

        const PixelBuffer beforeSpiral = buf;
        FillTool fill;
        fill.SetTolerance(0);
        fill.OnPointerDown(rig.ctx, PointerEvent{{9.0f, 9.0f}, 0}); // Left button -> primaryColor

        // Start and deep inner corridor must both be filled; outer wall untouched
        ASSERT_TRUE(buf.GetPixel(9, 9) == rig.ctx.primaryColor);
        ASSERT_TRUE(buf.GetPixel(500, 9) == rig.ctx.primaryColor);
        ASSERT_TRUE(buf.GetPixel(0, 0) == wall);
        ASSERT_EQ(CountColorPixels(buf, empty), 0);

        const PixelBuffer afterSpiral = buf;
        ASSERT_TRUE(rig.history.Undo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, beforeSpiral));
        ASSERT_TRUE(rig.history.Redo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, afterSpiral));
    }

    // 2. Tolerance > 0, Right-click secondaryColor, and SelectionMask clipping
    {
        TestRig rig(64, 64, ColorBGRA{100, 100, 100, 255});
        PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        // Put slightly varied pixels within tolerance on left half, and a dark barrier at x=32
        for (int32_t y = 0; y < 64; ++y) {
            for (int32_t x = 0; x < 32; ++x) {
                const uint8_t delta = static_cast<uint8_t>((x + y) % 10);
                buf.SetPixel(x, y, ColorBGRA{
                    static_cast<uint8_t>(100 + delta),
                    100,
                    static_cast<uint8_t>(100 - delta),
                    255});
            }
            buf.SetPixel(32, y, ColorBGRA{0, 0, 0, 255});
        }
        buf.ClearDirty();

        // Clip to selection [4..28, 4..28)
        rig.doc.Selection().SetRect(RectI{4, 4, 24, 24}, CombineMode::Replace);

        FillTool fill;
        fill.SetTolerance(25);
        // Click outside selection -> must be ignored
        fill.OnPointerDown(rig.ctx, PointerEvent{{2.0f, 2.0f}, 1});
        ASSERT_EQ(rig.history.UndoCount(), size_t{0});

        // Right-click inside selection -> fills with secondaryColor clipped to selection
        fill.OnPointerDown(rig.ctx, PointerEvent{{10.0f, 10.0f}, 1});
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});
        ASSERT_TRUE(buf.GetPixel(10, 10) == rig.ctx.secondaryColor);
        ASSERT_TRUE(buf.GetPixel(27, 27) == rig.ctx.secondaryColor);
        ASSERT_TRUE(buf.GetPixel(2, 2) != rig.ctx.secondaryColor);
        ASSERT_TRUE(buf.GetPixel(40, 10) == (ColorBGRA{100, 100, 100, 255}));
    }
}

// ============================================================================
// ShapeTool Tests (All 10 ShapeKinds, Shift Constraint, Stroke+Fill, Clip, Undo)
// ============================================================================

TEST_CASE(ShapeTool_AllTenShapes_Workflow_And_ShiftConstraints) {
    // Test 8 drag-box shapes + Line
    const ShapeKind dragKinds[] = {
        ShapeKind::Line,
        ShapeKind::Rectangle,
        ShapeKind::RoundedRect,
        ShapeKind::Ellipse,
        ShapeKind::RightTriangle,
        ShapeKind::IsoTriangle,
        ShapeKind::Arrow,
        ShapeKind::Star
    };

    for (ShapeKind kind : dragKinds) {
        TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});
        ShapeTool shape;
        shape.SetShapeKind(kind);
        shape.SetStrokeWidth(3);
        shape.SetHasStroke(true);
        shape.SetHasFill(kind != ShapeKind::Line);
        shape.SetAntiAlias(true);
        if (kind == ShapeKind::RoundedRect) {
            shape.SetCornerRadius(10.0f);
        }

        shape.OnPointerDown(rig.ctx, PointerEvent{{15.0f, 15.0f}, 0});
        ASSERT_TRUE(shape.IsActive());
        shape.OnPointerMove(rig.ctx, PointerEvent{{85.0f, 75.0f}, 0});

        OverlayDrawList overlay;
        shape.BuildOverlay(overlay);
        const bool hasAnyOverlay = !overlay.lines.empty() || !overlay.rects.empty() ||
                                   !overlay.ellipses.empty() || !overlay.polys.empty();
        ASSERT_TRUE(hasAnyOverlay);

        shape.OnPointerUp(rig.ctx, PointerEvent{{85.0f, 75.0f}, 0});
        ASSERT_FALSE(shape.IsActive());
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});

        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        const int drawnCount = CountNonEmptyPixels(buf, RectI{0, 0, 100, 100});
        ASSERT_TRUE(drawnCount > 20);
        if (kind == ShapeKind::RightTriangle) {
            ASSERT_TRUE(buf.GetPixel(30, 60) == rig.ctx.secondaryColor);
        } else if (kind != ShapeKind::Line) {
            // Center of bounding box (50, 45) should contain fill (secondaryColor)
            ASSERT_TRUE(buf.GetPixel(50, 45) == rig.ctx.secondaryColor);
        }

        // Undo / Redo check
        const PixelBuffer afterShape = buf;
        ASSERT_TRUE(rig.history.Undo(rig.doc));
        ASSERT_EQ(CountNonEmptyPixels(rig.doc.ActiveLayer()->buffer, RectI{0, 0, 100, 100}), 0);
        ASSERT_TRUE(rig.history.Redo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, afterShape));
    }

    // BezierCurve 4-point workflow (Down/Up endpoints -> Ctrl1 -> Ctrl2 -> Commit)
    {
        TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});
        ShapeTool bezier;
        bezier.SetShapeKind(ShapeKind::BezierCurve);
        bezier.SetStrokeWidth(3);
        bezier.SetHasStroke(true);

        // 1. Endpoint drag (p0 -> p3)
        bezier.OnPointerDown(rig.ctx, PointerEvent{{10.0f, 80.0f}, 0});
        bezier.OnPointerMove(rig.ctx, PointerEvent{{90.0f, 80.0f}, 0});
        bezier.OnPointerUp(rig.ctx, PointerEvent{{90.0f, 80.0f}, 0});
        ASSERT_TRUE(bezier.IsActive());
        ASSERT_EQ(rig.history.UndoCount(), size_t{0});

        // 2. Control point 1 drag (pull upward)
        bezier.OnPointerDown(rig.ctx, PointerEvent{{30.0f, 20.0f}, 0});
        bezier.OnPointerMove(rig.ctx, PointerEvent{{30.0f, 10.0f}, 0});
        bezier.OnPointerUp(rig.ctx, PointerEvent{{30.0f, 10.0f}, 0});
        ASSERT_TRUE(bezier.IsActive());

        // Verify Bezier overlay includes tangent guide lines + poly curve
        OverlayDrawList overlay;
        bezier.BuildOverlay(overlay);
        ASSERT_EQ(overlay.polys.size(), size_t{1});
        ASSERT_EQ(overlay.lines.size(), size_t{2});

        // 3. Control point 2 drag (pull upward -> commits on pointer up)
        bezier.OnPointerDown(rig.ctx, PointerEvent{{70.0f, 20.0f}, 0});
        bezier.OnPointerMove(rig.ctx, PointerEvent{{70.0f, 10.0f}, 0});
        bezier.OnPointerUp(rig.ctx, PointerEvent{{70.0f, 10.0f}, 0});
        ASSERT_FALSE(bezier.IsActive());
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});

        // Curve apex should be pulled upward well above y=80 (around y=27.5)
        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        ASSERT_TRUE(CountNonEmptyPixels(buf, RectI{40, 20, 20, 25}) > 0);
    }

    // Polygon multi-click + Return commit
    {
        TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});
        ShapeTool poly;
        poly.SetShapeKind(ShapeKind::Polygon);
        poly.SetHasStroke(true);
        poly.SetHasFill(true);
        poly.SetStrokeWidth(2);

        poly.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
        poly.OnPointerUp(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
        poly.OnPointerMove(rig.ctx, PointerEvent{{80.0f, 20.0f}, 0});
        poly.OnPointerDown(rig.ctx, PointerEvent{{80.0f, 20.0f}, 0});
        poly.OnPointerUp(rig.ctx, PointerEvent{{80.0f, 20.0f}, 0});
        poly.OnPointerMove(rig.ctx, PointerEvent{{50.0f, 80.0f}, 0});
        poly.OnPointerDown(rig.ctx, PointerEvent{{50.0f, 80.0f}, 0});
        poly.OnPointerUp(rig.ctx, PointerEvent{{50.0f, 80.0f}, 0});
        ASSERT_TRUE(poly.IsActive());

        // Commit via Return key
        ASSERT_TRUE(poly.OnKeyDown(rig.ctx, kVkReturn, false, false, false));
        ASSERT_FALSE(poly.IsActive());
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});
        ASSERT_TRUE(rig.doc.ActiveLayer()->buffer.GetPixel(50, 45) == rig.ctx.secondaryColor);
    }

    // Shift constraints: Line 45 deg snap & Rectangle 1:1 square snap + SelectionMask clipping
    {
        TestRig rig(120, 120, ColorBGRA{0, 0, 0, 0});
        ShapeTool rectShape;
        rectShape.SetShapeKind(ShapeKind::Rectangle);
        rectShape.SetHasStroke(true);
        rectShape.SetHasFill(false);
        rectShape.SetStrokeWidth(2);

        // Clip to left half only [0..50, 0..120)
        rig.doc.Selection().SetRect(RectI{0, 0, 50, 120}, CombineMode::Replace);

        PointerEvent down{{10.0f, 10.0f}, 0, false, false, false};
        PointerEvent moveShift{{70.0f, 30.0f}, 0, true, false, false}; // dx=60, dy=20 -> snaps to 60x60 square -> (70, 70)
        rectShape.OnPointerDown(rig.ctx, down);
        rectShape.OnPointerMove(rig.ctx, moveShift);
        OverlayDrawList overlay;
        rectShape.BuildOverlay(overlay);
        ASSERT_EQ(overlay.rects.size(), size_t{1});
        ASSERT_EQ(overlay.rects[0].rect.w, overlay.rects[0].rect.h);
        ASSERT_EQ(overlay.rects[0].rect.w, 60);

        rectShape.OnPointerUp(rig.ctx, moveShift);
        // Bottom edge at y=70 within x < 50 must exist, while x >= 50 must be clipped to 0
        ASSERT_TRUE(CountNonEmptyPixels(rig.doc.ActiveLayer()->buffer, RectI{10, 68, 30, 5}) > 0);
        ASSERT_EQ(CountNonEmptyPixels(rig.doc.ActiveLayer()->buffer, RectI{50, 0, 70, 120}), 0);

        // Line 45 deg snap: (20, 20) to (70, 23) -> snaps to horizontal (70.09, 20)
        ShapeTool lineShape;
        lineShape.SetShapeKind(ShapeKind::Line);
        lineShape.SetStrokeWidth(2);
        lineShape.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0, false, false, false});
        lineShape.OnPointerMove(rig.ctx, PointerEvent{{70.0f, 23.0f}, 0, true, false, false});
        OverlayDrawList lineOverlay;
        lineShape.BuildOverlay(lineOverlay);
        ASSERT_EQ(lineOverlay.lines.size(), size_t{1});
        ASSERT_NEAR(lineOverlay.lines[0].p2.y, 20.0f, 0.25f);
        lineShape.Cancel(rig.ctx);
        ASSERT_FALSE(lineShape.IsActive());
    }
}

// ============================================================================
// ShapeTool drag-direction flip (orientation mirrors when dragging back)
// ============================================================================

TEST_CASE(ShapeTool_DragDirectionFlipsPolygonShapes) {
    auto overlayVerts = [](TestRig& rig, ShapeTool& tool, PointF start, PointF end) {
        tool.OnPointerDown(rig.ctx, PointerEvent{start, 0, false, false, false});
        tool.OnPointerMove(rig.ctx, PointerEvent{end, 0, false, false, false});
        OverlayDrawList overlay;
        tool.BuildOverlay(overlay);
        tool.Cancel(rig.ctx);
        if (overlay.polys.empty()) {
            return std::vector<PointF>{};
        }
        return overlay.polys.front().points;
    };
    auto hasVertexNear = [](const std::vector<PointF>& verts, float x, float y) {
        for (const PointF& p : verts) {
            if (std::fabs(p.x - x) <= 0.5f && std::fabs(p.y - y) <= 0.5f) {
                return true;
            }
        }
        return false;
    };

    TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});

    // Arrow: pointing right normally, left when dragged right-to-left.
    {
        ShapeTool arrow;
        arrow.SetShapeKind(ShapeKind::Arrow);
        const auto fwd = overlayVerts(rig, arrow, PointF{10.0f, 10.0f}, PointF{90.0f, 50.0f});
        ASSERT_TRUE(hasVertexNear(fwd, 90.0f, 30.0f));
        const auto rev = overlayVerts(rig, arrow, PointF{90.0f, 50.0f}, PointF{10.0f, 10.0f});
        ASSERT_TRUE(hasVertexNear(rev, 10.0f, 30.0f));
    }

    // Isosceles triangle: apex on top normally, bottom when dragged upward.
    {
        ShapeTool tri;
        tri.SetShapeKind(ShapeKind::IsoTriangle);
        const auto fwd = overlayVerts(rig, tri, PointF{10.0f, 10.0f}, PointF{90.0f, 90.0f});
        ASSERT_TRUE(hasVertexNear(fwd, 50.0f, 10.0f));
        const auto rev = overlayVerts(rig, tri, PointF{90.0f, 90.0f}, PointF{10.0f, 10.0f});
        ASSERT_TRUE(hasVertexNear(rev, 50.0f, 90.0f));
    }

    // Star: tip at top normally, bottom when dragged upward.
    {
        ShapeTool star;
        star.SetShapeKind(ShapeKind::Star);
        const auto fwd = overlayVerts(rig, star, PointF{10.0f, 10.0f}, PointF{90.0f, 90.0f});
        ASSERT_TRUE(hasVertexNear(fwd, 50.0f, 10.0f));
        const auto rev = overlayVerts(rig, star, PointF{90.0f, 90.0f}, PointF{10.0f, 10.0f});
        ASSERT_TRUE(hasVertexNear(rev, 50.0f, 90.0f));
    }

    // Right triangle: right angle bottom-left, moves to top-right when mirrored.
    {
        ShapeTool rightTri;
        rightTri.SetShapeKind(ShapeKind::RightTriangle);
        const auto fwd = overlayVerts(rig, rightTri, PointF{10.0f, 10.0f}, PointF{90.0f, 90.0f});
        ASSERT_TRUE(hasVertexNear(fwd, 10.0f, 10.0f));
        const auto rev = overlayVerts(rig, rightTri, PointF{90.0f, 90.0f}, PointF{10.0f, 10.0f});
        ASSERT_TRUE(hasVertexNear(rev, 90.0f, 90.0f));
    }
}

// ============================================================================
// TextTool Tests (OnChar, Backspace, SetText, Commit via ITextRasterizer, Undo)
// ============================================================================

TEST_CASE(TextTool_Input_RasterizerCommit_Selection_And_UndoRedo) {
    TestRig rig(120, 80, ColorBGRA{0, 0, 0, 0});
    StubTextRasterizer rasterizer;
    rig.ctx.textRasterizer = &rasterizer;

    TextTool textTool;
    textTool.SetFontFamily(L"Consolas");
    textTool.SetFontSizePt(18.0f);
    textTool.SetBold(true);
    textTool.SetItalic(true);
    textTool.SetUnderline(true);

    // Drag to define edit box [10, 10, 60, 40]
    textTool.OnPointerDown(rig.ctx, PointerEvent{{10.0f, 10.0f}, 0});
    ASSERT_TRUE(textTool.IsActive());
    textTool.OnPointerMove(rig.ctx, PointerEvent{{70.0f, 50.0f}, 0});
    textTool.OnPointerUp(rig.ctx, PointerEvent{{70.0f, 50.0f}, 0});
    ASSERT_EQ(textTool.EditBox(), (RectI{10, 10, 60, 40}));

    // OnChar + Backspace via OnKeyDown and OnChar('\b')
    ASSERT_TRUE(textTool.OnChar(rig.ctx, L'A'));
    ASSERT_TRUE(textTool.OnChar(rig.ctx, L'B'));
    ASSERT_TRUE(textTool.OnChar(rig.ctx, L'C'));
    ASSERT_EQ(textTool.Text(), L"ABC");
    ASSERT_TRUE(textTool.OnKeyDown(rig.ctx, kVkBack, false, false, false));
    ASSERT_EQ(textTool.Text(), L"AB");
    ASSERT_TRUE(textTool.OnChar(rig.ctx, L'\b'));
    ASSERT_EQ(textTool.Text(), L"A");

    // SetText + overlay preview
    textTool.SetText(L"Hello");
    OverlayDrawList overlay;
    textTool.BuildOverlay(overlay);
    ASSERT_TRUE(overlay.textEditBox.has_value());
    ASSERT_EQ(overlay.textPreview, L"Hello");

    // Clip to right half of edit box [25..120, 0..80)
    rig.doc.Selection().SetRect(RectI{25, 0, 95, 80}, CombineMode::Replace);

    // Commit via Enter (non-shift)
    ASSERT_TRUE(textTool.OnKeyDown(rig.ctx, kVkReturn, false, false, false));
    ASSERT_FALSE(textTool.IsActive());
    ASSERT_EQ(rasterizer.callCount, 1);
    ASSERT_EQ(rasterizer.lastText, L"Hello");
    ASSERT_EQ(rasterizer.lastFontFamily, L"Consolas");
    ASSERT_NEAR(rasterizer.lastFontSizePt, 18.0f, 1e-4f);
    ASSERT_TRUE(rasterizer.lastBold);
    ASSERT_TRUE(rasterizer.lastItalic);
    ASSERT_TRUE(rasterizer.lastUnderline);
    ASSERT_TRUE(rasterizer.lastColor == rig.ctx.primaryColor);
    ASSERT_EQ(rig.history.UndoCount(), size_t{1});

    const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
    // Left of selection (x=15, y=20) clipped out; inside selection (x=30, y=20) blended
    ASSERT_EQ(buf.GetPixel(15, 20).a, uint8_t{0});
    ASSERT_TRUE(buf.GetPixel(30, 20) == rig.ctx.primaryColor);

    const PixelBuffer committed = buf;
    ASSERT_TRUE(rig.history.Undo(rig.doc));
    ASSERT_EQ(CountNonEmptyPixels(rig.doc.ActiveLayer()->buffer, RectI{0, 0, 120, 80}), 0);
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, committed));

    // Escape cancels without calling rasterizer
    textTool.OnPointerDown(rig.ctx, PointerEvent{{5.0f, 5.0f}, 0});
    textTool.SetText(L"Cancelled");
    ASSERT_TRUE(textTool.OnKeyDown(rig.ctx, kVkEscape, false, false, false));
    ASSERT_FALSE(textTool.IsActive());
    ASSERT_EQ(rasterizer.callCount, 1);
}

TEST_CASE(BrushTool_PerModeIndependentSizes) {
    // R2 #5: Switching Brush -> Pencil -> Brush -> Eraser -> Brush preserves per-mode sizes
    TestRig rig(128, 128, ColorBGRA{0, 0, 0, 0});
    BrushTool tool(ToolId::Brush);
    tool.SetBrushStyle(BrushStyle::Round);
    tool.SetOpacity(1.0f);

    tool.SetSize(32);
    ASSERT_EQ(tool.Size(), 32);

    // Switch to Pencil (size 4), verify Brush's 32 is not clobbered
    tool.SetMode(ToolId::Pencil);
    ASSERT_EQ(tool.Id(), ToolId::Pencil);
    tool.SetSize(4);
    ASSERT_EQ(tool.Size(), 4);

    // Pencil clamps to [1..8] without affecting Brush or Eraser
    tool.SetSize(64);
    ASSERT_EQ(tool.Size(), 8);
    tool.SetSize(4);
    ASSERT_EQ(tool.Size(), 4);

    // Switch back to Brush -> still 32
    tool.SetMode(ToolId::Brush);
    ASSERT_EQ(tool.Id(), ToolId::Brush);
    ASSERT_EQ(tool.Size(), 32);

    // Switch to Eraser (size 24)
    tool.SetMode(ToolId::Eraser);
    ASSERT_EQ(tool.Id(), ToolId::Eraser);
    tool.SetSize(24);
    ASSERT_EQ(tool.Size(), 24);

    // Cycle back through Brush, Pencil, Eraser and confirm all three sizes remain independent
    tool.SetMode(ToolId::Brush);
    ASSERT_EQ(tool.Size(), 32);
    tool.SetMode(ToolId::Pencil);
    ASSERT_EQ(tool.Size(), 4);
    tool.SetMode(ToolId::Eraser);
    ASSERT_EQ(tool.Size(), 24);

    // Verify Brush strokes use size 32 after cycling from Pencil(4)
    tool.SetMode(ToolId::Brush);
    tool.OnPointerDown(rig.ctx, PointerEvent{{64.0f, 64.0f}, 0});
    tool.OnPointerUp(rig.ctx, PointerEvent{{64.0f, 64.0f}, 0});
    // Radius is 16px: pixel 12px from center must be painted, whereas Pencil(4) radius=2px would leave it empty
    ASSERT_TRUE(rig.doc.ActiveLayer()->buffer.GetPixel(76, 64).a > 0);
}

TEST_CASE(BrushTool_LargeCalligraphyContinuity) {
    // R2 #10: Large (size = 64) Calligraphy stroke produces continuous, non-scalloped coverage
    // perpendicular to the nib major axis.
    {
        TestRig rig(256, 256, ColorBGRA{0, 0, 0, 0});
        BrushTool callig(ToolId::Brush);
        callig.SetBrushStyle(BrushStyle::Calligraphy);
        callig.SetSize(64);
        callig.SetOpacity(1.0f);
        callig.SetAngleDeg(0.0f); // Wide horizontally (rx=32), thin vertically (ry=11.52)

        // Vertical stroke perpendicular to horizontal nib
        callig.OnPointerDown(rig.ctx, PointerEvent{{128.0f, 40.0f}, 0});
        callig.OnPointerMove(rig.ctx, PointerEvent{{128.0f, 200.0f}, 0});
        callig.OnPointerUp(rig.ctx, PointerEvent{{128.0f, 200.0f}, 0});

        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        // Centerline and near-edge columns (dx = +/-29 out of rx=32) must have zero scalloped gaps
        for (int32_t y = 50; y <= 190; ++y) {
            ASSERT_EQ(buf.GetPixel(128, y).a, uint8_t{255});
            ASSERT_EQ(buf.GetPixel(128 - 29, y).a, uint8_t{255});
            ASSERT_EQ(buf.GetPixel(128 + 29, y).a, uint8_t{255});
        }
    }

    // 45-degree nib with perpendicular (-45 deg) diagonal stroke
    {
        TestRig rig(256, 256, ColorBGRA{0, 0, 0, 0});
        BrushTool callig(ToolId::Brush);
        callig.SetBrushStyle(BrushStyle::Calligraphy);
        callig.SetSize(64);
        callig.SetOpacity(1.0f);
        callig.SetAngleDeg(45.0f);

        callig.OnPointerDown(rig.ctx, PointerEvent{{60.0f, 180.0f}, 0});
        callig.OnPointerMove(rig.ctx, PointerEvent{{180.0f, 60.0f}, 0});
        callig.OnPointerUp(rig.ctx, PointerEvent{{180.0f, 60.0f}, 0});

        const PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        // Sample parallel offset track (+14, +14) along the nib major axis across the diagonal stroke
        for (int32_t t = 15; t <= 105; ++t) {
            const int32_t cx = 60 + t;
            const int32_t cy = 180 - t;
            ASSERT_EQ(buf.GetPixel(cx, cy).a, uint8_t{255});
            ASSERT_EQ(buf.GetPixel(cx + 14, cy + 14).a, uint8_t{255});
            ASSERT_EQ(buf.GetPixel(cx - 14, cy - 14).a, uint8_t{255});
        }
    }
}

TEST_CASE(TextTool_LargeFontBoxHeightAndMultiLineCommit) {
    // R2 #12: Large 72pt MakeDefaultBox height >= scaled line height and multi-line/expanded box commits cleanly
    TestRig rig(600, 480, ColorBGRA{0, 0, 0, 0});
    StubTextRasterizer rasterizer;
    rig.ctx.textRasterizer = &rasterizer;

    TextTool textTool;
    textTool.SetFontFamily(L"Segoe UI");
    textTool.SetFontSizePt(72.0f);

    textTool.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
    textTool.OnPointerUp(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
    ASSERT_TRUE(textTool.IsActive());

    const int32_t minExpectedH = static_cast<int32_t>(std::ceil(72.0f * (96.0f / 72.0f) * 1.5f));
    ASSERT_TRUE(textTool.EditBox().h >= minExpectedH);

    // Also test 120pt large font scales beyond old 48/2x baseline safely
    TextTool hugeTool;
    hugeTool.SetFontSizePt(120.0f);
    hugeTool.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
    hugeTool.OnPointerUp(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
    const int32_t minHugeH = static_cast<int32_t>(std::ceil(120.0f * (96.0f / 72.0f) * 1.5f));
    ASSERT_TRUE(hugeTool.EditBox().h >= minHugeH);
    hugeTool.Cancel(rig.ctx);

    // Simulate multi-line expansion of EditBox and commit via StubTextRasterizer
    const RectI expandedBox{20, 20, 320, 320};
    textTool.SetEditBox(expandedBox);
    textTool.SetText(L"Line 1\nLine 2\nLine 3");
    textTool.Commit(rig.ctx);

    ASSERT_FALSE(textTool.IsActive());
    ASSERT_EQ(rasterizer.callCount, 1);
    ASSERT_EQ(rasterizer.lastText, L"Line 1\nLine 2\nLine 3");
    ASSERT_NEAR(rasterizer.lastFontSizePt, 72.0f, 1e-4f);
    ASSERT_EQ(rasterizer.lastMaxW, expandedBox.w);
    ASSERT_EQ(rasterizer.lastMaxH, expandedBox.h);
    ASSERT_EQ(rig.history.UndoCount(), size_t{1});
    ASSERT_TRUE(CountNonEmptyPixels(rig.doc.ActiveLayer()->buffer, expandedBox) > 0);
}

TEST_CASE(Benchmark_BrushDragThroughput) {
    // R1 Benchmark 2: 2048x2048 document, 100 OnPointerMove steps, size=48 Round brush, deferComposite=true
    TestRig rig(2048, 2048, ColorBGRA{255, 255, 255, 255});
    rig.ctx.deferComposite = true;

    BrushTool brush(ToolId::Brush);
    brush.SetBrushStyle(BrushStyle::Round);
    brush.SetSize(48);
    brush.SetOpacity(1.0f);

    brush.OnPointerDown(rig.ctx, PointerEvent{{100.0f, 100.0f}, 0});
    ASSERT_TRUE(brush.IsActive());

    constexpr int kMoves = 100;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 1; i <= kMoves; ++i) {
        const float pos = 100.0f + static_cast<float>(i) * 16.0f;
        brush.OnPointerMove(rig.ctx, PointerEvent{{pos, pos}, 0});
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double avgMoveMs = std::chrono::duration<double, std::milli>(t1 - t0).count() / kMoves;

    brush.OnPointerUp(rig.ctx, PointerEvent{{1700.0f, 1700.0f}, 0});
    ASSERT_FALSE(brush.IsActive());
    ASSERT_EQ(rig.history.UndoCount(), size_t{1});

    const PixelBuffer& layerBuf = rig.doc.ActiveLayer()->buffer;
    const PixelBuffer& compBuf = rig.doc.CompositeBuffer();
    ASSERT_TRUE(layerBuf.GetPixel(100, 100) == rig.ctx.primaryColor);
    ASSERT_TRUE(layerBuf.GetPixel(900, 900) == rig.ctx.primaryColor);
    ASSERT_TRUE(layerBuf.GetPixel(1700, 1700) == rig.ctx.primaryColor);
    ASSERT_TRUE(compBuf.GetPixel(900, 900) == rig.ctx.primaryColor);
    ASSERT_TRUE(layerBuf.GetPixel(10, 10) == (ColorBGRA{255, 255, 255, 255}));

    std::cout << "             [2K Brush Drag Benchmark] avgMove=" << avgMoveMs
              << " ms/move (" << kMoves << " moves, size=48)\n";
    ASSERT_TRUE(avgMoveMs < 1.0);
}

// ============================================================================
// SelectTool Tests (Rect/Lasso, Shift=Add/Alt=Sub, Lift, Move, Scale, Delete, Commit)
// ============================================================================

TEST_CASE(SelectTool_RectAndLasso_AddSubtract_And_UndoRedo) {
    TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});
    SelectTool selTool(ToolId::SelectRect);
    ASSERT_EQ(selTool.Id(), ToolId::SelectRect);

    // 1. Create Rect [10..40, 10..40)
    selTool.OnPointerDown(rig.ctx, PointerEvent{{10.0f, 10.0f}, 0});
    selTool.OnPointerMove(rig.ctx, PointerEvent{{40.0f, 40.0f}, 0});
    selTool.OnPointerUp(rig.ctx, PointerEvent{{40.0f, 40.0f}, 0});
    ASSERT_TRUE(rig.doc.Selection().HasSelection());
    ASSERT_EQ(rig.doc.Selection().GetAlpha(25, 25), uint8_t{255});
    ASSERT_EQ(rig.history.UndoCount(), size_t{1});

    // 2. Shift+Drag = Add [50..70, 10..40)
    selTool.OnPointerDown(rig.ctx, PointerEvent{{50.0f, 10.0f}, 0, true, false, false});
    selTool.OnPointerMove(rig.ctx, PointerEvent{{70.0f, 40.0f}, 0, true, false, false});
    selTool.OnPointerUp(rig.ctx, PointerEvent{{70.0f, 40.0f}, 0, true, false, false});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(25, 25), uint8_t{255});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(60, 25), uint8_t{255});
    ASSERT_EQ(rig.history.UndoCount(), size_t{2});

    // 3. Alt+Drag = Subtract [20..30, 20..30)
    selTool.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0, false, false, true});
    selTool.OnPointerMove(rig.ctx, PointerEvent{{30.0f, 30.0f}, 0, false, false, true});
    selTool.OnPointerUp(rig.ctx, PointerEvent{{30.0f, 30.0f}, 0, false, false, true});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(25, 25), uint8_t{0});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(12, 12), uint8_t{255});
    ASSERT_EQ(rig.history.UndoCount(), size_t{3});

    // Undo restores previous selection
    ASSERT_TRUE(rig.history.Undo(rig.doc));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(25, 25), uint8_t{255});
    ASSERT_TRUE(rig.history.Redo(rig.doc));
    ASSERT_EQ(rig.doc.Selection().GetAlpha(25, 25), uint8_t{0});

    // 4. SelectLasso polygon selection (start outside existing selection at (50, 5))
    SelectTool lasso(ToolId::SelectLasso);
    ASSERT_EQ(lasso.Id(), ToolId::SelectLasso);
    lasso.OnPointerDown(rig.ctx, PointerEvent{{50.0f, 5.0f}, 0});
    lasso.OnPointerMove(rig.ctx, PointerEvent{{90.0f, 90.0f}, 0});
    lasso.OnPointerMove(rig.ctx, PointerEvent{{10.0f, 90.0f}, 0});
    lasso.OnPointerUp(rig.ctx, PointerEvent{{10.0f, 90.0f}, 0});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(50, 60), uint8_t{255});
    ASSERT_EQ(rig.doc.Selection().GetAlpha(12, 12), uint8_t{0});
}

TEST_CASE(SelectTool_Lift_Move_Scale_Delete_Commit_UndoRedo) {
    // 1. Lift -> Move -> Scale (Nearest vs Bilinear) -> Commit -> Undo/Redo
    for (ResizeInterpolation interp : {ResizeInterpolation::Nearest, ResizeInterpolation::Bilinear}) {
        TestRig rig(100, 100, ColorBGRA{0, 0, 0, 0});
        PixelBuffer& buf = rig.doc.ActiveLayer()->buffer;
        const ColorBGRA blockColor{10, 200, 100, 255};
        for (int32_t y = 10; y < 30; ++y) {
            for (int32_t x = 10; x < 30; ++x) {
                buf.SetPixel(x, y, blockColor);
            }
        }
        buf.ClearDirty();
        const PixelBuffer beforeAll = buf;

        rig.doc.Selection().SetRect(RectI{10, 10, 20, 20}, CombineMode::Replace);

        SelectTool selTool(ToolId::SelectRect);
        selTool.SetInterpolation(interp);

        // Drag inside [10..30, 10..30) lifts pixels into floating buffer and moves +20, +10
        selTool.OnPointerDown(rig.ctx, PointerEvent{{20.0f, 20.0f}, 0});
        ASSERT_TRUE(selTool.HasFloatingSelection());
        ASSERT_EQ(selTool.FloatingRect(), (RectI{10, 10, 20, 20}));
        // Source region on active layer is cleared while floating
        ASSERT_EQ(buf.GetPixel(20, 20).a, uint8_t{0});

        selTool.OnPointerMove(rig.ctx, PointerEvent{{40.0f, 30.0f}, 0});
        selTool.OnPointerUp(rig.ctx, PointerEvent{{40.0f, 30.0f}, 0});
        ASSERT_EQ(selTool.FloatingRect(), (RectI{30, 20, 20, 20}));

        // Scale SE corner handle from (50, 40) to (70, 60) -> doubles size to 40x40
        selTool.OnPointerDown(rig.ctx, PointerEvent{{50.0f, 40.0f}, 0});
        selTool.OnPointerMove(rig.ctx, PointerEvent{{70.0f, 60.0f}, 0});
        selTool.OnPointerUp(rig.ctx, PointerEvent{{70.0f, 60.0f}, 0});
        ASSERT_EQ(selTool.FloatingRect(), (RectI{30, 20, 40, 40}));
        ASSERT_EQ(selTool.FloatingBuffer().Width(), 40);
        ASSERT_EQ(selTool.FloatingBuffer().Height(), 40);

        OverlayDrawList overlay;
        selTool.BuildOverlay(overlay);
        ASSERT_TRUE(overlay.floatingRect.has_value());
        ASSERT_TRUE(overlay.floatingPreview != nullptr);

        // Commit stamps scaled floating buffer onto active layer
        selTool.Commit(rig.ctx);
        ASSERT_FALSE(selTool.HasFloatingSelection());
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});

        ASSERT_EQ(buf.GetPixel(15, 15).a, uint8_t{0});
        ASSERT_TRUE(buf.GetPixel(50, 40) == blockColor);

        const PixelBuffer committed = buf;
        ASSERT_TRUE(rig.history.Undo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, beforeAll));
        ASSERT_TRUE(rig.history.Redo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, committed));
    }

    // 2. Delete selection (both non-floating and floating) + Undo
    {
        TestRig rig(64, 64, ColorBGRA{255, 0, 0, 255});
        const PixelBuffer orig = rig.doc.ActiveLayer()->buffer;
        rig.doc.Selection().SetRect(RectI{10, 10, 20, 20}, CombineMode::Replace);

        SelectTool selTool(ToolId::SelectRect);
        ASSERT_TRUE(selTool.OnKeyDown(rig.ctx, kVkDelete, false, false, false));
        ASSERT_EQ(rig.history.UndoCount(), size_t{1});
        ASSERT_EQ(rig.doc.ActiveLayer()->buffer.GetPixel(15, 15).a, uint8_t{0});
        ASSERT_EQ(rig.doc.ActiveLayer()->buffer.GetPixel(5, 5).a, uint8_t{255});

        ASSERT_TRUE(rig.history.Undo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, orig));

        // Lift then Delete floating selection
        selTool.OnPointerDown(rig.ctx, PointerEvent{{15.0f, 15.0f}, 0});
        selTool.OnPointerUp(rig.ctx, PointerEvent{{25.0f, 25.0f}, 0});
        ASSERT_TRUE(selTool.HasFloatingSelection());
        ASSERT_TRUE(selTool.OnKeyDown(rig.ctx, kVkDelete, false, false, false));
        ASSERT_FALSE(selTool.HasFloatingSelection());
        ASSERT_EQ(rig.doc.ActiveLayer()->buffer.GetPixel(15, 15).a, uint8_t{0});
        ASSERT_TRUE(rig.history.Undo(rig.doc));
        ASSERT_TRUE(BuffersEqual(rig.doc.ActiveLayer()->buffer, orig));
    }
}

// ============================================================================
// PickerZoomTool Tests (SampleAllLayers, Left/Right, Zoom Discrete Levels & Clamp)
// ============================================================================

TEST_CASE(PickerZoomTool_Picker_And_ZoomLevels) {
    // 1. Picker: sampleAllLayers true vs false, Left=primary vs Right=secondary
    {
        const ColorBGRA bottomColor{10, 20, 200, 255};
        const ColorBGRA topColor{220, 50, 10, 255};
        TestRig rig(32, 32, bottomColor);
        rig.doc.AddLayer(L"Top", std::nullopt, ColorBGRA{0, 0, 0, 0});
        rig.doc.SetActiveLayerIndex(1);
        rig.doc.ActiveLayer()->buffer.SetPixel(10, 10, topColor);
        rig.doc.Composite();

        ColorBGRA lastColor{};
        bool lastPrimary = false;
        int pickCalls = 0;
        rig.ctx.onColorPicked = [&](ColorBGRA c, bool isPrimary) {
            lastColor = c;
            lastPrimary = isPrimary;
            ++pickCalls;
        };

        PickerZoomTool picker(ToolId::Picker);
        ASSERT_EQ(picker.Id(), ToolId::Picker);

        // sampleAllLayers = true: sampling transparent pixel on top layer reads bottomColor from composite
        picker.SetSampleAllLayers(true);
        picker.OnPointerDown(rig.ctx, PointerEvent{{5.0f, 5.0f}, 0});
        ASSERT_EQ(pickCalls, 1);
        ASSERT_TRUE(lastPrimary);
        ASSERT_TRUE(lastColor == bottomColor);

        // Right-click on (10, 10) picks topColor as secondary
        picker.OnPointerMove(rig.ctx, PointerEvent{{10.0f, 10.0f}, 1});
        ASSERT_EQ(pickCalls, 2);
        ASSERT_FALSE(lastPrimary);
        ASSERT_TRUE(lastColor == topColor);
        picker.OnPointerUp(rig.ctx, PointerEvent{{10.0f, 10.0f}, 1});

        // sampleAllLayers = false: sampling (5, 5) reads active layer's transparent {0,0,0,0}
        picker.SetSampleAllLayers(false);
        picker.OnPointerDown(rig.ctx, PointerEvent{{5.0f, 5.0f}, 0});
        ASSERT_EQ(pickCalls, 3);
        ASSERT_TRUE(lastPrimary);
        ASSERT_TRUE(lastColor == (ColorBGRA{0, 0, 0, 0}));
    }

    // 2. Zoom: discrete levels step up/down & clamping
    {
        TestRig rig(100, 100);
        float requestedZoom = 0.0f;
        PointF requestedFocus{};
        int zoomCalls = 0;
        rig.ctx.onZoomRequested = [&](float z, PointF pt) {
            requestedZoom = z;
            requestedFocus = pt;
            ++zoomCalls;
        };

        PickerZoomTool zoom(ToolId::Zoom);
        ASSERT_EQ(zoom.Id(), ToolId::Zoom);

        // SetCurrentZoom clamping
        zoom.SetCurrentZoom(0.01f);
        ASSERT_NEAR(zoom.CurrentZoom(), PickerZoomTool::kZoomLevels.front(), 1e-6f);
        zoom.SetCurrentZoom(100.0f);
        ASSERT_NEAR(zoom.CurrentZoom(), PickerZoomTool::kZoomLevels.back(), 1e-6f);

        // Step up from 0.125 through all 10 discrete levels and verify upper clamp
        zoom.SetCurrentZoom(PickerZoomTool::kZoomLevels.front());
        for (size_t i = 1; i < PickerZoomTool::kZoomLevels.size(); ++i) {
            zoom.OnPointerDown(rig.ctx, PointerEvent{{42.0f, 55.0f}, 0});
            ASSERT_NEAR(zoom.CurrentZoom(), PickerZoomTool::kZoomLevels[i], 1e-5f);
            ASSERT_NEAR(requestedZoom, PickerZoomTool::kZoomLevels[i], 1e-5f);
            ASSERT_NEAR(requestedFocus.x, 42.0f, 1e-5f);
            ASSERT_NEAR(requestedFocus.y, 55.0f, 1e-5f);
        }
        // Extra left-click at max stays clamped at 8.0f
        zoom.OnPointerDown(rig.ctx, PointerEvent{{42.0f, 55.0f}, 0});
        ASSERT_NEAR(zoom.CurrentZoom(), 8.0f, 1e-5f);

        // Step down through all levels and verify lower clamp at 0.125f
        for (size_t i = PickerZoomTool::kZoomLevels.size() - 1; i > 0; --i) {
            zoom.OnPointerDown(rig.ctx, PointerEvent{{12.0f, 34.0f}, 1});
            ASSERT_NEAR(zoom.CurrentZoom(), PickerZoomTool::kZoomLevels[i - 1], 1e-5f);
            ASSERT_NEAR(requestedZoom, PickerZoomTool::kZoomLevels[i - 1], 1e-5f);
        }
        zoom.OnPointerDown(rig.ctx, PointerEvent{{12.0f, 34.0f}, 1});
        ASSERT_NEAR(zoom.CurrentZoom(), 0.125f, 1e-5f);
        ASSERT_TRUE(zoomCalls > 0);
    }
}

int main() {
    return ::mypaint::test::RunAllTests();
}
