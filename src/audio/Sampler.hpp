#pragma once

#include <cstdint>
#include "Groove.hpp"
#include "SampleEdit.hpp"

namespace groove {

class Sampler {
public:
    static constexpr uint32_t rateMic = 16000;
    static constexpr uint32_t maxFrames = kMaxClipFrames;

    int16_t* data() { return buffer_; }
    const int16_t* trimmed() const { return buffer_ + first; }
    uint32_t length() const { return last - first; }

    bool beginCapture(uint8_t pga, uint8_t digitalDb);
    enum class Event { None, Captured, CaptureFault, PreviewEnded };
    Event tick();
    void stopCapture(bool discard = false);
    bool beginPreview();
    void stopPreview();
    void adopt(uint32_t count, uint32_t sourceRate);
    void clear();
    void trim(bool start, int delta);
    void setTrim(uint32_t begin, uint32_t end);
    void normalize();
    uint32_t gain() const { return gainQ12_; }

    uint32_t frames = 0;
    uint32_t rate = rateMic;
    uint32_t first = 0;
    uint32_t last = 0;
    Levels input{};
    bool dirty = false;
    bool recording = false;
    bool previewing = false;
    bool fault = false;
    uint32_t gaps = 0;

private:
    static constexpr uint32_t captureChunk = 1024;
    static constexpr uint32_t previewChunk = 768;
    alignas(4) int16_t buffer_[maxFrames]{};
    alignas(4) int16_t preview_[3][previewChunk]{};
    uint32_t gainQ12_ = 4096;
    uint32_t requestedGain_ = 4096;
    uint32_t submitted_ = 0;
    uint32_t eventAt_ = 0;
    uint32_t enqueuedAt_ = 0;
    uint32_t previewAt_ = 0;
    uint8_t nextBlock_ = 0;
    bool stop_ = false;
    bool discard_ = false;
    bool sawBusy_ = false;
    bool normalized_ = false;
};

} // namespace groove
