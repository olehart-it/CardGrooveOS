#pragma once

#include "Groove.hpp"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>

namespace groove {

class AudioRuntime {
public:
    explicit AudioRuntime(const Kit& kit, StreamBuffer& stream) : kit_(kit), stream_(stream) {}
    bool begin();
    void publish(const Pattern& pattern);
    void audition(size_t track);
    void previewStream(bool play);
    bool previewingStream() const { return previewing_.load(); }
    bool park();
    void resume();

    unsigned voices() const { return voices_.load(); }
    uint32_t triggerUs() const { return triggerUs_.load(); }
    int playPosition() const { return position_.load(); }
    uint32_t started(unsigned track) const { return started_[track].load(); }
    uint32_t missing(unsigned track) const { return missing_[track].load(); }
    uint32_t underruns() const { return underruns_.load(); }
    uint32_t averageUs() const { return averageUs_.load(); }
    uint32_t peakUs() const { return peakUs_.load(); }
    uint32_t limitedFrames() const { return limited_.load(); }

private:
    static void entry(void* context);
    void run();

    const Kit& kit_;
    StreamBuffer& stream_;
    alignas(4) int16_t blocks_[3][kBlockFrames]{};
    StaticQueue_t queueStorage_{};
    uint8_t message_[sizeof(Pattern)]{};
    QueueHandle_t queue_ = nullptr;
    TaskHandle_t task_ = nullptr;

    std::atomic<bool> parkRequested_{false};
    std::atomic<bool> parked_{false};
    std::atomic<int> audition_{-1};
    std::atomic<int> previewCommand_{0};
    std::atomic<bool> previewing_{false};
    std::atomic<uint32_t> auditionAt_{0};
    std::atomic<uint32_t> triggerUs_{0};
    std::atomic<unsigned> voices_{0};
    std::atomic<int> position_{-1};
    std::array<std::atomic<uint32_t>, kTracks> started_{};
    std::array<std::atomic<uint32_t>, kTracks> missing_{};
    std::atomic<uint32_t> underruns_{0};
    std::atomic<uint32_t> averageUs_{0};
    std::atomic<uint32_t> peakUs_{0};
    std::atomic<uint32_t> limited_{0};
};

} // namespace groove
