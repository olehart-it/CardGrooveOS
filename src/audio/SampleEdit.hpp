#pragma once

#include <cstddef>
#include <cstdint>

namespace groove {
struct Levels {
    uint16_t peak = 0;
    uint16_t rms = 0;
    uint32_t clipped = 0;
};

Levels measure(const int16_t* data, uint32_t frames);
float dbfs(uint16_t sample);
int16_t scaled(int16_t sample, uint32_t q12);
uint32_t normalGain(Levels levels, int32_t target = 28900);
} // namespace groove
