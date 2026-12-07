#include "Sampler.hpp"

#include <Arduino.h>
#include <M5Cardputer.h>
#include <algorithm>
#include <cmath>

#include "../hardware/AdvPins.hpp"

namespace groove {
namespace {
constexpr uint8_t kPreviewChannel = 1;
}

// The pinned SDK initializes rate state on its second begin while running.
// Prime with two empty requests before overriding the codec's PGA nibble.
bool Sampler::beginCapture(uint8_t pga, uint8_t digitalDb) {
    auto& mic = M5Cardputer.Mic;
    if (!mic.record(buffer_, 0, rateMic) || !mic.record(buffer_, 0, rateMic)) return false;
    uint8_t reg = 0;
    if (!M5.In_I2C.readRegister(adv::kCodecAddress, 0x14, &reg, 1, 100000) ||
        !M5.In_I2C.writeRegister8(adv::kCodecAddress, 0x14,
                                (reg & 0xF0) | std::min<uint8_t>(pga, 8), 100000)) return false;
    if (!M5.In_I2C.readRegister(adv::kCodecAddress, 0x14, &reg, 1, 100000) ||
        (reg & 0x0F) != std::min<uint8_t>(pga, 8)) return false;

    const uint32_t block = captureChunk;
    if (!mic.record(buffer_, block, rateMic)) return false;
    clear();
    requestedGain_ = static_cast<uint32_t>(4096 * std::pow(10.0, std::min<uint8_t>(digitalDb, 12) / 20.0));
    rate = rateMic;
    submitted_ = block;
    eventAt_ = enqueuedAt_ = millis();
    sawBusy_ = false;
    stop_ = discard_ = false;
    recording = true;
    return true;
}

Sampler::Event Sampler::tick() {
    if (recording) {
        auto& mic = M5Cardputer.Mic;
        const uint32_t now = millis();
        const uint32_t outstanding = mic.isRecording();
        sawBusy_ |= outstanding != 0;
        // A newly queued first buffer can be invisible until the SDK worker wakes.
        if (outstanding || (sawBusy_ && now - enqueuedAt_ > 6)) {
            const uint32_t tail = (submitted_ - 1) % captureChunk + 1;
            const uint32_t pending = outstanding ? tail + (outstanding - 1) * captureChunk : 0;
            const uint32_t ready = submitted_ - std::min(submitted_, pending);
            if (ready > frames) {
                const auto block = measure(buffer_ + frames, ready - frames);
                input = {std::max(input.peak, block.peak), block.rms, input.clipped + block.clipped};
                frames = ready;
                eventAt_ = now;
            }
            if ((stop_ || submitted_ == maxFrames) && outstanding == 0) {
                recording = false;
                mic.end();
                if (discard_) clear();
                else {
                    adopt(frames, rateMic);
                    dirty = true;
                    const uint32_t headroom = normalGain(input, 32000);
                    gainQ12_ = input.peak < 32 ? 4096 :
                               std::min(requestedGain_, std::max<uint32_t>(4096, headroom));
                }
                return Event::Captured;
            }
            if (!stop_ && submitted_ < maxFrames && outstanding < 2) {
                if (!outstanding) ++gaps;
                const uint32_t count = std::min(captureChunk, maxFrames - submitted_);
                if (mic.record(buffer_ + submitted_, count, rateMic)) {
                    submitted_ += count;
                    enqueuedAt_ = now;
                }
            }
        }
        if (now - eventAt_ > 600) {
            // SDK end() joins its worker and can hang when capture is wedged.
            recording = false;
            fault = true;
            return Event::CaptureFault;
        }
    }

    if (previewing) {
        auto& speaker = M5Cardputer.Speaker;
        auto queued = speaker.isPlaying(kPreviewChannel);
        if (previewAt_ == last && !queued) {
            previewing = false;
            return Event::PreviewEnded;
        }
        while (previewAt_ < last && queued < 2) {
            const uint32_t size = std::min(previewChunk, last - previewAt_);
            auto& block = preview_[nextBlock_];
            for (uint32_t i = 0; i < size; ++i) {
                const uint32_t frame = previewAt_ + i;
                const uint32_t fade = std::min({frame - first, last - 1 - frame, uint32_t{32}});
                block[i] = scaled(buffer_[frame], gainQ12_ * fade / 32);
            }
            if (!speaker.playRaw(block, size, rate, false, 1, kPreviewChannel)) {
                previewAt_ = last;
                break;
            }
            previewAt_ += size;
            nextBlock_ = (nextBlock_ + 1) % 3;
            ++queued;
        }
    }
    return Event::None;
}

void Sampler::stopCapture(bool discard) {
    stop_ = true;
    discard_ |= discard;
}

bool Sampler::beginPreview() {
    if (recording || previewing || !length()) return false;
    previewAt_ = first;
    previewing = true;
    tick();
    return true;
}

void Sampler::stopPreview() {
    if (!previewing) return;
    M5Cardputer.Speaker.stop(kPreviewChannel);
    previewAt_ = last;
}

void Sampler::adopt(uint32_t count, uint32_t sourceRate) {
    frames = last = count;
    first = 0;
    rate = sourceRate;
    input = measure(buffer_, count);
    gainQ12_ = 4096;
    normalized_ = false;
    dirty = false;
}

void Sampler::clear() {
    frames = first = last = 0;
    input = {};
    gainQ12_ = 4096;
    normalized_ = false;
    dirty = false;
}

void Sampler::trim(bool start, int delta) {
    if (!frames) return;
    if (start) setTrim(std::clamp(int(first) + delta, 0, int(last - 1)), last);
    else setTrim(first, std::clamp(int(last) + delta, int(first + 1), int(frames)));
}

void Sampler::setTrim(uint32_t begin, uint32_t end) {
    if (begin >= end || end > frames || (begin == first && end == last)) return;
    first = begin;
    last = end;
    dirty = true;
    if (normalized_) gainQ12_ = normalGain(measure(trimmed(), length()));
}

void Sampler::normalize() {
    if (!length()) return;
    gainQ12_ = normalGain(measure(trimmed(), length()));
    normalized_ = true;
    dirty = true;
}

} // namespace groove
