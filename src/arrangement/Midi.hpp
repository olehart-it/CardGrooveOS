#pragma once

#include "Arrangement.hpp"

namespace groove {

constexpr size_t kMidiCapacity = 1400;
constexpr unsigned kMidiPpq = 480;
constexpr unsigned kMidiBarTicks = 4 * kMidiPpq;
size_t encodeMidi(const Pattern& pattern, unsigned track, uint8_t (&output)[kMidiCapacity]);

} // namespace groove
