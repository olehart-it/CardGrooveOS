#pragma once

#include <cstddef>
#include <cstdint>

namespace groove {

constexpr uint32_t kSampleRate = 32000;
constexpr uint32_t kWavCapacity = 32768;

// An unsigned 64-bit offset avoids wraparound while walking RIFF chunks.
class WaveSource {
public:
    virtual uint64_t size() const = 0;
    virtual bool readAt(uint64_t offset, uint8_t* output, size_t count) = 0;
protected:
    ~WaveSource() = default;
};

struct WaveInfo {
    uint32_t rate = 0;
    uint32_t frames = 0;
    uint64_t dataAt = 0;
    uint8_t channels = 1;
};

enum class WaveStatus { Ok, Invalid, Unsupported, TooLong, ReadError };
WaveStatus inspectWave(WaveSource& source, WaveInfo& info);
WaveStatus readWaveFrames(WaveSource& source, const WaveInfo& info, uint32_t first,
                          uint32_t frames, int16_t* output);
WaveStatus readWave(WaveSource& source, const WaveInfo& info, int16_t* output, uint32_t capacity);
void writeWaveHeader(uint8_t (&header)[44], uint32_t rate, uint32_t frames);
WaveStatus loadWave(WaveSource& source, int16_t* output, uint32_t capacity,
                    uint32_t& frames);

constexpr uint32_t kToneFrames = kSampleRate / 4;
uint32_t mixTestTone(int16_t* output, uint32_t frames);

} // namespace groove
