#include "HistoryManager.h"

#include <algorithm>
#include <utility>

namespace mypaint::core {

namespace {

size_t PixelBufferBytes(const PixelBuffer& buf) noexcept {
    if (!buf.IsValid()) {
        return 0;
    }
    return static_cast<size_t>(buf.Stride()) * static_cast<size_t>(buf.Height());
}

size_t LayerBytes(const Layer& layer) noexcept {
    return sizeof(Layer) + layer.name.size() * sizeof(wchar_t) + PixelBufferBytes(layer.buffer);
}

size_t SelectionBytes(const SelectionMask& sel) noexcept {
    return sizeof(SelectionMask) + sel.Data().size();
}

size_t SnapshotBytes(const DocumentStateSnapshot& snap) noexcept {
    size_t total = sizeof(DocumentStateSnapshot) + SelectionBytes(snap.selection);
    for (const auto& layer : snap.layers) {
        total += LayerBytes(layer);
    }
    return total;
}

} // namespace

PixelTileDeltaCommand::PixelTileDeltaCommand(
    uint64_t layerId,
    RectI rect,
    PixelBuffer beforeSlice,
    PixelBuffer afterSlice,
    std::wstring desc)
    : m_layerId(layerId)
    , m_rect(rect)
    , m_beforeSlice(std::move(beforeSlice))
    , m_afterSlice(std::move(afterSlice))
    , m_desc(std::move(desc)) {
}

void PixelTileDeltaCommand::Undo(Document& doc) {
    const int idx = doc.FindLayerIndexById(m_layerId);
    if (idx < 0) {
        return;
    }
    Layer* layer = doc.GetLayer(static_cast<size_t>(idx));
    if (!layer || !m_beforeSlice.IsValid()) {
        return;
    }
    layer->buffer.PasteRegion(m_beforeSlice, m_rect.x, m_rect.y);
    layer->buffer.ClearDirty();
    doc.Composite(m_rect);
    doc.SetModified(true);
}

void PixelTileDeltaCommand::Redo(Document& doc) {
    const int idx = doc.FindLayerIndexById(m_layerId);
    if (idx < 0) {
        return;
    }
    Layer* layer = doc.GetLayer(static_cast<size_t>(idx));
    if (!layer || !m_afterSlice.IsValid()) {
        return;
    }
    layer->buffer.PasteRegion(m_afterSlice, m_rect.x, m_rect.y);
    layer->buffer.ClearDirty();
    doc.Composite(m_rect);
    doc.SetModified(true);
}

size_t PixelTileDeltaCommand::MemoryBytes() const noexcept {
    return sizeof(*this) +
           PixelBufferBytes(m_beforeSlice) +
           PixelBufferBytes(m_afterSlice) +
           m_desc.size() * sizeof(wchar_t);
}

LayerSnapshotCommand::LayerSnapshotCommand(
    size_t layerIndex,
    std::unique_ptr<Layer> before,
    std::unique_ptr<Layer> after,
    std::wstring desc)
    : m_layerIndex(layerIndex)
    , m_before(std::move(before))
    , m_after(std::move(after))
    , m_desc(std::move(desc)) {
}

void LayerSnapshotCommand::Undo(Document& doc) {
    if (m_before && m_after) {
        doc.ReplaceLayerAt(m_layerIndex, m_before->Clone());
    } else if (!m_before && m_after) {
        doc.RemoveLayerAt(m_layerIndex);
    } else if (m_before && !m_after) {
        doc.InsertLayerAt(m_layerIndex, m_before->Clone());
    }
}

void LayerSnapshotCommand::Redo(Document& doc) {
    if (m_before && m_after) {
        doc.ReplaceLayerAt(m_layerIndex, m_after->Clone());
    } else if (!m_before && m_after) {
        doc.InsertLayerAt(m_layerIndex, m_after->Clone());
    } else if (m_before && !m_after) {
        doc.RemoveLayerAt(m_layerIndex);
    }
}

size_t LayerSnapshotCommand::MemoryBytes() const noexcept {
    size_t bytes = sizeof(*this) + m_desc.size() * sizeof(wchar_t);
    if (m_before) {
        bytes += LayerBytes(*m_before);
    }
    if (m_after) {
        bytes += LayerBytes(*m_after);
    }
    return bytes;
}

SelectionChangeCommand::SelectionChangeCommand(
    SelectionMask before,
    SelectionMask after,
    std::wstring desc)
    : m_before(std::move(before))
    , m_after(std::move(after))
    , m_desc(std::move(desc)) {
}

void SelectionChangeCommand::Undo(Document& doc) {
    doc.Selection() = m_before;
    doc.SetModified(true);
}

void SelectionChangeCommand::Redo(Document& doc) {
    doc.Selection() = m_after;
    doc.SetModified(true);
}

size_t SelectionChangeCommand::MemoryBytes() const noexcept {
    return sizeof(*this) + SelectionBytes(m_before) + SelectionBytes(m_after) + m_desc.size() * sizeof(wchar_t);
}

DocumentSnapshotCommand::DocumentSnapshotCommand(
    DocumentStateSnapshot before,
    DocumentStateSnapshot after,
    std::wstring desc)
    : m_before(std::move(before))
    , m_after(std::move(after))
    , m_desc(std::move(desc)) {
}

void DocumentSnapshotCommand::Undo(Document& doc) {
    doc.RestoreSnapshot(m_before);
    doc.SetModified(true);
}

void DocumentSnapshotCommand::Redo(Document& doc) {
    doc.RestoreSnapshot(m_after);
    doc.SetModified(true);
}

size_t DocumentSnapshotCommand::MemoryBytes() const noexcept {
    return sizeof(*this) + SnapshotBytes(m_before) + SnapshotBytes(m_after) + m_desc.size() * sizeof(wchar_t);
}

HistoryManager::HistoryManager(size_t maxSteps, size_t maxMemoryBytes)
    : m_maxSteps((std::max)(size_t{1}, maxSteps))
    , m_maxMemoryBytes(maxMemoryBytes) {
}

void HistoryManager::SetMaxSteps(size_t maxSteps) {
    m_maxSteps = (std::max)(size_t{1}, maxSteps);
    EnforceLimits();
}

void HistoryManager::SetMaxMemoryBytes(size_t maxMemoryBytes) {
    m_maxMemoryBytes = maxMemoryBytes;
    EnforceLimits();
}

void HistoryManager::Push(std::unique_ptr<IHistoryCommand> cmd) {
    if (!cmd) {
        return;
    }

    for (const auto& redoCmd : m_redoStack) {
        const size_t b = redoCmd->MemoryBytes();
        m_totalMemoryBytes = (m_totalMemoryBytes >= b) ? (m_totalMemoryBytes - b) : 0;
    }
    m_redoStack.clear();

    m_totalMemoryBytes += cmd->MemoryBytes();
    m_undoStack.push_back(std::move(cmd));

    EnforceLimits();
}

bool HistoryManager::Undo(Document& doc) {
    if (m_undoStack.empty()) {
        return false;
    }
    auto cmd = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    cmd->Undo(doc);
    m_redoStack.push_back(std::move(cmd));
    return true;
}

bool HistoryManager::Redo(Document& doc) {
    if (m_redoStack.empty()) {
        return false;
    }
    auto cmd = std::move(m_redoStack.back());
    m_redoStack.pop_back();
    cmd->Redo(doc);
    m_undoStack.push_back(std::move(cmd));
    return true;
}

void HistoryManager::Clear() {
    m_undoStack.clear();
    m_redoStack.clear();
    m_totalMemoryBytes = 0;
}

std::wstring HistoryManager::NextUndoDescription() const {
    if (m_undoStack.empty()) {
        return {};
    }
    return m_undoStack.back()->Description();
}

std::wstring HistoryManager::NextRedoDescription() const {
    if (m_redoStack.empty()) {
        return {};
    }
    return m_redoStack.back()->Description();
}

void HistoryManager::EnforceLimits() {
    while (m_undoStack.size() > m_maxSteps ||
           (m_totalMemoryBytes > m_maxMemoryBytes && m_undoStack.size() > 1)) {
        const size_t b = m_undoStack.front()->MemoryBytes();
        m_totalMemoryBytes = (m_totalMemoryBytes >= b) ? (m_totalMemoryBytes - b) : 0;
        m_undoStack.pop_front();
    }
}

} // namespace mypaint::core
