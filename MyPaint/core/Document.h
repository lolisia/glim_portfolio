#pragma once

#include "Layer.h"
#include "PixelBuffer.h"
#include "SelectionMask.h"
#include "Types.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mypaint::core {

struct DocumentStateSnapshot {
    int32_t width = 0;
    int32_t height = 0;
    std::vector<Layer> layers;
    size_t activeLayerIndex = 0;
    SelectionMask selection;
    uint64_t nextLayerId = 1;
};

class Document {
public:
    Document();

    bool NewDocument(int32_t width, int32_t height, ColorBGRA bgColor = {255, 255, 255, 255});

    int32_t Width() const noexcept { return m_width; }
    int32_t Height() const noexcept { return m_height; }

    size_t LayerCount() const noexcept { return m_layers.size(); }
    size_t ActiveLayerIndex() const noexcept { return m_activeLayerIndex; }
    bool SetActiveLayerIndex(size_t index);

    Layer* ActiveLayer() noexcept;
    const Layer* ActiveLayer() const noexcept;
    Layer* GetLayer(size_t index) noexcept;
    const Layer* GetLayer(size_t index) const noexcept;
    int FindLayerIndexById(uint64_t layerId) const noexcept;

    size_t AddLayer(
        const std::wstring& name,
        std::optional<size_t> insertAt = std::nullopt,
        ColorBGRA fill = {0, 0, 0, 0});
    size_t DuplicateLayer(size_t index);
    bool DeleteLayer(size_t index);
    bool MoveLayer(size_t fromIndex, size_t toIndex);
    bool MergeDown(size_t index);
    void FlattenAll(ColorBGRA bgColor = {0, 0, 0, 0});

    SelectionMask& Selection() noexcept { return m_selection; }
    const SelectionMask& Selection() const noexcept { return m_selection; }

    void Composite(std::optional<RectI> dirtyRegion = std::nullopt);
    const PixelBuffer& CompositeBuffer() const noexcept { return m_composite; }
    const uint8_t* PremultipliedCompositeData() const noexcept { return m_premulComposite.data(); }

    ColorBGRA SampleCompositePixel(int32_t x, int32_t y) const noexcept;
    ColorBGRA SampleActiveLayerPixel(int32_t x, int32_t y) const noexcept;

    void Crop(RectI region);
    void ResizeCanvas(int32_t newW, int32_t newH, int32_t offsetX, int32_t offsetY);
    void ResizeImage(int32_t newW, int32_t newH, ResizeInterpolation interp);
    void Rotate90CW();
    void Rotate90CCW();
    void Rotate180();
    void FlipHorizontal();
    void FlipVertical();

    bool IsModified() const noexcept { return m_modified; }
    void SetModified(bool modified) noexcept { m_modified = modified; }

    DocumentStateSnapshot CaptureSnapshot() const;
    void RestoreSnapshot(const DocumentStateSnapshot& snapshot);

    // Layer snapshot helpers for HistoryManager commands
    bool InsertLayerAt(size_t index, std::unique_ptr<Layer> layer);
    bool ReplaceLayerAt(size_t index, std::unique_ptr<Layer> layer);
    bool RemoveLayerAt(size_t index);

private:
    bool EnsureCompositeBuffers();

    int32_t m_width = 0;
    int32_t m_height = 0;
    std::vector<std::unique_ptr<Layer>> m_layers;
    size_t m_activeLayerIndex = 0;
    uint64_t m_nextLayerId = 1;
    SelectionMask m_selection;
    PixelBuffer m_composite;
    std::vector<uint8_t> m_premulComposite;
    bool m_modified = false;
};

} // namespace mypaint::core
