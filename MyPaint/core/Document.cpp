#include "Document.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace mypaint::core {

Document::Document() {
    NewDocument(800, 600, ColorBGRA{255, 255, 255, 255});
}

bool Document::NewDocument(int32_t width, int32_t height, ColorBGRA bgColor) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    auto baseLayer = std::make_unique<Layer>();
    if (!baseLayer->buffer.Create(width, height, bgColor)) {
        return false;
    }
    baseLayer->buffer.ClearDirty();
    baseLayer->id = 1;
    baseLayer->name = L"Background";
    baseLayer->visible = true;
    baseLayer->locked = false;
    baseLayer->opacity = 1.0f;
    baseLayer->blendMode = BlendMode::Normal;

    PixelBuffer newComposite;
    if (!newComposite.Create(width, height, ColorBGRA{0, 0, 0, 0})) {
        return false;
    }
    std::vector<uint8_t> newPremul;
    try {
        newPremul.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4ULL, 0);
    } catch (...) {
        return false;
    }

    m_width = width;
    m_height = height;
    m_layers.clear();
    m_layers.push_back(std::move(baseLayer));
    m_activeLayerIndex = 0;
    m_nextLayerId = 2;
    m_selection.Resize(width, height);
    m_composite = std::move(newComposite);
    m_premulComposite = std::move(newPremul);
    m_modified = false;

    Composite();
    return true;
}

bool Document::SetActiveLayerIndex(size_t index) {
    if (index >= m_layers.size()) {
        return false;
    }
    m_activeLayerIndex = index;
    return true;
}

Layer* Document::ActiveLayer() noexcept {
    if (m_activeLayerIndex >= m_layers.size()) {
        return nullptr;
    }
    return m_layers[m_activeLayerIndex].get();
}

const Layer* Document::ActiveLayer() const noexcept {
    if (m_activeLayerIndex >= m_layers.size()) {
        return nullptr;
    }
    return m_layers[m_activeLayerIndex].get();
}

Layer* Document::GetLayer(size_t index) noexcept {
    if (index >= m_layers.size()) {
        return nullptr;
    }
    return m_layers[index].get();
}

const Layer* Document::GetLayer(size_t index) const noexcept {
    if (index >= m_layers.size()) {
        return nullptr;
    }
    return m_layers[index].get();
}

int Document::FindLayerIndexById(uint64_t layerId) const noexcept {
    for (size_t i = 0; i < m_layers.size(); ++i) {
        if (m_layers[i] && m_layers[i]->id == layerId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

size_t Document::AddLayer(
    const std::wstring& name,
    std::optional<size_t> insertAt,
    ColorBGRA fill) {
    auto layer = std::make_unique<Layer>();
    if (!layer->buffer.Create(m_width, m_height, fill)) {
        return m_activeLayerIndex;
    }
    layer->buffer.ClearDirty();
    layer->id = m_nextLayerId++;
    layer->name = name;
    layer->visible = true;
    layer->locked = false;
    layer->opacity = 1.0f;
    layer->blendMode = BlendMode::Normal;

    const size_t pos = insertAt.has_value()
        ? (std::min)(*insertAt, m_layers.size())
        : (std::min)(m_activeLayerIndex + 1, m_layers.size());
    m_layers.insert(m_layers.begin() + static_cast<ptrdiff_t>(pos), std::move(layer));
    m_activeLayerIndex = pos;
    m_modified = true;
    Composite();
    return pos;
}

size_t Document::DuplicateLayer(size_t index) {
    if (index >= m_layers.size() || !m_layers[index]) {
        return (std::numeric_limits<size_t>::max)();
    }
    auto copy = m_layers[index]->Clone();
    copy->id = m_nextLayerId++;
    copy->name += L" Copy";
    const size_t pos = index + 1;
    m_layers.insert(m_layers.begin() + static_cast<ptrdiff_t>(pos), std::move(copy));
    m_activeLayerIndex = pos;
    m_modified = true;
    Composite();
    return pos;
}

bool Document::DeleteLayer(size_t index) {
    if (m_layers.size() <= 1 || index >= m_layers.size()) {
        return false;
    }
    m_layers.erase(m_layers.begin() + static_cast<ptrdiff_t>(index));
    if (m_activeLayerIndex >= m_layers.size()) {
        m_activeLayerIndex = m_layers.size() - 1;
    } else if (index < m_activeLayerIndex) {
        --m_activeLayerIndex;
    }
    m_modified = true;
    Composite();
    return true;
}

bool Document::MoveLayer(size_t fromIndex, size_t toIndex) {
    if (fromIndex >= m_layers.size() || toIndex >= m_layers.size()) {
        return false;
    }
    if (fromIndex == toIndex) {
        return true;
    }

    auto moved = std::move(m_layers[fromIndex]);
    m_layers.erase(m_layers.begin() + static_cast<ptrdiff_t>(fromIndex));
    m_layers.insert(m_layers.begin() + static_cast<ptrdiff_t>(toIndex), std::move(moved));

    if (m_activeLayerIndex == fromIndex) {
        m_activeLayerIndex = toIndex;
    } else if (fromIndex < m_activeLayerIndex && toIndex >= m_activeLayerIndex) {
        --m_activeLayerIndex;
    } else if (fromIndex > m_activeLayerIndex && toIndex <= m_activeLayerIndex) {
        ++m_activeLayerIndex;
    }

    m_modified = true;
    Composite();
    return true;
}

bool Document::MergeDown(size_t index) {
    if (index == 0 || index >= m_layers.size()) {
        return false;
    }
    Layer* lower = m_layers[index - 1].get();
    const Layer* upper = m_layers[index].get();
    if (!lower || !upper) {
        return false;
    }

    if (upper->visible && upper->opacity > 0.0f) {
        lower->buffer.BlendOver(upper->buffer, 0, 0, upper->opacity, upper->blendMode);
        lower->buffer.ClearDirty();
    }

    m_layers.erase(m_layers.begin() + static_cast<ptrdiff_t>(index));
    if (m_activeLayerIndex == index) {
        m_activeLayerIndex = index - 1;
    } else if (m_activeLayerIndex > index) {
        --m_activeLayerIndex;
    }
    if (m_activeLayerIndex >= m_layers.size()) {
        m_activeLayerIndex = m_layers.size() - 1;
    }

    m_modified = true;
    Composite();
    return true;
}

void Document::FlattenAll(ColorBGRA bgColor) {
    auto flat = std::make_unique<Layer>();
    if (!flat->buffer.Create(m_width, m_height, bgColor)) {
        return;
    }
    for (const auto& layer : m_layers) {
        if (layer && layer->visible && layer->opacity > 0.0f) {
            flat->buffer.BlendOver(layer->buffer, 0, 0, layer->opacity, layer->blendMode);
        }
    }
    flat->buffer.ClearDirty();
    flat->id = m_nextLayerId++;
    flat->name = L"Background";
    flat->visible = true;
    flat->locked = false;
    flat->opacity = 1.0f;
    flat->blendMode = BlendMode::Normal;

    m_layers.clear();
    m_layers.push_back(std::move(flat));
    m_activeLayerIndex = 0;
    m_modified = true;
    Composite();
}

bool Document::EnsureCompositeBuffers() {
    if (m_width <= 0 || m_height <= 0) {
        return false;
    }
    const size_t expectedBytes = static_cast<size_t>(m_width) * static_cast<size_t>(m_height) * 4ULL;
    const bool needCreate =
        !m_composite.IsValid() ||
        m_composite.Width() != m_width ||
        m_composite.Height() != m_height ||
        m_premulComposite.size() != expectedBytes;

    if (needCreate) {
        if (!m_composite.Create(m_width, m_height, ColorBGRA{0, 0, 0, 0})) {
            return false;
        }
        m_premulComposite.assign(expectedBytes, 0);
    }
    return true;
}

void Document::Composite(std::optional<RectI> dirtyRegion) {
    const bool reallocated =
        !m_composite.IsValid() ||
        m_composite.Width() != m_width ||
        m_composite.Height() != m_height ||
        m_premulComposite.size() != static_cast<size_t>(m_width) * static_cast<size_t>(m_height) * 4ULL;

    if (!EnsureCompositeBuffers()) {
        return;
    }

    const RectI fullRect{0, 0, m_width, m_height};
    const RectI region = (dirtyRegion.has_value() && !reallocated)
        ? dirtyRegion->Intersect(fullRect)
        : fullRect;

    if (region.IsEmpty()) {
        return;
    }

    const size_t clearRowBytes = static_cast<size_t>(region.w) * 4ULL;
    for (int32_t dy = 0; dy < region.h; ++dy) {
        uint8_t* row = m_composite.RowPtr(region.y + dy) + static_cast<size_t>(region.x) * 4ULL;
        std::memset(row, 0, clearRowBytes);
    }

    for (const auto& layer : m_layers) {
        if (!layer || !layer->visible || layer->opacity <= 0.0f) {
            continue;
        }
        m_composite.BlendOver(layer->buffer, region.x, region.y, layer->opacity, layer->blendMode, &region);
    }
    m_composite.ClearDirty();

    uint8_t* premulDst = m_premulComposite.data() +
        (static_cast<size_t>(region.y) * static_cast<size_t>(m_width) + static_cast<size_t>(region.x)) * 4ULL;
    m_composite.ConvertToPremultiplied(region, premulDst, m_width * 4);
}

ColorBGRA Document::SampleCompositePixel(int32_t x, int32_t y) const noexcept {
    return m_composite.GetPixel(x, y);
}

ColorBGRA Document::SampleActiveLayerPixel(int32_t x, int32_t y) const noexcept {
    const Layer* active = ActiveLayer();
    if (!active) {
        return ColorBGRA{0, 0, 0, 0};
    }
    return active->buffer.GetPixel(x, y);
}

void Document::Crop(RectI region) {
    const RectI clipped = region.Intersect(RectI{0, 0, m_width, m_height});
    if (clipped.IsEmpty()) {
        return;
    }
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.Crop(clipped);
        }
    }
    m_selection = m_selection.Crop(clipped);
    m_width = clipped.w;
    m_height = clipped.h;
    m_modified = true;
    Composite();
}

void Document::ResizeCanvas(int32_t newW, int32_t newH, int32_t offsetX, int32_t offsetY) {
    if (newW <= 0 || newH <= 0) {
        return;
    }
    for (auto& layer : m_layers) {
        if (layer) {
            PixelBuffer next;
            if (next.Create(newW, newH, ColorBGRA{0, 0, 0, 0})) {
                next.PasteRegion(layer->buffer, offsetX, offsetY);
                next.ClearDirty();
                layer->buffer = std::move(next);
            }
        }
    }
    m_selection = m_selection.ShiftCanvas(newW, newH, offsetX, offsetY);
    m_width = newW;
    m_height = newH;
    m_modified = true;
    Composite();
}

void Document::ResizeImage(int32_t newW, int32_t newH, ResizeInterpolation interp) {
    if (newW <= 0 || newH <= 0) {
        return;
    }
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.Resize(newW, newH, interp);
        }
    }
    m_selection = m_selection.ResizeCopy(newW, newH);
    m_width = newW;
    m_height = newH;
    m_modified = true;
    Composite();
}

void Document::Rotate90CW() {
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.Rotate90CW();
        }
    }
    m_selection = m_selection.Rotate90CW();
    std::swap(m_width, m_height);
    m_modified = true;
    Composite();
}

void Document::Rotate90CCW() {
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.Rotate90CCW();
        }
    }
    m_selection = m_selection.Rotate90CCW();
    std::swap(m_width, m_height);
    m_modified = true;
    Composite();
}

void Document::Rotate180() {
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.Rotate180();
        }
    }
    m_selection = m_selection.Rotate180();
    m_modified = true;
    Composite();
}

void Document::FlipHorizontal() {
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.FlipHorizontal();
        }
    }
    m_selection = m_selection.FlipHorizontal();
    m_modified = true;
    Composite();
}

void Document::FlipVertical() {
    for (auto& layer : m_layers) {
        if (layer) {
            layer->buffer = layer->buffer.FlipVertical();
        }
    }
    m_selection = m_selection.FlipVertical();
    m_modified = true;
    Composite();
}

DocumentStateSnapshot Document::CaptureSnapshot() const {
    DocumentStateSnapshot snap;
    snap.width = m_width;
    snap.height = m_height;
    snap.activeLayerIndex = m_activeLayerIndex;
    snap.selection = m_selection;
    snap.nextLayerId = m_nextLayerId;
    snap.layers.reserve(m_layers.size());
    for (const auto& layer : m_layers) {
        if (layer) {
            snap.layers.push_back(*layer);
        }
    }
    return snap;
}

void Document::RestoreSnapshot(const DocumentStateSnapshot& snapshot) {
    if (snapshot.width <= 0 || snapshot.height <= 0 || snapshot.layers.empty()) {
        return;
    }
    std::vector<std::unique_ptr<Layer>> restored;
    restored.reserve(snapshot.layers.size());
    for (const auto& srcLayer : snapshot.layers) {
        auto copy = std::make_unique<Layer>(srcLayer);
        restored.push_back(std::move(copy));
    }

    m_width = snapshot.width;
    m_height = snapshot.height;
    m_layers = std::move(restored);
    m_activeLayerIndex = (std::min)(snapshot.activeLayerIndex, m_layers.size() - 1);
    m_selection = snapshot.selection;
    m_nextLayerId = (std::max)(snapshot.nextLayerId, m_nextLayerId);
    Composite();
}

bool Document::InsertLayerAt(size_t index, std::unique_ptr<Layer> layer) {
    if (!layer || layer->buffer.Width() != m_width || layer->buffer.Height() != m_height) {
        return false;
    }
    const size_t pos = (std::min)(index, m_layers.size());
    if (layer->id >= m_nextLayerId) {
        m_nextLayerId = layer->id + 1;
    }
    m_layers.insert(m_layers.begin() + static_cast<ptrdiff_t>(pos), std::move(layer));
    m_activeLayerIndex = pos;
    m_modified = true;
    Composite();
    return true;
}

bool Document::ReplaceLayerAt(size_t index, std::unique_ptr<Layer> layer) {
    if (!layer || index >= m_layers.size() ||
        layer->buffer.Width() != m_width || layer->buffer.Height() != m_height) {
        return false;
    }
    if (layer->id >= m_nextLayerId) {
        m_nextLayerId = layer->id + 1;
    }
    m_layers[index] = std::move(layer);
    m_modified = true;
    Composite();
    return true;
}

bool Document::RemoveLayerAt(size_t index) {
    return DeleteLayer(index);
}

} // namespace mypaint::core
