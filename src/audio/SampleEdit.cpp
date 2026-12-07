#include "SampleEdit.hpp"

#include <algorithm>
#include <cmath>

namespace groove {

Levels measure(const int16_t* data, uint32_t frames) {
    Levels info;
    uint64_t energy = 0;
    for (uint32_t i = 0; i < frames; ++i) {
        const int32_t sample = data[i];
        const auto magnitude = static_cast<uint16_t>(sample < 0 ? -sample : sample);
        info.peak = std::max(info.peak, magnitude);
        info.clipped += magnitude >= 32750;
        energy += static_cast<uint32_t>(sample * sample);
    }
    if (frames) info.rms = static_cast<uint16_t>(std::sqrt(static_cast<double>(energy) / frames));
    return info;
}

float dbfs(uint16_t sample) {
    return sample ? 20 * std::log10(sample / 32768.0f) : -90.0f;
}

int16_t scaled(int16_t sample, uint32_t q12) {
    const int64_t result = static_cast<int64_t>(sample) * q12 / 4096;
    return static_cast<int16_t>(std::clamp<int64_t>(result, -32768, 32767));
}

uint32_t normalGain(Levels levels, int32_t target) {
    if (levels.peak < 32) return 4096;
    return std::min<uint32_t>(32768, static_cast<uint32_t>(target) * 4096 / levels.peak);
}

} // namespace groove
