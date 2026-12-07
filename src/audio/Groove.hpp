#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace groove {

class StreamBuffer;

constexpr size_t kTracks = 8;
constexpr size_t kSteps = 16;
constexpr size_t kMaxBars = 8;
constexpr size_t kReleaseBars = 4;
constexpr uint32_t kBlockFrames = 256;
constexpr uint32_t kKitCapacity = 57344;
constexpr uint32_t kMaxClipFrames = 40000;

struct Sample {
    const int16_t* data = nullptr;
    uint32_t frames = 0;
    uint32_t rate = 32000;
    bool streamed = false;
};

using Samples = std::array<Sample, kTracks>;

struct Pattern {
    std::array<uint16_t, kTracks> steps{0x1111, 0x1010, 0x1000, 0x5555,
                                        0x4040, 0x0808, 0x8000, 0x0105};
    std::array<std::array<uint16_t, kTracks>, kMaxBars - 1> following{};
    uint8_t barCount = 1;

    const std::array<uint16_t, kTracks>& bar(unsigned index) const {
        return index == 0 ? steps : following[index - 1];
    }
    std::array<uint16_t, kTracks>& bar(unsigned index) {
        return index == 0 ? steps : following[index - 1];
    }
    uint8_t occupiedBars() const;
    std::array<uint8_t, kTracks> gain{90, 83, 68, 61, 58, 65, 68, 75};
    uint16_t bpm = 120;
    uint8_t swing = 50;
    uint8_t master = 70;
    bool playing = false;
    uint8_t audible = 0xff;
    uint8_t streamed = 0;
};

class Kit {
public:
    bool replace(size_t track, const int16_t* source, uint32_t frames, uint32_t rate = 32000);
    bool link(size_t track, size_t sourceTrack);
    bool canReplace(size_t track, uint32_t frames) const;
    void drop(size_t track);
    void swapTracks(size_t from, size_t to);
    void clear();
    Samples views() const;
    uint32_t usedFrames() const { return used_; }

private:
    struct Entry { uint32_t offset = 0, frames = 0, rate = 0; };
    int indexFor(size_t track) const { return slots_[track] - 1; }
    std::array<uint8_t, kTracks> slots_{};
    std::array<Entry, kTracks> entries_{};
    uint32_t used_ = 0;
    int16_t pool_[kKitCapacity]{};
};

class Groove {
public:
    explicit Groove(StreamBuffer* stream = nullptr) : stream_(stream) {}
    bool previewStream();
    void stopStream();
    bool streamPlaying() const { return streamPlaying_; }
    void reset();
    void trigger(size_t track, Sample sample);
    void render(const Pattern& pattern, const Samples& samples, int16_t* output, size_t frames);
    int currentStep() const { return playing_ ? step_ : -1; }
    int currentBar() const { return playing_ ? bar_ : -1; }
    uint32_t started(unsigned track) const { return started_[track]; }
    uint32_t missing(unsigned track) const { return missing_[track]; }
    bool hasVoices() const { return voiceCount() != 0 || streamPlaying_; }
    unsigned voiceCount() const;
    uint32_t limitedFrames() const { return limitedFrames_; }

private:
    struct Voice {
        Sample sample;
        uint32_t position = 0;
        uint32_t increment = 65536;
        int32_t lastOutput = 0;
        uint8_t track = 0;
        uint8_t release = 0;
    };

    bool triggerStream(size_t track);
    int32_t mixStream(uint8_t master);
    StreamBuffer* stream_;
    uint64_t streamPosition_ = 0;
    uint32_t streamIncrement_ = 0;
    int32_t streamLast_ = 0;
    uint8_t streamTrack_ = 0;
    uint8_t streamRelease_ = 0;
    uint8_t streamLevel_ = 32;
    bool streamPlaying_ = false;
    std::array<Voice, 24> voices_{};
    std::array<int32_t, kTracks> gain_{};
    std::array<uint32_t, kTracks> started_{};
    std::array<uint32_t, kTracks> missing_{};
    uint8_t step_ = kSteps - 1;
    uint8_t bar_ = 0;
    int32_t remaining_ = 0;
    int32_t stolenTail_ = 0;
    uint8_t stolenFade_ = 0;
    bool playing_ = false;
    bool gainReady_ = false;
    uint32_t limitedFrames_ = 0;
};

} // namespace groove
