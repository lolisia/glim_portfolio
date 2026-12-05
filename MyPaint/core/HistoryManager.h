#pragma once

#include "Document.h"
#include "Layer.h"
#include "PixelBuffer.h"
#include "SelectionMask.h"
#include "Types.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace mypaint::core {

class IHistoryCommand {
public:
    virtual ~IHistoryCommand() = default;
    virtual void Undo(Document& doc) = 0;
    virtual void Redo(Document& doc) = 0;
    virtual size_t MemoryBytes() const noexcept = 0;
    virtual const std::wstring& Description() const noexcept = 0;
};

class PixelTileDeltaCommand final : public IHistoryCommand {
public:
    PixelTileDeltaCommand(
        uint64_t layerId,
        RectI rect,
        PixelBuffer beforeSlice,
        PixelBuffer afterSlice,
        std::wstring desc);

    void Undo(Document& doc) override;
    void Redo(Document& doc) override;
    size_t MemoryBytes() const noexcept override;
    const std::wstring& Description() const noexcept override { return m_desc; }

private:
    uint64_t m_layerId = 0;
    RectI m_rect{};
    PixelBuffer m_beforeSlice;
    PixelBuffer m_afterSlice;
    std::wstring m_desc;
};

class LayerSnapshotCommand final : public IHistoryCommand {
public:
    LayerSnapshotCommand(
        size_t layerIndex,
        std::unique_ptr<Layer> before,
        std::unique_ptr<Layer> after,
        std::wstring desc);

    void Undo(Document& doc) override;
    void Redo(Document& doc) override;
    size_t MemoryBytes() const noexcept override;
    const std::wstring& Description() const noexcept override { return m_desc; }

private:
    size_t m_layerIndex = 0;
    std::unique_ptr<Layer> m_before;
    std::unique_ptr<Layer> m_after;
    std::wstring m_desc;
};

class SelectionChangeCommand final : public IHistoryCommand {
public:
    SelectionChangeCommand(
        SelectionMask before,
        SelectionMask after,
        std::wstring desc);

    void Undo(Document& doc) override;
    void Redo(Document& doc) override;
    size_t MemoryBytes() const noexcept override;
    const std::wstring& Description() const noexcept override { return m_desc; }

private:
    SelectionMask m_before;
    SelectionMask m_after;
    std::wstring m_desc;
};

class DocumentSnapshotCommand final : public IHistoryCommand {
public:
    DocumentSnapshotCommand(
        DocumentStateSnapshot before,
        DocumentStateSnapshot after,
        std::wstring desc);

    void Undo(Document& doc) override;
    void Redo(Document& doc) override;
    size_t MemoryBytes() const noexcept override;
    const std::wstring& Description() const noexcept override { return m_desc; }

private:
    DocumentStateSnapshot m_before;
    DocumentStateSnapshot m_after;
    std::wstring m_desc;
};

class HistoryManager {
public:
    static constexpr size_t kDefaultMaxSteps = 50;
    static constexpr size_t kDefaultMaxMemoryBytes = 512ULL * 1024ULL * 1024ULL;

    explicit HistoryManager(
        size_t maxSteps = kDefaultMaxSteps,
        size_t maxMemoryBytes = kDefaultMaxMemoryBytes);

    void SetMaxSteps(size_t maxSteps);
    void SetMaxMemoryBytes(size_t maxMemoryBytes);
    size_t MaxSteps() const noexcept { return m_maxSteps; }
    size_t MaxMemoryBytes() const noexcept { return m_maxMemoryBytes; }

    void Push(std::unique_ptr<IHistoryCommand> cmd);
    bool CanUndo() const noexcept { return !m_undoStack.empty(); }
    bool CanRedo() const noexcept { return !m_redoStack.empty(); }
    bool Undo(Document& doc);
    bool Redo(Document& doc);
    void Clear();

    size_t UndoCount() const noexcept { return m_undoStack.size(); }
    size_t RedoCount() const noexcept { return m_redoStack.size(); }
    size_t TotalMemoryBytes() const noexcept { return m_totalMemoryBytes; }

    std::wstring NextUndoDescription() const;
    std::wstring NextRedoDescription() const;

private:
    void EnforceLimits();

    size_t m_maxSteps = kDefaultMaxSteps;
    size_t m_maxMemoryBytes = kDefaultMaxMemoryBytes;
    std::deque<std::unique_ptr<IHistoryCommand>> m_undoStack;
    std::vector<std::unique_ptr<IHistoryCommand>> m_redoStack;
    size_t m_totalMemoryBytes = 0;
};

} // namespace mypaint::core
