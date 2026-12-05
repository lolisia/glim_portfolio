#include "vision/RemoveBgWorker.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace mypaint::vision {

RemoveBgWorker::~RemoveBgWorker() {
    Cancel();
    Wait();
}

bool RemoveBgWorker::StartAsync(
    core::PixelBuffer srcCopy,
    GrabCutParams params,
    GrabCutSessionState stateCopy,
    std::vector<TrimapLabel> fullResUserBrushTrimapCopy,
    std::function<void(GrabCutResult, GrabCutSessionState)> onCompleted) {
    Cancel();
    Wait();

    if (!srcCopy.IsValid()) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_resultMutex);
        m_result = GrabCutResult{};
        m_resultState = GrabCutSessionState{};
        m_hasResult = false;
    }

    m_cancelRequested.store(false, std::memory_order_release);
    m_progress.store(0.0f, std::memory_order_release);
    m_running.store(true, std::memory_order_release);

    try {
        m_thread = std::thread(
            [this,
             src = std::move(srcCopy),
             params,
             state = std::move(stateCopy),
             trimap = std::move(fullResUserBrushTrimapCopy),
             callback = std::move(onCompleted)]() mutable {
                GrabCutEngine engine;
                const std::vector<TrimapLabel>* trimapPtr = trimap.empty() ? nullptr : &trimap;

                GrabCutResult res = engine.Run(
                    src,
                    params,
                    state,
                    trimapPtr,
                    &m_cancelRequested,
                    [this](float p) {
                        m_progress.store((std::max)(0.0f, (std::min)(1.0f, p)), std::memory_order_relaxed);
                    });

                {
                    std::lock_guard<std::mutex> lock(m_resultMutex);
                    m_result = res;
                    m_resultState = state;
                    m_hasResult = true;
                }

                if (res.success) {
                    m_progress.store(1.0f, std::memory_order_release);
                }

                m_running.store(false, std::memory_order_release);

                if (callback) {
                    callback(std::move(res), std::move(state));
                }
            });
    } catch (...) {
        m_running.store(false, std::memory_order_release);
        return false;
    }

    return true;
}

void RemoveBgWorker::Cancel() noexcept {
    m_cancelRequested.store(true, std::memory_order_release);
}

bool RemoveBgWorker::IsRunning() const noexcept {
    return m_running.load(std::memory_order_acquire);
}

float RemoveBgWorker::Progress() const noexcept {
    return m_progress.load(std::memory_order_relaxed);
}

void RemoveBgWorker::Wait() {
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_running.store(false, std::memory_order_release);
}

bool RemoveBgWorker::HasResult() const {
    std::lock_guard<std::mutex> lock(m_resultMutex);
    return m_hasResult;
}

bool RemoveBgWorker::TakeResult(GrabCutResult& outResult, GrabCutSessionState& outState) {
    std::lock_guard<std::mutex> lock(m_resultMutex);
    if (!m_hasResult) {
        return false;
    }
    outResult = std::move(m_result);
    outState = std::move(m_resultState);
    m_hasResult = false;
    return true;
}

bool RemoveBgWorker::TakeResult(GrabCutResult& outResult) {
    std::lock_guard<std::mutex> lock(m_resultMutex);
    if (!m_hasResult) {
        return false;
    }
    outResult = std::move(m_result);
    m_resultState = GrabCutSessionState{};
    m_hasResult = false;
    return true;
}

bool RemoveBgWorker::ApplyAlphaToActiveLayer(
    core::Document& doc,
    core::HistoryManager& history,
    const std::vector<uint8_t>& alphaMask) {
    const int32_t w = doc.Width();
    const int32_t h = doc.Height();
    if (w <= 0 || h <= 0) {
        return false;
    }
    const size_t expectedSize = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (alphaMask.size() != expectedSize) {
        return false;
    }

    core::Layer* active = doc.ActiveLayer();
    if (!active || active->locked || !active->buffer.IsValid() ||
        active->buffer.Width() != w || active->buffer.Height() != h) {
        return false;
    }

    const core::RectI fullRect{0, 0, w, h};
    core::PixelBuffer beforeSlice = active->buffer.CopyRegion(fullRect);

    for (int32_t y = 0; y < h; ++y) {
        uint8_t* row = active->buffer.RowPtr(y);
        const uint8_t* mRow = alphaMask.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int32_t x = 0; x < w; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4ULL;
            const uint32_t oldA = p[3];
            const uint32_t maskA = mRow[x];
            p[3] = static_cast<uint8_t>((oldA * maskA + 127U) / 255U);
        }
    }
    active->buffer.ClearDirty();

    core::PixelBuffer afterSlice = active->buffer.CopyRegion(fullRect);
    history.Push(std::make_unique<core::PixelTileDeltaCommand>(
        active->id,
        fullRect,
        std::move(beforeSlice),
        std::move(afterSlice),
        L"Remove Background"));

    doc.Composite();
    doc.SetModified(true);
    return true;
}

bool RemoveBgWorker::ExtractSubjectToNewLayer(
    core::Document& doc,
    core::HistoryManager& history,
    const std::vector<uint8_t>& alphaMask) {
    const int32_t w = doc.Width();
    const int32_t h = doc.Height();
    if (w <= 0 || h <= 0) {
        return false;
    }
    const size_t expectedSize = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (alphaMask.size() != expectedSize) {
        return false;
    }

    const core::Layer* active = doc.ActiveLayer();
    if (!active || !active->buffer.IsValid() ||
        active->buffer.Width() != w || active->buffer.Height() != h) {
        return false;
    }

    core::PixelBuffer extracted;
    if (!extracted.Create(w, h, core::ColorBGRA{0, 0, 0, 0})) {
        return false;
    }

    for (int32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = active->buffer.RowPtr(y);
        uint8_t* dstRow = extracted.RowPtr(y);
        const uint8_t* mRow = alphaMask.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int32_t x = 0; x < w; ++x) {
            const uint8_t* sp = srcRow + static_cast<size_t>(x) * 4ULL;
            uint8_t* dp = dstRow + static_cast<size_t>(x) * 4ULL;
            const uint32_t newA = (static_cast<uint32_t>(sp[3]) * static_cast<uint32_t>(mRow[x]) + 127U) / 255U;
            if (newA == 0U) {
                dp[0] = 0;
                dp[1] = 0;
                dp[2] = 0;
                dp[3] = 0;
            } else {
                dp[0] = sp[0];
                dp[1] = sp[1];
                dp[2] = sp[2];
                dp[3] = static_cast<uint8_t>(newA);
            }
        }
    }
    extracted.ClearDirty();

    const size_t prevCount = doc.LayerCount();
    const size_t insertAt = (std::min)(doc.ActiveLayerIndex() + 1, prevCount);
    const size_t actualPos = doc.AddLayer(L"Extracted Subject", insertAt, core::ColorBGRA{0, 0, 0, 0});
    if (doc.LayerCount() != prevCount + 1) {
        return false;
    }

    core::Layer* newLayer = doc.GetLayer(actualPos);
    if (!newLayer) {
        return false;
    }
    newLayer->buffer = std::move(extracted);

    doc.Composite();
    doc.SetModified(true);

    history.Push(std::make_unique<core::LayerSnapshotCommand>(
        actualPos,
        nullptr,
        newLayer->Clone(),
        L"Extract Subject to New Layer"));
    return true;
}

bool RemoveBgWorker::ConvertToSelectionMask(
    core::Document& doc,
    core::HistoryManager& history,
    const std::vector<uint8_t>& alphaMask) {
    const int32_t w = doc.Width();
    const int32_t h = doc.Height();
    if (w <= 0 || h <= 0) {
        return false;
    }
    const size_t expectedSize = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (alphaMask.size() != expectedSize) {
        return false;
    }

    core::SelectionMask before = doc.Selection();
    doc.Selection().ApplyBuffer(alphaMask, w, h, core::CombineMode::Replace);
    core::SelectionMask after = doc.Selection();

    history.Push(std::make_unique<core::SelectionChangeCommand>(
        std::move(before),
        std::move(after),
        L"Remove Background to Selection"));

    doc.SetModified(true);
    return true;
}

} // namespace mypaint::vision
