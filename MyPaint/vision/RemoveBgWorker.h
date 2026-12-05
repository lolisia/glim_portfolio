#pragma once

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "core/PixelBuffer.h"
#include "vision/GrabCutEngine.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace mypaint::vision {

class RemoveBgWorker {
public:
    RemoveBgWorker() = default;
    ~RemoveBgWorker();

    RemoveBgWorker(const RemoveBgWorker&) = delete;
    RemoveBgWorker& operator=(const RemoveBgWorker&) = delete;
    RemoveBgWorker(RemoveBgWorker&&) = delete;
    RemoveBgWorker& operator=(RemoveBgWorker&&) = delete;

    // Accepts PixelBuffer and GrabCutSessionState by value so the background thread
    // never touches live Document or UI memory.
    bool StartAsync(
        core::PixelBuffer srcCopy,
        GrabCutParams params,
        GrabCutSessionState stateCopy,
        std::vector<TrimapLabel> fullResUserBrushTrimapCopy = {},
        std::function<void(GrabCutResult, GrabCutSessionState)> onCompleted = nullptr);

    void Cancel() noexcept;
    bool IsRunning() const noexcept;
    float Progress() const noexcept;
    void Wait();

    bool HasResult() const;
    bool TakeResult(GrabCutResult& outResult, GrabCutSessionState& outState);
    bool TakeResult(GrabCutResult& outResult);

    static bool ApplyAlphaToActiveLayer(
        core::Document& doc,
        core::HistoryManager& history,
        const std::vector<uint8_t>& alphaMask);

    static bool ExtractSubjectToNewLayer(
        core::Document& doc,
        core::HistoryManager& history,
        const std::vector<uint8_t>& alphaMask);

    static bool ConvertToSelectionMask(
        core::Document& doc,
        core::HistoryManager& history,
        const std::vector<uint8_t>& alphaMask);

private:
    std::thread m_thread;
    std::atomic<bool> m_cancelRequested{false};
    std::atomic<bool> m_running{false};
    std::atomic<float> m_progress{0.0f};

    mutable std::mutex m_resultMutex;
    GrabCutResult m_result{};
    GrabCutSessionState m_resultState{};
    bool m_hasResult = false;
};

} // namespace mypaint::vision
