#pragma once

#include "../core/Document.h"
#include "../core/HistoryManager.h"
#include "../core/PixelBuffer.h"
#include "../core/Types.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace mypaint::tools {

enum class ToolId : uint8_t {
    Pencil = 0,
    Brush,
    Eraser,
    Fill,
    Text,
    Picker,
    Zoom,
    Shape,
    SelectRect,
    SelectLasso,
    MagicWand,
    GrabCutMarker
};

enum class BrushStyle : uint8_t {
    Round = 0,
    Calligraphy,
    Airbrush,
    Marker,
    OilCrayon
};

enum class ShapeKind : uint8_t {
    Line = 0,
    BezierCurve,
    Rectangle,
    RoundedRect,
    Ellipse,
    Polygon,
    RightTriangle,
    IsoTriangle,
    Arrow,
    Star
};

struct ITextRasterizer {
    virtual ~ITextRasterizer() = default;
    virtual core::PixelBuffer Rasterize(
        const std::wstring& text,
        const std::wstring& fontFamily,
        float fontSizePt,
        bool bold,
        bool italic,
        bool underline,
        core::ColorBGRA color,
        int32_t maxWidthPx,
        int32_t maxHeightPx) = 0;
};

struct OverlayDrawList {
    struct LineSeg {
        core::PointF p1{};
        core::PointF p2{};
        core::ColorBGRA color{};
        float width = 1.0f;
        bool dashed = false;
    };

    struct RectBox {
        core::RectI rect{};
        core::ColorBGRA stroke{};
        core::ColorBGRA fill{0, 0, 0, 0};
        float strokeWidth = 1.0f;
        float radius = 0.0f;
        bool dashed = false;
    };

    struct EllipseBox {
        core::PointF center{};
        float rx = 0.0f;
        float ry = 0.0f;
        core::ColorBGRA stroke{};
        core::ColorBGRA fill{0, 0, 0, 0};
        float strokeWidth = 1.0f;
    };

    struct PolyPath {
        std::vector<core::PointF> points;
        bool closed = false;
        core::ColorBGRA stroke{};
        core::ColorBGRA fill{0, 0, 0, 0};
        float strokeWidth = 1.0f;
        bool dashed = false;
    };

    struct CursorRing {
        bool visible = false;
        core::PointF center{};
        float radius = 1.0f;
        core::ColorBGRA color{0, 0, 0, 255};
    };

    std::vector<LineSeg> lines;
    std::vector<RectBox> rects;
    std::vector<EllipseBox> ellipses;
    std::vector<PolyPath> polys;
    CursorRing cursor{};
    std::optional<core::RectI> textEditBox;
    std::wstring textPreview;
    std::optional<core::RectI> floatingRect;
    const core::PixelBuffer* floatingPreview = nullptr;
};

struct ToolContext {
    core::Document* doc = nullptr;
    core::HistoryManager* history = nullptr;
    core::ColorBGRA primaryColor{0, 0, 0, 255};
    core::ColorBGRA secondaryColor{255, 255, 255, 255};
    ITextRasterizer* textRasterizer = nullptr;
    bool deferComposite = false;
    std::function<void(core::ColorBGRA color, bool isPrimary)> onColorPicked;
    std::function<void(float zoomFactor, core::PointF focusDocPt)> onZoomRequested;
    std::function<void()> onSelectionChanged;
    std::function<void(core::RectI dirtyDocRect)> onDocumentModified;
};

struct PointerEvent {
    core::PointF docPos{};
    int32_t button = 0; // 0 = Left, 1 = Right
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
};

class ITool {
public:
    virtual ~ITool() = default;
    virtual ToolId Id() const noexcept = 0;
    virtual const wchar_t* Name() const noexcept = 0;
    virtual void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) = 0;
    virtual void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) = 0;
    virtual void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) = 0;
    virtual bool OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) {
        (void)ctx;
        (void)vkCode;
        (void)shift;
        (void)ctrl;
        (void)alt;
        return false;
    }
    virtual bool OnChar(ToolContext& ctx, wchar_t ch) {
        (void)ctx;
        (void)ch;
        return false;
    }
    virtual void Commit(ToolContext& ctx) { (void)ctx; }
    virtual void Cancel(ToolContext& ctx) { (void)ctx; }
    virtual void BuildOverlay(OverlayDrawList& out) const = 0;
    virtual bool IsActive() const noexcept = 0;
};

} // namespace mypaint::tools
