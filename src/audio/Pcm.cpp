#include "Pcm.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace groove {
namespace {

uint16_t little16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

int32_t pcm16(const uint8_t* p) {
    const int32_t raw = little16(p);
    return raw < 32768 ? raw : raw - 65536;
}

uint32_t little32(const uint8_t* p) {
    return little16(p) | (static_cast<uint32_t>(little16(p + 2)) << 16);
}

bool tag(const uint8_t* bytes, const char* text) {
    return std::memcmp(bytes, text, 4) == 0;
}

} // namespace

WaveStatus inspectWave(WaveSource& source, WaveInfo& info) {
    info = {};
    uint8_t header[16];
    if (source.size() < 12) return WaveStatus::Invalid;
    if (!source.readAt(0, header, 12)) return WaveStatus::ReadError;
    if (!tag(header, "RIFF") || !tag(header + 8, "WAVE")) return WaveStatus::Invalid;

    const uint64_t end = uint64_t{8} + little32(header + 4);
    if (end < 12 || end > source.size()) return WaveStatus::Invalid;

    bool foundFormat = false;
    bool foundData = false;
    uint64_t dataAt = 0;
    uint32_t dataSize = 0;
    uint32_t rate = 0;
    uint16_t channels = 0;
    uint64_t chunkAt = 12;
    while (chunkAt < end) {
        if (end - chunkAt < 8) return WaveStatus::Invalid;
        if (!source.readAt(chunkAt, header, 8)) return WaveStatus::ReadError;
        const uint64_t bodyAt = chunkAt + 8;
        const uint32_t bytes = little32(header + 4);
        chunkAt = bodyAt + bytes + (bytes & 1);
        if (chunkAt > end) return WaveStatus::Invalid;

        if (tag(header, "fmt ")) {
            if (foundFormat || bytes < 16) return WaveStatus::Invalid;
            if (!source.readAt(bodyAt, header, 16)) return WaveStatus::ReadError;
            channels = little16(header + 2);
            if (little16(header) != 1 || (channels != 1 && channels != 2) ||
                little16(header + 14) != 16) {
                return WaveStatus::Unsupported;
            }
            rate = little32(header + 4);
            if (rate < 8000 || rate > 48000) return WaveStatus::Unsupported;
            if (little32(header + 8) != rate * channels * 2 || little16(header + 12) != channels * 2) {
                return WaveStatus::Invalid;
            }
            foundFormat = true;
        } else if (tag(header, "data")) {
            if (foundData || bytes == 0 || bytes % 2 != 0) return WaveStatus::Invalid;
            dataAt = bodyAt;
            dataSize = bytes;
            foundData = true;
        }
    }

    if (!foundFormat || !foundData || dataSize % (channels * 2)) return WaveStatus::Invalid;
    info = {rate, dataSize / (channels * 2), dataAt, static_cast<uint8_t>(channels)};
    return WaveStatus::Ok;
}

WaveStatus readWaveFrames(WaveSource& source, const WaveInfo& info, uint32_t first,
                          uint32_t frames, int16_t* output) {
    if (first > info.frames || frames > info.frames - first) return WaveStatus::ReadError;
    if (info.channels != 1 && info.channels != 2) return WaveStatus::Unsupported;
    const uint32_t stride = info.channels * 2;
    const uint32_t dataSize = frames * stride;
    const uint64_t dataAt = info.dataAt + uint64_t{first} * stride;

    uint8_t block[512];
    uint32_t read = 0;
    while (read < dataSize) {
        const uint32_t count = std::min<uint32_t>(sizeof(block), dataSize - read);
        if (!source.readAt(dataAt + read, block, count)) return WaveStatus::ReadError;
        for (uint32_t i = 0; i < count; i += stride) {
            const int32_t left = pcm16(block + i);
            const int32_t value = info.channels == 2 ? (left + pcm16(block + i + 2)) / 2 : left;
            output[(read + i) / stride] = static_cast<int16_t>(value);
        }
        read += count;
    }
    return WaveStatus::Ok;
}

WaveStatus readWave(WaveSource& source, const WaveInfo& info, int16_t* output, uint32_t capacity) {
    if (info.frames > capacity) return WaveStatus::TooLong;
    return readWaveFrames(source, info, 0, info.frames, output);
}

WaveStatus loadWave(WaveSource& source, int16_t* output, uint32_t capacity, uint32_t& frames) {
    frames = 0;
    WaveInfo info;
    const auto format = inspectWave(source, info);
    if (format != WaveStatus::Ok) return format;
    if (info.rate != kSampleRate || info.channels != 1) return WaveStatus::Unsupported;
    const auto result = readWave(source, info, output, capacity);
    if (result == WaveStatus::Ok) frames = info.frames;
    return result;
}

void writeWaveHeader(uint8_t (&header)[44], uint32_t rate, uint32_t frames) {
    std::memset(header, 0, sizeof(header));
    auto put = [&](size_t at, uint32_t value) {
        for (size_t i = 0; i < 4; ++i) header[at + i] = value >> (8 * i);
    };
    std::memcpy(header, "RIFF", 4);
    put(4, 36 + frames * 2);
    std::memcpy(header + 8, "WAVEfmt ", 8);
    put(16, 16);
    header[20] = header[22] = 1;
    put(24, rate);
    put(28, rate * 2);
    header[32] = 2;
    header[34] = 16;
    std::memcpy(header + 36, "data", 4);
    put(40, frames * 2);
}

uint32_t mixTestTone(int16_t* output, uint32_t frames) {
    constexpr float tau = 6.28318530718f;
    constexpr uint32_t fadeFrames = kSampleRate / 100;
    uint32_t clipped = 0;
    for (uint32_t i = 0; i < frames; ++i) {
        const float phase = tau * static_cast<float>(i) / kSampleRate;
        const float envelope = static_cast<float>(std::min({i, frames - 1 - i, fadeFrames}))
                             / fadeFrames;
        const float mixed = (3000.0f * std::sin(440.0f * phase) +
                             1800.0f * std::sin(660.0f * phase)) * envelope;
        if (mixed < -32768.0f || mixed > 32767.0f) ++clipped;
        output[i] = static_cast<int16_t>(std::clamp(mixed, -32768.0f, 32767.0f));
    }
    return clipped;
}

} // namespace groove
