#include "AudioRuntime.hpp"
#include "Pcm.hpp"
#include "StreamBuffer.hpp"

#include <M5Cardputer.h>
#include <esp_timer.h>

#include <algorithm>

namespace groove {
namespace {
constexpr uint8_t kSequenceChannel = 0;
}

bool AudioRuntime::begin() {
    queue_ = xQueueCreateStatic(1, sizeof(Pattern), message_, &queueStorage_);
    return queue_ && xTaskCreatePinnedToCore(entry, "groove-render", 4096,
                                             this, 3, &task_, 1) == pdPASS;
}

void AudioRuntime::publish(const Pattern& pattern) {
    if (queue_) xQueueOverwrite(queue_, &pattern);
    if (task_) xTaskNotifyGive(task_);
}

void AudioRuntime::audition(size_t track) {
    auditionAt_.store(static_cast<uint32_t>(esp_timer_get_time()));
    audition_.store(static_cast<int>(track));
    if (task_) xTaskNotifyGive(task_);
}

void AudioRuntime::previewStream(bool play) {
    if (play) previewing_.store(true);
    previewCommand_.store(play ? 1 : -1);
    if (task_) xTaskNotifyGive(task_);
}

bool AudioRuntime::park() {
    if (!task_) return true;
    parkRequested_.store(true);
    xTaskNotifyGive(task_);
    const int64_t deadline = esp_timer_get_time() + 250000;
    while (!parked_.load() && esp_timer_get_time() < deadline) vTaskDelay(1);
    if (parked_.load()) return true;
    resume();
    return false;
}

void AudioRuntime::resume() {
    parkRequested_.store(false);
    if (task_) xTaskNotifyGive(task_);
}

void AudioRuntime::entry(void* context) {
    static_cast<AudioRuntime*>(context)->run();
}

void AudioRuntime::run() {
    auto& speaker = M5Cardputer.Speaker;
    Groove mixer(&stream_);
    Pattern pattern;
    unsigned nextBlock = 0;
    unsigned preroll = 0;
    uint32_t keyAt = 0;
    bool previewRunning = false;

    for (;;) {
        if (parkRequested_.load()) {
            mixer.reset();
            voices_.store(0);
            audition_.store(-1);
            previewCommand_.store(0);
            previewing_.store(false);
            previewRunning = false;
            keyAt = 0;
            position_.store(-1);
            preroll = 0;
            parked_.store(true);
            while (parkRequested_.load()) ulTaskNotifyTake(pdTRUE, 1);
            parked_.store(false);
            continue;
        }

        xQueueReceive(queue_, &pattern, 0);
        const int preview = previewCommand_.exchange(0);
        if (preview > 0) {
            previewRunning = mixer.previewStream();
            if (!previewRunning) previewing_.store(false);
        } else if (preview < 0) {
            mixer.stopStream();
            if (!previewRunning) previewing_.store(false);
        }
        auto samples = kit_.views();
        for (unsigned t = 0; t < kTracks; ++t) samples[t].streamed = pattern.streamed & (1u << t);
        const int audition = audition_.exchange(-1);
        if (audition >= 0 && audition < static_cast<int>(kTracks)) {
            mixer.trigger(static_cast<size_t>(audition), samples[audition]);
            if (samples[audition].frames || samples[audition].streamed) keyAt = auditionAt_.load();
        }

        if (!pattern.playing || !pattern.occupiedBars()) {
            position_.store(-1);
            if (!mixer.hasVoices()) {
                // Reset transport even after a silent final step.
                mixer.reset();
                voices_.store(0);
                preroll = 0;
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
                continue;
            }
        }

        const auto queued = speaker.isPlaying(kSequenceChannel);
        if (queued >= 2) {
            ulTaskNotifyTake(pdTRUE, 1);
            continue;
        }
        // This is the SDK submission queue, ahead of the I2S DMA queue.
        if (queued == 0 && preroll == 2 && pattern.playing) ++underruns_;

        const int64_t started = esp_timer_get_time();
        const uint32_t limitedBefore = mixer.limitedFrames();
        auto& block = blocks_[nextBlock];
        mixer.render(pattern, samples, block, kBlockFrames);
        const bool previewEnded = previewRunning && !mixer.streamPlaying();
        if (previewEnded) previewRunning = false;
        limited_.fetch_add(mixer.limitedFrames() - limitedBefore);
        const auto elapsed = static_cast<uint32_t>(esp_timer_get_time() - started);
        const auto previous = averageUs_.load();
        averageUs_.store(previous ? (7 * previous + elapsed) / 8 : elapsed);
        peakUs_.store(std::max(peakUs_.load(), elapsed));
        const int position = mixer.currentBar() >= 0
            ? mixer.currentBar() * static_cast<int>(kSteps) + mixer.currentStep() : -1;
        position_.store(position);
        for (unsigned t = 0; t < kTracks; ++t) {
            started_[t].store(mixer.started(t));
            missing_[t].store(mixer.missing(t));
        }
        voices_.store(mixer.voiceCount());

        if (!speaker.playRaw(block, kBlockFrames, kSampleRate, false, 1, kSequenceChannel)) {
            ++underruns_;
            if (previewEnded) previewing_.store(false);
            preroll = 0;
            vTaskDelay(1);
            continue;
        }
        if (previewEnded) previewing_.store(false);
        nextBlock = (nextBlock + 1) % 3;
        if (keyAt) {
            triggerUs_.store(static_cast<uint32_t>(esp_timer_get_time()) - keyAt);
            keyAt = 0;
        }
        preroll = std::min(preroll + 1, 2u);
    }
}

} // namespace groove
